#pragma once

#include "fo4/nif/nif.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace fo4::nif {

// Requires a tri-shape block and 3 floats per vertex; throws std::invalid_argument otherwise.
// Invariant: only the position bytes change (half precision rounds to even); normals, tangents, bitangent X, UVs, skin and the bounding sphere stay as stored.
std::vector<std::byte> write_shape_positions(const NifFile& nif, std::uint32_t block, std::span<const float> positions);

struct MorphNormalField {
  int size{0};
  std::vector<float> base;
  std::vector<float> morphed;
};

// Requires 3 floats per vertex in base and morphed, 2 per vertex in uvs, and tris indexing them; throws std::invalid_argument otherwise.
// Invariant: texel (x, y) samples UV ((x + 0.5) / size, (y + 0.5) / size) and holds the base and morphed unit surface normals there (angle weighted vertex normals, vertices welded by base position, interpolated across the triangle); a texel no triangle covers holds zeros.
MorphNormalField rasterize_morph_normals(std::span<const float> base, std::span<const float> morphed, std::span<const float> uvs,
                                         std::span<const std::uint16_t> tris, int size);

// Invariant: sets vertex descriptor bit 41 on every tri-shape, the bit every shape of a vanilla FaceGeom NIF carries and base head NIFs lack.
std::vector<std::byte> mark_facegen_shapes(const NifFile& nif);

}  // namespace fo4::nif
