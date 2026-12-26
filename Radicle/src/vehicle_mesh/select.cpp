#include "fo4/vehicle_mesh/mesh.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <numeric>
#include <set>
#include <stdexcept>

#include "geometry.hpp"

namespace fo4::vehicle_mesh {
namespace detail {

MiddleIndex::MiddleIndex(const std::vector<Corners>& triangles) {
  centres_.reserve(triangles.size());
  for (const auto& triangle : triangles) centres_.push_back(centroid(triangle));
  for (std::size_t t = 0; t < centres_.size(); ++t) keys_[key_of(centres_[t])].push_back(static_cast<std::uint32_t>(t));
  order_.resize(centres_.size());
  std::iota(order_.begin(), order_.end(), 0U);
  build(0, order_.size(), 0);
}

std::vector<std::uint32_t> MiddleIndex::at(const Vec3& middle) const {
  const V3 point = wide(middle);
  const Key key = key_of(point);
  if (const auto found = keys_.find(key); found != keys_.end()) return found->second;
  constexpr double k_rounding_slack = 0.0075;
  std::vector<std::uint32_t> out;
  for (std::int64_t dx = -1; dx <= 1; ++dx) {
    for (std::int64_t dy = -1; dy <= 1; ++dy) {
      for (std::int64_t dz = -1; dz <= 1; ++dz) {
        const auto found = keys_.find(Key{key[0] + dx, key[1] + dy, key[2] + dz});
        if (found == keys_.end()) continue;
        for (const auto t : found->second) {
          const V3 off = sub(centres_[t], point);
          if (std::max({std::abs(off[0]), std::abs(off[1]), std::abs(off[2])}) <= k_rounding_slack) out.push_back(t);
        }
      }
    }
  }
  return out;
}

std::uint32_t MiddleIndex::nearest(const V3& point) const {
  if (centres_.empty()) throw std::invalid_argument("the mesh has no triangles");
  double best = std::numeric_limits<double>::infinity();
  std::uint32_t found = 0;
  search(point, 0, order_.size(), 0, best, found);
  return found;
}

void MiddleIndex::build(std::size_t first, std::size_t last, std::size_t axis) {
  if (last - first < 2) return;
  const std::size_t mid = first + (last - first) / 2;
  const auto begin = order_.begin();
  std::nth_element(begin + static_cast<std::ptrdiff_t>(first), begin + static_cast<std::ptrdiff_t>(mid),
                   begin + static_cast<std::ptrdiff_t>(last),
                   [&](std::uint32_t a, std::uint32_t b) { return centres_[a][axis] < centres_[b][axis]; });
  build(first, mid, (axis + 1) % 3);
  build(mid + 1, last, (axis + 1) % 3);
}

void MiddleIndex::search(const V3& point, std::size_t first, std::size_t last, std::size_t axis, double& best,
                         std::uint32_t& found) const {
  if (first >= last) return;
  const std::size_t mid = first + (last - first) / 2;
  const V3 off = sub(point, centres_[order_[mid]]);
  const double distance = dot(off, off);
  if (distance < best) {
    best = distance;
    found = order_[mid];
  }
  const std::size_t next = (axis + 1) % 3;
  const bool below = off[axis] < 0.0;
  search(point, below ? first : mid + 1, below ? mid : last, next, best, found);
  if (off[axis] * off[axis] < best) search(point, below ? mid + 1 : first, below ? last : mid, next, best, found);
}

}  // namespace detail

namespace {

using detail::Corners;
using detail::V3;

constexpr std::size_t k_leaf_triangles = 8;

// Bounding volume tree for the "is anything between this point and the eye" test.
class Occluders {
public:
  explicit Occluders(const std::vector<Corners>& triangles) : triangles_(triangles), order_(triangles.size()) {
    std::iota(order_.begin(), order_.end(), 0U);
    if (!order_.empty()) build(0, order_.size());
  }

  bool blocked(const V3& origin, const V3& direction, double near, double far, std::size_t self) const {
    if (nodes_.empty()) return false;
    std::vector<std::size_t> pending{0};
    while (!pending.empty()) {
      const Node& node = nodes_[pending.back()];
      pending.pop_back();
      if (!crosses(node, origin, direction, near, far)) continue;
      if (node.right == 0) {
        for (std::size_t i = node.first; i < node.last; ++i) {
          if (order_[i] != self && hits(triangles_[order_[i]], origin, direction, near, far)) return true;
        }
        continue;
      }
      pending.push_back(node.left);
      pending.push_back(node.right);
    }
    return false;
  }

private:
  struct Node {
    V3 low{};
    V3 high{};
    std::size_t first{0};
    std::size_t last{0};
    std::size_t left{0};
    std::size_t right{0};
  };

  std::size_t build(std::size_t first, std::size_t last) {
    Node node;
    node.first = first;
    node.last = last;
    node.low = node.high = triangles_[order_[first]][0];
    for (std::size_t i = first; i < last; ++i) {
      for (const auto& corner : triangles_[order_[i]]) {
        for (std::size_t axis = 0; axis < 3; ++axis) {
          node.low[axis] = std::min(node.low[axis], corner[axis]);
          node.high[axis] = std::max(node.high[axis], corner[axis]);
        }
      }
    }
    const std::size_t at = nodes_.size();
    nodes_.push_back(node);
    if (last - first <= k_leaf_triangles) return at;
    std::size_t axis = 0;
    for (std::size_t other = 1; other < 3; ++other) {
      if (node.high[other] - node.low[other] > node.high[axis] - node.low[axis]) axis = other;
    }
    const std::size_t mid = first + (last - first) / 2;
    const auto begin = order_.begin();
    std::nth_element(begin + static_cast<std::ptrdiff_t>(first), begin + static_cast<std::ptrdiff_t>(mid),
                     begin + static_cast<std::ptrdiff_t>(last), [&](std::uint32_t a, std::uint32_t b) {
                       return detail::centroid(triangles_[a])[axis] < detail::centroid(triangles_[b])[axis];
                     });
    const std::size_t left = build(first, mid);
    const std::size_t right = build(mid, last);
    nodes_[at].left = left;
    nodes_[at].right = right;
    return at;
  }

  static bool crosses(const Node& node, const V3& origin, const V3& direction, double near, double far) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      if (direction[axis] == 0.0) {
        if (origin[axis] < node.low[axis] || origin[axis] > node.high[axis]) return false;
        continue;
      }
      double a = (node.low[axis] - origin[axis]) / direction[axis];
      double b = (node.high[axis] - origin[axis]) / direction[axis];
      if (a > b) std::swap(a, b);
      near = std::max(near, a);
      far = std::min(far, b);
      if (near > far) return false;
    }
    return true;
  }

  static bool hits(const Corners& c, const V3& origin, const V3& direction, double near, double far) {
    const V3 ab = detail::sub(c[1], c[0]);
    const V3 ac = detail::sub(c[2], c[0]);
    const V3 p = detail::cross(direction, ac);
    const double det = detail::dot(ab, p);
    if (std::abs(det) < 1e-12) return false;
    const V3 from = detail::sub(origin, c[0]);
    const double u = detail::dot(from, p) / det;
    if (u < 0.0 || u > 1.0) return false;
    const V3 q = detail::cross(from, ab);
    const double v = detail::dot(direction, q) / det;
    if (v < 0.0 || u + v > 1.0) return false;
    const double t = detail::dot(ac, q) / det;
    return t > near && t < far;
  }

  const std::vector<Corners>& triangles_;
  std::vector<std::uint32_t> order_;
  std::vector<Node> nodes_;
};

bool inside_polygon(double x, double y, std::span<const std::array<float, 2>> polygon) {
  bool inside = false;
  for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
    const double xi = polygon[i][0], yi = polygon[i][1], xj = polygon[j][0], yj = polygon[j][1];
    if ((yi > y) != (yj > y) && x < (xj - xi) * (y - yi) / (yj - yi) + xi) inside = !inside;
  }
  return inside;
}

Vec3 rounded(const V3& point) {
  const auto key = detail::key_of(point);
  return detail::narrow({static_cast<double>(key[0]) / 100.0, static_cast<double>(key[1]) / 100.0,
                         static_cast<double>(key[2]) / 100.0});
}

}  // namespace

std::vector<Vec3> middles_of(const Mesh& mesh, std::span<const std::uint32_t> triangles) {
  const auto corners = detail::corners_of(mesh);
  std::set<detail::Key> seen;
  std::vector<Vec3> out;
  for (const auto t : triangles) {
    if (t >= corners.size()) throw std::invalid_argument("a selected triangle is not in the mesh");
    const V3 middle = detail::centroid(corners[t]);
    if (seen.insert(detail::key_of(middle)).second) out.push_back(rounded(middle));
  }
  return out;
}

Match match_middles(const Mesh& mesh, std::span<const Vec3> middles) {
  const detail::MiddleIndex index(detail::corners_of(mesh));
  std::set<std::uint32_t> found;
  Match match;
  for (const auto& middle : middles) {
    const auto exact = index.at(middle);
    if (!exact.empty()) {
      found.insert(exact.begin(), exact.end());
      continue;
    }
    ++match.unmatched;
    if (!index.empty()) found.insert(index.nearest(detail::wide(middle)));
  }
  match.triangles.assign(found.begin(), found.end());
  return match;
}

std::vector<Vec3> mirrored_middles(const Mesh& mesh, std::span<const Vec3> middles) {
  const auto corners = detail::corners_of(mesh);
  const detail::MiddleIndex index(corners);
  std::set<detail::Key> held;
  std::vector<Vec3> out;
  for (const auto& middle : middles) {
    if (held.insert(detail::key_of(detail::wide(middle))).second) out.push_back(middle);
  }
  if (index.empty()) return out;
  for (const auto& middle : middles) {
    const V3 mirrored{-static_cast<double>(middle[0]), middle[1], middle[2]};
    const V3 found = detail::centroid(corners[index.nearest(mirrored)]);
    if (held.insert(detail::key_of(found)).second) out.push_back(rounded(found));
  }
  return out;
}

std::vector<std::uint32_t> triangles_in_polygon(const Mesh& mesh, const View& view,
                                                std::span<const std::array<float, 2>> polygon, bool through) {
  if (polygon.size() < 3) throw std::invalid_argument("a selection polygon needs at least three corners");
  if (view.eye.has_value() == view.toward_eye.has_value()) {
    throw std::invalid_argument("a view needs either an eye point or a direction toward the eye");
  }
  const auto corners = detail::corners_of(mesh);
  std::optional<Occluders> occluders;
  if (!through) occluders.emplace(corners);
  const auto& m = view.matrix;
  std::vector<std::uint32_t> out;
  for (std::size_t t = 0; t < corners.size(); ++t) {
    const V3 p = detail::centroid(corners[t]);
    const double w = m[12] * p[0] + m[13] * p[1] + m[14] * p[2] + m[15];
    if (!(w > 0.0)) continue;
    const double x = (m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3]) / w;
    const double y = (m[4] * p[0] + m[5] * p[1] + m[6] * p[2] + m[7]) / w;
    if (!inside_polygon(x, y, polygon)) continue;
    if (occluders) {
      const V3 toward = view.eye ? detail::sub(detail::wide(*view.eye), p) : detail::wide(*view.toward_eye);
      const double size = detail::length(toward);
      const double far = view.eye ? 1.0 : std::numeric_limits<double>::infinity();
      if (size > 0.0 && occluders->blocked(p, toward, k_weld_units / size, far, t)) continue;
    }
    out.push_back(static_cast<std::uint32_t>(t));
  }
  return out;
}

std::vector<std::uint32_t> combine_selection(std::span<const std::uint32_t> held, std::span<const std::uint32_t> picked,
                                             SelectMode mode) {
  const std::set<std::uint32_t> old(held.begin(), held.end());
  const std::set<std::uint32_t> fresh(picked.begin(), picked.end());
  if (mode == SelectMode::toggle) {
    mode = std::ranges::includes(old, fresh) ? SelectMode::remove : SelectMode::add;
  }
  std::vector<std::uint32_t> out;
  if (mode == SelectMode::replace) {
    out.assign(fresh.begin(), fresh.end());
  } else if (mode == SelectMode::add) {
    std::ranges::set_union(old, fresh, std::back_inserter(out));
  } else {
    std::ranges::set_difference(old, fresh, std::back_inserter(out));
  }
  return out;
}

}  // namespace fo4::vehicle_mesh
