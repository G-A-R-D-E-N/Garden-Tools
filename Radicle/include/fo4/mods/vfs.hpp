#pragma once

#include "fo4/mods/mod_manager.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>

namespace fo4::mods {

// Loads usvfs_x64.dll from usvfs_dir, maps plan.links and starts plan.launch inside the mapping.
// Constraint: the mapping lives as long as this process, so a second launch is refused while the first still runs.
std::uint32_t launch_in_vfs(const VfsPlan& plan, const std::filesystem::path& usvfs_dir);

// How many processes other than this one are still attached to the mapping.
std::size_t vfs_process_count();

}  // namespace fo4::mods
