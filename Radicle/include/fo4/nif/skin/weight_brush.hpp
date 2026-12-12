#pragma once

#include "fo4/nif/nif.hpp"
#include "fo4/nif/skin/skin.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace fo4::nif {

using Point = std::array<float, 3>;

struct VertexWeights {
  std::array<std::uint8_t, k_max_influences_per_vertex> bone{};
  std::array<float, k_max_influences_per_vertex> weight{};
};

enum class BrushMode : std::uint8_t { add, subtract, replace, smooth };
enum class BrushFalloff : std::uint8_t { smoothstep, linear, constant };

struct WeightBrush {
  BrushMode mode{BrushMode::add};
  BrushFalloff falloff{BrushFalloff::smoothstep};
  Point center{0.0f, 0.0f, 0.0f};
  float radius{1.0f};
  float strength{1.0f};
  std::uint32_t bone{0};
  float target{1.0f};
};

struct WeightBrushReport {
  std::size_t in_reach{0};
  std::size_t changed{0};
  std::size_t skipped{0};
  float max_weight_change{0.0f};
};

VertexWeights pack_influences(std::span<const Influence> influences, std::span<const std::uint8_t> locked_bones = {});

WeightBrushReport apply_weight_brush(std::span<const Point> positions, std::span<const std::uint16_t> triangles,
                                     std::span<VertexWeights> vertices, const WeightBrush& brush,
                                     std::span<const std::uint8_t> locked_bones = {});

std::vector<VertexWeights> read_shape_weights(const NifFile& nif, std::uint32_t shape);

std::vector<std::byte> write_shape_weights(const NifFile& nif, std::uint32_t shape,
                                           std::span<const VertexWeights> weights);

std::vector<std::byte> brush_shape_weights(const NifFile& nif, std::uint32_t shape, const WeightBrush& brush,
                                           std::span<const std::uint8_t> locked_bones = {},
                                           WeightBrushReport* report = nullptr);

}
