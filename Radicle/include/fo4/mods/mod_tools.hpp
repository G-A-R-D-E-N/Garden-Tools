#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace fo4::mods {

// Writes a JSON array of "Data\..." paths for every packable file below source_dir and returns their count.
std::size_t write_archlist(const std::filesystem::path& source_dir, const std::filesystem::path& output);

struct PackCandidate {
  std::string mod;
  std::filesystem::path root;
  // The plugin stem the archives are named after; empty when skip_reason is set for a missing plugin.
  std::string stem;
  std::vector<std::string> general;
  std::vector<std::string> textures;
  std::string skip_reason;
};

std::vector<PackCandidate> scan_mass_pack(const std::filesystem::path& mods_dir);

// Moves the named files out of mod_root into destination, keeping their relative paths.
std::size_t set_aside(const std::filesystem::path& mod_root, const std::vector<std::string>& files,
                      const std::filesystem::path& destination);

}  // namespace fo4::mods
