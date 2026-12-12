#pragma once

#include "fo4/archive/ba2.hpp"
#include "fo4/archive/ba2_texture.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace fo4::archive {

inline constexpr std::uint32_t k_ba2_version_v1 = 1u;
inline constexpr std::uint8_t k_ba2_pc_linear_tile_mode = 8u;

enum class Ba2PackTarget {
  pc,
  xbox,
};

struct Ba2PackDiagnostic {
  std::string code;
  std::string entry_path;
  std::string message;
  bool is_error{false};
};

void stamp_ba2_v1_compatibility(Ba2GeneralArchive& archive) noexcept;
void stamp_ba2_v1_compatibility(Ba2TextureArchive& archive) noexcept;

std::vector<std::byte> write_ba2_general_v1(const Ba2GeneralArchive& archive);
std::vector<std::byte> write_ba2_texture_v1(const Ba2TextureArchive& archive);

bool has_pc_linear_tile_mode(const Ba2TextureEntry& entry) noexcept;

std::vector<Ba2PackDiagnostic> validate_ba2_general_for_target(
    const Ba2GeneralArchive& archive,
    Ba2PackTarget target = Ba2PackTarget::pc);

std::vector<Ba2PackDiagnostic> validate_ba2_texture_for_target(
    const Ba2TextureArchive& archive,
    Ba2PackTarget target = Ba2PackTarget::pc);

}  // namespace fo4::archive
