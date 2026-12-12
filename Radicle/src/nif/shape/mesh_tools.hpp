#pragma once

#include "fo4/nif/shape/customization_remap.hpp"
#include "fo4/nif/shape/shape_ops.hpp"
#include "shape_ops_internal.hpp"
#include "../write/write_model.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fo4::nif::mesh_detail {

using shape_detail::Layout;
using shape_detail::Vec3;
using write_detail::Bytes;

using Vertex = Bytes;

struct Geometry {
  std::vector<Vertex> vertices;
  std::vector<std::uint32_t> triangles;
};

struct Delta {
  std::size_t vertices_before{0};
  std::size_t vertices_after{0};
  std::size_t triangles_before{0};
  std::size_t triangles_after{0};
  float max_error{0.0f};
  std::size_t vertices_changed{0};
  float max_weight_change{0.0f};
  std::vector<std::uint32_t> unhonoured_vertices;
};

std::optional<std::string> apply_mesh_op(write_detail::Model& model, std::uint32_t block, ShapeOp op,
                                         const Layout& layout, float ratio, Delta* delta,
                                         std::vector<RemapRecord>* remap = nullptr);

std::optional<std::string> sanitize_normals(Bytes& bytes, const Shape& shape, const Layout& layout);

}
