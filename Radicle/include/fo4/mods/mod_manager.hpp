#pragma once

#include "fo4/loadorder/load_order_files.hpp"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::mods {

struct ModRow {
  std::string name;
  bool enabled{false};
  bool unmanaged{false};
  bool separator{false};
};

struct InstanceState {
  std::filesystem::path instance_dir;
  std::filesystem::path game_path;
  std::filesystem::path data_dir;
  std::filesystem::path mods_dir;
  std::filesystem::path overwrite_dir;
  std::string profile;
  std::string selected_profile;
  std::vector<std::string> profiles;
  // Invariant: highest priority first, the order modlist.txt stores.
  std::vector<ModRow> mods;
  std::vector<loadorder::PluginListEntry> plugins;
  std::optional<std::string> deployed_profile;
};

// Requires: instance_dir holds no ModOrganizer.ini and game_path is a directory with a Data folder.
void create_instance(const std::filesystem::path& instance_dir, const std::filesystem::path& game_path,
                     const std::filesystem::path& plugin_list_path = {});

// An empty profile reads the selected one. Throws std::invalid_argument when instance_dir is not an instance.
InstanceState read_instance(const std::filesystem::path& instance_dir, std::string_view profile = {});

void select_profile(const std::filesystem::path& instance_dir, std::string_view profile);
// An empty copy_from starts the profile from the game's Plugins.txt, as does create_instance; an empty
// plugin_list_path selects the game's own.
void create_profile(const std::filesystem::path& instance_dir, std::string_view profile, std::string_view copy_from,
                    const std::filesystem::path& plugin_list_path = {});
void delete_profile(const std::filesystem::path& instance_dir, std::string_view profile);

struct InstallRequest {
  std::filesystem::path source;
  std::string name;
  std::string subfolder;
  bool replace{false};
  bool ignore_fomod{false};
};

struct InstallResult {
  std::string name;
  std::filesystem::path root;
  std::size_t files{0};
};

InstallResult install_mod(const std::filesystem::path& instance_dir, const InstallRequest& request);
void remove_mod(const std::filesystem::path& instance_dir, std::string_view name);

void set_mod_enabled(const std::filesystem::path& instance_dir, std::string_view profile, std::string_view name,
                     bool enabled);
// A negative offset raises priority.
void move_mod(const std::filesystem::path& instance_dir, std::string_view profile, std::string_view name, int offset);
void set_plugin_enabled(const std::filesystem::path& instance_dir, std::string_view profile, std::string_view name,
                        bool enabled);
// A negative offset loads the plugin earlier.
void move_plugin(const std::filesystem::path& instance_dir, std::string_view profile, std::string_view name,
                 int offset);

struct DeployRequest {
  std::string profile;
  bool copy_only{false};
  bool write_plugin_list{true};
  // Empty selects the game's own Plugins.txt under LOCALAPPDATA.
  std::filesystem::path plugin_list_path;
};

struct DeployReport {
  std::size_t linked{0};
  std::size_t copied{0};
  std::size_t replaced{0};
  std::vector<std::string> warnings;
};

struct UndeployReport {
  std::size_t removed{0};
  std::size_t restored{0};
  std::size_t moved_to_overwrite{0};
  std::vector<std::string> warnings;
};

DeployReport deploy(const std::filesystem::path& instance_dir, const DeployRequest& request);
UndeployReport undeploy(const std::filesystem::path& instance_dir);

struct LaunchPlan {
  std::filesystem::path executable;
  std::filesystem::path working_dir;
  bool script_extender{false};
};

LaunchPlan launch_plan(const std::filesystem::path& instance_dir);

struct VfsLink {
  std::filesystem::path source;
  std::filesystem::path destination;
  bool directory{true};
  bool create_target{false};
};

struct VfsPlan {
  // Invariant: in linking order, so a later link wins.
  std::vector<VfsLink> links;
  LaunchPlan launch;
  std::vector<std::string> warnings;
};

// An empty plugin_list_path selects the game's own. Writes the list the game will see into the instance.
VfsPlan plan_vfs(const std::filesystem::path& instance_dir, std::string_view profile,
                 const std::filesystem::path& plugin_list_path = {});

}  // namespace fo4::mods
