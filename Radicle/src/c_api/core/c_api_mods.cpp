#include "fo4/c_api_mods.h"

#include "c_api_internal.hpp"

#include "fo4/mods/ck_jobs.hpp"
#include "fo4/mods/fomod_install.hpp"
#include "fo4/mods/mod_manager.hpp"
#include "fo4/mods/mod_tools.hpp"
#include "fo4/mods/vfs.hpp"
#include "fo4/previs/ck_merge.hpp"

#include <nlohmann/json.hpp>

namespace {

namespace fs = std::filesystem;
namespace mods = fo4::mods;
using nlohmann::json;
using namespace radicle_c_detail;

std::string text(const json& request, const char* key) {
  const auto it = request.find(key);
  if (it == request.end() || it->is_null()) return {};
  if (!it->is_string()) throw std::invalid_argument(std::string(key) + " must be a string");
  return it->get<std::string>();
}

std::string required(const json& request, const char* key) {
  auto value = text(request, key);
  if (value.empty()) throw std::invalid_argument(std::string(key) + " is required");
  return value;
}

fs::path path(const json& request, const char* key) { return utf8_path(required(request, key)); }

fs::path optional_path(const json& request, const char* key) {
  const auto value = text(request, key);
  return value.empty() ? fs::path{} : utf8_path(value);
}

bool flag(const json& request, const char* key, bool fallback) {
  const auto it = request.find(key);
  if (it == request.end() || it->is_null()) return fallback;
  if (!it->is_boolean()) throw std::invalid_argument(std::string(key) + " must be a boolean");
  return it->get<bool>();
}

int number(const json& request, const char* key) {
  const auto it = request.find(key);
  if (it == request.end() || !it->is_number_integer()) {
    throw std::invalid_argument(std::string(key) + " must be a whole number");
  }
  return it->get<int>();
}

std::string utf8(const fs::path& value) { return fo4::io::utf8(value); }

json paths(const std::vector<fs::path>& values) {
  auto out = json::array();
  for (const auto& value : values) out.push_back(utf8(value));
  return out;
}

json state_json(const mods::InstanceState& state) {
  auto rows = json::array();
  for (const auto& mod : state.mods) {
    rows.push_back({{"name", mod.name},
                    {"enabled", mod.enabled},
                    {"unmanaged", mod.unmanaged},
                    {"separator", mod.separator}});
  }
  auto plugins = json::array();
  for (const auto& plugin : state.plugins) plugins.push_back({{"name", plugin.name}, {"enabled", plugin.active}});
  json out{{"instanceDir", utf8(state.instance_dir)},
           {"gamePath", utf8(state.game_path)},
           {"dataDir", utf8(state.data_dir)},
           {"modsDir", utf8(state.mods_dir)},
           {"overwriteDir", utf8(state.overwrite_dir)},
           {"profile", state.profile},
           {"selectedProfile", state.selected_profile},
           {"profiles", state.profiles},
           {"mods", std::move(rows)},
           {"plugins", std::move(plugins)},
           {"deployedProfile", nullptr}};
  if (state.deployed_profile) out["deployedProfile"] = *state.deployed_profile;
  return out;
}

json pack_json(const std::vector<mods::PackCandidate>& candidates) {
  auto out = json::array();
  for (const auto& candidate : candidates) {
    out.push_back({{"mod", candidate.mod},
                   {"root", utf8(candidate.root)},
                   {"stem", candidate.stem},
                   {"general", candidate.general},
                   {"textures", candidate.textures},
                   {"skipReason", candidate.skip_reason}});
  }
  return json{{"mods", std::move(out)}};
}

mods::CkRequest ck_request(const json& request) {
  mods::CkRequest ck{path(request, "gamePath"), required(request, "job"), required(request, "plugin"), {}};
  if (const auto out = text(request, "outputDir"); !out.empty()) ck.output_dir = utf8_path(out);
  return ck;
}

std::vector<mods::FomodChoice> fomod_choices(const json& request) {
  std::vector<mods::FomodChoice> out;
  for (const auto& entry : request.value("choices", json::array())) {
    out.push_back({entry.at("step").get<std::size_t>(), entry.at("group").get<std::size_t>(),
                   entry.at("options").get<std::vector<std::size_t>>()});
  }
  return out;
}

json fomod_json(const mods::FomodPlan& plan) {
  auto steps = json::array();
  for (const auto& step : plan.steps) {
    auto groups = json::array();
    for (const auto& group : step.groups) {
      auto options = json::array();
      for (const auto& option : group.options) {
        options.push_back({{"index", option.index},
                           {"name", option.name},
                           {"description", option.description},
                           {"image", option.image},
                           {"type", option.type},
                           {"selected", option.selected},
                           {"locked", option.locked}});
      }
      groups.push_back(
          {{"index", group.index}, {"name", group.name}, {"type", group.type}, {"options", std::move(options)}});
    }
    steps.push_back({{"index", step.index}, {"name", step.name}, {"groups", std::move(groups)}});
  }
  return json{{"root", utf8(plan.root)},
              {"moduleName", plan.module_name},
              {"moduleImage", plan.module_image},
              {"blocked", plan.blocked},
              {"steps", std::move(steps)},
              {"files", plan.files.size()},
              {"errors", plan.errors},
              {"warnings", plan.warnings}};
}

json run_instance_op(std::string_view op, const json& request) {
  const auto dir = path(request, "instanceDir");
  if (op == "read_instance") return state_json(mods::read_instance(dir, text(request, "profile")));
  if (op == "select_profile") {
    mods::select_profile(dir, required(request, "profile"));
  } else if (op == "create_profile") {
    mods::create_profile(dir, required(request, "profile"), text(request, "copyFrom"),
                         optional_path(request, "pluginListPath"));
  } else if (op == "delete_profile") {
    mods::delete_profile(dir, required(request, "profile"));
  } else if (op == "install") {
    const auto result = mods::install_mod(dir, {path(request, "source"), required(request, "name"),
                                                text(request, "subfolder"), flag(request, "replace", false),
                                                flag(request, "ignoreFomod", false)});
    return json{{"name", result.name}, {"root", utf8(result.root)}, {"files", result.files}};
  } else if (op == "fomod_plan") {
    return fomod_json(mods::plan_fomod(dir, text(request, "profile"), path(request, "source"), fomod_choices(request)));
  } else if (op == "fomod_install") {
    const auto result = mods::install_fomod(dir, text(request, "profile"),
                                            {path(request, "source"), required(request, "name"), "",
                                             flag(request, "replace", false), false},
                                            fomod_choices(request));
    return json{{"name", result.name}, {"root", utf8(result.root)}, {"files", result.files}};
  } else if (op == "remove_mod") {
    mods::remove_mod(dir, required(request, "name"));
  } else if (op == "set_mod_enabled") {
    mods::set_mod_enabled(dir, required(request, "profile"), required(request, "name"),
                          flag(request, "enabled", false));
  } else if (op == "move_mod") {
    mods::move_mod(dir, required(request, "profile"), required(request, "name"), number(request, "offset"));
  } else if (op == "set_plugin_enabled") {
    mods::set_plugin_enabled(dir, required(request, "profile"), required(request, "name"),
                             flag(request, "enabled", false));
  } else if (op == "move_plugin") {
    mods::move_plugin(dir, required(request, "profile"), required(request, "name"), number(request, "offset"));
  } else if (op == "deploy") {
    mods::DeployRequest deploy{text(request, "profile"), flag(request, "copyOnly", false),
                               flag(request, "writePluginList", true), {}};
    if (const auto list = text(request, "pluginListPath"); !list.empty()) deploy.plugin_list_path = utf8_path(list);
    const auto report = mods::deploy(dir, deploy);
    return json{{"linked", report.linked},
                {"copied", report.copied},
                {"replaced", report.replaced},
                {"warnings", report.warnings}};
  } else if (op == "undeploy") {
    const auto report = mods::undeploy(dir);
    return json{{"removed", report.removed},
                {"restored", report.restored},
                {"movedToOverwrite", report.moved_to_overwrite},
                {"warnings", report.warnings}};
  } else if (op == "launch_plan") {
    const auto plan = mods::launch_plan(dir);
    return json{{"executable", utf8(plan.executable)},
                {"workingDir", utf8(plan.working_dir)},
                {"scriptExtender", plan.script_extender}};
  } else if (op == "vfs_launch") {
    const auto plan = mods::plan_vfs(dir, text(request, "profile"), optional_path(request, "pluginListPath"));
    const auto pid = mods::launch_in_vfs(plan, path(request, "usvfsDir"));
    return json{{"processId", pid},
                {"executable", utf8(plan.launch.executable)},
                {"scriptExtender", plan.launch.script_extender},
                {"links", plan.links.size()},
                {"warnings", plan.warnings}};
  } else {
    throw std::invalid_argument("unknown mods operation: " + std::string(op));
  }
  return json::object();
}

json run(std::string_view op, const json& request) {
  if (op == "create_instance") {
    mods::create_instance(path(request, "instanceDir"), path(request, "gamePath"),
                          optional_path(request, "pluginListPath"));
    return json::object();
  }
  if (op == "vfs_status") return json{{"processes", mods::vfs_process_count()}};
  if (op == "scan_mass_pack") return pack_json(mods::scan_mass_pack(path(request, "modsDir")));
  if (op == "set_aside") {
    const auto files = request.value("files", std::vector<std::string>{});
    return json{{"moved", mods::set_aside(path(request, "modRoot"), files, path(request, "destination"))}};
  }
  if (op == "write_archlist") {
    return json{{"files", mods::write_archlist(path(request, "sourceDir"), path(request, "output"))}};
  }
  if (op == "ck_backup") {
    const auto backup = mods::backup_ck_job(ck_request(request));
    return json{{"folder", utf8(backup.folder)}, {"files", backup.files}};
  }
  if (op == "ck_merge") {
    const auto kind = required(request, "kind");
    if (kind != "precombined" && kind != "previs") throw std::invalid_argument("unknown merge: " + kind);
    const auto merge = kind == "previs" ? fo4::previs::CkMergeKind::previs : fo4::previs::CkMergeKind::precombined;
    const mods::CkRequest ck{path(request, "gamePath"), "merge-" + kind, required(request, "plugin"), {}};
    const auto backup = mods::backup_ck_job(ck);
    const auto result = fo4::previs::merge_ck_output(ck.game_path / "Data", ck.plugin, merge);
    return json{{"cells", result.cells},
                {"skipped", result.skipped},
                {"addedMasters", result.added_masters},
                {"warnings", result.warnings},
                {"backup", utf8(backup.folder)}};
  }
  if (op == "ck_restore") {
    const auto restored = mods::restore_ck_backup(path(request, "gamePath"), optional_path(request, "backup"));
    return json{{"folder", utf8(restored.folder)}, {"restored", restored.restored}, {"moved", restored.moved}};
  }
  if (op == "ck_plan") {
    const auto ck = ck_request(request);
    const auto plan = mods::plan_ck_job(ck);
    return json{{"executable", utf8(plan.executable)},
                {"workingDir", utf8(plan.working_dir)},
                {"args", plan.args},
                {"expectedOutputs", paths(plan.expected_outputs)},
                {"warnings", plan.warnings}};
  }
  return run_instance_op(op, request);
}

}  // namespace

extern "C" {

radicle_status radicle_mods_run_json(const char* op, const char* request_json, uint8_t** out_json, size_t* out_size) {
  clear_error();
  if (!all_present(op, request_json, out_json, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "op, request_json, out_json and out_size are required");
  }
  *out_json = nullptr;
  *out_size = 0;
  return guard_io_exceptions("unknown exception in a mods operation", [&]() -> radicle_status {
    const auto request = json::parse(request_json, nullptr, false);
    if (request.is_discarded() || !request.is_object()) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "request_json must be a JSON object");
    }
    return copy_out_bytes(std::string_view(run(op, request).dump()), out_json, out_size);
  });
}

}  // extern "C"
