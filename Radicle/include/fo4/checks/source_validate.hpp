#pragma once

#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "fo4/checks/plugin_validation.hpp"
#include "fo4/plugin_core/container.hpp"

namespace fo4::checks {

struct SourceValidationReport {
  std::string plugin;
  std::size_t records{0};
  std::vector<std::string> missing_masters;
  std::vector<CheckFinding> findings;
};

std::vector<CheckFinding> check_record_ids(const Plugin& plugin);

// Constraint: masters are read from the first master_dirs entry that holds them; links into masters found nowhere are not judged.
SourceValidationReport validate_plugin_source(const Plugin& plugin,
                                              std::span<const std::filesystem::path> master_dirs,
                                              std::size_t limit = 0);

}
