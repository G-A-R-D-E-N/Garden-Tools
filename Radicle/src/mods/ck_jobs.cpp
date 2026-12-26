#include "fo4/mods/ck_jobs.hpp"

#include "mods_internal.hpp"

#include <stdexcept>

namespace fo4::mods {
namespace {

namespace fs = std::filesystem;

}  // namespace

CkPlan plan_ck_job(const CkRequest& request) {
  const auto plugin = io::from_utf8(request.plugin);
  if (plugin.empty() || plugin.has_parent_path() || plugin.has_root_path() || !detail::is_plugin_file(plugin)) {
    throw std::invalid_argument("name a plugin file (.esp, .esm or .esl) without a path");
  }
  CkPlan plan;
  plan.working_dir = request.game_path;
  plan.executable = detail::join_existing(request.game_path, "CreationKit.exe");
  if (!fs::is_regular_file(plan.executable)) {
    throw std::invalid_argument("CreationKit.exe is not in " + io::utf8(request.game_path));
  }
  const auto data = detail::join_existing(request.game_path, "Data");
  if (!fs::is_regular_file(detail::join_existing(data, plugin))) {
    throw std::invalid_argument("the plugin is not in the game's Data folder: " + request.plugin);
  }
  const auto stem = io::utf8(plugin.stem());

  if (request.job == "precombined") {
    plan.args = {"-GeneratePrecombined:" + request.plugin, "clean", "all"};
    plan.expected_outputs = {data / "CombinedObjects.esp"};
    plan.warnings.push_back("run Merge CombinedObjects.esp after the job finishes");
  } else if (request.job == "compress-psg") {
    plan.args = {"-CompressPSG:" + request.plugin};
    plan.expected_outputs = {data / io::from_utf8(stem + " - Geometry.csg")};
  } else if (request.job == "build-cdx") {
    plan.args = {"-BuildCDX:" + request.plugin};
    plan.expected_outputs = {data / io::from_utf8(stem + ".cdx")};
  } else if (request.job == "previs") {
    plan.args = {"-GeneratePreVisData:" + request.plugin, "clean", "all"};
    plan.expected_outputs = {data / "PreVis.esp"};
    plan.warnings.push_back("run Merge PreVis.esp after the job finishes");
  } else if (request.job == "animdata") {
    if (request.output_dir.empty()) throw std::invalid_argument("animdata needs an output folder");
    detail::require_dedicated_output(request.output_dir);
    plan.args = {"-GenerateAnimInfo:" + request.plugin, io::utf8(data), io::utf8(request.output_dir)};
    plan.expected_outputs = {request.output_dir};
  } else {
    throw std::invalid_argument("unknown Creation Kit job: " + request.job);
  }

  for (const auto* name : {"d3d11.dll", "dxgi.dll", "d3d9.dll"}) {
    if (fs::exists(detail::join_existing(request.game_path, name))) {
      plan.warnings.push_back(std::string(name) + " in the game folder can stop the Creation Kit from starting");
    }
  }
  return plan;
}

}  // namespace fo4::mods
