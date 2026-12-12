#pragma once

#include "fo4/archive/assets.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::papyrus {

inline constexpr std::uint64_t k_shadow_compare_limit = 8ull * 1024ull * 1024ull;

bool holds_no_script_archive(std::string_view archive_name);

// Invariant: lowest priority first, Fallout4.esm archives always included.
std::vector<std::filesystem::path> loaded_script_archives(const std::filesystem::path& data_dir,
                                                         std::span<const std::string> plugin_names);

archive::AssetOpenResult open_script_assets(const std::filesystem::path& data_dir,
                                            std::span<const std::string> plugin_names);

struct ScriptArchiveCopy {
  std::string archive;
  std::uint64_t size{0};
  std::int64_t archive_modified_unix{0};
};

struct ScriptShadow {
  std::string script;
  std::string loose_file;
  std::uint64_t loose_size{0};
  std::int64_t loose_modified_unix{0};
  std::vector<ScriptArchiveCopy> archive_copies;
  std::optional<bool> identical;
};

struct ScriptShadowReport {
  bool scripts_folder_found{false};
  std::size_t loose_scripts{0};
  std::size_t archives_checked{0};
  std::vector<std::string> unreadable_archives;
  std::string scan_error;
  std::vector<ScriptShadow> shadows;
};

ScriptShadowReport find_loose_script_shadows(const std::filesystem::path& data_dir,
                                             std::span<const std::string> plugin_names);

}  // namespace fo4::papyrus
