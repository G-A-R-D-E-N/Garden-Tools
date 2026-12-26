#include "fo4/vehicle_mesh/cut.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "geometry.hpp"

namespace fo4::vehicle_mesh {
namespace {

using detail::Corners;
using detail::V3;

constexpr double k_on_plane = k_weld_units;
constexpr double k_rearward = 1.0e-3;
constexpr std::uint32_t k_max_wheel_sides = 256;

struct Half {
  V3 n{};
  double d{0.0};

  double side(const V3& p) const { return detail::dot(n, p) - d; }
};

using Halves = std::vector<Half>;
using Polygon = std::vector<std::uint32_t>;

bool behind(const V3& p, const Halves& halves) {
  return std::ranges::all_of(halves, [&](const Half& half) { return half.side(p) <= k_on_plane; });
}

Halves halves_of(const SliceRegion& slice) {
  if (slice.planes.empty()) throw std::invalid_argument("a slice needs at least one plane");
  Halves out;
  for (const auto& plane : slice.planes) {
    const V3 normal = detail::wide(plane.normal);
    const double size = detail::length(normal);
    if (!(size > 0.0) || !std::isfinite(size) || !std::isfinite(plane.offset)) {
      throw std::invalid_argument("a slice plane needs a finite, non-zero normal and a finite offset");
    }
    out.push_back({detail::scaled(normal, 1.0 / size), plane.offset / size});
  }
  return out;
}

// The prism circumscribes the cylinder, so the whole tyre is inside it.
Halves prism_of(const WheelRegion& wheel, std::uint32_t sides) {
  const V3 centre = detail::wide(wheel.centre);
  Halves out;
  for (std::uint32_t k = 0; k < sides; ++k) {
    const double angle = 2.0 * std::numbers::pi * k / sides;
    const V3 n{0.0, std::cos(angle), std::sin(angle)};
    out.push_back({n, detail::dot(n, centre) + wheel.radius});
  }
  out.push_back({{1.0, 0.0, 0.0}, centre[0] + wheel.width / 2.0});
  out.push_back({{-1.0, 0.0, 0.0}, -centre[0] + wheel.width / 2.0});
  return out;
}

void require_positive(float value, const char* what) {
  if (!(value > 0.0f) || !std::isfinite(value)) throw std::invalid_argument(std::string(what) + " must be above zero");
}

void require_plan(const CutPlan& plan) {
  if (plan.wheel_sides < 3 || plan.wheel_sides > k_max_wheel_sides) {
    throw std::invalid_argument("wheel_sides must be from 3 to 256");
  }
  for (const auto& part : plan.parts) {
    if (const auto* wheel = std::get_if<WheelRegion>(&part.region)) {
      require_positive(wheel->radius, "a wheel radius");
      require_positive(wheel->width, "a wheel width");
    } else if (const auto* ball = std::get_if<BallRegion>(&part.region)) {
      require_positive(ball->radius, "a ball radius");
    } else if (const auto* lamp = std::get_if<LampRegion>(&part.region)) {
      require_positive(lamp->radius, "a lamp radius");
    }
  }
}

// Appends the vertices a split makes and shares them between triangles that share the edge.
class Splitter {
public:
  explicit Splitter(Surface& surface) : surface_(surface) {}

  struct Cut {
    Polygon inside;
    std::vector<Polygon> outside;
  };

  // Invariant: empty when the triangle is wholly inside the convex region or has nothing strictly inside it.
  std::optional<Cut> clip(const std::array<std::uint32_t, 3>& triangle, const Halves& halves) {
    Cut cut;
    cut.inside.assign(triangle.begin(), triangle.end());
    for (std::size_t h = 0; h < halves.size(); ++h) {
      double low = std::numeric_limits<double>::infinity();
      double high = -low;
      for (const auto v : cut.inside) {
        const double side = halves[h].side(detail::vertex_at(surface_, v));
        low = std::min(low, side);
        high = std::max(high, side);
      }
      if (high <= k_on_plane) continue;
      if (low >= -k_on_plane) return std::nullopt;
      Polygon in;
      Polygon out;
      for (std::size_t i = 0; i < cut.inside.size(); ++i) {
        const auto a = cut.inside[i];
        const auto b = cut.inside[(i + 1) % cut.inside.size()];
        const double from = halves[h].side(detail::vertex_at(surface_, a));
        const double to = halves[h].side(detail::vertex_at(surface_, b));
        if (from <= k_on_plane) in.push_back(a);
        if (from >= -k_on_plane) out.push_back(a);
        if ((from < -k_on_plane && to > k_on_plane) || (from > k_on_plane && to < -k_on_plane)) {
          const auto crossing = vertex_on(a, b, halves[h], h);
          in.push_back(crossing);
          out.push_back(crossing);
        }
      }
      cut.inside = std::move(in);
      cut.outside.push_back(std::move(out));
    }
    if (cut.outside.empty()) return std::nullopt;
    return cut;
  }

private:
  // Invariant: the ends are ordered by position, so both sides of a seam get the same point.
  std::uint32_t vertex_on(std::uint32_t a, std::uint32_t b, const Half& half, std::size_t plane) {
    if (detail::vertex_at(surface_, b) < detail::vertex_at(surface_, a)) std::swap(a, b);
    const auto [found, fresh] = made_.try_emplace({a, b, plane}, 0U);
    if (!fresh) return found->second;
    const double from = half.side(detail::vertex_at(surface_, a));
    const double to = half.side(detail::vertex_at(surface_, b));
    const float t = static_cast<float>(from / (from - to));
    found->second = static_cast<std::uint32_t>(surface_.positions.size() / 3);
    const std::size_t count = found->second;
    blend(surface_.normals, count, a, b, t, true);
    blend(surface_.tangents, count, a, b, t, true);
    blend(surface_.bitangents, count, a, b, t, true);
    blend(surface_.uvs, count, a, b, t, false);
    blend(surface_.uvs2, count, a, b, t, false);
    blend(surface_.colors, count, a, b, t, false);
    blend(surface_.positions, count, a, b, t, false);
    return found->second;
  }

  static void blend(std::vector<float>& values, std::size_t count, std::uint32_t a, std::uint32_t b, float t,
                    bool normalise) {
    if (values.empty()) return;
    const std::size_t width = values.size() / count;
    std::vector<float> made(width);
    for (std::size_t i = 0; i < width; ++i) {
      const float from = values[a * width + i];
      made[i] = from + (values[b * width + i] - from) * t;
    }
    if (normalise) {
      float size = 0.0f;
      for (const float value : made) size += value * value;
      size = std::sqrt(size);
      if (size > 0.0f) {
        for (float& value : made) value /= size;
      }
    }
    values.insert(values.end(), made.begin(), made.end());
  }

  Surface& surface_;
  std::map<std::tuple<std::uint32_t, std::uint32_t, std::size_t>, std::uint32_t> made_;
};

void fan(const Polygon& polygon, std::vector<std::uint32_t>& out) {
  for (std::size_t i = 2; i < polygon.size(); ++i) out.insert(out.end(), {polygon[0], polygon[i - 1], polygon[i]});
}

// Invariant: with limits, a triangle is split only when a piece behind the planes lands inside one.
void split_surface(Surface& surface, std::vector<std::uint32_t>& source, const Halves& halves,
                   std::span<const Box> limits) {
  Splitter splitter(surface);
  std::vector<std::uint32_t> triangles;
  std::vector<std::uint32_t> from;
  const std::vector<std::uint32_t> old = std::move(surface.triangles);
  for (std::size_t t = 0; t + 2 < old.size(); t += 3) {
    const std::array<std::uint32_t, 3> triangle{old[t], old[t + 1], old[t + 2]};
    auto cut = splitter.clip(triangle, halves);
    std::vector<std::uint32_t> inside;
    if (cut) fan(cut->inside, inside);
    bool wanted = cut && limits.empty();
    for (std::size_t i = 0; !wanted && i + 2 < inside.size(); i += 3) {
      const Corners corners{detail::vertex_at(surface, inside[i]), detail::vertex_at(surface, inside[i + 1]),
                            detail::vertex_at(surface, inside[i + 2])};
      wanted = detail::inside_any(detail::centroid(corners), limits, k_on_plane);
    }
    const std::size_t before = triangles.size();
    if (wanted) {
      triangles.insert(triangles.end(), inside.begin(), inside.end());
      for (const auto& polygon : cut->outside) fan(polygon, triangles);
    } else {
      triangles.insert(triangles.end(), triangle.begin(), triangle.end());
    }
    from.insert(from.end(), (triangles.size() - before) / 3, source[t / 3]);
  }
  surface.triangles = std::move(triangles);
  source = std::move(from);
}

void drop_unused_vertices(Surface& surface) {
  const std::size_t count = surface.positions.size() / 3;
  constexpr auto k_unused = std::numeric_limits<std::uint32_t>::max();
  std::vector<std::uint32_t> moved(count, k_unused);
  std::vector<std::uint32_t> kept;
  for (auto& index : surface.triangles) {
    if (moved[index] == k_unused) {
      moved[index] = static_cast<std::uint32_t>(kept.size());
      kept.push_back(index);
    }
    index = moved[index];
  }
  for (auto* values : {&surface.positions, &surface.normals, &surface.uvs, &surface.uvs2, &surface.tangents,
                       &surface.bitangents, &surface.colors}) {
    if (values->empty()) continue;
    const std::size_t width = values->size() / count;
    std::vector<float> packed;
    packed.reserve(kept.size() * width);
    for (const auto index : kept) {
      const auto first = values->begin() + static_cast<std::ptrdiff_t>(index * width);
      packed.insert(packed.end(), first, first + static_cast<std::ptrdiff_t>(width));
    }
    *values = std::move(packed);
  }
}

// Invariant: keeps the triangles whose keep byte is set; source runs across all surfaces.
void keep_triangles(Mesh& mesh, std::vector<std::uint32_t>& source, const std::vector<std::uint8_t>& keep) {
  std::size_t at = 0;
  std::vector<std::uint32_t> from;
  for (auto& surface : mesh.surfaces) {
    std::vector<std::uint32_t> triangles;
    for (std::size_t t = 0; t + 2 < surface.triangles.size(); t += 3, ++at) {
      if (keep[at] == 0) continue;
      triangles.insert(triangles.end(), {surface.triangles[t], surface.triangles[t + 1], surface.triangles[t + 2]});
      from.push_back(source[at]);
    }
    surface.triangles = std::move(triangles);
    drop_unused_vertices(surface);
  }
  source = std::move(from);
}

void delete_pieces(Mesh& mesh, std::vector<std::uint32_t>& source, const std::vector<Box>& boxes) {
  if (boxes.empty()) return;
  std::vector<std::uint8_t> keep(triangle_count(mesh), 1);
  for (const auto t : pieces_in_boxes(mesh, boxes)) keep[t] = 0;
  keep_triangles(mesh, source, keep);
}

void split_for_parts(Mesh& mesh, std::vector<std::uint32_t>& source, const CutPlan& plan) {
  std::vector<std::vector<std::uint32_t>> per_surface;
  std::size_t at = 0;
  for (const auto& surface : mesh.surfaces) {
    const auto first = source.begin() + static_cast<std::ptrdiff_t>(at);
    at += surface.triangles.size() / 3;
    per_surface.emplace_back(first, source.begin() + static_cast<std::ptrdiff_t>(at));
  }
  for (const auto& part : plan.parts) {
    const auto* slice = std::get_if<SliceRegion>(&part.region);
    const auto* wheel = std::get_if<WheelRegion>(&part.region);
    if (!slice && !(wheel && wheel->fused)) continue;
    const Halves halves = slice ? halves_of(*slice) : prism_of(*wheel, plan.wheel_sides);
    const std::span<const Box> limits = slice ? std::span<const Box>(slice->limits) : std::span<const Box>();
    for (std::size_t s = 0; s < mesh.surfaces.size(); ++s) {
      split_surface(mesh.surfaces[s], per_surface[s], halves, limits);
    }
  }
  source.clear();
  for (std::size_t s = 0; s < mesh.surfaces.size(); ++s) {
    drop_unused_vertices(mesh.surfaces[s]);
    source.insert(source.end(), per_surface[s].begin(), per_surface[s].end());
  }
}

double distance_to(const V3& p, const Corners& c) {
  using detail::dot;
  using detail::sub;
  const V3 ab = sub(c[1], c[0]);
  const V3 ac = sub(c[2], c[0]);
  const V3 ap = sub(p, c[0]);
  const double d1 = dot(ab, ap), d2 = dot(ac, ap);
  if (d1 <= 0.0 && d2 <= 0.0) return detail::length(ap);
  const V3 bp = sub(p, c[1]);
  const double d3 = dot(ab, bp), d4 = dot(ac, bp);
  if (d3 >= 0.0 && d4 <= d3) return detail::length(bp);
  const V3 cp = sub(p, c[2]);
  const double d5 = dot(ab, cp), d6 = dot(ac, cp);
  if (d6 >= 0.0 && d5 <= d6) return detail::length(cp);
  const auto from = [&](const V3& point) { return detail::length(sub(p, point)); };
  const double vc = d1 * d4 - d3 * d2;
  if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) return from(detail::add(c[0], detail::scaled(ab, d1 / (d1 - d3))));
  const double vb = d5 * d2 - d1 * d6;
  if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) return from(detail::add(c[0], detail::scaled(ac, d2 / (d2 - d6))));
  const double va = d3 * d6 - d5 * d4;
  if (va <= 0.0 && d4 - d3 >= 0.0 && d5 - d6 >= 0.0) {
    return from(detail::add(c[1], detail::scaled(sub(c[2], c[1]), (d4 - d3) / ((d4 - d3) + (d5 - d6)))));
  }
  const double whole = va + vb + vc;
  if (!(whole > 0.0)) return from(c[0]);
  return from(detail::add(c[0], detail::add(detail::scaled(ab, vb / whole), detail::scaled(ac, vc / whole))));
}

// Invariant: the stored vertex normals when the surface has them, else the winding.
std::vector<V3> facing_of(const Mesh& mesh) {
  std::vector<V3> out;
  for (const auto& surface : mesh.surfaces) {
    for (std::size_t t = 0; t + 2 < surface.triangles.size(); t += 3) {
      V3 normal{};
      if (surface.normals.empty()) {
        const V3 a = detail::vertex_at(surface, surface.triangles[t]);
        normal = detail::cross(detail::sub(detail::vertex_at(surface, surface.triangles[t + 1]), a),
                               detail::sub(detail::vertex_at(surface, surface.triangles[t + 2]), a));
      } else {
        for (std::size_t i = 0; i < 3; ++i) {
          const std::size_t v = std::size_t{surface.triangles[t + i]} * 3;
          normal = detail::add(normal, {surface.normals[v], surface.normals[v + 1], surface.normals[v + 2]});
        }
      }
      out.push_back(detail::unit(normal));
    }
  }
  return out;
}

class Claims {
public:
  Claims(const Mesh& input, const Mesh& kept, const std::vector<std::uint32_t>& kept_source, CutResult& result)
      : kept_source_(kept_source), result_(result), corners_(detail::corners_of(result.mesh)),
        split_(corners_), kept_(detail::corners_of(kept)) {
    result_.owner.assign(corners_.size(), k_body);
    if (triangle_count(input) != kept_source.size()) input_.emplace(detail::corners_of(input));
  }

  void picked(std::size_t part, const Region& region) {
    if (const auto* paint = std::get_if<PaintRegion>(&region)) {
      painted(part, *paint);
    } else if (const auto* lamp = std::get_if<LampRegion>(&region)) {
      lamps(part, *lamp);
    } else if (const auto* glass = std::get_if<RearGlassRegion>(&region)) {
      rear_glass(part, *glass);
    }
  }

  void where(std::size_t part, const Halves& halves, std::span<const Box> limits) {
    for (std::size_t t = 0; t < corners_.size(); ++t) {
      const V3 middle = detail::centroid(corners_[t]);
      if (behind(middle, halves) && (limits.empty() || detail::inside_any(middle, limits, k_on_plane))) claim(t, part);
    }
  }

  void loose(const std::vector<CutPart>& parts) {
    std::vector<std::uint8_t> free(corners_.size(), 0);
    for (std::size_t t = 0; t < free.size(); ++t) free[t] = result_.owner[t] == k_body;
    const Pieces pieces = connected_pieces(result_.mesh, free);
    std::vector<detail::PointSet> points(pieces.count);
    for (std::size_t t = 0; t < corners_.size(); ++t) {
      if (pieces.of_triangle[t] == k_no_piece) continue;
      for (const auto& corner : corners_[t]) points[pieces.of_triangle[t]].add(corner);
    }
    std::vector<std::int32_t> taker(pieces.count, k_body);
    for (std::size_t piece = 0; piece < points.size(); ++piece) {
      for (std::size_t part = 0; part < parts.size(); ++part) {
        if (!holds(parts[part].region, points[piece].points())) continue;
        taker[piece] = static_cast<std::int32_t>(part);
        break;
      }
    }
    for (std::size_t t = 0; t < corners_.size(); ++t) {
      if (pieces.of_triangle[t] != k_no_piece) result_.owner[t] = taker[pieces.of_triangle[t]];
    }
  }

private:
  void claim(std::size_t triangle, std::size_t part) {
    if (result_.owner[triangle] == k_body) result_.owner[triangle] = static_cast<std::int32_t>(part);
  }

  // Invariant: a middle painted before a split claims every piece of its triangle; one on a deleted triangle claims nothing.
  void painted(std::size_t part, const PaintRegion& paint) {
    std::set<std::uint32_t> sources;
    for (const auto& middle : paint.middles) {
      const auto exact = split_.at(middle);
      if (!exact.empty()) {
        for (const auto t : exact) claim(t, part);
        continue;
      }
      const auto whole = kept_.at(middle);
      for (const auto t : whole) sources.insert(kept_source_[t]);
      if (!whole.empty() || (input_ && !input_->at(middle).empty())) continue;
      ++result_.parts[part].unmatched;
      if (!split_.empty()) claim(split_.nearest(detail::wide(middle)), part);
    }
    for (std::size_t t = 0; !sources.empty() && t < corners_.size(); ++t) {
      if (sources.contains(result_.source[t])) claim(t, part);
    }
  }

  void lamps(std::size_t part, const LampRegion& lamp) {
    for (const auto& at : lamp.at) {
      const V3 point = detail::wide(at);
      std::size_t nearest = corners_.size();
      double best = std::numeric_limits<double>::infinity();
      for (std::size_t t = 0; t < corners_.size(); ++t) {
        const double distance = distance_to(point, corners_[t]);
        if (distance < best) {
          best = distance;
          nearest = t;
        }
      }
      if (nearest == corners_.size()) continue;
      std::size_t first = 0;
      std::size_t last = 0;
      for (const auto& surface : result_.mesh.surfaces) {
        last = first + surface.triangles.size() / 3;
        if (nearest < last) break;
        first = last;
      }
      claim(nearest, part);
      for (std::size_t t = first; t < last; ++t) {
        if (detail::length(detail::sub(detail::centroid(corners_[t]), point)) <= lamp.radius) claim(t, part);
      }
    }
  }

  void rear_glass(std::size_t part, const RearGlassRegion& glass) {
    const auto facing = facing_of(result_.mesh);
    for (std::size_t t = 0; t < corners_.size(); ++t) {
      if (facing[t][1] < -k_rearward && detail::inside_any(detail::centroid(corners_[t]), glass.boxes, k_on_plane)) {
        claim(t, part);
      }
    }
  }

  // Invariant: a piece fits a wheel when its own fitted cylinder lies inside the wheel's, so a fit always holds its pieces.
  static bool holds(const Region& region, const std::vector<Vec3>& points) {
    if (const auto* wheel = std::get_if<WheelRegion>(&region)) {
      if (wheel->fused) return false;
      const Box box = bounds_of(points);
      const double radius = std::max(box[3] - box[2], box[5] - box[4]) / 2.0;
      const double off = std::hypot((box[2] + box[3]) / 2.0 - wheel->centre[1], (box[4] + box[5]) / 2.0 - wheel->centre[2]);
      return off + radius <= wheel->radius + k_on_plane && box[0] >= wheel->centre[0] - wheel->width / 2.0 - k_on_plane &&
             box[1] <= wheel->centre[0] + wheel->width / 2.0 + k_on_plane;
    }
    if (const auto* boxes = std::get_if<BoxRegion>(&region)) {
      return std::ranges::any_of(boxes->boxes, [&](const Box& box) {
        return std::ranges::all_of(points,
                                   [&](const Vec3& p) { return detail::inside_box(detail::wide(p), box, k_on_plane); });
      });
    }
    if (const auto* ball = std::get_if<BallRegion>(&region)) {
      return std::ranges::all_of(points, [&](const Vec3& p) {
        return detail::length(detail::sub(detail::wide(p), detail::wide(ball->centre))) <= ball->radius + k_on_plane;
      });
    }
    return false;
  }

  const std::vector<std::uint32_t>& kept_source_;
  CutResult& result_;
  std::vector<Corners> corners_;
  detail::MiddleIndex split_;
  detail::MiddleIndex kept_;
  std::optional<detail::MiddleIndex> input_;
};

void summarise(CutResult& result, const CutPlan& plan) {
  const auto corners = detail::corners_of(result.mesh);
  std::vector<detail::PointSet> points(plan.parts.size());
  for (std::size_t t = 0; t < corners.size(); ++t) {
    if (result.owner[t] == k_body) continue;
    const auto part = static_cast<std::size_t>(result.owner[t]);
    ++result.parts[part].triangles;
    for (const auto& corner : corners[t]) points[part].add(corner);
  }
  for (std::size_t i = 0; i < plan.parts.size(); ++i) {
    PartTake& take = result.parts[i];
    if (!points[i].points().empty()) take.bounds = bounds_of(points[i].points());
    const auto* wheel = std::get_if<WheelRegion>(&plan.parts[i].region);
    if (plan.parts[i].pivot) {
      take.pivot = plan.parts[i].pivot;
    } else if (plan.parts[i].fitted) {
      take.pivot = plan.parts[i].fitted;
    } else if (wheel) {
      take.pivot = wheel->centre;
    } else if (take.bounds) {
      const Box& box = *take.bounds;
      take.pivot = Vec3{(box[0] + box[1]) / 2.0f, (box[2] + box[3]) / 2.0f, (box[4] + box[5]) / 2.0f};
    }
  }
}

}  // namespace

CutResult cut_mesh(const Mesh& input, const CutPlan& plan) {
  require_valid(input);
  require_plan(plan);
  Mesh kept = input;
  std::vector<std::uint32_t> kept_source(triangle_count(input));
  for (std::size_t t = 0; t < kept_source.size(); ++t) kept_source[t] = static_cast<std::uint32_t>(t);
  delete_pieces(kept, kept_source, plan.deleted);

  CutResult result;
  result.mesh = kept;
  result.source = kept_source;
  result.parts.resize(plan.parts.size());
  split_for_parts(result.mesh, result.source, plan);

  Claims claims(input, kept, kept_source, result);
  for (std::size_t i = 0; i < plan.parts.size(); ++i) claims.picked(i, plan.parts[i].region);
  for (std::size_t i = 0; i < plan.parts.size(); ++i) {
    if (const auto* slice = std::get_if<SliceRegion>(&plan.parts[i].region)) {
      claims.where(i, halves_of(*slice), slice->limits);
    }
  }
  for (std::size_t i = 0; i < plan.parts.size(); ++i) {
    const auto* wheel = std::get_if<WheelRegion>(&plan.parts[i].region);
    if (wheel && wheel->fused) claims.where(i, prism_of(*wheel, plan.wheel_sides), {});
  }
  claims.loose(plan.parts);
  summarise(result, plan);
  return result;
}

Mesh part_mesh(const CutResult& result, std::int32_t owner) {
  if (result.owner.size() != triangle_count(result.mesh)) {
    throw std::invalid_argument("the cut result does not have one owner per triangle");
  }
  Mesh mesh = result.mesh;
  std::vector<std::uint32_t> source = result.source;
  std::vector<std::uint8_t> keep(result.owner.size(), 0);
  for (std::size_t t = 0; t < keep.size(); ++t) keep[t] = result.owner[t] == owner;
  keep_triangles(mesh, source, keep);
  return mesh;
}

}  // namespace fo4::vehicle_mesh
