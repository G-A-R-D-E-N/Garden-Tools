#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "fo4/environment/environment.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/land/height_image.hpp"
#include "fo4/plugin_core/container.hpp"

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
// A LAND held by an edit plugin outside the environment; links resolve through that plugin's masters.
LandscapeData decode_landscape(const Plugin& plugin, const Record& land);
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

namespace fo4 {

enum class LandMutationStatus {
  updated,
  unchanged,
  record_missing,
  record_mismatch,
  subrecord_missing,
  size_mismatch,
  value_invalid,
  height_unrepresentable,
  height_out_of_range,
  texture_missing,
  texture_mismatch,
  quadrant_invalid,
  index_out_of_range,
  layer_invalid,
  layer_exists,
};

LandMutationStatus set_land_heights(Plugin& plugin,
                                    const FormKey& key,
                                    std::span<const float> heights);

LandMutationStatus set_land_normals(Plugin& plugin,
                                    const FormKey& key,
                                    std::span<const std::byte> normals);

LandMutationStatus set_land_vertex_colors(Plugin& plugin,
                                          const FormKey& key,
                                          std::span<const std::byte> colors);

LandMutationStatus set_land_base_texture(Plugin& plugin,
                                         const FormKey& key,
                                         std::uint8_t quadrant,
                                         const FormKey& texture,
                                         std::uint16_t layer);

LandMutationStatus add_land_alpha_layer(Plugin& plugin,
                                        const FormKey& key,
                                        std::uint8_t quadrant,
                                        const FormKey& texture,
                                        std::uint16_t layer,
                                        std::span<const float> alpha,
                                        std::size_t* out_index = nullptr);

LandMutationStatus remove_land_alpha_layer(Plugin& plugin,
                                           const FormKey& key,
                                           std::size_t index);

}  // namespace fo4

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
