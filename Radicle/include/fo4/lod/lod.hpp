#pragma once

#include "fo4/environment/environment.hpp"
#include "fo4/nif/nif.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// --- distant_land.hpp ---
namespace fo4::lod {

inline constexpr std::size_t k_distant_samples_per_cell = 4;

struct DistantLandTile {
  std::int32_t level{0};
  std::int32_t origin_x{0};
  std::int32_t origin_y{0};
  std::size_t side{0};
  std::vector<float> heights;
  std::vector<std::uint8_t> colors;
  std::size_t land_cells{0};
  std::size_t malformed_cells{0};
  std::string texture;
};

bool is_distant_land_level(std::int32_t level);

std::optional<DistantLandTile> describe_distant_land_tile(const env::Environment& env, const FormKey& world,
                                                          std::int32_t level, std::int32_t origin_x,
                                                          std::int32_t origin_y);

}  // namespace fo4::lod

// --- lod.hpp ---
namespace fo4::lod {

class LodError : public std::invalid_argument {
public:
  using std::invalid_argument::invalid_argument;
};

inline constexpr std::size_t k_lod_settings_size = 16;
inline constexpr std::int32_t k_lod_level_min = 4;
inline constexpr std::int32_t k_lod_level_max = 32;

struct LodSettings {
  std::int16_t southwest_x{0};
  std::int16_t southwest_y{0};
  std::int32_t stride{0};
  std::int32_t level_min{k_lod_level_min};
  std::int32_t level_max{k_lod_level_max};

  friend bool operator==(const LodSettings&, const LodSettings&) = default;
};

LodSettings parse_lod_settings(std::span<const std::byte> bytes);

std::array<std::byte, k_lod_settings_size> serialize_lod_settings(const LodSettings& settings);

bool lod_settings_encodable(const LodSettings& settings) noexcept;

// Invariant: a mod world with LAND but no lodsettings gets a grid that covers every cell, so nothing is left out.
std::optional<LodSettings> derive_lod_settings(std::int32_t minimum_x, std::int32_t minimum_y,
                                               std::int32_t maximum_x, std::int32_t maximum_y);

// Invariant: a worldspace name is a single path component, so it can never leave the data folder.
bool lod_worldspace_name_is_safe(std::string_view name) noexcept;

std::string lod_settings_path(std::string_view worldspace);

std::optional<std::string> lod_settings_worldspace(std::string_view path);

enum class LodTileKind : std::uint8_t { object, terrain };

std::string_view lod_tile_kind_name(LodTileKind kind);

struct LodTile {
  std::string worldspace;
  std::int32_t level{0};
  std::int32_t x{0};
  std::int32_t y{0};
  LodTileKind kind{LodTileKind::object};

  friend bool operator==(const LodTile&, const LodTile&) = default;
};

std::optional<LodTile> parse_lod_tile_path(std::string_view path);

std::string format_lod_tile_path(const LodTile& tile);

bool lod_tile_path_follows_convention(std::string_view path, const LodTile& tile);

enum class LodTilePlacement : std::uint8_t {
  ok,
  level_out_of_range,
  level_not_power_of_two,
  not_block_aligned,
};

std::string_view lod_tile_placement_name(LodTilePlacement placement);

LodTilePlacement check_lod_tile_placement(const LodSettings& settings, const LodTile& tile);

enum class LodTileStructure : std::uint8_t {
  ok,
  root_count,
  root_mismatch,
  shape_type_mismatch,
  no_shapes,
  missing_bound_chain,
  bound_reference_mismatch,
};

std::string_view lod_tile_structure_name(LodTileStructure structure);

LodTileStructure check_lod_tile_structure(const nif::NifFile& nif, LodTileKind kind);

}  // namespace fo4::lod

// --- tile_summary.hpp ---
namespace fo4::lod {

struct LodTileSummary {
  std::size_t shapes{0};
  std::size_t subindex_shapes{0};
  std::size_t texture_sets{0};

  friend bool operator==(const LodTileSummary&, const LodTileSummary&) = default;
};

LodTileSummary summarize_lod_tile(const nif::NifFile& nif);

}  // namespace fo4::lod

// --- tile_index.hpp ---
namespace fo4::lod {

struct LodTileGrid {
  std::string worldspace;
  LodTileKind kind{LodTileKind::object};
  std::int32_t level{0};
  std::vector<LodTile> tiles;

  friend bool operator==(const LodTileGrid&, const LodTileGrid&) = default;
};

struct LodTileIndex {
  std::vector<LodTileGrid> grids;
  std::size_t unparsed_paths{0};
  std::size_t duplicate_paths{0};

  friend bool operator==(const LodTileIndex&, const LodTileIndex&) = default;
};

LodTileIndex build_lod_tile_index(std::span<const std::string> tile_paths);

const LodTileGrid* find_lod_tile_grid(const LodTileIndex& index,
                                      std::string_view worldspace,
                                      LodTileKind kind,
                                      std::int32_t level);

bool lod_tile_index_contains(const LodTileIndex& index, const LodTile& tile);

}  // namespace fo4::lod
