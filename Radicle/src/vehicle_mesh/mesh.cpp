#include "fo4/vehicle_mesh/mesh.hpp"

#include <cmath>
#include <numeric>
#include <set>
#include <stdexcept>

#include "geometry.hpp"

namespace fo4::vehicle_mesh {
namespace {

using detail::V3;

std::vector<float> turned(const std::vector<float>& values, const nif::Transform& xf) {
  std::vector<float> out(values.size());
  for (std::size_t v = 0; v + 2 < values.size(); v += 3) {
    for (std::size_t i = 0; i < 3; ++i) {
      out[v + i] = xf.r[3 * i] * values[v] + xf.r[3 * i + 1] * values[v + 1] + xf.r[3 * i + 2] * values[v + 2];
    }
  }
  return out;
}

struct Union {
  std::vector<std::uint32_t> parent;

  std::uint32_t make() {
    parent.push_back(static_cast<std::uint32_t>(parent.size()));
    return parent.back();
  }
  std::uint32_t find(std::uint32_t node) {
    while (parent[node] != node) {
      parent[node] = parent[parent[node]];
      node = parent[node];
    }
    return node;
  }
  void join(std::uint32_t a, std::uint32_t b) { parent[find(a)] = find(b); }
};

std::vector<std::vector<Vec3>> piece_points(const std::vector<detail::Corners>& corners, const Pieces& pieces) {
  std::vector<detail::PointSet> sets(pieces.count);
  for (std::size_t t = 0; t < corners.size(); ++t) {
    if (pieces.of_triangle[t] == k_no_piece) continue;
    for (const auto& corner : corners[t]) sets[pieces.of_triangle[t]].add(corner);
  }
  std::vector<std::vector<Vec3>> out;
  out.reserve(sets.size());
  for (const auto& set : sets) out.push_back(set.points());
  return out;
}

}  // namespace

Mesh bake_mesh(const nif::NifFile& nif, std::vector<std::string>& warnings) {
  Mesh mesh;
  for (auto& shape : nif::read_shapes(nif)) {
    if (shape.hidden) {
      warnings.push_back("hidden shape " + shape.name + " was left out");
      continue;
    }
    if (shape.verts.empty() || shape.tris.empty()) {
      warnings.push_back("shape " + shape.name + " has no triangles and was left out");
      continue;
    }
    if (shape.skin_ref >= 0) warnings.push_back("skinned shape " + shape.name + " is cut in its bind pose");
    const nif::Transform xf = nif::shape_to_world(nif, shape.block);
    Surface surface;
    surface.name = shape.name;
    surface.block = shape.block;
    surface.positions = turned(shape.verts, xf);
    for (std::size_t v = 0; v < surface.positions.size(); ++v) {
      surface.positions[v] = xf.t[v % 3] + xf.s * surface.positions[v];
    }
    surface.normals = turned(shape.normals, xf);
    surface.tangents = turned(shape.tangents, xf);
    surface.bitangents = turned(shape.bitangents, xf);
    surface.uvs = std::move(shape.uvs);
    surface.uvs2 = std::move(shape.uvs2);
    surface.colors = std::move(shape.colors);
    surface.triangles.assign(shape.tris.begin(), shape.tris.end());
    mesh.surfaces.push_back(std::move(surface));
  }
  require_valid(mesh);
  return mesh;
}

void require_valid(const Mesh& mesh) {
  for (const auto& surface : mesh.surfaces) {
    if (surface.positions.size() % 3 != 0 || surface.triangles.size() % 3 != 0) {
      throw std::invalid_argument("surface " + surface.name + " does not hold whole vertices and triangles");
    }
    const std::size_t count = surface.positions.size() / 3;
    for (const auto index : surface.triangles) {
      if (index >= count) throw std::invalid_argument("surface " + surface.name + " names a vertex it does not have");
    }
    for (const float value : surface.positions) {
      if (!std::isfinite(value)) throw std::invalid_argument("surface " + surface.name + " has a position that is not finite");
    }
    const auto sized = [&](const std::vector<float>& values, std::size_t width) {
      return values.empty() || values.size() == count * width;
    };
    if (!sized(surface.normals, 3) || !sized(surface.tangents, 3) || !sized(surface.bitangents, 3) ||
        !sized(surface.uvs, 2) || !sized(surface.uvs2, 2) || !sized(surface.colors, 4)) {
      throw std::invalid_argument("surface " + surface.name + " has vertex data of the wrong length");
    }
  }
}

std::size_t triangle_count(const Mesh& mesh) {
  return std::accumulate(mesh.surfaces.begin(), mesh.surfaces.end(), std::size_t{0},
                         [](std::size_t sum, const Surface& surface) { return sum + surface.triangles.size() / 3; });
}

Pieces connected_pieces(const Mesh& mesh, std::span<const std::uint8_t> include) {
  const auto corners = detail::corners_of(mesh);
  if (!include.empty() && include.size() != corners.size()) {
    throw std::invalid_argument("the include list does not match the triangle count");
  }
  Union sets;
  std::map<detail::Key, std::uint32_t> welded;
  std::vector<std::uint32_t> first(corners.size(), k_no_piece);
  for (std::size_t t = 0; t < corners.size(); ++t) {
    if (!include.empty() && include[t] == 0) continue;
    std::array<std::uint32_t, 3> ids{};
    for (std::size_t i = 0; i < 3; ++i) {
      const auto key = detail::key_of(corners[t][i]);
      auto found = welded.find(key);
      if (found == welded.end()) found = welded.emplace(key, sets.make()).first;
      ids[i] = found->second;
    }
    sets.join(ids[0], ids[1]);
    sets.join(ids[1], ids[2]);
    first[t] = ids[0];
  }
  Pieces pieces;
  pieces.of_triangle.assign(corners.size(), k_no_piece);
  std::map<std::uint32_t, std::uint32_t> numbered;
  for (std::size_t t = 0; t < corners.size(); ++t) {
    if (first[t] == k_no_piece) continue;
    const auto [found, fresh] = numbered.try_emplace(sets.find(first[t]), pieces.count);
    if (fresh) ++pieces.count;
    pieces.of_triangle[t] = found->second;
  }
  return pieces;
}

std::vector<Vec3> selected_points(const Mesh& mesh, std::span<const std::uint32_t> triangles) {
  const auto corners = detail::corners_of(mesh);
  detail::PointSet set;
  for (const auto t : triangles) {
    if (t >= corners.size()) throw std::invalid_argument("a selected triangle is not in the mesh");
    for (const auto& corner : corners[t]) set.add(corner);
  }
  return set.points();
}

Box bounds_of(std::span<const Vec3> points) {
  if (points.empty()) throw std::invalid_argument("bounds need at least one point");
  Box box{points[0][0], points[0][0], points[0][1], points[0][1], points[0][2], points[0][2]};
  for (const auto& p : points) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      box[2 * axis] = std::min(box[2 * axis], p[axis]);
      box[2 * axis + 1] = std::max(box[2 * axis + 1], p[axis]);
    }
  }
  return box;
}

std::vector<Box> piece_boxes(const Mesh& mesh, std::span<const std::uint32_t> triangles) {
  const Pieces pieces = connected_pieces(mesh);
  const auto points = piece_points(detail::corners_of(mesh), pieces);
  std::set<std::uint32_t> touched;
  for (const auto t : triangles) {
    if (t >= pieces.of_triangle.size()) throw std::invalid_argument("a selected triangle is not in the mesh");
    touched.insert(pieces.of_triangle[t]);
  }
  std::vector<Box> boxes;
  for (const auto piece : touched) {
    Box box = bounds_of(points[piece]);
    for (std::size_t axis = 0; axis < 3; ++axis) {
      box[2 * axis] -= k_weld_units;
      box[2 * axis + 1] += k_weld_units;
    }
    boxes.push_back(box);
  }
  return boxes;
}

std::vector<std::uint32_t> pieces_in_boxes(const Mesh& mesh, std::span<const Box> boxes) {
  const Pieces pieces = connected_pieces(mesh);
  const auto points = piece_points(detail::corners_of(mesh), pieces);
  std::vector<std::uint8_t> taken(pieces.count, 0);
  for (std::size_t piece = 0; piece < points.size(); ++piece) {
    taken[piece] = std::ranges::any_of(boxes, [&](const Box& box) {
      return std::ranges::all_of(
          points[piece], [&](const Vec3& p) { return detail::inside_box(detail::wide(p), box, k_weld_units); });
    });
  }
  std::vector<std::uint32_t> out;
  for (std::size_t t = 0; t < pieces.of_triangle.size(); ++t) {
    if (taken[pieces.of_triangle[t]] != 0) out.push_back(static_cast<std::uint32_t>(t));
  }
  return out;
}

}  // namespace fo4::vehicle_mesh
