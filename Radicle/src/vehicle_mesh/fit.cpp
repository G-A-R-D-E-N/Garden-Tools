#include "fo4/vehicle_mesh/fit.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <utility>

#include "geometry.hpp"

namespace fo4::vehicle_mesh {
namespace {

using detail::V3;

constexpr double k_flat_spread = 1.0e-6;
constexpr double k_axis_tie = 1.0e-6;
constexpr double k_ring_share = 0.75;
constexpr double k_ring_height_share = 0.1;

struct Axes {
  V3 mean{};
  std::array<V3, 3> direction{};
  std::array<double, 3> spread{};
};

// Jacobi rotations on the covariance; direction and spread come out from least to most.
Axes principal_axes(std::span<const Vec3> points) {
  if (points.size() < 2) throw std::invalid_argument("the selection has too few vertices to fit");
  Axes out;
  for (const auto& p : points) out.mean = detail::add(out.mean, detail::wide(p));
  out.mean = detail::scaled(out.mean, 1.0 / static_cast<double>(points.size()));
  double a[3][3]{};
  double v[3][3]{{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}};
  for (const auto& p : points) {
    const V3 off = detail::sub(detail::wide(p), out.mean);
    for (std::size_t i = 0; i < 3; ++i) {
      for (std::size_t j = 0; j < 3; ++j) a[i][j] += off[i] * off[j] / static_cast<double>(points.size());
    }
  }
  for (int turn = 0; turn < 64; ++turn) {
    std::size_t p = 0;
    std::size_t q = 1;
    if (std::abs(a[0][2]) > std::abs(a[p][q])) q = 2;
    if (std::abs(a[1][2]) > std::abs(a[p][q])) {
      p = 1;
      q = 2;
    }
    if (std::abs(a[p][q]) < 1.0e-12) break;
    const double theta = (a[q][q] - a[p][p]) / (2.0 * a[p][q]);
    const double t = std::copysign(1.0, theta) / (std::abs(theta) + std::hypot(theta, 1.0));
    const double c = 1.0 / std::hypot(t, 1.0);
    const double s = t * c;
    for (std::size_t k = 0; k < 3; ++k) {
      const double kp = a[k][p], kq = a[k][q];
      a[k][p] = c * kp - s * kq;
      a[k][q] = s * kp + c * kq;
      const double vp = v[k][p], vq = v[k][q];
      v[k][p] = c * vp - s * vq;
      v[k][q] = s * vp + c * vq;
    }
    for (std::size_t k = 0; k < 3; ++k) {
      const double pk = a[p][k], qk = a[q][k];
      a[p][k] = c * pk - s * qk;
      a[q][k] = s * pk + c * qk;
    }
  }
  std::array<std::size_t, 3> order{0, 1, 2};
  std::ranges::sort(order, [&](std::size_t l, std::size_t r) { return a[l][l] < a[r][r]; });
  for (std::size_t i = 0; i < 3; ++i) {
    out.spread[i] = a[order[i]][order[i]];
    out.direction[i] = {v[0][order[i]], v[1][order[i]], v[2][order[i]]};
  }
  return out;
}

Axes plane_axes(std::span<const Vec3> points) {
  Axes axes = principal_axes(points);
  if (!(axes.spread[1] > k_flat_spread)) throw std::invalid_argument("the selected vertices lie on a line");
  return axes;
}

struct Span {
  double low{std::numeric_limits<double>::infinity()};
  double high{-std::numeric_limits<double>::infinity()};

  void take(double value) {
    low = std::min(low, value);
    high = std::max(high, value);
  }
  double middle() const { return (low + high) / 2.0; }
};

Span along(std::span<const Vec3> points, const V3& axis) {
  Span out;
  for (const auto& p : points) out.take(detail::dot(detail::wide(p), axis));
  return out;
}

V3 combine(const V3& a, double s, const V3& b, double t, const V3& c, double u) {
  return detail::add(detail::add(detail::scaled(a, s), detail::scaled(b, t)), detail::scaled(c, u));
}

// Invariant: positive on the first component past the tie tolerance, taken in the order given.
V3 signed_toward(const V3& axis, std::size_t first, std::size_t second) {
  const std::size_t decides = std::abs(axis[first]) > k_axis_tie ? first : second;
  return axis[decides] < 0.0 ? detail::scaled(axis, -1.0) : axis;
}

}  // namespace

WheelFit fit_wheel(std::span<const Vec3> points) {
  const Box box = bounds_of(points);
  WheelFit fit;
  fit.centre = {(box[0] + box[1]) / 2.0f, (box[2] + box[3]) / 2.0f, (box[4] + box[5]) / 2.0f};
  fit.radius = std::max(box[3] - box[2], box[5] - box[4]) / 2.0f;
  fit.width = box[1] - box[0];
  return fit;
}

SpinFit fit_spin(std::span<const Vec3> points, bool flip) {
  V3 axis = plane_axes(points).direction[0];
  std::size_t largest = 0;
  for (std::size_t i = 1; i < 3; ++i) {
    if (std::abs(axis[i]) > std::abs(axis[largest])) largest = i;
  }
  if (axis[largest] < 0.0) axis = detail::scaled(axis, -1.0);
  if (flip) axis = detail::scaled(axis, -1.0);
  const Box box = bounds_of(points);
  return {{(box[0] + box[1]) / 2.0f, (box[2] + box[3]) / 2.0f, (box[4] + box[5]) / 2.0f}, detail::narrow(axis)};
}

HingeFit fit_hinge(std::span<const Vec3> points, bool flip) {
  const Axes axes = plane_axes(points);
  V3 hinge = axes.direction[2];
  const V3 chord = signed_toward(detail::unit(detail::cross(axes.direction[0], hinge)), 1, 2);
  hinge = std::abs(hinge[2]) > std::abs(hinge[0]) ? signed_toward(hinge, 2, 0) : signed_toward(hinge, 0, 2);
  if (flip) hinge = detail::scaled(hinge, -1.0);
  const V3 normal = detail::unit(detail::cross(hinge, chord));
  const V3 pivot = combine(hinge, along(points, hinge).middle(), normal, along(points, normal).middle(), chord,
                           along(points, chord).high);
  return {detail::narrow(pivot), detail::narrow(hinge)};
}

Vec3 fit_turret_ring(std::span<const Vec3> points) {
  const Box box = bounds_of(points);
  const double limit = box[4] + (static_cast<double>(box[5]) - box[4]) * k_ring_height_share;
  Span x;
  Span y;
  for (const auto& p : points) {
    if (p[2] > limit) continue;
    x.take(p[0]);
    y.take(p[1]);
  }
  return {static_cast<float>(x.middle()), static_cast<float>(y.middle()), box[4]};
}

GunFit fit_gun(std::span<const Vec3> points) {
  const Axes axes = principal_axes(points);
  if (!(axes.spread[2] > k_flat_spread)) throw std::invalid_argument("the selected vertices are one point");
  const V3 barrel = signed_toward(axes.direction[2], 1, 2);
  const V3& u = axes.direction[0];
  const V3& v = axes.direction[1];
  const Span length = along(points, barrel);
  const double mid_u = along(points, u).middle();
  const double mid_v = along(points, v).middle();
  GunFit fit;
  fit.trunnion = detail::narrow(combine(u, mid_u, v, mid_v, barrel, length.low));
  fit.muzzle = detail::narrow(combine(u, mid_u, v, mid_v, barrel, length.high));
  fit.axis = detail::narrow(barrel);
  return fit;
}

SteeringFit fit_steering_wheel(std::span<const Vec3> points) {
  V3 column = plane_axes(points).direction[0];
  if (std::abs(column[1]) > k_axis_tie) {
    if (column[1] < 0.0) column = detail::scaled(column, -1.0);
  } else if (column[2] > 0.0) {
    column = detail::scaled(column, -1.0);
  }
  const auto flattened = [&](const V3& direction) {
    return detail::sub(direction, detail::scaled(column, detail::dot(direction, column)));
  };
  V3 up = flattened({0.0, 0.0, 1.0});
  if (!(detail::length(up) > k_axis_tie)) up = flattened({0.0, 1.0, 0.0});
  up = detail::unit(up);
  const V3 right = detail::unit(detail::cross(column, up));

  std::vector<Vec3> rim(points.begin(), points.end());
  V3 hub{};
  double outer = 0.0;
  // The second pass recentres on the rim, so a column or an uneven hub does not move it.
  for (int pass = 0; pass < 2; ++pass) {
    hub = combine(right, along(rim, right).middle(), up, along(rim, up).middle(), column, along(rim, column).middle());
    const auto radius_of = [&](const Vec3& p) { return detail::length(flattened(detail::sub(detail::wide(p), hub))); };
    outer = 0.0;
    for (const auto& p : points) outer = std::max(outer, radius_of(p));
    rim.clear();
    for (const auto& p : points) {
      if (radius_of(p) >= outer * k_ring_share) rim.push_back(p);
    }
  }
  const Span depth = along(rim, column);
  hub = combine(right, along(rim, right).middle(), up, along(rim, up).middle(), column, depth.middle());
  const double tube = (depth.high - depth.low) / 2.0;
  const double radius = outer - tube;

  const double across = radius * std::numbers::sqrt3 / 2.0;
  const double above = radius / 2.0;
  SteeringFit fit;
  fit.hub = detail::narrow(hub);
  fit.axis = detail::narrow(column);
  fit.rim_radius = static_cast<float>(radius);
  fit.tube_radius = static_cast<float>(tube);
  fit.left_hand = detail::narrow(detail::add(hub, detail::add(detail::scaled(right, -across), detail::scaled(up, above))));
  fit.right_hand = detail::narrow(detail::add(hub, detail::add(detail::scaled(right, across), detail::scaled(up, above))));
  return fit;
}

SeatLayout lay_out_seats(std::span<const Vec3> points, std::optional<float> marker_drop) {
  if (points.empty()) throw std::invalid_argument("seats need the driver's point");
  if (marker_drop && (!std::isfinite(*marker_drop) || !(*marker_drop > 0.0f))) {
    throw std::invalid_argument("the seat marker drop must be above zero");
  }
  SeatLayout layout;
  layout.driver = points.front();
  layout.passengers.assign(points.begin() + 1, points.end());
  if (marker_drop) layout.marker = Vec3{layout.driver[0], layout.driver[1], layout.driver[2] - *marker_drop};
  return layout;
}

std::vector<CollisionHull> collision_hulls(const CutResult& result, std::span<const std::string> chosen,
                                           std::uint32_t material_crc) {
  const Mesh body = part_mesh(result, k_body);
  for (const auto& name : chosen) {
    if (std::ranges::none_of(body.surfaces, [&](const Surface& surface) { return surface.name == name; })) {
      throw std::invalid_argument("no shape is named " + name);
    }
  }
  std::vector<CollisionHull> out;
  for (std::size_t s = 0; s < body.surfaces.size(); ++s) {
    const Surface& surface = body.surfaces[s];
    if (surface.triangles.empty()) continue;
    if (!chosen.empty() && std::ranges::find(chosen, surface.name) == chosen.end()) continue;
    std::vector<nif::HknpVec3> points(surface.positions.size() / 3);
    for (std::size_t v = 0; v < points.size(); ++v) {
      for (std::size_t i = 0; i < 3; ++i) points[v][i] = surface.positions[v * 3 + i] / nif::k_hknp_game_units_per_metre;
    }
    std::vector<nif::HknpTriangle> triangles;
    triangles.reserve(surface.triangles.size() / 3);
    for (std::size_t t = 0; t + 2 < surface.triangles.size(); t += 3) {
      triangles.push_back({surface.triangles[t], surface.triangles[t + 1], surface.triangles[t + 2]});
    }
    CollisionHull hull;
    hull.surface = static_cast<std::uint32_t>(s);
    hull.name = surface.name;
    try {
      hull.shape = nif::make_hknp_hull(points, triangles, material_crc);
    } catch (const std::invalid_argument& error) {
      hull.refusal = error.what();
    }
    out.push_back(std::move(hull));
  }
  return out;
}

}  // namespace fo4::vehicle_mesh
