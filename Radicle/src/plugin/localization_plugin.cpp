#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/copy_localization.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/localization/strings.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/schema/localized_fields.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>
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
      if (!is_localized_text(record, subrecord)) continue;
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

std::vector<std::byte> string_id_payload(std::uint32_t id) {
  std::vector<std::byte> payload(sizeof(id));
  std::memcpy(payload.data(), &id, sizeof(id));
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

  auto staged = plugin;
  auto staged_tables = tables;
  bool unconvertible = false;
  std::vector<Target> targets;
  for_each_localized_subrecord(staged, [&](Record& record, Subrecord& subrecord) {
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
    const auto id = localization::add_string(localization::table_for(staged_tables, kind), target.text);
    if (id == 0) ++result.empty_text;
    target.subrecord->data = string_id_payload(id);
    detail::mark_record_modified(staged, *target.record);
    ++result.converted;
  }

  plugin = set_plugin_localized_flag(std::move(staged), true);
  tables = std::move(staged_tables);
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
    std::vector<std::byte> payload;
    bool empty = false;
    status = resolve_string_payload(record, subrecord, &tables, payload, empty);
    if (status != PluginLocalizationStatus::converted) return;
    if (empty) ++empty_text;
    targets.push_back(Target{&record, &subrecord, {}, std::move(payload)});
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
                                                 localization::LocalizedStringTable& table,
                                                 std::uint32_t above) {
  const auto target = localized_target(plugin, record_key, subrecord_signature, index, text, table);
  if (target.status != LocalizedValueStatus::updated) return target.status;
  const auto current = stored_id(*target.payload);
  const auto* existing = current == 0 ? nullptr : localization::find_string(table, current);
  if (existing != nullptr && std::ranges::equal(existing->text, std::as_bytes(std::span(text)))) {
    return LocalizedValueStatus::unchanged;
  }
  const auto id = localization::add_string(table, text, above);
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
  if (status == LocalizedValueStatus::updated || status == LocalizedValueStatus::unchanged) {
    out_id = stored_id(*target.payload);
  }
  return status;
}

}
