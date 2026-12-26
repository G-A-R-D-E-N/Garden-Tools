#include "c_api_localization_internal.hpp"

#include "c_api_forms_internal.hpp"
#include "../core/c_api_internal.hpp"

#include <nlohmann/json.hpp>

#include <cstdlib>
#include <cstring>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

struct radicle_translation_dictionary {
  std::map<std::string, std::vector<fo4::translation::DictionaryEntry>> contributions;
  fo4::translation::Dictionary merged;
};

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

std::string text_or_empty(const char* text) { return text == nullptr ? std::string{} : std::string{text}; }

std::vector<fo4::translation::TextEntry> entries_of(const radicle_plugin& plugin) {
  const bool localized = plugin.value.header.tes4_flags.is_localized();
  return fo4::translation::collect_translatable(plugin.value, localized ? &plugin.tables : nullptr);
}

bool tables_missing(const radicle_plugin* plugin) {
  return plugin != nullptr && plugin->value.header.tes4_flags.is_localized() && !plugin->tables_loaded;
}

radicle_status copy_json(const std::string& json, char** out_json) {
  auto* buffer = static_cast<char*>(std::malloc(json.size() + 1));
  if (buffer == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate the translation result");
  std::memcpy(buffer, json.c_str(), json.size() + 1);
  *out_json = buffer;
  return RADICLE_STATUS_OK;
}

radicle_status page_json(const radicle_plugin* source, const radicle_plugin* target, const char* source_language,
                         const char* target_language, const char* filter, const char* state, size_t offset,
                         size_t limit, const char* format, const radicle_translation_dictionary* dictionary,
                         char** out_json) {
  clear_error();
  if (out_json != nullptr) *out_json = nullptr;
  if (source == nullptr || source_language == nullptr || out_json == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "source, source_language and out_json are required");
  }
  if (tables_missing(source) || tables_missing(target)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "load the string tables of a localized plugin first");
  }
  return guarded("unknown exception while collecting translatable text", [&] {
    const bool localized = source->value.header.tes4_flags.is_localized();
    const auto name = source->value.path.filename().u8string();
    fo4::translation::PageQuery query{std::string(name.begin(), name.end()), source_language,
                                      text_or_empty(target_language), text_or_empty(filter),
                                      text_or_empty(state), text_or_empty(format), offset, limit};
    query.dictionary = dictionary == nullptr ? nullptr : &dictionary->merged;
    try {
      const auto entries = entries_of(*source);
      const auto targets = localized && target != nullptr ? entries_of(*target)
                                                          : std::vector<fo4::translation::TextEntry>{};
      return copy_json(fo4::translation::page_to_json(entries, targets, localized, query), out_json);
    } catch (const std::invalid_argument& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

nlohmann::json apply_report(const char* mode, const std::vector<fo4::translation::TranslationRow>& rows,
                            const std::vector<fo4::translation::RowStatus>& outcomes, std::size_t applied,
                            std::size_t filled) {
  nlohmann::json results = nlohmann::json::array();
  std::map<std::string, std::size_t> counts;
  for (std::size_t index = 0; index < rows.size() && index < outcomes.size(); ++index) {
    const auto status = std::string(fo4::translation::row_status_name(outcomes[index]));
    ++counts[status];
    results.push_back({{"key", rows[index].key},
                       {"source", rows[index].source},
                       {"target", rows[index].target},
                       {"status", status}});
  }
  return {{"mode", mode},       {"applied", applied},
          {"filled", filled},   {"counts", counts},
          {"tables", nlohmann::json::array()}, {"results", std::move(results)}};
}

nlohmann::json apply_tables_rows(const radicle_plugin& plugin,
                                 const std::vector<fo4::translation::TranslationRow>& rows,
                                 const radicle_localization_tables& source, radicle_localization_tables& target,
                                 const char* language, bool fill, bool dry_run) {
  auto result = fo4::translation::apply_to_tables(plugin.value, source.value, target.value, rows, language, fill);
  auto report = apply_report("tables", rows, result.outcomes, result.applied, result.filled);
  constexpr fo4::localization::StringTableKind kinds[] = {fo4::localization::StringTableKind::strings,
                                                          fo4::localization::StringTableKind::dlstrings,
                                                          fo4::localization::StringTableKind::ilstrings};
  for (const auto kind : kinds) {
    if (!result.changed[static_cast<std::size_t>(kind)]) continue;
    report["tables"].push_back(std::string(fo4::localization::string_table_extension(kind)));
    if (!dry_run) target.dirty[static_cast<std::size_t>(kind)] = true;
  }
  if (!dry_run) target.value = std::move(result.tables);
  return report;
}

nlohmann::json apply_inline_rows(radicle_plugin& plugin,
                                 const std::vector<fo4::translation::TranslationRow>& rows, bool dry_run) {
  std::optional<fo4::Plugin> scratch;
  if (dry_run) scratch.emplace(plugin.value);
  const auto result = fo4::translation::apply_inline(scratch ? *scratch : plugin.value, rows, "en");
  return apply_report("inline", rows, result.outcomes, result.applied, 0);
}

// Constraint: two plugins share a key only without their own file name in it.
std::vector<fo4::translation::TextEntry> dictionary_entries(const radicle_plugin& plugin, bool strip_owner) {
  auto entries = entries_of(plugin);
  if (!strip_owner) return entries;
  for (auto& entry : entries) {
    if (entry.form_key.owner() != plugin.value.key) continue;
    const auto colon = entry.key.find(':');
    const auto bar = entry.key.find('|');
    if (colon < bar && bar != std::string::npos) entry.key.erase(colon, bar - colon);
  }
  return entries;
}

std::string file_name_of(const radicle_plugin& plugin) {
  const auto name = plugin.value.path.filename().u8string();
  return std::string(name.begin(), name.end());
}

}  // namespace

extern "C" {

radicle_status radicle_plugin_is_localized(const radicle_plugin* plugin, int32_t* out_localized) {
  clear_error();
  if (out_localized != nullptr) *out_localized = 0;
  if (plugin == nullptr || out_localized == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and out_localized are required");
  }
  return guarded("unknown exception while reading the localized flag", [&] {
    *out_localized = plugin->value.header.tes4_flags.is_localized() ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_translation_page(const radicle_plugin* source, const radicle_plugin* target,
                                               const char* source_language, const char* target_language,
                                               const char* filter, const char* state, size_t offset, size_t limit,
                                               const char* format, char** out_json) {
  return page_json(source, target, source_language, target_language, filter, state, offset, limit, format, nullptr,
                   out_json);
}

radicle_status radicle_plugin_translation_page_suggested(const radicle_plugin* source, const radicle_plugin* target,
                                                         const char* source_language, const char* target_language,
                                                         const char* filter, const char* state, size_t offset,
                                                         size_t limit, const char* format,
                                                         const radicle_translation_dictionary* dictionary,
                                                         char** out_json) {
  return page_json(source, target, source_language, target_language, filter, state, offset, limit, format,
                   dictionary, out_json);
}

radicle_status radicle_plugin_translation_apply(radicle_plugin* plugin, const char* rows,
                                                const radicle_localization_tables* source_tables,
                                                radicle_localization_tables* target_tables,
                                                const char* target_language, int32_t fill_untranslated,
                                                int32_t dry_run, char** out_json) {
  clear_error();
  if (out_json != nullptr) *out_json = nullptr;
  if (plugin == nullptr || rows == nullptr || target_language == nullptr || out_json == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, rows, target_language and out_json are required");
  }
  const bool localized = plugin->value.header.tes4_flags.is_localized();
  if (localized && (source_tables == nullptr || target_tables == nullptr)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a localized plugin needs source and target string tables");
  }
  return guarded("unknown exception while applying translations", [&]() -> radicle_status {
    std::vector<fo4::translation::TranslationRow> parsed;
    try {
      parsed = fo4::translation::rows_from_text(rows);
    } catch (const std::exception& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
    if (parsed.empty()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "there are no rows to apply");
    const auto report = localized ? apply_tables_rows(*plugin, parsed, *source_tables, *target_tables,
                                                      target_language, fill_untranslated != 0, dry_run != 0)
                                  : apply_inline_rows(*plugin, parsed, dry_run != 0);
    return copy_json(report.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace), out_json);
  });
}

radicle_status radicle_translation_dictionary_create(radicle_translation_dictionary** out_dictionary) {
  clear_error();
  if (out_dictionary == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_dictionary is required");
  *out_dictionary = nullptr;
  return guarded("unknown exception while creating a dictionary", [&] {
    *out_dictionary = new radicle_translation_dictionary{};
    return RADICLE_STATUS_OK;
  });
}

void radicle_translation_dictionary_destroy(radicle_translation_dictionary* dictionary) { delete dictionary; }

radicle_status radicle_translation_dictionary_add(radicle_translation_dictionary* dictionary,
                                                  const radicle_plugin* source, const radicle_plugin* target,
                                                  size_t offset, size_t limit, char** out_json) {
  clear_error();
  if (out_json != nullptr) *out_json = nullptr;
  if (dictionary == nullptr || source == nullptr || target == nullptr || out_json == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "dictionary, source, target and out_json are required");
  }
  if (tables_missing(source) || tables_missing(target)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "load the string tables of a localized plugin first");
  }
  return guarded("unknown exception while building a dictionary", [&]() -> radicle_status {
    const bool same = source->value.key == target->value.key;
    auto added = fo4::translation::dictionary_pairs(dictionary_entries(*source, !same),
                                                    dictionary_entries(*target, !same));
    const auto added_count = added.size();
    dictionary->contributions[file_name_of(*source) + "|" + file_name_of(*target)] = std::move(added);
    std::vector<fo4::translation::DictionaryEntry> pairs;
    for (const auto& [owner, owned] : dictionary->contributions) pairs.insert(pairs.end(), owned.begin(), owned.end());
    dictionary->merged = fo4::translation::Dictionary(std::move(pairs));
    const auto& entries = dictionary->merged.entries();
    nlohmann::json page = nlohmann::json::array();
    for (std::size_t index = offset; index < entries.size() && page.size() < limit; ++index) {
      page.push_back({{"source", entries[index].source},
                      {"target", entries[index].target},
                      {"count", entries[index].count},
                      {"variants", entries[index].variants}});
    }
    const nlohmann::json report{{"pairsAdded", added_count},
                                {"total", entries.size()},
                                {"offset", offset},
                                {"limit", limit},
                                {"rows", std::move(page)}};
    return copy_json(report.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace), out_json);
  });
}

}  // extern "C"
