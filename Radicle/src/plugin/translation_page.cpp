#include "fo4/localization/translation.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace fo4::translation {
namespace {

struct PageRow {
  const TextEntry* entry;
  std::string target;
  std::string status;
};

std::string ascii_lower(std::string text) {
  for (auto& c : text) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return text;
}

PageRow page_row(const TextEntry& entry, std::span<const TextEntry> target, std::size_t index) {
  PageRow row{&entry, {}, "unavailable"};
  if (index < target.size() && target[index].state == TextState::ok) row.target = target[index].text;
  if (entry.state == TextState::ok) {
    row.status = !row.target.empty() && row.target != entry.text ? "translated" : "untranslated";
  }
  return row;
}

bool matches(const PageRow& row, const std::string& state, const std::string& filter) {
  if ((state == "translated" || state == "untranslated") && row.status != state) return false;
  if (filter.empty()) return true;
  for (const auto* text : {&row.entry->key, &row.entry->editor_id, &row.entry->text, &row.target}) {
    if (ascii_lower(*text).find(filter) != std::string::npos) return true;
  }
  return false;
}

nlohmann::json row_json(const PageRow& row, const Dictionary* dictionary) {
  const auto& entry = *row.entry;
  nlohmann::json item{{"key", entry.key},
                      {"formKey", entry.form_key.to_string()},
                      {"record", entry.record.to_string()},
                      {"subrecord", entry.subrecord.to_string()},
                      {"index", entry.index},
                      {"editorId", entry.editor_id},
                      {"state", std::string(text_state_name(entry.state))},
                      {"source", entry.text},
                      {"target", row.target},
                      {"status", row.status}};
  if (entry.string_id) item["stringId"] = *entry.string_id;
  if (dictionary != nullptr && row.status == "untranslated" && row.target.empty() && !entry.text.empty()) {
    if (const auto* suggestion = dictionary->find(entry.text)) {
      item["suggestion"] = suggestion->target;
      item["suggestionCount"] = suggestion->count;
    }
  }
  return item;
}

std::string export_text(const std::vector<PageRow>& rows, const PageQuery& query) {
  std::vector<TranslationRow> exported;
  exported.reserve(rows.size());
  for (const auto& row : rows) exported.push_back({row.entry->key, row.entry->text, row.target, row.status});
  if (query.format == "csv") return rows_to_csv(exported);
  return document_to_json({query.plugin, query.source_language, query.target_language, std::move(exported)});
}

}  // namespace

std::string page_to_json(std::span<const TextEntry> source, std::span<const TextEntry> target, bool localized,
                         const PageQuery& query) {
  const auto state = ascii_lower(query.state);
  if (!state.empty() && state != "all" && state != "translated" && state != "untranslated") {
    throw std::invalid_argument("state must be all, translated or untranslated");
  }
  if (!query.format.empty() && query.format != "csv" && query.format != "json") {
    throw std::invalid_argument("format must be csv or json");
  }
  const auto filter = ascii_lower(query.filter);
  const auto limit = std::clamp<std::size_t>(query.limit, 1, 2000);
  std::size_t translated = 0;
  std::size_t untranslated = 0;
  std::vector<PageRow> matched;
  for (std::size_t index = 0; index < source.size(); ++index) {
    auto row = page_row(source[index], target, index);
    translated += row.status == "translated" ? 1 : 0;
    untranslated += row.status == "untranslated" ? 1 : 0;
    if (matches(row, state, filter)) matched.push_back(std::move(row));
  }
  nlohmann::json rows = nlohmann::json::array();
  for (std::size_t index = query.offset; index < matched.size() && rows.size() < limit; ++index) {
    rows.push_back(row_json(matched[index], query.dictionary));
  }
  nlohmann::json page{{"plugin", query.plugin},
                      {"localized", localized},
                      {"sourceLanguage", query.source_language},
                      {"targetLanguage", query.target_language},
                      {"total", matched.size()},
                      {"offset", query.offset},
                      {"limit", limit},
                      {"counts", {{"all", source.size()}, {"translated", translated}, {"untranslated", untranslated}}},
                      {"rows", rows}};
  if (!query.format.empty()) page["export"] = {{"format", query.format}, {"text", export_text(matched, query)}};
  return page.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

}  // namespace fo4::translation
