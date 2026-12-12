#pragma once

#include "fo4/archive/assets.hpp"

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::archive {

enum class AssetFate : std::uint8_t {
  loose,
  archive,
  missing,
  unusable,
  unpackable,
};

struct CollectedAsset {
  std::string path;
  std::string data_path;
  AssetFate fate{AssetFate::missing};
  bool in_scope{false};
  bool discovered{false};
  AssetLocation location;
  std::string detail;

  // Invariant: only a loose file inside the scope root is ever packed.
  bool packable() const noexcept { return fate == AssetFate::loose && in_scope; }
};

struct AssetCollectOptions {
  // Invariant: an empty scope_root puts every loose hit in scope.
  std::filesystem::path scope_root;
  bool follow_dependencies{true};
  // Invariant: every file the resolver lists under each of these Data-relative folders is added once as a discovered row, such as a plugin's voice folder.
  std::vector<std::string> folders;
};

struct AssetCollection {
  std::vector<CollectedAsset> assets;
  std::vector<std::string> warnings;
};

// Requires every path to be one a record names (see collect_asset_references); a path the resolver refuses becomes an unusable row.
// Invariant: a loose hit beats an archive hit, an archive hit is never packed, and one unreadable NIF or material adds a warning and stops only its own expansion.
// Invariant: only loose in-scope .nif, .bgsm and .bgem files are expanded; the textures and materials they name are added once as discovered rows.
AssetCollection collect_assets(std::span<const std::string> paths,
                               const AssetResolver& resolver,
                               const AssetCollectOptions& options = {});

std::string_view asset_fate_name(AssetFate fate) noexcept;

}  // namespace fo4::archive
