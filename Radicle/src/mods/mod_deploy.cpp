#include "fo4/mods/mod_manager.hpp"

#include "mods_internal.hpp"

#include "fo4/io/atomic_write.hpp"
#include "fo4/policy/official.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fo4::mods {
namespace {

namespace fs = std::filesystem;
using detail::lower;
using nlohmann::json;

constexpr const char* k_backup_folder = "deploy-backup";
constexpr const char* k_plugin_list_backup = "deploy-backup-plugins.txt";
constexpr const char* k_plugin_list_written = "deploy-written-plugins.txt";
constexpr const char* k_replaced_folder = "overwrite-replaced";
// Kept in the game's Data folder, so a second instance sees that it is taken.
constexpr const char* k_data_marker = "fo4ide-deployed.txt";

struct Source {
  fs::path relative;
  fs::path file;
};

std::int64_t write_stamp(const fs::path& path) {
  return static_cast<std::int64_t>(fs::last_write_time(path).time_since_epoch().count());
}

void save_manifest(const fs::path& instance_dir, const json& manifest) {
  const auto text = manifest.dump(1);
  io::write_file_atomic(instance_dir / detail::k_manifest_name, std::as_bytes(std::span(text)));
}

json load_manifest(const fs::path& instance_dir) {
  std::ifstream in{instance_dir / detail::k_manifest_name, std::ios::binary};
  if (!in)
    throw std::invalid_argument("nothing is deployed");
  auto manifest = json::parse(in, nullptr, false);
  if (manifest.is_discarded() || !manifest.is_object() || !manifest.contains("files")) {
    throw std::runtime_error("the deployment record is damaged: " + io::utf8(instance_dir / detail::k_manifest_name));
  }
  return manifest;
}

// A rename that falls back to copy and remove when the two paths sit on different volumes.
void move_file(const fs::path& from, const fs::path& to) {
  fs::create_directories(to.parent_path());
  std::error_code ec;
  fs::rename(from, to, ec);
  if (!ec)
    return;
  // Constraint: a copy takes its final name only once complete, so an interrupted move leaves no short backup.
  auto part = to;
  part += ".part";
  try {
    fs::copy_file(from, part, fs::copy_options::overwrite_existing);
    fs::rename(part, to);
  } catch (...) {
    fs::remove(part, ec);
    throw;
  }
  fs::remove(from, ec);
  if (ec) {
    std::error_code ignored;
    fs::remove(to, ignored);
    throw fs::filesystem_error("cannot move the file", from, to, ec);
  }
}

fs::path free_name(const fs::path& wanted) {
  auto name = wanted;
  for (int number = 2; fs::exists(name); ++number) {
    name = wanted;
    name += "." + std::to_string(number);
  }
  return name;
}

std::optional<std::string> read_bytes(const fs::path& path) {
  std::ifstream in{path, std::ios::binary};
  if (!in)
    return std::nullopt;
  return std::string{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

bool same_content(const fs::path& left, const fs::path& right) {
  const auto a = read_bytes(left);
  return a && a == read_bytes(right);
}

bool read_only(const fs::path& path) {
  std::error_code ec;
  const auto status = fs::status(path, ec);
  return !ec && fs::is_regular_file(status) && (status.permissions() & fs::perms::owner_write) == fs::perms::none;
}

bool same_folder(const fs::path& left, const fs::path& right) {
  std::error_code ec;
  if (fs::equivalent(left, right, ec) && !ec)
    return true;
  return lower(io::generic_utf8(left.lexically_normal())) == lower(io::generic_utf8(right.lexically_normal()));
}

// The file Data ends up with takes its real name in overwrite; a copy already there is moved out of the deploy.
void keep_in_overwrite(const fs::path& instance_dir, const fs::path& overwrite, const fs::path& relative,
                       const fs::path& target, std::vector<std::string>& warnings) {
  const auto kept = overwrite / relative;
  fs::path older;
  if (fs::is_regular_file(kept)) {
    older = free_name(instance_dir / k_replaced_folder / relative);
    move_file(kept, older);
  }
  try {
    move_file(target, kept);
  } catch (...) {
    if (!older.empty()) {
      std::error_code ignored;
      fs::rename(older, kept, ignored);
    }
    throw;
  }
  if (!older.empty()) {
    warnings.push_back(io::generic_utf8(relative) + ": the newer file is now in overwrite; the older copy moved to " +
                       io::utf8(older));
  }
}

// Never throws for a list that cannot be written, so it cannot keep the game files deployed.
void restore_plugin_list(const fs::path& instance_dir, const json& manifest, std::vector<std::string>& warnings) {
  const auto plugin_list = io::from_utf8(manifest.at("pluginList").get<std::string>());
  const auto saved = instance_dir / k_plugin_list_backup;
  const auto written = instance_dir / k_plugin_list_written;
  std::error_code ec;
  if (!manifest.at("pluginListBackup").get<bool>()) {
    if (fs::is_regular_file(plugin_list, ec)) {
      if (!same_content(plugin_list, written)) {
        warnings.push_back("Plugins.txt was changed after deploying, so it was kept");
      } else if (!fs::remove(plugin_list, ec)) {
        warnings.push_back("Plugins.txt could not be removed: " + ec.message());
      }
    }
  } else if (fs::is_regular_file(saved, ec)) {
    bool restored = same_content(saved, plugin_list);
    std::string cause;
    const bool changed = !restored && fs::is_regular_file(plugin_list, ec) && fs::is_regular_file(written, ec) &&
                         !same_content(plugin_list, written);
    if (changed) {
      cause = "it was changed after deploying";
    } else if (!restored) {
      restored = fs::copy_file(saved, plugin_list, fs::copy_options::overwrite_existing, ec);
      cause = ec.message();
    }
    if (restored) {
      fs::remove(saved, ec);
    } else {
      const auto aside = free_name(instance_dir / "unrestored-plugins.txt");
      fs::rename(saved, aside, ec);
      warnings.push_back("Plugins.txt could not be restored (" + cause + "); the copy from before deploying is " +
                         io::utf8(ec ? saved : aside));
    }
  }
  fs::remove(written, ec);
}

bool refused_target(const fs::path& relative) {
  if (relative.has_parent_path())
    return false;
  const auto name = io::utf8(relative.filename());
  return policy::is_official_plugin_name(name) || policy::is_official_archive_name(name);
}

// Constraint: the Creation Kit rewrites these in place, so a hard link would change the installed mod as well.
bool creation_kit_rewrites(const fs::path& relative) {
  if (detail::is_plugin_file(relative))
    return true;
  constexpr std::array<std::string_view, 11> extensions{".cdx", ".csg", ".dlstrings", ".ilstrings", ".lip", ".pex",
                                                        ".psc", ".psg", ".seq",       ".strings",   ".uvd"};
  constexpr std::array<std::string_view, 4> folders{"/meshes/animtextdata/", "/meshes/precombined/",
                                                    "/facecustomization/", "/facegendata/"};
  const auto extension = detail::lower_extension(relative);
  const auto path = "/" + lower(io::generic_utf8(relative));
  return std::ranges::find(extensions, extension) != extensions.end() ||
         std::ranges::any_of(folders, [&](std::string_view folder) { return path.find(folder) != std::string::npos; });
}

// Later layers replace earlier ones, so the highest priority mod and then overwrite win.
std::vector<Source> winning_files(const InstanceState& state, std::vector<std::string>& warnings) {
  std::map<std::string, Source> winners;
  const auto add = [&](const fs::path& root) {
    for (const auto& relative : detail::regular_files(root)) {
      const auto key = lower(io::generic_utf8(relative));
      if (key == "meta.ini" || key == k_data_marker || key.starts_with("fomod/"))
        continue;
      if (refused_target(relative)) {
        warnings.push_back("official game file left alone: " + io::generic_utf8(relative));
        continue;
      }
      winners.insert_or_assign(key, Source{relative, root / relative});
    }
  };
  for (auto it = state.mods.rbegin(); it != state.mods.rend(); ++it) {
    if (it->enabled)
      add(state.mods_dir / io::from_utf8(it->name));
  }
  add(state.overwrite_dir);
  std::vector<Source> files;
  for (auto& [key, source] : winners)
    files.push_back(std::move(source));
  return files;
}

// The profile's list, led by the plugins already active in the game's list that the profile does not mention.
loadorder::PluginList deployed_plugins(const InstanceState& state, const fs::path& game_list,
                                       std::vector<std::string>& warnings) {
  loadorder::PluginList list;
  list.entries = state.plugins;
  if (!fs::is_regular_file(game_list))
    return list;
  std::set<std::string> known;
  for (const auto& entry : list.entries)
    known.insert(lower(entry.name));
  std::vector<loadorder::PluginListEntry> kept;
  for (const auto& entry : loadorder::read_plugin_list(game_list).entries) {
    if (!entry.active || known.contains(lower(entry.name)))
      continue;
    if (fs::is_regular_file(detail::join_existing(state.data_dir, io::from_utf8(entry.name))))
      kept.push_back(entry);
  }
  if (!kept.empty()) {
    warnings.push_back("kept " + std::to_string(kept.size()) + " plugin(s) already active in the game's list");
  }
  list.entries.insert(list.entries.begin(), kept.begin(), kept.end());
  return list;
}

}  // namespace

namespace detail {

fs::path game_plugin_list(const fs::path& override_path) {
  if (!override_path.empty())
    return override_path;
#ifdef _WIN32
  std::wstring local(32768, L'\0');
  const auto size = ::GetEnvironmentVariableW(L"LOCALAPPDATA", local.data(), static_cast<DWORD>(local.size()));
  if (size == 0 || size >= local.size())
    return {};
  local.resize(size);
  return fs::path(local) / "Fallout4" / "Plugins.txt";
#else
  return {};
#endif
}

std::optional<std::string> deployed_profile(const fs::path& instance_dir) {
  if (!fs::exists(instance_dir / k_manifest_name))
    return std::nullopt;
  std::ifstream in{instance_dir / k_manifest_name, std::ios::binary};
  const auto manifest = json::parse(in, nullptr, false);
  if (manifest.is_discarded() || !manifest.is_object())
    return std::string{};
  return manifest.value("profile", std::string{});
}

}  // namespace detail

DeployReport deploy(const fs::path& instance_dir, const DeployRequest& request) {
  if (fs::exists(instance_dir / detail::k_manifest_name)) {
    throw std::invalid_argument("mods are already deployed; undeploy first");
  }
  if (!detail::regular_files(instance_dir / k_backup_folder).empty()) {
    throw std::invalid_argument(
        "deploy-backup still holds game files from an earlier deployment; move them back first");
  }
  const auto state = read_instance(instance_dir, request.profile);
  if (state.data_dir.empty() || !fs::is_directory(state.data_dir)) {
    throw std::invalid_argument("the instance's game folder has no Data folder");
  }
  const auto marker = state.data_dir / k_data_marker;
  const auto owner = io::generic_utf8(fs::weakly_canonical(instance_dir));
  if (const auto other = read_bytes(marker); other && lower(*other) != lower(owner)) {
    throw std::invalid_argument("another instance has mods deployed into this game folder: " + *other +
                                "; undeploy them there first, or delete " + io::utf8(marker) +
                                " if that instance is gone");
  }
  DeployReport report;
  const auto files = winning_files(state, report.warnings);

  json manifest{{"profile", state.profile},
                {"dataDir", io::generic_utf8(state.data_dir)},
                {"instance", owner},
                {"files", json::array()},
                {"folders", json::array()}};
  std::set<std::string> new_folders;
  bool loose = false;
  for (const auto& source : files) {
    const auto target = detail::join_existing(state.data_dir, source.relative);
    if (fs::is_directory(target)) {
      throw std::invalid_argument("a game folder blocks a mod file: " + io::utf8(target));
    }
    for (auto parent = target.parent_path(); parent != state.data_dir && !fs::exists(parent);
         parent = parent.parent_path()) {
      new_folders.insert(io::generic_utf8(parent.lexically_relative(state.data_dir)));
    }
    loose = loose || (!detail::is_plugin_file(source.relative) && detail::lower_extension(source.relative) != ".ba2");
    manifest["files"].push_back({{"path", io::generic_utf8(target.lexically_relative(state.data_dir))},
                                 {"source", io::generic_utf8(source.file)},
                                 {"size", fs::file_size(source.file)},
                                 {"stamp", write_stamp(source.file)},
                                 {"backup", fs::exists(target)}});
  }
  for (const auto& folder : new_folders)
    manifest["folders"].push_back(folder);

  auto plugin_list = request.write_plugin_list ? detail::game_plugin_list(request.plugin_list_path) : fs::path{};
  if (request.write_plugin_list && plugin_list.empty()) {
    report.warnings.push_back("the game's Plugins.txt location is unknown, so it was not written");
  } else if (!plugin_list.empty() && lower(io::utf8(plugin_list.filename())) != "plugins.txt") {
    throw std::invalid_argument("the plugin list must be a file named Plugins.txt");
  } else if (read_only(plugin_list)) {
    report.warnings.push_back("Plugins.txt is read-only, so it was not written and new plugins are not activated");
    plugin_list.clear();
  }
  if (!plugin_list.empty()) {
    manifest["pluginList"] = io::generic_utf8(plugin_list);
    manifest["pluginListBackup"] = fs::is_regular_file(plugin_list);
  }
  const auto plugins =
      plugin_list.empty() ? loadorder::PluginList{} : deployed_plugins(state, plugin_list, report.warnings);
  if (!plugin_list.empty())
    loadorder::write_plugin_list(instance_dir / k_plugin_list_written, plugins);
  // Constraint: the record is on disk before the first game file changes, so a crash stays undoable.
  save_manifest(instance_dir, manifest);

  try {
    io::write_file_atomic(marker, std::as_bytes(std::span(owner)));
    for (const auto& entry : manifest["files"]) {
      const auto relative = io::from_utf8(entry["path"].get<std::string>());
      const auto target = state.data_dir / relative;
      const auto source = io::from_utf8(entry["source"].get<std::string>());
      fs::create_directories(target.parent_path());
      if (entry["backup"].get<bool>()) {
        move_file(target, instance_dir / k_backup_folder / relative);
        ++report.replaced;
      }
      std::error_code ec;
      const bool copy = request.copy_only || creation_kit_rewrites(relative);
      if (!copy)
        fs::create_hard_link(source, target, ec);
      if (copy || ec) {
        fs::copy_file(source, target);
        fs::last_write_time(target, fs::last_write_time(source));
        ++report.copied;
      } else {
        ++report.linked;
      }
    }
    if (!plugin_list.empty()) {
      if (manifest["pluginListBackup"].get<bool>()) {
        fs::copy_file(plugin_list, instance_dir / k_plugin_list_backup, fs::copy_options::overwrite_existing);
      }
      fs::create_directories(plugin_list.parent_path());
      loadorder::write_plugin_list(plugin_list, plugins);
    }
  } catch (const std::exception& error) {
    const std::string cause = error.what();
    std::string notes;
    try {
      for (const auto& warning : undeploy(instance_dir).warnings)
        notes += "; " + warning;
    } catch (const std::exception& rollback) {
      throw std::runtime_error("deploy failed: " + cause + "; rollback also failed: " + rollback.what());
    }
    if (fs::exists(instance_dir / detail::k_manifest_name)) {
      throw std::runtime_error("deploy failed: " + cause + "; the rollback is incomplete, run Undeploy" + notes);
    }
    throw std::runtime_error("deploy failed and was rolled back: " + cause + notes);
  }
  if (loose) {
    report.warnings.push_back(
        "loose files were deployed; the game reads them only with archive invalidation enabled in Fallout4Custom.ini");
  }
  return report;
}

UndeployReport undeploy(const fs::path& instance_dir) {
  const auto manifest = load_manifest(instance_dir);
  const auto data_dir = io::from_utf8(manifest.at("dataDir").get<std::string>());
  const auto state = read_instance(instance_dir);
  if (!same_folder(data_dir, state.data_dir)) {
    throw std::runtime_error("mods were deployed into " + io::utf8(data_dir) +
                             " but the instance's game folder is now " + io::utf8(state.data_dir) +
                             "; set the game folder back before undeploying");
  }
  const auto require_inside = [](const json& value) {
    if (!detail::stays_inside(io::from_utf8(value.get<std::string>()))) {
      throw std::runtime_error("the deployment record is damaged: it names a path outside the game's Data folder");
    }
  };
  for (const auto& entry : manifest.at("files"))
    require_inside(entry.at("path"));
  for (const auto& folder : manifest.at("folders"))
    require_inside(folder);
  if (const auto list = manifest.value("pluginList", std::string{});
      !list.empty() && lower(io::utf8(io::from_utf8(list).filename())) != "plugins.txt") {
    throw std::runtime_error("the deployment record is damaged: it names a plugin list that is not Plugins.txt");
  }
  const auto overwrite = state.overwrite_dir;
  UndeployReport report;
  json left = json::array();

  for (const auto& entry : manifest.at("files")) {
    const auto relative = io::from_utf8(entry.at("path").get<std::string>());
    const auto target = data_dir / relative;
    const auto backup = instance_dir / k_backup_folder / relative;
    const bool had_original = entry.at("backup").get<bool>();
    try {
      // The original was never moved, so whatever sits at the target is still the game's.
      if (had_original && !fs::exists(backup))
        continue;
      if (fs::is_regular_file(target)) {
        const auto source = io::from_utf8(entry.at("source").get<std::string>());
        std::error_code ec;
        const auto size = entry.at("size").get<std::uintmax_t>();
        const auto stamp = entry.at("stamp").get<std::int64_t>();
        bool ours = fs::equivalent(source, target, ec);
        if (!ours && fs::file_size(target) == size && write_stamp(target) == stamp) {
          const bool source_unchanged =
              fs::is_regular_file(source, ec) && fs::file_size(source) == size && write_stamp(source) == stamp;
          ours = !source_unchanged || same_content(source, target);
        }
        if (ours) {
          fs::remove(target);
          ++report.removed;
        } else {
          keep_in_overwrite(instance_dir, overwrite, relative, target, report.warnings);
          ++report.moved_to_overwrite;
        }
      }
      if (had_original) {
        move_file(backup, target);
        ++report.restored;
      }
    } catch (const std::exception& error) {
      report.warnings.push_back(io::generic_utf8(relative) + ": " + error.what());
      left.push_back(entry);
    }
  }

  if (manifest.contains("pluginList"))
    restore_plugin_list(instance_dir, manifest, report.warnings);

  if (!left.empty()) {
    auto remaining = manifest;
    remaining["files"] = left;
    remaining.erase("pluginList");
    save_manifest(instance_dir, remaining);
    return report;
  }
  // Deepest folders sort last, so walking backwards empties children before parents.
  const auto& folders = manifest.at("folders");
  for (auto it = folders.rbegin(); it != folders.rend(); ++it) {
    const auto folder = data_dir / io::from_utf8(it->get<std::string>());
    std::error_code ec;
    if (fs::is_directory(folder, ec) && fs::is_empty(folder, ec))
      fs::remove(folder, ec);
  }
  std::error_code ec;
  fs::remove_all(instance_dir / k_backup_folder, ec);
  const auto marker = data_dir / k_data_marker;
  if (const auto owner = read_bytes(marker); owner && *owner == manifest.value("instance", std::string{})) {
    fs::remove(marker, ec);
  }
  fs::remove(instance_dir / detail::k_manifest_name);
  return report;
}

VfsPlan plan_vfs(const fs::path& instance_dir, std::string_view profile, const fs::path& plugin_list_path) {
  if (fs::exists(instance_dir / detail::k_manifest_name)) {
    throw std::invalid_argument(
        "mods are deployed into the game folder; undeploy before using the virtual file system");
  }
  const auto state = read_instance(instance_dir, profile);
  if (state.data_dir.empty() || !fs::is_directory(state.data_dir)) {
    throw std::invalid_argument("the instance's game folder has no Data folder");
  }
  const auto marker = state.data_dir / k_data_marker;
  if (const auto other = read_bytes(marker); other && !other->empty()) {
    throw std::invalid_argument("another instance has mods deployed into this game folder: " + *other +
                                "; undeploy them there first, or delete " + io::utf8(marker) +
                                " if that instance is gone");
  }
  VfsPlan plan;
  plan.launch = launch_plan(instance_dir);
  for (auto it = state.mods.rbegin(); it != state.mods.rend(); ++it) {
    if (it->enabled)
      plan.links.push_back({state.mods_dir / io::from_utf8(it->name), state.data_dir, true, false});
  }
  // Constraint: overwrite is linked last so files the game creates land there.
  fs::create_directories(state.overwrite_dir);
  plan.links.push_back({state.overwrite_dir, state.data_dir, true, true});
  const auto game_list = detail::game_plugin_list(plugin_list_path);
  if (game_list.empty()) {
    plan.warnings.push_back("the game's Plugins.txt location is unknown, so the game keeps its own list");
  } else {
    const auto virtual_list = instance_dir / "vfs-plugins.txt";
    loadorder::write_plugin_list(virtual_list, deployed_plugins(state, game_list, plan.warnings));
    fs::create_directories(game_list.parent_path());
    plan.links.push_back({virtual_list, game_list, false, false});
  }
  return plan;
}

LaunchPlan launch_plan(const fs::path& instance_dir) {
  const auto state = read_instance(instance_dir);
  const auto extender = detail::join_existing(state.game_path, "f4se_loader.exe");
  if (fs::is_regular_file(extender))
    return {extender, state.game_path, true};
  const auto game = detail::join_existing(state.game_path, "Fallout4.exe");
  if (fs::is_regular_file(game))
    return {game, state.game_path, false};
  throw std::invalid_argument("no f4se_loader.exe or Fallout4.exe in " + io::utf8(state.game_path));
}

}  // namespace fo4::mods
