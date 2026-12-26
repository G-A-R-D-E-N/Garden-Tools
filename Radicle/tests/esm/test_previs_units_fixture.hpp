#pragma once
#include "esm_test_helpers.hpp"
#include "previs_test_includes.hpp"
#include "env_node_fixture.hpp"
#include "fo4/c_api_previs.h"
#include "fo4/core/error.hpp"
#include "fo4/core/flags.hpp"
#include "fo4/environment/terrain.hpp"
#include "fo4/io/sha256.hpp"
#include "fo4/nif/nif_write.hpp"
#include "fo4/previs/csg.hpp"
#include "fo4/previs/detect.hpp"
#include "fo4/previs/precombine_plan.hpp"
#include "fo4/previs/uvd.hpp"
#include "nif_build.hpp"
#include "temp_data_dir.hpp"
#include <cstdio>
#include <nlohmann/json.hpp>

namespace test_previs_units_shared {
namespace fs = std::filesystem;
using fo4::test::previs::bytes_of;
using fo4::test::TempDataDir;
using fo4::test::previs::find_issue;
using fo4::test::previs::make_uvd_bytes;
inline std::vector<std::byte> read_bytes(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  const std::vector<char> chars{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  std::vector<std::byte> out(chars.size());
  for (std::size_t i = 0; i < chars.size(); ++i) { out[i] = static_cast<std::byte>(static_cast<unsigned char>(chars[i])); }
  return out;
}
// Sorted rows are an invariant: an unsorted rewrite would detach a cell's art.
// Exterior grids must survive signed 12-bit encode and decode; an interior row must keep its grid zero or the measured layout is violated.
// A table edit that moves a chunk size or offset must fail closed instead of slicing past the file.
// A tiny chunk must stay tiny: the inflater must not allocate before it proves the stream complete.
// Regression: a hostile chunk count must fail on the table bound, not reserve gigabytes.
// Regression: a stream that inflates past the 64 KiB chunk cap must throw, not truncate.
// Regression: a huge XCRI count must fail on the size comparison, before any reserve.
// A tome edit that breaks the CRC or alignment must be flagged: the game would ignore or reject the tome, so the validator must flag it before release.
// Regression: a banner with no NUL must be rejected instead of reading past the image.
// Word pairs are an invariant: 8-byte pairs would split REFR ids from OC ids.
// Mesh/reference order is an invariant: the round trip pins the exact byte layout.
// A repair patch that stamps VISI without a tome must be broken: it falls back to individual references in game; staleness must be outdated, never broken.
// A precombined cell requires XCRI, a CDX row and every OC NIF; CSG is a per-plugin check only.
// Unchecked indexes require skips: no false missing-row or missing-tome verdicts.
// Detects: an issue code added to PrevisIssue without a name, which the panel would show as unknown; every code must have a name.
// Regression: native UVD writer must preserve magic, alignment, banner and CRC-32C.
// Regression: stamping PCMB/VISI/XCRI must round-trip through the CELL parser.
// Regression: bake must refuse sources that are not shipped-style _OC.NIF (Shared geom extra). Regression: interior STAT groups must be eligible for native precombine planning.
// Detects: a scripted or enable-parented reference must be refused and counted once, and linked, teleport, activate parent, base script and base material swap must still be planned.
// Regression: exterior cells must plan their own temporary STAT groups instead of being refused.
// Regression: each planned REFR must pair with its own group's OC id, or XCRI names the wrong mesh.
// Regression: placement bake must rewrite combined-record transforms inside compact Shared extra.
// Regression: a patched _OC must address the patch's own container, so the object takes the request's hash, offset and sphere.
inline std::vector<std::byte> synthetic_stat_nif(std::size_t extra_data = 0) {
  const fo4::nif::Transform moved{{7.0f, 8.0f, 9.0f}, {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 1.0f};
  nif_build::LightingFields fields;
  fields.texture_set = 4;
  fields.root_material = 2;
  auto stat_shape = nif_build::shape_with_refs("BSTriShape", 1, moved, nif_build::k_full, 16, -1, 3, 2,
                                               nif_build::triangle_vertices(), {0, 1, 2}, nif_build::k_triangle_sphere);
  std::vector<nif_build::Block> blocks;
  blocks.push_back(nif_build::named_node_block("NiNode", 0, fo4::nif::Transform{}, {1}));
  blocks.push_back({});
  blocks.push_back(nif_build::alpha_block(0x1234, 7));
  blocks.push_back(nif_build::full_lighting_shader_block(fields));
  blocks.push_back(nif_build::texture_set_record({"stat.dds"}));
  nif_build::Writer extra;
  extra.i32(2);
  extra.i32(1);
  std::vector<std::byte> extra_refs;
  for (std::size_t i = 0; i < extra_data; ++i) {
    blocks.push_back(nif_build::Block{"NiStringExtraData", extra.bytes()});
    const auto ref = static_cast<std::uint32_t>(blocks.size() - 1);
    for (std::size_t byte = 0; byte < 4; ++byte) extra_refs.push_back(static_cast<std::byte>((ref >> (8 * byte)) & 0xFFu));
  }
  stat_shape.data[4] = static_cast<std::byte>(extra_data);
  stat_shape.data.insert(stat_shape.data.begin() + 8, extra_refs.begin(), extra_refs.end());
  blocks[1] = std::move(stat_shape);
  return nif_build::build_nif({"StatRoot", "StatShape", "stat.bgsm"}, blocks, {0});
}
inline nif_build::Block shared_extra_block(std::uint32_t hash, std::uint32_t vertices, std::array<std::uint32_t, 3> triangles) {
  nif_build::Writer w;
  w.i32(-1);
  w.u64(5u);
  w.u32(1u);
  w.u32(1u);
  w.u64(0u);
  w.u32(1u);
  w.u32(hash);
  w.u32(0x500u);
  w.u32(vertices);
  w.u32(3u);
  std::uint32_t words = 0;
  for (const auto count : triangles) {
    w.u32(count);
    w.u32(words);
    words += 3u * count;
  }
  w.u32(1u);
  w.u32(0u);
  for (const float value : {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f}) { w.f32(value); }
  w.u64(5u);
  return nif_build::Block{"BSPackedCombinedSharedGeomDataExtra", w.bytes()};
}
inline nif_build::Block root_with_extras(const std::vector<std::int32_t>& extras, const std::vector<std::int32_t>& children) {
  nif_build::Writer w;
  w.i32(-1);
  w.u32(static_cast<std::uint32_t>(extras.size()));
  for (const auto extra : extras) w.i32(extra);
  w.i32(-1);
  w.u32(0);
  w.transform(fo4::nif::Transform{});
  w.i32(-1);
  w.u32(static_cast<std::uint32_t>(children.size()));
  for (const auto child : children) w.i32(child);
  return nif_build::Block{"NiNode", w.bytes()};
}
inline std::uint32_t u32_in(std::span<const std::byte> bytes, std::size_t at) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[at + i])) << (8 * i);
  return value;
}
inline std::span<const std::byte> block_bytes(const std::vector<std::byte>& image, const fo4::nif::NifFile& nif, std::size_t block) {
  return std::span<const std::byte>(image).subspan(nif.blocks()[block].offset, nif.blocks()[block].size);
}
// Constraint: detects: a graft that pastes the STAT shape block over the shell's, or reads the STAT's offsets with the shell's extra-data count (run with no and two STAT extras).
// Detects: an authoring path that only ever ran against a shipped oracle and skipped when the graft failed. The shell and STAT are synthetic, so the graft and the placement apply must both succeed here.
// Constraint: detects: a bake that writes the request's one container address into every Shared extra, so extras past the first address the wrong mesh.
// Constraint: a retail _OC carries one Shared extra per LOD shape, so baking into the first extra alone leaves the others naming the vanilla container.
}  // namespace test_previs_units_shared
