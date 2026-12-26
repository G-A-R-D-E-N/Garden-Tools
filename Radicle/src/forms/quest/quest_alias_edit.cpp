#include "fo4/forms/quest.hpp"

#include "fo4/binary/checked.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/vmad.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "quest_aliases_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::forms {
namespace {

using detail::AliasRange;
using detail::AliasSection;

bool is_alias_start(Signature signature) {
  return signature == sig_alst || signature == sig_alls || signature == sig_alcs;
}

using fo4::binary::checked::read_u32;

void write_u32(std::vector<std::byte>& data, std::uint32_t value) {
  if (data.size() != sizeof(value)) data.resize(sizeof(value));
  std::memcpy(data.data(), &value, sizeof(value));
}

using fo4::detail::find_mutable_record;

void mark_modified(Plugin& plugin, Record& record) {
  record.original_range.clear();
  record.header.data_size = 0;
  record.uncompressed_size = 0;
  plugin.original_range.clear();
}

std::uint32_t required_alias_id(const Subrecord& start) {
  if (start.data.size() != 4) {
    throw QuestError(
        "QUST " + start.signature.to_string() +
        " alias ID must be exactly four bytes");
  }
  return read_u32(start.data);
}

std::size_t collection_body(const Record& record, std::size_t alcs) {
  const auto& members = record.subrecords;
  if (alcs + 2 >= members.size() || members[alcs + 1].signature != sig_almi ||
      members[alcs + 2].signature != sig_alst) {
    throw QuestError("QUST collection alias requires ALCS, ALMI, then ALST");
  }
  if (members[alcs + 1].data.size() != 1) {
    throw QuestError("QUST collection alias ALMI must be exactly one byte");
  }
  static_cast<void>(required_alias_id(members[alcs + 2]));
  return alcs + 2;
}

std::size_t alias_end(const Record& record, std::size_t cursor) {
  while (cursor < record.subrecords.size()) {
    const auto& member = record.subrecords[cursor];
    if (is_alias_start(member.signature)) {
      throw QuestError("QUST alias begins another alias before required ALED");
    }
    ++cursor;
    if (member.signature != sig_aled) continue;
    if (!member.data.empty()) {
      throw QuestError("QUST ALED Alias End marker must be empty");
    }
    return cursor;
  }
  throw QuestError("QUST alias is missing required ALED");
}

AliasSection inspect_alias_section(const Record& record) {
  AliasSection section;
  bool found_anam = false;
  for (std::size_t index = 0; index < record.subrecords.size(); ++index) {
    const auto& subrecord = record.subrecords[index];
    if (subrecord.signature != sig_anam) continue;
    if (found_anam) {
      throw QuestError("QUST contains duplicate ANAM Next Alias ID subrecords");
    }
    if (subrecord.data.size() != 4) {
      throw QuestError("QUST ANAM Next Alias ID must be exactly four bytes");
    }
    found_anam = true;
    section.anam_index = index;
    section.next_alias_id = read_u32(subrecord.data);
  }
  if (!found_anam) {
    throw QuestError("QUST is missing required ANAM Next Alias ID");
  }

  std::set<std::uint32_t> ids;
  std::size_t cursor = section.anam_index + 1;
  while (cursor < record.subrecords.size() &&
         is_alias_start(record.subrecords[cursor].signature)) {
    const auto begin = cursor;
    const bool collection = record.subrecords[cursor].signature == sig_alcs;
    const auto id = required_alias_id(record.subrecords[cursor]);
    if (!ids.insert(id).second) {
      throw QuestError("QUST contains duplicate Alias ID " + std::to_string(id));
    }
    if (collection) cursor = collection_body(record, cursor);
    cursor = alias_end(record, cursor + 1);
    section.ranges.push_back({begin, cursor, id});
  }

  section.insertion_index = cursor;

  for (; cursor < record.subrecords.size(); ++cursor) {
    const auto signature = record.subrecords[cursor].signature;
    if (is_alias_start(signature) || signature == sig_aled || signature == sig_almi) {
      throw QuestError("QUST alias member appears after the Alias array tail boundary");
    }
  }
  return section;
}

const AliasRange* find_range(const AliasSection& section, std::uint32_t id) {
  for (const auto& range : section.ranges) {
    if (range.id == id) return &range;
  }
  return nullptr;
}

void validate_quest_record(const Plugin& plugin, const FormKey& quest) {
  const auto* record = find_record(plugin, quest);
  if (record == nullptr) throw QuestError("QUST record not found: " + quest.to_string());
  if (record->header.signature != sig_qust) {
    throw QuestError("record is not QUST: " + quest.to_string());
  }
  static_cast<void>(decode_quest_aliases(plugin, quest));
}

// Constraint: run after validate_quest_record, which refuses aliases that have no ANAM.
void ensure_next_alias_id(Record& record) {
  auto& members = record.subrecords;
  bool objective = false;
  auto from = members.begin();
  for (auto it = members.begin(); it != members.end(); ++it) {
    if (it->signature == sig_anam) return;
    objective = objective || it->signature == sig_qobj;
    // Constraint: ANAM ends the stage and objective lists, so it goes after all of them.
    if (it->signature == sig_indx || it->signature == sig_qobj) from = it + 1;
  }
  const auto at = std::find_if(from, members.end(), [objective](const Subrecord& member) {
    return member.signature == sig_gnam || member.signature == sig_snam ||
           (!objective && member.signature == sig_nnam);
  });
  members.insert(at, Subrecord{sig_anam, std::vector<std::byte>(4), false});
}

std::vector<std::uint32_t> unit_ids(const QuestAlias& alias) {
  if (alias.collection_entries.empty()) return {alias.id};
  std::vector<std::uint32_t> ids;
  for (const auto& entry : alias.collection_entries) ids.push_back(entry.id);
  return ids;
}

void grow_next_alias_id(Record& record,
                        const AliasSection& section,
                        std::uint32_t inserted_id) {
  if (inserted_id < section.next_alias_id) return;
  if (inserted_id == std::numeric_limits<std::uint32_t>::max()) {
    throw QuestError("QUST Alias ID UINT32_MAX cannot advance ANAM Next Alias ID");
  }
  write_u32(record.subrecords[section.anam_index].data, inserted_id + 1);
}

constexpr std::string_view k_reference_member_order[] = {
    "ALCS", "ALMI", "ALST", "ALID", "FNAM", "ALFI", "ALFR", "ALUA", "ALFA", "ALRT", "ALEQ",
    "ALEA", "ALCO", "ALCA", "ALCL", "ALNA", "ALNT", "ALFE", "ALFD", "ALCC",
    "CTDA", "CIS1", "CIS2", "KSIZ", "KWDA", "COCT", "CNTO", "COED", "SPOR",
    "OCOR", "GWOR", "ECOR", "ALLA", "ALDN", "ALFV", "ALDI", "ALSP", "ALFC",
    "ALPC", "VTCK", "ALED"};

constexpr std::string_view k_location_member_order[] = {
    "ALLS", "ALID", "FNAM", "ALFI", "ALFL", "ALFA", "KNAM", "ALEQ", "ALEA",
    "ALFE", "ALFD", "CTDA", "CIS1", "CIS2", "ALCC", "ALED"};

constexpr std::string_view k_alias_frame[] = {
    "ALST", "ALLS", "ALCS", "ALMI", "ALID", "FNAM", "ALFI", "ALED"};

constexpr std::string_view k_reference_fill_members[] = {
    "ALFR", "ALUA", "ALFA", "ALRT", "ALEQ", "ALEA", "ALCO", "ALCA", "ALCL",
    "ALNA", "ALNT", "ALFE", "ALFD", "ALCC"};

constexpr std::string_view k_location_fill_members[] = {
    "ALFL", "ALFA", "KNAM", "ALEQ", "ALEA", "ALFE", "ALFD"};

constexpr std::string_view k_condition_run[] = {"CTDA", "CIS1", "CIS2"};
constexpr std::string_view k_item_run[] = {"COCT", "CNTO", "COED"};

template <std::size_t N>
std::optional<std::size_t> member_rank(const std::string_view (&names)[N],
                                       Signature signature) {
  for (std::size_t index = 0; index < N; ++index) {
    if (names[index] == signature.view()) return index;
  }
  return std::nullopt;
}

enum class AliasMemberRun { none, fill, conditions, items };

AliasMemberRun member_run(QuestAliasKind kind, Signature signature) {
  if (kind != QuestAliasKind::location &&
      member_rank(k_reference_fill_members, signature).has_value()) {
    return AliasMemberRun::fill;
  }
  if (kind == QuestAliasKind::location &&
      member_rank(k_location_fill_members, signature).has_value()) {
    return AliasMemberRun::fill;
  }
  if (member_rank(k_condition_run, signature).has_value()) {
    return AliasMemberRun::conditions;
  }
  if (member_rank(k_item_run, signature).has_value()) return AliasMemberRun::items;
  return AliasMemberRun::none;
}

bool run_written(const std::vector<Subrecord>& members,
                 QuestAliasKind kind,
                 AliasMemberRun run) {
  for (const auto& member : members) {
    if (member_run(kind, member.signature) == run) return true;
  }
  return false;
}

std::optional<std::size_t> alias_member_rank(QuestAliasKind kind,
                                             Signature signature) {
  if (signature == sig_cis1 || signature == sig_cis2) signature = sig_ctda;
  if (signature == sig_coed) signature = sig_cnto;
  if (kind == QuestAliasKind::location) {
    return member_rank(k_location_member_order, signature);
  }
  return member_rank(k_reference_member_order, signature);
}

std::vector<Subrecord> merge_alias_members(QuestAliasKind kind,
                                           const std::vector<Subrecord>& preserved,
                                           const QuestAlias& alias) {
  if (preserved.empty()) return alias.subrecords;

  std::vector<std::size_t> ranks;
  ranks.reserve(preserved.size());
  for (const auto& member : preserved) {
    const auto rank = alias_member_rank(kind, member.signature);
    if (!rank.has_value()) {
      throw QuestError("QUST alias member " + member.signature.to_string() +
                       " cannot be placed in the " + detail::alias_label(kind) +
                       " alias member order");
    }
    if (!ranks.empty() && *rank < ranks.back()) {
      throw QuestError("QUST " + std::string(detail::alias_label(kind)) +
                       " alias preserved members are not in member order");
    }
    ranks.push_back(*rank);
  }

  std::vector<Subrecord> merged;
  merged.reserve(preserved.size() + alias.subrecords.size());
  std::size_t next = 0;
  for (const auto& member : alias.subrecords) {
    const auto rank = alias_member_rank(kind, member.signature);
    if (!rank.has_value()) {
      throw QuestError("QUST encoded alias member " + member.signature.to_string() +
                       " has no " + detail::alias_label(kind) + " alias member order");
    }
    while (next < preserved.size() && ranks[next] < *rank) {
      merged.push_back(preserved[next]);
      ++next;
    }
    merged.push_back(member);
  }
  while (next < preserved.size()) {
    merged.push_back(preserved[next]);
    ++next;
  }
  return merged;
}

bool clearable_alias_member(QuestAliasKind kind, Signature signature) {
  return alias_member_rank(kind, signature).has_value();
}

}

detail::AliasSection detail::inspect_quest_alias_section(const Record& record) {
  return inspect_alias_section(record);
}

void write_quest_aliases(Plugin& plugin,
                         const FormKey& quest,
                         std::span<const QuestAliasCreation> creations) {
  auto next = plugin;
  assign_record_form_keys(next);
  validate_quest_record(next, quest);
  auto* record = find_mutable_record(next, quest);
  if (record == nullptr) throw QuestError("QUST record not found: " + quest.to_string());

  std::vector<Subrecord> encoded;
  std::set<std::uint32_t> ids;
  for (const auto& creation : creations) {
    const auto alias = encode_quest_alias(next, creation);
    for (const auto id : unit_ids(alias)) {
      if (!ids.insert(id).second) {
        throw QuestError("QUST Alias ID already exists: " + std::to_string(id));
      }
    }
    encoded.insert(encoded.end(), alias.subrecords.begin(), alias.subrecords.end());
  }

  const auto previous = decode_quest_aliases(next, quest);
  sync_quest_vmad_aliases(*record, previous, creations);

  ensure_next_alias_id(*record);
  const auto section = inspect_alias_section(*record);
  auto begin = record->subrecords.begin() +
               static_cast<std::ptrdiff_t>(section.anam_index + 1);
  auto end = record->subrecords.begin() +
             static_cast<std::ptrdiff_t>(section.insertion_index);
  auto insertion = record->subrecords.erase(begin, end);
  record->subrecords.insert(insertion, encoded.begin(), encoded.end());

  std::uint32_t next_id = section.next_alias_id;
  if (!ids.empty()) {
    const auto max_id = *ids.rbegin();
    if (max_id == std::numeric_limits<std::uint32_t>::max()) {
      throw QuestError("QUST Alias ID UINT32_MAX cannot advance ANAM Next Alias ID");
    }
    const auto needed = max_id + 1;
    if (needed > next_id) next_id = needed;
  }
  write_u32(record->subrecords[section.anam_index].data, next_id);
  mark_modified(next, *record);
  plugin = std::move(next);
}

void add_quest_alias(Plugin& plugin,
                     const FormKey& quest,
                     const QuestAliasCreation& creation) {
  auto next = plugin;
  assign_record_form_keys(next);
  validate_quest_record(next, quest);
  auto* record = find_mutable_record(next, quest);
  if (record == nullptr) throw QuestError("QUST record not found: " + quest.to_string());
  ensure_next_alias_id(*record);
  const auto section = inspect_alias_section(*record);
  const auto alias = encode_quest_alias(next, creation);
  const auto ids = unit_ids(alias);
  for (const auto id : ids) {
    if (find_range(section, id) != nullptr) {
      throw QuestError("QUST Alias ID already exists: " + std::to_string(id));
    }
  }
  grow_next_alias_id(*record, section, *std::max_element(ids.begin(), ids.end()));
  record->subrecords.insert(
      record->subrecords.begin() + static_cast<std::ptrdiff_t>(section.insertion_index),
      alias.subrecords.begin(), alias.subrecords.end());
  mark_modified(next, *record);
  plugin = std::move(next);
}

void replace_quest_alias(Plugin& plugin,
                         const FormKey& quest,
                         std::uint32_t alias_id,
                         const QuestAliasCreation& creation) {
  if (creation.id != alias_id) {
    throw QuestError("replacement QUST alias must preserve its Alias ID");
  }

  auto next = plugin;
  assign_record_form_keys(next);
  validate_quest_record(next, quest);
  auto* record = find_mutable_record(next, quest);
  if (record == nullptr) throw QuestError("QUST record not found: " + quest.to_string());
  const auto section = inspect_alias_section(*record);
  const auto* range = find_range(section, alias_id);
  if (range == nullptr) {
    throw QuestError("QUST Alias ID not found: " + std::to_string(alias_id));
  }
  if (record->subrecords[range->begin].signature == sig_alcs &&
      required_alias_id(record->subrecords[range->begin + 2]) != alias_id) {
    throw QuestError("QUST collection alias ALST id differs from its ALCS id");
  }
  const auto existing_kind =
      detail::alias_kind(record->subrecords[range->begin].signature);
  const auto alias = encode_quest_alias(next, creation);
  if (unit_ids(alias) != std::vector{alias_id}) {
    throw QuestError("replacement QUST alias must preserve its Alias ID");
  }

  std::set<Signature> written;
  for (const auto& member : alias.subrecords) written.insert(member.signature);
  const bool fill_written =
      run_written(alias.subrecords, creation.kind, AliasMemberRun::fill);
  const bool conditions_written =
      run_written(alias.subrecords, creation.kind, AliasMemberRun::conditions);
  const bool items_written =
      run_written(alias.subrecords, creation.kind, AliasMemberRun::items);
  const auto replaced = [&](Signature signature) {
    if (written.count(signature) != 0) return true;
    const auto existing_run = member_run(existing_kind, signature);
    if (fill_written &&
        (existing_run == AliasMemberRun::fill ||
         member_run(creation.kind, signature) == AliasMemberRun::fill)) {
      return true;
    }
    switch (existing_run) {
      case AliasMemberRun::conditions:
        return conditions_written;
      case AliasMemberRun::items:
        return items_written;
      case AliasMemberRun::fill:
      case AliasMemberRun::none:
        return false;
    }
    return false;
  };

  const bool kind_changed = creation.kind != existing_kind;
  std::vector<Subrecord> preserved;
  for (std::size_t index = range->begin; index < range->end; ++index) {
    const auto& member = record->subrecords[index];
    if (replaced(member.signature)) continue;
    if (kind_changed &&
        member_rank(k_alias_frame, member.signature).has_value()) {
      continue;
    }
    if (kind_changed && !fill_written &&
        (member_run(existing_kind, member.signature) == AliasMemberRun::fill ||
         member_run(creation.kind, member.signature) == AliasMemberRun::fill)) {
      throw QuestError(
          "QUST alias member " + member.signature.to_string() +
          " cannot be preserved across a " + detail::alias_label(existing_kind) +
          " to " + detail::alias_label(creation.kind) +
          " alias kind change that writes no fill");
    }
    preserved.push_back(member);
  }
  const auto merged = merge_alias_members(creation.kind, preserved, alias);

  const auto begin = record->subrecords.begin() + static_cast<std::ptrdiff_t>(range->begin);
  const auto end = record->subrecords.begin() + static_cast<std::ptrdiff_t>(range->end);
  auto insertion = record->subrecords.erase(begin, end);
  record->subrecords.insert(insertion, merged.begin(), merged.end());
  static_cast<void>(decode_quest_aliases(next, quest));
  mark_modified(next, *record);
  plugin = std::move(next);
}

bool remove_quest_alias(Plugin& plugin,
                        const FormKey& quest,
                        std::uint32_t alias_id) {
  auto next = plugin;
  assign_record_form_keys(next);
  validate_quest_record(next, quest);
  auto* record = find_mutable_record(next, quest);
  if (record == nullptr) throw QuestError("QUST record not found: " + quest.to_string());
  const auto section = inspect_alias_section(*record);
  const auto* range = find_range(section, alias_id);
  if (range == nullptr) return false;
  for (const auto& sub : record->subrecords) {
    if (sub.signature != sig_vmad) continue;
    const auto layout = inspect_quest_vmad(sub.data);
    if (layout.unparseable || layout.unsupported) {
      throw QuestError("QUST VMAD cannot be inspected while removing alias");
    }
    for (const auto& binding : layout.aliases) {
      if (binding.alias_id >= 0 && static_cast<std::uint32_t>(binding.alias_id) == alias_id) {
        throw QuestError("QUST VMAD binds alias ID " + std::to_string(alias_id) +
                         " which cannot be removed while bound");
      }
    }
  }
  record->subrecords.erase(
      record->subrecords.begin() + static_cast<std::ptrdiff_t>(range->begin),
      record->subrecords.begin() + static_cast<std::ptrdiff_t>(range->end));
  mark_modified(next, *record);
  plugin = std::move(next);
  return true;
}

bool reorder_quest_alias(Plugin& plugin,
                         const FormKey& quest,
                         std::uint32_t alias_id,
                         std::size_t to) {
  auto next = plugin;
  assign_record_form_keys(next);
  validate_quest_record(next, quest);
  auto* record = find_mutable_record(next, quest);
  if (record == nullptr) throw QuestError("QUST record not found: " + quest.to_string());

  const auto section = inspect_alias_section(*record);
  const auto* range = find_range(section, alias_id);
  if (range == nullptr) return false;
  if (to >= section.ranges.size()) {
    throw QuestError("QUST alias reorder target is out of range");
  }

  const std::vector<Subrecord> moved(
      record->subrecords.begin() + static_cast<std::ptrdiff_t>(range->begin),
      record->subrecords.begin() + static_cast<std::ptrdiff_t>(range->end));
  const auto from = static_cast<std::size_t>(range - section.ranges.data());
  if (from == to) return true;
  record->subrecords.erase(
      record->subrecords.begin() + static_cast<std::ptrdiff_t>(range->begin),
      record->subrecords.begin() + static_cast<std::ptrdiff_t>(range->end));

  const auto after = inspect_alias_section(*record);
  const auto insert_at =
      to < after.ranges.size() ? after.ranges[to].begin : after.insertion_index;
  record->subrecords.insert(
      record->subrecords.begin() + static_cast<std::ptrdiff_t>(insert_at),
      moved.begin(), moved.end());

  mark_modified(next, *record);
  plugin = std::move(next);
  return true;
}

bool clear_quest_alias_member(Plugin& plugin,
                              const FormKey& quest,
                              std::uint32_t alias_id,
                              std::string_view member) {
  if (member.size() != 4) {
    throw QuestError("QUST alias member must be a four-character subrecord signature");
  }
  const auto signature = Signature::from_string(member);

  auto next = plugin;
  assign_record_form_keys(next);
  validate_quest_record(next, quest);
  auto* record = find_mutable_record(next, quest);
  if (record == nullptr) throw QuestError("QUST record not found: " + quest.to_string());
  const auto section = inspect_alias_section(*record);
  const auto* range = find_range(section, alias_id);
  if (range == nullptr) return false;

  const auto kind = detail::alias_kind(record->subrecords[range->begin].signature);
  if (signature == sig_alcs || signature == sig_almi ||
      signature == sig_alst || signature == sig_alls || signature == sig_alid ||
      signature == sig_fnam || signature == sig_aled) {
    throw QuestError("QUST alias member " + signature.to_string() +
                     " cannot be cleared in place");
  }
  if (!clearable_alias_member(kind, signature)) {
    throw QuestError("QUST alias member " + signature.to_string() +
                     " cannot be cleared in place");
  }

  std::set<Signature> doomed;
  switch (member_run(kind, signature)) {
    case AliasMemberRun::fill:
      if (kind != QuestAliasKind::location) {
        for (const auto name : k_reference_fill_members) doomed.insert(Signature::from_string(name));
      } else {
        for (const auto name : k_location_fill_members) doomed.insert(Signature::from_string(name));
      }
      break;
    case AliasMemberRun::conditions:
      doomed.insert(sig_ctda);
      doomed.insert(sig_cis1);
      doomed.insert(sig_cis2);
      break;
    case AliasMemberRun::items:
      doomed.insert(sig_coct);
      doomed.insert(sig_cnto);
      doomed.insert(sig_coed);
      break;
    case AliasMemberRun::none:
      if (signature == sig_ksiz || signature == sig_kwda) {
        doomed.insert(sig_ksiz);
        doomed.insert(sig_kwda);
      } else {
        doomed.insert(signature);
      }
      break;
  }

  const auto begin = record->subrecords.begin() + static_cast<std::ptrdiff_t>(range->begin);
  const auto end = record->subrecords.begin() + static_cast<std::ptrdiff_t>(range->end);
  if (std::none_of(begin, end, [&](const Subrecord& member_record) {
        return doomed.contains(member_record.signature);
      })) {
    return false;
  }
  record->subrecords.erase(
      std::remove_if(begin, end,
                     [&](const Subrecord& member_record) {
                       return doomed.contains(member_record.signature);
                     }),
      end);
  static_cast<void>(decode_quest_aliases(next, quest));
  mark_modified(next, *record);
  plugin = std::move(next);
  return true;
}

bool set_quest_alias_packages(Plugin& plugin,
                              const FormKey& quest,
                              std::uint32_t alias_id,
                              std::span<const FormKey> packages) {
  auto next = plugin;
  assign_record_form_keys(next);
  validate_quest_record(next, quest);
  auto* record = find_mutable_record(next, quest);
  if (record == nullptr) throw QuestError("QUST record not found: " + quest.to_string());
  const auto section = inspect_alias_section(*record);
  const auto* range = find_range(section, alias_id);
  if (range == nullptr) return false;

  const auto kind = detail::alias_kind(record->subrecords[range->begin].signature);
  if (kind == QuestAliasKind::location) {
    throw QuestError("QUST alias packages are valid only on reference aliases");
  }

  const auto context = plugin_form_id_context(next);
  std::vector<Subrecord> encoded;
  encoded.reserve(packages.size());
  for (const auto& package : packages) {
    encoded.push_back(detail::encoded_form_key(sig_alpc, package, context));
  }

  auto begin = record->subrecords.begin() + static_cast<std::ptrdiff_t>(range->begin);
  auto end = record->subrecords.begin() + static_cast<std::ptrdiff_t>(range->end);
  const auto removed_begin = std::remove_if(begin, end, [](const Subrecord& member) {
    return member.signature == sig_alpc;
  });
  const bool removed_any = removed_begin != end;
  if (!removed_any && encoded.empty()) return true;

  const auto new_end = record->subrecords.erase(removed_begin, end);
  begin = record->subrecords.begin() + static_cast<std::ptrdiff_t>(range->begin);
  if (!encoded.empty()) {
    const auto alpc_rank = alias_member_rank(QuestAliasKind::reference, sig_alpc);
    auto insertion = new_end;
    for (auto it = begin; it != new_end; ++it) {
      const auto rank = alias_member_rank(QuestAliasKind::reference, it->signature);
      if (rank.has_value() && *rank > *alpc_rank) {
        insertion = it;
        break;
      }
    }
    record->subrecords.insert(
        insertion,
        std::make_move_iterator(encoded.begin()),
        std::make_move_iterator(encoded.end()));
  }

  static_cast<void>(decode_quest_aliases(next, quest));
  mark_modified(next, *record);
  plugin = std::move(next);
  return true;
}

}
