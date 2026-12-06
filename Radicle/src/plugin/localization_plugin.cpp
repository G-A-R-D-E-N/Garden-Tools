#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/localization/strings.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/plugin/localized_flag.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/field_address.hpp"
#include "fo4/schema/scalar.hpp"
#include "fo4/schema/record_constraints.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <format>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace fo4 {
namespace {

struct Target {
  Record* record{nullptr};
  Subrecord* subrecord{nullptr};
  std::string_view text;
  std::vector<std::byte> payload;
};

template <class Fn>
void for_each_localized_subrecord(Plugin& plugin, Fn&& fn) {
  visit_records(plugin, [&](Record& record) {
    if (record.header.signature == sig_tes4) return;
    for (auto& subrecord : record.subrecords) {
      if (!schema::is_localized_field(record.header.signature, subrecord.signature)) continue;
      fn(record, subrecord);
    }
  });
}

std::optional<std::string_view> inline_text(std::span<const std::byte> payload) {
  if (payload.empty() || payload.back() != std::byte{0}) return std::nullopt;
  if (std::find(payload.begin(), payload.end() - 1, std::byte{0}) != payload.end() - 1) {
    return std::nullopt;
  }
  return std::string_view(reinterpret_cast<const char*>(payload.data()), payload.size() - 1);
}

std::optional<std::uint32_t> payload_string_id(std::span<const std::byte> payload) {
  if (payload.size() != sizeof(std::uint32_t)) return std::nullopt;
  std::uint32_t id = 0;
  std::memcpy(&id, payload.data(), sizeof(id));
  return id;
}

std::vector<std::byte> string_id_payload(std::uint32_t id) {
  std::vector<std::byte> payload(sizeof(id));
  std::memcpy(payload.data(), &id, sizeof(id));
  return payload;
}

std::vector<std::byte> text_payload(const std::vector<std::byte>& text) {
  std::vector<std::byte> payload = text;
  payload.push_back(std::byte{0});
  return payload;
}

PluginLocalizationResult failed(PluginLocalizationStatus status) {
  PluginLocalizationResult result;
  result.status = status;
  return result;
}

}

PluginLocalizationResult localize_plugin(Plugin& plugin,
                                         localization::LocalizationTables& tables) {
  if (plugin.header.tes4_flags.is_localized()) {
    return failed(PluginLocalizationStatus::already_localized);
  }
  detail::require_plugin_decodable(plugin, "localize the plugin");

  bool unconvertible = false;
  std::vector<Target> targets;
  for_each_localized_subrecord(plugin, [&](Record& record, Subrecord& subrecord) {
    const auto text = inline_text(subrecord.data);
    if (!text.has_value()) {
      unconvertible = true;
      return;
    }
    targets.push_back(Target{&record, &subrecord, *text, {}});
  });
  if (unconvertible) return failed(PluginLocalizationStatus::unconvertible_field);

  PluginLocalizationResult result;
  for (auto& target : targets) {
    const auto kind = localization::string_table_kind(target.record->header.signature,
                                                      target.subrecord->signature);
    const auto id = localization::add_string(localization::table_for(tables, kind), target.text);
    if (id == 0) ++result.empty_text;
    target.subrecord->data = string_id_payload(id);
    detail::mark_record_modified(plugin, *target.record);
    ++result.converted;
  }

  plugin = set_plugin_localized_flag(std::move(plugin), true);
  return result;
}

PluginLocalizationResult delocalize_plugin(Plugin& plugin,
                                           localization::LocalizationTables& tables) {
  if (!plugin.header.tes4_flags.is_localized()) {
    return failed(PluginLocalizationStatus::not_localized);
  }
  detail::require_plugin_decodable(plugin, "delocalize the plugin");

  PluginLocalizationStatus status = PluginLocalizationStatus::converted;
  std::size_t empty_text = 0;
  std::vector<Target> targets;
  for_each_localized_subrecord(plugin, [&](Record& record, Subrecord& subrecord) {
    if (status != PluginLocalizationStatus::converted) return;
    const auto id = payload_string_id(subrecord.data);
    if (!id.has_value()) {
      status = PluginLocalizationStatus::unconvertible_field;
      return;
    }
    if (*id == 0) {
      ++empty_text;
      targets.push_back(Target{&record, &subrecord, {}, text_payload({})});
      return;
    }
    const auto kind = localization::string_table_kind(record.header.signature, subrecord.signature);
    const auto* entry = localization::find_string(localization::table_for(tables, kind), *id);
    if (entry == nullptr) {
      status = PluginLocalizationStatus::unresolved_string_id;
      return;
    }
    targets.push_back(Target{&record, &subrecord, {}, text_payload(entry->text)});
  });
  if (status != PluginLocalizationStatus::converted) return failed(status);

  PluginLocalizationResult result;
  result.empty_text = empty_text;
  for (auto& target : targets) {
    target.subrecord->data = std::move(target.payload);
    detail::mark_record_modified(plugin, *target.record);
    ++result.converted;
  }

  plugin = set_plugin_localized_flag(std::move(plugin), false);
  return result;
}

}

namespace fo4 {
namespace {

using detail::find_mutable_record;
using detail::mark_record_modified;

std::vector<std::byte>* localized_payload(Record& record,
                                         Signature signature,
                                         std::size_t index) {
  std::size_t ordinal = 0;
  for (auto& subrecord : record.subrecords) {
    if (subrecord.signature != signature) continue;
    if (ordinal == index) return &subrecord.data;
    ++ordinal;
  }
  return nullptr;
}

std::array<std::byte, 4> encoded_string_id(std::uint32_t id) {
  std::array<std::byte, 4> out{};
  std::memcpy(out.data(), &id, out.size());
  return out;
}

}

namespace {

struct LocalizedTarget {
  Record* record{nullptr};
  std::vector<std::byte>* payload{nullptr};
  LocalizedValueStatus status{LocalizedValueStatus::updated};
};

LocalizedTarget localized_target(Plugin& plugin, const FormKey& record_key, Signature subrecord_signature,
                                 std::size_t index, std::string_view text,
                                 const localization::LocalizedStringTable& table) {
  if (!plugin.header.tes4_flags.is_localized()) return {nullptr, nullptr, LocalizedValueStatus::plugin_not_localized};
  assign_record_form_keys(plugin);
  auto* record = find_mutable_record(plugin, record_key);
  if (record == nullptr) return {nullptr, nullptr, LocalizedValueStatus::record_missing};
  if (!schema::is_localized_field(record->header.signature, subrecord_signature)) {
    return {record, nullptr, LocalizedValueStatus::field_not_localized};
  }
  auto* payload = localized_payload(*record, subrecord_signature, index);
  if (payload == nullptr) return {record, nullptr, LocalizedValueStatus::subrecord_missing};
  if (payload->size() != 4) return {record, payload, LocalizedValueStatus::payload_not_an_id};
  if (text.empty()) return {record, payload, LocalizedValueStatus::empty_text};
  if (table.kind != localization::string_table_kind(record->header.signature, subrecord_signature)) {
    return {record, payload, LocalizedValueStatus::table_kind_mismatch};
  }
  return {record, payload, LocalizedValueStatus::updated};
}

std::uint32_t stored_id(const std::vector<std::byte>& payload) {
  std::uint32_t id = 0;
  std::memcpy(&id, payload.data(), sizeof(id));
  return id;
}

}

LocalizedValueStatus add_record_localized_string(Plugin& plugin,
                                                 const FormKey& record_key,
                                                 Signature subrecord_signature,
                                                 std::size_t index,
                                                 std::string_view text,
                                                 localization::LocalizedStringTable& table) {
  const auto target = localized_target(plugin, record_key, subrecord_signature, index, text, table);
  if (target.status != LocalizedValueStatus::updated) return target.status;
  const auto id = localization::add_string(table, text);
  if (id == 0) return LocalizedValueStatus::empty_text;

  const auto encoded = encoded_string_id(id);
  if (std::equal(target.payload->begin(), target.payload->end(), encoded.begin(), encoded.end())) {
    return LocalizedValueStatus::updated;
  }
  std::copy(encoded.begin(), encoded.end(), target.payload->begin());
  mark_record_modified(plugin, *target.record);
  return LocalizedValueStatus::updated;
}

LocalizedValueStatus set_record_localized_text(Plugin& plugin,
                                               const FormKey& record_key,
                                               Signature subrecord_signature,
                                               std::size_t index,
                                               std::string_view text,
                                               localization::LocalizedStringTable& table,
                                               std::uint32_t& out_id) {
  out_id = 0;
  const auto target = localized_target(plugin, record_key, subrecord_signature, index, text, table);
  if (target.status != LocalizedValueStatus::updated) return target.status;
  const auto current = stored_id(*target.payload);
  const auto* existing = current == 0 ? nullptr : localization::find_string(table, current);
  bool shared = false;
  if (existing != nullptr) {
    for_each_localized_subrecord(plugin, [&](Record& record, Subrecord& subrecord) {
      shared = shared || (&subrecord.data != target.payload && subrecord.data.size() == 4 &&
                          localization::string_table_kind(record.header.signature, subrecord.signature) == table.kind &&
                          stored_id(subrecord.data) == current);
    });
  }
  if (existing != nullptr && !shared) {
    const auto previous = existing->text;
    localization::set_string(table, current, text);
    out_id = current;
    return localization::find_string(table, current)->text == previous ? LocalizedValueStatus::unchanged
                                                                        : LocalizedValueStatus::updated;
  }
  const auto status = add_record_localized_string(plugin, record_key, subrecord_signature, index, text, table);
  if (status == LocalizedValueStatus::updated) out_id = stored_id(*target.payload);
  return status;
}

}

namespace fo4 {
namespace {

bool inline_shaped(std::span<const std::byte> data) {
  return data.size() == 4 && data[3] == std::byte{0} && data[0] != std::byte{0} &&
         data[1] != std::byte{0} && data[2] != std::byte{0};
}

bool conflicts(std::span<const std::byte> data, bool localized) {
  if (localized) return data.size() != 4 || inline_shaped(data);
  return data.size() == 4;
}

}

LocalizedFlagCheck check_localized_flag_change(const Plugin& plugin, bool localized) {
  const auto conflict = localized ? LocalizedFlagConflict::inline_text : LocalizedFlagConflict::string_id;
  for (const auto* record : collect_records(plugin)) {
    const auto flagged = [&](const Record& at) {
      return LocalizedFlagCheck{conflict, at.form_key};
    };
    if (record->undecodable) return LocalizedFlagCheck{LocalizedFlagConflict::undecodable_record, record->form_key};
    for (const auto& row : record->subrecords) {
      if (!schema::is_localized_field(record->header.signature, row.signature)) continue;
      if (conflicts(row.data, localized)) return flagged(*record);
    }
    for (const auto& field : schema::scalar_fields(record->header.signature)) {
      if (!field.scalar.localized || field.scalar.storage != schema::ScalarStorage::zstring) continue;
      const auto resolved =
          schema::resolve_field_slots(*record, schema::scalar_field_shape(field.scalar), field.scalar.address);
      for (const auto& slot : resolved.slots) {
        if (!slot.valid) continue;
        if (conflicts(record->subrecords[slot.subrecord].data, localized)) return flagged(*record);
      }
    }
  }
  return {};
}

bool strings_folder_present(const std::filesystem::path& plugin_path) {
  if (plugin_path.parent_path().empty()) return false;
  std::error_code ec;
  return std::filesystem::is_directory(plugin_path.parent_path() / "Strings", ec);
}

}

namespace fo4 {
namespace {

using detail::mark_record_modified;
using Rules = std::span<const schema::SubrecordAuthoringConstraint>;

std::optional<std::size_t> rule_index(Rules rules, Signature signature) {
  for (std::size_t index = 0; index < rules.size(); ++index) {
    if (rules[index].signature == signature) return index;
  }
  return std::nullopt;
}

struct TemplateRun {
  std::size_t begin{0};
  std::size_t end{0};
  bool terminated{false};

  bool contains(std::size_t index) const noexcept { return index >= begin && index < end; }
};

TemplateRun template_run(const Record& record) {
  const auto size = record.subrecords.size();
  for (std::size_t index = 0; index < size; ++index) {
    if (record.subrecords[index].signature != sig_obte) continue;
    for (std::size_t stop = index + 1; stop < size; ++stop) {
      if (record.subrecords[stop].signature == sig_stop) return {index, stop + 1, true};
    }
    return {index, size, false};
  }
  return {size, size, true};
}

std::optional<std::size_t> header_full(const Record& record, const TemplateRun& run) {
  for (std::size_t index = 0; index < record.subrecords.size(); ++index) {
    if (!run.contains(index) && record.subrecords[index].signature == sig_full) return index;
  }
  return std::nullopt;
}

std::size_t insertion_point(const Record& record, Rules rules, std::size_t full_rule) {
  std::size_t position = 0;
  for (std::size_t index = 0; index < record.subrecords.size(); ++index) {
    const auto rule = rule_index(rules, record.subrecords[index].signature);
    if (rule.has_value() && *rule < full_rule) position = index + 1;
  }
  return position;
}

bool has_unlisted_header_row(const Record& record, Rules rules) {
  for (const auto& subrecord : record.subrecords) {
    if (!rule_index(rules, subrecord.signature).has_value()) return true;
  }
  return false;
}

bool existing_readable(const Plugin& plugin, const Record& record, const Subrecord& subrecord) {
  if (plugin.header.tes4_flags.is_localized() && schema::is_localized_field(record.header.signature, sig_full)) {
    return subrecord.data.size() == 4;
  }
  try {
    static_cast<void>(schema::read_localized_string(plugin, record.header.signature, sig_full, subrecord));
    return true;
  } catch (const std::exception&) {
    return false;
  }
}

std::optional<std::size_t> insertion_position(const Record& record, Rules rules, std::size_t full_rule,
                                              const TemplateRun& run) {
  if (rules[full_rule].coupled) return std::nullopt;
  if (record.header.signature == sig_lctn && has_unlisted_header_row(record, rules)) return std::nullopt;
  const auto position = insertion_point(record, rules, full_rule);
  if (!run.terminated && position > run.begin) return std::nullopt;
  return position;
}

std::optional<std::size_t> full_rule_index(Signature signature, Rules& rules) {
  const auto constraint = schema::record_authoring_constraint(signature);
  if (!constraint.has_value()) return std::nullopt;
  rules = schema::authoring_subrecords(*constraint);
  return rule_index(rules, sig_full);
}

}

RecordNameStatus set_record_full_name(Plugin& plugin,
                                      const FormKey& record_key,
                                      const schema::LocalizedString& name,
                                      CarriedStringId carried) {
  auto* record = detail::locate_mutable_record(plugin, record_key);
  if (record == nullptr) return RecordNameStatus::record_missing;
  const auto signature = record->header.signature;
  Rules rules;
  const auto full_rule = full_rule_index(signature, rules);
  if (!full_rule.has_value()) return RecordNameStatus::not_named_type;

  const bool id_form = plugin.header.tes4_flags.is_localized() && schema::is_localized_field(signature, sig_full);
  if (name.id.has_value() != id_form) return RecordNameStatus::form_mismatch;
  if (name.raw_id.has_value()) return RecordNameStatus::invalid_name;
  if (!id_form && name.inline_text().find('\0') != std::string::npos) return RecordNameStatus::invalid_name;
  const auto encoded = schema::write_localized_string(name);

  const Record& view = *record;
  const auto run = template_run(view);
  if (const auto existing = header_full(view, run)) {
    const bool carried_id = carried == CarriedStringId::replace && !id_form && view.subrecords[*existing].data.size() == 4;
    if (!carried_id && !existing_readable(plugin, view, view.subrecords[*existing])) return RecordNameStatus::opaque_existing;
    if (view.subrecords[*existing].data == encoded) return RecordNameStatus::unchanged;
    record->subrecords[*existing].data = encoded;
    mark_record_modified(plugin, *record);
    return RecordNameStatus::updated;
  }
  const auto position = insertion_position(view, rules, *full_rule, run);
  if (!position.has_value()) return RecordNameStatus::not_insertable;
  record->subrecords.insert(record->subrecords.begin() + static_cast<std::ptrdiff_t>(*position),
                            Subrecord{sig_full, encoded, false});
  mark_record_modified(plugin, *record);
  return RecordNameStatus::updated;
}

RecordFullName record_full_name(const Plugin& plugin, const Record& record) {
  RecordFullName out;
  const auto signature = record.header.signature;
  Rules rules;
  const auto full_rule = full_rule_index(signature, rules);
  if (!full_rule.has_value()) return out;
  const auto run = template_run(record);
  if (const auto existing = header_full(record, run)) {
    const auto& subrecord = record.subrecords[*existing];
    if (!existing_readable(plugin, record, subrecord)) {
      out.state = RecordNameState::opaque;
      return out;
    }
    out.state = RecordNameState::present;
    out.value = schema::read_localized_string(plugin, signature, sig_full, subrecord);
    return out;
  }
  out.state = insertion_position(record, rules, *full_rule, run).has_value() ? RecordNameState::absent
                                                                              : RecordNameState::absent_not_insertable;
  return out;
}

}

namespace fo4 {
namespace {

std::string stored_tes4_text(std::string_view utf8, std::string_view field) {
  if (utf8.find('\0') != std::string_view::npos) {
    throw std::invalid_argument(std::string(field) + " contains an embedded NUL");
  }
  const auto stored = text::utf8_to_windows1252(utf8);
  if (!stored) {
    throw std::invalid_argument(std::string(field) +
                                " is not valid UTF-8 text representable in Windows-1252");
  }
  return *stored;
}

void clear_tes4_original_bytes(Plugin& plugin) {
  plugin.original_range.clear();
  plugin.tes4.original_range.clear();
}

Subrecord zstring_subrecord(Signature signature, std::string_view stored) {
  Subrecord sub;
  sub.signature = signature;
  sub.data.reserve(stored.size() + 1);
  for (const char ch : stored) {
    sub.data.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  }
  sub.data.push_back(std::byte{0});
  return sub;
}

bool precedes_tes4_text(const Subrecord& sub, Signature signature) {
  if (sub.signature == sig_hedr || sub.signature == sig_ofst || sub.signature == sig_dele) {
    return true;
  }
  return signature == sig_snam && sub.signature == sig_cnam;
}

void set_tes4_zstring(Record& tes4, Signature signature, std::string_view stored) {
  auto& subrecords = tes4.subrecords;
  const auto existing = std::find_if(subrecords.begin(), subrecords.end(),
                                     [&](const Subrecord& sub) { return sub.signature == signature; });
  if (existing != subrecords.end()) {
    existing->data = zstring_subrecord(signature, stored).data;
    return;
  }
  const auto position = std::find_if_not(subrecords.begin(), subrecords.end(), [&](const Subrecord& sub) {
    return precedes_tes4_text(sub, signature);
  });
  subrecords.insert(position, zstring_subrecord(signature, stored));
}

}

Plugin set_plugin_light_flag(Plugin plugin, bool light) {
  assign_record_form_keys(plugin);
  if (light) {
    const auto lowest = allows_hardcoded_range(plugin) ? k_first_light_local_id : k_first_full_local_id;
    for (const auto* record : collect_records(plugin)) {
      if (record->header.signature == sig_tes4 || record->form_key.owner() != plugin.key) {
        continue;
      }
      const auto local = record->form_key.local().value();
      if (local < lowest || local > k_light_local_mask) {
        throw FormIdError(std::format(
            "plugin cannot be flagged light while owned FormIDs fall outside 0x{:03X}-0xFFF",
            lowest));
      }
    }
    if (const auto lowered = lowered_light_next_form_id(plugin)) {
      set_hedr_next_form_id(plugin, *lowered);
    }
  }

  const auto current = plugin.tes4.header.flags.value();
  const auto next = light
      ? (current | RecordFlags::small_file)
      : (current & ~RecordFlags::small_file);

  plugin.tes4.header.flags = RecordFlags{next};
  plugin.header.tes4_flags = plugin.tes4.header.flags;

  plugin.original_range.clear();
  plugin.tes4.original_range.clear();
  return plugin;
}

Plugin set_plugin_master_flag(Plugin plugin, bool master) {
  const auto current = plugin.tes4.header.flags.value();
  const auto next = master
      ? (current | RecordFlags::master)
      : (current & ~RecordFlags::master);

  plugin.tes4.header.flags = RecordFlags{next};
  plugin.header.tes4_flags = plugin.tes4.header.flags;
  clear_tes4_original_bytes(plugin);
  return plugin;
}

Plugin set_plugin_localized_flag(Plugin plugin, bool localized) {
  const auto current = plugin.tes4.header.flags.value();
  const auto next = localized
      ? (current | RecordFlags::localized)
      : (current & ~RecordFlags::localized);

  plugin.tes4.header.flags = RecordFlags{next};
  plugin.header.tes4_flags = plugin.tes4.header.flags;
  clear_tes4_original_bytes(plugin);
  return plugin;
}

Plugin set_plugin_author(Plugin plugin, std::string_view author) {
  const auto stored = stored_tes4_text(author, "author");
  set_tes4_zstring(plugin.tes4, sig_cnam, stored);
  plugin.header.author = stored;
  clear_tes4_original_bytes(plugin);
  return plugin;
}

Plugin set_plugin_description(Plugin plugin, std::string_view description) {
  const auto stored = stored_tes4_text(description, "description");
  if (stored.empty()) {
    std::erase_if(static_cast<std::vector<Subrecord>&>(plugin.tes4.subrecords),
                  [](const Subrecord& sub) { return sub.signature == sig_snam; });
  } else {
    set_tes4_zstring(plugin.tes4, sig_snam, stored);
  }
  plugin.header.description = stored;
  clear_tes4_original_bytes(plugin);
  return plugin;
}

}
