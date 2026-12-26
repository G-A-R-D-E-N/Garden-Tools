#include "fo4/lod/object_options.hpp"

#include "env_node_fixture.hpp"
#include "fo4/c_api_lod.h"
#include "fo4/lod/lod_surface.hpp"
#include "fo4/lod/mesh_geometry.hpp"
#include "fo4/lod/object_candidates.hpp"
#include "fo4/lod/object_tile.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/nif_write.hpp"
#include "fo4/texture/dds.hpp"

#include "../../src/lod/object_tile_group.hpp"
#include "lod_object_fixture.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace fo4::test::lodtile;
using fo4::lod::ObjectLodOptions;
using Change = std::function<void(ObjectLodOptions&)>;

fo4::lod::ObjectTileVertex vertex_at(float x, float y) {
  fo4::lod::ObjectTileVertex value;
  value.x = x;
  value.y = y;
  value.u = x / 512.0f;
  value.v = y / 512.0f;
  value.nz = 1.0f;
  value.tx = 1.0f;
  return value;
}

fo4::lod::ObjectTileShape shape_named(const std::string& name) {
  fo4::lod::ObjectTileShape shape;
  shape.name = name;
  shape.material = "Materials\\Landscape\\Dirt.BGSM";
  shape.vertices = {vertex_at(0.0f, 0.0f), vertex_at(128.0f, 0.0f), vertex_at(0.0f, 128.0f)};
  shape.triangles = {0, 2, 1};
  shape.bound = {64.0f, 64.0f, 0.0f, 90.0f};
  shape.extents = {64.0f, 64.0f, 0.0f};
  return shape;
}

fo4::lod::ObjectTile tile_of(std::vector<fo4::lod::ObjectTileShape> shapes) {
  fo4::lod::ObjectTile tile;
  tile.level = 8;
  tile.shapes = std::move(shapes);
  tile.objects = 1;
  tile.meshes = 1;
  return tile;
}

std::vector<std::byte> bytes_of(const fo4::lod::ObjectTile& tile, const ObjectLodOptions& options = {}) {
  return fo4::lod::write_object_bto(tile, "TestWorld", options);
}

fo4::nif::NifFile written(const fo4::lod::ObjectTile& tile, const ObjectLodOptions& options = {}) {
  return fo4::nif::read_nif(bytes_of(tile, options));
}

std::uint32_t alpha_block_of(const fo4::nif::NifFile& nif) {
  const auto group = group_blocks(nif).at(0);
  return static_cast<std::uint32_t>(read_i32(nif, group.shape, 96 + group.shift));
}

std::string alpha_threshold_hex(const fo4::nif::NifFile& nif) { return hex_of(nif, alpha_block_of(nif), 14, 1); }

std::uint64_t descriptor_of(const fo4::nif::NifFile& nif) {
  const auto group = group_blocks(nif).at(0);
  return read_u64(nif, group.shape, 100 + group.shift);
}

fo4::lod::LodObjectCandidate candidate_at_origin() {
  fo4::lod::LodObjectCandidate candidate;
  candidate.position = {0.0f, 0.0f, 0.0f};
  candidate.scale = 1.0f;
  return candidate;
}

fo4::nif::NifFile obj_mesh(const char* text) {
  fo4::nif::ImportOptions options;
  return fo4::nif::read_nif(fo4::nif::import_obj(text, options));
}

}  // namespace

// Detects (invariant): an out-of-range option accepted, or an option left out of the ledger digest.
TEST(LodObjectOptions, ValidatesEveryFieldAndHashesEveryFieldIntoTheDigest) {
  const ObjectLodOptions defaults;
  EXPECT_TRUE(fo4::lod::validate_object_options(defaults).empty());
  EXPECT_EQ(defaults.atlas_width, 4096);
  EXPECT_EQ(defaults.atlas_height, 4096);
  EXPECT_EQ(defaults.max_texture_size, 512);
  EXPECT_EQ(defaults.diffuse_format, fo4::lod::ObjectAtlasFormat::dxt5);
  EXPECT_EQ(defaults.normal_format, fo4::lod::ObjectAtlasFormat::bc5);
  EXPECT_EQ(defaults.specular_format, fo4::lod::ObjectAtlasFormat::bc5);
  EXPECT_EQ(defaults.default_alpha_threshold, 128);
  EXPECT_FLOAT_EQ(defaults.uv_range, 1.1f);

  const std::vector<std::pair<const char*, Change>> refused{
      {"width not a power of two", [](ObjectLodOptions& o) { o.atlas_width = 1000; }},
      {"width too small", [](ObjectLodOptions& o) { o.atlas_width = 128; }},
      {"height too large", [](ObjectLodOptions& o) { o.atlas_height = 16384; }},
      {"texture size too large", [](ObjectLodOptions& o) { o.max_texture_size = 4096; }},
      {"texture size not a power of two", [](ObjectLodOptions& o) { o.max_texture_size = 100; }},
      {"unknown diffuse format", [](ObjectLodOptions& o) { o.diffuse_format = static_cast<fo4::lod::ObjectAtlasFormat>(8); }},
      {"unknown normal format", [](ObjectLodOptions& o) { o.normal_format = static_cast<fo4::lod::ObjectAtlasFormat>(200); }},
      {"unknown specular format", [](ObjectLodOptions& o) { o.specular_format = static_cast<fo4::lod::ObjectAtlasFormat>(9); }},
      {"threshold below range", [](ObjectLodOptions& o) { o.default_alpha_threshold = -1; }},
      {"threshold above range", [](ObjectLodOptions& o) { o.default_alpha_threshold = 256; }},
      {"uv range below 1", [](ObjectLodOptions& o) { o.uv_range = 0.9f; }},
      {"uv range above 10", [](ObjectLodOptions& o) { o.uv_range = 10.5f; }},
      {"uv range not finite", [](ObjectLodOptions& o) { o.uv_range = std::numeric_limits<float>::quiet_NaN(); }},
      {"brightness below range", [](ObjectLodOptions& o) { o.brightness = -31; }},
      {"brightness above range", [](ObjectLodOptions& o) { o.brightness = 31; }},
  };
  for (const auto& [name, change] : refused) {
    auto bad = defaults;
    change(bad);
    EXPECT_FALSE(fo4::lod::validate_object_options(bad).empty()) << name;
  }

  const std::vector<std::pair<const char*, Change>> changed{
      {"atlas width", [](ObjectLodOptions& o) { o.atlas_width = 2048; }},
      {"atlas height", [](ObjectLodOptions& o) { o.atlas_height = 2048; }},
      {"max texture size", [](ObjectLodOptions& o) { o.max_texture_size = 256; }},
      {"diffuse format", [](ObjectLodOptions& o) { o.diffuse_format = fo4::lod::ObjectAtlasFormat::dxt1; }},
      {"normal format", [](ObjectLodOptions& o) { o.normal_format = fo4::lod::ObjectAtlasFormat::dxt5; }},
      {"specular format", [](ObjectLodOptions& o) { o.specular_format = fo4::lod::ObjectAtlasFormat::bc4; }},
      {"default alpha threshold", [](ObjectLodOptions& o) { o.default_alpha_threshold = 100; }},
      {"source alpha threshold", [](ObjectLodOptions& o) { o.use_source_alpha_threshold = true; }},
      {"no tangents", [](ObjectLodOptions& o) { o.no_tangents = true; }},
      {"no vertex colors", [](ObjectLodOptions& o) { o.no_vertex_colors = true; }},
      {"backlight power", [](ObjectLodOptions& o) { o.use_backlight_power = true; }},
      {"uv range", [](ObjectLodOptions& o) { o.uv_range = 2.0f; }},
      {"brightness", [](ObjectLodOptions& o) { o.brightness = 3; }},
  };
  const auto base = fo4::lod::object_options_digest(defaults);
  EXPECT_EQ(base, fo4::lod::object_options_digest(ObjectLodOptions{}));
  EXPECT_EQ(fo4::lod::object_options_input(defaults).path, "lod-object-options");
  for (const auto& [name, change] : changed) {
    auto other = defaults;
    change(other);
    EXPECT_TRUE(fo4::lod::validate_object_options(other).empty()) << name;
    EXPECT_NE(fo4::lod::object_options_digest(other), base) << name;
    EXPECT_NE(fo4::lod::object_options_input(other).digest, fo4::lod::object_options_input(defaults).digest) << name;
  }
}

// Detects (invariant): the default alpha threshold not reaching the NiAlphaProperty, or a per-shape value ignored.
TEST(LodObjectOptions, WritesTheDefaultAlphaThresholdAndAPerShapeSourceThreshold) {
  EXPECT_EQ(alpha_threshold_hex(written(tile_of({shape_named("obj-at")}))), "80");

  ObjectLodOptions lowered;
  lowered.default_alpha_threshold = 60;
  EXPECT_EQ(alpha_threshold_hex(written(tile_of({shape_named("obj-at")}), lowered)), "3c");

  auto sourced = shape_named("obj-at");
  sourced.alpha_threshold = 200;
  EXPECT_EQ(alpha_threshold_hex(written(tile_of({sourced}), lowered)), "c8");
}

// Detects (invariant): the source backlight power not written into the lighting shader.
TEST(LodObjectOptions, WritesTheSourceBacklightPowerIntoTheShader) {
  const auto plain_nif = written(tile_of({shape_named("obj")}));
  const auto plain_shader = fo4::nif::read_lighting_shader(plain_nif, group_blocks(plain_nif).at(0).shader);
  EXPECT_TRUE(plain_shader.has_backlight);
  EXPECT_FLOAT_EQ(plain_shader.backlight_power, 0.0f);

  auto lit = shape_named("obj");
  lit.backlight_power = 2.5f;
  const auto lit_nif = written(tile_of({lit}));
  const auto lit_shader = fo4::nif::read_lighting_shader(lit_nif, group_blocks(lit_nif).at(0).shader);
  EXPECT_TRUE(lit_shader.has_backlight);
  EXPECT_FLOAT_EQ(lit_shader.backlight_power, 2.5f);
}

// Detects (invariant): the vertex descriptor and stride not following the tangent and colour options.
TEST(LodObjectOptions, DropsTangentsAndVertexColoursFromTheVertexLayoutWhenAsked) {
  auto coloured = shape_named("obj");
  coloured.vertices[1].color = {255, 0, 0, 255};

  ObjectLodOptions no_tangents;
  no_tangents.no_tangents = true;
  ObjectLodOptions no_colours;
  no_colours.no_vertex_colors = true;

  EXPECT_EQ(descriptor_of(written(tile_of({shape_named("obj")}))), 0x1b00000430205ULL);
  EXPECT_EQ(descriptor_of(written(tile_of({shape_named("obj")}), no_tangents)), 0xb00000030204ULL);
  EXPECT_EQ(descriptor_of(written(tile_of({coloured}))), 0x3b00005430206ULL);
  EXPECT_EQ(descriptor_of(written(tile_of({coloured}), no_colours)), 0x1b00000430205ULL);
  EXPECT_EQ(descriptor_of(written(tile_of({coloured}), no_tangents)), 0x2b00004030205ULL);

  const auto full = bytes_of(tile_of({shape_named("obj")}));
  const auto slim = bytes_of(tile_of({shape_named("obj")}), no_tangents);
  EXPECT_EQ(full.size() - slim.size(), 3u * 4u);
}

// Detects (invariant): a source colour read when it must be ignored, or lost when it must be kept.
TEST(LodObjectOptions, ReadsSourceVertexColoursUnlessTheyAreSwitchedOff) {
  const auto mesh = synthetic_mesh();
  auto shapes = fo4::nif::read_shapes(mesh);
  ASSERT_EQ(shapes.size(), 1u);
  auto& source = shapes[0];
  source.colors.assign(source.verts.size() / 3 * 4, 0.0f);
  for (std::size_t index = 0; index < source.colors.size(); index += 4) {
    source.colors[index] = 1.0f;
    source.colors[index + 3] = 1.0f;
  }

  fo4::lod::ObjectTile kept;
  kept.level = 8;
  fo4::lod::append_lod_object(kept, mesh, source, candidate_at_origin(), {8, 0, 0});
  ASSERT_EQ(kept.shapes.size(), 1u);
  ASSERT_FALSE(kept.shapes[0].vertices.empty());
  for (const auto& vertex : kept.shapes[0].vertices) {
    EXPECT_EQ(vertex.color, (std::array<std::uint8_t, 4>{255, 0, 0, 255}));
  }

  ObjectLodOptions off;
  off.no_vertex_colors = true;
  fo4::lod::ObjectTile dropped;
  dropped.level = 8;
  fo4::lod::append_lod_object(dropped, mesh, source, candidate_at_origin(), {8, 0, 0, nullptr, off});
  ASSERT_EQ(dropped.shapes.size(), 1u);
  for (const auto& vertex : dropped.shapes[0].vertices) {
    EXPECT_EQ(vertex.color, (std::array<std::uint8_t, 4>{255, 255, 255, 255}));
  }
}

// Detects (invariant): the source alpha threshold or backlight power entering the group key while their option is off.
TEST(LodObjectOptions, SourceValuesEnterTheGroupKeyOnlyWhileTheirOptionIsOn) {
  using fo4::lod::tile_group::TileGroupKey;
  fo4::lod::MeshMaterial material;
  material.alpha_threshold = 77;
  material.backlight_power = 1.5f;

  TileGroupKey alpha_key;
  alpha_key.alpha = true;
  fo4::lod::tile_group::apply_source_values(alpha_key, material, ObjectLodOptions{});
  EXPECT_EQ(alpha_key.alpha_threshold, -1);
  EXPECT_FLOAT_EQ(alpha_key.backlight_power, 0.0f);

  ObjectLodOptions on;
  on.use_source_alpha_threshold = true;
  on.use_backlight_power = true;
  fo4::lod::tile_group::apply_source_values(alpha_key, material, on);
  EXPECT_EQ(alpha_key.alpha_threshold, 77);
  EXPECT_FLOAT_EQ(alpha_key.backlight_power, 1.5f);

  TileGroupKey opaque_key;
  fo4::lod::tile_group::apply_source_values(opaque_key, material, on);
  EXPECT_EQ(opaque_key.alpha_threshold, -1);
  EXPECT_FLOAT_EQ(opaque_key.backlight_power, 1.5f);

  material.backlight_power = std::numeric_limits<float>::quiet_NaN();
  TileGroupKey broken;
  fo4::lod::tile_group::apply_source_values(broken, material, on);
  EXPECT_FLOAT_EQ(broken.backlight_power, 0.0f);

  TileGroupKey unnamed;
  unnamed.alpha = true;
  fo4::lod::tile_group::apply_source_values(unnamed, fo4::lod::MeshMaterial{}, on);
  EXPECT_EQ(unnamed.alpha_threshold, -1);
}

// Detects (invariant): the UV range not deciding whether a mesh counts as tiled.
TEST(LodObjectOptions, TheUvRangeDecidesWhichMeshesCountAsTiled) {
  fo4::nif::Shape shape;
  shape.uvs = {0.1f, 0.1f, 1.05f, 0.1f, 0.1f, 0.9f};
  const auto inside = fo4::lod::tile_group::uv_window_of(shape, 1.1f);
  EXPECT_EQ(inside.repeat, (std::array<std::int32_t, 2>{1, 1}));
  EXPECT_FALSE(inside.clamped);
  EXPECT_EQ(fo4::lod::tile_group::uv_window_of(shape, 1.0f).repeat[0], 2);

  fo4::nif::Shape far;
  far.uvs = {0.1f, 0.1f, 2.9f, 0.1f, 0.1f, 0.9f};
  EXPECT_EQ(fo4::lod::tile_group::uv_window_of(far, 1.1f).repeat[0], 3);
  EXPECT_EQ(fo4::lod::tile_group::uv_window_of(far, 4.0f).repeat, (std::array<std::int32_t, 2>{1, 1}));

  const auto mesh = obj_mesh(
      "v 0 0 0\nv 128 0 0\nv 0 128 0\nvt 0.1 0.1\nvt 1.05 0.1\nvt 0.1 0.9\nvn 0 0 1\nf 1/1/1 2/2/1 3/3/1\n");
  const auto shapes = fo4::nif::read_shapes(mesh);
  ASSERT_EQ(shapes.size(), 1u);
  fo4::lod::ObjectTile wide;
  wide.level = 8;
  fo4::lod::append_lod_object(wide, mesh, shapes[0], candidate_at_origin(), {8, 0, 0});
  ObjectLodOptions strict;
  strict.uv_range = 1.0f;
  fo4::lod::ObjectTile narrow;
  narrow.level = 8;
  fo4::lod::append_lod_object(narrow, mesh, shapes[0], candidate_at_origin(), {8, 0, 0, nullptr, strict});
  ASSERT_EQ(wide.shapes.size(), 1u);
  ASSERT_EQ(narrow.shapes.size(), 1u);
  EXPECT_EQ(wide.shapes[0].uv_repeat, (std::array<std::int32_t, 2>{1, 1}));
  EXPECT_EQ(narrow.shapes[0].uv_repeat[0], 2);

  fo4::nif::Shape negative;
  negative.uvs = {-0.9f, -0.8f, -0.1f, -0.8f, -0.9f, -0.2f};
  const auto neg_window = fo4::lod::tile_group::uv_window_of(negative, 1.1f);
  EXPECT_EQ(neg_window.repeat, (std::array<std::int32_t, 2>{1, 1}));
  EXPECT_FALSE(neg_window.clamped);
  EXPECT_FLOAT_EQ(neg_window.origin[0], -1.0f);
  EXPECT_FLOAT_EQ(neg_window.origin[1], -1.0f);

  const auto neg_mesh = obj_mesh(
      "v 0 0 0\nv 128 0 0\nv 0 128 0\nvt 0.1 0.1\nvt 0.9 0.1\nvt 0.1 0.9\nvn 0 0 1\nf 1/1/1 2/2/1 3/3/1\n");
  auto neg_shapes = fo4::nif::read_shapes(neg_mesh);
  ASSERT_EQ(neg_shapes.size(), 1u);
  neg_shapes[0].uvs = {-0.9f, -0.8f, -0.1f, -0.8f, -0.9f, -0.2f};
  fo4::lod::ObjectTile neg_tile;
  neg_tile.level = 8;
  fo4::lod::append_lod_object(neg_tile, neg_mesh, neg_shapes[0], candidate_at_origin(), {8, 0, 0});
  ASSERT_EQ(neg_tile.shapes.size(), 1u);
  EXPECT_EQ(neg_tile.shapes[0].uv_repeat, (std::array<std::int32_t, 2>{1, 1}));
  ASSERT_EQ(neg_tile.shapes[0].vertices.size(), 3u);
  EXPECT_NEAR(neg_tile.shapes[0].vertices[0].u, 0.1f, 1e-4f);
  EXPECT_NEAR(neg_tile.shapes[0].vertices[0].v, 0.2f, 1e-4f);
  EXPECT_NEAR(neg_tile.shapes[0].vertices[1].u, 0.9f, 1e-4f);
  EXPECT_NEAR(neg_tile.shapes[0].vertices[2].v, 0.8f, 1e-4f);
}

// Detects (invariant): a BC2 or punch-through BC1 block written wrongly, so a transparent texel turns opaque.
TEST(LodObjectOptions, EncodesExplicitAlphaAndPunchThroughBlocks) {
  std::vector<std::uint8_t> rgba(4 * 4 * 4, 255);
  for (std::size_t texel = 0; texel < 16; ++texel) {
    rgba[texel * 4] = texel % 2 == 0 ? 255 : 0;
    rgba[texel * 4 + 1] = 0;
    rgba[texel * 4 + 2] = texel % 2 == 0 ? 0 : 255;
  }
  rgba[3] = 0;

  const auto opaque = fo4::texture::encode_bc1(rgba, 4, 4);
  ASSERT_EQ(opaque.size(), 8u);
  const auto word = [](const std::vector<std::uint8_t>& block, std::size_t at) {
    return static_cast<std::uint16_t>(block[at] | (block[at + 1] << 8));
  };
  EXPECT_GT(word(opaque, 0), word(opaque, 2));

  const auto punched = fo4::texture::encode_bc1(rgba, 4, 4, 128);
  ASSERT_EQ(punched.size(), 8u);
  EXPECT_LE(word(punched, 0), word(punched, 2));
  EXPECT_EQ(punched[4] & 0x03, 3);

  const auto explicit_alpha = fo4::texture::encode_bc2(rgba, 4, 4);
  ASSERT_EQ(explicit_alpha.size(), 16u);
  EXPECT_EQ(explicit_alpha[0] & 0x0F, 0);
  EXPECT_EQ(explicit_alpha[0] >> 4, 15);
  EXPECT_EQ(explicit_alpha[1], 0xFF);
}

// Detects (invariant): relayout publishing new atlas maps while a tile with missing meshes retains its old BTO.
TEST(LodObjectOptions, RefusesRelayoutWhenRetainedBtoHasMissingMeshes) {
  using namespace fo4::test::envnode::capi_lod;
  const Fixture fixture;
  object_lod_prepare(fixture);

  radicle_lod* lod = nullptr;
  ASSERT_EQ(radicle_lod_open(fixture.plugin_paths.c_str(), fixture.data_dir.c_str(), "", &lod), RADICLE_STATUS_OK);
  uint8_t* report = nullptr;
  size_t report_size = 0;
  uint8_t* ledger = nullptr;
  size_t ledger_size = 0;
  ASSERT_EQ(radicle_lod_generate_json(lod, "", 1, &report, &report_size, &ledger, &ledger_size), RADICLE_STATUS_OK);
  const auto initial_ledger = text_of(ledger, ledger_size);
  release(report);
  release(ledger);

  // Remove only the level-4 LOD mesh so other levels remain readable and trigger an atlas relayout.
  std::error_code ec;
  ASSERT_TRUE(std::filesystem::remove(fixture.root / "Meshes" / "lod4.nif", ec));
  ASSERT_FALSE(ec);

  // Trigger an object-stage relayout by dropping the recorded layout hash and changing an atlas option.
  std::string relayout_ledger;
  for (std::size_t pos = 0; pos < initial_ledger.size();) {
    const auto nl = initial_ledger.find('\n', pos);
    const auto end = nl == std::string::npos ? initial_ledger.size() : nl + 1;
    const auto line = initial_ledger.substr(pos, end - pos);
    if (line.find("|atlas|layout") == std::string::npos) relayout_ledger += line;
    pos = end;
  }
  ASSERT_NE(relayout_ledger, initial_ledger);
  radicle_lod_options options{};
  ASSERT_EQ(radicle_lod_options_defaults(&options), RADICLE_STATUS_OK);
  options.atlas_width = 2048;
  options.default_alpha_threshold = 64;
  ASSERT_EQ(radicle_lod_set_options(lod, &options), RADICLE_STATUS_OK);

  report = nullptr;
  report_size = 0;
  ledger = nullptr;
  ledger_size = 0;
  ASSERT_EQ(radicle_lod_generate_json(lod, relayout_ledger.c_str(), 1, &report, &report_size, &ledger, &ledger_size),
            RADICLE_STATUS_OK);
  const auto relayout_report = text_of(report, report_size);
  release(report);
  release(ledger);
  radicle_lod_destroy(lod);

  const auto tile_pos = relayout_report.find("\"level\":4,\"x\":0,\"y\":0");
  ASSERT_NE(tile_pos, std::string::npos) << relayout_report;
  const auto tile_end = relayout_report.find('}', tile_pos);
  ASSERT_NE(tile_end, std::string::npos) << relayout_report;
  const auto tile_json = relayout_report.substr(tile_pos, tile_end - tile_pos + 1);
  EXPECT_NE(tile_json.find("\"status\":\"failed\""), std::string::npos) << tile_json;
  EXPECT_NE(tile_json.find("object tile has missing meshes and must retain its previous BTO during relayout"),
            std::string::npos)
      << tile_json;
}
