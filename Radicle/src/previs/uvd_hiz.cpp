#include "fo4/previs/uvd_hiz.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

namespace fo4::previs {

namespace {

using Vec3 = std::array<double, 3>;
using Plane = std::array<double, 4>;
using Triangle = std::array<Vec3, 3>;

constexpr std::size_t k_size = k_hiz_face_size;
constexpr double k_inf = std::numeric_limits<double>::infinity();
// Constraint: an inclusive edge test with this slack lets both triangles of a shared diagonal claim the pixels on it.
constexpr double k_edge_slack = 1e-7;
constexpr double k_min_area = 1e-18;
constexpr double k_parallel = 1e-12;
constexpr std::size_t k_zoom_size = 16;
constexpr double k_zoom_pixels = 16.0;
constexpr double k_zoom_pad = 0.625;
constexpr double k_zoom_min_half = 1.0 / static_cast<double>(k_hiz_face_size);
constexpr std::array<std::size_t, 4> k_zoom_window{0, k_zoom_size - 1, 0, k_zoom_size - 1};

// Constraint: a box side clipped by the five frustum planes and four texel planes has at most thirteen vertices, and a triangle clipped by the near plane at most four.
struct Polygon {
  std::array<Vec3, 16> v{};
  std::size_t n{0};
};

// Constraint: the near plane then the four side planes of a 90 degree frustum, each kept where the signed distance is not negative.
constexpr std::array<Plane, 5> k_frustum{{{0, 0, 1, k_hiz_near}, {-1, 0, 1, 0}, {1, 0, 1, 0}, {0, -1, 1, 0}, {0, 1, 1, 0}}};
// Constraint: a zoomed view may reach two texels past the face edge, so an occluder is kept up to three texels past it; a wall just outside the face would otherwise leave a false gap at the zoom's edge.
constexpr double k_keep_margin = 6.0 / static_cast<double>(k_hiz_face_size);
constexpr std::array<Plane, 5> k_keep{
    {{0, 0, 1, k_hiz_near}, {-1, 0, 1 + k_keep_margin, 0}, {1, 0, 1 + k_keep_margin, 0}, {0, -1, 1 + k_keep_margin, 0}, {0, 1, 1 + k_keep_margin, 0}}};

struct Face {
  std::size_t forward;
  std::size_t right;
  std::size_t up;
  double sign;
  double centre_u{0.0};
  double centre_v{0.0};
  double scale{1.0};
};

Face face_of(std::size_t index) {
  const std::size_t axis = index / 2;
  return {axis, (axis + 1) % 3, (axis + 2) % 3, (index % 2) == 0 ? 1.0 : -1.0};
}

Vec3 to_face(const Face& face, const Vec3& point, const Vec3& eye) {
  const double depth = face.sign * (point[face.forward] - eye[face.forward]);
  return {(point[face.right] - eye[face.right] - face.centre_u * depth) / face.scale,
          (point[face.up] - eye[face.up] - face.centre_v * depth) / face.scale, depth};
}

double distance_to(const Plane& plane, const Vec3& p) { return plane[0] * p[0] + plane[1] * p[1] + plane[2] * p[2] - plane[3]; }

Polygon clip(const Polygon& in, const Plane& plane) {
  Polygon out;
  for (std::size_t i = 0; i < in.n; ++i) {
    const Vec3& a = in.v[i];
    const Vec3& b = in.v[(i + 1) % in.n];
    const double da = distance_to(plane, a);
    const double db = distance_to(plane, b);
    if (da >= 0.0) out.v[out.n++] = a;
    if ((da >= 0.0) != (db >= 0.0)) {
      const double t = da / (da - db);
      out.v[out.n++] = {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
    }
  }
  return out;
}

bool finite3(const Vec3& p) { return std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]); }

using Depth = std::vector<double>;
using Pyramid = std::vector<Depth>;
// Constraint: the inclusive pixel columns then rows a render writes; texels outside it are never read.
using Window = std::array<std::size_t, 4>;

void raster(Depth& depth, std::size_t side, const Window& window, const Vec3& a, const Vec3& b, const Vec3& c) {
  const double sx[3] = {a[0] / a[2], b[0] / b[2], c[0] / c[2]};
  const double sy[3] = {a[1] / a[2], b[1] / b[2], c[1] / c[2]};
  const double area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
  if (!(std::abs(area) > k_min_area)) return;
  const Vec3 e1{b[0] - a[0], b[1] - a[1], b[2] - a[2]};
  const Vec3 e2{c[0] - a[0], c[1] - a[1], c[2] - a[2]};
  const Vec3 n{e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
  const double length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
  const double plane = n[0] * a[0] + n[1] * a[1] + n[2] * a[2];
  const double size = static_cast<double>(side);
  const auto pixel_range = [size](const double* s, bool upper) {
    const double extreme = upper ? std::max({s[0], s[1], s[2]}) : std::min({s[0], s[1], s[2]});
    const double at = (extreme + 1.0) * 0.5 * size - 0.5;
    return static_cast<std::size_t>(std::clamp(upper ? std::ceil(at) : std::floor(at), 0.0, size - 1.0));
  };
  const std::size_t x0 = std::max(pixel_range(sx, false), window[0]), x1 = std::min(pixel_range(sx, true), window[1]);
  const std::size_t y0 = std::max(pixel_range(sy, false), window[2]), y1 = std::min(pixel_range(sy, true), window[3]);
  for (std::size_t y = y0; y <= y1; ++y) {
    const double py = (static_cast<double>(y) + 0.5) * 2.0 / size - 1.0;
    for (std::size_t x = x0; x <= x1; ++x) {
      const double px = (static_cast<double>(x) + 0.5) * 2.0 / size - 1.0;
      const double l0 = ((sx[1] - px) * (sy[2] - py) - (sy[1] - py) * (sx[2] - px)) / area;
      const double l1 = ((sx[2] - px) * (sy[0] - py) - (sy[2] - py) * (sx[0] - px)) / area;
      const double l2 = ((sx[0] - px) * (sy[1] - py) - (sy[0] - py) * (sx[1] - px)) / area;
      if (l0 < -k_edge_slack || l1 < -k_edge_slack || l2 < -k_edge_slack) continue;
      const double along = n[0] * px + n[1] * py + n[2];
      if (!(std::abs(along) > k_parallel * length)) continue;
      const double t = plane / along;
      if (!(t > 0.0) || !std::isfinite(t)) continue;
      double& slot = depth[y * side + x];
      slot = std::min(slot, t);
    }
  }
}

// Constraint: a texel keeps the largest depth of itself and its eight neighbours, so one uncovered neighbour leaves it open; the border has no outside neighbour. A texel outside the mask holds minus infinity, so it never keeps a coarser texel open.
Pyramid build_pyramid(const Depth& depth, std::size_t side, const std::vector<std::uint8_t>* mask = nullptr) {
  Pyramid levels;
  Depth base(side * side, -k_inf);
  for (std::size_t y = 0; y < side; ++y) {
    for (std::size_t x = 0; x < side; ++x) {
      if (mask != nullptr && (*mask)[y * side + x] == 0) continue;
      double worst = -k_inf;
      for (std::size_t yy = y == 0 ? 0 : y - 1; yy <= std::min(y + 1, side - 1); ++yy) {
        for (std::size_t xx = x == 0 ? 0 : x - 1; xx <= std::min(x + 1, side - 1); ++xx) {
          worst = std::max(worst, depth[yy * side + xx]);
        }
      }
      base[y * side + x] = worst;
    }
  }
  levels.push_back(std::move(base));
  for (std::size_t size = side / 2; size >= 1; size /= 2) {
    const Depth& below = levels.back();
    Depth next(size * size);
    for (std::size_t y = 0; y < size; ++y) {
      for (std::size_t x = 0; x < size; ++x) {
        next[y * size + x] = std::max({below[(2 * y) * 2 * size + 2 * x], below[(2 * y) * 2 * size + 2 * x + 1],
                                       below[(2 * y + 1) * 2 * size + 2 * x], below[(2 * y + 1) * 2 * size + 2 * x + 1]});
      }
    }
    levels.push_back(std::move(next));
  }
  return levels;
}

struct Box {
  Vec3 lo;
  Vec3 hi;
  bool usable;
};

Vec3 corner(const Box& box, std::size_t index) {
  return {(index & 1u) != 0 ? box.hi[0] : box.lo[0], (index & 2u) != 0 ? box.hi[1] : box.lo[1], (index & 4u) != 0 ? box.hi[2] : box.lo[2]};
}

// Constraint: corner index bits are x, y, z, so each row is the four corners of one box side in a loop.
constexpr std::array<std::array<std::size_t, 4>, 6> k_sides{{{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}}};

bool inside(const Box& box, const Vec3& eye) {
  for (std::size_t a = 0; a < 3; ++a) {
    if (eye[a] < box.lo[a] || eye[a] > box.hi[a]) return false;
  }
  return true;
}

enum class Verdict { unseen, visible, hidden };

std::optional<double> nearest_in_texel(const std::vector<Polygon>& sides, std::size_t width, std::size_t level,
                                       std::size_t tx, std::size_t ty) {
  const double scale = 2.0 * static_cast<double>(std::size_t{1} << level) / static_cast<double>(width);
  const double u0 = static_cast<double>(tx) * scale - 1.0, u1 = u0 + scale;
  const double v0 = static_cast<double>(ty) * scale - 1.0, v1 = v0 + scale;
  const std::array<Plane, 4> bounds{{{1, 0, -u0, 0}, {-1, 0, u1, 0}, {0, 1, -v0, 0}, {0, -1, v1, 0}}};
  double nearest = k_inf;
  for (const Polygon& side : sides) {
    std::size_t cutting = 0;
    bool outside = false;
    for (const Plane& plane : bounds) {
      std::size_t in = 0;
      for (std::size_t i = 0; i < side.n; ++i) in += distance_to(plane, side.v[i]) >= 0.0 ? std::size_t{1} : std::size_t{0};
      outside = outside || in == 0;
      cutting += in == side.n ? std::size_t{0} : std::size_t{1};
    }
    if (outside) continue;
    if (cutting == 0) {
      for (std::size_t i = 0; i < side.n; ++i) nearest = std::min(nearest, side.v[i][2]);
      continue;
    }
    Polygon poly = side;
    for (const Plane& plane : bounds) {
      poly = clip(poly, plane);
      if (poly.n == 0) break;
    }
    for (std::size_t i = 0; i < poly.n; ++i) nearest = std::min(nearest, poly.v[i][2]);
  }
  if (nearest == k_inf) return std::nullopt;
  return nearest;
}

bool texel_hidden(const Pyramid& pyramid, const std::vector<Polygon>& sides, std::size_t level, std::size_t tx,
                  std::size_t ty) {
  const std::size_t width = std::size_t{1} << (pyramid.size() - 1);
  const auto nearest = nearest_in_texel(sides, width, level, tx, ty);
  if (!nearest) return true;
  const std::size_t size = width >> level;
  if (*nearest > pyramid[level][ty * size + tx] + k_hiz_depth_margin) return true;
  if (level == 0) return false;
  for (std::size_t dy = 0; dy < 2; ++dy) {
    for (std::size_t dx = 0; dx < 2; ++dx) {
      if (!texel_hidden(pyramid, sides, level - 1, 2 * tx + dx, 2 * ty + dy)) return false;
    }
  }
  return true;
}

std::vector<Polygon> clipped_sides(const Face& face, const Vec3& eye, const Box& box) {
  std::vector<Polygon> sides;
  for (const auto& side : k_sides) {
    Polygon poly;
    for (const std::size_t index : side) poly.v[poly.n++] = to_face(face, corner(box, index), eye);
    for (const Plane& plane : k_frustum) {
      poly = clip(poly, plane);
      if (poly.n == 0) break;
    }
    if (poly.n != 0) sides.push_back(poly);
  }
  return sides;
}

// Constraint: the box is clipped to the face frustum and tested from the one-texel top of the pyramid down, so each pixel compares only the part of the box that lies inside it.
Verdict judge(const Pyramid& pyramid, const Face& face, const Vec3& eye, const Box& box) {
  const std::vector<Polygon> sides = clipped_sides(face, eye, box);
  if (sides.empty()) return Verdict::unseen;
  return texel_hidden(pyramid, sides, pyramid.size() - 1, 0, 0) ? Verdict::hidden : Verdict::visible;
}

std::optional<Face> zoom_on(const Face& face, const Vec3& eye, const Box& box) {
  double lo_u = k_inf, hi_u = -k_inf, lo_v = k_inf, hi_v = -k_inf;
  for (const Polygon& poly : clipped_sides(face, eye, box)) {
    for (std::size_t i = 0; i < poly.n; ++i) {
      lo_u = std::min(lo_u, poly.v[i][0] / poly.v[i][2]);
      hi_u = std::max(hi_u, poly.v[i][0] / poly.v[i][2]);
      lo_v = std::min(lo_v, poly.v[i][1] / poly.v[i][2]);
      hi_v = std::max(hi_v, poly.v[i][1] / poly.v[i][2]);
    }
  }
  const double extent = std::max(hi_u - lo_u, hi_v - lo_v);
  if (!std::isfinite(extent) || extent * 0.5 * static_cast<double>(k_size) >= k_zoom_pixels) return std::nullopt;
  Face zoomed = face;
  zoomed.centre_u = face.centre_u + face.scale * (lo_u + hi_u) * 0.5;
  zoomed.centre_v = face.centre_v + face.scale * (lo_v + hi_v) * 0.5;
  zoomed.scale = face.scale * std::max(extent * k_zoom_pad, k_zoom_min_half);
  return zoomed;
}

// Constraint: a box with every corner outside one frustum plane cannot appear in the face, so no depth buffer is built for it.
bool may_appear(const Face& face, const Vec3& eye, const Box& box) {
  for (const Plane& plane : k_frustum) {
    bool all_out = true;
    for (std::size_t i = 0; i < 8 && all_out; ++i) all_out = distance_to(plane, to_face(face, corner(box, i), eye)) < 0.0;
    if (all_out) return false;
  }
  return true;
}

// Constraint: a triangle clipped by the near plane keeps at most four vertices, so a projected occluder is stored without the sixteen-vertex scratch polygon.
struct Projected {
  std::array<Vec3, 4> v{};
  std::size_t n{0};
  double nearest;
  double lo_u;
  double hi_u;
  double lo_v;
  double hi_v;
};

constexpr std::size_t k_bins = 16;
constexpr std::size_t k_bin_pixels = k_size / k_bins;
// Constraint: the base texels a box is judged on lie within one texel of its screen rect, the zoomed rect within two, and erosion reads one texel further.
constexpr std::size_t k_scope_pixels = 2;
// Constraint: a triangle nearer than this past the farthest box corner is kept, which covers the rasteriser's edge slack.
constexpr double k_far_slack = 1.0;

// Constraint: only texels near a box still to be judged on this face decide a verdict, so the base mask covers each such box's screen rect widened by k_scope_pixels and a triangle is drawn only when its bounds touch a bin next to the mask and some part of it is nearer than the farthest box corner plus the depth margin; leaving out a triangle can only deepen the depth buffer, so it never hides a box.
struct Scope {
  std::vector<std::uint8_t> mask = std::vector<std::uint8_t>(k_size * k_size, 0);
  std::array<std::uint32_t, (k_bins + 1) * (k_bins + 1)> bins{};
  double far{-k_inf};
  std::array<Plane, 4> rect{};
  Window window{};
  bool empty{true};
};

// Constraint: triangles are sorted along a Morton curve of their centres and grouped in runs of k_cluster, so a face skips a whole run whose box lies past the far limit or outside one frustum or scope plane, exactly where every triangle in it would be skipped.
constexpr std::size_t k_cluster = 32;

struct Cluster {
  Box box;
  std::size_t begin;
  std::size_t end;
};

std::vector<Cluster> cluster_triangles(std::vector<Triangle>& triangles) {
  Vec3 lo{k_inf, k_inf, k_inf}, hi{-k_inf, -k_inf, -k_inf};
  for (const Triangle& t : triangles) {
    for (const Vec3& p : t) {
      for (std::size_t a = 0; a < 3; ++a) {
        lo[a] = std::min(lo[a], p[a]);
        hi[a] = std::max(hi[a], p[a]);
      }
    }
  }
  std::vector<std::pair<std::uint32_t, std::size_t>> keys(triangles.size());
  for (std::size_t i = 0; i < triangles.size(); ++i) {
    std::uint32_t key = 0;
    for (std::size_t a = 0; a < 3; ++a) {
      const double centre = (triangles[i][0][a] + triangles[i][1][a] + triangles[i][2][a]) / 3.0;
      const double span = hi[a] - lo[a];
      const double unit = span > 0.0 ? std::clamp((centre - lo[a]) / span, 0.0, 1.0) : 0.0;
      const auto cell = static_cast<std::uint32_t>(unit * 1023.0);
      for (std::uint32_t bit = 0; bit < 10; ++bit) key |= ((cell >> bit) & 1u) << (3 * bit + a);
    }
    keys[i] = {key, i};
  }
  std::sort(keys.begin(), keys.end());
  std::vector<Triangle> sorted;
  sorted.reserve(triangles.size());
  for (const auto& entry : keys) sorted.push_back(triangles[entry.second]);
  triangles = std::move(sorted);
  std::vector<Cluster> clusters;
  for (std::size_t begin = 0; begin < triangles.size(); begin += k_cluster) {
    Cluster cluster{{{k_inf, k_inf, k_inf}, {-k_inf, -k_inf, -k_inf}, true}, begin, std::min(begin + k_cluster, triangles.size())};
    for (std::size_t t = cluster.begin; t < cluster.end; ++t) {
      for (const Vec3& p : triangles[t]) {
        for (std::size_t a = 0; a < 3; ++a) {
          cluster.box.lo[a] = std::min(cluster.box.lo[a], p[a]);
          cluster.box.hi[a] = std::max(cluster.box.hi[a], p[a]);
        }
      }
    }
    clusters.push_back(cluster);
  }
  return clusters;
}

bool cluster_skipped(const Cluster& cluster, const Face& face, const Vec3& eye, const Scope& scope) {
  std::array<Vec3, 8> corners{};
  bool beyond = true;
  for (std::size_t c = 0; c < 8; ++c) {
    corners[c] = to_face(face, corner(cluster.box, c), eye);
    beyond = beyond && corners[c][2] > scope.far;
  }
  if (beyond) return true;
  const auto outside = [&corners](const Plane& plane) {
    return std::all_of(corners.begin(), corners.end(), [&plane](const Vec3& p) { return distance_to(plane, p) < 0.0; });
  };
  return std::any_of(k_keep.begin(), k_keep.end(), outside) || std::any_of(scope.rect.begin(), scope.rect.end(), outside);
}

std::size_t pixel_of(double s) {
  return static_cast<std::size_t>(std::clamp(std::floor((s + 1.0) * 0.5 * static_cast<double>(k_size)), 0.0, static_cast<double>(k_size - 1)));
}

std::size_t bin_of(double s) { return pixel_of(s) / k_bin_pixels; }

bool touches_scope(const Scope& scope, double lo_u, double hi_u, double lo_v, double hi_v) {
  const std::size_t x0 = bin_of(lo_u), x1 = bin_of(hi_u) + 1, y0 = bin_of(lo_v), y1 = bin_of(hi_v) + 1;
  const auto at = [&scope](std::size_t x, std::size_t y) { return scope.bins[y * (k_bins + 1) + x]; };
  return at(x1, y1) + at(x0, y0) != at(x0, y1) + at(x1, y0);
}

Scope scope_of(const Face& face, const Vec3& eye, const std::vector<Box>& solids, const std::vector<std::size_t>& candidates);

std::optional<Projected> project_triangle(const Triangle& world, const Face& face, const Vec3& eye, const Scope& scope);

std::vector<Projected> project_face(const std::vector<Triangle>& triangles, const std::vector<Cluster>& clusters, const Face& face,
                                    const Vec3& eye, const Scope& scope) {
  std::vector<Projected> out;
  if (scope.empty) return out;
  for (const Cluster& cluster : clusters) {
    if (cluster_skipped(cluster, face, eye, scope)) continue;
    for (std::size_t t = cluster.begin; t < cluster.end; ++t) {
      if (auto projected = project_triangle(triangles[t], face, eye, scope)) out.push_back(*projected);
    }
  }
  return out;
}

std::optional<Projected> project_triangle(const Triangle& world, const Face& face, const Vec3& eye, const Scope& scope) {
  Polygon poly;
  for (const Vec3& p : world) poly.v[poly.n++] = to_face(face, p, eye);
  bool outside = false;
  for (const Plane& plane : k_keep) {
    outside = outside || (distance_to(plane, poly.v[0]) < 0.0 && distance_to(plane, poly.v[1]) < 0.0 && distance_to(plane, poly.v[2]) < 0.0);
  }
  if (outside) return std::nullopt;
  poly = clip(poly, k_frustum[0]);
  if (poly.n < 3) return std::nullopt;
  Projected projected{{}, poly.n, k_inf, k_inf, -k_inf, k_inf, -k_inf};
  for (std::size_t i = 0; i < poly.n; ++i) {
    projected.v[i] = poly.v[i];
    projected.nearest = std::min(projected.nearest, poly.v[i][2]);
    projected.lo_u = std::min(projected.lo_u, poly.v[i][0] / poly.v[i][2]);
    projected.hi_u = std::max(projected.hi_u, poly.v[i][0] / poly.v[i][2]);
    projected.lo_v = std::min(projected.lo_v, poly.v[i][1] / poly.v[i][2]);
    projected.hi_v = std::max(projected.hi_v, poly.v[i][1] / poly.v[i][2]);
  }
  if (projected.nearest > scope.far) return std::nullopt;
  if (!touches_scope(scope, projected.lo_u, projected.hi_u, projected.lo_v, projected.hi_v)) return std::nullopt;
  return projected;
}

bool overlaps(const Projected& item, double lo_u, double hi_u, double lo_v, double hi_v) {
  return !(item.hi_u < lo_u || item.lo_u > hi_u || item.hi_v < lo_v || item.lo_v > hi_v);
}

void raster_into(Depth& depth, const Projected& item, const Face& zoom, std::size_t side, const Window& window) {
  std::array<Vec3, 4> v = item.v;
  for (std::size_t i = 0; i < item.n; ++i) {
    Vec3& p = v[i];
    p = {(p[0] - zoom.centre_u * p[2]) / zoom.scale, (p[1] - zoom.centre_v * p[2]) / zoom.scale, p[2]};
  }
  for (std::size_t i = 2; i < item.n; ++i) raster(depth, side, window, v[0], v[i - 1], v[i]);
}

Depth render_face(const std::vector<Projected>& projected, const Face& zoom, std::size_t side, const Window& window, double far = k_inf) {
  Depth depth(side * side, k_inf);
  const double lo_u = zoom.centre_u - zoom.scale, hi_u = zoom.centre_u + zoom.scale;
  const double lo_v = zoom.centre_v - zoom.scale, hi_v = zoom.centre_v + zoom.scale;
  for (const Projected& item : projected) {
    if (item.nearest <= far && overlaps(item, lo_u, hi_u, lo_v, hi_v)) raster_into(depth, item, zoom, side, window);
  }
  return depth;
}

double far_limit(const Face& face, const Vec3& eye, const Box& box) {
  double far = -k_inf;
  for (std::size_t c = 0; c < 8; ++c) far = std::max(far, to_face(face, corner(box, c), eye)[2]);
  return far + k_hiz_depth_margin + k_far_slack;
}

Scope scope_of(const Face& face, const Vec3& eye, const std::vector<Box>& solids, const std::vector<std::size_t>& candidates) {
  Scope scope;
  std::array<std::int32_t, (k_size + 1) * (k_size + 1)> marks{};
  for (const std::size_t i : candidates) {
    scope.far = std::max(scope.far, far_limit(face, eye, solids[i]));
    double lo_u = k_inf, hi_u = -k_inf, lo_v = k_inf, hi_v = -k_inf;
    for (const Polygon& poly : clipped_sides(face, eye, solids[i])) {
      for (std::size_t v = 0; v < poly.n; ++v) {
        lo_u = std::min(lo_u, poly.v[v][0] / poly.v[v][2]);
        hi_u = std::max(hi_u, poly.v[v][0] / poly.v[v][2]);
        lo_v = std::min(lo_v, poly.v[v][1] / poly.v[v][2]);
        hi_v = std::max(hi_v, poly.v[v][1] / poly.v[v][2]);
      }
    }
    if (!(lo_u <= hi_u) || !(lo_v <= hi_v)) continue;
    const std::size_t x0 = pixel_of(lo_u) - std::min(pixel_of(lo_u), k_scope_pixels);
    const std::size_t y0 = pixel_of(lo_v) - std::min(pixel_of(lo_v), k_scope_pixels);
    const std::size_t x1 = std::min(pixel_of(hi_u) + k_scope_pixels, k_size - 1) + 1;
    const std::size_t y1 = std::min(pixel_of(hi_v) + k_scope_pixels, k_size - 1) + 1;
    ++marks[y0 * (k_size + 1) + x0];
    --marks[y0 * (k_size + 1) + x1];
    --marks[y1 * (k_size + 1) + x0];
    ++marks[y1 * (k_size + 1) + x1];
  }
  std::array<std::uint8_t, k_bins * k_bins> wanted{};
  std::vector<std::int32_t> row(k_size + 1, 0);
  for (std::size_t y = 0; y < k_size; ++y) {
    std::int32_t run = 0;
    for (std::size_t x = 0; x < k_size; ++x) {
      row[x] += marks[y * (k_size + 1) + x];
      run += row[x];
      if (run <= 0) continue;
      scope.mask[y * k_size + x] = 1;
      const std::size_t bx = x / k_bin_pixels, by = y / k_bin_pixels;
      for (std::size_t ny = by == 0 ? 0 : by - 1; ny <= std::min(by + 1, k_bins - 1); ++ny) {
        for (std::size_t nx = bx == 0 ? 0 : bx - 1; nx <= std::min(bx + 1, k_bins - 1); ++nx) wanted[ny * k_bins + nx] = 1;
      }
    }
  }
  std::size_t bx0 = k_bins, bx1 = 0, by0 = k_bins, by1 = 0;
  for (std::size_t y = 0; y < k_bins; ++y) {
    for (std::size_t x = 0; x < k_bins; ++x) {
      if (wanted[y * k_bins + x] != 0) {
        bx0 = std::min(bx0, x);
        bx1 = std::max(bx1, x);
        by0 = std::min(by0, y);
        by1 = std::max(by1, y);
      }
      scope.bins[(y + 1) * (k_bins + 1) + x + 1] = wanted[y * k_bins + x] + scope.bins[y * (k_bins + 1) + x + 1] +
                                                   scope.bins[(y + 1) * (k_bins + 1) + x] - scope.bins[y * (k_bins + 1) + x];
    }
  }
  scope.empty = bx0 > bx1;
  scope.window = {bx0 * k_bin_pixels, (bx1 + 1) * k_bin_pixels - 1, by0 * k_bin_pixels, (by1 + 1) * k_bin_pixels - 1};
  const double step = 2.0 / static_cast<double>(k_bins);
  const auto edge = [step](std::size_t bin, bool upper) {
    const double at = static_cast<double>(upper ? bin + 1 : bin) * step - 1.0;
    if (!upper && bin == 0) return at - k_keep_margin;
    if (upper && bin + 1 == k_bins) return at + k_keep_margin;
    return at;
  };
  const double u0 = edge(bx0, false), u1 = edge(bx1, true), v0 = edge(by0, false), v1 = edge(by1, true);
  scope.rect = {{{1, 0, -u0, 0}, {-1, 0, u1, 0}, {0, 1, -v0, 0}, {0, -1, v1, 0}}};
  return scope;
}

}  // namespace

std::vector<std::array<float, 3>> uvd_hiz_sample_points(const std::array<float, 6>& volume) {
  std::vector<std::array<float, 3>> points;
  std::array<std::size_t, 3> count{};
  for (std::size_t a = 0; a < 3; ++a) {
    if (!std::isfinite(volume[a]) || !std::isfinite(volume[3 + a]) || volume[a] > volume[3 + a]) return points;
    const double length = static_cast<double>(volume[3 + a]) - static_cast<double>(volume[a]);
    const double wanted = std::ceil(length / static_cast<double>(k_hiz_view_step)) + 1.0;
    count[a] = length > 0.0 ? static_cast<std::size_t>(std::clamp(wanted, 2.0, static_cast<double>(k_hiz_max_eyes_per_axis[a]))) : 1;
  }
  const auto at = [&](std::size_t a, std::size_t i) {
    const double lo = volume[a];
    const double hi = volume[3 + a];
    if (count[a] == 1) return static_cast<float>((lo + hi) * 0.5);
    return static_cast<float>(lo + (hi - lo) * static_cast<double>(i) / static_cast<double>(count[a] - 1));
  };
  for (std::size_t iz = 0; iz < count[2]; ++iz) {
    for (std::size_t iy = 0; iy < count[1]; ++iy) {
      for (std::size_t ix = 0; ix < count[0]; ++ix) points.push_back({at(0, ix), at(1, iy), at(2, iz)});
    }
  }
  return points;
}

std::vector<std::uint8_t> uvd_hiz_hidden(std::span<const std::array<float, 9>> occluders, std::span<const std::array<float, 6>> boxes,
                                         std::span<const std::array<float, 3>> eyes) {
  std::vector<std::uint8_t> hidden(boxes.size(), 1);
  std::vector<Triangle> triangles;
  triangles.reserve(occluders.size());
  for (const auto& t : occluders) {
    const Triangle tri{{{t[0], t[1], t[2]}, {t[3], t[4], t[5]}, {t[6], t[7], t[8]}}};
    if (finite3(tri[0]) && finite3(tri[1]) && finite3(tri[2])) triangles.push_back(tri);
  }
  std::vector<Vec3> views;
  for (const auto& e : eyes) {
    const Vec3 eye{e[0], e[1], e[2]};
    if (finite3(eye)) views.push_back(eye);
  }
  if (triangles.empty() || views.empty()) {
    std::fill(hidden.begin(), hidden.end(), std::uint8_t{0});
    return hidden;
  }
  const std::vector<Cluster> clusters = cluster_triangles(triangles);
  std::vector<Box> solids(boxes.size());
  std::size_t remaining = 0;
  for (std::size_t i = 0; i < boxes.size(); ++i) {
    const auto& b = boxes[i];
    solids[i] = {{b[0], b[1], b[2]}, {b[3], b[4], b[5]}, false};
    solids[i].usable = finite3(solids[i].lo) && finite3(solids[i].hi) && b[0] <= b[3] && b[1] <= b[4] && b[2] <= b[5];
    hidden[i] = solids[i].usable ? 1 : 0;
    remaining += hidden[i];
  }
  std::vector<std::uint8_t> seen(boxes.size());
  std::vector<std::uint8_t> judged(boxes.size());
  std::vector<std::size_t> candidates;
  for (const Vec3& eye : views) {
    if (remaining == 0) break;
    std::fill(seen.begin(), seen.end(), std::uint8_t{0});
    std::fill(judged.begin(), judged.end(), std::uint8_t{0});
    for (std::size_t i = 0; i < solids.size(); ++i) {
      if (hidden[i] != 0 && inside(solids[i], eye)) seen[i] = 1;
    }
    for (std::size_t f = 0; f < 6; ++f) {
      const Face face = face_of(f);
      candidates.clear();
      for (std::size_t i = 0; i < solids.size(); ++i) {
        if (hidden[i] != 0 && seen[i] == 0 && may_appear(face, eye, solids[i])) candidates.push_back(i);
      }
      if (candidates.empty()) continue;
      const Scope scope = scope_of(face, eye, solids, candidates);
      const std::vector<Projected> projected = project_face(triangles, clusters, face, eye, scope);
      const Pyramid pyramid = build_pyramid(render_face(projected, face, k_size, scope.window), k_size, &scope.mask);
      for (const std::size_t i : candidates) {
        Verdict verdict = judge(pyramid, face, eye, solids[i]);
        if (verdict == Verdict::visible) {
          if (const auto zoomed = zoom_on(face, eye, solids[i])) {
            const Pyramid close = build_pyramid(render_face(projected, *zoomed, k_zoom_size, k_zoom_window, far_limit(face, eye, solids[i])), k_zoom_size);
            verdict = judge(close, *zoomed, eye, solids[i]);
          }
        }
        if (verdict == Verdict::visible) seen[i] = 1;
        if (verdict != Verdict::unseen) judged[i] = 1;
      }
    }
    for (std::size_t i = 0; i < solids.size(); ++i) {
      if (hidden[i] != 0 && (seen[i] != 0 || judged[i] == 0)) {
        hidden[i] = 0;
        --remaining;
      }
    }
  }
  return hidden;
}

}  // namespace fo4::previs
