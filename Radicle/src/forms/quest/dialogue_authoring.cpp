#include "fo4/forms/dialogue.hpp"

#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "../placed_reference_copy_internal.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::forms {

namespace {

constexpr std::uint32_t k_none_link = 0xFFFFFFFFu;

using Located = std::optional<fo4::detail::MutableLocation>;

template <typename Value>
void append_scalar(std::vector<std::byte>& out, Value value) {
  const auto at = out.size();
  out.resize(at + sizeof(Value));
  std::memcpy(out.data() + at, &value, sizeof(Value));
}

template <typename... Values>
std::vector<std::byte> packed(Values... values) {
  std::vector<std::byte> out;
  ((append_scalar(out, values)), ...);
  return out;
}

std::vector<std::byte> raw_bytes(std::string_view text) {
  std::vector<std::byte> out;
  for (const char ch : text) out.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  return out;
}

bool contains_nul(std::string_view text) {
  return text.find('\0') != std::string_view::npos;
}

std::uint32_t raw_form_id(const FormKey& key, const Plugin& plugin) {
  return encode_plugin_form_id(key, plugin_form_id_context(plugin)).value();
}

Record make_record(const Plugin& plugin,
                   const FormKey& key,
                   Signature signature,
                   std::vector<Subrecord> subrecords) {
  Record record;
  record.header.signature = signature;
  record.header.form_id = encode_plugin_record_id(key, plugin_form_id_context(plugin));
  record.header.form_version = plugin.header.form_version;
  record.form_key = key;
  record.subrecords = std::move(subrecords);
  return record;
}

bool is_record(const GroupChild& child, Signature signature) {
  const auto* record = std::get_if<Record>(&child);
  return record != nullptr && record->header.signature == signature;
}

std::size_t index_of_first_record(const Group& group, Signature signature) {
  std::size_t index = 0;
  while (index < group.children.size() && !is_record(group.children[index], signature)) ++index;
  return index;
}

std::size_t end_of_leading_records(const Group& group, Signature signature) {
  std::size_t index = 0;
  while (index < group.children.size() && is_record(group.children[index], signature)) ++index;
  return index;
}

void insert_record(Group& group, std::size_t position, Record record) {
  group.children.insert(group.children.begin() + static_cast<std::ptrdiff_t>(position),
                        GroupChild{std::move(record)});
}

Subrecord* unique_or_throw(Record& record, Signature signature) {
  return unique_subrecord(record, signature, [&] {
    throw std::runtime_error("duplicate " + signature.to_string() + " subrecords");
  });
}

void set_required(Record& record, Signature signature, std::vector<std::byte> data) {
  auto* subrecord = unique_or_throw(record, signature);
  if (subrecord == nullptr) {
    throw std::runtime_error(record.header.signature.to_string() + " record is missing " +
                             signature.to_string());
  }
  subrecord->data = std::move(data);
}

void set_or_append(Record& record, Signature signature, std::vector<std::byte> data) {
  if (auto* subrecord = unique_or_throw(record, signature); subrecord != nullptr) {
    subrecord->data = std::move(data);
    return;
  }
  record.subrecords.push_back(Subrecord{signature, std::move(data), false});
}

Group& ensure_adjacent_group(Group& parent,
                             std::size_t record_index,
                             const GroupHeader& wanted) {
  std::optional<std::size_t> found;
  for (std::size_t index = 0; index < parent.children.size(); ++index) {
    const auto* group = std::get_if<Group>(&parent.children[index]);
    if (group == nullptr || !detail::same_group_identity(group->header, wanted)) continue;
    if (found.has_value()) {
      throw std::runtime_error("duplicate dialogue child group");
    }
    found = index;
  }
  if (found.has_value()) {
    if (*found != record_index + 1) {
      throw std::runtime_error("dialogue child group is not adjacent to its record");
    }
    return std::get<Group>(parent.children[*found]);
  }
  Group created;
  created.header = wanted;
  const auto it = parent.children.insert(
      parent.children.begin() + static_cast<std::ptrdiff_t>(record_index + 1),
      GroupChild{std::move(created)});
  return std::get<Group>(*it);
}

std::optional<DialogueAuthorStatus> refusal(const Located& location,
                                            Signature signature,
                                            DialogueAuthorStatus missing) {
  if (!location.has_value() || location->record().header.signature != signature) {
    return missing;
  }
  if (location->record().undecodable) return DialogueAuthorStatus::undecodable;
  return std::nullopt;
}

const Subrecord* quest_link(const Record& record) {
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature == sig_qnam) return &subrecord;
  }
  return nullptr;
}

void commit(Plugin& plugin, Plugin& next) {
  next.original_range.clear();
  next.original_structure_fingerprint = 0;
  plugin = std::move(next);
}

DialogueCreateResult branch_impl(Plugin& plugin,
                                 const FormKey& quest,
                                 const DialogueBranchSpec& spec) {
  if (quest.owner() != plugin.key) return {DialogueAuthorStatus::not_local, {}};
  if (contains_nul(spec.editor_id)) return {DialogueAuthorStatus::invalid_argument, {}};
  auto next = plugin;
  assign_record_form_keys(next);
  auto quest_location = fo4::detail::find_mutable_location(next, quest);
  if (auto refused = refusal(quest_location, sig_qust, DialogueAuthorStatus::quest_missing)) {
    return {*refused, {}};
  }
  if (quest_location->path.size() != 1) {
    throw std::runtime_error("QUST is not a top-level group member");
  }

  const auto key = reserve_local_form_key(next);
  const auto raw_quest = raw_form_id(quest, next);
  auto& quest_children = ensure_adjacent_group(
      *quest_location->path.front(), quest_location->index,
      detail::group_header(GroupType::quest_children, raw_quest));

  std::vector<Subrecord> subrecords;
  if (!spec.editor_id.empty()) {
    subrecords.push_back(Subrecord{sig_edid, encode_zstring(stored_editor_id(spec.editor_id)), false});
  }
  subrecords.push_back(Subrecord{sig_qnam, packed(raw_quest), false});
  subrecords.push_back(Subrecord{sig_tnam, packed(spec.category), false});
  subrecords.push_back(Subrecord{sig_dnam, packed(spec.flags), false});
  subrecords.push_back(Subrecord{sig_snam, packed(std::uint32_t{0}), false});

  insert_record(quest_children, end_of_leading_records(quest_children, sig_dlbr),
                make_record(next, key, sig_dlbr, std::move(subrecords)));
  commit(plugin, next);
  return {DialogueAuthorStatus::ok, key};
}

DialogueCreateResult topic_impl(Plugin& plugin,
                                const FormKey& quest,
                                const DialogueTopicSpec& spec) {
  if (quest.owner() != plugin.key ||
      (spec.branch.has_value() && spec.branch->owner() != plugin.key)) {
    return {DialogueAuthorStatus::not_local, {}};
  }
  if (contains_nul(spec.editor_id) || contains_nul(spec.name) ||
      contains_nul(spec.subtype_name)) {
    return {DialogueAuthorStatus::invalid_argument, {}};
  }
  if (!spec.subtype_name.empty() && spec.subtype_name.size() != 4) {
    return {DialogueAuthorStatus::invalid_argument, {}};
  }
  if (!spec.name.empty() && plugin.header.tes4_flags.is_localized()) {
    return {DialogueAuthorStatus::localized_unsupported, {}};
  }
  auto next = plugin;
  assign_record_form_keys(next);
  auto quest_location = fo4::detail::find_mutable_location(next, quest);
  if (auto refused = refusal(quest_location, sig_qust, DialogueAuthorStatus::quest_missing)) {
    return {*refused, {}};
  }
  if (quest_location->path.size() != 1) {
    throw std::runtime_error("QUST is not a top-level group member");
  }
  if (spec.branch.has_value()) {
    auto branch_location = fo4::detail::find_mutable_location(next, *spec.branch);
    if (auto refused = refusal(branch_location, sig_dlbr, DialogueAuthorStatus::branch_missing)) {
      return {*refused, {}};
    }
    const auto* branch_quest = quest_link(branch_location->record());
    if (branch_quest == nullptr || branch_quest->data != packed(raw_form_id(quest, next))) {
      return {DialogueAuthorStatus::structure_invalid, {}};
    }
  }

  const auto key = reserve_local_form_key(next);
  const auto raw_quest = raw_form_id(quest, next);
  auto& quest_children = ensure_adjacent_group(
      *quest_location->path.front(), quest_location->index,
      detail::group_header(GroupType::quest_children, raw_quest));

  std::vector<Subrecord> subrecords;
  if (!spec.editor_id.empty()) {
    subrecords.push_back(Subrecord{sig_edid, encode_zstring(stored_editor_id(spec.editor_id)), false});
  }
  if (!spec.name.empty()) {
    subrecords.push_back(Subrecord{
        sig_full, encode_zstring(stored_inline_text(spec.name, "topic name")), false});
  }
  subrecords.push_back(Subrecord{sig_pnam, packed(spec.priority), false});
  if (spec.branch.has_value()) {
    subrecords.push_back(Subrecord{sig_bnam, packed(raw_form_id(*spec.branch, next)), false});
  }
  subrecords.push_back(Subrecord{sig_qnam, packed(raw_quest), false});
  if (spec.keyword.has_value()) {
    subrecords.push_back(Subrecord{sig_knam, packed(raw_form_id(*spec.keyword, next)), false});
  }
  subrecords.push_back(Subrecord{
      sig_data, packed(spec.topic_flags, spec.category, spec.subtype), false});
  if (!spec.subtype_name.empty()) {
    subrecords.push_back(Subrecord{sig_snam, raw_bytes(spec.subtype_name), false});
  }
  subrecords.push_back(Subrecord{sig_tifc, packed(std::uint32_t{0}), false});

  insert_record(quest_children, index_of_first_record(quest_children, sig_scen),
                make_record(next, key, sig_dial, std::move(subrecords)));
  commit(plugin, next);
  return {DialogueAuthorStatus::ok, key};
}

DialogueAuthorStatus start_impl(Plugin& plugin, const FormKey& branch, const FormKey& topic) {
  if (branch.owner() != plugin.key || topic.owner() != plugin.key) {
    return DialogueAuthorStatus::not_local;
  }
  auto next = plugin;
  assign_record_form_keys(next);
  auto branch_location = fo4::detail::find_mutable_location(next, branch);
  if (auto refused = refusal(branch_location, sig_dlbr, DialogueAuthorStatus::branch_missing)) {
    return *refused;
  }
  auto topic_location = fo4::detail::find_mutable_location(next, topic);
  if (auto refused = refusal(topic_location, sig_dial, DialogueAuthorStatus::topic_missing)) {
    return *refused;
  }
  const auto* branch_quest = quest_link(branch_location->record());
  const auto* topic_quest = quest_link(topic_location->record());
  if (branch_quest == nullptr || topic_quest == nullptr || branch_quest->data != topic_quest->data) {
    return DialogueAuthorStatus::structure_invalid;
  }

  auto& record = branch_location->record();
  set_required(record, sig_snam, packed(raw_form_id(topic, next)));
  fo4::detail::mark_record_modified(next, record);
  commit(plugin, next);
  return DialogueAuthorStatus::ok;
}

std::vector<Subrecord> response_subrecords(const Plugin& plugin,
                                           const DialogueResponseSpec& response,
                                           bool localized) {
  const auto emotion = response.emotion.has_value() ? raw_form_id(*response.emotion, plugin)
                                                    : k_none_link;
  const auto sound = response.sound.has_value() ? raw_form_id(*response.sound, plugin)
                                                : std::uint32_t{0};
  std::vector<Subrecord> out;
  out.push_back(Subrecord{sig_trda, packed(emotion, response.number, sound, std::uint8_t{0},
                                         response.interrupt_percent,
                                         response.camera_target_alias,
                                         response.camera_location_alias), false});
  out.push_back(Subrecord{sig_nam1, localized ? packed(std::uint32_t{0})
                                            : encode_zstring(stored_inline_text(
                                                  response.text, "response text")), false});
  out.push_back(Subrecord{sig_nam2, encode_zstring(stored_inline_text(
                                      response.script_notes, "script notes")), false});
  out.push_back(Subrecord{sig_nam3, encode_zstring(""), false});
  out.push_back(Subrecord{sig_nam4, encode_zstring(""), false});
  return out;
}

std::optional<DialogueAuthorStatus> response_refusal(const Plugin& plugin,
                                                     const std::vector<DialogueResponseSpec>& responses) {
  for (const auto& response : responses) {
    if (contains_nul(response.text) || contains_nul(response.script_notes)) {
      return DialogueAuthorStatus::invalid_argument;
    }
  }
  if (plugin.header.tes4_flags.is_localized()) {
    for (const auto& response : responses) {
      if (!response.text.empty()) return DialogueAuthorStatus::localized_unsupported;
    }
  }
  return std::nullopt;
}

std::vector<Subrecord> response_run(const Plugin& plugin,
                                    const std::vector<DialogueResponseSpec>& responses) {
  std::vector<Subrecord> out;
  for (const auto& response : responses) {
    auto parts = response_subrecords(plugin, response, plugin.header.tes4_flags.is_localized());
    for (auto& part : parts) out.push_back(std::move(part));
  }
  return out;
}

bool is_response_signature(Signature signature) {
  return signature == sig_trda || signature == sig_nam1 || signature == sig_nam2 ||
         signature == sig_nam3 || signature == sig_nam4 || signature == sig_nam5 ||
         signature == sig_nam6 || signature == sig_nam7 || signature == sig_nam8 ||
         signature == sig_nam9 || signature == sig_snam || signature == sig_lnam ||
         signature == sig_tnam || signature == sig_sraf || signature == sig_wzmd;
}

bool is_condition_signature(Signature signature) {
  return signature == sig_ctda || signature == sig_cis1 || signature == sig_cis2;
}

bool is_after_conditions_signature(Signature signature) {
  return signature == sig_rnam || signature == sig_anam || signature == sig_tsce ||
         signature == sig_intv || signature == sig_alfa || signature == sig_onam ||
         signature == sig_gree || signature == sig_tiqs || signature == sig_nam0 ||
         signature == sig_incc || signature == sig_modq || signature == sig_inam;
}

bool starts_condition_tail(Signature signature) {
  return is_condition_signature(signature) || is_after_conditions_signature(signature);
}

void splice_run(Record& record,
                bool (*in_run)(Signature),
                bool (*starts_tail)(Signature),
                std::vector<Subrecord> block) {
  auto& subrecords = record.subrecords;
  const auto in_run_at = [in_run](const Subrecord& subrecord) {
    return in_run(subrecord.signature);
  };
  const auto tail_at = [starts_tail](const Subrecord& subrecord) {
    return starts_tail(subrecord.signature);
  };
  auto anchor = std::find_if(subrecords.begin(), subrecords.end(), in_run_at);
  if (anchor == subrecords.end()) anchor = std::find_if(subrecords.begin(), subrecords.end(), tail_at);
  std::vector<Subrecord> rebuilt;
  for (auto it = subrecords.begin(); it != anchor; ++it) rebuilt.push_back(std::move(*it));
  for (auto& part : block) rebuilt.push_back(std::move(part));
  for (auto it = anchor; it != subrecords.end(); ++it) {
    if (!in_run(it->signature)) rebuilt.push_back(std::move(*it));
  }
  subrecords = std::move(rebuilt);
}

std::vector<Subrecord> updated_responses(const Plugin& plugin, const Record& record,
                                         const std::vector<DialogueResponseSpec>& responses) {
  std::vector<std::vector<Subrecord>> old;
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature == sig_trda) old.emplace_back();
    if (!old.empty() && is_response_signature(subrecord.signature)) {
      old.back().push_back(subrecord);
    } else if (!old.empty() && starts_condition_tail(subrecord.signature)) {
      break;
    }
  }
  std::vector<Subrecord> result;
  std::vector<bool> used(old.size(), false);
  std::vector<std::optional<std::size_t>> matches(responses.size());
  for (std::size_t i = 0; i < responses.size(); ++i) {
    for (std::size_t j = 0; j < old.size(); ++j) {
      if (old[j].front().data.size() > 4 &&
          std::to_integer<std::uint8_t>(old[j].front().data[4]) == responses[i].number) {
        if (matches[i].has_value() || used[j]) throw std::runtime_error("duplicate response number");
        matches[i] = j;
      }
    }
    if (matches[i].has_value()) used[*matches[i]] = true;
  }
  if (old.size() == responses.size()) {
    for (std::size_t i = 0; i < responses.size(); ++i) {
      if (matches[i].has_value()) continue;
      const auto available = std::find(used.begin(), used.end(), false);
      const auto index = !used[i] ? i : static_cast<std::size_t>(available - used.begin());
      matches[i] = index;
      used[index] = true;
    }
  }
  for (std::size_t i = 0; i < responses.size(); ++i) {
    auto generated = response_subrecords(plugin, responses[i], plugin.header.tes4_flags.is_localized());
    if (!matches[i].has_value()) {
      for (auto& subrecord : generated) result.push_back(std::move(subrecord));
      continue;
    }
    auto block = old[*matches[i]];
    if (block.empty() || block.front().data.size() < generated.front().data.size()) {
      throw std::runtime_error("INFO TRDA is too short");
    }
    auto unknown = block.front().data[9];
    std::copy(generated.front().data.begin(), generated.front().data.end(), block.front().data.begin());
    block.front().data[9] = unknown;
    for (std::size_t field = 1; field <= 2; ++field) {
      auto found = std::find_if(block.begin(), block.end(), [&](const Subrecord& subrecord) {
        return subrecord.signature == generated[field].signature;
      });
      if (found == block.end()) {
        block.insert(block.begin() + static_cast<std::ptrdiff_t>(field), std::move(generated[field]));
      } else if (field != 1 || !plugin.header.tes4_flags.is_localized()) {
        found->data = std::move(generated[field].data);
      }
    }
    for (auto& subrecord : block) result.push_back(std::move(subrecord));
  }
  return result;
}

void set_info_enam(Record& record, const DialogueInfoPatch& patch) {
  auto* enam = unique_or_throw(record, sig_enam);
  if (enam == nullptr) throw std::runtime_error("INFO record is missing ENAM");
  if (enam->data.size() != 4) throw std::runtime_error("INFO ENAM must be exactly 4 bytes");
  std::uint16_t flags = 0;
  std::uint16_t reset_hours = 0;
  std::memcpy(&flags, enam->data.data(), sizeof(flags));
  std::memcpy(&reset_hours, enam->data.data() + sizeof(flags), sizeof(reset_hours));
  enam->data = packed(patch.flags.value_or(flags), patch.reset_hours.value_or(reset_hours));
}

bool is_info_stage_tail_signature(Signature signature) {
  return signature == sig_nam0 || signature == sig_incc || signature == sig_modq || signature == sig_inam;
}

void set_info_tiqs(Record& record, const DialogueInfoPatch& patch) {
  std::uint16_t begin = fo4::forms::k_info_no_parent_stage;
  std::uint16_t end = fo4::forms::k_info_no_parent_stage;
  auto* tiqs = unique_or_throw(record, sig_tiqs);
  if (tiqs != nullptr) {
    if (tiqs->data.size() != 4) throw std::runtime_error("INFO TIQS must be exactly 4 bytes");
    std::memcpy(&begin, tiqs->data.data(), sizeof(begin));
    std::memcpy(&end, tiqs->data.data() + sizeof(begin), sizeof(end));
  }
  begin = patch.set_stage_on_begin.value_or(begin);
  end = patch.set_stage_on_end.value_or(end);
  auto& subrecords = record.subrecords;
  if (begin == fo4::forms::k_info_no_parent_stage && end == fo4::forms::k_info_no_parent_stage) {
    if (tiqs != nullptr) {
      subrecords.erase(std::find_if(subrecords.begin(), subrecords.end(), [tiqs](const Subrecord& subrecord) {
        return &subrecord == tiqs;
      }));
    }
    return;
  }
  if (tiqs != nullptr) {
    tiqs->data = packed(begin, end);
    return;
  }
  const auto position = std::find_if(subrecords.begin(), subrecords.end(), [](const Subrecord& subrecord) {
    return is_info_stage_tail_signature(subrecord.signature);
  });
  subrecords.insert(position, Subrecord{sig_tiqs, packed(begin, end), false});
}

void require_topic_info_path(const fo4::detail::MutableLocation& location) {
  if (location.path.size() != 3 ||
      location.path[2]->header.group_type != static_cast<std::int32_t>(GroupType::topic_children)) {
    throw std::runtime_error("INFO is not in a Topic Children group");
  }
}

DialogueCreateResult info_impl(Plugin& plugin,
                               const FormKey& topic,
                               const DialogueInfoSpec& spec) {
  if (topic.owner() != plugin.key) return {DialogueAuthorStatus::not_local, {}};
  if (auto refused = response_refusal(plugin, spec.responses)) return {*refused, {}};
  auto next = plugin;
  assign_record_form_keys(next);
  auto topic_location = fo4::detail::find_mutable_location(next, topic);
  if (auto refused = refusal(topic_location, sig_dial, DialogueAuthorStatus::topic_missing)) {
    return {*refused, {}};
  }
  if (topic_location->path.size() != 2) {
    throw std::runtime_error("DIAL is not in a Quest Children group");
  }

  const auto key = reserve_local_form_key(next);
  const auto raw_topic = raw_form_id(topic, next);
  auto& quest_children = *topic_location->path[1];
  const auto dial_index = topic_location->index;
  auto& topic_children = ensure_adjacent_group(
      quest_children, dial_index, detail::group_header(GroupType::topic_children, raw_topic));

  std::uint32_t previous = 0;
  if (!topic_children.children.empty()) {
    const auto* last = std::get_if<Record>(&topic_children.children.back());
    if (last == nullptr) {
      throw std::runtime_error("topic child group contains a non-INFO child");
    }
    previous = raw_form_id(last->form_key, next);
  }

  std::vector<Subrecord> subrecords;
  subrecords.push_back(Subrecord{sig_enam, packed(spec.flags, spec.reset_hours), false});
  subrecords.push_back(Subrecord{sig_pnam, packed(previous), false});
  auto responses = response_run(next, spec.responses);
  for (auto& part : responses) subrecords.push_back(std::move(part));
  auto conditions = serialize_ctda_run(spec.conditions);
  for (auto& part : conditions) subrecords.push_back(std::move(part));
  const auto stage_begin = spec.set_stage_on_begin.value_or(fo4::forms::k_info_no_parent_stage);
  const auto stage_end = spec.set_stage_on_end.value_or(fo4::forms::k_info_no_parent_stage);
  if (stage_begin != fo4::forms::k_info_no_parent_stage || stage_end != fo4::forms::k_info_no_parent_stage) {
    subrecords.push_back(Subrecord{sig_tiqs, packed(stage_begin, stage_end), false});
  }
  subrecords.push_back(Subrecord{sig_nam0, encode_zstring(""), false});
  subrecords.push_back(Subrecord{sig_inam, packed(std::uint32_t{1}), false});

  topic_children.children.emplace_back(make_record(next, key, sig_info, std::move(subrecords)));
  auto& dial = std::get<Record>(quest_children.children[dial_index]);
  set_or_append(dial, sig_tifc, packed(static_cast<std::uint32_t>(topic_children.children.size())));
  fo4::detail::mark_record_modified(next, dial);
  commit(plugin, next);
  return {DialogueAuthorStatus::ok, key};
}

DialogueAuthorStatus update_impl(Plugin& plugin,
                                 const FormKey& info,
                                 const DialogueInfoPatch& patch) {
  if (info.owner() != plugin.key) return DialogueAuthorStatus::not_local;
  if (patch.responses.has_value()) {
    if (auto refused = response_refusal(plugin, *patch.responses)) return *refused;
  }
  auto next = plugin;
  assign_record_form_keys(next);
  auto info_location = fo4::detail::find_mutable_location(next, info);
  if (auto refused = refusal(info_location, sig_info, DialogueAuthorStatus::info_missing)) {
    return *refused;
  }
  require_topic_info_path(*info_location);

  auto& record = info_location->record();
  if (patch.flags.has_value() || patch.reset_hours.has_value()) set_info_enam(record, patch);
  if (patch.responses.has_value()) {
    splice_run(record, is_response_signature, starts_condition_tail,
               updated_responses(next, record, *patch.responses));
  }
  if (patch.conditions.has_value()) {
    splice_run(record, is_condition_signature, is_after_conditions_signature,
               serialize_ctda_run(*patch.conditions));
  }
  if (patch.set_stage_on_begin.has_value() || patch.set_stage_on_end.has_value()) {
    set_info_tiqs(record, patch);
  }
  fo4::detail::mark_record_modified(next, record);
  commit(plugin, next);
  return DialogueAuthorStatus::ok;
}

DialogueAuthorStatus remove_impl(Plugin& plugin, const FormKey& info) {
  if (info.owner() != plugin.key) return DialogueAuthorStatus::not_local;
  auto next = plugin;
  assign_record_form_keys(next);
  auto info_location = fo4::detail::find_mutable_location(next, info);
  if (auto refused = refusal(info_location, sig_info, DialogueAuthorStatus::info_missing)) {
    return *refused;
  }
  require_topic_info_path(*info_location);

  auto& quest_children = *info_location->path[1];
  auto& topic_children = *info_location->path[2];
  const auto index = info_location->index;
  auto& removed = std::get<Record>(topic_children.children[index]);
  auto previous = packed(std::uint32_t{0});
  if (const auto* pnam = unique_or_throw(removed, sig_pnam); pnam != nullptr) {
    if (pnam->data.size() != 4) throw std::runtime_error("INFO PNAM must be exactly 4 bytes");
    previous = pnam->data;
  }
  if (index + 1 < topic_children.children.size()) {
    if (auto* following = std::get_if<Record>(&topic_children.children[index + 1])) {
      if (following->header.signature != sig_info) {
        throw std::runtime_error("topic child group contains a non-INFO child");
      }
      if (following->undecodable) return DialogueAuthorStatus::undecodable;
      set_required(*following, sig_pnam, previous);
      fo4::detail::mark_record_modified(next, *following);
    }
  }
  topic_children.children.erase(topic_children.children.begin() +
                                static_cast<std::ptrdiff_t>(index));

  std::size_t topic_index = 0;
  while (topic_index < quest_children.children.size() &&
         std::get_if<Group>(&quest_children.children[topic_index]) != &topic_children) {
    ++topic_index;
  }
  if (topic_index == 0 || topic_index >= quest_children.children.size()) {
    throw std::runtime_error("INFO topic group is not adjacent to a DIAL record");
  }
  auto* dial = std::get_if<Record>(&quest_children.children[topic_index - 1]);
  if (dial == nullptr || dial->header.signature != sig_dial ||
      raw_form_id(dial->form_key, next) != topic_children.header.label_as_u32()) {
    throw std::runtime_error("INFO topic group does not resolve to its parent DIAL");
  }
  if (dial->undecodable) return DialogueAuthorStatus::undecodable;
  set_or_append(*dial, sig_tifc, packed(static_cast<std::uint32_t>(topic_children.children.size())));
  fo4::detail::mark_record_modified(next, *dial);

  if (topic_children.children.empty()) {
    quest_children.children.erase(quest_children.children.begin() +
                                  static_cast<std::ptrdiff_t>(topic_index));
  }
  commit(plugin, next);
  return DialogueAuthorStatus::ok;
}

}

DialogueCreateResult create_dialogue_branch(Plugin& plugin,
                                            const FormKey& quest,
                                            const DialogueBranchSpec& spec) {
  try {
    return branch_impl(plugin, quest, spec);
  } catch (const std::exception&) {
    return {DialogueAuthorStatus::structure_invalid, {}};
  }
}

DialogueCreateResult create_dialogue_topic(Plugin& plugin,
                                           const FormKey& quest,
                                           const DialogueTopicSpec& spec) {
  try {
    return topic_impl(plugin, quest, spec);
  } catch (const std::exception&) {
    return {DialogueAuthorStatus::structure_invalid, {}};
  }
}

DialogueAuthorStatus set_dialogue_branch_start(Plugin& plugin,
                                               const FormKey& branch,
                                               const FormKey& topic) {
  try {
    return start_impl(plugin, branch, topic);
  } catch (const std::exception&) {
    return DialogueAuthorStatus::structure_invalid;
  }
}

DialogueCreateResult create_dialogue_info(Plugin& plugin,
                                          const FormKey& topic,
                                          const DialogueInfoSpec& spec) {
  try {
    return info_impl(plugin, topic, spec);
  } catch (const std::exception&) {
    return {DialogueAuthorStatus::structure_invalid, {}};
  }
}

DialogueAuthorStatus update_dialogue_info(Plugin& plugin,
                                          const FormKey& info,
                                          const DialogueInfoPatch& patch) {
  try {
    return update_impl(plugin, info, patch);
  } catch (const std::exception&) {
    return DialogueAuthorStatus::structure_invalid;
  }
}

DialogueAuthorStatus update_dialogue_info(Plugin& plugin,
                                          const FormKey& info,
                                          const DialogueInfoSpec& spec) {
  return update_dialogue_info(plugin, info,
                              DialogueInfoPatch{spec.flags, spec.reset_hours, spec.responses, spec.conditions,
                                                spec.set_stage_on_begin, spec.set_stage_on_end});
}

DialogueAuthorStatus remove_dialogue_info(Plugin& plugin, const FormKey& info) {
  try {
    return remove_impl(plugin, info);
  } catch (const std::exception&) {
    return DialogueAuthorStatus::structure_invalid;
  }
}

}
