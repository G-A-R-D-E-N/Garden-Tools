#pragma once

#include "fo4/archive/assets.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/navmesh/generate.hpp"

#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace fo4::navmesh {

struct CellSoup {
  std::vector<SoupTriangle> triangles;
  bool interior{false};
  std::optional<std::pair<std::int32_t, std::int32_t>> grid;
  std::size_t models{0};
  std::size_t models_without_collision{0};
  std::size_t land_triangles{0};
};

// Constraint: needs the cell's own references and LAND from the environment and collision from the asset resolver.
CellSoup collect_cell_soup(const env::Environment& environment, const archive::AssetResolver& assets,
                           const FormKey& cell);

// Invariant: an exterior cell is its 4096 unit square, an interior cell is the soup's own bounds.
Bounds cell_bounds(const CellSoup& soup);

// Constraint: places one model triangle soup (NIF frame, game units) with a reference placement; used by tests.
std::vector<SoupTriangle> place_soup(std::span<const SoupTriangle> model, const std::array<float, 3>& position,
                                     const std::array<float, 3>& rotation, float scale);

// Invariant: the nearest walkable surface at or below z + reach under (x, y), nullopt when none.
std::optional<float> ground_below(std::span<const SoupTriangle> soup, float x, float y, float z, float reach);

}  // namespace fo4::navmesh
