#include "fo4/environment/cell_view.hpp"
#include "fo4/environment/terrain.hpp"

#include "env_node_fixture.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/forms/land_edit.hpp"
#include "fo4/forms/placed_projectile.hpp"
#include "typed_record_testing.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace fo4::test::envnode;
using capi_lod::vhgt;
using capi_lod::xclc;

constexpr std::size_t k_quadrant_alpha_cells = fo4::env::k_land_alpha_grid * fo4::env::k_land_alpha_grid;

std::vector<std::byte> texture_layer(std::uint32_t ltex, std::uint8_t quadrant, std::uint16_t number) {
  fo4::test::ByteWriter out;
  out.u32(ltex);
  out.u8(quadrant);
  out.u8(0);
  out.u16(number);
  return out.bytes;
}

std::vector<std::byte> opaque_alpha(std::size_t cells) {
  fo4::test::ByteWriter out;
  for (std::size_t position = 0; position < cells; ++position) {
    out.u16(static_cast<std::uint16_t>(position));
    out.u16(0);
    out.f32(1.0f);
  }
  return out.bytes;
}

std::vector<Sub> land_layers() {
  std::vector<Sub> subs{{"VHGT", vhgt(10.0f)}};
  for (std::uint8_t quadrant = 0; quadrant < 4; ++quadrant) subs.push_back({"BTXT", texture_layer(0x820, quadrant, 0)});
  subs.push_back({"ATXT", texture_layer(0x822, 0, 0)});
  subs.push_back({"VTXT", opaque_alpha(k_quadrant_alpha_cells)});
  subs.push_back({"ATXT", texture_layer(0x824, 3, 0)});
  subs.push_back({"VTXT", opaque_alpha(100)});
  subs.push_back({"ATXT", texture_layer(0x826, 1, 0)});
  subs.push_back({"VTXT", opaque_alpha(10)});
  return subs;
}

fo4::env::Environment terrain_environment() {
  std::vector<Node> cells{rec("CELL", 0x802, {{"XCLC", xclc(0, 0)}}),
                          grp(0x802, 6, {grp(0x802, 9, {rec("LAND", 0x812, land_layers())})}),
                          rec("CELL", 0x803, {{"XCLC", xclc(2, 0)}}),
                          grp(0x803, 6, {grp(0x803, 9, {rec("LAND", 0x813, {{"VCLR", std::vector<std::byte>(9)}})})}),
                          rec("CELL", 0x804, {{"XCLC", xclc(3, 0)}}),
                          grp(0x804, 6, {grp(0x804, 9, {rec("LAND", 0x814, {{"VHGT", vhgt(5.0f)},
                                                                            {"VCLR", std::vector<std::byte>(9)}})})})};
  const auto bytes = make_plugin(
      {}, {top("LTEX", {rec("LTEX", 0x820, {{"TNAM", bytes_of({0x821})}}),
                        rec("LTEX", 0x822, {{"TNAM", bytes_of({0x823})}}),
                        rec("LTEX", 0x824, {{"TNAM", bytes_of({0x823})}}),
                        rec("LTEX", 0x826, {})}),
           top("TXST", {rec("TXST", 0x821, {{"TX00", zstring("landscape\\dirt01_d.dds")}}),
                        rec("TXST", 0x823, {{"TX00", zstring("landscape\\grass01_d.dds")}})}),
           top("WRLD", {rec("WRLD", 0x800, {{"EDID", zstring("TestWorld")}}),
                        grp(0x800, 1, {grp(0, 4, {grp(0, 5, std::move(cells))})})})});
  std::vector<fo4::Plugin> plugins;
  plugins.push_back(fo4::read_plugin(bytes, "Test.esp"));
  return fo4::env::Environment::from_plugins(std::move(plugins));
}

std::size_t vertex(std::size_t x, std::size_t y) { return y * fo4::env::k_land_grid + x; }

const fo4::FormKey k_world = fo4::FormKey::parse("000800:Test.esp");

}  // namespace

// Detects (invariant): terrain layers that keep a texture-less LTEX, split one diffuse path in two, or put a lighter layer first.
TEST(CellTerrain, MergesLayersByDiffusePathAndOrdersThemHeaviestFirst) {
  const auto env = terrain_environment();
  const auto terrain = fo4::env::describe_cell_terrain(env, k_world, 0, 0, 4);
  ASSERT_TRUE(terrain.has_value());
  EXPECT_EQ(terrain->cell, *fo4::env::find_cell_at_grid(env, k_world, 0, 0));
  EXPECT_FLOAT_EQ(terrain->heights.base, 10.0f);
  ASSERT_EQ(terrain->layers.size(), 2u);
  EXPECT_EQ(terrain->layers[0].diffuse, "landscape\\dirt01_d.dds");
  EXPECT_EQ(terrain->layers[1].diffuse, "landscape\\grass01_d.dds");
  EXPECT_FLOAT_EQ(terrain->layers[1].weights[vertex(0, 0)], 1.0f);
  EXPECT_FLOAT_EQ(terrain->layers[1].weights[vertex(32, 18)], 1.0f);
  EXPECT_FLOAT_EQ(terrain->layers[0].weights[vertex(32, 0)], 1.0f);
  EXPECT_FLOAT_EQ(terrain->layers[0].weights[vertex(32, 32)], 1.0f);
}

// Detects (invariant): layer weights that stop summing to one where a kept texture covers a vertex, or a lighter layer surviving the cap.
TEST(CellTerrain, KeepsWeightsSummingToOneWithinTheLayerCap) {
  const auto env = terrain_environment();
  const auto full = fo4::env::describe_cell_terrain(env, k_world, 0, 0, 4);
  ASSERT_TRUE(full.has_value());
  std::size_t uncovered = 0;
  for (std::size_t index = 0; index < fo4::env::k_land_vertices; ++index) {
    const float sum = full->layers[0].weights[index] + full->layers[1].weights[index];
    if (sum == 0.0f) {
      ++uncovered;
      continue;
    }
    EXPECT_NEAR(sum, 1.0f, 1e-5f) << index;
  }
  EXPECT_EQ(uncovered, 9u);
  const auto capped = fo4::env::describe_cell_terrain(env, k_world, 0, 0, 1);
  ASSERT_TRUE(capped.has_value());
  ASSERT_EQ(capped->layers.size(), 1u);
  EXPECT_EQ(capped->layers[0].diffuse, "landscape\\dirt01_d.dds");
  EXPECT_FLOAT_EQ(capped->layers[0].weights[vertex(16, 16)], 1.0f);
  EXPECT_FLOAT_EQ(capped->layers[0].weights[vertex(0, 0)], 0.0f);
}

// Detects (contract): a grid with no cell or no LAND answering with terrain instead of nothing.
TEST(CellTerrain, AnswersNothingWhereNoCellHasLand) {
  const auto env = terrain_environment();
  EXPECT_FALSE(fo4::env::describe_cell_terrain(env, k_world, 1, 0, 4).has_value());
}

TEST(CellTerrain, RefusesLandWithoutHeightsOrWithShortColours) {
  const auto env = terrain_environment();
  EXPECT_THROW((void)fo4::env::describe_cell_terrain(env, k_world, 2, 0, 4), fo4::env::WorldDecodeError);
  EXPECT_THROW((void)fo4::env::describe_cell_terrain(env, k_world, 3, 0, 4), fo4::env::WorldDecodeError);
}

namespace typed_land_water_screenshot {

namespace {

using fo4::test::typed_key;
using fo4::test::typed_link;
using fo4::test::typed_plugin;

std::vector<std::byte> bytes(std::initializer_list<int> values) {
  std::vector<std::byte> out;
  for (const int value : values) out.push_back(std::byte{static_cast<std::uint8_t>(value)});
  return out;
}

std::vector<fo4::Subrecord> only(const fo4::Record& record, std::initializer_list<const char*> signatures) {
  std::vector<fo4::Subrecord> out;
  for (const auto& sub : record.subrecords) {
    for (const auto* signature : signatures) {
      if (sub.signature == fo4::sig(signature)) out.push_back(sub);
    }
  }
  return out;
}

}  // namespace

TEST(LandHiresHeightfield, ReadsEveryMpcdInOrderAndReencodes) {
  const auto plugin = typed_plugin("LAND", {{"DATA", bytes({1, 0, 0, 0})},
                                            {"MPCD", bytes({1, 2, 3})},
                                            {"MPCD", bytes({})},
                                            {"MPCD", bytes({9, 8, 7, 6})}});
  const auto* land = fo4::find_record(plugin, typed_key());
  ASSERT_NE(land, nullptr);
  const auto payloads = fo4::forms::read_land_hires_heightfield(*land);
  ASSERT_EQ(payloads.size(), 3u);
  EXPECT_EQ(payloads[0].size(), 3u);
  EXPECT_TRUE(payloads[1].empty());
  EXPECT_EQ(payloads[2], bytes({9, 8, 7, 6}));
  EXPECT_EQ(fo4::test::first_difference_of(only(*land, {"MPCD"}), fo4::forms::encode_land_hires_heightfield(payloads)), "");
}

TEST(LandHiresHeightfield, LandWithoutMpcdIsEmptyAndOtherRecordsAreRefused) {
  const auto plugin = typed_plugin("LAND", {{"DATA", bytes({1, 0, 0, 0})}});
  EXPECT_TRUE(fo4::forms::read_land_hires_heightfield(*fo4::find_record(plugin, typed_key())).empty());
  const auto other = typed_plugin("STAT", {});
  EXPECT_THROW(fo4::forms::read_land_hires_heightfield(*fo4::find_record(other, typed_key())),
               fo4::forms::TypedRecordError);
}

TEST(WaterCurrent, DecodesReferenceAndCellEntriesWithUnknownTail) {
  const auto plugin = typed_plugin("REFR", {{"NAME", typed_link(0x801)},
                                            {"XCZR", typed_link(0x802)},
                                            {"XCZA", bytes({0, 0, 0, 0})},
                                            {"XCZC", typed_link(0x803)},
                                            {"XCZA", bytes({1, 2, 3, 4})},
                                            {"DATA", std::vector<std::byte>(24)}});
  const auto currents = fo4::forms::decode_water_currents(plugin, typed_key());
  ASSERT_EQ(currents.size(), 2u);
  EXPECT_EQ(currents[0].reference, fo4::FormKey::parse("000802:Patch.esp"));
  EXPECT_FALSE(currents[0].cell.has_value());
  EXPECT_EQ(currents[1].cell, fo4::FormKey::parse("000803:Patch.esp"));
  EXPECT_EQ(currents[1].unknown, bytes({1, 2, 3, 4}));
  const auto* refr = fo4::find_record(plugin, typed_key());
  EXPECT_EQ(fo4::test::first_difference_of(only(*refr, {"XCZR", "XCZC", "XCZA"}),
                                           fo4::forms::encode_water_currents(plugin, currents)),
            "");
}

TEST(WaterCurrent, EntryWithoutXczaAndStrayXczaStillRoundTrip) {
  const auto plugin = typed_plugin("REFR", {{"XCZA", bytes({5, 5, 5, 5})}, {"XCZR", typed_link(0x802)}});
  const auto currents = fo4::forms::decode_water_currents(plugin, typed_key());
  ASSERT_EQ(currents.size(), 2u);
  EXPECT_FALSE(currents[0].reference.has_value());
  EXPECT_TRUE(currents[0].unknown.has_value());
  EXPECT_FALSE(currents[1].unknown.has_value());
  const auto* refr = fo4::find_record(plugin, typed_key());
  EXPECT_EQ(fo4::test::first_difference_of(only(*refr, {"XCZR", "XCZA"}),
                                           fo4::forms::encode_water_currents(plugin, currents)),
            "");
}

TEST(WaterCurrent, RefusesShortLinkAndMissingRecord) {
  const auto plugin = typed_plugin("REFR", {{"XCZR", bytes({1, 2})}});
  EXPECT_THROW(fo4::forms::decode_water_currents(plugin, typed_key()), fo4::forms::TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_water_currents(plugin, fo4::FormKey::parse("000999:Patch.esp")),
               fo4::forms::TypedRecordError);
}

TEST(Tes4Screenshot, ExposesScrnBytesAndLeavesTheRecordUnchanged) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0F);
  hedr.u32(0);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "SCRN", bytes({0xDE, 0xAD, 0xBE, 0xEF, 1}));
  fo4::test::end_record(out, tes4);
  const auto plugin = fo4::read_plugin(out.bytes, "Shot.esp");
  ASSERT_TRUE(plugin.header.screenshot.has_value());
  EXPECT_EQ(*plugin.header.screenshot, bytes({0xDE, 0xAD, 0xBE, 0xEF, 1}));
  ASSERT_NE(fo4::find_subrecord(plugin.tes4, fo4::sig("SCRN")), nullptr);
}

TEST(Tes4Screenshot, AbsentScrnStaysEmpty) {
  const auto plugin = typed_plugin("STAT", {});
  EXPECT_FALSE(plugin.header.screenshot.has_value());
}

}  // namespace typed_land_water_screenshot
