#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace fo4::mods {

struct CkRequest {
  std::filesystem::path game_path;
  // One of precombined, compress-psg, build-cdx, previs, animdata.
  std::string job;
  std::string plugin;
  // Only read by animdata, which needs it missing, empty or already used by an earlier animdata run.
  std::filesystem::path output_dir;
};

struct CkPlan {
  std::filesystem::path executable;
  std::filesystem::path working_dir;
  std::vector<std::string> args;
  // Files (or folders) the job should create or rewrite.
  std::vector<std::filesystem::path> expected_outputs;
  std::vector<std::string> warnings;
};

// Validates the request against the game folder. Runs nothing.
CkPlan plan_ck_job(const CkRequest& request);

struct CkBackup {
  std::filesystem::path folder;
  std::size_t files = 0;
};

// Copies every file the job may delete or overwrite. job is a plan_ck_job job, merge-precombined or merge-previs.
CkBackup backup_ck_job(const CkRequest& request);

struct CkRestore {
  std::filesystem::path folder;
  std::size_t restored = 0;
  // Files that appeared after the backup, now kept under folder/created.
  std::size_t moved = 0;
};

// An empty backup_folder picks the newest complete backup of the game. A file is copied under folder/replaced
// before the backup overwrites it.
CkRestore restore_ck_backup(const std::filesystem::path& game_path, const std::filesystem::path& backup_folder = {});

}  // namespace fo4::mods
