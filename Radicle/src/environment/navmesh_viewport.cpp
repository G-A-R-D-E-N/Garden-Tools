#include "fo4/environment/navmesh_viewport.hpp"

#include <algorithm>
#include <cmath>

namespace fo4::env {

NavmeshViewport merge_navmesh_viewport(std::span<const NavmeshGeometry> meshes, std::size_t max_triangles) {
  NavmeshViewport out;
  const auto full = [&] { return max_triangles != 0 && out.triangles.size() >= max_triangles; };
  for (const auto& mesh : meshes) {
    const auto base = out.vertices.size();
    if (!full()) {
      for (const auto& vertex : mesh.vertices) {
        out.vertices.push_back(vertex);
        if (!std::isfinite(vertex[0]) || !std::isfinite(vertex[1]) || !std::isfinite(vertex[2])) continue;
        if (!out.has_bounds) {
          out.bounds_min = vertex;
          out.bounds_max = vertex;
          out.has_bounds = true;
          continue;
        }
        for (std::size_t axis = 0; axis < 3; ++axis) {
          out.bounds_min[axis] = std::min(out.bounds_min[axis], vertex[axis]);
          out.bounds_max[axis] = std::max(out.bounds_max[axis], vertex[axis]);
        }
      }
    }
    for (const auto& triangle : mesh.triangles) {
      const auto& v = triangle.vertices;
      if (v[0] >= mesh.vertices.size() || v[1] >= mesh.vertices.size() || v[2] >= mesh.vertices.size()) {
        ++out.dropped_triangles;
      } else if (full()) {
        out.truncated = true;
      } else {
        out.triangles.push_back({static_cast<std::uint32_t>(base + v[0]), static_cast<std::uint32_t>(base + v[1]),
                                 static_cast<std::uint32_t>(base + v[2])});
      }
    }
  }
  return out;
}

}  // namespace fo4::env
