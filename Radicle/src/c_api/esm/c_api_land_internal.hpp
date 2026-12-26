#pragma once

#include "../core/c_api_env_internal.hpp"
#include "fo4/c_api_terrain.h"
#include "fo4/environment/terrain.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>
#include <vector>

namespace radicle_c_land_detail {

using namespace radicle_c_env_detail;

struct PaintStorage {
  std::vector<std::byte> colors;
  std::vector<fo4::env::LandLayerGrid> grids;
  std::vector<radicle_land_paint_layer> layers;
};

struct BlendStorage {
  fo4::env::LandVertexWeights blend;
  std::vector<radicle_land_blend_layer> layers;
};

inline void fill_heights(const fo4::env::LandscapeData& land, radicle_land_heights& out) {
  if (const auto grid = fo4::env::decode_land_heights(land)) {
    out.has_heights = 1;
    out.base = grid->base;
    std::copy(grid->heights.begin(), grid->heights.end(), out.heights);
  }
}

inline void fill_paint(const radicle_env& env, const fo4::env::LandscapeData& land, PaintStorage& storage,
                       radicle_land_paint& view) {
  storage.grids = fo4::env::decode_land_layers(land);
  if (land.flags) {
    view.has_flags = 1;
    view.flags = *land.flags;
  }
  storage.colors.assign(land.colors.begin(), land.colors.end());
  view.colors = storage.colors.empty() ? nullptr : reinterpret_cast<const uint8_t*>(storage.colors.data());
  view.color_count = storage.colors.size();
  for (const auto& grid : storage.grids) {
    storage.layers.push_back({grid.base ? 1 : 0, to_c_key(env, grid.texture), grid.quadrant, grid.layer,
                              grid.alpha ? grid.alpha->data() : nullptr, grid.alpha ? grid.alpha->size() : 0});
  }
  view.layers = storage.layers.empty() ? nullptr : storage.layers.data();
  view.layer_count = storage.layers.size();
}

inline void fill_blend(const radicle_env& env, const fo4::env::LandscapeData& land, BlendStorage& storage,
                       radicle_land_blend& view) {
  storage.blend = fo4::env::blend_cell_weights(land);
  for (std::size_t quadrant = 0; quadrant < 4; ++quadrant) {
    view.base[quadrant] = to_c_key(env, storage.blend.base[quadrant]);
  }
  for (const auto& [texture, weights] : storage.blend.layers) {
    storage.layers.push_back({to_c_key(env, texture), weights.data()});
  }
  view.layers = storage.layers.empty() ? nullptr : storage.layers.data();
  view.layer_count = storage.layers.size();
}

}  // namespace radicle_c_land_detail
