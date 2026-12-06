#pragma once

#include "fo4/nif/havok/hknp_decode.hpp"
#include "fo4/nif/havok/hknp_encode.hpp"
#include "fo4/nif/nif.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace fo4::nif {

inline constexpr std::uint32_t k_convex_shape_flags = 0x01000143U;

struct MeshHull {
  HknpShape shape;
  std::vector<std::uint16_t> face_indices;
  float nearest_face_distance_metres{0.0f};
  float volume_metres3{0.0f};
  std::size_t triangles_considered{0};
  std::size_t distinct_positions{0};
};

MeshHull build_convex_hull_from_mesh(std::span<const float> verts, std::span<const std::uint16_t> tris,
                                    std::uint32_t material_crc, float tolerance_nif_units = 1e-3f,
                                    float game_units_per_metre = k_hknp_game_units_per_metre);

std::vector<std::byte> encode_collision_payload(std::span<const float> verts, std::span<const std::uint16_t> tris,
                                               std::uint32_t material_crc, const HknpStaticBody& body,
                                               float tolerance_nif_units = 1e-3f,
                                               float game_units_per_metre = k_hknp_game_units_per_metre);

std::vector<std::byte> replace_collision_blob(const NifFile& nif, std::uint32_t block, std::span<const std::byte> payload);
}
