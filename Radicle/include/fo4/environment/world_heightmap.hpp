#pragma once

#include "fo4/environment/environment.hpp"
#include "fo4/environment/terrain.hpp"
#include "fo4/land/height_image.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace fo4::env {

inline constexpr std::uint32_t k_heightmap_cell_span = static_cast<std::uint32_t>(k_land_grid - 1);
inline constexpr std::int32_t k_heightmap_max_cells_per_side = 256;
inline constexpr float k_heightmap_cell_units = 4096.0f;

struct HeightmapCellRange {
  std::int32_t min_x{0};
  std::int32_t min_y{0};
  std::int32_t max_x{0};
  std::int32_t max_y{0};

  friend bool operator==(const HeightmapCellRange&, const HeightmapCellRange&) = default;
};

// Invariant: a world height is offset + sample * scale.
struct HeightmapScale {
  float offset{0.0f};
  float scale{8.0f};
};

bool heightmap_range_valid(const HeightmapCellRange& range);

// Constraint: an image covers whole cells, so each side is 32 * cells + 1 samples; otherwise there is no range.
std::optional<HeightmapCellRange> heightmap_range_for_image(std::uint32_t width, std::uint32_t height,
                                                            std::int32_t min_x, std::int32_t min_y);

// Constraint: read from the winning WRLD's NAM0 and NAM9 bounds in world units; nullopt when either is missing or the worldspace is unknown.
std::optional<HeightmapCellRange> worldspace_cell_range(const Environment& env, const FormKey& world);

struct HeightmapExport {
  land::HeightImage image;
  HeightmapScale scale;
  std::size_t cells_with_land{0};
  std::size_t cells_without_land{0};
  std::size_t malformed_cells{0};
  std::size_t clipped_samples{0};
  float lowest{0.0f};
  float highest{0.0f};
};

// Requires: heightmap_range_valid(range); throws std::invalid_argument otherwise.
// Constraint: a cell with no usable LAND is filled with the worldspace's default land height, else the lowest height found.
// Constraint: without a given scale the offset is the lowest height and each step is 8 units, the VHGT step, widened only when the range would not fit 16 bits.
HeightmapExport export_world_heightmap(const Environment& env, const FormKey& world, const HeightmapCellRange& range,
                                       std::optional<HeightmapScale> scale = std::nullopt);

std::array<float, k_land_vertices> heightmap_cell_heights(const land::HeightImage& image,
                                                          const HeightmapScale& scale, std::uint32_t cell_column,
                                                          std::uint32_t cell_row);

struct HeightmapImportCell {
  std::int32_t grid_x{0};
  std::int32_t grid_y{0};
  FormKey cell;
  std::array<float, k_land_vertices> heights{};
  float largest_change{0.0f};
};

struct HeightmapImportPlan {
  HeightmapCellRange range;
  std::vector<HeightmapImportCell> changed;
  std::size_t unchanged{0};
  std::size_t without_land{0};
  std::size_t malformed{0};
};

// Requires: the image sides are 32 * cells + 1 with at most k_heightmap_max_cells_per_side cells; throws std::invalid_argument otherwise.
// Constraint: a cell counts as changed only when a vertex moves by more than half a step, so an unedited export plans no writes.
HeightmapImportPlan plan_world_heightmap_import(const Environment& env, const FormKey& world,
                                                const land::HeightImage& image, std::int32_t min_x,
                                                std::int32_t min_y, const HeightmapScale& scale);

}  // namespace fo4::env
