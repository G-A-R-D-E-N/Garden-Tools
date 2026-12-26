#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/io/path_text.hpp"
#include "fo4/mods/mod_manager.hpp"

namespace fo4::mods::detail {

inline constexpr const char* k_manifest_name = "fo4ide-deploy.json";

// Marks an AnimTextData output folder as used by that job alone.
inline constexpr const char* k_output_marker = "fo4ide-animtextdata.txt";

// Throws unless the folder is missing, empty or carries k_output_marker.
void require_dedicated_output(const std::filesystem::path& output_dir);

// The profile recorded by the current deployment, or nothing when no deployment exists.
std::optional<std::string> deployed_profile(const std::filesystem::path& instance_dir);

// override_path, or the game's Plugins.txt under LOCALAPPDATA; empty when that location is unknown.
std::filesystem::path game_plugin_list(const std::filesystem::path& override_path);

struct PlacedFile {
  std::filesystem::path source;
  std::filesystem::path relative;
};

// Copies files into a staging folder, then swaps it in as the installed mod named by the request.
InstallResult place_mod(const std::filesystem::path& instance_dir, const InstallRequest& request,
                        const std::vector<PlacedFile>& files, const std::filesystem::path& root);

inline std::string lower(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return out;
}

inline std::string lower_extension(const std::filesystem::path& path) { return lower(io::utf8(path.extension())); }

inline bool is_plugin_file(const std::filesystem::path& path) {
  const auto ext = lower_extension(path);
  return ext == ".esp" || ext == ".esm" || ext == ".esl";
}

// Whether relative, joined to a folder, cannot name anything outside it.
inline bool stays_inside(const std::filesystem::path& relative) {
  if (relative.has_root_path()) return false;
  for (const auto& part : relative) {
    if (part == "..") return false;
  }
  return true;
}

// The loose folders the archive reader treats as game assets (archive/assets.cpp) plus string tables.
inline bool is_asset_folder(std::string_view name) {
  constexpr std::array<std::string_view, 9> folders{"meshes",  "textures", "materials", "sound",  "interface",
                                                    "scripts", "seq",      "music",     "strings"};
  return std::find(folders.begin(), folders.end(), lower(name)) != folders.end();
}

// Regular files below root in a stable order. Links are never followed or returned.
inline std::vector<std::filesystem::path> regular_files(const std::filesystem::path& root) {
  std::vector<std::filesystem::path> files;
  if (!std::filesystem::is_directory(root)) return files;
  for (std::filesystem::recursive_directory_iterator it{root}, end; it != end; ++it) {
    if (it->is_symlink()) {
      it.disable_recursion_pending();
      continue;
    }
    if (it->is_regular_file()) files.push_back(it->path().lexically_relative(root));
  }
  std::sort(files.begin(), files.end(), [](const auto& left, const auto& right) {
    return lower(io::generic_utf8(left)) < lower(io::generic_utf8(right));
  });
  return files;
}

// Joins relative onto base, reusing the casing of components that already exist.
inline std::filesystem::path join_existing(std::filesystem::path base, const std::filesystem::path& relative) {
  for (const auto& part : relative) {
    auto next = base / part;
    std::error_code ec;
    if (!std::filesystem::exists(next, ec) && std::filesystem::is_directory(base, ec)) {
      const auto wanted = lower(io::utf8(part));
      for (const auto& entry : std::filesystem::directory_iterator{base, ec}) {
        if (lower(io::utf8(entry.path().filename())) == wanted) {
          next = entry.path();
          break;
        }
      }
    }
    base = std::move(next);
  }
  return base;
}

}  // namespace fo4::mods::detail
