#include "fo4/lod/lod.hpp"
#include "fo4/environment/cell_view.hpp"
#include "fo4/environment/terrain.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/lod/terrain_texture.hpp"
#include <cstddef>
#include <limits>
#include <string>
#include <string_view>
#include "fo4/lod/land_height.hpp"
#include "fo4/core/constants.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace fo4::lod {
namespace {

constexpr std::size_t k_sample_stride = (env::k_land_grid - 1) / k_distant_samples_per_cell;

std::string world_editor_id(const env::Environment& env, const FormKey& world) {
  const auto* ref = env.winner(world);
  if (ref == nullptr) return {};
  const auto id = env.metadata(*ref).editor_id;
  return id ? std::string{*id} : std::string{};
}

std::string tile_texture(std::string_view world, std::int32_t level, std::int32_t x, std::int32_t y) {
  if (world.empty()) return {};
  auto path = terrain_texture_path(world, level, x, y, TerrainTextureMap::diffuse);
  constexpr std::string_view data_prefix{"Data\\"};
  if (path.starts_with(data_prefix)) path.erase(0, data_prefix.size());
  return path;
}

bool copy_cell(const env::Environment& env, const FormKey& world, DistantLandTile& tile, std::int32_t cell_x,
               std::int32_t cell_y) {
  const auto cell = env::find_cell_at_grid(env, world, tile.origin_x + cell_x, tile.origin_y + cell_y);
  if (!cell) return false;
  const auto* land = env.cell_landscape(*cell);
  if (land == nullptr) return false;
  const auto landscape = env::decode_landscape(env, *land);
  const auto heights = env::decode_land_heights(landscape);
  if (!heights) throw env::WorldDecodeError("LAND has no usable VHGT heights");
  const bool colored = landscape.colors.size() == env::k_land_vertices * 3;
  for (std::size_t row = 0; row <= k_distant_samples_per_cell; ++row) {
    for (std::size_t col = 0; col <= k_distant_samples_per_cell; ++col) {
      const auto source = row * k_sample_stride * env::k_land_grid + col * k_sample_stride;
      const auto target = (static_cast<std::size_t>(cell_y) * k_distant_samples_per_cell + row) * tile.side +
                          static_cast<std::size_t>(cell_x) * k_distant_samples_per_cell + col;
      tile.heights[target] = heights->heights[source];
      if (!colored) continue;
      for (std::size_t channel = 0; channel < 3; ++channel) {
        tile.colors[target * 3 + channel] = std::to_integer<std::uint8_t>(landscape.colors[source * 3 + channel]);
      }
    }
  }
  return true;
}

}  // namespace

bool is_distant_land_level(std::int32_t level) { return level == 4 || level == 8; }

std::optional<DistantLandTile> describe_distant_land_tile(const env::Environment& env, const FormKey& world,
                                                          std::int32_t level, std::int32_t origin_x,
                                                          std::int32_t origin_y) {
  if (!is_distant_land_level(level)) return std::nullopt;
  DistantLandTile tile;
  tile.level = level;
  tile.origin_x = origin_x;
  tile.origin_y = origin_y;
  tile.side = static_cast<std::size_t>(level) * k_distant_samples_per_cell + 1;
  tile.heights.assign(tile.side * tile.side, std::numeric_limits<float>::quiet_NaN());
  tile.colors.assign(tile.side * tile.side * 3, 255);
  for (std::int32_t cell_y = 0; cell_y < level; ++cell_y) {
    for (std::int32_t cell_x = 0; cell_x < level; ++cell_x) {
      try {
        if (copy_cell(env, world, tile, cell_x, cell_y)) ++tile.land_cells;
      } catch (const env::WorldDecodeError&) {
        ++tile.malformed_cells;
      }
    }
  }
  if (tile.land_cells == 0 && tile.malformed_cells == 0) return std::nullopt;
  tile.texture = tile_texture(world_editor_id(env, world), level, origin_x, origin_y);
  return tile;
}

}  // namespace fo4::lod


// --- merged from land_height.cpp ---
namespace fo4::lod {
namespace {

constexpr double k_quad_units = 128.0;
constexpr std::size_t k_quads = env::k_land_grid - 1;

}  // namespace

// Invariant: the quad diagonal alternates with (row + column) % 2, the split that reproduced the vanilla cull counts.
std::optional<double> land_height_at(const LandGrids& land, double x, double y) {
  if (land.grids.empty() && !land.present.empty()) throw LodError("land height needs heights, land is presence-only");
  if (!std::isfinite(x) || !std::isfinite(y)) return std::nullopt;
  const double cell_x = std::floor(x / k_cell_world_units);
  const double cell_y = std::floor(y / k_cell_world_units);
  if (!(std::fabs(cell_x) < 1.0e9 && std::fabs(cell_y) < 1.0e9)) return std::nullopt;
  const std::pair<std::int32_t, std::int32_t> key{static_cast<std::int32_t>(cell_x), static_cast<std::int32_t>(cell_y)};
  const auto found = land.grids.find(key);
  if (found == land.grids.end()) return std::nullopt;
  const double u = std::clamp((x - cell_x * k_cell_world_units) / k_quad_units, 0.0, static_cast<double>(k_quads));
  const double v = std::clamp((y - cell_y * k_cell_world_units) / k_quad_units, 0.0, static_cast<double>(k_quads));
  const auto column = std::min(static_cast<std::size_t>(u), k_quads - 1);
  const auto row = std::min(static_cast<std::size_t>(v), k_quads - 1);
  const double fu = u - static_cast<double>(column);
  const double fv = v - static_cast<double>(row);
  const auto& heights = found->second.heights;
  const auto at = [&heights](std::size_t r, std::size_t c) {
    return static_cast<double>(heights[r * env::k_land_grid + c]);
  };
  const double h00 = at(row, column);
  const double h10 = at(row, column + 1);
  const double h01 = at(row + 1, column);
  const double h11 = at(row + 1, column + 1);
  if ((row + column) % 2 == 0) {
    if (fu >= fv) return h00 + (h10 - h00) * fu + (h11 - h10) * fv;
    return h00 + (h11 - h01) * fu + (h01 - h00) * fv;
  }
  if (fu + fv <= 1.0) return h00 + (h10 - h00) * fu + (h01 - h00) * fv;
  return h11 + (h01 - h11) * (1.0 - fu) + (h10 - h11) * (1.0 - fv);
}

}  // namespace fo4::lod


// --- merged from tile_summary.cpp ---
namespace fo4::lod {

LodTileSummary summarize_lod_tile(const nif::NifFile& nif) {
  LodTileSummary summary;
  for (const auto& block : nif.blocks()) {
    if (nif::is_shape_block_type(block.type)) {
      ++summary.shapes;
      if (block.type == "BSSubIndexTriShape") ++summary.subindex_shapes;
      continue;
    }
    if (block.type == "BSShaderTextureSet") ++summary.texture_sets;
  }
  return summary;
}

}  // namespace fo4::lod

