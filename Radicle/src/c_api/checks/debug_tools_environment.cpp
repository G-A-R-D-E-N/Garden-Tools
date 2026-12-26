#include "fo4/c_api.h"
#include "fo4/c_api_maintenance.h"

#include "debug_tools.hpp"

#include <fo4/archive/asset_scan.hpp>
#include <fo4/io/path_text.hpp>
#include <fo4/previs/patch.hpp>

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string_view>

namespace radicle_debug_tools {
namespace {

using radicle_editor_reports::Call;

std::optional<std::size_t> loaded_plugin(Row& row, const Call& call, const std::string& name) {
  if (!call.has_plugins()) {
    row.set("skip", "NoEnvironment: Load a game or plugins first.");
    return std::nullopt;
  }
  const auto index = call.env->value.find_plugin(name);
  if (!index) row.set("skip", "PluginNotLoaded: Plugin is not loaded: " + name);
  return index;
}

// The Scripts folders beside the Data folder and beside the plugin, each once.
std::vector<std::string> script_dirs(const Call& call, const std::filesystem::path& plugin) {
  std::vector<std::string> dirs;
  for (const auto& base : {call.data_dir, plugin.parent_path()}) {
    std::error_code error;
    if (base.empty() || !std::filesystem::is_directory(base / "Scripts", error)) continue;
    auto text = fo4::io::utf8(base / "Scripts");
    if (std::find(dirs.begin(), dirs.end(), text) == dirs.end()) dirs.push_back(std::move(text));
  }
  return dirs;
}

void plugin_validate(Row& row, const Call& call, const json& context) {
  const auto plugin = text_field(context, "plugin");
  const auto index = loaded_plugin(row, call, plugin);
  if (!index) return;
  const std::filesystem::path source = call.env->value.plugins()[*index].path;
  std::error_code error;
  row.evidence = {"structural"};
  if (std::filesystem::equivalent(source.parent_path(), call.data_dir, error)) {
    row.evidence.push_back("real-game-data");
  }
  const auto dirs = script_dirs(call, source);
  std::vector<const char*> pointers;
  for (const auto& dir : dirs) pointers.push_back(dir.c_str());
  const radicle_validate_options options{nullptr, nullptr, pointers.data(), pointers.size()};
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  if (radicle_env_validate_plugin(call.env, plugin.c_str(), &options, &bytes, &size) != RADICLE_STATUS_OK) {
    return row.set("error", radicle_last_error());
  }
  const auto report = json::parse(bytes, bytes + size, nullptr, false);
  radicle_free_bytes(bytes);
  if (!field_or(report, "errors", json()).is_number()) {
    return row.set("error", "The validator reply had no error count, so nothing can be said about this plugin.");
  }
  const auto errors = count_field(report, "errors");
  const auto warnings = std::to_string(count_field(report, "warnings"));
  row.left = side("errors", plugin, std::to_string(errors));
  row.right = side("warnings", plugin, warnings);
  for (const auto& finding : field_or(report, "findings", json::array())) {
    row.diff(text_field(finding, "severity") + " " + text_field(finding, "code") + " " +
             text_field(finding, "formKey") + ": " + text_field(finding, "message"));
  }
  row.set(errors > 0 ? "fail" : "pass",
          std::to_string(errors) + " error(s), " + warnings + " warning(s), " +
              std::to_string(count_field(report, "infos")) +
              " info(s). A structural check does not prove the game accepts the plugin." +
              (dirs.empty() ? " No Scripts folder was found, so attached scripts were not validated." : ""));
}

void previs_plan(Row& row, const Call& call, const json& context) {
  const auto plugin = text_field(context, "plugin");
  const auto cell = text_field(context, "cell");
  if (!loaded_plugin(row, call, plugin)) return;
  fo4::previs::PlanOptions options;
  options.plugin = plugin;
  options.group_limit = 25;
  options.include_instances = false;
  const auto plan = fo4::previs::precombine_plan_json(call.env->value, fo4::FormKey::parse(cell), options);
  if (!plan) return row.set("error", plan.error().code + ": " + plan.error().message);
  if (!has_field(*plan, "groupCount")) return row.set("error", "The plan reply had no group count.");
  row.left = side("planned groups", plugin, std::to_string(count_field(*plan, "groupCount")));
  row.right = side("eligible references", cell, std::to_string(count_field(*plan, "eligibleReferences")));
  for (const auto& group : field_or(*plan, "groups", json::array())) {
    row.diff(text_field(group, "modelPath") + ": " + std::to_string(count_field(group, "instanceCount")) +
             " instance(s)");
  }
  long long total = 0;
  std::string listed;
  const auto skipped = field_or(*plan, "skipped", json::object());
  for (const auto& item : skipped.items()) {
    const auto count = item.value().is_number() ? item.value().get<long long>() : 0;
    if (count <= 0) continue;
    total += count;
    listed += (listed.empty() ? "" : ", ") + item.key() + " " + std::to_string(count);
    row.diff("skipped " + item.key() + ": " + std::to_string(count));
  }
  const auto omitted = count_field(*plan, "groupsOmitted");
  std::string note;
  if (omitted > 0) {
    row.diff("groups not listed: " + std::to_string(omitted));
    note = " " + std::to_string(omitted) + " group(s) are counted but not listed.";
  }
  if (total == 0 && count_field(*plan, "groupCount") == 0) {
    return row.set("skip", "No model has 2 instances to combine in this cell, so there is no plan to check.");
  }
  if (total > 0) {
    return row.set("unverified", std::to_string(total) + " reference(s) were skipped and are not in the plan (" +
                                     listed + "), so the plan is incomplete. Nothing was written." + note);
  }
  row.set("pass", "The plan was computed. Nothing was written." + note);
}

// The asset stack with the plugin's own folder and archives added below it, when that folder is not already a root.
json with_plugin_folder(json stack, const std::filesystem::path& folder, const std::string& plugin) {
  for (const auto& root : stack["roots"]) {
    std::error_code error;
    if (!root.is_string()) continue;
    if (std::filesystem::equivalent(radicle_c_detail::utf8_path(root.get<std::string>().c_str()), folder, error)) {
      return stack;
    }
  }
  stack["roots"].push_back(fo4::io::utf8(folder));
  const std::vector<std::string> own{plugin};
  for (const auto& archive : fo4::archive::archive_load_order(folder, {}, own)) {
    stack["archives"].push_back(fo4::io::utf8(archive));
  }
  return stack;
}

void assets_audit(Row& row, const Call& call, const json& context) {
  const auto plugin = text_field(context, "plugin");
  const auto index = loaded_plugin(row, call, plugin);
  if (!index) return;
  if (field_or(context, "roots", json::array()).empty()) {
    return row.set("skip", "No Data folder or MO2 profile provides assets.");
  }
  std::map<std::string, std::size_t> referenced;  // path to the number of records naming it
  for (const auto& reference : fo4::archive::collect_asset_references(call.env->value.plugin(*index), true)) {
    ++referenced[reference.path];
  }
  if (referenced.empty()) return row.set("skip", "No record in " + plugin + " names an asset, so nothing was checked.");
  const std::filesystem::path folder = call.env->value.plugins()[*index].path.parent_path();
  const auto resolver = open_assets(row, with_plugin_folder(context, folder, plugin));
  std::size_t missing = 0;
  std::vector<std::string> unusable;
  for (const auto& [path, records] : referenced) {
    std::vector<std::string> candidates;
    try {
      candidates = fo4::archive::asset_path_candidates(path);
    } catch (const fo4::archive::AssetPathError&) {
      unusable.push_back(path);
      continue;
    }
    if (std::ranges::any_of(candidates, [&](const std::string& name) { return resolver.locate(name).has_value(); })) {
      continue;
    }
    ++missing;
    row.diff("missing: " + candidates.back() + " (" + std::to_string(records) + " record(s))");
  }
  for (const auto& path : unusable) row.diff("unusable path: " + path);
  row.left = side("referenced", plugin, std::to_string(referenced.size()));
  row.right = side("resolved", "asset roots and archives",
                   std::to_string(referenced.size() - missing - unusable.size()));
  row.set(missing > 0 || !unusable.empty() ? "fail" : "pass",
          std::to_string(missing) + " missing, " + std::to_string(unusable.size()) + " unusable path(s).");
}

// Invariant: apply stays false, so the generator only plans; the patch holds nothing but the output name.
void previs_dry_run(Row& row, const Call& call, const json& context) {
  if (!call.has_plugins()) return row.set("skip", "NoEnvironment: Load a game or plugins first.");
  if (call.data_dir.empty()) return row.set("skip", "PrevisDataDir: No Data folder is configured.");
  const auto plugin = text_field(context, "plugin");
  const auto cell = text_field(context, "cell");
  fo4::Plugin patch;
  patch.key = fo4::PluginKey::from_filename(plugin);
  fo4::previs::GenerateOptions options;
  options.data_dir = call.data_dir;
  options.output_root = radicle_c_detail::utf8_path(text_field(context, "outputRoot").c_str());
  options.apply = false;
  const auto made = fo4::previs::generate_cell_previs(patch, call.env->value, fo4::FormKey::parse(cell), options, {});
  if (!made) return row.set("error", made.error().code + ": " + made.error().message);
  if (field_or(*made, "dryRun", false) != json(true)) {
    return row.set("fail", "The generator did not report a dry run, so the result cannot be trusted as write-free.");
  }
  row.left = side("references", cell, std::to_string(count_field(*made, "references")));
  row.right = side("mesh ids", plugin, std::to_string(count_field(*made, "meshIds")));
  for (const auto& group : field_or(*made, "groups", json::array())) {
    row.diff("would write " + text_field(group, "path"));
  }
  static const std::set<std::string> expected{"dry_run_only", "tome_not_written", "cdx_row_missing"};
  auto limitations = field_or(*made, "limitations", json::array());
  const auto skipped = field_or(*made, "planSkipped", json::object());
  for (const char* key : {"unbounded", "refused"}) {
    const auto count = count_field(skipped, key);
    if (count > 0) limitations.push_back(std::string(key) + "_refs:" + std::to_string(count));
  }
  std::string unexpected;
  for (const auto& item : limitations) {
    const auto text = item.is_string() ? item.get<std::string>() : item.dump();
    row.diff("limitation: " + text);
    if (!expected.contains(text)) unexpected += (unexpected.empty() ? "" : ", ") + text;
  }
  auto planned =
      "The dry run planned " + std::to_string(count_field(*made, "groups")) + " group(s); nothing was written.";
  // Invariant: "unbounded" is reported only for a cell with an exterior grid, the only kind a dry run reads meshes for.
  if (!has_field(skipped, "unbounded")) {
    planned += " No mesh was read for this cell, so missing or unreadable STAT models are not detected.";
  }
  if (unexpected.empty()) return row.set("pass", planned);
  row.set("unverified", planned + " The result is incomplete: " + unexpected + ".");
}

// The checks read the copies loaded from disk, so a row that passed beside a newer copy is not proven.
void note_unsaved(Row& row, const json& context, bool any_plugin) {
  const auto named = fo4::PluginKey::from_filename(text_field(context, "plugin"));
  for (const auto& path : field_or(context, "unsaved", json::array())) {
    if (!path.is_string()) continue;
    const auto dirty = fo4::PluginKey::from_filename(path.get<std::string>());
    if (!any_plugin && !(dirty == named)) continue;
    if (row.status == "pass") row.status = "unverified";
    row.detail += " " + std::string(dirty.filename()) +
                  " has unsaved edits or changed on disk after loading, so its current contents were not checked.";
    return;
  }
}

struct Check {
  std::string_view tool;
  void (*run)(Row&, const Call&, const json&);
  bool reads_load_order;
};

constexpr Check k_checks[] = {
    {"plugin.validate", plugin_validate, true},
    {"assets.audit", assets_audit, false},
    {"previs.plan", previs_plan, true},
    {"previs.dryRunGenerate", previs_dry_run, true},
};

}  // namespace

radicle_editor_reports::Reply debug_tool_environment(const Call& call) {
  const auto tool = call.text(0);
  const auto& context = call.arg(1);
  for (const auto& check : k_checks) {
    if (check.tool != tool) continue;
    Row row = begin_row(tool, context);
    check.run(row, call, context);
    note_unsaved(row, context, check.reads_load_order);
    return row.to_json();
  }
  return radicle_editor_reports::refuse("UnknownTool", "no debug tool environment check is named " + tool);
}

}  // namespace radicle_debug_tools
