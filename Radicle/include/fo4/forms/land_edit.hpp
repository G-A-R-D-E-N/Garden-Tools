#pragma once

#include "fo4/environment/environment.hpp"
#include "fo4/forms/typed_record_common.hpp"
#include "fo4/land/heightmap.hpp"
#include "fo4/plugin_core/container.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace fo4::forms {

enum class LandEditStatus {
  edited,
  cell_missing,
  cell_deleted,
  not_a_cell,
  land_missing,
  malformed,
  invalid_value,
  texture_invalid,
  texture_limit,
};

struct LandEditResult {
  LandEditStatus status{LandEditStatus::land_missing};
  std::string copied_from;
  std::size_t neighbours_updated{0};
  std::size_t neighbours_skipped{0};
};

// Constraint: the patch must gain the winning CELL and its children groups before the VHGT write.
// Constraint: only VHGT is rewritten, so VNML stays as shipped; this raw entry has no float heights to derive normals from.
LandEditResult edit_land_heightmap(Plugin& patch,
                                   const fo4::env::Environment& environment,
                                   const FormKey& cell,
                                   const land::LandHeightmap& heightmap);

// Constraint: heights are absolute world heights in the 33x33 row-major order of land::land_heights.
// Constraint: VNML is rewritten from these floats for vertices whose 3x3 block changed; an approximation of the CK normals, not bit-identical.
// Constraint: changed shared-edge heights and the normals that read them are also written into the up-to-8 neighbour LANDs as patch overrides; one that cannot be updated is only counted.
LandEditResult edit_land_heights(Plugin& patch,
                                 const fo4::env::Environment& environment,
                                 const FormKey& cell,
                                 std::span<const float> heights);

struct LandHeightsEdit {
  FormKey cell;
  std::span<const float> heights;
};

// Constraint: results are in edits order; each edit sees the earlier edits' neighbour writes, a refused edit leaves the patch as if it were absent, and the patch is replaced once at the end.
std::vector<LandEditResult> edit_land_heights_batch(Plugin& patch,
                                                    const fo4::env::Environment& environment,
                                                    std::span<const LandHeightsEdit> edits);

inline constexpr std::size_t k_land_texture_limit = 6;
inline constexpr std::size_t k_land_alpha_cells = 17 * 17;

struct LandPaintLayer {
  FormKey texture;
  std::uint8_t quadrant{0};
  bool base{false};
  std::uint16_t layer{0};
  std::vector<float> alpha;
};

struct LandPaint {
  std::optional<std::vector<std::byte>> colors;
  std::optional<std::vector<LandPaintLayer>> layers;
};

// Constraint: colors must be 3267 bytes; a layer set replaces every BTXT/ATXT/VTXT and a quadrant may not gain textures above k_land_texture_limit.
// Constraint: only VCLR, the texture subrecords and the DATA flag bits 0x2 and 0x4 change; VHGT and VNML stay as shipped.
LandEditResult edit_land_paint(Plugin& patch,
                               const fo4::env::Environment& environment,
                               const FormKey& cell,
                               const LandPaint& paint);

// Constraint: the patch's own LAND for the cell, or null; the pointer is into patch and dies with its next edit.
const Record* find_patch_land(Plugin& patch, const FormKey& cell);

std::vector<RawBytes> read_land_hires_heightfield(const Record& land);
std::vector<Subrecord> encode_land_hires_heightfield(const std::vector<RawBytes>& payloads);

}  // namespace fo4::forms
