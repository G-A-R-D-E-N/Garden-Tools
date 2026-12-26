#pragma once

#include "fo4/loadorder/load_order_files.hpp"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::loadorder {

struct Mo2Instance {
  std::filesystem::path instance_dir;
  std::string selected_profile;
  std::filesystem::path game_path;
  std::filesystem::path data_dir;
  std::filesystem::path base_dir;
  std::filesystem::path mods_dir;
  std::filesystem::path overwrite_dir;
  std::filesystem::path profiles_dir;
  std::filesystem::path unreadable_data_dir;  // a Data folder lookup that failed, not one that is absent
};

struct Mo2Mod {
  std::string name;
  bool enabled = false;
  bool is_separator = false;
};

struct Mo2Profile {
  std::string name;
  std::vector<Mo2Mod> mods_high_to_low;
  PluginList plugins;
};

using Mo2PathTranslator = std::function<std::filesystem::path(std::string)>;

std::filesystem::path mo2_wine_native_path(std::string_view value, const std::filesystem::path& wine_prefix,
                                           const std::filesystem::path& host_root = "/");

Mo2Instance read_mo2_instance(const std::filesystem::path& instance_dir, const Mo2PathTranslator& translate = {});
Mo2Profile read_mo2_mod_list(const Mo2Instance& instance, std::string_view profile);
Mo2Profile read_mo2_profile(const Mo2Instance& instance, std::string_view profile);
std::vector<std::filesystem::path> mo2_asset_roots_low_to_high(const Mo2Instance& instance, const Mo2Profile& profile);
std::map<std::string, std::filesystem::path> mo2_resolve_plugin_paths(const Mo2Instance& instance,
                                                                      const Mo2Profile& profile);
// Invariant: the game master, official plugins and the first game-folder .ccc list come first, then active profile plugins in plugins.txt order; names without a file in any root are dropped.
std::vector<std::filesystem::path> mo2_active_plugin_paths(const Mo2Instance& instance, const Mo2Profile& profile,
                                                           OfficialTable table);
std::filesystem::path my_games_config_dir();
// Invariant: an empty instance dir reads my_games_dir; an empty profile is the instance's selected one.
std::vector<std::string> read_ini_archive_list(const std::filesystem::path& mo2_instance_dir, std::string_view mo2_profile,
                                               const std::filesystem::path& my_games_dir);

}  // namespace fo4::loadorder
