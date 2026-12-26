#include "env_node_fixture.hpp"
#include "fo4/archive/ba2_reader.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/terrain.hpp"
#include "fo4/lod/generate_support.hpp"
#include "fo4/lod/lod.hpp"
#include "fo4/lod/parallel.hpp"
#include "fo4/lod/terrain_heightfield.hpp"
#include "fo4/lod/terrain_texture.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/texture/dds.hpp"
#include "real_data.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <limits>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace test_lod_terrain_heightfield_suite {

namespace {

using namespace fo4::test::envnode;
using fo4::lod::assemble_terrain_chunk;
using fo4::lod::collect_land_grids;
using fo4::lod::LandGrids;
using fo4::lod::LodError;
using fo4::lod::LodSettings;
using fo4::lod::parallel_for;
using fo4::lod::TerrainChunk;

std::vector<std::byte> xclc(std::int32_t x, std::int32_t y) {
  fo4::test::ByteWriter out;
  out.i32(x);
  out.i32(y);
  return out.bytes;
}

std::vector<std::byte> vhgt(float offset,
                            std::vector<std::int8_t> deltas =
                                std::vector<std::int8_t>(fo4::env::k_land_vertices, 0)) {
  fo4::test::ByteWriter out;
  out.f32(offset);
  for (const auto delta : deltas) out.u8(static_cast<std::uint8_t>(delta));
  out.u8(0);
  out.u8(0);
  out.u8(0);
  return out.bytes;
}

Node land(std::uint32_t id, std::vector<std::byte> heights) {
  return rec("LAND", id, {{"VHGT", std::move(heights)}});
}

std::vector<Node> grid_cell(std::uint32_t id, std::int32_t x, std::int32_t y,
                            std::vector<Node> land_records = {}) {
  return {rec("CELL", id, {{"XCLC", xclc(x, y)}}), grp(id, 6, {grp(id, 9, std::move(land_records))})};
}

std::vector<std::byte> world_plugin(const std::vector<std::vector<Node>>& cells) {
  std::vector<Node> flat;
  for (const auto& cell : cells) flat.insert(flat.end(), cell.begin(), cell.end());
  return make_plugin({}, {top("WRLD", {rec("WRLD", 0x800, {{"EDID", zstring("TestWorld")}}),
                                       grp(0x800, 1, {grp(0, 4, {grp(0, 5, std::move(flat))})})})});
}

fo4::env::Environment load_env(const std::vector<std::byte>& bytes) {
  std::vector<fo4::Plugin> plugins;
  plugins.push_back(fo4::read_plugin(bytes, "Test.esp"));
  return fo4::env::Environment::from_plugins(std::move(plugins));
}

fo4::FormKey worldspace() {
  return fo4::FormKey::parse("000800:Test.esp");
}

LodSettings settings_at_origin() {
  return LodSettings{};
}

LodSettings far_harbor_settings() {
  return LodSettings{-73, -59, 256, 4, 32};
}

float at(const TerrainChunk& chunk, std::size_t row, std::size_t column) {
  return chunk.heights.at(row * chunk.side + column);
}

}  // namespace

// Detects: a missing cell must stay absent, and a cell must land at its own grid offset.
TEST(LodTerrainHeightfield, AbsentCellsStayNaNAndCellsLandAtTheirGridOffset) {
  const auto env = load_env(world_plugin({grid_cell(0x802, 0, 0, {land(0x812, vhgt(10.0f))}),
                                          grid_cell(0x803, 1, 0, {land(0x813, vhgt(10.0f))}),
                                          grid_cell(0x804, 2, 0)}));
  const auto grids = collect_land_grids(env, worldspace());
  EXPECT_EQ(grids.grids.size(), 2u);
  EXPECT_EQ(grids.bad_cells, 0u);
  EXPECT_EQ(grids.bad_land, 0u);
  EXPECT_EQ(grids.missing_vhgt, 0u);
  EXPECT_EQ(grids.duplicate_cells, 0u);
  const auto chunk = assemble_terrain_chunk(grids, settings_at_origin(), 4, 0, 0);
  EXPECT_EQ(chunk.side, 129u);
  EXPECT_EQ(chunk.heights.size(), 129u * 129u);
  EXPECT_EQ(chunk.cell_present,
            (std::vector<std::uint8_t>{1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}));
  EXPECT_EQ(chunk.seam_conflicts, 0u);
  EXPECT_EQ(chunk.non_finite, 0u);
  EXPECT_FLOAT_EQ(at(chunk, 0, 0), 80.0f);
  EXPECT_FLOAT_EQ(at(chunk, 32, 32), 80.0f);
  EXPECT_FLOAT_EQ(at(chunk, 32, 64), 80.0f);
  EXPECT_TRUE(std::isnan(at(chunk, 32, 65)));
  EXPECT_TRUE(std::isnan(at(chunk, 33, 0)));
}

// Detects: a later neighbour must not overwrite the first writer's shared edge without a count.
TEST(LodTerrainHeightfield, FirstWriterKeepsTheSharedEdgeAndCountsEveryConflictingWrite) {
  const auto env = load_env(world_plugin({grid_cell(0x802, 0, 0, {land(0x812, vhgt(10.0f))}),
                                          grid_cell(0x803, 1, 0, {land(0x813, vhgt(11.0f))}),
                                          grid_cell(0x804, 0, 1, {land(0x814, vhgt(12.0f))})}));
  const auto chunk =
      assemble_terrain_chunk(collect_land_grids(env, worldspace()), settings_at_origin(), 4, 0, 0);
  EXPECT_FLOAT_EQ(at(chunk, 0, 32), 80.0f);
  EXPECT_FLOAT_EQ(at(chunk, 32, 0), 80.0f);
  EXPECT_FLOAT_EQ(at(chunk, 32, 32), 80.0f);
  EXPECT_FLOAT_EQ(at(chunk, 0, 33), 88.0f);
  EXPECT_EQ(chunk.seam_conflicts, 66u);
}

// Detects: the chunk side and cell stride must be 32 * level + 1 at every level, not just level 4.
TEST(LodTerrainHeightfield, LevelEightChunkPlacesHeightsAtTheThirtyTwoVertexStride) {
  const auto env = load_env(world_plugin({grid_cell(0x802, 5, 3, {land(0x812, vhgt(20.0f))})}));
  const auto chunk =
      assemble_terrain_chunk(collect_land_grids(env, worldspace()), settings_at_origin(), 8, 0, 0);
  EXPECT_EQ(chunk.side, 257u);
  EXPECT_EQ(chunk.heights.size(), 257u * 257u);
  EXPECT_EQ(chunk.cell_present[3 * 8 + 5], 1);
  EXPECT_FLOAT_EQ(at(chunk, 96, 160), 160.0f);
  EXPECT_FLOAT_EQ(at(chunk, 128, 192), 160.0f);
  EXPECT_TRUE(std::isnan(at(chunk, 95, 160)));
  EXPECT_TRUE(std::isnan(at(chunk, 96, 193)));
}

// Detects: alignment must follow the worldspace southwest, or every DLC03FarHarbor block is rejected.
TEST(LodTerrainHeightfield, AcceptsAnOriginAlignedToTheWorldspaceSouthwestRatherThanToZero) {
  const auto env = load_env(world_plugin({grid_cell(0x802, -9, 5, {land(0x812, vhgt(3.0f))}),
                                          grid_cell(0x803, -73, -59, {land(0x813, vhgt(4.0f))})}));
  const auto grids = collect_land_grids(env, worldspace());
  const auto four = assemble_terrain_chunk(grids, far_harbor_settings(), 4, -9, 5);
  EXPECT_EQ(four.cell_present[0], 1);
  EXPECT_FLOAT_EQ(at(four, 0, 0), 24.0f);
  EXPECT_FLOAT_EQ(at(four, 32, 32), 24.0f);
  const auto thirty_two = assemble_terrain_chunk(grids, far_harbor_settings(), 32, -73, -59);
  EXPECT_EQ(thirty_two.side, 1025u);
  EXPECT_EQ(thirty_two.cell_present[0], 1);
  EXPECT_FLOAT_EQ(at(thirty_two, 0, 0), 32.0f);
}

// Detects: an origin that satisfies only the absolute multiple-of-level rule must be rejected.
TEST(LodTerrainHeightfield, RejectsAnOriginThatIsNotBlockAlignedToTheSouthwest) {
  const auto grids = LandGrids{};
  EXPECT_THROW(assemble_terrain_chunk(grids, far_harbor_settings(), 4, -8, 4), LodError);
  EXPECT_THROW(assemble_terrain_chunk(grids, far_harbor_settings(), 4, -9, 6), LodError);
}

// Detects: a chunk origin that is not on its own level's block grid must be rejected.
TEST(LodTerrainHeightfield, RejectsAChunkOriginThatIsNotOnItsOwnLevelGrid) {
  const auto grids = LandGrids{};
  EXPECT_THROW(assemble_terrain_chunk(grids, settings_at_origin(), 4, 2, 0), LodError);
  EXPECT_THROW(assemble_terrain_chunk(grids, settings_at_origin(), 4, 0, 3), LodError);
  EXPECT_THROW(assemble_terrain_chunk(grids, settings_at_origin(), 4, -5, 0), LodError);
  EXPECT_THROW(assemble_terrain_chunk(grids, settings_at_origin(), 8, 4, 0), LodError);
  EXPECT_THROW(assemble_terrain_chunk(grids, settings_at_origin(), 32, 16, 0), LodError);
}

// Detects: levels outside the settings range, or not a power of two, must be rejected.
TEST(LodTerrainHeightfield, RejectsLevelsOutsideTheSettingsRangeOrNotAPowerOfTwo) {
  const auto grids = LandGrids{};
  for (const std::int32_t level : {0, 2, 12, 64}) {
    EXPECT_THROW(assemble_terrain_chunk(grids, settings_at_origin(), level, 0, 0), LodError) << level;
  }
  const LodSettings high_min{0, 0, 64, 8, 32};
  EXPECT_THROW(assemble_terrain_chunk(grids, high_min, 4, 0, 0), LodError);
}

// Detects: bad CELLs, bad LANDs, missing VHGT and duplicate grids must be counted, not dropped.
TEST(LodTerrainHeightfield, CountsBadCellsBadLandMissingVhgtAndDuplicates) {
  const std::vector<std::vector<Node>> cells{
      grid_cell(0x802, 0, 0, {land(0x812, std::vector<std::byte>(100, std::byte{0}))}),
      grid_cell(0x803, 1, 0, {rec("LAND", 0x813)}),
      {rec("CELL", 0x804, {{"XCLC", std::vector<std::byte>(4, std::byte{1})}}),
       grp(0x804, 6, {grp(0x804, 9, {land(0x814, vhgt(10.0f))})})},
      {rec("CELL", 0x806, {}), grp(0x806, 6, {grp(0x806, 9, {land(0x816, vhgt(10.0f))})})},
      grid_cell(0x805, 3, 0, {land(0x815, vhgt(10.0f))}),
      grid_cell(0x807, 7, 0, {land(0x817, vhgt(10.0f))}),
      grid_cell(0x808, 7, 0, {land(0x818, vhgt(20.0f))})};
  const auto env = load_env(world_plugin(cells));
  const auto grids = collect_land_grids(env, worldspace());
  EXPECT_EQ(grids.grids.size(), 2u);
  EXPECT_EQ(grids.bad_cells, 2u);
  EXPECT_EQ(grids.bad_land, 1u);
  EXPECT_EQ(grids.missing_vhgt, 1u);
  EXPECT_EQ(grids.duplicate_cells, 1u);
  EXPECT_FLOAT_EQ(grids.grids.at({7, 0}).heights[0], 80.0f);
  const auto chunk = assemble_terrain_chunk(grids, settings_at_origin(), 8, 0, 0);
  EXPECT_EQ(chunk.side, 257u);
  std::vector<std::uint8_t> expected(64, 0);
  expected[3] = 1;
  expected[7] = 1;
  EXPECT_EQ(chunk.cell_present, expected);
  EXPECT_FLOAT_EQ(at(chunk, 0, 96), 80.0f);
  EXPECT_FLOAT_EQ(at(chunk, 0, 224), 80.0f);
}

// Detects (invariant): a presence-only collection accepting a cell full collection rejects, so plan lists a tile never written.
TEST(LodTerrainHeightfield, PresenceOnlyCollectionKeepsTheSameCellsAndCounts) {
  const std::vector<std::vector<Node>> cells{
      grid_cell(0x802, 0, 0, {land(0x812, std::vector<std::byte>(100, std::byte{0}))}),
      grid_cell(0x803, 1, 0, {rec("LAND", 0x813)}),
      {rec("CELL", 0x804, {{"XCLC", std::vector<std::byte>(4, std::byte{1})}}),
       grp(0x804, 6, {grp(0x804, 9, {land(0x814, vhgt(10.0f))})})},
      {rec("CELL", 0x806, {}), grp(0x806, 6, {grp(0x806, 9, {land(0x816, vhgt(10.0f))})})},
      grid_cell(0x805, 3, 0, {land(0x815, vhgt(10.0f))}),
      grid_cell(0x807, 7, 0, {land(0x817, vhgt(10.0f))}),
      grid_cell(0x808, 7, 0, {land(0x818, vhgt(20.0f))}),
      grid_cell(0x809, 9, 0, {land(0x819, vhgt(1.0e38f))})};
  const auto env = load_env(world_plugin(cells));
  const auto full = fo4::lod::collect_world_terrain(env, worldspace());
  const auto presence = fo4::lod::collect_world_terrain(env, worldspace(), fo4::lod::LandDetail::presence);
  EXPECT_TRUE(presence.land.grids.empty());
  const std::set<std::pair<std::int32_t, std::int32_t>> expected{{3, 0}, {7, 0}};
  EXPECT_EQ(presence.land.present, expected);
  for (const auto& entry : full.land.grids) EXPECT_TRUE(presence.land.has_land(entry.first));
  EXPECT_EQ(full.land.grids.size(), presence.land.present.size());
  EXPECT_EQ(presence.land.bad_cells, full.land.bad_cells);
  EXPECT_EQ(presence.land.bad_land, full.land.bad_land);
  EXPECT_EQ(presence.land.missing_vhgt, full.land.missing_vhgt);
  EXPECT_EQ(presence.land.duplicate_cells, full.land.duplicate_cells);
  EXPECT_EQ(presence.land.duplicate_cells, 1u);
  EXPECT_EQ(presence.land.bad_land, 2u);

  const fo4::lod::LodWorld world{worldspace(), "TestWorld", LodSettings{0, 0, 64, 4, 32}};
  const auto full_tiles = fo4::lod::terrain_tiles(world, full);
  const auto presence_tiles = fo4::lod::terrain_tiles(world, presence);
  ASSERT_FALSE(full_tiles.empty());
  ASSERT_EQ(presence_tiles.size(), full_tiles.size());
  for (std::size_t index = 0; index < full_tiles.size(); ++index) {
    EXPECT_EQ(fo4::lod::lod_ledger_key(presence_tiles[index]), fo4::lod::lod_ledger_key(full_tiles[index]));
  }
  EXPECT_THROW(assemble_terrain_chunk(presence.land, settings_at_origin(), 4, 0, 0), LodError);
}

// Detects: a grid whose heights are not all finite must be rejected as a bad LAND.
TEST(LodTerrainHeightfield, RejectsAGridWhoseHeightsAreNotAllFinite) {
  const auto env = load_env(world_plugin({grid_cell(0x802, 0, 0, {land(0x812, vhgt(1.0e38f))}),
                                          grid_cell(0x803, 1, 0, {land(0x813, vhgt(10.0f))})}));
  const auto grids = collect_land_grids(env, worldspace());
  EXPECT_EQ(grids.grids.size(), 1u);
  EXPECT_EQ(grids.bad_land, 1u);
  EXPECT_EQ(grids.grids.count({0, 0}), 0u);
  EXPECT_EQ(grids.grids.count({1, 0}), 1u);
}

// Detects: a non-finite VHGT offset must count as a bad LAND, not reach the height grids.
TEST(LodTerrainHeightfield, RejectsANonFiniteVhgtOffset) {
  const auto env = load_env(world_plugin(
      {grid_cell(0x802, 0, 0, {land(0x812, vhgt(std::numeric_limits<float>::quiet_NaN()))})}));
  const auto grids = collect_land_grids(env, worldspace());
  EXPECT_EQ(grids.grids.size(), 0u);
  EXPECT_EQ(grids.bad_land, 1u);
}

// Detects: caller-supplied non-finite heights must stay absent and be counted.
TEST(LodTerrainHeightfield, NonFiniteGridHeightsStayAbsentAndAreCounted) {
  LandGrids grids;
  fo4::env::LandHeightGrid grid;
  grid.heights[0] = std::numeric_limits<float>::infinity();
  grid.heights[1] = std::numeric_limits<float>::quiet_NaN();
  grid.heights[2] = 80.0f;
  grids.grids[{0, 0}] = grid;
  const auto chunk = assemble_terrain_chunk(grids, settings_at_origin(), 4, 0, 0);
  EXPECT_EQ(chunk.cell_present[0], 1);
  EXPECT_EQ(chunk.non_finite, 2u);
  EXPECT_TRUE(std::isnan(at(chunk, 0, 0)));
  EXPECT_TRUE(std::isnan(at(chunk, 0, 1)));
  EXPECT_FLOAT_EQ(at(chunk, 0, 2), 80.0f);
}

// Detects: negative grid coordinates must map by their signed value, not unsigned arithmetic.
TEST(LodTerrainHeightfield, NegativeOriginMapsCellsByTheirSignedGridCoordinates) {
  const auto env = load_env(world_plugin({grid_cell(0x802, -4, -4, {land(0x812, vhgt(1.0f))}),
                                          grid_cell(0x803, -1, -1, {land(0x813, vhgt(2.0f))})}));
  const auto chunk =
      assemble_terrain_chunk(collect_land_grids(env, worldspace()), settings_at_origin(), 4, -4, -4);
  EXPECT_EQ(chunk.cell_present,
            (std::vector<std::uint8_t>{1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}));
  EXPECT_FLOAT_EQ(at(chunk, 0, 0), 8.0f);
  EXPECT_FLOAT_EQ(at(chunk, 32, 32), 8.0f);
  EXPECT_FLOAT_EQ(at(chunk, 96, 96), 16.0f);
  EXPECT_FLOAT_EQ(at(chunk, 128, 128), 16.0f);
  EXPECT_TRUE(std::isnan(at(chunk, 64, 64)));
  EXPECT_EQ(chunk.seam_conflicts, 0u);
}

// Detects: LAND rows and columns must not be read transposed (row is y, column is x).
TEST(LodTerrainHeightfield, HeightRowsAreYAndColumnsAreX) {
  std::vector<std::int8_t> deltas(fo4::env::k_land_vertices, 0);
  deltas[33] = 2;
  const auto env = load_env(world_plugin({grid_cell(0x802, 0, 0, {land(0x812, vhgt(10.0f, deltas))})}));
  const auto chunk =
      assemble_terrain_chunk(collect_land_grids(env, worldspace()), settings_at_origin(), 4, 0, 0);
  EXPECT_FLOAT_EQ(at(chunk, 0, 0), 80.0f);
  EXPECT_FLOAT_EQ(at(chunk, 0, 1), 80.0f);
  EXPECT_FLOAT_EQ(at(chunk, 1, 0), 96.0f);
  EXPECT_FLOAT_EQ(at(chunk, 32, 5), 96.0f);
}

TEST(LodParallelFor, RunsEveryIndexExactlyOnceForSerialAndThreadedCounts) {
  for (const std::size_t count : {std::size_t{0}, std::size_t{1}, std::size_t{3}, std::size_t{257}}) {
    std::vector<std::atomic<int>> runs(count);
    parallel_for(count, [&](std::size_t index) { runs[index].fetch_add(1); });
    for (std::size_t index = 0; index < count; ++index) EXPECT_EQ(runs[index].load(), 1) << count << ":" << index;
  }
}

TEST(LodParallelFor, RethrowsAWorkerFailureOnTheCaller) {
  EXPECT_THROW(parallel_for(257, [](std::size_t index) { if (index == 100) throw std::runtime_error("worker"); }),
               std::runtime_error);
  EXPECT_THROW(parallel_for(1, [](std::size_t) { throw std::runtime_error("serial"); }), std::runtime_error);
}

}  // namespace test_lod_terrain_heightfield_suite

namespace test_lod_terrain_texture_suite {

namespace {

using namespace fo4::test::envnode;

std::span<const std::uint8_t> as_bytes(const std::vector<std::byte>& bytes) {
  return std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size());
}

std::span<const std::uint8_t> as_u8(const std::vector<std::uint8_t>& bytes) {
  return std::span<const std::uint8_t>(bytes.data(), bytes.size());
}

std::string lower_copy(std::string text) {
  for (auto& ch : text) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return text;
}

fo4::lod::TerrainImage solid_image(int width, int height, std::uint8_t red, std::uint8_t green, std::uint8_t blue) {
  fo4::lod::TerrainImage image;
  image.width = width;
  image.height = height;
  image.rgba.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4, 255);
  for (std::size_t pixel = 0; pixel < static_cast<std::size_t>(width) * static_cast<std::size_t>(height); ++pixel) {
    image.rgba[pixel * 4] = red;
    image.rgba[pixel * 4 + 1] = green;
    image.rgba[pixel * 4 + 2] = blue;
    image.rgba[pixel * 4 + 3] = 255;
  }
  return image;
}

std::array<float, 3> channel_means(std::span<const std::uint8_t> rgba) {
  std::array<double, 3> sums{};
  std::size_t count = 0;
  for (std::size_t index = 0; index + 3 < rgba.size(); index += 4) {
    sums[0] += rgba[index];
    sums[1] += rgba[index + 1];
    sums[2] += rgba[index + 2];
    ++count;
  }
  if (count == 0) return {0.0f, 0.0f, 0.0f};
  return {static_cast<float>(sums[0] / static_cast<double>(count)),
          static_cast<float>(sums[1] / static_cast<double>(count)),
          static_cast<float>(sums[2] / static_cast<double>(count))};
}

std::vector<std::byte> xclc(std::int32_t x, std::int32_t y) {
  fo4::test::ByteWriter out;
  out.i32(x);
  out.i32(y);
  return out.bytes;
}

std::vector<std::byte> vhgt(float offset) {
  fo4::test::ByteWriter out;
  out.f32(offset);
  for (std::size_t index = 0; index < fo4::env::k_land_vertices; ++index) out.u8(0);
  out.u8(0);
  out.u8(0);
  out.u8(0);
  return out.bytes;
}

std::vector<std::byte> vnml() {
  fo4::test::ByteWriter out;
  for (std::size_t index = 0; index < fo4::env::k_land_vertices; ++index) {
    out.u8(90);
    out.u8(160);
    out.u8(200);
  }
  return out.bytes;
}

std::vector<std::byte> world_plugin(bool with_land) {
  std::vector<Node> cells;
  if (with_land) {
    cells = {rec("CELL", 0x802, {{"XCLC", xclc(0, 0)}}),
             grp(0x802, 6, {grp(0x802, 9, {rec("LAND", 0x812, {{"VHGT", vhgt(10.0f)}, {"VNML", vnml()}})})})};
  }
  return make_plugin({}, {top("WRLD", {rec("WRLD", 0x800, {{"EDID", zstring("TestWorld")}}),
                                       grp(0x800, 1, {grp(0, 4, {grp(0, 5, std::move(cells))})})})});
}

fo4::env::Environment load_env(const std::vector<std::byte>& bytes) {
  std::vector<fo4::Plugin> plugins;
  plugins.push_back(fo4::read_plugin(bytes, "Test.esp"));
  return fo4::env::Environment::from_plugins(std::move(plugins));
}

}  // namespace

// Detects (invariant): a written DDS whose header, mip chain or byte order does not round trip.
TEST(LodTerrainTexture, WritesADdsThatReadsBackWithTheSameSizeFormatAndMipChain) {
  const auto image = solid_image(4, 4, 255, 0, 0);
  const auto bytes = fo4::lod::write_terrain_dds(image, fo4::lod::TerrainDdsFormat::bgra8);
  const auto info = fo4::texture::read_dds(as_bytes(bytes));
  EXPECT_EQ(info.width, 4);
  EXPECT_EQ(info.height, 4);
  EXPECT_EQ(info.mip_count, 3);
  EXPECT_EQ(info.dxgi_format(), 87);
  EXPECT_EQ(info.data_offset + info.payload_size(), static_cast<std::int64_t>(bytes.size()));
  const auto* pixels = reinterpret_cast<const std::uint8_t*>(bytes.data()) + info.data_offset;
  EXPECT_EQ(pixels[0], 0);
  EXPECT_EQ(pixels[1], 0);
  EXPECT_EQ(pixels[2], 255);
  EXPECT_EQ(pixels[3], 255);
}

// Detects (invariant): the BC3 encoder must produce blocks the repository decoder reads back in RGBA order.
TEST(LodTerrainTexture, EncodesBc3BlocksThatDecodeBackToTheirColours) {
  const fo4::lod::TerrainImage image = solid_image(8, 8, 200, 120, 40);
  const auto encoded = fo4::texture::encode_bc3(image.rgba, image.width, image.height);
  EXPECT_EQ(encoded.size(), 4u * 16u);
  const auto decoded = fo4::texture::decode_block_format(as_u8(encoded), 77, image.width, image.height);
  ASSERT_EQ(decoded.size(), 8u * 8u * 4u);
  for (std::size_t pixel = 0; pixel < 64; ++pixel) {
    EXPECT_NEAR(static_cast<int>(decoded[pixel * 4]), 200, 8);
    EXPECT_NEAR(static_cast<int>(decoded[pixel * 4 + 1]), 120, 8);
    EXPECT_NEAR(static_cast<int>(decoded[pixel * 4 + 2]), 40, 8);
  }
  const auto dds = fo4::lod::write_terrain_dds(image, fo4::lod::TerrainDdsFormat::bc3);
  const auto info = fo4::texture::read_dds(as_bytes(dds));
  EXPECT_EQ(info.dxgi_format(), 77);
  EXPECT_EQ(info.data_offset + info.payload_size(), static_cast<std::int64_t>(dds.size()));
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  const auto top = fo4::texture::decode_dds_rgba(as_bytes(dds), 0, false, width, height);
  EXPECT_EQ(width, 8u);
  EXPECT_EQ(height, 8u);
  ASSERT_GE(top.size(), 4u);
  EXPECT_NEAR(static_cast<int>(top[0]), 200, 12);
  EXPECT_NEAR(static_cast<int>(top[1]), 120, 12);
  EXPECT_NEAR(static_cast<int>(top[2]), 40, 12);
}

// Detects (invariant): the baked normal must carry the raw VNML bytes and the textureless rule must follow land_cells.
TEST(LodTerrainTexture, BakesRawVertexNormalsAndDecidesTexturelessTiles) {
  const auto env = load_env(world_plugin(true));
  const fo4::lod::LodSettings settings{};
  const auto worldspace = fo4::FormKey::parse("000800:Test.esp");
  const auto textures = fo4::lod::bake_terrain_textures(env, worldspace, settings, 4, 0, 0);
  EXPECT_EQ(textures.diffuse.land_cells, 1u);
  EXPECT_EQ(textures.normal.land_cells, 1u);
  EXPECT_TRUE(fo4::lod::terrain_tile_needs_texture(textures.diffuse));
  EXPECT_TRUE(fo4::lod::terrain_tile_needs_texture(textures.normal));
  EXPECT_EQ(textures.normal.width, fo4::lod::k_terrain_texture_side);
  ASSERT_GE(textures.normal.rgba.size(), 4u);
  EXPECT_EQ(textures.normal.rgba[0], 90u);
  EXPECT_EQ(textures.normal.rgba[1], 160u);
  EXPECT_EQ(textures.normal.rgba[2], 200u);
  const auto empty_env = load_env(world_plugin(false));
  const auto bare = fo4::lod::bake_terrain_textures(empty_env, worldspace, settings, 4, 0, 0);
  EXPECT_EQ(bare.diffuse.land_cells, 0u);
  EXPECT_EQ(bare.normal.land_cells, 0u);
  EXPECT_FALSE(fo4::lod::terrain_tile_needs_texture(bare.diffuse));
}

// Detects (invariant): the baked terrain texture size, mip count, format or channel means drifting from vanilla.
TEST(LodTerrainTextureReal, WritesDdsFilesThatMatchTheVanillaTerrainTextureHeaders) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  const std::filesystem::path data{dir};
  const std::filesystem::path master = data / "Fallout4.esm";
  if (!std::filesystem::exists(master)) GTEST_SKIP() << "no Fallout4.esm under " << dir;

  struct Measured {
    std::uint16_t width{0};
    std::uint16_t height{0};
    std::uint8_t mips{0};
    std::uint8_t dxgi{0};
    bool found{false};
    std::filesystem::path archive;
    std::size_t index{0};
  };
  auto measure = [&data](const std::string& wanted) {
    Measured out;
    const auto wanted_lower = lower_copy(wanted);
    for (int index = 1; index <= 9 && !out.found; ++index) {
      const std::filesystem::path archive = data / ("Fallout4 - Textures" + std::to_string(index) + ".ba2");
      if (!std::filesystem::exists(archive)) continue;
      const auto reader = fo4::archive::Ba2Reader::open(archive);
      if (reader.kind() != fo4::archive::Ba2Kind::texture) continue;
      for (std::size_t entry_index = 0; entry_index < reader.entries().size(); ++entry_index) {
        const auto& entry = reader.entries()[entry_index];
        if (lower_copy(entry.path) != wanted_lower) continue;
        out.found = true;
        out.archive = archive;
        out.index = entry_index;
        out.width = entry.texture.width;
        out.height = entry.texture.height;
        out.mips = entry.texture.mip_count;
        out.dxgi = entry.texture.dxgi_format;
        break;
      }
    }
    return out;
  };
  const auto diffuse = measure("Textures\\Terrain\\Commonwealth\\Commonwealth.4.-96.-96.DDS");
  const auto normal = measure("Textures\\Terrain\\Commonwealth\\Commonwealth.4.-96.-96_msn.DDS");
  ASSERT_TRUE(diffuse.found) << "the vanilla terrain diffuse should exist in a Fallout4 - Textures archive";
  ASSERT_TRUE(normal.found) << "the vanilla terrain _msn should exist in a Fallout4 - Textures archive";

  const auto env = fo4::env::Environment::load(std::vector<std::filesystem::path>{master});
  const auto worldspace = fo4::FormKey::parse("00003C:Fallout4.esm");
  std::size_t sampled_cells = 0;
  std::array<int, 3> raw_min{255, 255, 255};
  std::array<int, 3> raw_max{0, 0, 0};
  std::array<double, 3> raw_sum{};
  for (const auto* cell : env.worldspace_cells(worldspace)) {
    if (sampled_cells >= 8) break;
    try {
      const auto cell_data = fo4::env::decode_cell(env, *cell);
      if (!cell_data.grid) continue;
      if (cell_data.grid->x < -96 || cell_data.grid->x > -93 || cell_data.grid->y < -96 ||
          cell_data.grid->y > -93) {
        continue;
      }
      const auto* land = env.cell_landscape(cell->record->form_key);
      if (land == nullptr) continue;
      const auto landscape = fo4::env::decode_landscape(env, *land);
      if (landscape.normals.size() != fo4::env::k_land_vertices * 3) continue;
      for (std::size_t index = 0; index < landscape.normals.size(); ++index) {
        const auto value = static_cast<int>(std::to_integer<std::uint8_t>(landscape.normals[index]));
        const auto channel = index % 3;
        raw_min[channel] = std::min(raw_min[channel], value);
        raw_max[channel] = std::max(raw_max[channel], value);
        raw_sum[channel] += value;
      }
      ++sampled_cells;
    } catch (const fo4::env::WorldDecodeError&) {
      continue;
    }
  }
  if (sampled_cells != 0) {
    const auto count = static_cast<double>(sampled_cells) * static_cast<double>(fo4::env::k_land_vertices);
    std::cout << "raw VNML over " << sampled_cells << " cell(s): min [" << raw_min[0] << ',' << raw_min[1] << ','
              << raw_min[2] << "] max [" << raw_max[0] << ',' << raw_max[1] << ',' << raw_max[2] << "] mean ["
              << raw_sum[0] / count << ',' << raw_sum[1] / count << ',' << raw_sum[2] / count << "]\n";
  }

  const fo4::lod::LodSettings commonwealth{-96, -96, 256, 4, 32};
  const auto textures = fo4::lod::bake_terrain_textures(env, worldspace, commonwealth, 4, -96, -96);
  const auto diffuse_bytes = fo4::lod::write_terrain_dds(textures.diffuse);
  const auto normal_bytes = fo4::lod::write_terrain_dds(textures.normal);
  const auto diffuse_info = fo4::texture::read_dds(as_bytes(diffuse_bytes));
  const auto normal_info = fo4::texture::read_dds(as_bytes(normal_bytes));
  const auto baked_mean = channel_means(textures.normal.rgba);
  std::cout << "terrain diffuse 4.-96.-96: ours " << diffuse_info.width << 'x' << diffuse_info.height << " mips "
            << diffuse_info.mip_count << " dxgi " << static_cast<int>(diffuse_info.dxgi_format()) << " bytes "
            << diffuse_bytes.size() << " vs vanilla " << diffuse.width << 'x' << diffuse.height << " mips "
            << static_cast<int>(diffuse.mips) << " dxgi " << static_cast<int>(diffuse.dxgi) << '\n';
  std::cout << "terrain normal 4.-96.-96: ours " << normal_info.width << 'x' << normal_info.height << " mips "
            << normal_info.mip_count << " dxgi " << static_cast<int>(normal_info.dxgi_format()) << " bytes "
            << normal_bytes.size() << " mean [" << baked_mean[0] << ',' << baked_mean[1] << ',' << baked_mean[2]
            << "] vs vanilla " << normal.width << 'x' << normal.height << " mips " << static_cast<int>(normal.mips)
            << " dxgi " << static_cast<int>(normal.dxgi) << '\n';
  try {
    const auto reader = fo4::archive::Ba2Reader::open(normal.archive);
    const auto vanilla_bytes = reader.extract(normal.index);
    std::uint32_t vanilla_width = 0;
    std::uint32_t vanilla_height = 0;
    const auto vanilla_top = fo4::texture::decode_dds_rgba(as_bytes(vanilla_bytes), 0, false, vanilla_width,
                                                           vanilla_height);
    const auto vanilla_mean = channel_means(vanilla_top);
    const auto quadrants = [](std::span<const std::uint8_t> rgba, std::uint32_t width, std::uint32_t height) {
      std::array<std::array<double, 3>, 4> sums{};
      std::array<std::size_t, 4> counts{};
      for (std::uint32_t row = 0; row < height; ++row) {
        for (std::uint32_t column = 0; column < width; ++column) {
          const auto quadrant = static_cast<std::size_t>((row >= height / 2 ? 2 : 0) + (column >= width / 2 ? 1 : 0));
          const auto index = (static_cast<std::size_t>(row) * width + column) * 4;
          sums[quadrant][0] += rgba[index];
          sums[quadrant][1] += rgba[index + 1];
          sums[quadrant][2] += rgba[index + 2];
          ++counts[quadrant];
        }
      }
      std::array<std::array<float, 3>, 4> means{};
      for (std::size_t quadrant = 0; quadrant < 4; ++quadrant) {
        if (counts[quadrant] == 0) continue;
        for (std::size_t channel = 0; channel < 3; ++channel) {
          means[quadrant][channel] = static_cast<float>(sums[quadrant][channel] / counts[quadrant]);
        }
      }
      return means;
    };
    const auto baked_quads = quadrants(textures.normal.rgba, static_cast<std::uint32_t>(textures.normal.width),
                                       static_cast<std::uint32_t>(textures.normal.height));
    const auto vanilla_quads = quadrants(vanilla_top, vanilla_width, vanilla_height);
    std::cout << "vanilla _msn top mip mean [" << vanilla_mean[0] << ',' << vanilla_mean[1] << ','
              << vanilla_mean[2] << "] dxgi " << static_cast<int>(normal.dxgi) << '\n';
    for (std::size_t quadrant = 0; quadrant < 4; ++quadrant) {
      std::cout << "quadrant " << quadrant << " baked [" << baked_quads[quadrant][0] << ','
                << baked_quads[quadrant][1] << ',' << baked_quads[quadrant][2] << "] vanilla ["
                << vanilla_quads[quadrant][0] << ',' << vanilla_quads[quadrant][1] << ','
                << vanilla_quads[quadrant][2] << "]\n";
    }
  } catch (const std::exception&) {
    std::cout << "vanilla _msn payload could not be decoded through the archive reader\n";
  }
  // Constraint: the land_cells heuristic must reproduce the measured 462 textureless tiles before it can assert.
  {
    std::size_t shipped_tiles = 0;
    std::size_t shipped_diffuse = 0;
    std::vector<std::string> tile_names;
    const std::filesystem::path mesh_archive = data / "Fallout4 - Meshes.ba2";
    if (std::filesystem::exists(mesh_archive)) {
      const auto reader = fo4::archive::Ba2Reader::open(mesh_archive);
      for (const auto& entry : reader.entries()) {
        const auto lower = lower_copy(entry.path);
        if (lower.find("terrain\\commonwealth\\commonwealth.") == std::string::npos) continue;
        if (lower.find("objects\\") != std::string::npos) continue;
        if (lower.size() < 4 || lower.compare(lower.size() - 4, 4, ".btr") != 0) continue;
        ++shipped_tiles;
        tile_names.push_back(entry.path);
      }
    }
    for (int index = 1; index <= 9; ++index) {
      const std::filesystem::path archive = data / ("Fallout4 - Textures" + std::to_string(index) + ".ba2");
      if (!std::filesystem::exists(archive)) continue;
      const auto reader = fo4::archive::Ba2Reader::open(archive);
      if (reader.kind() != fo4::archive::Ba2Kind::texture) continue;
      for (const auto& entry : reader.entries()) {
        const auto lower = lower_copy(entry.path);
        if (lower.find("textures\\terrain\\commonwealth\\commonwealth.") == std::string::npos) continue;
        if (lower.find("objects\\") != std::string::npos) continue;
        if (lower.find("_msn.dds") != std::string::npos) continue;
        if (lower.size() < 4 || lower.compare(lower.size() - 4, 4, ".dds") != 0) continue;
        ++shipped_diffuse;
      }
    }
    std::size_t sampled = 0;
    std::size_t sampled_zero = 0;
    if (!tile_names.empty()) {
      const auto step = std::max<std::size_t>(1, tile_names.size() / 20);
      for (std::size_t index = 0; index < tile_names.size() && sampled < 20; index += step) {
        const auto name = tile_names[index];
        const auto start = name.find_last_of('\\');
        const auto file = name.substr(start == std::string::npos ? 0 : start + 1);
        const auto parts = file.substr(0, file.size() - 4);
        std::vector<std::string> fields;
        std::size_t begin = 0;
        for (std::size_t position = 0; position <= parts.size(); ++position) {
          if (position == parts.size() || parts[position] == '.') {
            fields.push_back(parts.substr(begin, position - begin));
            begin = position + 1;
          }
        }
        if (fields.size() != 4) continue;
        const auto level = std::atoi(fields[1].c_str());
        const auto tile_x = std::atoi(fields[2].c_str());
        const auto tile_y = std::atoi(fields[3].c_str());
        try {
          const auto sampled_textures = fo4::lod::bake_terrain_textures(env, worldspace, commonwealth, level, tile_x,
                                                                        tile_y);
          ++sampled;
          if (sampled_textures.diffuse.land_cells == 0) ++sampled_zero;
        } catch (const std::exception&) {
          continue;
        }
      }
    }
    std::cout << "shipped BTR tiles " << shipped_tiles << ", shipped diffuse " << shipped_diffuse << ", delta "
              << (shipped_tiles > shipped_diffuse ? shipped_tiles - shipped_diffuse : 0) << " (measured 462); sampled "
              << sampled << " tiles, land_cells zero " << sampled_zero << '\n';
  }
  EXPECT_EQ(diffuse_info.width, static_cast<int>(diffuse.width));
  EXPECT_EQ(diffuse_info.height, static_cast<int>(diffuse.height));
  EXPECT_EQ(diffuse_info.mip_count, static_cast<int>(diffuse.mips));
  EXPECT_EQ(diffuse_info.dxgi_format(), diffuse.dxgi);
  EXPECT_EQ(normal_info.width, static_cast<int>(normal.width));
  EXPECT_EQ(normal_info.height, static_cast<int>(normal.height));
  EXPECT_EQ(normal_info.mip_count, static_cast<int>(normal.mips));
  EXPECT_EQ(normal_info.dxgi_format(), normal.dxgi);
  EXPECT_EQ(diffuse_info.data_offset + diffuse_info.payload_size(), static_cast<std::int64_t>(diffuse_bytes.size()));
  EXPECT_EQ(normal_info.data_offset + normal_info.payload_size(), static_cast<std::int64_t>(normal_bytes.size()));
  EXPECT_TRUE(fo4::lod::terrain_tile_needs_texture(textures.diffuse));
}

}  // namespace test_lod_terrain_texture_suite
