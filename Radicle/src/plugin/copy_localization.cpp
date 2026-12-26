#include "fo4/plugin/copy_localization.hpp"
#include "fo4/localization/strings.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/schema/scalar.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fo4 {
namespace {

thread_local bool g_copy_active = false;
thread_local bool g_text_required = false;
thread_local const localization::LocalizationTables* g_copy_tables = nullptr;
thread_local std::shared_ptr<const CopyStringTables> g_provided;
thread_local const std::string* g_unreadable = nullptr;
// Constraint: both set only under CopiedTextRequired with a localized destination.
thread_local const Plugin* g_id_source = nullptr;
thread_local const Plugin* g_id_destination = nullptr;
// Constraint: entries point into the source tables, so the outermost scope clears this before they can change.
thread_local std::unordered_map<const localization::LocalizedStringTable*,
                                std::unordered_map<std::uint32_t, const localization::LocalizedStringEntry*>>
    g_index;

const localization::LocalizationTables* provided_tables(const PluginKey& source) {
  if (!g_provided) return nullptr;
  const auto found = g_provided->tables.find(source);
  return found == g_provided->tables.end() ? nullptr : &found->second;
}

const std::string* provided_unreadable(const PluginKey& source) {
  if (!g_provided) return nullptr;
  const auto found = g_provided->unreadable.find(source);
  return found == g_provided->unreadable.end() ? nullptr : &found->second;
}

const localization::LocalizedStringEntry* lookup_string(const localization::LocalizedStringTable& table,
                                                        std::uint32_t id) {
  if (!g_copy_active) return localization::find_string(table, id);
  const auto [rows, fresh] = g_index.try_emplace(&table);
  if (fresh) {
    for (const auto& entry : table.entries) rows->second.try_emplace(entry.id, &entry);
  }
  const auto found = rows->second.find(id);
  return found == rows->second.end() ? nullptr : found->second;
}

std::optional<std::uint32_t> payload_string_id(std::span<const std::byte> payload) {
  if (payload.size() != sizeof(std::uint32_t)) return std::nullopt;
  std::uint32_t id = 0;
  std::memcpy(&id, payload.data(), sizeof(id));
  return id;
}

std::vector<std::byte> text_payload(const std::vector<std::byte>& text) {
  std::vector<std::byte> payload = text;
  payload.push_back(std::byte{0});
  return payload;
}

void resolve_in_context(const Record& context, Subrecord& subrecord, const localization::LocalizationTables* tables) {
  std::vector<std::byte> payload;
  bool empty = false;
  const auto status = resolve_string_payload(context, subrecord, tables, payload, empty);
  if (status == PluginLocalizationStatus::unconvertible_field) {
    throw CopyLocalizationError(std::format("{} {} is not a localized string id",
                                            context.header.signature.view(), subrecord.signature.view()));
  }
  if (status == PluginLocalizationStatus::unresolved_string_id) {
    if (tables == nullptr) {
      throw CopyLocalizationTablesMissing(std::format(
          "{} {} needs the source string tables; {}", context.header.signature.view(), subrecord.signature.view(),
          g_unreadable != nullptr ? std::string_view(*g_unreadable) : "load them before copying"));
    }
    throw CopyLocalizationError(std::format("{} {} string id {} has no text in the source strings",
                                            context.header.signature.view(), subrecord.signature.view(),
                                            *payload_string_id(subrecord.data)));
  }
  subrecord.data = std::move(payload);
}

bool rewrite_localized_text(Record& record, const localization::LocalizationTables* tables) {
  bool changed = false;
  for (auto& subrecord : record.subrecords) {
    if (!is_localized_text(record, subrecord)) continue;
    resolve_in_context(record, subrecord, tables);
    changed = true;
  }
  if (!changed) return false;
  record.raw_compressed.reset();
  record.original_range.clear();
  record.header.data_size = 0;
  record.uncompressed_size = 0;
  return true;
}

// Constraint: an all-zero ID from a localized source names no string, so it needs no tables.
bool carries_text(const Record& record, bool source_holds_ids) {
  return std::ranges::any_of(record.subrecords, [&](const Subrecord& subrecord) {
    if (!is_localized_text(record, subrecord)) return false;
    return !source_holds_ids ||
           std::ranges::any_of(subrecord.data, [](std::byte value) { return value != std::byte{0}; });
  });
}

}  // namespace

bool is_localized_text(const Record& record, const Subrecord& subrecord) {
  if (schema::is_localized_field(record.header.signature, subrecord.signature)) return true;
  for (const auto& field : schema::scalar_fields(record.header.signature)) {
    if (field.scalar.subrecord == subrecord.signature && field.scalar.localized &&
        field.scalar.storage == schema::ScalarStorage::zstring &&
        schema::discriminator_guarded(field.scalar.address.when) &&
        schema::record_discriminator_matches(record, field.scalar.address.when)) {
      return true;
    }
  }
  return false;
}

PluginLocalizationStatus resolve_string_payload(const Record& record,
                                                const Subrecord& subrecord,
                                                const localization::LocalizationTables* tables,
                                                std::vector<std::byte>& payload,
                                                bool& empty) {
  const auto id = payload_string_id(subrecord.data);
  if (!id.has_value()) return PluginLocalizationStatus::unconvertible_field;
  empty = *id == 0;
  if (empty) {
    payload = text_payload({});
    return PluginLocalizationStatus::converted;
  }
  if (tables == nullptr) return PluginLocalizationStatus::unresolved_string_id;
  const auto kind = localization::string_table_kind(record.header.signature, subrecord.signature);
  const auto* entry = lookup_string(localization::table_for(*tables, kind), *id);
  if (entry == nullptr) return PluginLocalizationStatus::unresolved_string_id;
  payload = text_payload(entry->text);
  return PluginLocalizationStatus::converted;
}

CopiedTextRequired::CopiedTextRequired() : previous_(g_text_required) { g_text_required = true; }

CopiedTextRequired::~CopiedTextRequired() { g_text_required = previous_; }

CopyLocalizationScope::CopyLocalizationScope(const Plugin& source,
                                             const Plugin& destination,
                                             const localization::LocalizationTables* tables)
    : previous_active_(g_copy_active), previous_required_(g_text_required), previous_tables_(g_copy_tables),
      previous_unreadable_(g_unreadable), previous_source_(g_id_source), previous_destination_(g_id_destination) {
  const bool ids_required = g_text_required && destination.header.tes4_flags.is_localized();
  g_id_source = ids_required ? &source : nullptr;
  g_id_destination = ids_required ? &destination : nullptr;
  g_copy_tables = tables != nullptr ? tables : provided_tables(source.key);
  g_unreadable = provided_unreadable(source.key);
  g_copy_active = (g_copy_tables != nullptr || g_text_required) && source.header.tes4_flags.is_localized() &&
                  !destination.header.tes4_flags.is_localized();
}

CopyLocalizationScope::CopyLocalizationScope()
    : previous_active_(g_copy_active), previous_required_(g_text_required), previous_tables_(g_copy_tables),
      previous_unreadable_(g_unreadable), previous_source_(g_id_source), previous_destination_(g_id_destination) {
  g_id_source = nullptr;
  g_id_destination = nullptr;
  g_copy_active = false;
  g_text_required = false;
  g_copy_tables = nullptr;
}

CopyLocalizationScope::~CopyLocalizationScope() {
  if (!previous_active_ && !g_provided) g_index.clear();
  g_copy_active = previous_active_;
  g_text_required = previous_required_;
  g_copy_tables = previous_tables_;
  g_unreadable = previous_unreadable_;
  g_id_source = previous_source_;
  g_id_destination = previous_destination_;
}

ProvidedCopyStrings::ProvidedCopyStrings(std::shared_ptr<const CopyStringTables> tables)
    : previous_(std::exchange(g_provided, std::move(tables))) {}

ProvidedCopyStrings::~ProvidedCopyStrings() {
  g_index.clear();
  g_provided = std::move(previous_);
}

FormLinkTypeLookup without_copy_conversion(FormLinkTypeLookup lookup) {
  if (!lookup) return lookup;
  return [lookup = std::move(lookup)](const FormKey& key) {
    const CopyLocalizationScope suspended;
    return lookup(key);
  };
}

void resolve_localized_text(const Record& context,
                            Subrecord& subrecord,
                            const localization::LocalizationTables& tables) {
  resolve_in_context(context, subrecord, &tables);
}

bool resolve_copied_localized_text(Record& record) {
  // Constraint: with a localized destination carry_copied_text only throws or leaves the record as it is.
  if (g_id_destination != nullptr) carry_copied_text(*g_id_source, *g_id_destination, record);
  return g_copy_active && rewrite_localized_text(record, g_copy_tables);
}

void carry_copied_text(const Plugin& source, const Plugin& destination, Record& record) {
  const bool source_holds_ids = source.header.tes4_flags.is_localized();
  const bool destination_holds_ids = destination.header.tes4_flags.is_localized();
  if (!source_holds_ids && !destination_holds_ids) return;
  if (source_holds_ids && destination_holds_ids && source.key == destination.key) return;
  const bool needs_text = carries_text(record, source_holds_ids);
  if (destination_holds_ids) {
    if (!needs_text) return;
    throw CopyLocalizationError(std::format("{} text cannot be copied into localized {}",
                                            record.header.signature.view(), destination.key.filename()));
  }
  const auto* tables = g_copy_tables != nullptr ? g_copy_tables : provided_tables(source.key);
  std::optional<localization::LocalizationTables> own;
  if (tables == nullptr && needs_text && !g_text_required) {
    own = load_copy_source_tables(source);
    if (own) tables = &*own;
  }
  // Constraint: suspended so lookups never index `own`, which an outer scope would outlive.
  const CopyLocalizationScope suspended;
  g_unreadable = provided_unreadable(source.key);
  rewrite_localized_text(record, tables);
}

}  // namespace fo4
