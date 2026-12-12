#include "fo4/lod/distant_land.hpp"

#include "fo4/environment/cell_view.hpp"
#include "fo4/environment/terrain.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/lod/terrain_texture.hpp"

#include <cstddef>
#include <limits>
#include <string>
#include <string_view>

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
