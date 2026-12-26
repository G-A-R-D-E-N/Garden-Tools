#pragma once

#include "fo4/checks/plugin_validation.hpp"
#include "fo4/plugin_core/container.hpp"

#include <filesystem>
#include <vector>

namespace fo4::pex_analysis {

void validate_plugin_scripts(const fo4::Plugin& plugin,
                             const std::vector<std::filesystem::path>& scripts_directories,
                             fo4::checks::ValidationSeverity minimum,
                             fo4::checks::ValidationReport& report);

}  // namespace fo4::pex_analysis
