#include "c_api_localization_internal.hpp"

#include "../core/c_api_internal.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/text/encoding.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace radicle_c_detail;
namespace loc = fo4::localization;

std::optional<loc::StringTableKind> kind_of(radicle_string_source source) {
  switch (source) {
    case RADICLE_STRING_SOURCE_NORMAL: return loc::StringTableKind::strings;
    case RADICLE_STRING_SOURCE_DL: return loc::StringTableKind::dlstrings;
    case RADICLE_STRING_SOURCE_IL: return loc::StringTableKind::ilstrings;
  }
  return std::nullopt;
}

std::optional<std::vector<std::byte>> encoded(const char* language, std::string_view utf8) {
  const auto text = loc::encode_string_text(language, utf8);
  if (!text) return std::nullopt;
  const auto* data = reinterpret_cast<const std::byte*>(text->data());
  return std::vector<std::byte>(data, data + text->size());
}

std::string decoded(const std::vector<std::byte>& bytes) {
  if (bytes.empty()) return {};
  return fo4::text::bytes_to_utf8(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
}

loc::LocalizedStringEntry* entry_of(loc::LocalizedStringTable& table, std::uint32_t id) {
  const auto found = std::find_if(table.entries.begin(), table.entries.end(),
                                  [id](const auto& entry) { return entry.id == id; });
  return found == table.entries.end() ? nullptr : &*found;
}

bool plugins_present(const radicle_plugin* const* plugins, size_t count) {
  if (count != 0 && plugins == nullptr) return false;
  return std::all_of(plugins, plugins + count, [](const radicle_plugin* plugin) { return plugin != nullptr; });
}

// Constraint: a record that cannot be decoded may hold any ID, so no ID may be freed or reused past it.
radicle_status referenced_ids(const radicle_plugin* const* plugins, size_t count,
                              std::optional<loc::StringTableKind> kind, std::set<std::uint32_t>& out) {
  for (size_t i = 0; i < count; ++i) {
    const auto& plugin = plugins[i]->value;
    if (!plugin.header.tes4_flags.is_localized()) continue;
    for (const auto* record : fo4::collect_records(plugin)) {
      if (record->undecodable) {
        return fail(RADICLE_STATUS_PARSE_ERROR,
                    "the plugin has an undecodable record, so string references cannot be checked");
      }
    }
    for (const auto& entry : fo4::translation::collect_translatable(plugin, nullptr)) {
      if (entry.string_id && (!kind || entry.kind == *kind)) out.insert(*entry.string_id);
    }
  }
  return RADICLE_STATUS_OK;
}

radicle_status refuse_referenced(const std::set<std::uint32_t>& referenced, std::uint32_t id) {
  if (referenced.count(id) == 0) return RADICLE_STATUS_OK;
  const auto message = "string " + std::to_string(id) + " is still used by a plugin record";
  return fail(RADICLE_STATUS_INVALID_ARGUMENT, message.c_str());
}

struct ImportRow {
  std::uint32_t id;
  std::string text;
};

std::optional<std::vector<ImportRow>> import_rows(const char* json, std::string& error) {
  const auto document = nlohmann::json::parse(json, nullptr, false);
  const char* name = document.is_object() && document.contains("rows") ? "rows" : "entries";
  if (!document.is_object() || !document.contains(name) || !document[name].is_array()) {
    error = "the import must be a JSON object with a rows array";
    return std::nullopt;
  }
  if (document.value("truncated", false)) {
    error = "the import file is a truncated export";
    return std::nullopt;
  }
  std::vector<ImportRow> rows;
  std::set<std::uint32_t> seen;
  for (const auto& row : document[name]) {
    if (!row.is_object() || !row.contains("id") || !row["id"].is_number_unsigned() || !row.contains("text") ||
        !row["text"].is_string() || row["id"].get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max()) {
      error = "every row needs a 32-bit id and a text string";
      return std::nullopt;
    }
    const auto id = row["id"].get<std::uint32_t>();
    if (!seen.insert(id).second) {
      error = "the import lists string " + std::to_string(id) + " twice";
      return std::nullopt;
    }
    rows.push_back({id, row["text"].get<std::string>()});
  }
  return rows;
}

radicle_status apply_import(loc::LocalizedStringTable& table, const std::vector<ImportRow>& rows,
                            const char* language) {
  for (const auto& row : rows) {
    auto* current = entry_of(table, row.id);
    if (current != nullptr && decoded(current->text) == row.text) continue;
    auto bytes = encoded(language, row.text);
    if (!bytes) {
      const auto message = "the text of string " + std::to_string(row.id) + " cannot be encoded for this language";
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, message.c_str());
    }
    if (current != nullptr) {
      current->text = std::move(*bytes);
    } else {
      table.entries.push_back({row.id, std::move(*bytes)});
    }
  }
  return RADICLE_STATUS_OK;
}

radicle_status drop_unlisted(loc::LocalizedStringTable& table, const std::vector<ImportRow>& rows,
                             const std::set<std::uint32_t>& referenced) {
  std::set<std::uint32_t> listed;
  for (const auto& row : rows) listed.insert(row.id);
  for (const auto& entry : table.entries) {
    if (listed.count(entry.id) != 0) continue;
    if (const auto status = refuse_referenced(referenced, entry.id); status != RADICLE_STATUS_OK) return status;
  }
  std::erase_if(table.entries, [&](const auto& entry) { return listed.count(entry.id) == 0; });
  return RADICLE_STATUS_OK;
}

}  // namespace

extern "C" {

radicle_status radicle_localization_tables_set_string(radicle_localization_tables* tables,
                                                      radicle_string_source source, uint32_t id,
                                                      const char* language, const char* utf8_text) {
  clear_error();
  const auto kind = kind_of(source);
  if (tables == nullptr || !kind || language == nullptr || utf8_text == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "tables, source, language and utf8_text are required");
  }
  return guard_exceptions("unknown exception while setting a string", [&]() -> radicle_status {
    auto* entry = entry_of(loc::table_for(tables->value, *kind), id);
    if (entry == nullptr) {
      return fail(RADICLE_STATUS_NOT_FOUND, ("string " + std::to_string(id) + " is not in the table").c_str());
    }
    auto bytes = encoded(language, utf8_text);
    if (!bytes) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the text cannot be encoded for this language");
    entry->text = std::move(*bytes);
    tables->dirty[static_cast<size_t>(*kind)] = true;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_localization_tables_add_string(radicle_localization_tables* tables,
                                                      radicle_string_source source, const char* language,
                                                      const char* utf8_text,
                                                      const radicle_plugin* const* plugins, size_t plugin_count,
                                                      const radicle_localization_tables* const* others,
                                                      size_t other_count, uint32_t* out_id) {
  clear_error();
  if (out_id != nullptr) *out_id = 0;
  const auto kind = kind_of(source);
  if (tables == nullptr || !kind || language == nullptr || utf8_text == nullptr || out_id == nullptr ||
      !plugins_present(plugins, plugin_count) || (other_count != 0 && others == nullptr)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "tables, source, language, utf8_text and out_id are required");
  }
  if (utf8_text[0] == '\0') return fail(RADICLE_STATUS_INVALID_ARGUMENT, "empty text has no string table entry");
  return guard_exceptions("unknown exception while adding a string", [&]() -> radicle_status {
    std::set<std::uint32_t> used;
    if (const auto status = referenced_ids(plugins, plugin_count, std::nullopt, used); status != RADICLE_STATUS_OK) {
      return status;
    }
    std::vector<const radicle_localization_tables*> all{tables};
    if (other_count != 0) all.insert(all.end(), others, others + other_count);
    for (const auto* set : all) {
      if (set == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "others holds a null table set");
      for (const auto* table : {&set->value.strings, &set->value.dlstrings, &set->value.ilstrings}) {
        for (const auto& entry : table->entries) used.insert(entry.id);
      }
    }
    const auto highest = used.empty() ? 0u : *used.rbegin();
    if (highest == std::numeric_limits<std::uint32_t>::max()) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "no string ID is free");
    }
    auto bytes = encoded(language, utf8_text);
    if (!bytes) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the text cannot be encoded for this language");
    loc::table_for(tables->value, *kind).entries.push_back({highest + 1, std::move(*bytes)});
    tables->dirty[static_cast<size_t>(*kind)] = true;
    *out_id = highest + 1;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_localization_tables_reserve_ids(radicle_localization_tables* tables,
                                                       const radicle_localization_tables* const* others,
                                                       size_t other_count) {
  clear_error();
  if (tables == nullptr || (other_count != 0 && others == nullptr) ||
      std::any_of(others, others + other_count, [](const auto* set) { return set == nullptr; })) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "tables and non-null others are required");
  }
  return guard_exceptions("unknown exception while reserving string IDs", [&]() -> radicle_status {
    for (size_t i = 0; i < other_count; ++i) {
      const auto& value = others[i]->value;
      for (const auto* table : {&value.strings, &value.dlstrings, &value.ilstrings}) {
        for (const auto& entry : table->entries) tables->reserved_id = std::max(tables->reserved_id, entry.id);
      }
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_localization_tables_remove_string(radicle_localization_tables* tables,
                                                         radicle_string_source source, uint32_t id,
                                                         const radicle_plugin* const* plugins,
                                                         size_t plugin_count) {
  clear_error();
  const auto kind = kind_of(source);
  if (tables == nullptr || !kind || !plugins_present(plugins, plugin_count)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "tables and source are required");
  }
  return guard_exceptions("unknown exception while removing a string", [&]() -> radicle_status {
    auto& table = loc::table_for(tables->value, *kind);
    if (entry_of(table, id) == nullptr) {
      return fail(RADICLE_STATUS_NOT_FOUND, ("string " + std::to_string(id) + " is not in the table").c_str());
    }
    std::set<std::uint32_t> referenced;
    if (const auto status = referenced_ids(plugins, plugin_count, kind, referenced); status != RADICLE_STATUS_OK) {
      return status;
    }
    if (const auto status = refuse_referenced(referenced, id); status != RADICLE_STATUS_OK) return status;
    loc::remove_string(table, id);
    tables->dirty[static_cast<size_t>(*kind)] = true;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_localization_tables_import(radicle_localization_tables* tables,
                                                  radicle_string_source source, const char* language,
                                                  const char* json, int32_t replace,
                                                  const radicle_plugin* const* plugins, size_t plugin_count,
                                                  size_t* out_rows) {
  clear_error();
  if (out_rows != nullptr) *out_rows = 0;
  const auto kind = kind_of(source);
  if (tables == nullptr || !kind || language == nullptr || json == nullptr || out_rows == nullptr ||
      !plugins_present(plugins, plugin_count)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "tables, source, language, json and out_rows are required");
  }
  return guard_exceptions("unknown exception while importing strings", [&]() -> radicle_status {
    std::string error;
    const auto rows = import_rows(json, error);
    if (!rows) return fail(RADICLE_STATUS_INVALID_ARGUMENT, error.c_str());
    auto next = loc::table_for(tables->value, *kind);
    if (const auto status = apply_import(next, *rows, language); status != RADICLE_STATUS_OK) return status;
    if (replace != 0) {
      std::set<std::uint32_t> referenced;
      if (const auto status = referenced_ids(plugins, plugin_count, kind, referenced); status != RADICLE_STATUS_OK) {
        return status;
      }
      if (const auto status = drop_unlisted(next, *rows, referenced); status != RADICLE_STATUS_OK) return status;
    }
    loc::table_for(tables->value, *kind) = std::move(next);
    tables->dirty[static_cast<size_t>(*kind)] = true;
    *out_rows = rows->size();
    return RADICLE_STATUS_OK;
  });
}

}  // extern "C"
