#include "fo4/mods/ck_jobs.hpp"

#include "mods_internal.hpp"

#include "fo4/io/atomic_write.hpp"

#include <nlohmann/json.hpp>

#include <chrono>
#include <fstream>
#include <set>
#include <span>
#include <stdexcept>
#include <system_error>

namespace fo4::mods {
namespace {

namespace fs = std::filesystem;
using detail::lower;
using nlohmann::json;

constexpr const char* k_backup_root = "fo4ide-ck-backups";
constexpr const char* k_record = "backup.json";

// The copy of relative under folder that no earlier call has taken.
fs::path free_copy_name(const fs::path& folder, const fs::path& relative) {
  auto target = folder / relative;
  fs::create_directories(target.parent_path());
  for (int number = 2; fs::exists(target); ++number) {
    target = folder / relative;
    target += "." + std::to_string(number);
  }
  return target;
}

struct Item {
  std::string root;
  fs::path relative;
  bool folder = false;
};

std::vector<Item> job_scope(const std::string& job, const fs::path& plugin) {
  const auto stem = io::utf8(plugin.stem());
  const auto psg = io::from_utf8(stem + " - Geometry.psg");
  const auto csg = io::from_utf8(stem + " - Geometry.csg");
  const auto cdx = io::from_utf8(stem + ".cdx");
  std::vector<Item> items{{"data", plugin}};
  const auto file = [&](const fs::path& relative) { items.push_back({"data", relative}); };
  const auto folder = [&](const fs::path& relative) { items.push_back({"data", relative, true}); };
  if (job == "precombined") {
    file("CombinedObjects.esp");
    file(psg);
    file(csg);
    file(cdx);
    folder(fs::path("Meshes") / "PreCombined");
    folder("Vis");
  } else if (job == "compress-psg") {
    file(psg);
    file(csg);
  } else if (job == "build-cdx") {
    file(cdx);
  } else if (job == "previs") {
    file("PreVis.esp");
    file("CombinedObjects.esp");
    folder("Vis");
  } else if (job == "animdata") {
    folder(fs::path("Meshes") / "AnimTextData");
    items.push_back({"output", {}, true});
  } else if (job != "merge-precombined" && job != "merge-previs") {
    throw std::invalid_argument("unknown Creation Kit job: " + job);
  }
  return items;
}

fs::path new_folder(const fs::path& game_path, const std::string& job) {
  const auto taken =
      std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch())
          .count();
  const auto root = game_path / k_backup_root;
  fs::create_directories(root);
  // Invariant: the leading number orders backups; newest_backup reads it.
  const auto name = std::to_string(taken) + "-" + job;
  for (int attempt = 1; attempt < 1000; ++attempt) {
    const auto folder = root / (attempt == 1 ? name : name + "-" + std::to_string(attempt));
    if (fs::create_directory(folder))
      return folder;
  }
  throw std::runtime_error("no free backup folder under " + io::utf8(root));
}

fs::path base_of(const std::string& root, const fs::path& game_path, const fs::path& output_dir) {
  if (root == "data")
    return detail::join_existing(game_path, "Data");
  if (root == "output" && !output_dir.empty())
    return output_dir;
  throw std::runtime_error("the backup record is damaged");
}

fs::path safe_relative(const std::string& text) {
  const auto relative = io::from_utf8(text);
  if (!detail::stays_inside(relative))
    throw std::runtime_error("the backup record names a path outside its folder");
  return relative;
}

fs::path newest_backup(const fs::path& game_path) {
  fs::path best;
  long long best_stamp = -1;
  std::string best_name;
  std::error_code ec;
  for (const auto& entry : fs::directory_iterator{game_path / k_backup_root, ec}) {
    if (!entry.is_directory() || !fs::is_regular_file(entry.path() / k_record))
      continue;
    const auto name = io::utf8(entry.path().filename());
    long long stamp = 0;
    for (const char ch : name) {
      if (ch < '0' || ch > '9' || stamp > 100000000000000000LL)
        break;
      stamp = stamp * 10 + (ch - '0');
    }
    if (stamp > best_stamp || (stamp == best_stamp && name > best_name)) {
      best = entry.path();
      best_stamp = stamp;
      best_name = name;
    }
  }
  if (best.empty())
    throw std::invalid_argument("there is no Creation Kit backup to restore");
  return best;
}

}  // namespace

namespace detail {

void require_dedicated_output(const fs::path& output_dir) {
  if (!fs::exists(output_dir) || fs::is_regular_file(output_dir / k_output_marker))
    return;
  if (!fs::is_directory(output_dir) || !fs::is_empty(output_dir)) {
    throw std::invalid_argument("the AnimTextData output folder must be empty or one an earlier run used, "
                                "because restoring a backup moves files out of it: " +
                                io::utf8(output_dir));
  }
}

}  // namespace detail

CkBackup backup_ck_job(const CkRequest& request) {
  const auto plugin = io::from_utf8(request.plugin);
  if (plugin.empty() || plugin.has_parent_path() || plugin.has_root_path() || !detail::is_plugin_file(plugin)) {
    throw std::invalid_argument("name a plugin file (.esp, .esm or .esl) without a path");
  }
  if (request.job == "animdata" && request.output_dir.empty()) {
    throw std::invalid_argument("animdata needs an output folder");
  }
  const auto scope = job_scope(request.job, plugin);
  if (request.job == "animdata") {
    detail::require_dedicated_output(request.output_dir);
    const auto reserved = lower(io::generic_utf8(request.game_path / k_backup_root)) + "/";
    if ((lower(io::generic_utf8(request.output_dir)) + "/").starts_with(reserved)) {
      throw std::invalid_argument("the output folder cannot be inside the Creation Kit backup folder");
    }
    const auto marker = request.output_dir / detail::k_output_marker;
    if (!fs::exists(marker)) {
      constexpr std::string_view note = "Used by FO4IDE for AnimTextData output only.\r\n";
      io::write_file_atomic(marker, std::as_bytes(std::span(note)));
      // Constraint: dated back, so the marker never counts as output the job wrote.
      fs::last_write_time(marker, fs::file_time_type::clock::now() - std::chrono::hours(24));
    }
  }
  CkBackup backup;
  backup.folder = new_folder(request.game_path, request.job);

  json items = json::array();
  json files = json::array();
  const auto copy = [&](const std::string& root, const fs::path& base, const fs::path& relative) {
    const auto source = detail::join_existing(base, relative);
    const auto target = backup.folder / root / relative;
    fs::create_directories(target.parent_path());
    fs::copy_file(source, target);
    files.push_back({{"root", root}, {"path", io::generic_utf8(relative)}});
    ++backup.files;
  };
  for (const auto& item : scope) {
    const auto base = base_of(item.root, request.game_path, request.output_dir);
    items.push_back({{"root", item.root}, {"path", io::generic_utf8(item.relative)}, {"folder", item.folder}});
    if (item.folder) {
      const auto folder = detail::join_existing(base, item.relative);
      for (const auto& found : detail::regular_files(folder))
        copy(item.root, base, item.relative / found);
    } else if (fs::is_regular_file(detail::join_existing(base, item.relative))) {
      copy(item.root, base, item.relative);
    }
  }

  const json record{{"job", request.job},
                    {"plugin", request.plugin},
                    {"outputDir", io::utf8(request.output_dir)},
                    {"items", std::move(items)},
                    {"files", std::move(files)}};
  const auto text = record.dump(1);
  // Constraint: written last, so a folder without it is an incomplete backup and is never restored.
  io::write_file_atomic(backup.folder / k_record, std::as_bytes(std::span(text)));
  return backup;
}

CkRestore restore_ck_backup(const fs::path& game_path, const fs::path& backup_folder) {
  CkRestore result;
  result.folder = backup_folder.empty() ? newest_backup(game_path) : backup_folder;
  std::ifstream in{result.folder / k_record, std::ios::binary};
  const auto record = in ? json::parse(in, nullptr, false) : json();
  if (!record.is_object() || !record.contains("items") || !record.contains("files")) {
    throw std::invalid_argument("not a complete Creation Kit backup: " + io::utf8(result.folder));
  }
  const auto output_dir = io::from_utf8(record.value("outputDir", std::string{}));

  std::set<std::string> kept;
  for (const auto& file : record.at("files")) {
    const auto root = file.at("root").get<std::string>();
    const auto relative = safe_relative(file.at("path").get<std::string>());
    if (!fs::is_regular_file(result.folder / root / relative)) {
      throw std::runtime_error("the backup is missing " + io::generic_utf8(relative));
    }
    kept.insert(root + "/" + lower(io::generic_utf8(relative)));
  }

  const auto set_aside_created = [&](const std::string& root, const fs::path& base, const fs::path& relative) {
    if (kept.contains(root + "/" + lower(io::generic_utf8(relative))))
      return;
    const auto source = detail::join_existing(base, relative);
    const auto target = free_copy_name(result.folder / "created" / root, relative);
    std::error_code ec;
    fs::rename(source, target, ec);
    if (ec) {
      fs::copy_file(source, target);
      fs::remove(source);
    }
    ++result.moved;
  };
  const auto within_backups = lower(io::generic_utf8(game_path / k_backup_root)) + "/";
  for (const auto& item : record.at("items")) {
    const auto root = item.at("root").get<std::string>();
    const auto relative = safe_relative(item.at("path").get<std::string>());
    const auto base = base_of(root, game_path, output_dir);
    if (item.value("folder", false)) {
      for (const auto& found : detail::regular_files(detail::join_existing(base, relative))) {
        if (lower(io::generic_utf8(base / relative / found)).starts_with(within_backups))
          continue;
        set_aside_created(root, base, relative / found);
      }
    } else if (fs::is_regular_file(detail::join_existing(base, relative))) {
      set_aside_created(root, base, relative);
    }
  }

  for (const auto& file : record.at("files")) {
    const auto root = file.at("root").get<std::string>();
    const auto relative = safe_relative(file.at("path").get<std::string>());
    const auto target = detail::join_existing(base_of(root, game_path, output_dir), relative);
    fs::create_directories(target.parent_path());
    if (fs::is_regular_file(target)) {
      fs::copy_file(target, free_copy_name(result.folder / "replaced" / root, relative));
    }
    // Constraint: overwrites in place; the backup copy stays, so an interrupted restore can be run again.
    fs::copy_file(result.folder / root / relative, target, fs::copy_options::overwrite_existing);
    ++result.restored;
  }
  return result;
}

}  // namespace fo4::mods
