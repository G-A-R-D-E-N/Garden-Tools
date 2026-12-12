#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace fo4::hkx {

inline constexpr std::size_t k_terrain_collision_side = 33;

// Invariant: heights are game units, side x side, row 0 south and column 0 west; materials is empty or one hknpBSMaterial CRC per height (0 is none).
struct HkxTerrainCollision {
  std::vector<float> heights;
  std::vector<std::uint32_t> materials;
};

// Requires one LAND MPCD payload (a Havok binary tagfile, version 5); throws fo4::parse_error on anything else.
HkxTerrainCollision read_terrain_collision(std::span<const std::byte> bytes);

}  // namespace fo4::hkx
