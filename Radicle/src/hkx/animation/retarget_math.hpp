#pragma once

#include "fo4/hkx/retarget.hpp"
#include "../write_internal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::hkx::retargeting {

using Quat = std::array<float, 4>;
using Vec = std::array<float, 3>;

inline constexpr Quat kIdentity{0.0f, 0.0f, 0.0f, 1.0f};
inline constexpr std::size_t kMaxSamples = 1u << 20;
inline constexpr float kTinyLength = 1e-6f;

inline Quat normalised(const Quat& q) { return detail::normalised_quaternion(q).value_or(kIdentity); }

inline Quat conjugate(const Quat& q) { return {-q[0], -q[1], -q[2], q[3]}; }

inline Quat product(const Quat& p, const Quat& r) {
  return normalised({p[3] * r[0] + p[0] * r[3] + p[1] * r[2] - p[2] * r[1],
                     p[3] * r[1] - p[0] * r[2] + p[1] * r[3] + p[2] * r[0],
                     p[3] * r[2] + p[0] * r[1] - p[1] * r[0] + p[2] * r[3],
                     p[3] * r[3] - p[0] * r[0] - p[1] * r[1] - p[2] * r[2]});
}

inline Vec rotate(const Quat& q, const Vec& v) {
  const float tx = 2.0f * (q[1] * v[2] - q[2] * v[1]);
  const float ty = 2.0f * (q[2] * v[0] - q[0] * v[2]);
  const float tz = 2.0f * (q[0] * v[1] - q[1] * v[0]);
  return {v[0] + q[3] * tx + (q[1] * tz - q[2] * ty), v[1] + q[3] * ty + (q[2] * tx - q[0] * tz),
          v[2] + q[3] * tz + (q[0] * ty - q[1] * tx)};
}

inline Vec add(const Vec& a, const Vec& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }

inline Vec subtract(const Vec& a, const Vec& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }

inline Vec scaled(const Vec& v, float by) { return {v[0] * by, v[1] * by, v[2] * by}; }

inline float dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

inline Vec cross(const Vec& a, const Vec& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

inline float length_of(const Vec& v) { return std::sqrt(dot(v, v)); }

inline std::optional<Vec> direction(const Vec& v, float shortest = kTinyLength) {
  const float length = length_of(v);
  if (!(length > shortest)) return std::nullopt;
  return scaled(v, 1.0f / length);
}

inline bool ordered(const HkxSkeleton& skeleton) {
  const std::size_t bones = skeleton.bone_names.size();
  if (bones == 0 || skeleton.parent_indices.size() != bones || skeleton.reference_pose.size() != bones) return false;
  for (std::size_t i = 0; i < bones; ++i) {
    const std::int16_t parent = skeleton.parent_indices[i];
    if (parent != -1 && (parent < 0 || static_cast<std::size_t>(parent) >= i)) return false;
  }
  return true;
}

inline std::string lower(std::string_view text) {
  std::string out(text);
  for (char& c : out) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return out;
}

inline std::optional<std::size_t> bone_named(const HkxSkeleton& skeleton, const std::string& name) {
  const auto& names = skeleton.bone_names;
  const auto exact = std::find(names.begin(), names.end(), name);
  if (exact != names.end()) return static_cast<std::size_t>(exact - names.begin());
  const std::string wanted = lower(name);
  for (std::size_t i = 0; i < names.size(); ++i) {
    if (lower(names[i]) == wanted) return i;
  }
  return std::nullopt;
}

}  // namespace fo4::hkx::retargeting
