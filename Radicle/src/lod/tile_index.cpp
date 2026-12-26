#include "fo4/lod/lod.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>
#include "fo4/lod/object_merge.hpp"
#include "fo4/core/constants.hpp"
#include <cmath>
#include <stdexcept>

namespace fo4::lod {
namespace {

using GridKey = std::tuple<std::string, std::uint8_t, std::int32_t>;

std::uint8_t kind_order(LodTileKind kind) {
  return kind == LodTileKind::object ? 0u : 1u;
}

bool tile_before(const LodTile& left, const LodTile& right) {
  if (left.y != right.y) return left.y < right.y;
  return left.x < right.x;
}

}  // namespace

LodTileIndex build_lod_tile_index(std::span<const std::string> tile_paths) {
  LodTileIndex index;
  std::map<GridKey, LodTileGrid> grids;
  for (const auto& path : tile_paths) {
    const auto tile = parse_lod_tile_path(path);
    if (!tile.has_value()) {
      ++index.unparsed_paths;
      continue;
    }
    const auto key = GridKey{tile->worldspace, kind_order(tile->kind), tile->level};
    auto found = grids.find(key);
    if (found == grids.end()) {
      LodTileGrid grid;
      grid.worldspace = tile->worldspace;
      grid.kind = tile->kind;
      grid.level = tile->level;
      found = grids.emplace(key, std::move(grid)).first;
    }
    auto& tiles = found->second.tiles;
    if (std::any_of(tiles.begin(), tiles.end(), [&](const LodTile& existing) {
          return existing.x == tile->x && existing.y == tile->y;
        })) {
      ++index.duplicate_paths;
      continue;
    }
    tiles.push_back(*tile);
  }
  index.grids.reserve(grids.size());
  for (auto& entry : grids) {
    std::sort(entry.second.tiles.begin(), entry.second.tiles.end(), tile_before);
    index.grids.push_back(std::move(entry.second));
  }
  return index;
}

const LodTileGrid* find_lod_tile_grid(const LodTileIndex& index,
                                      std::string_view worldspace,
                                      LodTileKind kind,
                                      std::int32_t level) {
  for (const auto& grid : index.grids) {
    if (grid.worldspace == worldspace && grid.kind == kind && grid.level == level) {
      return &grid;
    }
  }
  return nullptr;
}

bool lod_tile_index_contains(const LodTileIndex& index, const LodTile& tile) {
  const auto* grid = find_lod_tile_grid(index, tile.worldspace, tile.kind, tile.level);
  if (grid == nullptr) return false;
  return std::any_of(grid->tiles.begin(), grid->tiles.end(), [&](const LodTile& existing) {
    return existing.x == tile.x && existing.y == tile.y;
  });
}

}  // namespace fo4::lod


// --- merged from object_merge.cpp ---
namespace fo4::lod {
namespace {

constexpr double k_max_cell_index = 1099511627776.0;

bool level_usable(const LodSettings& settings, std::int32_t level) {
  if (level < settings.level_min || level > settings.level_max) return false;
  return level > 0 && (level & (level - 1)) == 0;
}

std::int64_t tile_cell_coordinate(double position, std::int16_t southwest_cell, std::int32_t level) {
  const auto cell = std::clamp(std::floor(position / k_cell_world_units), -k_max_cell_index, k_max_cell_index);
  const auto delta = static_cast<std::int64_t>(cell) - static_cast<std::int64_t>(southwest_cell);
  const auto block = static_cast<std::int64_t>(level);
  auto index = delta / block;
  if ((delta % block) != 0 && delta < 0) --index;
  return static_cast<std::int64_t>(southwest_cell) + index * block;
}

bool object_tile_before(const LodObjectTile& left, const LodObjectTile& right) {
  if (left.y != right.y) return left.y < right.y;
  return left.x < right.x;
}

}  // namespace

LodObjectPlan plan_object_lod(std::span<const LodObject> objects,
                              const LodSettings& settings,
                              std::int32_t level,
                              std::size_t max_objects_per_tile) {
  if (!level_usable(settings, level)) {
    throw std::invalid_argument("object LOD level must be a power of two inside the settings range");
  }
  if (max_objects_per_tile == 0) {
    throw std::invalid_argument("object LOD batch cap must be at least one");
  }
  LodObjectPlan plan;
  std::map<std::pair<std::int32_t, std::int32_t>, std::vector<std::size_t>> grouped;
  for (std::size_t index = 0; index < objects.size(); ++index) {
    const auto& object = objects[index];
    if (!std::isfinite(object.x) || !std::isfinite(object.y)) {
      ++plan.dropped_objects;
      continue;
    }
    const auto x = tile_cell_coordinate(object.x, settings.southwest_x, level);
    const auto y = tile_cell_coordinate(object.y, settings.southwest_y, level);
    if (x < INT32_MIN || x > INT32_MAX || y < INT32_MIN || y > INT32_MAX) {
      ++plan.dropped_objects;
      continue;
    }
    grouped[{static_cast<std::int32_t>(x), static_cast<std::int32_t>(y)}].push_back(index);
  }
  plan.tiles.reserve(grouped.size());
  for (auto& entry : grouped) {
    auto& indices = entry.second;
    for (std::size_t start = 0; start < indices.size(); start += max_objects_per_tile) {
      const auto count = std::min(max_objects_per_tile, indices.size() - start);
      LodObjectTile tile;
      tile.x = entry.first.first;
      tile.y = entry.first.second;
      tile.objects.assign(indices.begin() + static_cast<std::ptrdiff_t>(start),
                          indices.begin() + static_cast<std::ptrdiff_t>(start + count));
      plan.tiles.push_back(std::move(tile));
      if (start + count < indices.size()) ++plan.split_tiles;
    }
  }
  std::stable_sort(plan.tiles.begin(), plan.tiles.end(), object_tile_before);
  return plan;
}

}  // namespace fo4::lod

