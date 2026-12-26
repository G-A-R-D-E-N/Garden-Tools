#include "editor_reports.hpp"

#include "fo4/archive/assets.hpp"
#include "fo4/asset_pipeline/record_explain.hpp"
#include "fo4/checks/runtime_hazards.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/pex_analysis/quest_status.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace radicle_editor_reports {

namespace {

constexpr int k_max_explain_depth = 4;

std::expected<std::size_t, Failure> loaded_plugin(const Call& call) {
  const auto name = call.text(0);
  if (!call.has_plugins())
    return refuse("NoPluginsLoaded", "Load a plugin first");
  if (name.empty())
    return refuse("PluginMissing", "Name a loaded plugin");
  const auto index = call.env->value.find_plugin(name);
  if (!index)
    return refuse("PluginNotLoaded", "Plugin is not loaded: " + name);
  return *index;
}

// Invariant: a plugin folder outside the Data folder is searched first, with the archives that plugin loads from it.
fo4::archive::AssetResolver open_assets(const Call& call, const std::string& plugin, nlohmann::json& warnings) {
  std::vector<std::filesystem::path> roots;
  std::vector<std::string> names;
  for (const auto& info : call.env->value.plugins())
    names.emplace_back(info.key.filename());
  std::vector<std::filesystem::path> archives;
  if (!call.data_dir.empty()) {
    roots.push_back(call.data_dir);
    archives = fo4::archive::archive_load_order(call.data_dir, {}, names);
  }
  if (const auto index = call.env->value.find_plugin(plugin)) {
    const auto folder = call.env->value.plugins()[*index].path.parent_path();
    std::error_code error;
    const bool is_data = !call.data_dir.empty() && std::filesystem::equivalent(folder, call.data_dir, error);
    if (!folder.empty() && !is_data) {
      roots.insert(roots.begin(), folder);
      const std::vector<std::string> own{std::string(call.env->value.plugins()[*index].key.filename())};
      for (auto& path : fo4::archive::archive_load_order(folder, {}, own))
        archives.push_back(std::move(path));
    }
  }
  auto opened = fo4::archive::AssetResolver::open_roots(roots, archives, fo4::archive::ArchiveFailurePolicy::skip);
  for (const auto& failure : opened.failures) {
    warnings.push_back("Archive not read: " + fo4::io::utf8(failure.path.filename()) + ": " + failure.message);
  }
  return std::move(opened.resolver);
}

void append_warnings(nlohmann::json& reply, const nlohmann::json& warnings) {
  for (const auto& warning : warnings)
    reply["warnings"].push_back(warning);
}

}  // namespace

Reply runtime_hazards(const Call& call) {
  const auto plugin = loaded_plugin(call);
  if (!plugin)
    return std::unexpected(plugin.error());
  return fo4::checks::scan_runtime_hazards(call.env->value, *plugin);
}

Reply explain_record(const Call& call) {
  if (!call.has_plugins())
    return refuse("NoPluginsLoaded", "Load a plugin first");
  fo4::archive::ExplainRequest request;
  request.plugin = call.text(0);
  request.record = call.text(1);
  if (request.record.empty())
    return refuse("RecordMissing", "Give a FormKey or an EditorID");
  if (const auto& depth = call.arg(2); !depth.is_null()) {
    const auto value = depth.is_number_integer() ? depth.get<std::int64_t>() : std::int64_t{0};
    if (value < 1 || value > k_max_explain_depth)
      return refuse("InvalidDepth", "Depth must be 1 to 4");
    request.depth = static_cast<int>(value);
  }
  const auto subject_plugin = fo4::archive::explain_subject_plugin(call.env->value, request);
  if (!subject_plugin)
    return refuse(subject_plugin.error().code, subject_plugin.error().message);
  const auto asset_plugin = std::string(call.env->value.plugins()[*subject_plugin].key.filename());
  nlohmann::json warnings = nlohmann::json::array();
  const auto assets = open_assets(call, asset_plugin, warnings);
  auto reply = fo4::archive::explain_record(call.env->value, assets, request);
  if (!reply)
    return refuse(reply.error().code, reply.error().message);
  append_warnings(*reply, warnings);
  return std::move(*reply);
}

Reply quest_status(const Call& call) {
  const auto plugin = loaded_plugin(call);
  if (!plugin)
    return std::unexpected(plugin.error());
  nlohmann::json warnings = nlohmann::json::array();
  const auto assets = open_assets(call, call.text(0), warnings);
  auto reply = fo4::quest::quest_status(call.env->value, assets, {*plugin, call.text(1)});
  if (!reply)
    return refuse(reply.error().code, reply.error().message);
  append_warnings(*reply, warnings);
  return std::move(*reply);
}

}  // namespace radicle_editor_reports
