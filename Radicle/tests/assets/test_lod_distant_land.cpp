#include "fo4/environment/cell_view.hpp"
#include "fo4/environment/terrain.hpp"
#include "fo4/lod/distant_land.hpp"

#include "env_node_fixture.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using namespace fo4::test::envnode;
using capi_lod::vhgt;
using capi_lod::xclc;

std::vector<std::byte> vertex_colors() {
  std::vector<std::byte> out(fo4::env::k_land_vertices * 3);
  for (std::size_t index = 0; index < out.size(); ++index) out[index] = static_cast<std::byte>(index % 251);
  return out;
}

std::vector<Node> land_cell(std::uint32_t cell, std::uint32_t land, std::int32_t x, std::int32_t y, float offset,
                            bool colored) {
  std::vector<Sub> subs{{"VHGT", vhgt(offset)}};
  if (colored) subs.push_back({"VCLR", vertex_colors()});
  return {rec("CELL", cell, {{"XCLC", xclc(x, y)}}), grp(cell, 6, {grp(cell, 9, {rec("LAND", land, subs)})})};
}

fo4::env::Environment distant_environment() {
  auto cells = land_cell(0x802, 0x812, 0, 0, 10.0f, true);
  for (auto& node : land_cell(0x803, 0x813, 1, 0, 20.0f, false)) cells.push_back(std::move(node));
  cells.push_back(rec("CELL", 0x804, {{"XCLC", xclc(4, 4)}}));
  cells.push_back(grp(0x804, 6, {grp(0x804, 9, {rec("LAND", 0x814, {{"VHGT", std::vector<std::byte>(3)}})})}));
  const auto bytes = make_plugin({}, {top("WRLD", {rec("WRLD", 0x800, {{"EDID", zstring("TestWorld")}}),
                                                   grp(0x800, 1, {grp(0, 4, {grp(0, 5, std::move(cells))})})})});
  std::vector<fo4::Plugin> plugins;
  plugins.push_back(fo4::read_plugin(bytes, "Test.esp"));
  return fo4::env::Environment::from_plugins(std::move(plugins));
}

const fo4::FormKey k_world = fo4::FormKey::parse("000800:Test.esp");

std::size_t sample(const fo4::lod::DistantLandTile& tile, std::size_t x, std::size_t y) { return y * tile.side + x; }

std::size_t land_vertex(std::size_t x, std::size_t y) { return y * fo4::env::k_land_grid + x; }

}  // namespace

TEST(DistantLand, SamplesEveryEighthLandVertexIntoOneGridPerTile) {
  const auto env = distant_environment();
  const auto tile = fo4::lod::describe_distant_land_tile(env, k_world, 4, 0, 0);
  ASSERT_TRUE(tile.has_value());
  EXPECT_EQ(tile->side, 17u);
  EXPECT_EQ(tile->land_cells, 2u);
  EXPECT_EQ(tile->malformed_cells, 0u);
  ASSERT_EQ(tile->heights.size(), 17u * 17u);
  ASSERT_EQ(tile->colors.size(), 17u * 17u * 3u);

  const auto first = fo4::env::describe_cell_terrain(env, k_world, 0, 0, 1);
  const auto second = fo4::env::describe_cell_terrain(env, k_world, 1, 0, 1);
  ASSERT_TRUE(first.has_value());
  ASSERT_TRUE(second.has_value());
  EXPECT_FLOAT_EQ(tile->heights[sample(*tile, 0, 0)], first->heights.heights[land_vertex(0, 0)]);
  EXPECT_FLOAT_EQ(tile->heights[sample(*tile, 2, 3)], first->heights.heights[land_vertex(16, 24)]);
  EXPECT_FLOAT_EQ(tile->heights[sample(*tile, 6, 1)], second->heights.heights[land_vertex(16, 8)]);
  EXPECT_FLOAT_EQ(tile->heights[sample(*tile, 8, 4)], second->heights.heights[land_vertex(32, 32)]);
  EXPECT_TRUE(std::isnan(tile->heights[sample(*tile, 9, 0)]));
  EXPECT_TRUE(std::isnan(tile->heights[sample(*tile, 0, 5)]));

  const auto colors = vertex_colors();
  const auto colored = sample(*tile, 1, 2) * 3;
  const auto source = land_vertex(8, 16) * 3;
  EXPECT_EQ(tile->colors[colored], std::to_integer<std::uint8_t>(colors[source]));
  EXPECT_EQ(tile->colors[colored + 2], std::to_integer<std::uint8_t>(colors[source + 2]));
  EXPECT_EQ(tile->colors[sample(*tile, 7, 2) * 3], 255);

  EXPECT_EQ(tile->texture, "Textures\\Terrain\\TestWorld\\TestWorld.4.0.0.DDS");
}

TEST(DistantLand, AnswersNothingForATileWithoutLandOrAnUnsupportedLevel) {
  const auto env = distant_environment();
  EXPECT_FALSE(fo4::lod::describe_distant_land_tile(env, k_world, 4, 4, 0).has_value());
  EXPECT_FALSE(fo4::lod::describe_distant_land_tile(env, k_world, 3, 0, 0).has_value());
  EXPECT_FALSE(fo4::lod::describe_distant_land_tile(env, k_world, 16, 0, 0).has_value());
  const auto wide = fo4::lod::describe_distant_land_tile(env, k_world, 8, -4, 0);
  ASSERT_TRUE(wide.has_value());
  EXPECT_EQ(wide->side, 33u);
  EXPECT_EQ(wide->land_cells, 2u);
  EXPECT_EQ(wide->texture, "Textures\\Terrain\\TestWorld\\TestWorld.8.-4.0.DDS");
}

TEST(DistantLand, CountsBrokenLandInsteadOfReportingNoLand) {
  const auto env = distant_environment();
  const auto tile = fo4::lod::describe_distant_land_tile(env, k_world, 4, 4, 4);
  ASSERT_TRUE(tile.has_value());
  EXPECT_EQ(tile->land_cells, 0u);
  EXPECT_EQ(tile->malformed_cells, 1u);
}
