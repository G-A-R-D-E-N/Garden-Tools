#pragma once

// Constraint: an object is reported hidden only when every eye finds it behind the occluders, so a missing, empty or non-finite input leaves it visible.

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace fo4::previs {

// Constraint: one cube-map face is this many pixels square; the mip pyramid above it is built down to one texel.
inline constexpr std::uint32_t k_hiz_face_size = 64;
inline constexpr double k_hiz_near = 1.0;
// Constraint: a box hides only when its nearest depth exceeds the pyramid depth by this much, so a body's own triangles never hide it.
inline constexpr double k_hiz_depth_margin = 0.5;
inline constexpr float k_hiz_view_step = 256.0f;
inline constexpr float k_hiz_view_margin = 256.0f;
inline constexpr std::array<std::uint32_t, 3> k_hiz_max_eyes_per_axis{12, 12, 6};

// Constraint: eyes lie on a grid over the volume, both ends included, at most k_hiz_max_eyes_per_axis per axis; an inverted or non-finite volume gives no eyes.
std::vector<std::array<float, 3>> uvd_hiz_sample_points(const std::array<float, 6>& volume);

// Constraint: one flag per box, 1 when the box is hidden from every eye; occluders are xyz triangles in any winding, and the result is a pure function of the inputs.
std::vector<std::uint8_t> uvd_hiz_hidden(std::span<const std::array<float, 9>> occluders, std::span<const std::array<float, 6>> boxes,
                                         std::span<const std::array<float, 3>> eyes);

}  // namespace fo4::previs
