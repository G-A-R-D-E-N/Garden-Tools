#pragma once

#include "fo4/texture/image.hpp"

#include <array>
#include <cstddef>
#include <span>
#include <vector>

namespace fo4::texture {

using Colour3 = std::array<float, 3>;

struct ColourPoint {
  Colour3 at{};
  float weight{0.0f};
};

// Invariant: one point per occupied 6-bit RGB bucket, at the mean stored colour of its pixels, in bucket order.
std::vector<ColourPoint> colour_points(const RgbaImage& image, bool skip_transparent);

// Invariant: deterministic median cut refined by k-means; returns at most `count` centres and none for no points.
std::vector<Colour3> cluster_colours(std::vector<ColourPoint> points, std::size_t count);

// Requires a non-empty centres.
std::size_t nearest_centre(const Colour3& colour, std::span<const Colour3> centres) noexcept;

}  // namespace fo4::texture
