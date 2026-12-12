#include "fo4/archive/ba2_compat.hpp"

#include <string>
#include <vector>

namespace fo4::archive {

void stamp_ba2_v1_compatibility(Ba2GeneralArchive& archive) noexcept {
  archive.version = k_ba2_version_v1;
}

void stamp_ba2_v1_compatibility(Ba2TextureArchive& archive) noexcept {
  archive.version = k_ba2_version_v1;
}

std::vector<std::byte> write_ba2_general_v1(const Ba2GeneralArchive& archive) {
  if (archive.version == k_ba2_version_v1) {
    return write_ba2_general(archive);
  }
  Ba2GeneralArchive stamped = archive;
  stamp_ba2_v1_compatibility(stamped);
  return write_ba2_general(stamped);
}

std::vector<std::byte> write_ba2_texture_v1(const Ba2TextureArchive& archive) {
  if (archive.version == k_ba2_version_v1) {
    return write_ba2_texture(archive);
  }
  Ba2TextureArchive stamped = archive;
  stamp_ba2_v1_compatibility(stamped);
  return write_ba2_texture(stamped);
}

bool has_pc_linear_tile_mode(const Ba2TextureEntry& entry) noexcept {
  return entry.texture.tile_mode == k_ba2_pc_linear_tile_mode;
}

std::vector<Ba2PackDiagnostic> validate_ba2_general_for_target(
    const Ba2GeneralArchive& archive,
    Ba2PackTarget /*target*/) {
  std::vector<Ba2PackDiagnostic> diagnostics;
  if (archive.version != k_ba2_version_v1) {
    diagnostics.push_back(Ba2PackDiagnostic{
        "BA2_NON_V1_VERSION",
        {},
        "BA2 GNRL archive version is " + std::to_string(archive.version) +
            "; pre-NG (1.10.163) Fallout 4 installs cannot read v7/v8 archives. "
            "Use stamp_ba2_v1_compatibility() or write_ba2_general_v1() for cross-version mods.",
        false,
    });
  }
  return diagnostics;
}

std::vector<Ba2PackDiagnostic> validate_ba2_texture_for_target(
    const Ba2TextureArchive& archive,
    Ba2PackTarget target) {
  std::vector<Ba2PackDiagnostic> diagnostics;
  if (archive.version != k_ba2_version_v1) {
    diagnostics.push_back(Ba2PackDiagnostic{
        "BA2_NON_V1_VERSION",
        {},
        "BA2 DX10 archive version is " + std::to_string(archive.version) +
            "; pre-NG (1.10.163) Fallout 4 installs cannot read v7/v8 archives. "
            "Use stamp_ba2_v1_compatibility() or write_ba2_texture_v1() for cross-version mods.",
        false,
    });
  }

  for (const auto& entry : archive.entries) {
    const auto tile_mode = static_cast<unsigned>(entry.texture.tile_mode);
    if (target == Ba2PackTarget::pc && entry.texture.tile_mode != k_ba2_pc_linear_tile_mode) {
      diagnostics.push_back(Ba2PackDiagnostic{
          "BA2_DX10_NON_PC_TILE_MODE",
          entry.path,
          "DX10 texture '" + entry.path + "' has tile_mode=" + std::to_string(tile_mode) +
              " instead of PC linear tile_mode==8; Xbox/console-tiled textures can render "
              "corrupted or crash on PC.",
          false,
      });
    } else if (target == Ba2PackTarget::xbox && entry.texture.tile_mode == k_ba2_pc_linear_tile_mode) {
      diagnostics.push_back(Ba2PackDiagnostic{
          "BA2_DX10_PC_TILE_MODE_ON_XBOX",
          entry.path,
          "DX10 texture '" + entry.path +
              "' uses PC linear tile_mode==8 rather than an Xbox tiled mode.",
          false,
      });
    }
  }
  return diagnostics;
}

}  // namespace fo4::archive
