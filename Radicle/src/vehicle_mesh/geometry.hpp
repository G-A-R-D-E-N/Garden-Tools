#pragma once

#include "fo4/vehicle_mesh/mesh.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <vector>

namespace fo4::vehicle_mesh::detail {

using V3 = std::array<double, 3>;
using Corners = std::array<V3, 3>;
using Key = std::array<std::int64_t, 3>;

inline V3 wide(const Vec3& v) { return {v[0], v[1], v[2]}; }
inline Vec3 narrow(const V3& v) {
  return {static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2])};
}
inline V3 add(const V3& a, const V3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
inline V3 sub(const V3& a, const V3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline V3 scaled(const V3& a, double s) { return {a[0] * s, a[1] * s, a[2] * s}; }
inline double dot(const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline V3 cross(const V3& a, const V3& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
inline double length(const V3& a) { return std::sqrt(dot(a, a)); }
inline V3 unit(const V3& a) {
  const double size = length(a);
  return size > 0.0 ? scaled(a, 1.0 / size) : V3{};
}

inline Key key_of(const V3& p) {
  constexpr double k_cells = 100.0;
  return {std::llround(p[0] * k_cells), std::llround(p[1] * k_cells), std::llround(p[2] * k_cells)};
}

inline V3 vertex_at(const Surface& surface, std::uint32_t index) {
  const std::size_t at = std::size_t{index} * 3;
  return {surface.positions[at], surface.positions[at + 1], surface.positions[at + 2]};
}

inline std::vector<Corners> corners_of(const Mesh& mesh) {
  std::vector<Corners> out;
  out.reserve(triangle_count(mesh));
  for (const auto& surface : mesh.surfaces) {
    for (std::size_t t = 0; t + 2 < surface.triangles.size(); t += 3) {
      out.push_back({vertex_at(surface, surface.triangles[t]), vertex_at(surface, surface.triangles[t + 1]),
                     vertex_at(surface, surface.triangles[t + 2])});
    }
  }
  return out;
}

inline V3 centroid(const Corners& c) { return scaled(add(add(c[0], c[1]), c[2]), 1.0 / 3.0); }

inline bool inside_box(const V3& p, const Box& box, double slack) {
  for (std::size_t axis = 0; axis < 3; ++axis) {
    if (p[axis] < box[2 * axis] - slack || p[axis] > box[2 * axis + 1] + slack) return false;
  }
  return true;
}

inline bool inside_any(const V3& p, std::span<const Box> boxes, double slack) {
  return std::ranges::any_of(boxes, [&](const Box& box) { return inside_box(p, box, slack); });
}

// Invariant: one welded position per distinct vertex, in the order first seen.
class PointSet {
public:
  void add(const V3& p) {
    if (seen_.try_emplace(key_of(p), points_.size()).second) points_.push_back(narrow(p));
  }
  const std::vector<Vec3>& points() const { return points_; }

private:
  std::map<Key, std::size_t> seen_;
  std::vector<Vec3> points_;
};

// Finds triangles by their middles: exactly (within rounding) or nearest.
class MiddleIndex {
public:
  explicit MiddleIndex(const std::vector<Corners>& triangles);
  std::vector<std::uint32_t> at(const Vec3& middle) const;
  // Requires a non-empty index.
  std::uint32_t nearest(const V3& point) const;
  bool empty() const { return centres_.empty(); }

private:
  void build(std::size_t first, std::size_t last, std::size_t axis);
  void search(const V3& point, std::size_t first, std::size_t last, std::size_t axis, double& best,
              std::uint32_t& found) const;

  std::vector<V3> centres_;
  std::vector<std::uint32_t> order_;
  std::map<Key, std::vector<std::uint32_t>> keys_;
};

}  // namespace fo4::vehicle_mesh::detail
