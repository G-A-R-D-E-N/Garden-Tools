#pragma once

#include "fo4/environment/navmesh.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace fo4::env {

struct NavmeshViewport {
  std::vector<std::array<float, 3>> vertices;
  std::vector<std::array<std::uint32_t, 3>> triangles;
  std::size_t dropped_triangles{0};
  bool truncated{false};
  bool has_bounds{false};
  std::array<float, 3> bounds_min{};
  std::array<float, 3> bounds_max{};
};

// Constraint: one mesh from a cell's navmeshes in order; a triangle with an index past its own mesh's vertices is dropped and counted, never rebased into a neighbour.
// Constraint: max_triangles caps the kept triangles (0 means no cap); once it is reached the rest of that mesh and every later mesh add no vertices, and truncated is set.
// Invariant: bounds cover the finite vertices that were kept; with none they are zero and has_bounds is false.
NavmeshViewport merge_navmesh_viewport(std::span<const NavmeshGeometry> meshes, std::size_t max_triangles);

}  // namespace fo4::env
