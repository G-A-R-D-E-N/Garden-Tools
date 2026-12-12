#pragma once

#include "fo4/previs/precombine_plan.hpp"

#include <array>
#include <cctype>
#include <string>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace fo4::previs::detail {

using Matrix = std::array<std::array<double, 3>, 3>;

// Invariant: only Fallout4.esm 0x195411 is the ignored XLKR keyword, matched without case on the plugin name.
inline bool is_ignored_link_keyword(const FormKey& keyword) {
  if (keyword.local().value() != 0x195411u) return false;
  std::string name(keyword.owner().filename());
  for (auto& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return name == "fallout4.esm";
}

// Invariant: the Creation Kit rotation rows, row 0 is cy*cz, cy*sz, -sy; it is not the transpose.
inline Matrix euler_matrix(double rx, double ry, double rz) {
  const double cx = std::cos(rx), sx = std::sin(rx);
  const double cy = std::cos(ry), sy = std::sin(ry);
  const double cz = std::cos(rz), sz = std::sin(rz);
  return {{{cy * cz, cy * sz, -sy},
           {sx * sy * cz - cx * sz, sx * sy * sz + cx * cz, sx * cy},
           {cx * sy * cz + sx * sz, cx * sy * sz - sx * cz, cx * cy}}};
}

inline ExteriorBoundSphere merge_spheres(const ExteriorBoundSphere& a, const ExteriorBoundSphere& b) {
  const double dx = a.centre[0] - b.centre[0];
  const double dy = a.centre[1] - b.centre[1];
  const double dz = a.centre[2] - b.centre[2];
  const double distance = std::sqrt(dx * dx + dy * dy + dz * dz);
  if (distance + b.radius <= a.radius) return a;
  if (distance + a.radius <= b.radius) return b;
  ExteriorBoundSphere out;
  out.radius = (distance + a.radius + b.radius) / 2;
  const double t = (out.radius - a.radius) / distance;
  for (std::size_t k = 0; k < 3; ++k) out.centre[k] = a.centre[k] + (b.centre[k] - a.centre[k]) * t;
  return out;
}

// Requires offset + 4 <= data.size().
inline std::uint32_t read_u32_le(const std::vector<std::byte>& data, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) value |= std::to_integer<std::uint32_t>(data[offset + i]) << (8 * i);
  return value;
}

// Requires offset + 4 <= data.size().
inline float read_f32_le(const std::vector<std::byte>& data, std::size_t offset) {
  const auto bits = read_u32_le(data, offset);
  float value = 0.0f;
  std::memcpy(&value, &bits, sizeof(value));
  return value;
}

}  // namespace fo4::previs::detail
