#pragma once

#include "fo4/navmesh/mesh.hpp"

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace fo4::navmesh {

struct GenerateSettings {
  float cell_size{48.0f};
  float agent_height{128.0f};
  float agent_radius{35.0f};
  float max_climb{24.0f};
  float max_slope_degrees{45.0f};
};

struct SoupTriangle {
  std::array<Vertex, 3> p{};
};

struct Bounds {
  Vertex min{};
  Vertex max{};
};

struct Generated {
  std::vector<Vertex> vertices;
  std::vector<Triangle> triangles;
  float cell_size{0.0f};
};

std::optional<std::string> check_settings(const GenerateSettings& settings);
Bounds bounds_of(std::span<const SoupTriangle> soup);

// Invariant: every triangle is counter-clockwise seen from +Z and carries the Visited flag.
Generated generate(std::span<const SoupTriangle> soup, const Bounds& bounds, const GenerateSettings& settings);

}  // namespace fo4::navmesh
