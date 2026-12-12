#pragma once

#include "fo4/nif/nif.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::nif {

enum class ModelOp : std::uint8_t {
  extrude_faces,
  bridge_loops,
  knife_plane,
  cut_loop,
  bevel_edges,
};

struct ModelOpRequest {
  ModelOp op{ModelOp::extrude_faces};
  std::uint32_t block{0};
  std::vector<std::uint32_t> tris;
  float distance{0.0f};
  std::vector<std::uint32_t> loop_a;
  std::vector<std::uint32_t> loop_b;
  std::array<float, 3> normal{0.0f, 0.0f, 1.0f};
  float offset{0.0f};
  std::vector<std::pair<std::uint32_t, std::uint32_t>> edges;
  float width{0.0f};
};

struct ModelOpReport {
  std::size_t vertices_before{0};
  std::size_t vertices_after{0};
  std::size_t triangles_before{0};
  std::size_t triangles_after{0};
  std::size_t triangles_added{0};
  std::size_t degenerate_dropped{0};
};

std::optional<ModelOp> parse_model_op(std::string_view name);
const char* model_op_name(ModelOp op) noexcept;

std::vector<std::byte> apply_model_op(const NifFile& nif, const ModelOpRequest& request,
                                      ModelOpReport* report = nullptr);

}
