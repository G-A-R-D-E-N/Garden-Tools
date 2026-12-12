#include "fo4/environment/cell_view.hpp"
#include "fo4/environment/terrain.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fo4::env {
namespace {

CellTerrainLayer& layer_for(std::vector<CellTerrainLayer>& layers, std::string_view diffuse) {
  for (auto& layer : layers) {
    if (layer.diffuse == diffuse) return layer;
  }
  layers.push_back(CellTerrainLayer{std::string{diffuse}, {}});
  return layers.back();
}

float total_weight(const CellTerrainLayer& layer) {
  float total = 0.0f;
  for (const auto weight : layer.weights) total += weight;
  return total;
}

void normalise(std::vector<CellTerrainLayer>& layers) {
  for (std::size_t vertex = 0; vertex < k_land_vertices; ++vertex) {
    float total = 0.0f;
    for (const auto& layer : layers) total += layer.weights[vertex];
    if (total <= 0.0f) continue;
    for (auto& layer : layers) layer.weights[vertex] /= total;
  }
}

std::vector<CellTerrainLayer> textured_layers(const Environment& env, const LandscapeData& land,
                                              std::size_t max_layers) {
  std::vector<CellTerrainLayer> layers;
  for (const auto& [texture, weights] : blend_cell_weights(land).layers) {
    const auto diffuse = landscape_texture_diffuse(env, texture);
    if (!diffuse) continue;
    auto& layer = layer_for(layers, *diffuse);
    for (std::size_t vertex = 0; vertex < k_land_vertices; ++vertex) layer.weights[vertex] += weights[vertex];
  }
  std::vector<std::pair<float, std::size_t>> order;
  for (std::size_t index = 0; index < layers.size(); ++index) order.emplace_back(total_weight(layers[index]), index);
  std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  std::vector<CellTerrainLayer> kept;
  for (const auto& [weight, index] : order) {
    if (kept.size() == std::min(max_layers, k_cell_terrain_max_layers) || weight <= 0.0f) break;
    kept.push_back(std::move(layers[index]));
  }
  normalise(kept);
  return kept;
}

}

std::optional<CellTerrain> describe_cell_terrain(const Environment& env, const FormKey& world, std::int32_t grid_x,
                                                 std::int32_t grid_y, std::size_t max_layers) {
  const auto cell = find_cell_at_grid(env, world, grid_x, grid_y);
  if (!cell) return std::nullopt;
  const auto* land = env.cell_landscape(*cell);
  if (land == nullptr) return std::nullopt;
  const auto landscape = decode_landscape(env, *land);
  auto heights = decode_land_heights(landscape);
  if (!heights) throw WorldDecodeError("LAND has no usable VHGT heights");
  if (!landscape.colors.empty() && landscape.colors.size() != k_land_vertices * 3) {
    throw WorldDecodeError("LAND VCLR has the wrong size");
  }
  CellTerrain terrain;
  terrain.cell = *cell;
  terrain.grid_x = grid_x;
  terrain.grid_y = grid_y;
  terrain.heights = *heights;
  terrain.colors = landscape.colors;
  terrain.layers = textured_layers(env, landscape, max_layers);
  return terrain;
}

}
