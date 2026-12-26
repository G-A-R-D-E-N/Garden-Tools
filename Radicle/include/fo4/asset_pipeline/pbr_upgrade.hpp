#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::archive {

struct PbrUpgradeRequest {
  // Invariant: .bgsm and .nif disk files under a "materials" or "meshes" folder; that folder's parent is their Data folder.
  std::vector<std::filesystem::path> inputs;
  // Invariant: searched after each input's own Data folder, loose files before the BA2 archives of any folder.
  std::vector<std::filesystem::path> data_folders;
  std::filesystem::path output;
  bool dry_run{true};
  bool overwrite{false};
};

enum class PbrStatus : std::uint8_t { ready, upgraded, skipped, failed };

struct PbrUpgradeItem {
  std::string source;
  PbrStatus status{PbrStatus::ready};
  std::string detail;
  std::vector<std::string> outputs;
};

struct PbrUpgradeReport {
  std::vector<PbrUpgradeItem> items;
  std::vector<std::string> warnings;
};

std::string_view pbr_status_name(PbrStatus status) noexcept;

// Constraint: a run that is not a dry run needs an output folder that is none of the Data folders; nothing outside it is written.
PbrUpgradeReport upgrade_to_pbr(const PbrUpgradeRequest& request);

}  // namespace fo4::archive
