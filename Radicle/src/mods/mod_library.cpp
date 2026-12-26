#include "fo4/mods/mod_manager.hpp"

#include "mods_internal.hpp"

#include "fo4/io/atomic_write.hpp"
#include "fo4/loadorder/mo2_profile.hpp"

#include <fstream>
#include <map>
#include <set>
#include <span>
#include <stdexcept>
#include <system_error>

namespace fo4::mods {
namespace {

namespace fs = std::filesystem;
using detail::lower;

struct ModLine {
  char state{'-'};
  std::string name;
};

std::vector<std::string> read_lines(const fs::path& path) {
  std::vector<std::string> lines;
  std::ifstream in{path, std::ios::binary};
  for (std::string line; std::getline(in, line);) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    lines.push_back(std::move(line));
  }
  return lines;
}

void write_lines(const fs::path& path, const std::vector<std::string>& lines) {
  std::string text;
  for (const auto& line : lines)
    text += line + "\r\n";
  io::write_file_atomic(path, std::as_bytes(std::span(text)));
}

void require_name(std::string_view name, const char* what) {
  const bool bad = name.empty() || name.front() == '.' || name.back() == '.' || name.back() == ' ' ||
                   name.find_first_of("<>:\"/\\|?*\r\n") != std::string_view::npos;
  if (bad)
    throw std::invalid_argument(std::string(what) + " is not a usable folder name: " + std::string(name));
}

loadorder::Mo2Instance require_instance(const fs::path& instance_dir) {
  if (!fs::is_regular_file(instance_dir / "ModOrganizer.ini")) {
    throw std::invalid_argument("not a mod manager instance (no ModOrganizer.ini): " + io::utf8(instance_dir));
  }
  return loadorder::read_mo2_instance(instance_dir);
}

void require_not_deployed(const fs::path& instance_dir) {
  if (fs::exists(instance_dir / detail::k_manifest_name)) {
    throw std::invalid_argument("mods are deployed; undeploy before changing installed mod files");
  }
}

fs::path profile_dir(const loadorder::Mo2Instance& instance, std::string_view profile) {
  require_name(profile, "profile name");
  return instance.profiles_dir / io::from_utf8(profile);
}

fs::path require_profile(const loadorder::Mo2Instance& instance, std::string_view profile) {
  const auto dir = profile_dir(instance, profile.empty() ? std::string_view{instance.selected_profile} : profile);
  if (!fs::is_directory(dir))
    throw std::invalid_argument("no such profile: " + io::utf8(dir.filename()));
  return dir;
}

std::vector<std::string> profile_names(const loadorder::Mo2Instance& instance) {
  std::vector<std::string> names;
  std::error_code ec;
  for (const auto& entry : fs::directory_iterator{instance.profiles_dir, ec}) {
    if (entry.is_directory())
      names.push_back(io::utf8(entry.path().filename()));
  }
  std::sort(names.begin(), names.end(), [](const auto& a, const auto& b) { return lower(a) < lower(b); });
  return names;
}

std::vector<std::string> installed_mods(const loadorder::Mo2Instance& instance) {
  std::vector<std::string> names;
  std::error_code ec;
  for (const auto& entry : fs::directory_iterator{instance.mods_dir, ec}) {
    const auto name = io::utf8(entry.path().filename());
    if (entry.is_directory() && !name.empty() && name.front() != '.')
      names.push_back(name);
  }
  std::sort(names.begin(), names.end(), [](const auto& a, const auto& b) { return lower(a) < lower(b); });
  return names;
}

// A replace interrupted between its two renames leaves the only copy of a mod under ".name.replaced".
void recover_replacements(const fs::path& mods_dir) {
  std::error_code ec;
  std::vector<fs::path> left;
  for (fs::directory_iterator it(mods_dir, ec), end; !ec && it != end; it.increment(ec)) {
    const auto name = io::utf8(it->path().filename());
    if (name.size() > 10 && name.starts_with('.') && name.ends_with(".replaced"))
      left.push_back(it->path());
  }
  for (const auto& previous : left) {
    const auto name = io::utf8(previous.filename());
    const auto target = mods_dir / io::from_utf8(name.substr(1, name.size() - 10));
    if (!fs::exists(target, ec))
      fs::rename(previous, target, ec);
  }
}

// Every installed folder has one line; lines for removed folders drop, unmanaged lines stay.
std::vector<ModLine> read_mod_lines(const loadorder::Mo2Instance& instance, const fs::path& profile) {
  recover_replacements(instance.mods_dir);
  const auto installed = installed_mods(instance);
  std::set<std::string> missing;
  for (const auto& name : installed)
    missing.insert(lower(name));
  std::vector<ModLine> lines;
  for (const auto& raw : read_lines(profile / "modlist.txt")) {
    if (raw.size() < 2 || (raw.front() != '+' && raw.front() != '-' && raw.front() != '*'))
      continue;
    ModLine line{raw.front(), raw.substr(1)};
    const bool present = missing.erase(lower(line.name)) != 0;
    if (present || line.state == '*' || line.name.ends_with("_separator"))
      lines.push_back(std::move(line));
  }
  std::vector<ModLine> fresh;
  for (const auto& name : installed) {
    if (missing.contains(lower(name)))
      fresh.push_back({'-', name});
  }
  lines.insert(lines.begin(), fresh.begin(), fresh.end());
  return lines;
}

void write_mod_lines(const fs::path& profile, const std::vector<ModLine>& lines) {
  std::vector<std::string> out{"# This file was written by FO4IDE."};
  for (const auto& line : lines)
    out.push_back(line.state + line.name);
  write_lines(profile / "modlist.txt", out);
}

// Plugin names at the top of the enabled mods and overwrite, then those already in the game Data folder.
std::map<std::string, std::pair<std::string, bool>> available_plugins(const loadorder::Mo2Instance& instance,
                                                                      const std::vector<ModLine>& mods) {
  std::map<std::string, std::pair<std::string, bool>> found;
  const auto add = [&found](const fs::path& folder, bool from_mod) {
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator{folder, ec}) {
      if (!entry.is_regular_file() || !detail::is_plugin_file(entry.path()))
        continue;
      const auto name = io::utf8(entry.path().filename());
      found.try_emplace(lower(name), name, from_mod);
    }
  };
  for (const auto& mod : mods) {
    if (mod.state == '+')
      add(instance.mods_dir / io::from_utf8(mod.name), true);
  }
  add(instance.overwrite_dir, true);
  add(instance.data_dir, false);
  return found;
}

// A plugin a mod provides joins the list active; one only in the game Data folder keeps the list's state.
loadorder::PluginList synced_plugins(const loadorder::Mo2Instance& instance, const fs::path& profile,
                                     const std::vector<ModLine>& mods) {
  auto available = available_plugins(instance, mods);
  const auto path = profile / "plugins.txt";
  const auto stored = fs::is_regular_file(path) ? loadorder::read_plugin_list(path) : loadorder::PluginList{};
  loadorder::PluginList result;
  for (const auto& entry : stored.entries) {
    if (available.erase(lower(entry.name)) != 0)
      result.entries.push_back(entry);
  }
  for (const auto& [key, plugin] : available) {
    if (plugin.second)
      result.entries.push_back({plugin.first, true, 0});
  }
  return result;
}

void sync_profile(const loadorder::Mo2Instance& instance, const fs::path& profile, const std::vector<ModLine>& mods) {
  write_mod_lines(profile, mods);
  loadorder::write_plugin_list(profile / "plugins.txt", synced_plugins(instance, profile, mods));
}

template <typename Rows, typename Name>
std::size_t row_index(const Rows& rows, std::string_view name, Name name_of, const char* what) {
  const auto wanted = lower(name);
  for (std::size_t index = 0; index < rows.size(); ++index) {
    if (lower(name_of(rows[index])) == wanted)
      return index;
  }
  throw std::invalid_argument(std::string(what) + " is not in the profile: " + std::string(name));
}

template <typename Row> void move_row(std::vector<Row>& rows, std::size_t from, int offset) {
  const auto last = static_cast<long long>(rows.size()) - 1;
  const auto to = static_cast<std::size_t>(std::clamp(static_cast<long long>(from) + offset, 0LL, last));
  auto row = std::move(rows[from]);
  rows.erase(rows.begin() + static_cast<std::ptrdiff_t>(from));
  rows.insert(rows.begin() + static_cast<std::ptrdiff_t>(to), std::move(row));
}

const auto mod_name_of = [](const ModLine& line) -> std::string_view { return line.name; };
const auto plugin_name_of = [](const loadorder::PluginListEntry& entry) -> std::string_view { return entry.name; };

// The folder whose contents belong directly under Data.
fs::path data_root(fs::path root) {
  for (;;) {
    std::vector<fs::path> folders;
    bool plugin_or_archive = false;
    std::size_t files = 0;
    fs::path data;
    bool asset_folder = false;
    for (const auto& entry : fs::directory_iterator{root}) {
      if (entry.is_directory()) {
        const auto name = io::utf8(entry.path().filename());
        if (lower(name) == "data")
          data = entry.path();
        asset_folder = asset_folder || detail::is_asset_folder(name) || lower(name) == "f4se";
        folders.push_back(entry.path());
      } else {
        ++files;
        plugin_or_archive = plugin_or_archive || detail::is_plugin_file(entry.path()) ||
                            detail::lower_extension(entry.path()) == ".ba2";
      }
    }
    if (plugin_or_archive || asset_folder)
      return root;
    if (!data.empty()) {
      root = data;
    } else if (folders.size() == 1 && files == 0) {
      root = folders.front();
    } else {
      return root;
    }
  }
}

fs::path fomod_folder(const fs::path& root) {
  const auto candidate = detail::join_existing(root, fs::path("fomod") / "ModuleConfig.xml");
  return fs::is_regular_file(candidate) ? candidate : fs::path{};
}

// The game's current list is the starting order; entries for absent plugins drop when the profile is read.
void seed_plugins(const fs::path& profile, const fs::path& plugin_list_path) {
  const auto list = detail::game_plugin_list(plugin_list_path);
  if (!list.empty() && fs::is_regular_file(list))
    fs::copy_file(list, profile / "plugins.txt");
}

}  // namespace

void create_instance(const fs::path& instance_dir, const fs::path& game_path, const fs::path& plugin_list_path) {
  if (instance_dir.empty())
    throw std::invalid_argument("an instance folder is required");
  if (fs::exists(instance_dir / "ModOrganizer.ini")) {
    throw std::invalid_argument("the folder already holds an instance: " + io::utf8(instance_dir));
  }
  if (!fs::is_directory(detail::join_existing(game_path, "Data"))) {
    throw std::invalid_argument("the game folder has no Data folder: " + io::utf8(game_path));
  }
  for (const auto* folder : {"mods", "overwrite", "downloads", "profiles/Default"}) {
    fs::create_directories(instance_dir / folder);
  }
  write_lines(
      instance_dir / "ModOrganizer.ini",
      {"[General]", "gameName=Fallout 4", "gamePath=" + io::generic_utf8(game_path), "selected_profile=Default"});
  if (!fs::exists(instance_dir / "profiles" / "Default" / "plugins.txt")) {
    seed_plugins(instance_dir / "profiles" / "Default", plugin_list_path);
  }
}

InstanceState read_instance(const fs::path& instance_dir, std::string_view profile) {
  const auto instance = require_instance(instance_dir);
  const auto dir = require_profile(instance, profile);
  const auto lines = read_mod_lines(instance, dir);
  InstanceState state;
  state.instance_dir = instance_dir;
  state.game_path = instance.game_path;
  state.data_dir = instance.data_dir;
  state.mods_dir = instance.mods_dir;
  state.overwrite_dir = instance.overwrite_dir;
  state.profile = io::utf8(dir.filename());
  state.selected_profile = instance.selected_profile;
  state.profiles = profile_names(instance);
  for (const auto& line : lines) {
    state.mods.push_back({line.name, line.state == '+', line.state == '*', line.name.ends_with("_separator")});
  }
  state.plugins = synced_plugins(instance, dir, lines).entries;
  state.deployed_profile = detail::deployed_profile(instance_dir);
  return state;
}

void select_profile(const fs::path& instance_dir, std::string_view profile) {
  const auto instance = require_instance(instance_dir);
  const auto name = io::utf8(require_profile(instance, profile).filename());
  auto lines = read_lines(instance_dir / "ModOrganizer.ini");
  const auto setting = "selected_profile=" + name;
  bool written = false;
  std::size_t general = lines.size();
  for (std::size_t index = 0; index < lines.size(); ++index) {
    if (lines[index].starts_with("selected_profile=")) {
      lines[index] = setting;
      written = true;
    } else if (lower(lines[index]) == "[general]") {
      general = index + 1;
    }
  }
  if (!written)
    lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(general), setting);
  write_lines(instance_dir / "ModOrganizer.ini", lines);
}

void create_profile(const fs::path& instance_dir, std::string_view profile, std::string_view copy_from,
                    const fs::path& plugin_list_path) {
  const auto instance = require_instance(instance_dir);
  const auto dir = profile_dir(instance, profile);
  if (fs::exists(dir))
    throw std::invalid_argument("the profile already exists: " + std::string(profile));
  const auto source = copy_from.empty() ? fs::path{} : require_profile(instance, copy_from);
  fs::create_directories(dir);
  if (source.empty()) {
    seed_plugins(dir, plugin_list_path);
  } else {
    for (const auto* file : {"modlist.txt", "plugins.txt"}) {
      if (fs::is_regular_file(source / file))
        fs::copy_file(source / file, dir / file);
    }
  }
}

void delete_profile(const fs::path& instance_dir, std::string_view profile) {
  const auto instance = require_instance(instance_dir);
  const auto dir = require_profile(instance, profile);
  if (lower(io::utf8(dir.filename())) == lower(instance.selected_profile)) {
    throw std::invalid_argument("the selected profile cannot be deleted");
  }
  fs::remove_all(dir);
}

InstallResult install_mod(const fs::path& instance_dir, const InstallRequest& request) {
  if (!fs::is_directory(request.source)) {
    throw std::invalid_argument("the source is not a folder: " + io::utf8(request.source));
  }
  fs::path root;
  if (request.subfolder.empty()) {
    root = data_root(request.source);
  } else {
    const auto relative = io::from_utf8(request.subfolder).lexically_normal();
    if (!detail::stays_inside(relative)) {
      throw std::invalid_argument("the subfolder must stay inside the source");
    }
    root = detail::join_existing(request.source, relative);
    if (!fs::is_directory(root))
      throw std::invalid_argument("no such subfolder: " + request.subfolder);
  }
  if (!request.ignore_fomod && request.subfolder.empty() &&
      (!fomod_folder(request.source).empty() || !fomod_folder(root).empty())) {
    throw std::invalid_argument(
        "this mod has a FOMOD installer; run its wizard, choose a subfolder or install every file");
  }
  std::vector<detail::PlacedFile> files;
  for (const auto& file : detail::regular_files(root))
    files.push_back({root / file, file});
  return detail::place_mod(instance_dir, request, files, root);
}

InstallResult detail::place_mod(const fs::path& instance_dir, const InstallRequest& request,
                                const std::vector<PlacedFile>& files, const fs::path& root) {
  const auto instance = require_instance(instance_dir);
  require_name(request.name, "mod name");
  const auto target = instance.mods_dir / io::from_utf8(request.name);
  const auto previous = instance.mods_dir / io::from_utf8("." + request.name + ".replaced");
  // A replace interrupted between its two renames left the only copy of the mod here.
  if (!fs::exists(target) && fs::is_directory(previous))
    fs::rename(previous, target);
  const bool replacing = fs::exists(target);
  if (replacing) {
    if (!request.replace)
      throw std::invalid_argument("a mod with this name is already installed: " + request.name);
    require_not_deployed(instance_dir);
  }
  if (files.empty())
    throw std::invalid_argument("there are no files to install in " + io::utf8(root));

  const auto staging = instance.mods_dir / io::from_utf8("." + request.name + ".installing");
  fs::remove_all(staging);
  try {
    for (const auto& file : files) {
      fs::create_directories((staging / file.relative).parent_path());
      fs::copy_file(file.source, staging / file.relative);
    }
    if (replacing) {
      fs::remove_all(previous);
      fs::rename(target, previous);
    }
    try {
      fs::rename(staging, target);
    } catch (...) {
      std::error_code ignored;
      if (replacing)
        fs::rename(previous, target, ignored);
      throw;
    }
  } catch (...) {
    std::error_code ignored;
    fs::remove_all(staging, ignored);
    throw;
  }
  // The new files are in place; a leftover hidden copy is removed by the next replace.
  std::error_code leftover;
  fs::remove_all(previous, leftover);
  for (const auto& name : profile_names(instance)) {
    const auto dir = profile_dir(instance, name);
    sync_profile(instance, dir, read_mod_lines(instance, dir));
  }
  return {request.name, root, files.size()};
}

void remove_mod(const fs::path& instance_dir, std::string_view name) {
  const auto instance = require_instance(instance_dir);
  require_name(name, "mod name");
  require_not_deployed(instance_dir);
  const auto target = instance.mods_dir / io::from_utf8(name);
  if (!fs::is_directory(target) || fs::is_symlink(target)) {
    throw std::invalid_argument("no such installed mod: " + std::string(name));
  }
  fs::remove_all(target);
  for (const auto& profile : profile_names(instance)) {
    const auto dir = profile_dir(instance, profile);
    sync_profile(instance, dir, read_mod_lines(instance, dir));
  }
}

void set_mod_enabled(const fs::path& instance_dir, std::string_view profile, std::string_view name, bool enabled) {
  const auto instance = require_instance(instance_dir);
  const auto dir = require_profile(instance, profile);
  auto lines = read_mod_lines(instance, dir);
  auto& line = lines[row_index(lines, name, mod_name_of, "mod")];
  if (line.state == '*')
    throw std::invalid_argument("unmanaged entries cannot be toggled: " + line.name);
  line.state = enabled ? '+' : '-';
  sync_profile(instance, dir, lines);
}

void move_mod(const fs::path& instance_dir, std::string_view profile, std::string_view name, int offset) {
  const auto instance = require_instance(instance_dir);
  const auto dir = require_profile(instance, profile);
  auto lines = read_mod_lines(instance, dir);
  move_row(lines, row_index(lines, name, mod_name_of, "mod"), offset);
  sync_profile(instance, dir, lines);
}

void set_plugin_enabled(const fs::path& instance_dir, std::string_view profile, std::string_view name, bool enabled) {
  const auto instance = require_instance(instance_dir);
  const auto dir = require_profile(instance, profile);
  const auto lines = read_mod_lines(instance, dir);
  auto plugins = synced_plugins(instance, dir, lines);
  const auto wanted = lower(name);
  bool found = false;
  for (auto& entry : plugins.entries) {
    if (lower(entry.name) != wanted)
      continue;
    entry.active = enabled;
    found = true;
  }
  if (!found) {
    const auto available = available_plugins(instance, lines);
    const auto match = available.find(wanted);
    if (match == available.end())
      throw std::invalid_argument("no such plugin: " + std::string(name));
    plugins.entries.push_back({match->second.first, enabled, 0});
  }
  loadorder::write_plugin_list(dir / "plugins.txt", plugins);
}

void move_plugin(const fs::path& instance_dir, std::string_view profile, std::string_view name, int offset) {
  const auto instance = require_instance(instance_dir);
  const auto dir = require_profile(instance, profile);
  auto plugins = synced_plugins(instance, dir, read_mod_lines(instance, dir));
  move_row(plugins.entries, row_index(plugins.entries, name, plugin_name_of, "plugin"), offset);
  loadorder::write_plugin_list(dir / "plugins.txt", plugins);
}

}  // namespace fo4::mods
