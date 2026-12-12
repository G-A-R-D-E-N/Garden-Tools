#pragma once

#include "fo4/environment/environment.hpp"
#include "fo4/environment/world.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::env {

inline constexpr std::size_t k_land_grid = 33;
inline constexpr std::size_t k_land_vertices = k_land_grid * k_land_grid;
inline constexpr std::size_t k_land_alpha_entry_size = 8;
inline constexpr std::size_t k_land_alpha_grid = 17;

struct LandLayer {
  bool base{false};
  FormKey texture;
  std::uint8_t quadrant{0};
  std::uint16_t layer{0};
  std::span<const std::byte> alpha;
};

struct LandscapeData {
  std::optional<std::uint32_t> flags;
  std::optional<float> height_offset;
  std::span<const std::byte> heights;
  std::span<const std::byte> normals;
  std::span<const std::byte> colors;
  std::vector<LandLayer> layers;
};

struct LandHeightGrid {
  float base{0.0f};
  std::array<float, k_land_vertices> heights{};
};

struct LandLayerAlpha {
  std::uint8_t quadrant{0};
  std::uint16_t layer{0};
  std::optional<FormKey> texture;
  std::array<float, k_land_alpha_grid * k_land_alpha_grid> alpha{};
};

struct LandLayerGrid {
  bool base{false};
  std::uint8_t quadrant{0};
  std::uint16_t layer{0};
  std::optional<FormKey> texture;
  std::optional<std::array<float, k_land_alpha_grid * k_land_alpha_grid>> alpha;
};

struct LandVertexWeights {
  std::optional<FormKey> base[4];
  std::vector<std::pair<FormKey, std::array<float, k_land_vertices>>> layers;
};

struct DecalData {
  std::optional<float> min_width;
  std::optional<float> max_width;
  std::optional<float> min_height;
  std::optional<float> max_height;
  std::optional<float> depth;
  std::optional<float> shininess;
};

struct TextureSetData {
  std::array<std::optional<std::string_view>, 8> textures{};
  std::optional<std::string_view> material;
  std::optional<std::uint16_t> flags;
  std::optional<DecalData> decal;
};

LandscapeData decode_landscape(const Environment& env, const RecordRef& ref);
std::optional<FormKey> decode_landscape_texture_set(const Environment& env, const RecordRef& ref);
TextureSetData decode_texture_set(const Environment& env, const RecordRef& ref);

std::optional<std::string_view> landscape_texture_diffuse(const Environment& env, const FormKey& ltex);

std::optional<LandHeightGrid> decode_land_heights(const LandscapeData& land);
std::vector<LandLayerAlpha> decode_layer_alpha(const LandscapeData& land);
std::vector<LandLayerGrid> decode_land_layers(const LandscapeData& land);
LandVertexWeights blend_cell_weights(const LandscapeData& land);

inline constexpr std::size_t k_cell_terrain_max_layers = 8;

struct CellTerrainLayer {
  std::string diffuse;
  std::array<float, k_land_vertices> weights{};
};

// Invariant: layers are heaviest first, share no diffuse path, and their weights sum to 1 at every vertex any of them covers.
struct CellTerrain {
  FormKey cell;
  std::int32_t grid_x{0};
  std::int32_t grid_y{0};
  LandHeightGrid heights;
  std::span<const std::byte> colors;
  std::vector<CellTerrainLayer> layers;
};

std::optional<CellTerrain> describe_cell_terrain(const Environment& env, const FormKey& world, std::int32_t grid_x,
                                                 std::int32_t grid_y, std::size_t max_layers);

}  // namespace fo4::env
