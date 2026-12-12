#include "fo4/environment/cell_view.hpp"
#include "fo4/environment/world_heightmap.hpp"
#include "fo4/land/height_image.hpp"

#include "env_node_fixture.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <gtest/gtest.h>
#include <zlib.h>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace {

using namespace fo4::test::envnode;
using capi_lod::vhgt;
using capi_lod::xclc;

const fo4::FormKey k_world = fo4::FormKey::parse("000800:Test.esp");

std::vector<std::byte> world_bounds(float x, float y) {
  fo4::test::ByteWriter out;
  out.f32(x);
  out.f32(y);
  return out.bytes;
}

std::vector<std::byte> default_heights(float land, float water) {
  fo4::test::ByteWriter out;
  out.f32(land);
  out.f32(water);
  return out.bytes;
}

std::vector<std::byte> ramp_vhgt(float offset) {
  fo4::test::ByteWriter out;
  out.f32(offset);
  for (std::size_t row = 0; row < fo4::env::k_land_grid; ++row) {
    for (std::size_t column = 0; column < fo4::env::k_land_grid; ++column) out.u8(column == 0 ? 0 : 1);
  }
  out.u8(0);
  out.u8(0);
  out.u8(0);
  return out.bytes;
}

fo4::env::Environment world_environment() {
  std::vector<Node> cells{rec("CELL", 0x802, {{"XCLC", xclc(0, 0)}}),
                          grp(0x802, 6, {grp(0x802, 9, {rec("LAND", 0x812, {{"VHGT", vhgt(10.0f)}})})}),
                          rec("CELL", 0x803, {{"XCLC", xclc(1, 0)}}),
                          grp(0x803, 6, {grp(0x803, 9, {rec("LAND", 0x813, {{"VHGT", ramp_vhgt(10.0f)}})})}),
                          rec("CELL", 0x804, {{"XCLC", xclc(0, 1)}}),
                          rec("CELL", 0x805, {{"XCLC", xclc(1, 1)}}),
                          grp(0x805, 6, {grp(0x805, 9, {rec("LAND", 0x815, {{"VHGT", std::vector<std::byte>(12)}})})})};
  const auto bytes = make_plugin(
      {}, {top("WRLD", {rec("WRLD", 0x800, {{"EDID", zstring("TestWorld")},
                                            {"DNAM", default_heights(-200.0f, 0.0f)},
                                            {"NAM0", world_bounds(-100.0f, 10.0f)},
                                            {"NAM9", world_bounds(8000.0f, 4096.0f)}}),
                        grp(0x800, 1, {grp(0, 4, {grp(0, 5, std::move(cells))})})})});
  std::vector<fo4::Plugin> plugins;
  plugins.push_back(fo4::read_plugin(bytes, "Test.esp"));
  return fo4::env::Environment::from_plugins(std::move(plugins));
}

void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
  for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<std::uint8_t>(value >> shift));
}

void put_chunk(std::vector<std::uint8_t>& out, std::string_view type, const std::vector<std::uint8_t>& payload) {
  put_u32(out, static_cast<std::uint32_t>(payload.size()));
  const auto start = out.size();
  out.insert(out.end(), type.begin(), type.end());
  out.insert(out.end(), payload.begin(), payload.end());
  put_u32(out, static_cast<std::uint32_t>(crc32(0L, out.data() + start, static_cast<uInt>(out.size() - start))));
}

std::vector<std::uint8_t> grey8_png(std::uint32_t width, std::uint32_t height, const std::vector<std::uint8_t>& rows) {
  uLongf packed_size = compressBound(static_cast<uLong>(rows.size()));
  std::vector<std::uint8_t> packed(packed_size);
  compress2(packed.data(), &packed_size, rows.data(), static_cast<uLong>(rows.size()), Z_BEST_SPEED);
  packed.resize(packed_size);
  std::vector<std::uint8_t> header;
  put_u32(header, width);
  put_u32(header, height);
  header.insert(header.end(), {8, 0, 0, 0, 0});
  std::vector<std::uint8_t> png{137, 80, 78, 71, 13, 10, 26, 10};
  put_chunk(png, "IHDR", header);
  put_chunk(png, "IDAT", packed);
  put_chunk(png, "IEND", {});
  return png;
}

std::uint16_t sample_at(const fo4::land::HeightImage& image, std::size_t column, std::size_t row_from_south) {
  return image.samples[(image.height - 1 - row_from_south) * image.width + column];
}

}  // namespace

// Detects (invariant): heightmap files that lose samples, swap byte order, misread PNG filters or accept a RAW size that is not whole rows.
TEST(HeightImage, RoundTripsRawAndPngAndReadsFilteredEightBitPng) {
  fo4::land::HeightImage image{3, 2, {0, 1, 0x1234, 0xFFFF, 0x8000, 7}};
  for (const auto format : {fo4::land::HeightImageFormat::raw16, fo4::land::HeightImageFormat::png16}) {
    const auto bytes = fo4::land::encode_height_image(image, format);
    const auto decoded = fo4::land::decode_height_image(bytes, format, format == fo4::land::HeightImageFormat::raw16 ? 3 : 0);
    ASSERT_TRUE(decoded.image.has_value()) << decoded.error;
    EXPECT_EQ(decoded.image->width, 3u);
    EXPECT_EQ(decoded.image->height, 2u);
    EXPECT_EQ(decoded.image->samples, image.samples);
  }
  const auto raw = fo4::land::encode_height_image(image, fo4::land::HeightImageFormat::raw16);
  EXPECT_EQ(raw[4], std::uint8_t{0x34});
  EXPECT_EQ(raw[5], std::uint8_t{0x12});
  EXPECT_FALSE(fo4::land::decode_height_image(raw, fo4::land::HeightImageFormat::raw16).image.has_value());
  EXPECT_FALSE(fo4::land::decode_height_image(raw, fo4::land::HeightImageFormat::raw16, 4).image.has_value());
  EXPECT_FALSE(fo4::land::decode_height_image(raw, fo4::land::HeightImageFormat::png16).image.has_value());

  const auto filtered = fo4::land::decode_height_image(
      grey8_png(2, 4, {1, 10, 5, 2, 1, 2, 3, 4, 6, 4, 1, 1}), fo4::land::HeightImageFormat::png16);
  ASSERT_TRUE(filtered.image.has_value()) << filtered.error;
  const std::vector<std::uint16_t> widened{10 * 257, 15 * 257, 11 * 257, 17 * 257, 9 * 257, 19 * 257, 10 * 257, 20 * 257};
  EXPECT_EQ(filtered.image->samples, widened);

  EXPECT_EQ(fo4::land::height_image_format_for("C:/maps/World.PNG"), fo4::land::HeightImageFormat::png16);
  EXPECT_EQ(fo4::land::height_image_format_for("world.r16"), fo4::land::HeightImageFormat::raw16);
  EXPECT_FALSE(fo4::land::height_image_format_for("world.tif").has_value());
}

// Detects (invariant): cell ranges that accept images that are not whole cells, or worldspace bounds read as cells instead of world units.
TEST(WorldHeightmap, MapsImageSizesAndWorldBoundsToCellRanges) {
  EXPECT_EQ(fo4::env::heightmap_range_for_image(65, 33, -3, 4), (fo4::env::HeightmapCellRange{-3, 4, -2, 4}));
  EXPECT_FALSE(fo4::env::heightmap_range_for_image(64, 33, 0, 0).has_value());
  EXPECT_FALSE(fo4::env::heightmap_range_for_image(33 + 32 * 256, 33, 0, 0).has_value());
  EXPECT_FALSE(fo4::env::heightmap_range_valid({0, 0, -1, 0}));
  EXPECT_FALSE(fo4::env::heightmap_range_valid({0, 0, 256, 0}));

  const auto env = world_environment();
  EXPECT_EQ(fo4::env::worldspace_cell_range(env, k_world), (fo4::env::HeightmapCellRange{-1, 0, 1, 1}));
}

// Detects (invariant): exports that put north at the bottom, drop a cell's heights, fill a missing cell with zero instead of the default land height, or plan writes for an unedited file.
TEST(WorldHeightmap, ExportsWithNorthUpAndAnUneditedImportPlansNothing) {
  const auto env = world_environment();
  const fo4::env::HeightmapCellRange range{0, 0, 1, 1};
  const auto exported = fo4::env::export_world_heightmap(env, k_world, range);
  ASSERT_EQ(exported.image.width, 65u);
  ASSERT_EQ(exported.image.height, 65u);
  EXPECT_EQ(exported.cells_with_land, 2u);
  EXPECT_EQ(exported.cells_without_land, 2u);
  EXPECT_EQ(exported.malformed_cells, 1u);
  EXPECT_FLOAT_EQ(exported.lowest, -200.0f);
  EXPECT_FLOAT_EQ(exported.scale.offset, -200.0f);
  EXPECT_FLOAT_EQ(exported.scale.scale, 8.0f);
  EXPECT_EQ(exported.clipped_samples, 0u);
  EXPECT_EQ(sample_at(exported.image, 0, 0), 35u);
  EXPECT_EQ(sample_at(exported.image, 33, 0), 36u);
  EXPECT_EQ(sample_at(exported.image, 64, 32), 67u);
  EXPECT_EQ(sample_at(exported.image, 10, 40), 0u);

  const auto plan = fo4::env::plan_world_heightmap_import(env, k_world, exported.image, 0, 0, exported.scale);
  EXPECT_EQ(plan.range, range);
  EXPECT_TRUE(plan.changed.empty());
  EXPECT_EQ(plan.unchanged, 2u);
  EXPECT_EQ(plan.without_land, 1u);
  EXPECT_EQ(plan.malformed, 1u);
}

// Detects (invariant): imports that write the wrong cell, read heights upside down, or miss a raised vertex.
TEST(WorldHeightmap, ImportPlansOnlyTheCellsAnEditTouches) {
  const auto env = world_environment();
  auto exported = fo4::env::export_world_heightmap(env, k_world, {0, 0, 1, 0});
  ASSERT_EQ(exported.image.height, 33u);
  exported.image.samples[(33 - 1 - 5) * exported.image.width + 40] += 25;
  const auto plan = fo4::env::plan_world_heightmap_import(env, k_world, exported.image, 0, 0, exported.scale);
  ASSERT_EQ(plan.changed.size(), 1u);
  EXPECT_EQ(plan.unchanged, 1u);
  const auto& cell = plan.changed[0];
  EXPECT_EQ(cell.grid_x, 1);
  EXPECT_EQ(cell.grid_y, 0);
  EXPECT_EQ(cell.cell, fo4::FormKey::parse("000803:Test.esp"));
  EXPECT_FLOAT_EQ(cell.largest_change, 200.0f);
  EXPECT_FLOAT_EQ(cell.heights[5 * fo4::env::k_land_grid + 8], 80.0f + 8.0f * 8.0f + 200.0f);

  EXPECT_THROW(fo4::env::plan_world_heightmap_import(env, k_world, fo4::land::HeightImage{2, 1, {0, 0}}, 0, 0, {}),
               std::invalid_argument);
}
