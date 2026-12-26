#include "env_node_fixture.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/c_api_lod.h"
#include "fo4/environment/environment.hpp"
#include "fo4/lod/lod.hpp"
#include "fo4/lod/lod_surface.hpp"
#include "fo4/lod/object_merge.hpp"
#include "fo4/lod/terrain_tile.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "lod_object_fixture.hpp"
#include "real_data.hpp"
#include "temp_dir.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace test_lod_surface_suite {

namespace {

using namespace fo4::test::envnode;

struct TempRoot : fo4::test::TempDir {
  TempRoot() : fo4::test::TempDir("garden_lod_surface") { std::filesystem::create_directories(path / "LODSettings"); }
};

std::vector<std::byte> vhgt(float offset) {
  fo4::test::ByteWriter out;
  out.f32(offset);
  for (std::size_t index = 0; index < fo4::env::k_land_vertices; ++index) out.u8(0);
  out.u8(0);
  out.u8(0);
  out.u8(0);
  return out.bytes;
}

std::vector<std::byte> xclc(std::int32_t x, std::int32_t y) {
  fo4::test::ByteWriter out;
  out.i32(x);
  out.i32(y);
  return out.bytes;
}

std::vector<std::byte> world_plugin(bool with_land, const std::vector<std::string>& world_names) {
  std::vector<Node> cells;
  if (with_land) {
    cells = {rec("CELL", 0x802, {{"XCLC", xclc(0, 0)}}),
             grp(0x802, 6, {grp(0x802, 9, {rec("LAND", 0x812, {{"VHGT", vhgt(10.0f)}})})})};
  }
  std::vector<Node> worlds;
  std::uint32_t id = 0x800;
  for (const auto& name : world_names) {
    worlds.push_back(rec("WRLD", id, {{"EDID", zstring(name)}}));
    worlds.push_back(grp(id, 1, {grp(0, 4, {grp(0, 5, cells)})}));
    id += 0x100;
  }
  return make_plugin({}, {top("WRLD", std::move(worlds))});
}

fo4::env::Environment load_env(const std::vector<std::byte>& bytes) {
  std::vector<fo4::Plugin> plugins;
  plugins.push_back(fo4::read_plugin(bytes, "Test.esp"));
  return fo4::env::Environment::from_plugins(std::move(plugins));
}

void write_settings(const std::filesystem::path& root, const std::string& world) {
  const auto settings = fo4::lod::serialize_lod_settings(fo4::lod::LodSettings{-96, -96, 256, 4, 32});
  std::ofstream file(root / "LODSettings" / (world + ".LOD"), std::ios::binary | std::ios::trunc);
  file.write(reinterpret_cast<const char*>(settings.data()), static_cast<std::streamsize>(settings.size()));
}

fo4::lod::LodTile tile_of(std::int32_t level, std::int32_t x, std::int32_t y,
                          fo4::lod::LodTileKind kind = fo4::lod::LodTileKind::terrain) {
  fo4::lod::LodTile tile;
  tile.worldspace = "TestWorld";
  tile.level = level;
  tile.x = x;
  tile.y = y;
  tile.kind = kind;
  return tile;
}

std::vector<fo4::lod::LodInput> inputs_of(std::string path, std::uint64_t size) {
  return {fo4::lod::LodInput{std::move(path), size}};
}

}  // namespace

// Detects (invariant): planning must not mutate the ledger and only a commit makes a tile current.
TEST(LodSurface, PlanningIsReadOnlyAndCommitMakesATileCurrent) {
  const std::vector<fo4::lod::LodTile> tiles{tile_of(4, 0, 0), tile_of(4, 4, 0)};
  const std::vector<std::vector<fo4::lod::LodInput>> inputs{inputs_of("a.esp", 10), inputs_of("b.esp", 20)};
  const fo4::lod::LodLedger empty{};
  const auto first = fo4::lod::plan_lod_rebakes(tiles, inputs, empty);
  ASSERT_EQ(first.size(), 2u);
  EXPECT_TRUE(first[0].rebuild);
  EXPECT_TRUE(first[1].rebuild);
  const auto second = fo4::lod::plan_lod_rebakes(tiles, inputs, empty);
  EXPECT_TRUE(second[0].rebuild);
  EXPECT_TRUE(second[1].rebuild);
  EXPECT_TRUE(empty.hashes.empty());

  fo4::lod::LodLedger ledger;
  fo4::lod::commit_lod_rebake(ledger, first[0]);
  const auto third = fo4::lod::plan_lod_rebakes(tiles, inputs, ledger);
  EXPECT_FALSE(third[0].rebuild);
  EXPECT_TRUE(third[1].rebuild);
}

// Detects (invariant): CRLF, duplicate, bad-value and spaced-key ledger lines must all parse correctly.
TEST(LodSurface, LedgerParsesCrlfDuplicatesBadValuesAndSpacedKeys) {
  const std::string text =
      "a|terrain|4|0|0 1\r\nwith space|terrain|4|0|0 5\r\na|terrain|4|0|0 4\r\nbad|terrain|4|0|0 nope\r\nbroken\r\n";
  const auto ledger = fo4::lod::parse_lod_ledger(text);
  EXPECT_EQ(ledger.hashes.at("a|terrain|4|0|0"), 4u);
  EXPECT_EQ(ledger.hashes.at("with space|terrain|4|0|0"), 5u);
  EXPECT_EQ(ledger.hashes.count("bad|terrain|4|0|0"), 0u);
  EXPECT_EQ(ledger.hashes.size(), 2u);
  const auto formatted = fo4::lod::format_lod_ledger(ledger);
  EXPECT_EQ(formatted, "a|terrain|4|0|0 4\nwith space|terrain|4|0|0 5\n");
  EXPECT_EQ(fo4::lod::parse_lod_ledger(formatted).hashes, ledger.hashes);
}

// Detects (invariant): the input hash must react to order and size, and planning must refuse short input lists.
TEST(LodSurface, InputHashIsOrderAndSizeSensitive) {
  const auto tile = tile_of(4, 0, 0);
  const std::vector<fo4::lod::LodInput> forward{fo4::lod::LodInput{"a", 1}, fo4::lod::LodInput{"b", 2}};
  const std::vector<fo4::lod::LodInput> backward{fo4::lod::LodInput{"b", 2}, fo4::lod::LodInput{"a", 1}};
  const std::vector<fo4::lod::LodInput> resized{fo4::lod::LodInput{"a", 9}, fo4::lod::LodInput{"b", 2}};
  EXPECT_NE(fo4::lod::lod_tile_inputs_hash(tile, forward), fo4::lod::lod_tile_inputs_hash(tile, backward));
  EXPECT_NE(fo4::lod::lod_tile_inputs_hash(tile, forward), fo4::lod::lod_tile_inputs_hash(tile, resized));
  // Detects (regression): a plugin edited to the same size must reopen its tiles, not leave them current.
  const std::vector<fo4::lod::LodInput> edited{fo4::lod::LodInput{"a", 1, 7}, fo4::lod::LodInput{"b", 2, 0}};
  const std::vector<fo4::lod::LodInput> original{fo4::lod::LodInput{"a", 1, 9}, fo4::lod::LodInput{"b", 2, 0}};
  EXPECT_NE(fo4::lod::lod_tile_inputs_hash(tile, edited), fo4::lod::lod_tile_inputs_hash(tile, original));
  const std::vector<fo4::lod::LodTile> tiles{tile_of(4, 0, 0)};
  const std::vector<std::vector<fo4::lod::LodInput>> short_inputs{};
  const fo4::lod::LodLedger empty{};
  EXPECT_THROW(fo4::lod::plan_lod_rebakes(tiles, short_inputs, empty), fo4::lod::LodError);
  const std::vector<std::vector<fo4::lod::LodInput>> extra_inputs{inputs_of("a.esp", 10), inputs_of("b.esp", 20),
                                                                 inputs_of("c.esp", 30)};
  EXPECT_THROW(fo4::lod::plan_lod_rebakes(tiles, extra_inputs, empty), fo4::lod::LodError);
}

TEST(LodSurface, EachTileKindHashCarriesItsOwnFormatVersion) {
  const auto terrain = tile_of(4, 0, 0);
  const auto object = tile_of(4, 0, 0, fo4::lod::LodTileKind::object);
  const auto inputs = inputs_of("a.esp", 10);
  EXPECT_NE(fo4::lod::lod_tile_inputs_hash(terrain, inputs), fo4::lod::lod_texture_inputs_hash(terrain, inputs));
  EXPECT_NE(fo4::lod::lod_tile_inputs_hash(object, inputs), fo4::lod::lod_texture_inputs_hash(object, inputs));
}

// Detects (invariant): after a commit only a changed input reopens a tile, and the ledger round trips.
TEST(LodSurface, AChangedInputReopensExactlyThatTile) {
  const std::vector<fo4::lod::LodTile> tiles{tile_of(4, 0, 0), tile_of(4, 4, 0)};
  std::vector<std::vector<fo4::lod::LodInput>> inputs{inputs_of("a.esp", 10), inputs_of("b.esp", 20)};
  fo4::lod::LodLedger ledger;
  const auto first = fo4::lod::plan_lod_rebakes(tiles, inputs, ledger);
  ASSERT_EQ(first.size(), 2u);
  for (const auto& plan : first) fo4::lod::commit_lod_rebake(ledger, plan);
  const auto formatted = fo4::lod::format_lod_ledger(ledger);
  const auto reloaded = fo4::lod::parse_lod_ledger(formatted);
  const auto second = fo4::lod::plan_lod_rebakes(tiles, inputs, reloaded);
  ASSERT_EQ(second.size(), 2u);
  EXPECT_FALSE(second[0].rebuild);
  EXPECT_FALSE(second[1].rebuild);
  EXPECT_EQ(first[0].inputs, second[0].inputs);

  inputs[1] = inputs_of("b.esp", 21);
  const auto third = fo4::lod::plan_lod_rebakes(tiles, inputs, reloaded);
  EXPECT_FALSE(third[0].rebuild);
  EXPECT_TRUE(third[1].rebuild);
}

// Detects (invariant): the ledger key must lower-case the world and keep kind and coordinates apart.
TEST(LodSurface, LedgerKeyLowerCasesWorldAndSeparatesKind) {
  auto upper = tile_of(4, 0, 0);
  upper.worldspace = "TESTWORLD";
  EXPECT_EQ(fo4::lod::lod_ledger_key(upper), std::string{"testworld|terrain|4|0|0"});
  EXPECT_NE(fo4::lod::lod_ledger_key(tile_of(4, 0, 0)),
            fo4::lod::lod_ledger_key(tile_of(4, 0, 0, fo4::lod::LodTileKind::object)));
}

// Detects (security): a hostile ledger key must never make verify stat or write outside the data folder.
TEST(LodSurface, RefusesALedgerKeyWhoseWorldLeavesTheDataFolder) {
  EXPECT_FALSE(fo4::lod::parse_lod_ledger_key("..|terrain|4|0|0").has_value());
  EXPECT_FALSE(fo4::lod::parse_lod_ledger_key("..\\evil|terrain|4|0|0").has_value());
  EXPECT_FALSE(fo4::lod::parse_lod_ledger_key("C:\\evil|terrain|4|0|0").has_value());
  EXPECT_TRUE(fo4::lod::parse_lod_ledger_key("Commonwealth|terrain|4|0|0").has_value());
  const fo4::lod::LodTile hostile{"..", 4, 0, 0, fo4::lod::LodTileKind::terrain};
  EXPECT_THROW(fo4::lod::lod_tile_local_path("C:/data", hostile), fo4::lod::LodError);
}

// Detects (invariant): only worlds with a parseable LOD settings file are listed, and a missing file is skipped.
TEST(LodSurface, ListsOnlyWorldsWithSettingsAndSkipsMissingFiles) {
  const auto env = load_env(world_plugin(false, {"TestWorld", "MissingWorld"}));
  TempRoot root;
  write_settings(root.path, "TestWorld");
  const std::vector<std::filesystem::path> roots{root.path};
  const std::vector<std::filesystem::path> archives{};
  const auto assets = fo4::archive::AssetResolver::open_roots(roots, archives);
  const auto worlds = fo4::lod::list_lod_worlds(env, assets);
  ASSERT_EQ(worlds.size(), 1u);
  EXPECT_EQ(worlds[0].name, "TestWorld");
  EXPECT_EQ(worlds[0].settings.southwest_x, -96);
  EXPECT_EQ(worlds[0].settings.stride, 256);
  EXPECT_EQ(worlds[0].settings.level_min, 4);
  EXPECT_EQ(worlds[0].settings.level_max, 32);
}

// Detects (invariant): preview bytes differ from the writer output, or progress completes while unfinished.
TEST(LodSurface, PreviewMatchesTheWriterAndProgressCompletes) {
  const auto env = load_env(world_plugin(true, {"TestWorld"}));
  fo4::lod::LodWorld world;
  world.key = fo4::FormKey::parse("000800:Test.esp");
  world.name = "TestWorld";
  world.settings = fo4::lod::LodSettings{};
  const auto preview = fo4::lod::preview_terrain_tile(env, world, 4, 0, 0);
  const auto expected = fo4::lod::write_terrain_btr(
      fo4::lod::build_terrain_tile(env, world.key, world.settings, 4, 0, 0), world.name);
  EXPECT_EQ(preview, expected);
  const auto nif = fo4::nif::read_nif(preview);
  EXPECT_EQ(fo4::lod::check_lod_tile_structure(nif, fo4::lod::LodTileKind::terrain),
            fo4::lod::LodTileStructure::ok);
  fo4::lod::LodProgress progress;
  progress.tiles_total = 3;
  progress.tiles_done = 3;
  progress.tiles_rebuilt = 2;
  progress.tiles_skipped = 1;
  EXPECT_TRUE(fo4::lod::lod_progress_complete(progress));
  progress.tiles_skipped = 0;
  EXPECT_FALSE(fo4::lod::lod_progress_complete(progress));
  fo4::lod::LodProgress started;
  started.tiles_total = 3;
  EXPECT_FALSE(fo4::lod::lod_progress_complete(started));
  started.tiles_done = 3;
  started.tiles_rebuilt = 3;
  EXPECT_TRUE(fo4::lod::lod_progress_complete(started));
}

// Detects (invariant): the shipped Commonwealth settings must resolve through the real archive order.
TEST(LodSurfaceReal, ListsTheVanillaCommonwealthLodWorld) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  const std::filesystem::path data{dir};
  const std::filesystem::path master = data / "Fallout4.esm";
  if (!std::filesystem::exists(master)) GTEST_SKIP() << "no Fallout4.esm under " << dir;
  std::vector<std::filesystem::path> archives;
  try {
    const std::vector<std::string> plugins{"Fallout4.esm"};
    const std::vector<std::string> ini_archives{};
    archives = fo4::archive::archive_load_order(data, ini_archives, plugins);
  } catch (const std::exception&) {
    GTEST_SKIP() << "the archive load order could not be resolved";
  }
  if (archives.empty()) GTEST_SKIP() << "no archives resolved from the data folder";
  const std::vector<std::filesystem::path> roots{data};
  const auto assets = fo4::archive::AssetResolver::open_roots(roots, archives);
  const auto env = fo4::env::Environment::load(std::vector<std::filesystem::path>{master});
  const auto worlds = fo4::lod::list_lod_worlds(env, assets);
  std::cout << "LOD worlds found: " << worlds.size() << '\n';
  bool found_commonwealth = false;
  for (const auto& world : worlds) {
    std::cout << "  " << world.name << " southwest " << world.settings.southwest_x << ','
              << world.settings.southwest_y << " stride " << world.settings.stride << " levels "
              << world.settings.level_min << ".." << world.settings.level_max << '\n';
    // Invariant: no shipped world may carry a level outside the range the loader indexes, not only Commonwealth.
    EXPECT_LE(world.settings.level_max, 32) << world.name;
    EXPECT_LE(world.settings.level_min, world.settings.level_max) << world.name;
    if (world.name != "Commonwealth") continue;
    found_commonwealth = true;
    EXPECT_EQ(world.settings.southwest_x, -96);
    EXPECT_EQ(world.settings.southwest_y, -96);
    EXPECT_EQ(world.settings.stride, 256);
    EXPECT_EQ(world.settings.level_min, 4);
    EXPECT_EQ(world.settings.level_max, 32);
  }
  if (!found_commonwealth) GTEST_SKIP() << "Commonwealth LOD settings did not resolve from the archive order";
}

}  // namespace test_lod_surface_suite

namespace test_lod_terrain_skirt_suite {

namespace {

fo4::lod::WorldTerrain terrain_with(
    int cells,
    const std::function<float(int cx, int cy, std::size_t row, std::size_t column)>& height,
    bool with_water, float water_height) {
  fo4::lod::WorldTerrain terrain;
  for (int cy = 0; cy < cells; ++cy) {
    for (int cx = 0; cx < cells; ++cx) {
      fo4::env::LandHeightGrid grid{};
      for (std::size_t row = 0; row < fo4::env::k_land_grid; ++row) {
        for (std::size_t column = 0; column < fo4::env::k_land_grid; ++column) {
          grid.heights[row * fo4::env::k_land_grid + column] = height(cx, cy, row, column);
        }
      }
      const std::pair<std::int32_t, std::int32_t> key{cx, cy};
      terrain.land.grids.emplace(key, grid);
      if (with_water) terrain.water_heights.emplace(key, water_height);
    }
  }
  terrain.has_water = with_water;
  terrain.default_water_height = water_height;
  return terrain;
}

std::size_t unreferenced_land_vertices(const fo4::lod::TerrainTile& tile) {
  std::vector<bool> referenced(tile.land_vertices.size(), false);
  for (const auto index : tile.land_triangles) {
    if (index < referenced.size()) referenced[index] = true;
  }
  std::size_t missing = 0;
  for (const auto used : referenced) {
    if (!used) ++missing;
  }
  return missing;
}

// Invariant: lattice x, y are distinct, so a skirt twin is a vertex repeating an earlier x, y, even on partial borders.
std::size_t skirt_vertex_count(const fo4::lod::TerrainTile& tile) {
  std::set<std::pair<float, float>> seen;
  std::size_t twins = 0;
  for (const auto& vertex : tile.land_vertices) {
    if (!seen.emplace(vertex.x, vertex.y).second) ++twins;
  }
  return twins;
}

std::size_t land_index_at(const fo4::lod::TerrainTile& tile, std::size_t land_count, float x, float y) {
  for (std::size_t index = 0; index < land_count; ++index) {
    if (tile.land_vertices[index].x == x && tile.land_vertices[index].y == y) return index;
  }
  return land_count;
}

std::vector<std::array<std::uint16_t, 3>> skirt_triangles_of(const fo4::lod::TerrainTile& tile, std::size_t land,
                                                              const std::vector<std::pair<float, float>>& ring) {
  std::vector<std::array<std::uint16_t, 3>> expected;
  for (std::size_t k = 0; k < ring.size(); ++k) {
    const auto next = (k + 1) % ring.size();
    const auto top0 = land_index_at(tile, land, ring[k].first, ring[k].second);
    const auto top1 = land_index_at(tile, land, ring[next].first, ring[next].second);
    EXPECT_LT(top0, land) << k;
    EXPECT_LT(top1, land) << k;
    const auto bottom0 = land + k;
    const auto bottom1 = land + next;
    expected.push_back({static_cast<std::uint16_t>(top1), static_cast<std::uint16_t>(top0),
                        static_cast<std::uint16_t>(bottom0)});
    expected.push_back({static_cast<std::uint16_t>(top1), static_cast<std::uint16_t>(bottom0),
                        static_cast<std::uint16_t>(bottom1)});
  }
  std::sort(expected.begin(), expected.end());
  return expected;
}

std::vector<std::array<std::uint16_t, 3>> triangles_from(const fo4::lod::TerrainTile& tile, std::size_t first) {
  std::vector<std::array<std::uint16_t, 3>> got;
  for (std::size_t triangle = first; triangle < tile.land_triangles.size() / 3; ++triangle) {
    got.push_back({tile.land_triangles[triangle * 3], tile.land_triangles[triangle * 3 + 1],
                   tile.land_triangles[triangle * 3 + 2]});
  }
  std::sort(got.begin(), got.end());
  return got;
}

std::array<float, 3> triangle_normal(const fo4::lod::TerrainTile& tile, std::size_t triangle) {
  const auto& p0 = tile.land_vertices.at(tile.land_triangles.at(triangle * 3));
  const auto& p1 = tile.land_vertices.at(tile.land_triangles.at(triangle * 3 + 1));
  const auto& p2 = tile.land_vertices.at(tile.land_triangles.at(triangle * 3 + 2));
  const float e1[3] = {p1.x - p0.x, p1.y - p0.y, p1.z - p0.z};
  const float e2[3] = {p2.x - p0.x, p2.y - p0.y, p2.z - p0.z};
  return {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
}

}  // namespace

TEST(LodTerrainTile, AFlatLevelFourTileCarriesTheVanillaSkirtShape) {
  const auto terrain = terrain_with(4, [](int, int, std::size_t, std::size_t) { return -352.0f; }, false, 0.0f);
  const auto tile = fo4::lod::build_terrain_tile(terrain, fo4::lod::LodSettings{}, 4, 0, 0);
  ASSERT_EQ(tile.side, 3u);
  ASSERT_EQ(tile.land_vertices.size(), 17u);
  ASSERT_EQ(tile.land_triangles.size() / 3, 24u);
  const auto last = tile.side - 1;
  const auto land = tile.side * tile.side;
  const auto border = 4 * last;
  ASSERT_EQ(tile.land_vertices.size(), land + border);
  ASSERT_EQ(tile.land_triangles.size() / 3, 2 * last * last + 2 * border);
  const float spacing = 4096.0f / static_cast<float>(last);
  std::vector<std::pair<float, float>> ring;
  for (std::size_t i = 0; i < last; ++i) ring.emplace_back(static_cast<float>(i) * spacing, 0.0f);
  for (std::size_t i = 0; i < last; ++i) ring.emplace_back(4096.0f, static_cast<float>(i) * spacing);
  for (std::size_t i = last; i > 0; --i) ring.emplace_back(static_cast<float>(i) * spacing, 4096.0f);
  for (std::size_t i = last; i > 0; --i) ring.emplace_back(0.0f, static_cast<float>(i) * spacing);
  ASSERT_EQ(ring.size(), border);
  for (std::size_t k = 0; k < border; ++k) {
    const auto top0 = land_index_at(tile, land, ring[k].first, ring[k].second);
    ASSERT_LT(top0, land);
    const auto bottom0 = land + k;
    const auto& twin = tile.land_vertices[top0];
    const auto& skirt = tile.land_vertices[bottom0];
    EXPECT_FLOAT_EQ(skirt.x, ring[k].first) << k;
    EXPECT_FLOAT_EQ(skirt.y, ring[k].second) << k;
    EXPECT_FLOAT_EQ(skirt.u, twin.u) << k;
    EXPECT_FLOAT_EQ(skirt.v, twin.v) << k;
    EXPECT_FLOAT_EQ(skirt.u, skirt.x / 4096.0f) << k;
    EXPECT_FLOAT_EQ(skirt.v, 1.0f - skirt.y / 4096.0f) << k;
    EXPECT_FLOAT_EQ(twin.z, -88.0f) << k;
    EXPECT_FLOAT_EQ(skirt.z, -338.0f) << k;
  }
  EXPECT_EQ(triangles_from(tile, 2 * last * last), skirt_triangles_of(tile, land, ring));
  // Invariant: land triangles never touch a skirt vertex and wind counter-clockwise seen from above.
  for (std::size_t triangle = 0; triangle < 2 * last * last; ++triangle) {
    for (std::size_t corner = 0; corner < 3; ++corner) EXPECT_LT(tile.land_triangles[triangle * 3 + corner], land);
    EXPECT_GT(triangle_normal(tile, triangle)[2], 0.0f) << triangle;
  }
  // Invariant: every skirt triangle faces away from the tile centre, the same winding as the land.
  for (std::size_t triangle = 2 * last * last; triangle < tile.land_triangles.size() / 3; ++triangle) {
    float cx = 0.0f;
    float cy = 0.0f;
    for (std::size_t corner = 0; corner < 3; ++corner) {
      cx += tile.land_vertices[tile.land_triangles[triangle * 3 + corner]].x / 3.0f - 2048.0f / 3.0f;
      cy += tile.land_vertices[tile.land_triangles[triangle * 3 + corner]].y / 3.0f - 2048.0f / 3.0f;
    }
    const auto normal = triangle_normal(tile, triangle);
    EXPECT_GT(normal[0] * cx + normal[1] * cy, 0.0f) << triangle;
  }
}

TEST(LodTerrainTile, DropsTheSkirtByTheVanillaDepthOfEachLevelFromItsOwnLandVertex) {
  for (const auto& entry : {std::pair<std::int32_t, float>{4, 250.0f}, {8, 250.0f}, {16, 187.5f}, {32, 125.0f}}) {
    const std::int32_t level = entry.first;
    const float drop = entry.second;
    const auto terrain = terrain_with(
        level,
        [level](int cx, int cy, std::size_t row, std::size_t column) {
          const auto x = static_cast<float>(cx * 32) + static_cast<float>(column);
          const auto y = static_cast<float>(cy * 32) + static_cast<float>(row);
          return (x + 2.0f * y) * static_cast<float>(level) * 0.25f;
        },
        false, 0.0f);
    const auto tile = fo4::lod::build_terrain_tile(terrain, fo4::lod::LodSettings{}, level, 0, 0);
    const auto skirt = skirt_vertex_count(tile);
    ASSERT_GT(skirt, 0u) << level;
    const auto land = tile.land_vertices.size() - skirt;
    std::set<float> distinct;
    for (std::size_t k = 0; k < skirt; ++k) {
      const auto& bottom = tile.land_vertices[land + k];
      const auto twin = land_index_at(tile, land, bottom.x, bottom.y);
      ASSERT_LT(twin, land) << level << ' ' << k;
      EXPECT_NEAR(tile.land_vertices[twin].z - bottom.z, drop, 1e-3f) << level << ' ' << k;
      distinct.insert(bottom.z);
    }
    EXPECT_GT(distinct.size(), 4u) << level;
  }
}

TEST(LodTerrainTile, KeepsTheSkirtedLargestLatticeInsideTheIndexAndFileLimits) {
  const auto terrain = terrain_with(
      4,
      [](int cx, int cy, std::size_t row, std::size_t column) {
        return 40.0f * static_cast<float>((row * 7 + column * 3 + cx + cy) % 11);
      },
      false, 0.0f);
  const auto tile = fo4::lod::build_terrain_tile(terrain, fo4::lod::LodSettings{}, 4, 0, 0);
  ASSERT_EQ(tile.side, 33u);
  const auto land = tile.side * tile.side;
  const auto border = 4 * (tile.side - 1);
  EXPECT_EQ(tile.land_vertices.size(), land + border);
  EXPECT_EQ(tile.land_triangles.size() / 3, 2 * (tile.side - 1) * (tile.side - 1) + 2 * border);
  EXPECT_LE(tile.land_vertices.size(), 65535u);
  for (const auto index : tile.land_triangles) EXPECT_LT(index, tile.land_vertices.size());
  EXPECT_EQ(unreferenced_land_vertices(tile), 0u);
  const auto nif = fo4::nif::read_nif(fo4::lod::write_terrain_btr(tile, "Commonwealth"));
  const auto shapes = fo4::nif::read_shapes(nif);
  ASSERT_EQ(shapes.size(), 1u);
  EXPECT_EQ(shapes[0].uvs.size(), tile.land_vertices.size() * 2);
  EXPECT_EQ(shapes[0].tris.size(), tile.land_triangles.size());
}

TEST(LodTerrainTile, SkirtsOnlyTheBorderSpansThatHaveLand) {
  auto terrain = terrain_with(4, [](int, int, std::size_t, std::size_t) { return 10.0f; }, false, 0.0f);
  terrain.land.grids.erase(decltype(terrain.land.grids)::key_type{0, 0});
  const auto tile = fo4::lod::build_terrain_tile(terrain, fo4::lod::LodSettings{}, 4, 0, 0);
  ASSERT_EQ(tile.side, 5u);
  EXPECT_EQ(skirt_vertex_count(tile), 15u);
  EXPECT_EQ(tile.land_vertices.size(), 24u + 15u);
  EXPECT_EQ(tile.land_triangles.size() / 3, 30u + 2 * 14u);
  const auto land = tile.land_vertices.size() - 15u;
  for (std::size_t triangle = 30; triangle < tile.land_triangles.size() / 3; ++triangle) {
    bool on_missing_span = true;
    for (std::size_t corner = 0; corner < 3; ++corner) {
      const auto& vertex = tile.land_vertices.at(tile.land_triangles[triangle * 3 + corner]);
      if (!((vertex.y == 0.0f && vertex.x <= 1024.0f) || (vertex.x == 0.0f && vertex.y <= 1024.0f))) {
        on_missing_span = false;
      }
    }
    EXPECT_FALSE(on_missing_span) << triangle;
  }
  for (std::size_t index = land; index < tile.land_vertices.size(); ++index) {
    EXPECT_FALSE(tile.land_vertices[index].x == 0.0f && tile.land_vertices[index].y == 0.0f) << index;
  }
}

TEST(LodTerrainTile, SkirtsTheCutLineWhereTheLandExtentIsUnderFullWidth) {
  auto terrain = terrain_with(4, [](int, int, std::size_t, std::size_t) { return 10.0f; }, false, 0.0f);
  for (int cy = 0; cy < 4; ++cy) terrain.land.grids.erase({3, cy});
  const auto tile = fo4::lod::build_terrain_tile(terrain, fo4::lod::LodSettings{}, 4, 0, 0);
  ASSERT_EQ(tile.side, 5u);
  constexpr std::size_t land = 20;
  ASSERT_EQ(tile.land_vertices.size(), land + 14u);
  ASSERT_EQ(tile.land_triangles.size() / 3, 24u + 28u);
  std::vector<std::pair<float, float>> ring;
  for (int i = 0; i < 3; ++i) ring.emplace_back(static_cast<float>(i) * 1024.0f, 0.0f);
  for (int i = 0; i < 4; ++i) ring.emplace_back(3072.0f, static_cast<float>(i) * 1024.0f);
  for (int i = 3; i > 0; --i) ring.emplace_back(static_cast<float>(i) * 1024.0f, 4096.0f);
  for (int i = 4; i > 0; --i) ring.emplace_back(0.0f, static_cast<float>(i) * 1024.0f);
  for (std::size_t k = 0; k < ring.size(); ++k) {
    const auto& twin = tile.land_vertices[land_index_at(tile, land, ring[k].first, ring[k].second)];
    const auto& skirt = tile.land_vertices[land + k];
    EXPECT_FLOAT_EQ(skirt.x, ring[k].first) << k;
    EXPECT_FLOAT_EQ(skirt.y, ring[k].second) << k;
    EXPECT_FLOAT_EQ(twin.z - skirt.z, 250.0f) << k;
  }
  EXPECT_EQ(triangles_from(tile, 24), skirt_triangles_of(tile, land, ring));
  std::size_t on_cut_line = 0;
  for (std::size_t first = 72; first < tile.land_triangles.size(); first += 3) {
    const auto at_cut = [&](std::size_t corner) {
      return tile.land_vertices.at(tile.land_triangles[first + corner]).x == 3072.0f;
    };
    if (at_cut(0) && at_cut(1) && at_cut(2)) ++on_cut_line;
  }
  EXPECT_EQ(on_cut_line, 8u);
  for (const auto& vertex : tile.land_vertices) EXPECT_LE(vertex.x, 3072.0f);
}

TEST(LodTerrainTile, LeavesTheWaterShapeWithoutASkirt) {
  constexpr float k_water = 450.0f;
  const auto terrain = terrain_with(4, [](int, int, std::size_t, std::size_t) { return 10.0f; }, true, k_water);
  const auto tile = fo4::lod::build_terrain_tile(terrain, fo4::lod::LodSettings{}, 4, 0, 0);
  EXPECT_GT(skirt_vertex_count(tile), 0u);
  EXPECT_EQ(tile.water_cells, 16u);
  ASSERT_EQ(tile.water_shapes.size(), 1u);
  const auto& water = tile.water_shapes.front();
  EXPECT_EQ(water.vertices.size(), 64u);
  EXPECT_EQ(water.triangles.size() / 3, 32u);
  for (const auto& vertex : water.vertices) EXPECT_FLOAT_EQ(vertex.z, k_water / 4.0f);
  for (std::size_t first = 0; first + 2 < water.triangles.size(); first += 3) {
    const auto& p0 = water.vertices.at(water.triangles[first]);
    const auto& p1 = water.vertices.at(water.triangles[first + 1]);
    const auto& p2 = water.vertices.at(water.triangles[first + 2]);
    EXPECT_GT((p1.x - p0.x) * (p2.y - p0.y) - (p1.y - p0.y) * (p2.x - p0.x), 0.0f) << first / 3;
  }
  const auto nif = fo4::nif::read_nif(fo4::lod::write_terrain_btr(tile, "Commonwealth"));
  const auto shapes = fo4::nif::read_shapes(nif);
  ASSERT_EQ(shapes.size(), 2u);
  EXPECT_EQ(shapes[1].tris.size(), 96u);
}

}  // namespace test_lod_terrain_skirt_suite

namespace test_lod_object_merge_suite {

using fo4::lod::k_shipped_max_shapes_per_object_tile;
using fo4::lod::LodObject;
using fo4::lod::LodObjectPlan;
using fo4::lod::LodSettings;
using fo4::lod::plan_object_lod;

namespace {

constexpr double k_cell = 4096.0;

LodSettings commonwealth() {
  return LodSettings{-96, -96, 256, 4, 32};
}

LodObject at(double x, double y, std::string mesh = "mesh") { return LodObject{x, y, std::move(mesh)}; }

}  // namespace

// Detects: a placement that must map a world position to the measured cell-coordinate tile grid.
TEST(LodObjectPlan, MapsObjectsToTheMeasuredTileGrid) {
  const auto objects = std::vector<LodObject>{at(0.0, 0.0), at(-96.0 * k_cell, -96.0 * k_cell),
                                              at(-96.0 * k_cell + 3 * 16 * k_cell + 1.0,
                                                 -96.0 * k_cell + 5 * 16 * k_cell + 1.0)};
  const auto plan = plan_object_lod(objects, commonwealth(), 16);
  ASSERT_EQ(plan.tiles.size(), 3u);
  EXPECT_EQ(plan.tiles[0].x, -96);
  EXPECT_EQ(plan.tiles[0].y, -96);
  EXPECT_EQ(plan.tiles[1].x, -96 + 3 * 16);
  EXPECT_EQ(plan.tiles[1].y, -96 + 5 * 16);
  EXPECT_EQ(plan.tiles[2].x, 0);
  EXPECT_EQ(plan.tiles[2].y, 0);
  EXPECT_EQ(plan.tiles[0].objects, (std::vector<std::size_t>{1}));
  EXPECT_EQ(plan.tiles[1].objects, (std::vector<std::size_t>{2}));
  EXPECT_EQ(plan.tiles[2].objects, (std::vector<std::size_t>{0}));
}

// Detects: a floor division that must round a position southwest of the origin to the tile below it.
TEST(LodObjectPlan, UsesFloorDivisionForNegativeOffsets) {
  const auto objects = std::vector<LodObject>{at(-96.0 * k_cell - 1.0, -96.0 * k_cell - 1.0)};
  const auto plan = plan_object_lod(objects, commonwealth(), 16);
  ASSERT_EQ(plan.tiles.size(), 1u);
  EXPECT_EQ(plan.tiles[0].x, -96 - 16);
  EXPECT_EQ(plan.tiles[0].y, -96 - 16);
}

// Detects: a batch that must split once it passes the measured twelve-shape tile cap.
TEST(LodObjectPlan, SplitsWhenTheBatchExceedsTheMeasuredCap) {
  std::vector<LodObject> objects;
  for (int index = 0; index < 13; ++index) objects.push_back(at(0.0, 0.0));
  const auto plan = plan_object_lod(objects, commonwealth(), 16);
  ASSERT_EQ(plan.tiles.size(), 2u);
  EXPECT_EQ(plan.tiles[0].objects.size(), k_shipped_max_shapes_per_object_tile);
  EXPECT_EQ(plan.tiles[1].objects.size(), 1u);
  EXPECT_EQ(plan.split_tiles, 1u);
  EXPECT_EQ(plan.tiles[0].x, plan.tiles[1].x);
  EXPECT_EQ(plan.tiles[0].y, plan.tiles[1].y);
}

// Detects: an ordering that must sort tiles by coordinate while keeping the input object order inside a tile.
TEST(LodObjectPlan, OrdersTilesAndKeepsObjectOrder) {
  const auto objects = std::vector<LodObject>{at(0.0, 0.0, "b"), at(0.0, 0.0, "a"),
                                              at(-96.0 * k_cell, -96.0 * k_cell, "c")};
  const auto plan = plan_object_lod(objects, commonwealth(), 16);
  ASSERT_EQ(plan.tiles.size(), 2u);
  EXPECT_EQ(plan.tiles[0].y, -96);
  EXPECT_EQ(plan.tiles[0].objects, (std::vector<std::size_t>{2}));
  EXPECT_EQ(plan.tiles[1].y, 0);
  EXPECT_EQ(plan.tiles[1].objects, (std::vector<std::size_t>{0, 1}));
}

// Detects: a non-finite position that must be dropped and counted instead of mapped into a tile.
TEST(LodObjectPlan, DropsNonFinitePositions) {
  const auto objects = std::vector<LodObject>{
      at(std::numeric_limits<double>::quiet_NaN(), 0.0),
      at(0.0, std::numeric_limits<double>::infinity()), at(0.0, 0.0)};
  const auto plan = plan_object_lod(objects, commonwealth(), 16);
  EXPECT_EQ(plan.dropped_objects, 2u);
  ASSERT_EQ(plan.tiles.size(), 1u);
  EXPECT_EQ(plan.tiles[0].objects, (std::vector<std::size_t>{2}));
}

// Detects: levels and caps that must be refused instead of producing an unusable grid.
TEST(LodObjectPlan, RejectsInvalidLevelsAndCaps) {
  const auto objects = std::vector<LodObject>{at(0.0, 0.0)};
  EXPECT_THROW(plan_object_lod(objects, commonwealth(), 3), std::invalid_argument);
  EXPECT_THROW(plan_object_lod(objects, commonwealth(), 2), std::invalid_argument);
  EXPECT_THROW(plan_object_lod(objects, commonwealth(), 64), std::invalid_argument);
  EXPECT_THROW(plan_object_lod(objects, commonwealth(), 16, 0), std::invalid_argument);
}

// Detects: an empty listing that must produce an empty plan with zero counters.
TEST(LodObjectPlan, HandlesAnEmptyListing) {
  const auto plan = plan_object_lod({}, commonwealth(), 16);
  EXPECT_TRUE(plan.tiles.empty());
  EXPECT_EQ(plan.split_tiles, 0u);
  EXPECT_EQ(plan.dropped_objects, 0u);
}

// Detects: a finite position far outside the cell range, which must be dropped instead of cast out of range.
TEST(LodObjectPlan, DropsPositionsFarOutsideTheCellRange) {
  const auto objects = std::vector<LodObject>{at(1.0e300, 0.0), at(0.0, -1.0e300), at(0.0, 0.0)};
  const auto plan = plan_object_lod(objects, commonwealth(), 16);
  EXPECT_EQ(plan.dropped_objects, 2u);
  ASSERT_EQ(plan.tiles.size(), 1u);
  EXPECT_EQ(plan.tiles[0].objects, (std::vector<std::size_t>{2}));
}

}  // namespace test_lod_object_merge_suite

namespace test_lod_determinism_suite {

namespace {

using namespace fo4::test::envnode;
using namespace fo4::test::envnode::capi_lod;

// Invariant: determinism is compared on relative paths and raw bytes, so two temp roots compare entry for entry.
using Tree = std::map<std::string, std::vector<std::byte>>;

Tree snapshot_tree(const std::filesystem::path& root) {
  Tree tree;
  std::error_code status;
  for (std::filesystem::recursive_directory_iterator it(root, status), end; !status && it != end;
       it.increment(status)) {
    std::error_code file_status;
    if (!it->is_regular_file(file_status)) continue;
    tree.emplace(it->path().lexically_relative(root).generic_string(), read_bytes(it->path()));
  }
  return tree;
}

// Invariant: extension comparison folds case, because tiles are written .BTO/.btr.
std::string folded_extension(std::string_view relative) {
  const auto dot = relative.rfind('.');
  const auto slash = relative.find_last_of("/\\");
  if (dot == std::string_view::npos || (slash != std::string_view::npos && dot < slash)) return std::string{};
  std::string extension{relative.substr(dot)};
  for (auto& ch : extension) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return extension;
}

std::size_t count_extension(const Tree& tree, std::string_view extension) {
  std::size_t count = 0;
  for (const auto& entry : tree) {
    if (folded_extension(entry.first) == extension) ++count;
  }
  return count;
}

// Invariant: a missing, extra or edited file is the failure, so sizes then bytes are compared per relative path.
void expect_same_tree(const Tree& left, std::string_view left_label, const Tree& right,
                      std::string_view right_label) {
  ASSERT_EQ(left.size(), right.size()) << left_label << " holds " << left.size() << " files, " << right_label
                                       << " holds " << right.size();
  for (const auto& [relative, bytes] : left) {
    const auto found = right.find(relative);
    ASSERT_NE(found, right.end()) << relative << " exists only in " << left_label;
    const auto& other = found->second;
    EXPECT_TRUE(bytes.size() == other.size() && std::equal(bytes.begin(), bytes.end(), other.begin()))
        << relative << " differs between " << left_label << " and " << right_label << " (" << bytes.size()
        << " vs " << other.size() << " bytes)";
  }
}

struct GenerateRun {
  radicle_status status{RADICLE_STATUS_INTERNAL_ERROR};
  std::string report;
  std::string ledger;
  std::string error;
};

// Invariant: both sessions must load the same plugin file, because the ledger hash covers the absolute input path.
GenerateRun generate_into(const std::string& plugin_paths, const std::string& data_dir) {
  GenerateRun run;
  radicle_lod* lod = nullptr;
  run.status = radicle_lod_open(plugin_paths.c_str(), data_dir.c_str(), "", &lod);
  if (run.status != RADICLE_STATUS_OK || lod == nullptr) {
    const char* raw_error = radicle_last_error();
    run.error = raw_error == nullptr ? std::string{} : std::string{raw_error};
    if (lod != nullptr) radicle_lod_destroy(lod);
    return run;
  }
  uint8_t* report = nullptr;
  size_t report_size = 0;
  uint8_t* ledger = nullptr;
  size_t ledger_size = 0;
  run.status = radicle_lod_generate_json(lod, "", 1, &report, &report_size, &ledger, &ledger_size);
  // Constraint: radicle_free_bytes clears the last error, so it is read before either buffer is released.
  const char* raw_error = radicle_last_error();
  run.error = raw_error == nullptr ? std::string{} : std::string{raw_error};
  run.report = text_of(report, report_size);
  run.ledger = text_of(ledger, ledger_size);
  release(report);
  release(ledger);
  radicle_lod_destroy(lod);
  return run;
}

}  // namespace

// Detects (regression): worker ordering leaking into the written rows, or one build buffer shared by workers.
TEST(LodDeterminism, RewritesIdenticalTilesObjectsAtlasesAndLedgerAcrossRuns) {
  const Fixture first;
  object_lod_prepare(first, ObjectLodRefs::two_tiles);
  const auto first_inputs = snapshot_tree(first.root);
  const auto first_run = generate_into(first.plugin_paths, first.data_dir);
  ASSERT_EQ(first_run.status, RADICLE_STATUS_OK) << first_run.error;
  ASSERT_FALSE(first_run.report.empty());
  ASSERT_FALSE(first_run.ledger.empty());
  const auto first_tree = snapshot_tree(first.root);

  const Fixture second;
  ASSERT_NE(second.root.string(), first.root.string());
  object_lod_prepare(second, ObjectLodRefs::two_tiles);
  // Constraint: the ledger hash covers each loose input's write time, so the second fixture must carry the first's.
  for (const auto mesh_name : k_object_lod_meshes) {
    const auto relative = std::filesystem::path{"Meshes"} / std::string{mesh_name};
    std::filesystem::last_write_time(second.root / relative, std::filesystem::last_write_time(first.root / relative));
  }
  const auto second_inputs = snapshot_tree(second.root);
  // Invariant: a byte difference below must be generator non-determinism, never differing fixture inputs.
  expect_same_tree(second_inputs, "second fixture inputs", first_inputs, "first fixture inputs");
  const auto second_run = generate_into(first.plugin_paths, second.data_dir);
  ASSERT_EQ(second_run.status, RADICLE_STATUS_OK) << second_run.error;
  const auto second_tree = snapshot_tree(second.root);

  // Detects (regression): a write ordering that depends on worker scheduling, so the two folders disagree.
  expect_same_tree(second_tree, "second run", first_tree, "first run");
  EXPECT_EQ(second_run.ledger, first_run.ledger);
  EXPECT_EQ(second_run.report, first_run.report);

  // Invariant: the compared tree must hold terrain tiles, object tiles and both atlas sets.
  EXPECT_EQ(count_extension(first_tree, ".btr"), 4u);
  // Invariant: two placed references per level give two object tiles per shipped level, so pass two maps several tiles.
  EXPECT_EQ(count_extension(first_tree, ".bto"), 8u);
  EXPECT_EQ(count_extension(first_tree, ".dds"), 11u);
  EXPECT_NE(first_run.ledger.find("|terrain|"), std::string::npos);
  EXPECT_NE(first_run.ledger.find("|object|"), std::string::npos);
  EXPECT_NE(first_run.ledger.find("|texture|"), std::string::npos);

  // Detects (regression): a rewrite ordering that differs on the second pass over current tiles.
  const auto third_run = generate_into(first.plugin_paths, first.data_dir);
  ASSERT_EQ(third_run.status, RADICLE_STATUS_OK) << third_run.error;
  EXPECT_EQ(third_run.ledger, first_run.ledger);
  EXPECT_EQ(third_run.report, first_run.report);
  expect_same_tree(snapshot_tree(first.root), "third run", first_tree, "first run");
}

}  // namespace test_lod_determinism_suite
