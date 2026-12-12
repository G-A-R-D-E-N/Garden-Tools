#include "fo4/forms/placed_reference_authoring.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace fo4::forms {
namespace {

using Vec = std::array<float, 3>;
using Mat = std::array<std::array<float, 3>, 3>;

Mat euler_matrix(float rx, float ry, float rz) {
  const float cx = std::cos(rx), sx = std::sin(rx), cy = std::cos(ry), sy = std::sin(ry), cz = std::cos(rz), sz = std::sin(rz);
  return {{{cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx},
           {sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx},
           {-sy, cy * sx, cy * cx}}};
}

Mat multiply(const Mat& a, const Mat& b) {
  Mat out{};
  for (std::size_t r = 0; r < 3; ++r) {
    for (std::size_t c = 0; c < 3; ++c) {
      for (std::size_t k = 0; k < 3; ++k) out[r][c] += a[r][k] * b[k][c];
    }
  }
  return out;
}

Vec rotate(const Mat& m, const Vec& v) {
  return {m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2], m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2],
          m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2]};
}

Vec euler_of(const Mat& m) {
  const float sy = std::clamp(-m[2][0], -1.0f, 1.0f);
  const float ry = std::asin(sy);
  if (std::abs(sy) < 0.99999f) return {std::atan2(m[2][1], m[2][2]), ry, std::atan2(m[1][0], m[0][0])};
  return {std::atan2(-m[1][2], m[1][1]), ry, 0.0f};
}

// Requires: columns are the plane width axis, plane normal axis and plane height axis in box space; each is one box axis.
Mat face_basis(std::size_t axis) {
  if (axis == 0) return {{{0.0f, -1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}};
  if (axis == 2) return {{{1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f}}};
  return {{{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}};
}

float extent_along(const Mat& basis, std::size_t column, const Vec& half) {
  float out = 0.0f;
  for (std::size_t row = 0; row < 3; ++row) out += std::abs(basis[row][column]) * half[row];
  return out;
}

// Requires: the vector has exactly one non-zero component; the result indexes faces ordered +X, -X, +Y, -Y, +Z, -Z.
std::size_t face_index(const Vec& direction) {
  std::size_t axis = 0;
  for (std::size_t i = 1; i < 3; ++i) {
    if (std::abs(direction[i]) > std::abs(direction[axis])) axis = i;
  }
  return axis * 2 + (direction[axis] < 0.0f ? 1 : 0);
}

}  // namespace

std::vector<FormKey> create_occlusion_box(Plugin& patch, const fo4::env::Environment& env, const OcclusionBoxSpec& spec) {
  for (const auto extent : spec.half_extents) {
    if (!std::isfinite(extent) || !(extent > 0.0f)) throw PlacedReferenceError("an occlusion box needs a positive size on every axis");
  }
  const auto rotation = euler_matrix(spec.transform.rx, spec.transform.ry, spec.transform.rz);
  struct Face {
    PlaneEdit plane;
    std::array<std::optional<FormKey>, 4> neighbours;
  };
  std::array<Face, 6> faces{};
  std::array<AuthoredSpec, 6> specs{};
  for (std::size_t index = 0; index < 6; ++index) {
    const std::size_t axis = index / 2;
    const float sign = index % 2 == 0 ? 1.0f : -1.0f;
    const auto basis = face_basis(axis);
    Vec centre{};
    centre[axis] = sign * spec.half_extents[axis];
    const auto world_centre = rotate(rotation, centre);
    const auto euler = euler_of(multiply(rotation, basis));
    auto& authored = specs[index];
    authored.kind = AuthoredKind::occlusion_plane;
    authored.cell = spec.cell;
    authored.base = spec.base;
    authored.transform = {spec.transform.x + world_centre[0], spec.transform.y + world_centre[1], spec.transform.z + world_centre[2],
                          euler[0], euler[1], euler[2]};
    authored.width = 2.0f * extent_along(basis, 0, spec.half_extents);
    authored.height = 2.0f * extent_along(basis, 2, spec.half_extents);
    faces[index].plane.width = authored.width;
    faces[index].plane.height = authored.height;
    faces[index].plane.position = {authored.transform.x, authored.transform.y, authored.transform.z};
    faces[index].plane.rotation = axis_angle_from_euler(euler[0], euler[1], euler[2]);
  }

  auto next = patch;
  std::vector<FormKey> keys;
  keys.reserve(6);
  for (const auto& authored : specs) keys.push_back(create_authored_reference(next, env, authored));
  for (std::size_t index = 0; index < 6; ++index) {
    const auto basis = face_basis(index / 2);
    const Vec right{basis[0][0], basis[1][0], basis[2][0]};
    const Vec top{basis[0][2], basis[1][2], basis[2][2]};
    const Vec left{-right[0], -right[1], -right[2]};
    const Vec bottom{-top[0], -top[1], -top[2]};
    auto& links = faces[index].neighbours;
    links[0] = keys[face_index(right)];
    links[1] = keys[face_index(left)];
    links[2] = keys[face_index(bottom)];
    links[3] = keys[face_index(top)];
    set_placed_reference_occlusion_plane(next, keys[index], faces[index].plane, links);
  }
  patch = std::move(next);
  return keys;
}

}  // namespace fo4::forms
