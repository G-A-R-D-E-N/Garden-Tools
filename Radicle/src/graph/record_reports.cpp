#include "fo4/graph/record_reports.hpp"

#include <chrono>
#include <ctime>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "fo4/plugin/plugin_delta.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "fo4/text/encoding.hpp"

namespace fo4 {
namespace {

using Json = nlohmann::ordered_json;

struct Usage {
  std::string plugin;
  std::string source;
  std::string editor_id;
  std::string type;
  std::set<std::string> via;
  std::optional<FormKey> cell;
};

bool is_leveled_list(std::string_view signature) { return signature == "LVLI" || signature == "LVLN" || signature == "LVSP"; }

std::string editor_id_text(const env::Environment& env, const env::RecordRef& ref) {
  return text::bytes_to_utf8(env.metadata(ref).editor_id.value_or(""));
}

std::string editor_id_of(const env::Environment& env, const FormKey& key) {
  const auto* winner = env.winner(key);
  return winner == nullptr ? std::string{} : editor_id_text(env, *winner);
}

std::string last_modified_iso(const std::filesystem::path& path) {
  if (path.empty()) return {};
  std::error_code ec;
  const auto file_time = std::filesystem::last_write_time(path, ec);
  if (ec) return {};
  const auto seconds = std::chrono::time_point_cast<std::chrono::seconds>(
      std::chrono::clock_cast<std::chrono::system_clock>(file_time));
  const std::time_t time = std::chrono::system_clock::to_time_t(seconds);
  std::tm tm{};
#if defined(_WIN32)
  gmtime_s(&tm, &time);
#else
  gmtime_r(&time, &tm);
#endif
  char buffer[32];
  std::strftime(buffer, sizeof buffer, "%Y-%m-%dT%H:%M:%SZ", &tm);
  return buffer;
}

}  // namespace

std::string record_use_info_json(const env::Environment& env, const ConflictGraph& graph, const FormKey& key) {
  std::vector<Usage> usages;
  std::map<std::pair<std::string, std::string>, std::size_t> slots;
  for (const auto& hit : graph.referenced_by(key)) {
    const auto source = hit.source.to_string();
    const auto plugin_name = std::string(hit.plugin.filename());
    const auto [slot, inserted] = slots.try_emplace({plugin_name, source}, usages.size());
    if (inserted) {
      Usage usage{plugin_name, source, {}, {}, {}, {}};
      if (const auto index = env.find_plugin(plugin_name)) {
        for (const auto& version : env.versions(hit.source)) {
          if (version.plugin != *index) continue;
          usage.editor_id = editor_id_text(env, version);
          usage.type = version.record->header.signature.to_string();
          usage.cell = env.cell_of(version);
        }
      }
      usages.push_back(std::move(usage));
    }
    usages[slot->second].via.insert(hit.subrecord.to_string());
  }

  Json rows = Json::array();
  std::map<std::string, std::size_t> cell_rows;
  for (const auto& usage : usages) {
    Json row{{"Plugin", usage.plugin}, {"FormKey", usage.source}, {"EditorID", usage.editor_id},
             {"Type", usage.type}, {"Via", Json(usage.via)}};
    if (!usage.type.empty() && is_placed_reference_signature(Signature::from_string(usage.type))) {
      if (usage.cell) {
        const auto cell_text = usage.cell->to_string();
        const auto [existing, fresh] = cell_rows.try_emplace(cell_text, rows.size());
        if (!fresh) {
          rows[existing->second]["Refs"] = rows[existing->second]["Refs"].get<std::size_t>() + 1;
          auto via = rows[existing->second]["Via"].get<std::set<std::string>>();
          via.insert(usage.via.begin(), usage.via.end());
          rows[existing->second]["Via"] = Json(via);
          continue;
        }
        const auto* winner = env.winner(*usage.cell);
        rows.push_back(Json{{"Kind", "Cell"}, {"FormKey", cell_text}, {"Type", "CELL"},
                            {"EditorID", editor_id_of(env, *usage.cell)},
                            {"Plugin", winner == nullptr ? usage.plugin : std::string(env.plugin(winner->plugin).key.filename())},
                            {"Via", Json(usage.via)}, {"Refs", 1}});
        continue;
      }
      row["Kind"] = "Other";
    } else if (usage.type == "CELL") {
      row["Kind"] = "Cell";
    } else if (usage.type == "QUST") {
      row["Kind"] = "Quest";
    } else if (is_leveled_list(usage.type)) {
      row["Kind"] = "LeveledList";
    } else if (usage.via.count("VMAD") != 0) {
      row["Kind"] = "Script";
    } else {
      row["Kind"] = "Other";
    }
    rows.push_back(std::move(row));
  }
  return rows.dump();
}

std::string record_dependencies_json(const env::Environment& env, const ConflictGraph& graph, const FormKey& key) {
  const auto* source_winner = env.winner(key);
  if (source_winner == nullptr) throw std::out_of_range("no loaded plugin contains this FormKey");
  const auto& winning_plugin = env.plugin(source_winner->plugin).key;

  Json rows = Json::array();
  std::set<std::string> seen;
  for (const auto& hit : graph.references_from(key)) {
    if (hit.plugin != winning_plugin) continue;
    const auto target_text = hit.target.to_string();
    if (!seen.insert(target_text).second) continue;

    const auto* target_winner = env.winner(hit.target);
    rows.push_back(Json{
        {"Kind", target_winner == nullptr ? "missing" : "link"},
        {"FormKey", target_text},
        {"EditorId", editor_id_of(env, hit.target)},
        {"Type", target_winner == nullptr ? std::string{} : target_winner->record->header.signature.to_string()},
        {"Plugin", target_winner == nullptr ? std::string(hit.target.owner().filename())
                                            : std::string(env.plugin(target_winner->plugin).key.filename())}});
  }
  return rows.dump();
}

std::string record_history_json(const env::Environment& env, const FormKey& key) {
  const auto versions = env.versions(key);
  if (versions.empty()) throw std::out_of_range("no loaded plugin contains this FormKey");

  Json rows = Json::array();
  const Record* previous = nullptr;
  for (std::size_t index = 0; index < versions.size(); ++index) {
    const auto& version = versions[index];
    const auto& plugin = env.plugin(version.plugin);
    rows.push_back(Json{
        {"Plugin", std::string(plugin.key.filename())},
        {"LoadOrder", version.plugin},
        {"Action", index == 0 ? "Origin" : (index + 1 == versions.size() ? "Winning override" : "Override")},
        {"ChangedFields", index == 0 ? 0 : count_changed_subrecords(previous, version.record)},
        {"LastModified", last_modified_iso(plugin.path)}});
    previous = version.record;
  }
  return rows.dump();
}

}  // namespace fo4
