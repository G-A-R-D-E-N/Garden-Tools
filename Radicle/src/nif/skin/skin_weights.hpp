#pragma once

#include "fo4/nif/shape/shape_mesh.hpp"
#include "skin_op_dispatch.hpp"
#include "../shape/mesh_tools.hpp"
#include "../shape/shape_ops_internal.hpp"
#include "../write/write_model.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fo4::nif::skin_detail {

struct Skin {
  std::array<float, 4> weight{};
  std::array<std::uint8_t, 4> bone{};
};

using Skins = std::vector<Skin>;

Skins read_skins(const Shape& shape);

std::vector<shape_detail::Vec3> global_vertex_points(const NifFile& nif, std::uint32_t block,
                                                     const std::vector<float>& verts);

float distance_to_triangle(const std::array<float, 3>& point, const std::array<float, 3>& a,
                           const std::array<float, 3>& b, const std::array<float, 3>& c);

std::optional<std::string> write_skin_bytes(write_detail::Bytes& bytes, const shape_detail::Layout& layout,
                                            const Skins& before, const Skins& after, mesh_detail::Delta* delta);

}
