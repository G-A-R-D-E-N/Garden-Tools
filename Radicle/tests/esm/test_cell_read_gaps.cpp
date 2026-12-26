#include "env_node_fixture.hpp"
#include "fo4/c_api_cell.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_terrain.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>

namespace sec_test_cell_read_gaps {
using namespace fo4::test::envnode;
using nlohmann::json;
using fo4::test::ByteWriter;

namespace {

constexpr const char* k_plugin = "Read.esp";
constexpr std::uint32_t k_deleted_flag = 0x20;

radicle_form_key key(std::uint32_t local) { return {k_plugin, local}; }

Sub edid(std::string_view text) { return {"EDID", zstring(text)}; }

Sub link(std::string_view signature, std::uint32_t target) { return {std::string(signature), bytes_of({target})}; }

std::vector<std::byte> position(float x, float y, float z) { return floats({x, y, z, 0.0f, 0.0f, 0.0f}); }

std::vector<std::byte> xesp(std::uint32_t parent) {
  ByteWriter out;
  out.u32(parent);
  out.u8(1);
  out.u8(0);
  out.u8(0);
  out.u8(0);
  return out.bytes;
}

std::vector<std::byte> xapr(std::uint32_t parent) {
  ByteWriter out;
  out.u32(parent);
  out.f32(2.5f);
  return out.bytes;
}

std::vector<std::byte> xtel(std::uint32_t door) {
  ByteWriter out;
  out.u32(door);
  for (int index = 0; index < 6; ++index) out.f32(static_cast<float>(index));
  out.u32(0);
  return out.bytes;
}

std::vector<std::byte> xloc(std::uint8_t level, std::uint32_t lock_key, std::uint8_t flags) {
  ByteWriter out;
  out.u8(level);
  out.u8(0);
  out.u8(0);
  out.u8(0);
  out.u32(lock_key);
  out.u8(flags);
  for (int index = 0; index < 7; ++index) out.u8(0);
  return out.bytes;
}

Node placed(std::uint32_t id, std::string_view name, std::vector<Sub> extra = {}) {
  std::vector<Sub> subs{edid(name), {"DATA", position(static_cast<float>(id & 0xFF), 2.0f, 3.0f)}};
  for (auto& sub : extra) subs.push_back(std::move(sub));
  return rec("REFR", id, std::move(subs));
}

std::vector<std::byte> land_flags() { return bytes_of({7u}); }

std::vector<std::byte> grid3(std::uint8_t seed) {
  std::vector<std::byte> out(fo4::env::k_land_vertices * 3);
  for (std::size_t index = 0; index < out.size(); ++index) out[index] = std::byte{static_cast<std::uint8_t>(seed + index)};
  return out;
}

std::vector<std::byte> layer(std::uint32_t texture, std::uint8_t quadrant, std::uint16_t number) {
  ByteWriter out;
  out.u32(texture);
  out.u8(quadrant);
  out.u8(0);
  out.u16(number);
  return out.bytes;
}

std::vector<std::byte> alpha_entries() {
  ByteWriter out;
  out.u16(5);
  out.u16(0);
  out.f32(0.5f);
  out.u16(288);
  out.u16(0);
  out.f32(1.0f);
  return out.bytes;
}

std::vector<std::byte> weather_colors() {
  std::vector<std::byte> out(19 * 8 * 4, std::byte{0});
  const auto set = [&](std::size_t group, std::size_t time, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    const auto offset = (group * 8 + time) * 4;
    out[offset] = std::byte{r};
    out[offset + 1] = std::byte{g};
    out[offset + 2] = std::byte{b};
  };
  set(0, 0, 10, 20, 30);
  set(1, 1, 40, 50, 60);
  return out;
}

std::vector<std::byte> weather_fog() {
  auto out = floats({1.0f, 2.0f, 3.0f, 4.0f});
  out.resize(72, std::byte{0});
  return out;
}

std::vector<std::byte> world_map_bounds() {
  ByteWriter out;
  out.i32(2);
  out.i32(3);
  out.u16(static_cast<std::uint16_t>(-3));
  out.u16(4);
  out.u16(5);
  out.u16(static_cast<std::uint16_t>(-6));
  return out.bytes;
}

std::vector<std::byte> wctr() {
  ByteWriter out;
  out.u16(7);
  out.u16(static_cast<std::uint16_t>(-8));
  return out.bytes;
}

std::vector<std::byte> region_data_header(std::uint32_t type) {
  ByteWriter out;
  out.u32(type);
  out.u8(1);
  out.u8(5);
  out.u16(0);
  return out.bytes;
}

std::vector<std::byte> region_weather() {
  ByteWriter out;
  out.u32(0x807);
  out.u32(50);
  out.u32(0);
  return out.bytes;
}

std::vector<std::byte> region_points() {
  ByteWriter out;
  out.f32(0.0f);
  out.f32(0.0f);
  out.f32(100.0f);
  out.f32(200.0f);
  return out.bytes;
}

std::vector<std::byte> plugin() {
  std::vector<Node> exterior_cells{
      rec("CELL", 0x802, {{"XCLC", capi_lod::xclc(0, 0)}}),
      grp(0x802, 6,
          {grp(0x802, 8, {rec("NAVM", 0x831)}),
           grp(0x802, 9,
               {rec("LAND", 0x812,
                    {{"DATA", land_flags()}, {"VHGT", capi_lod::vhgt(2.0f)}, {"VCLR", grid3(9)},
                     {"BTXT", layer(0x810, 0, 0xFFFF)}, {"ATXT", layer(0x811, 0, 1)}, {"VTXT", alpha_entries()}}),
                rec("NAVM", 0x830),
                placed(0x820, "Subject",
                       {{"XESP", xesp(0x821)},
                        {"XLKR", bytes_of({0x840, 0x822})},
                        {"XAPR", xapr(0x823)},
                        {"XTEL", xtel(0x824)},
                        {"XLOC", xloc(25, 0x825, 4)}}),
                placed(0x821, "EnableTarget"), placed(0x822, "LinkTarget"), placed(0x823, "ActivateTarget"),
                placed(0x824, "DoorTarget"),
                placed(0x826, "Referrer",
                       {{"XESP", xesp(0x820)},
                        {"XLKR", bytes_of({0x840, 0x820})},
                        {"XAPR", xapr(0x820)},
                        {"XTEL", xtel(0x820)}}),
                placed(0x827, "Dangling", {{"XESP", xesp(0x8FF)}}),
                rec("REFR", 0x828, {edid("Gone"), {"DATA", position(1.0f, 2.0f, 3.0f)}, {"XESP", xesp(0x821)}}, k_deleted_flag)})}),
      rec("CELL", 0x803, {{"XCLC", capi_lod::xclc(1, 0)}}),
      grp(0x803, 6, {grp(0x803, 9, {rec("LAND", 0x813, {{"DATA", land_flags()}})})})};

  std::vector<Node> world{
      rec("WRLD", 0x800,
          {edid("ReadWorld"), link("CNAM", 0x806), {"MNAM", world_map_bounds()},
           {"ONAM", floats({1.5f, 2.0f, 3.0f, 4.0f})}, {"NAMA", floats({0.75f})}, {"WCTR", wctr()},
           link("ZNAM", 0x80A), link("XEZN", 0x80B), link("XLCN", 0x80C), {"ICON", zstring("Textures\\Maps\\World.dds")}}),
      grp(0x800, 1, {grp(0, 4, {grp(0, 5, std::move(exterior_cells))})})};

  std::vector<Node> interior{
      grp(0, 2, {grp(0, 3, {rec("CELL", 0x804, {{"DATA", {std::byte{1}}}})})})};

  ByteWriter timing;
  for (const std::uint8_t value : std::initializer_list<std::uint8_t>{36, 48, 108, 120, 0, 0}) timing.u8(value);

  ByteWriter climate_weather;
  climate_weather.u32(0x807);
  climate_weather.u32(75);
  climate_weather.u32(0);

  ByteWriter rclr;
  for (const std::uint8_t value : std::initializer_list<std::uint8_t>{255, 0, 0, 0}) rclr.u8(value);

  return make_plugin(
      {}, {top("WRLD", {std::move(world[0]), std::move(world[1]), rec("WRLD", 0x801, {edid("PlainWorld")})}),
           top("CELL", std::move(interior)),
           top("CLMT", {rec("CLMT", 0x806, {edid("ReadClimate"), {"WLST", climate_weather.bytes}, {"TNAM", timing.bytes}})}),
           top("WTHR", {rec("WTHR", 0x807, {edid("ClearWx"), {"NAM0", weather_colors()}, {"FNAM", weather_fog()}})}),
           top("KYWD", {rec("KYWD", 0x840, {edid("LinkKW")})}),
           top("LTEX", {rec("LTEX", 0x810, {edid("Dirt"), link("TNAM", 0x850)}),
                        rec("LTEX", 0x811, {edid("Grass"), link("TNAM", 0x851)})}),
           top("TXST", {rec("TXST", 0x850, {{"TX00", zstring("Landscape\\Dirt01_d.dds")}}),
                        rec("TXST", 0x851, {{"TX00", zstring("Landscape\\Grass01_d.dds")}})}),
           top("REGN",
               {rec("REGN", 0x860,
                    {edid("ReadRegion"), {"RCLR", rclr.bytes}, link("WNAM", 0x800), {"RPLI", bytes_of({3u})},
                     {"RPLD", region_points()}, {"RDAT", region_data_header(3)}, {"RDWT", region_weather()}}),
                rec("REGN", 0x861, {edid("OtherRegion"), link("WNAM", 0x801)}),
                rec("REGN", 0x862, {edid("BadRegion"), link("WNAM", 0x800), {"RPLD", region_points()}})})});
}

json take(char* text) {
  EXPECT_NE(text, nullptr);
  if (text == nullptr) return json();
  auto out = json::parse(text);
  radicle_free_text(text);
  return out;
}

const json* relation(const json& result, const std::string& kind) {
  for (const auto& entry : result["relations"]) {
    if (entry["kind"] == kind) return &entry;
  }
  return nullptr;
}

class CellReadGaps : public ::testing::Test {
protected:
  void SetUp() override {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    root_ = std::filesystem::temp_directory_path() / ("radicle_cell_read_gaps_" + std::to_string(stamp));
    capi_lod::write_bytes(root_ / k_plugin, plugin());
    const auto path = (root_ / k_plugin).string();
    const char* paths[] = {path.c_str()};
    ASSERT_EQ(radicle_env_load(paths, 1, &env_), RADICLE_STATUS_OK) << radicle_last_error();
  }

  void TearDown() override {
    radicle_env_destroy(env_);
    std::error_code ignored;
    std::filesystem::remove_all(root_, ignored);
  }

  const radicle_record* winner(std::uint32_t local) {
    const radicle_record* out = nullptr;
    EXPECT_EQ(radicle_env_winner(env_, key(local), &out), RADICLE_STATUS_OK) << radicle_last_error();
    return out;
  }

  std::filesystem::path root_;
  radicle_env* env_{nullptr};
};

}  // namespace

TEST_F(CellReadGaps, ReferenceRelationsClassifyEveryLinkBothWays) {
  char* text = nullptr;
  ASSERT_EQ(radicle_env_reference_relations(env_, key(0x820), &text), RADICLE_STATUS_OK) << radicle_last_error();
  const auto result = take(text);
  EXPECT_EQ(result["relations"].size(), 8u);
  const std::pair<const char*, const char*> expected[] = {
      {"enableParent", "EnableTarget"}, {"linkedRef", "LinkTarget"},  {"activateParent", "ActivateTarget"},
      {"teleportDoor", "DoorTarget"},   {"enableChild", "Referrer"},  {"linkedFrom", "Referrer"},
      {"activateChild", "Referrer"},    {"teleportFrom", "Referrer"}};
  for (const auto& [kind, name] : expected) {
    const auto* entry = relation(result, kind);
    ASSERT_NE(entry, nullptr) << kind;
    EXPECT_EQ((*entry)["editorId"], name) << kind;
    EXPECT_EQ((*entry)["missing"], false) << kind;
    EXPECT_FALSE((*entry)["cell"].is_null()) << kind;
  }
  const auto* linked = relation(result, "linkedRef");
  ASSERT_NE(linked, nullptr);
  EXPECT_EQ((*linked)["keyword"]["editorId"], "LinkKW");
  EXPECT_EQ((*linked)["signature"], "REFR");
  EXPECT_FALSE(result["cell"].is_null());
  EXPECT_FLOAT_EQ(result["position"]["x"].get<float>(), static_cast<float>(0x20));
}

TEST_F(CellReadGaps, ReferenceRelationsSkipADeletedReferrer) {
  char* text = nullptr;
  ASSERT_EQ(radicle_env_reference_relations(env_, key(0x821), &text), RADICLE_STATUS_OK) << radicle_last_error();
  const auto result = take(text);
  ASSERT_EQ(result["relations"].size(), 1u);
  EXPECT_EQ(result["relations"][0]["kind"], "enableChild");
  EXPECT_EQ(result["relations"][0]["editorId"], "Subject");
}

TEST_F(CellReadGaps, ReferenceRelationsFlagADanglingTargetAsMissing) {
  char* text = nullptr;
  ASSERT_EQ(radicle_env_reference_relations(env_, key(0x827), &text), RADICLE_STATUS_OK) << radicle_last_error();
  const auto result = take(text);
  ASSERT_EQ(result["relations"].size(), 1u);
  const auto& entry = result["relations"][0];
  EXPECT_EQ(entry["kind"], "enableParent");
  EXPECT_EQ(entry["missing"], true);
  EXPECT_TRUE(entry["editorId"].is_null());
  EXPECT_TRUE(entry["position"].is_null());
}

TEST_F(CellReadGaps, ReferenceRelationsRejectBadInput) {
  char* text = nullptr;
  EXPECT_EQ(radicle_env_reference_relations(env_, key(0x8EE), &text), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(text, nullptr);
  EXPECT_EQ(radicle_env_reference_relations(env_, key(0x800), &text), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_reference_relations(env_, radicle_form_key{nullptr, 0}, &text), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_reference_relations(nullptr, key(0x820), &text), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_reference_relations(env_, key(0x820), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(CellReadGaps, PlacedReferenceReportsItsLock) {
  radicle_placed_ref* locked = nullptr;
  ASSERT_EQ(radicle_placed_ref_decode(env_, winner(0x820), &locked), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(locked->has_lock, 1);
  EXPECT_EQ(locked->lock_level, 25);
  EXPECT_STREQ(locked->lock_key.plugin, k_plugin);
  EXPECT_EQ(locked->lock_key.local_id, 0x825u);
  EXPECT_EQ(locked->lock_flags, 4);
  radicle_placed_ref_free(locked);

  radicle_placed_ref* plain = nullptr;
  ASSERT_EQ(radicle_placed_ref_decode(env_, winner(0x821), &plain), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(plain->has_lock, 0);
  EXPECT_EQ(plain->lock_key.plugin, nullptr);
  radicle_placed_ref_free(plain);
}

TEST_F(CellReadGaps, RegionDecodesAreasAndDataEntries) {
  char* text = nullptr;
  ASSERT_EQ(radicle_region_decode_json(env_, winner(0x860), &text), RADICLE_STATUS_OK) << radicle_last_error();
  const auto result = take(text);
  EXPECT_EQ(result["editorId"], "ReadRegion");
  EXPECT_EQ(result["mapColor"], json::array({255, 0, 0}));
  ASSERT_EQ(result["areas"].size(), 1u);
  EXPECT_EQ(result["areas"][0]["edgeFalloff"], 3);
  ASSERT_EQ(result["areas"][0]["points"].size(), 2u);
  EXPECT_FLOAT_EQ(result["areas"][0]["points"][1][0].get<float>(), 100.0f);
  EXPECT_FLOAT_EQ(result["areas"][0]["points"][1][1].get<float>(), 200.0f);
  ASSERT_EQ(result["entries"].size(), 1u);
  const auto& entry = result["entries"][0];
  EXPECT_EQ(entry["type"], 3);
  EXPECT_EQ(entry["priority"], 5);
  ASSERT_EQ(entry["weathers"].size(), 1u);
  EXPECT_EQ(entry["weathers"][0]["chance"], 50);
  EXPECT_TRUE(entry["weathers"][0]["global"].is_null());
}

TEST_F(CellReadGaps, RegionDecodeRejectsWrongAndMalformedRecords) {
  char* text = nullptr;
  EXPECT_EQ(radicle_region_decode_json(env_, winner(0x800), &text), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(text, nullptr);
  EXPECT_EQ(radicle_region_decode_json(env_, winner(0x862), &text), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(text, nullptr);
  EXPECT_EQ(radicle_region_decode_json(env_, nullptr, &text), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(CellReadGaps, WorldRegionsListsOnlyThatWorldAndReportsUnreadableOnes) {
  char* text = nullptr;
  ASSERT_EQ(radicle_env_world_regions_json(env_, key(0x800), &text), RADICLE_STATUS_OK) << radicle_last_error();
  const auto result = take(text);
  ASSERT_EQ(result["regions"].size(), 1u);
  EXPECT_EQ(result["regions"][0]["editorId"], "ReadRegion");
  ASSERT_EQ(result["unreadable"].size(), 1u);
  EXPECT_FALSE(result["unreadable"][0]["error"].get<std::string>().empty());

  ASSERT_EQ(radicle_env_world_regions_json(env_, key(0x801), &text), RADICLE_STATUS_OK);
  const auto other = take(text);
  ASSERT_EQ(other["regions"].size(), 1u);
  EXPECT_EQ(other["regions"][0]["editorId"], "OtherRegion");

  EXPECT_EQ(radicle_env_world_regions_json(env_, radicle_form_key{nullptr, 0}, &text), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(CellReadGaps, CellSkyReadsTheWorldClimateWeatherColours) {
  char* text = nullptr;
  ASSERT_EQ(radicle_env_cell_sky_json(env_, key(0x802), &text), RADICLE_STATUS_OK) << radicle_last_error();
  const auto result = take(text);
  EXPECT_FALSE(result["climateFormKey"].is_null());
  EXPECT_NEAR(result["timing"]["sunriseBegin"].get<float>(), 6.0f, 1e-4f);
  EXPECT_NEAR(result["timing"]["sunsetEnd"].get<float>(), 20.0f, 1e-4f);
  ASSERT_EQ(result["weathers"].size(), 1u);
  const auto& weather = result["weathers"][0];
  EXPECT_EQ(weather["editorId"], "ClearWx");
  EXPECT_EQ(weather["chance"], 75);
  ASSERT_EQ(weather["colors"]["skyUpper"].size(), 8u);
  EXPECT_EQ(weather["colors"]["skyUpper"][0], json::array({10, 20, 30}));
  EXPECT_EQ(weather["colors"]["fogNear"][1], json::array({40, 50, 60}));
  EXPECT_EQ(weather["fog"], json::array({1.0, 2.0, 3.0, 4.0}));
  EXPECT_TRUE(result["failed"].empty());
}

TEST_F(CellReadGaps, CellSkyHasNoClimateForAnInteriorAndRejectsAnUnknownCell) {
  char* text = nullptr;
  ASSERT_EQ(radicle_env_cell_sky_json(env_, key(0x804), &text), RADICLE_STATUS_OK) << radicle_last_error();
  const auto result = take(text);
  EXPECT_TRUE(result["climateFormKey"].is_null());
  EXPECT_TRUE(result["weathers"].empty());
  EXPECT_EQ(radicle_env_cell_sky_json(env_, key(0x8EE), &text), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(text, nullptr);
}

TEST_F(CellReadGaps, WorldTerrainDescribesHeightsColoursAndTexturedLayers) {
  radicle_world_terrain* terrain = nullptr;
  ASSERT_EQ(radicle_env_world_terrain(env_, key(0x800), 0, 0, 1, 0, &terrain), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_NE(terrain, nullptr);
  EXPECT_EQ(terrain->cell_count, 1u);
  EXPECT_EQ(terrain->malformed_cells, 1u);
  const auto& cell = terrain->cells[0];
  EXPECT_EQ(cell.grid_x, 0);
  EXPECT_EQ(cell.grid_y, 0);
  EXPECT_EQ(cell.cell.local_id, 0x802u);
  EXPECT_STREQ(cell.cell.plugin, k_plugin);
  EXPECT_EQ(cell.height_base, 2.0f);
  ASSERT_EQ(cell.height_count, 1089u);
  EXPECT_EQ(cell.heights[0], 16.0f);
  ASSERT_EQ(cell.color_count, 1089u * 3u);
  EXPECT_EQ(cell.colors[0], 9);
  ASSERT_EQ(cell.layer_count, 2u);
  EXPECT_STREQ(cell.layers[0].diffuse, "Landscape\\Dirt01_d.dds");
  EXPECT_STREQ(cell.layers[1].diffuse, "Landscape\\Grass01_d.dds");
  ASSERT_EQ(cell.layers[0].weight_count, 1089u);
  EXPECT_NEAR(cell.layers[0].weights[0], 1.0f, 1e-5f);
  EXPECT_NEAR(cell.layers[1].weights[5], 0.5f, 1e-5f);
  radicle_world_terrain_free(terrain);
  radicle_world_terrain_free(nullptr);
}

TEST_F(CellReadGaps, WorldTerrainHonoursTheLayerLimitAndSkipsEmptyGrid) {
  radicle_world_terrain* terrain = nullptr;
  ASSERT_EQ(radicle_env_world_terrain(env_, key(0x800), 0, 0, 0, 1, &terrain), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(terrain->cell_count, 1u);
  EXPECT_EQ(terrain->malformed_cells, 0u);
  EXPECT_EQ(terrain->cells[0].layer_count, 1u);
  radicle_world_terrain_free(terrain);

  ASSERT_EQ(radicle_env_world_terrain(env_, key(0x800), 40, 40, 2, 0, &terrain), RADICLE_STATUS_OK);
  EXPECT_EQ(terrain->cell_count, 0u);
  EXPECT_EQ(terrain->cells, nullptr);
  radicle_world_terrain_free(terrain);
}

TEST_F(CellReadGaps, WorldTerrainRejectsAWindowOutsideTheCellGrid) {
  radicle_world_terrain* terrain = nullptr;
  EXPECT_EQ(radicle_env_world_terrain(env_, key(0x800), std::numeric_limits<std::int32_t>::max(), 0, 1, 0, &terrain),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_world_terrain(env_, key(0x800), 0, std::numeric_limits<std::int32_t>::min(), 1, 0, &terrain),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(terrain, nullptr);
  const auto top = std::numeric_limits<std::int32_t>::max();
  const auto bottom = std::numeric_limits<std::int32_t>::min();
  ASSERT_EQ(radicle_env_world_terrain(env_, key(0x800), top, bottom, 0, 0, &terrain), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(terrain->cell_count, 0u);
  radicle_world_terrain_free(terrain);
}

TEST_F(CellReadGaps, WorldTerrainRejectsBadArguments) {
  radicle_world_terrain* terrain = nullptr;
  EXPECT_EQ(radicle_env_world_terrain(env_, key(0x800), 0, 0, 5, 0, &terrain), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_world_terrain(env_, key(0x800), 0, 0, -1, 0, &terrain), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_world_terrain(env_, key(0x800), 0, 0, 1, 9, &terrain), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_world_terrain(env_, key(0x8EE), 0, 0, 1, 0, &terrain), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_env_world_terrain(env_, radicle_form_key{nullptr, 0}, 0, 0, 1, 0, &terrain), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_world_terrain(env_, key(0x800), 0, 0, 1, 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(terrain, nullptr);
}

TEST_F(CellReadGaps, LandscapePaintGivesColoursAndAlphaWithExplicitLengths) {
  radicle_land_paint* paint = nullptr;
  ASSERT_EQ(radicle_landscape_paint(env_, winner(0x812), &paint), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_NE(paint, nullptr);
  EXPECT_EQ(paint->has_flags, 1);
  EXPECT_EQ(paint->flags, 7u);
  ASSERT_EQ(paint->color_count, 1089u * 3u);
  EXPECT_EQ(paint->colors[1], 10);
  ASSERT_EQ(paint->layer_count, 2u);
  EXPECT_EQ(paint->layers[0].is_base, 1);
  EXPECT_EQ(paint->layers[0].alpha, nullptr);
  EXPECT_EQ(paint->layers[0].alpha_count, 0u);
  EXPECT_EQ(paint->layers[0].texture.local_id, 0x810u);
  EXPECT_EQ(paint->layers[1].is_base, 0);
  EXPECT_EQ(paint->layers[1].texture.local_id, 0x811u);
  EXPECT_EQ(paint->layers[1].quadrant, 0);
  EXPECT_EQ(paint->layers[1].layer, 1);
  ASSERT_EQ(paint->layers[1].alpha_count, 289u);
  EXPECT_EQ(paint->layers[1].alpha[5], 0.5f);
  EXPECT_EQ(paint->layers[1].alpha[288], 1.0f);
  EXPECT_EQ(paint->layers[1].alpha[0], 0.0f);
  radicle_landscape_paint_free(paint);
  radicle_landscape_paint_free(nullptr);
}

TEST_F(CellReadGaps, LandscapePaintOfALandWithoutColoursHasNone) {
  radicle_land_paint* paint = nullptr;
  ASSERT_EQ(radicle_landscape_paint(env_, winner(0x813), &paint), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(paint->colors, nullptr);
  EXPECT_EQ(paint->color_count, 0u);
  EXPECT_EQ(paint->layer_count, 0u);
  radicle_landscape_paint_free(paint);
}

TEST_F(CellReadGaps, LandscapePaintRejectsANonLandAndNullArguments) {
  radicle_land_paint* paint = nullptr;
  EXPECT_EQ(radicle_landscape_paint(env_, winner(0x800), &paint), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(paint, nullptr);
  EXPECT_EQ(radicle_landscape_paint(env_, nullptr, &paint), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_landscape_paint(nullptr, winner(0x812), &paint), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(CellReadGaps, WorldspaceExtraCarriesTheMapLodAndLinkMembers) {
  radicle_worldspace_extra extra{};
  ASSERT_EQ(radicle_worldspace_get_extra(env_, winner(0x800), &extra), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(extra.has_map_usable, 1);
  EXPECT_EQ(extra.map_usable[0], 2);
  EXPECT_EQ(extra.map_usable[1], 3);
  EXPECT_EQ(extra.has_map_cells, 1);
  EXPECT_EQ(extra.map_nw[0], -3);
  EXPECT_EQ(extra.map_nw[1], 4);
  EXPECT_EQ(extra.map_se[0], 5);
  EXPECT_EQ(extra.map_se[1], -6);
  EXPECT_EQ(extra.has_map_offset, 1);
  EXPECT_EQ(extra.map_offset[0], 1.5f);
  EXPECT_EQ(extra.map_offset[3], 4.0f);
  EXPECT_EQ(extra.has_lod_multiplier, 1);
  EXPECT_EQ(extra.lod_multiplier, 0.75f);
  EXPECT_EQ(extra.has_fixed_center, 1);
  EXPECT_EQ(extra.fixed_center[0], 7);
  EXPECT_EQ(extra.fixed_center[1], -8);
  EXPECT_EQ(extra.music.local_id, 0x80Au);
  EXPECT_EQ(extra.encounter_zone.local_id, 0x80Bu);
  EXPECT_EQ(extra.location.local_id, 0x80Cu);
  EXPECT_STREQ(extra.map_image, "Textures\\Maps\\World.dds");
}

TEST_F(CellReadGaps, WorldspaceExtraLeavesAbsentMembersEmpty) {
  radicle_worldspace_extra extra{};
  ASSERT_EQ(radicle_worldspace_get_extra(env_, winner(0x801), &extra), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(extra.has_map_usable, 0);
  EXPECT_EQ(extra.has_map_cells, 0);
  EXPECT_EQ(extra.has_map_offset, 0);
  EXPECT_EQ(extra.has_lod_multiplier, 0);
  EXPECT_EQ(extra.has_fixed_center, 0);
  EXPECT_EQ(extra.music.plugin, nullptr);
  EXPECT_EQ(extra.encounter_zone.plugin, nullptr);
  EXPECT_EQ(extra.location.plugin, nullptr);
  EXPECT_EQ(extra.map_image, nullptr);
}

TEST_F(CellReadGaps, WorldspaceExtraRejectsANonWorldspaceAndNullArguments) {
  radicle_worldspace_extra extra{};
  EXPECT_EQ(radicle_worldspace_get_extra(env_, winner(0x860), &extra), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_worldspace_get_extra(env_, winner(0x800), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_worldspace_get_extra(nullptr, winner(0x800), &extra), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(CellReadGaps, NavmeshPersistenceFollowsTheChildGroup) {
  int32_t persistent = -1;
  ASSERT_EQ(radicle_env_navmesh_persistent(env_, key(0x802), key(0x831), &persistent), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(persistent, 1);
  ASSERT_EQ(radicle_env_navmesh_persistent(env_, key(0x802), key(0x830), &persistent), RADICLE_STATUS_OK);
  EXPECT_EQ(persistent, 0);
}

TEST_F(CellReadGaps, NavmeshPersistenceRejectsStrangersAndBadArguments) {
  int32_t persistent = -1;
  EXPECT_EQ(radicle_env_navmesh_persistent(env_, key(0x803), key(0x830), &persistent), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_env_navmesh_persistent(env_, key(0x802), key(0x820), &persistent), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(persistent, -1);
  EXPECT_EQ(radicle_env_navmesh_persistent(env_, radicle_form_key{nullptr, 0}, key(0x830), &persistent),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_navmesh_persistent(env_, key(0x802), key(0x830), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

}  // namespace sec_test_cell_read_gaps
