#pragma once

#include "fo4/plugin_core/container.hpp"

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::mod {

inline constexpr std::string_view k_project_file = "fo4mod.json";

struct ModProjectRequest {
  std::filesystem::path root;
  bool dry_run{false};
  bool overwrite{false};
  bool loose{false};
  std::string name;
  std::string plugin;
  std::vector<std::string> masters;
  std::filesystem::path target;
  bool enable{false};
  std::filesystem::path plugins_list;
  std::filesystem::path from;
  std::string record;
  std::string language{"en"};
  std::vector<std::filesystem::path> asset_roots;
  std::vector<std::filesystem::path> archives;
};

struct ModProjectAction {
  std::string op;
  std::string path;
  std::string detail;
};

struct ModProjectReport {
  std::string name;
  std::string plugin;
  bool dry_run{false};
  std::vector<std::string> sources;
  std::vector<std::string> scripts;
  std::string script_source_dir;
  std::string script_output_dir;
  std::string deployed_to;
  std::string plugins_list;
  std::vector<ModProjectAction> actions;
  std::vector<std::string> notes;
};

// Constraint: every call below writes nothing when request.dry_run is set.
// The source of request.plugin in this mod, or an empty plugin when it has none yet.
Plugin read_mod_source(const ModProjectRequest& request);
ModProjectReport write_mod_source(const ModProjectRequest& request, const Plugin& plugin);
ModProjectReport create_mod_project(const ModProjectRequest& request);
ModProjectReport describe_mod_project(const ModProjectRequest& request);
ModProjectReport build_mod_project(const ModProjectRequest& request);
// Requires: the caller compiles the listed scripts from script_source_dir into script_output_dir; stale .pex there are removed first.
ModProjectReport prepare_mod_scripts(const ModProjectRequest& request);
ModProjectReport pack_mod_project(const ModProjectRequest& request);
ModProjectReport deploy_mod_project(const ModProjectRequest& request);
ModProjectReport undeploy_mod_project(const ModProjectRequest& request);

}  // namespace fo4::mod
