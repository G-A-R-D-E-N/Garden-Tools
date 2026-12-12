#pragma once

#include "fo4/nif/havok/hknp_decode.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace fo4::nif {

inline constexpr float k_hknp_game_units_per_metre = 69.99125f;

struct HknpStaticBody {
  HknpVec3 position{};
  HknpVec4 orientation{{0, 0, 0, 1}};
  std::uint32_t packed_filter{1};
};

HknpShape make_hknp_box(const HknpVec3& center, const HknpVec3& half_extents, std::uint32_t material_crc);

HknpPackfile author_hknp_static_body(const HknpShape& shape, const HknpStaticBody& body);

struct HknpCompoundChild {
  HknpShape shape;
  HknpInstance placement;
};

HknpPackfile author_hknp_compound_body(const std::vector<HknpCompoundChild>& children, const HknpStaticBody& body);

struct HknpSystemBody {
  HknpShape shape;
  std::vector<HknpCompoundChild> children;
  HknpVec3 position{};
  HknpVec4 orientation{{0, 0, 0, 1}};
  std::uint32_t packed_filter{1};
  float mass{0.0f};
  HknpMassProperties mass_properties{};
  HknpVec4 inertia_orientation{{0, 0, 0, 1}};
};

std::size_t hknp_section_count(const HknpShape& shape);

HknpPackfile author_hknp_system(const std::vector<HknpSystemBody>& bodies);

}
