#pragma once

#include "fo4/nif/nif.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::nif {

enum class ShapeOp : std::uint8_t {
  recalc_normals,
  recalc_tangents,
  flip_normals,
  flip_winding,
  apply_transform,
  refresh_bounds,
  weld_vertices,
  remove_degenerate_triangles,
  remove_unused_vertices,
  simplify,
  sanitize,
  normalize_weights,
  limit_influences,
  prune_weights,
  copy_weights,
};

struct ShapeOpRequest {
  ShapeOp op{ShapeOp::recalc_normals};
  std::vector<std::uint32_t> blocks;
  float crease_degrees{180.0f};
  float ratio{0.5f};
  std::uint32_t max_influences{4};
  float prune_threshold{0.0f};
  std::optional<std::uint32_t> source_block;
};

struct ShapeOpReport {
  std::vector<std::uint32_t> changed;
  std::vector<std::string> skipped;
  std::vector<std::string> warnings;
  std::size_t vertices_before{0};
  std::size_t vertices_after{0};
  std::size_t triangles_before{0};
  std::size_t triangles_after{0};
  float max_error{0.0f};
  std::size_t vertices_changed{0};
  float max_weight_change{0.0f};
};

bool is_mesh_shape_op(ShapeOp op) noexcept;

std::optional<ShapeOp> parse_shape_op(std::string_view name);
const char* shape_op_name(ShapeOp op) noexcept;

std::vector<std::byte> apply_shape_op(const NifFile& nif, const ShapeOpRequest& request,
                                      ShapeOpReport* report = nullptr);

}
