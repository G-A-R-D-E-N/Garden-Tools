#pragma once

#include "fo4/nif/skin/skin.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace fo4::nif {

// Constraint: centers are in the shape's own vertex space; sub_segment is required when the segment has any.
struct SegmentPaint {
  float radius{1.0f};
  std::uint32_t segment{0};
  std::optional<std::uint32_t> sub_segment;
};

struct SegmentPaintReport {
  std::size_t in_reach{0};
  std::size_t changed{0};
};

// Invariant: triangles are reordered so every range stays contiguous; the table keeps its entries and shared data.
std::vector<std::byte> paint_shape_segments(const NifFile& nif, std::uint32_t block, const SegmentPaint& paint,
                                            std::span<const Point> centers, SegmentPaintReport* report = nullptr);

}
