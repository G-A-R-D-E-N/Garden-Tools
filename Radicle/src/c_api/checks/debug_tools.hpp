#pragma once

#include "editor_reports.hpp"

#include <fo4/archive/assets.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace radicle_debug_tools {

using json = nlohmann::json;

inline constexpr std::size_t k_max_diff_rows = 50;

struct Row {
  std::string id;
  std::string title;
  std::string status{"error"};
  std::string detail;
  std::vector<std::string> evidence;
  std::vector<std::string> diffs;
  std::vector<std::string> outputs;
  std::vector<std::string> unreadable;  // archives the asset stack had to skip
  json left;
  json right;

  void set(const char* value, std::string text) {
    status = value;
    detail = std::move(text);
  }
  void diff(std::string text) {
    if (diffs.size() < k_max_diff_rows) diffs.push_back(std::move(text));
  }
  // A row that ran nothing carries no evidence.
  json to_json() const {
    const bool ran_nothing = status == "skip" || status == "error" || status == "unsupported";
    auto verdict = status;
    auto text = detail;
    if (!unreadable.empty()) {
      if (verdict == "pass") verdict = "unverified";
      text += " " + std::to_string(unreadable.size()) + " archive(s) could not be read (first: " + unreadable.front() +
              "), so a copy inside them was not seen.";
    }
    return {{"id", id},
            {"title", title},
            {"status", verdict},
            {"evidence", ran_nothing ? std::vector<std::string>{} : evidence},
            {"left", left},
            {"right", right},
            {"diffs", diffs},
            {"detail", text},
            {"durationMs", 0},
            {"outputs", outputs}};
  }
};

inline json side(std::string label, std::string source, std::string value) {
  return {{"label", std::move(label)}, {"source", std::move(source)}, {"value", std::move(value)}};
}

// Invariant: these never throw on a reply that is not an object or a field of the wrong type.
inline json field_or(const json& object, const char* key, json fallback) {
  if (!object.is_object()) return fallback;
  const auto it = object.find(key);
  return it == object.end() ? fallback : *it;
}
inline bool has_field(const json& object, const char* key) { return object.is_object() && object.contains(key); }
inline std::string text_field(const json& object, const char* key) {
  const auto value = field_or(object, key, json());
  return value.is_string() ? value.get<std::string>() : std::string{};
}
inline long long count_field(const json& object, const char* key) {
  const auto value = field_or(object, key, json());
  if (value.is_number()) return static_cast<long long>(value.get<double>());
  if (value.is_array() || value.is_object()) return static_cast<long long>(value.size());
  return value.is_boolean() && value.get<bool>() ? 1 : 0;
}
inline bool truthy(const json& value) {
  if (value.is_boolean()) return value.get<bool>();
  return value.is_number() && value.get<double>() != 0.0;
}

// The id, title and evidence of a tool's row, from the host's tool table.
inline Row begin_row(const std::string& tool, const json& context) {
  Row row;
  row.id = tool;
  row.title = text_field(context, "title");
  row.evidence = field_or(context, "evidence", json::array()).get<std::vector<std::string>>();
  return row;
}

// The context's roots and archives. An unreadable archive is skipped and recorded on the row, which then cannot pass.
fo4::archive::AssetResolver open_assets(Row& row, const json& context);

// args: [tool id, context with roots, archives and params]
radicle_editor_reports::Reply debug_tool_asset(const radicle_editor_reports::Call& call);

// args: [tool id, {title, evidence, source, scratch, family, baseline, dataDir, exeDir, gameBuild}]
radicle_editor_reports::Reply debug_tool_plugin(const radicle_editor_reports::Call& call);

// args: [tool id, {title, evidence, params.., unsaved, roots, archives}], on the loaded environment
radicle_editor_reports::Reply debug_tool_environment(const radicle_editor_reports::Call& call);

// args: [tool id, host reply or null, {title, evidence, params.., dataDir, error}]
radicle_editor_reports::Reply debug_tool_verdict(const radicle_editor_reports::Call& call);

}  // namespace radicle_debug_tools
