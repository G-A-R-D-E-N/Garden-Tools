#include "fo4/environment/terrain.hpp"

#include "fo4/environment/cell_view.hpp"
#include "fo4/environment/world.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <vector>

namespace fo4::env {
namespace {

constexpr float k_max_sample = 65535.0f;

std::size_t side_samples(std::int32_t cells) {
  return static_cast<std::size_t>(cells) * k_heightmap_cell_span + 1;
}

struct CellHeights {
  std::optional<LandHeightGrid> heights;
  std::optional<FormKey> cell;
  bool malformed{false};
};

CellHeights read_cell(const Environment& env, const FormKey& world, std::int32_t x, std::int32_t y) {
  CellHeights out;
  out.cell = find_cell_at_grid(env, world, x, y);
  if (!out.cell) return out;
  const auto* land = env.cell_landscape(*out.cell);
  if (land == nullptr) return out;
  try {
    out.heights = decode_land_heights(decode_landscape(env, *land));
    out.malformed = !out.heights.has_value();
  } catch (const std::exception&) {
    out.malformed = true;
  }
  return out;
}

std::size_t vertex_sample(std::size_t width, std::size_t height, std::uint32_t cell_column, std::uint32_t cell_row,
                          std::size_t column, std::size_t row) {
  const auto global_column = std::size_t{cell_column} * k_heightmap_cell_span + column;
  const auto global_row = std::size_t{cell_row} * k_heightmap_cell_span + row;
  return (height - 1 - global_row) * width + global_column;
}

}  // namespace

bool heightmap_range_valid(const HeightmapCellRange& range) {
  if (range.min_x > range.max_x || range.min_y > range.max_y) return false;
  constexpr std::int32_t k_grid_limit = 1'000'000;
  for (const auto value : {range.min_x, range.min_y, range.max_x, range.max_y}) {
    if (value < -k_grid_limit || value > k_grid_limit) return false;
  }
  const auto wide = std::int64_t{range.max_x} - range.min_x + 1;
  const auto tall = std::int64_t{range.max_y} - range.min_y + 1;
  return wide <= k_heightmap_max_cells_per_side && tall <= k_heightmap_max_cells_per_side;
}

std::optional<HeightmapCellRange> heightmap_range_for_image(std::uint32_t width, std::uint32_t height,
                                                            std::int32_t min_x, std::int32_t min_y) {
  if (width < k_heightmap_cell_span + 1 || height < k_heightmap_cell_span + 1) return std::nullopt;
  if ((width - 1) % k_heightmap_cell_span != 0 || (height - 1) % k_heightmap_cell_span != 0) return std::nullopt;
  const auto wide = static_cast<std::int64_t>((width - 1) / k_heightmap_cell_span);
  const auto tall = static_cast<std::int64_t>((height - 1) / k_heightmap_cell_span);
  if (wide > k_heightmap_max_cells_per_side || tall > k_heightmap_max_cells_per_side) return std::nullopt;
  if (std::int64_t{min_x} + wide - 1 > std::numeric_limits<std::int32_t>::max() ||
      std::int64_t{min_y} + tall - 1 > std::numeric_limits<std::int32_t>::max()) {
    return std::nullopt;
  }
  return HeightmapCellRange{min_x, min_y, static_cast<std::int32_t>(min_x + wide - 1),
                            static_cast<std::int32_t>(min_y + tall - 1)};
}

std::optional<HeightmapCellRange> worldspace_cell_range(const Environment& env, const FormKey& world) {
  const auto* winner = env.winner(world);
  if (winner == nullptr || winner->record->header.signature != Signature::from_string("WRLD")) return std::nullopt;
  const auto data = decode_worldspace(env, *winner);
  if (!data.bounds_min || !data.bounds_max) return std::nullopt;
  const auto cell_of = [](float units) -> std::optional<std::int32_t> {
    if (!std::isfinite(units)) return std::nullopt;
    const auto cell = std::floor(static_cast<double>(units) / k_heightmap_cell_units);
    if (cell < std::numeric_limits<std::int32_t>::min() || cell > std::numeric_limits<std::int32_t>::max()) {
      return std::nullopt;
    }
    return static_cast<std::int32_t>(cell);
  };
  const auto min_x = cell_of((*data.bounds_min)[0]);
  const auto min_y = cell_of((*data.bounds_min)[1]);
  const auto max_x = cell_of((*data.bounds_max)[0]);
  const auto max_y = cell_of((*data.bounds_max)[1]);
  if (!min_x || !min_y || !max_x || !max_y) return std::nullopt;
  return HeightmapCellRange{std::min(*min_x, *max_x), std::min(*min_y, *max_y), std::max(*min_x, *max_x),
                            std::max(*min_y, *max_y)};
}

HeightmapExport export_world_heightmap(const Environment& env, const FormKey& world, const HeightmapCellRange& range,
                                       std::optional<HeightmapScale> scale) {
  if (!heightmap_range_valid(range)) throw std::invalid_argument("heightmap cell range is empty or too large");
  const auto wide = range.max_x - range.min_x + 1;
  const auto tall = range.max_y - range.min_y + 1;
  std::vector<CellHeights> cells;
  cells.reserve(static_cast<std::size_t>(wide) * static_cast<std::size_t>(tall));
  HeightmapExport out;
  float lowest = std::numeric_limits<float>::infinity();
  float highest = -std::numeric_limits<float>::infinity();
  for (std::int32_t y = range.min_y; y <= range.max_y; ++y) {
    for (std::int32_t x = range.min_x; x <= range.max_x; ++x) {
      auto cell = read_cell(env, world, x, y);
      if (cell.heights) {
        ++out.cells_with_land;
        for (const auto height : cell.heights->heights) {
          lowest = std::min(lowest, height);
          highest = std::max(highest, height);
        }
      } else {
        ++out.cells_without_land;
        if (cell.malformed) ++out.malformed_cells;
      }
      cells.push_back(std::move(cell));
    }
  }
  std::optional<float> world_default;
  if (const auto* winner = env.winner(world); winner != nullptr) {
    world_default = decode_worldspace(env, *winner).default_land_height;
  }
  const float fill = world_default && std::isfinite(*world_default) ? *world_default
                     : std::isfinite(lowest)                       ? lowest
                                                                   : 0.0f;
  if (out.cells_without_land > 0) {
    lowest = std::min(std::isfinite(lowest) ? lowest : fill, fill);
    highest = std::max(std::isfinite(highest) ? highest : fill, fill);
  }
  out.lowest = lowest;
  out.highest = highest;
  if (scale) {
    out.scale = *scale;
  } else {
    out.scale.offset = std::floor(lowest);
    out.scale.scale = std::max(8.0f, (highest - out.scale.offset) / k_max_sample);
  }
  if (!std::isfinite(out.scale.offset) || !std::isfinite(out.scale.scale) || out.scale.scale <= 0.0f) {
    throw std::invalid_argument("heightmap scale must be a finite positive step and a finite offset");
  }
  const auto width = side_samples(wide);
  const auto height = side_samples(tall);
  out.image.width = static_cast<std::uint32_t>(width);
  out.image.height = static_cast<std::uint32_t>(height);
  out.image.samples.assign(width * height, 0);
  // Constraint: filled cells are written first so a shared edge keeps the neighbour's real heights.
  const auto to_sample = [&](float value) {
    const auto step = std::round((value - out.scale.offset) / out.scale.scale);
    if (step < 0.0f || step > k_max_sample) ++out.clipped_samples;
    return static_cast<std::uint16_t>(std::clamp(step, 0.0f, k_max_sample));
  };
  for (const bool with_land : {false, true}) {
    for (std::int32_t row = 0; row < tall; ++row) {
      for (std::int32_t column = 0; column < wide; ++column) {
        const auto& cell = cells[static_cast<std::size_t>(row) * static_cast<std::size_t>(wide) +
                                 static_cast<std::size_t>(column)];
        if (cell.heights.has_value() != with_land) continue;
        for (std::size_t r = 0; r < k_land_grid; ++r) {
          for (std::size_t c = 0; c < k_land_grid; ++c) {
            const float value = cell.heights ? cell.heights->heights[r * k_land_grid + c] : fill;
            out.image.samples[vertex_sample(width, height, static_cast<std::uint32_t>(column),
                                            static_cast<std::uint32_t>(row), c, r)] = to_sample(value);
          }
        }
      }
    }
  }
  return out;
}

std::array<float, k_land_vertices> heightmap_cell_heights(const land::HeightImage& image,
                                                          const HeightmapScale& scale, std::uint32_t cell_column,
                                                          std::uint32_t cell_row) {
  std::array<float, k_land_vertices> heights{};
  for (std::size_t r = 0; r < k_land_grid; ++r) {
    for (std::size_t c = 0; c < k_land_grid; ++c) {
      const auto sample = image.samples[vertex_sample(image.width, image.height, cell_column, cell_row, c, r)];
      heights[r * k_land_grid + c] = scale.offset + static_cast<float>(sample) * scale.scale;
    }
  }
  return heights;
}

HeightmapImportPlan plan_world_heightmap_import(const Environment& env, const FormKey& world,
                                                const land::HeightImage& image, std::int32_t min_x,
                                                std::int32_t min_y, const HeightmapScale& scale) {
  if (image.samples.size() != std::size_t{image.width} * image.height) {
    throw std::invalid_argument("heightmap samples do not match the image size");
  }
  const auto range = heightmap_range_for_image(image.width, image.height, min_x, min_y);
  if (!range) throw std::invalid_argument("heightmap sides must be 32 * cells + 1 samples, at most 256 cells");
  if (!std::isfinite(scale.offset) || !std::isfinite(scale.scale) || scale.scale <= 0.0f) {
    throw std::invalid_argument("heightmap scale must be a finite positive step and a finite offset");
  }
  HeightmapImportPlan plan;
  plan.range = *range;
  const float tolerance = scale.scale * 0.5f + 0.001f;
  for (std::int32_t y = range->min_y; y <= range->max_y; ++y) {
    for (std::int32_t x = range->min_x; x <= range->max_x; ++x) {
      const auto cell = read_cell(env, world, x, y);
      if (!cell.heights) {
        if (cell.malformed) ++plan.malformed;
        else ++plan.without_land;
        continue;
      }
      HeightmapImportCell entry;
      entry.grid_x = x;
      entry.grid_y = y;
      entry.cell = *cell.cell;
      entry.heights = heightmap_cell_heights(image, scale, static_cast<std::uint32_t>(x - range->min_x),
                                             static_cast<std::uint32_t>(y - range->min_y));
      for (std::size_t i = 0; i < k_land_vertices; ++i) {
        entry.largest_change = std::max(entry.largest_change, std::abs(entry.heights[i] - cell.heights->heights[i]));
      }
      if (entry.largest_change > tolerance) plan.changed.push_back(entry);
      else ++plan.unchanged;
    }
  }
  return plan;
}

}  // namespace fo4::env
