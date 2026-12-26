#include "esm_test_helpers.hpp"
#include "fo4/c_api_env.h"
#include "fo4/c_api_terrain.h"
#include "fo4/environment/terrain.hpp"
#include <bit>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>

namespace sec_test_environment_terrain {
using fo4::test::esm::words; using fo4::test::esm::zstr;
namespace {
struct Sub {
  std::string signature;
  std::vector<std::byte> data;
};
struct Rec {
  std::string signature;
  std::uint32_t form_id{0};
  std::vector<Sub> subrecords;
};
std::vector<std::byte> layer(std::uint32_t texture, std::uint8_t quadrant, std::uint16_t number) {
  fo4::test::ByteWriter out;
  out.u32(texture);
  out.u8(quadrant);
  out.u8(0);
  out.u16(number);
  return out.bytes;
}
std::vector<std::byte> heights() {
  fo4::test::ByteWriter out;
  out.f32(-1024.0f);
  for (std::size_t i = 0; i < fo4::env::k_land_vertices; ++i) out.u8(static_cast<std::uint8_t>(i));
  out.u8(0);
  out.u8(0);
  out.u8(0);
  return out.bytes;
}
std::vector<std::byte> grid3(std::uint8_t seed) {
  std::vector<std::byte> out(fo4::env::k_land_vertices * 3);
  for (std::size_t i = 0; i < out.size(); ++i) out[i] = std::byte{static_cast<std::uint8_t>(seed + i)};
  return out;
}
std::vector<std::byte> alpha_entries() {
  fo4::test::ByteWriter out;
  out.u16(5);
  out.u16(0);
  out.f32(0.5f);
  out.u16(288);
  out.u16(0);
  out.f32(1.0f);
  return out.bytes;
}
std::vector<std::byte> edge_alpha() {
  fo4::test::ByteWriter out;
  const std::pair<std::uint16_t, float> entries[] = {
      {20, 0.9f}, {20, 0.1f}, {21, std::nanf("")}, {22, std::numeric_limits<float>::infinity()},
      {23, 2.0f}, {24, -1.0f}, {288, 0.5f}, {289, 1.0f}, {0xFFFF, 1.0f}};
  for (const auto& [position, opacity] : entries) {
    out.u16(position);
    out.u16(0);
    out.f32(opacity);
  }
  return out.bytes;
}
std::vector<std::byte> decal() {
  fo4::test::ByteWriter out;
  for (const float value : {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f}) out.f32(value);
  out.u8(4);
  out.u8(0);
  out.u16(0);
  out.u32(0xFFFFFFFF);
  return out.bytes;
}
std::vector<std::byte> make_plugin(const std::vector<Rec>& records) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0x900, 1.0f, 0);
  for (const auto& record : records) {
    const auto group = fo4::test::begin_group(out, record.signature, 0);
    const auto header = fo4::test::begin_record(out, record.signature, 0, record.form_id);
    for (const auto& sub : record.subrecords) fo4::test::write_subrecord(out, sub.signature, sub.data);
    fo4::test::end_record(out, header);
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}
std::vector<Rec> fixture() {
  return {
      {"LAND", 0x800, {{"DATA", words({0x7})}, {"VNML", grid3(1)}, {"VHGT", heights()}, {"VCLR", grid3(9)}, {"BTXT", layer(0x810, 0, 0xFFFF)},
        {"ATXT", layer(0x811, 2, 1)}, {"VTXT", alpha_entries()}, {"ATXT", layer(0x812, 3, 2)}}}, {"LAND", 0x801, {{"VTXT", alpha_entries()}}},
      {"LAND", 0x802, {{"VHGT", words({0, 0})}}}, {"LAND", 0x803, {{"BTXT", layer(0x810, 4, 0)}}},
      {"LAND", 0x804, {{"BTXT", layer(0x810, 0, 0)}, {"VTXT", alpha_entries()}}}, {"LAND", 0x805, {{"BTXT", layer(0x810, 0, 0xFFFF)},
        {"ATXT", layer(0x811, 1, 7)}, {"VTXT", edge_alpha()}, {"ATXT", layer(0x812, 2, 8)}, {"VTXT", {}}}},
      {"LTEX", 0x810, {{"EDID", zstr("Dirt")}, {"TNAM", words({0x820})}}}, {"LTEX", 0x811, {{"EDID", zstr("NoSet")}}},
      {"LTEX", 0x812, {{"TNAM", words({0x821})}}}, {"TXST", 0x820, {{"TX00", zstr("Landscape\\Dirt01_d.dds")}, {"TX01", zstr("Landscape\\Dirt01_n.dds")},
        {"DODT", decal()}, {"DNAM", {std::byte{1}, std::byte{0}}}, {"MNAM", zstr("Landscape\\Dirt01.BGSM")}}},
      {"TXST", 0x821, {{"TX01", zstr("OnlyNormal_n.dds")}}}, };
}
class TerrainEnvironmentTest : public ::testing::Test {
protected:
  void SetUp() override {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    root_ = std::filesystem::temp_directory_path() / ("radicle_terrain_" + std::to_string(id));
    std::filesystem::create_directories(root_);
    path_ = root_ / "Terrain.esp";
    const auto data = make_plugin(fixture());
    std::ofstream stream(path_, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  }
  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }
  std::filesystem::path root_;
  std::filesystem::path path_;
};
fo4::FormKey key(std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Terrain.esp"), fo4::LocalFormId{local}};
}
using Alpha = std::pair<std::uint16_t, float>;
std::vector<std::byte> vtxt_entries(const std::vector<Alpha>& entries) {
  fo4::test::ByteWriter out;
  for (const auto& [position, opacity] : entries) {
    out.u16(position);
    out.u16(0);
    out.f32(opacity);
  }
  return out.bytes;
}
std::vector<Alpha> full_grid(float opacity) {
  std::vector<Alpha> out;
  for (std::uint16_t position = 0; position < 289; ++position) out.emplace_back(position, opacity);
  return out;
}
fo4::env::LandLayer land_layer(bool base, std::uint32_t texture, std::uint8_t quadrant, const std::vector<std::byte>& alpha) {
  return fo4::env::LandLayer{base, key(texture), quadrant, 0, alpha};
}
fo4::env::LandscapeData landscape(std::vector<fo4::env::LandLayer> layers) {
  fo4::env::LandscapeData land;
  land.layers = std::move(layers);
  return land;
}
float weight_of(const fo4::env::LandVertexWeights& blend, std::uint32_t texture, std::size_t x, std::size_t y) {
  for (const auto& [owner, weights] : blend.layers) { if (owner == key(texture)) return weights[y * fo4::env::k_land_grid + x]; }
  return 0.0f;
}
}  // namespace
TEST(TerrainLand, IntegratesDeltasWithRowStartCarry) {
  std::vector<std::byte> deltas(fo4::env::k_land_vertices, std::byte{0});
  deltas[0] = std::byte{0xFF};
  deltas[1] = std::byte{1};
  deltas[33] = std::byte{3};
  deltas[34] = std::byte{0x80};
  deltas[66] = std::byte{0x7F};
  fo4::env::LandscapeData land;
  land.height_offset = 2.0f;
  land.heights = deltas;
  const auto grid = fo4::env::decode_land_heights(land);
  ASSERT_TRUE(grid.has_value());
  EXPECT_EQ(grid->base, 2.0f);
  EXPECT_EQ(grid->heights[0], 8.0f);
  EXPECT_EQ(grid->heights[1], 16.0f);
  EXPECT_EQ(grid->heights[2], 16.0f);
  EXPECT_EQ(grid->heights[33], 32.0f);
  EXPECT_EQ(grid->heights[34], -992.0f);
  EXPECT_EQ(grid->heights[66], 1048.0f);
  EXPECT_FALSE(fo4::env::decode_land_heights(fo4::env::LandscapeData{}).has_value());
}
TEST(TerrainLand, RejectsNonFiniteAndOverflowingHeightOffsets) {
  std::vector<std::byte> deltas(fo4::env::k_land_vertices, std::byte{0});
  fo4::env::LandscapeData land;
  land.heights = deltas;
  land.height_offset = std::numeric_limits<float>::quiet_NaN();
  EXPECT_FALSE(fo4::env::decode_land_heights(land).has_value());
  land.height_offset = std::numeric_limits<float>::infinity();
  EXPECT_FALSE(fo4::env::decode_land_heights(land).has_value());
  land.height_offset = std::numeric_limits<float>::max();
  EXPECT_FALSE(fo4::env::decode_land_heights(land).has_value());
  land.height_offset = 0.0f;
  EXPECT_TRUE(fo4::env::decode_land_heights(land).has_value());
}
TEST(TerrainLand, MapsAlphaPositionsOntoTheSeventeenGrid) {
  const auto alpha = vtxt_entries({{20, 0.5f}, {288, 1.0f}, {5, 1.5f}, {6, -0.25f}, {17, 0.75f}, {7, std::nanf("")}, {8, 250.0f}});
  const auto layers = fo4::env::decode_layer_alpha(landscape({land_layer(false, 0x811, 2, alpha)}));
  ASSERT_EQ(layers.size(), 1u);
  EXPECT_EQ(layers[0].quadrant, 2);
  EXPECT_EQ(layers[0].texture, key(0x811));
  EXPECT_EQ(layers[0].alpha[5], 0.015f);
  EXPECT_EQ(layers[0].alpha[6], 0.0f);
  EXPECT_EQ(layers[0].alpha[7], 0.0f);
  EXPECT_EQ(layers[0].alpha[8], 1.0f);
  EXPECT_EQ(layers[0].alpha[17], 0.75f);
  EXPECT_EQ(layers[0].alpha[20], 0.5f);
  EXPECT_EQ(layers[0].alpha[288], 1.0f);
}
TEST(TerrainLand, SkipsAlphaPositionsOutsideTheGrid) {
  const auto alpha = vtxt_entries({{289, 0.5f}, {0xFFFF, 0.5f}, {0, 0.25f}});
  const auto layers = fo4::env::decode_layer_alpha(landscape({land_layer(false, 0x811, 0, alpha)}));
  ASSERT_EQ(layers.size(), 1u);
  EXPECT_EQ(layers[0].alpha[0], 0.25f);
  EXPECT_EQ(layers[0].alpha[1], 0.0f);
  EXPECT_EQ(layers[0].alpha[288], 0.0f);
}
TEST(TerrainLand, LandLayersKeepOrderAndGiveBaseAndEmptyLayersNoAlpha) {
  const auto alpha = vtxt_entries({{3, 0.5f}});
  const auto layers = fo4::env::decode_land_layers(landscape({
      land_layer(false, 0x811, 1, alpha), land_layer(true, 0x810, 0, {}), land_layer(false, 0x812, 2, {}), land_layer(true, 0x813, 3, alpha), }));
  ASSERT_EQ(layers.size(), 4u);
  EXPECT_EQ(layers[0].texture, key(0x811));
  ASSERT_TRUE(layers[0].alpha.has_value());
  EXPECT_EQ((*layers[0].alpha)[3], 0.5f);
  EXPECT_TRUE(layers[1].base);
  EXPECT_FALSE(layers[1].alpha.has_value());
  EXPECT_FALSE(layers[2].alpha.has_value());
  EXPECT_FALSE(layers[3].alpha.has_value());
}
TEST(TerrainLand, AlphaLastEntryWinsAndPartialTailIsIgnored) {
  auto alpha = vtxt_entries({{20, 0.9f}, {20, 0.1f}, {21, 0.7f}});
  alpha.insert(alpha.end(), 5, std::byte{0xFF});
  const auto layers = fo4::env::decode_land_layers(landscape({land_layer(false, 0x811, 0, alpha)}));
  ASSERT_EQ(layers.size(), 1u);
  EXPECT_EQ((*layers[0].alpha)[20], 0.1f);
  EXPECT_EQ((*layers[0].alpha)[21], 0.7f);
  float total = 0.0f;
  for (const auto value : *layers[0].alpha) total += value;
  EXPECT_FLOAT_EQ(total, 0.8f);
}
TEST(TerrainLand, BlendMergesQuadrantEdgesIntoSharedVertices) {
  const auto quarter = vtxt_entries(full_grid(0.25f));
  const auto half = vtxt_entries(full_grid(0.5f));
  const auto blend = fo4::env::blend_cell_weights(landscape({
      land_layer(true, 0x810, 0, {}), land_layer(false, 0x811, 0, quarter), land_layer(true, 0x810, 1, {}), land_layer(false, 0x811, 1, half), }));
  EXPECT_FLOAT_EQ(weight_of(blend, 0x811, 5, 5), 0.25f);
  EXPECT_FLOAT_EQ(weight_of(blend, 0x811, 16, 5), 0.375f);
  EXPECT_FLOAT_EQ(weight_of(blend, 0x811, 5, 16), 0.125f);
  EXPECT_FLOAT_EQ(weight_of(blend, 0x811, 16, 16), 0.1875f);
  EXPECT_FLOAT_EQ(weight_of(blend, 0x811, 5, 20), 0.0f);
}
TEST(TerrainLand, BlendGivesGroundTheRemainderAndNormalisesOverfullVertices) {
  const auto three_quarters = vtxt_entries(full_grid(0.75f));
  const auto quarter = vtxt_entries(full_grid(0.25f));
  const auto blend = fo4::env::blend_cell_weights(landscape({
      land_layer(true, 0x810, 0, {}), land_layer(false, 0x811, 0, three_quarters), land_layer(false, 0x812, 0, three_quarters), land_layer(true, 0x810, 2, {}),
      land_layer(false, 0x811, 2, quarter), }));
  EXPECT_FLOAT_EQ(weight_of(blend, 0x811, 3, 3), 0.5f);
  EXPECT_FLOAT_EQ(weight_of(blend, 0x812, 3, 3), 0.5f);
  EXPECT_FLOAT_EQ(weight_of(blend, 0x810, 3, 3), 0.0f);
  EXPECT_FLOAT_EQ(weight_of(blend, 0x810, 3, 19), 0.75f);
  EXPECT_FLOAT_EQ(weight_of(blend, 0x811, 3, 19), 0.25f);
  for (std::size_t vertex = 0; vertex < fo4::env::k_land_vertices; ++vertex) {
    float total = 0.0f;
    for (const auto& [texture, weights] : blend.layers) total += weights[vertex];
    EXPECT_LE(total, 1.0f + 1e-5f) << vertex;
  }
}
TEST(TerrainLand, BaseTextureIsTheFirstBaseLayerOfEachQuadrant) {
  const auto quarter = vtxt_entries(full_grid(0.25f));
  const auto half = vtxt_entries(full_grid(0.5f));
  const auto blend = fo4::env::blend_cell_weights(landscape({
      land_layer(true, 0x810, 0, {}), land_layer(true, 0x812, 0, {}), land_layer(false, 0x811, 0, quarter), land_layer(false, 0x811, 1, half),
      land_layer(false, 0x811, 3, quarter), land_layer(true, 0x812, 3, {}), }));
  ASSERT_TRUE(blend.base[0].has_value());
  EXPECT_EQ(*blend.base[0], key(0x810));
  EXPECT_FALSE(blend.base[1].has_value());
  ASSERT_TRUE(blend.base[3].has_value());
  EXPECT_EQ(*blend.base[3], key(0x812));
  EXPECT_FLOAT_EQ(weight_of(blend, 0x812, 3, 3), 0.0f);
  EXPECT_FLOAT_EQ(weight_of(blend, 0x812, 20, 20), 0.75f);
}
TEST_F(TerrainEnvironmentTest, DecodesLandscapeGridsAndLayers) {
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  const auto land = fo4::env::decode_landscape(env, *env.winner(key(0x800)));
  EXPECT_EQ(land.flags, std::optional<std::uint32_t>{7});
  EXPECT_EQ(land.height_offset, -1024.0f);
  ASSERT_EQ(land.heights.size(), fo4::env::k_land_vertices);
  EXPECT_EQ(land.heights[34], std::byte{34});
  ASSERT_EQ(land.normals.size(), fo4::env::k_land_vertices * 3);
  EXPECT_EQ(land.normals[0], std::byte{1});
  EXPECT_EQ(land.colors[2], std::byte{11});
  ASSERT_EQ(land.layers.size(), 3u);
  EXPECT_TRUE(land.layers[0].base);
  EXPECT_EQ(land.layers[0].layer, 0xFFFF);
  EXPECT_TRUE(land.layers[0].alpha.empty());
  EXPECT_FALSE(land.layers[1].base);
  EXPECT_EQ(land.layers[1].texture, key(0x811));
  EXPECT_EQ(land.layers[1].quadrant, 2);
  EXPECT_EQ(land.layers[1].alpha.size(), 16u);
  EXPECT_TRUE(land.layers[2].alpha.empty());
}
TEST_F(TerrainEnvironmentTest, RejectsMalformedLandscapes) {
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  for (const std::uint32_t local : {0x801u, 0x802u, 0x803u, 0x804u}) {
    EXPECT_THROW(fo4::env::decode_landscape(env, *env.winner(key(local))), fo4::env::WorldDecodeError) << std::hex << local;
  }
  EXPECT_THROW(fo4::env::decode_landscape(env, *env.winner(key(0x810))), fo4::env::WorldDecodeError);
}
TEST_F(TerrainEnvironmentTest, ResolvesLandscapeTextureChain) {
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  EXPECT_EQ(fo4::env::decode_landscape_texture_set(env, *env.winner(key(0x810))), key(0x820));
  EXPECT_FALSE(fo4::env::decode_landscape_texture_set(env, *env.winner(key(0x811))).has_value());
  const auto set = fo4::env::decode_texture_set(env, *env.winner(key(0x820)));
  EXPECT_EQ(set.textures[0], "Landscape\\Dirt01_d.dds");
  EXPECT_EQ(set.textures[1], "Landscape\\Dirt01_n.dds");
  EXPECT_FALSE(set.textures[2].has_value());
  EXPECT_EQ(set.material, "Landscape\\Dirt01.BGSM");
  EXPECT_EQ(set.flags, std::optional<std::uint16_t>{1});
  ASSERT_TRUE(set.decal.has_value());
  EXPECT_EQ(set.decal->min_width, 1.0f);
  EXPECT_EQ(set.decal->min_height, 3.0f);
  EXPECT_EQ(fo4::env::landscape_texture_diffuse(env, key(0x810)), "Landscape\\Dirt01_d.dds");
  EXPECT_FALSE(fo4::env::landscape_texture_diffuse(env, key(0x811)).has_value());
  EXPECT_FALSE(fo4::env::landscape_texture_diffuse(env, key(0x812)).has_value());
  EXPECT_FALSE(fo4::env::landscape_texture_diffuse(env, key(0x999)).has_value());
}
TEST_F(TerrainEnvironmentTest, CApiExposesLandscapeLayers) {
  const auto utf8 = path_.u8string();
  const std::string path(utf8.begin(), utf8.end());
  const char* raw[] = {path.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(raw, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_record* record = nullptr;
  ASSERT_EQ(radicle_env_winner(env, {"Terrain.esp", 0x800}, &record), RADICLE_STATUS_OK);
  radicle_land_layers* layers = nullptr;
  ASSERT_EQ(radicle_landscape_layers(env, record, &layers), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(layers->layer_count, 3u);
  EXPECT_EQ(layers->layers[0].is_base, 1);
  EXPECT_EQ(layers->layers[0].texture.local_id, 0x810u);
  EXPECT_EQ(layers->layers[0].layer, 0xFFFF);
  EXPECT_EQ(layers->layers[0].alpha, nullptr);
  EXPECT_EQ(layers->layers[1].is_base, 0);
  EXPECT_EQ(layers->layers[1].texture.local_id, 0x811u);
  EXPECT_EQ(layers->layers[1].quadrant, 2);
  EXPECT_EQ(layers->layers[1].layer, 1);
  ASSERT_NE(layers->layers[1].alpha, nullptr);
  EXPECT_EQ(layers->layers[1].alpha[5], 0.5f);
  EXPECT_EQ(layers->layers[1].alpha[288], 1.0f);
  EXPECT_EQ(layers->layers[1].alpha[6], 0.0f);
  EXPECT_EQ(layers->layers[2].alpha, nullptr);
  radicle_landscape_layers_free(layers);
  radicle_landscape_layers_free(nullptr);
  ASSERT_EQ(radicle_env_winner(env, {"Terrain.esp", 0x805}, &record), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_landscape_layers(env, record, &layers), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(layers->layer_count, 3u);
  EXPECT_EQ(layers->layers[0].alpha, nullptr);
  ASSERT_NE(layers->layers[1].alpha, nullptr);
  const float* alpha = layers->layers[1].alpha;
  EXPECT_EQ(alpha[20], 0.1f);
  EXPECT_EQ(alpha[21], 0.0f);
  EXPECT_EQ(alpha[22], 0.0f);
  EXPECT_EQ(alpha[23], 0.02f);
  EXPECT_EQ(alpha[24], 0.0f);
  EXPECT_EQ(alpha[288], 0.5f);
  float total = 0.0f;
  for (std::size_t i = 0; i < 289; ++i) total += alpha[i];
  EXPECT_FLOAT_EQ(total, 0.62f);
  EXPECT_EQ(layers->layers[2].alpha, nullptr);
  radicle_landscape_layers_free(layers);
  ASSERT_EQ(radicle_env_winner(env, {"Terrain.esp", 0x801}, &record), RADICLE_STATUS_OK);
  layers = nullptr;
  EXPECT_EQ(radicle_landscape_layers(env, record, &layers), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(layers, nullptr);
  ASSERT_EQ(radicle_env_winner(env, {"Terrain.esp", 0x810}, &record), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_landscape_layers(env, record, &layers), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_landscape_layers(nullptr, record, &layers), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_landscape_layers(env, nullptr, &layers), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_landscape_layers(env, record, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(env);
}
TEST_F(TerrainEnvironmentTest, CApiExposesTerrain) {
  const auto utf8 = path_.u8string();
  const std::string path(utf8.begin(), utf8.end());
  const char* raw[] = {path.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(raw, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_record* record = nullptr;
  ASSERT_EQ(radicle_env_winner(env, {"Terrain.esp", 0x800}, &record), RADICLE_STATUS_OK);
  radicle_landscape* land = nullptr;
  ASSERT_EQ(radicle_landscape_decode(env, record, &land), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(land->has_heights, 1);
  EXPECT_EQ(land->height_offset, -1024.0f);
  EXPECT_EQ(land->heights[1088], static_cast<std::uint8_t>(1088 & 0xFF));
  EXPECT_NE(land->normals, nullptr);
  ASSERT_EQ(land->layer_count, 3u);
  EXPECT_EQ(land->layers[0].is_base, 1);
  EXPECT_EQ(land->layers[0].alpha, nullptr);
  EXPECT_EQ(land->layers[1].alpha_size, 16u);
  EXPECT_EQ(land->layers[1].texture.local_id, 0x811u);
  radicle_landscape_free(land);
  radicle_land_heights heights{};
  ASSERT_EQ(radicle_landscape_heights(env, record, &heights), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(heights.has_heights, 1);
  EXPECT_EQ(heights.base, -1024.0f);
  EXPECT_EQ(heights.heights[0], -8192.0f);
  EXPECT_EQ(heights.heights[1], -8184.0f);
  float height = 0.0f;
  EXPECT_EQ(radicle_land_height_at(&heights, 0, 1, &height), RADICLE_STATUS_OK);
  EXPECT_EQ(height, -8184.0f);
  EXPECT_EQ(radicle_land_height_at(&heights, 32, 32, &height), RADICLE_STATUS_OK);
  EXPECT_EQ(height, heights.heights[1088]);
  EXPECT_EQ(radicle_land_height_at(&heights, RADICLE_LAND_GRID_SIZE, 0, &height), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_land_height_at(&heights, 0, -1, &height), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_land_height_at(nullptr, 0, 0, &height), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_land_height_at(&heights, 0, 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  const radicle_land_heights absent{};
  EXPECT_EQ(radicle_land_height_at(&absent, 0, 0, &height), RADICLE_STATUS_NOT_FOUND);
  radicle_land_blend* blend = nullptr;
  ASSERT_EQ(radicle_landscape_blend(env, record, &blend), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(blend->base[0].local_id, 0x810u);
  ASSERT_EQ(blend->layer_count, 2u);
  EXPECT_EQ(blend->layers[0].texture.local_id, 0x810u);
  EXPECT_FLOAT_EQ(blend->layers[0].weights[0], 1.0f);
  EXPECT_EQ(blend->layers[1].texture.local_id, 0x811u);
  EXPECT_FLOAT_EQ(blend->layers[1].weights[16 * 33 + 5], 0.25f);
  float weight = 0.0f;
  EXPECT_EQ(radicle_land_blend_weight_at(&blend->layers[1], 16, 5, &weight), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(weight, 0.25f);
  EXPECT_EQ(radicle_land_blend_weight_at(&blend->layers[1], 0, RADICLE_LAND_GRID_SIZE, &weight), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_land_blend_weight_at(nullptr, 0, 0, &weight), RADICLE_STATUS_INVALID_ARGUMENT);
  const radicle_land_blend_layer weightless{};
  EXPECT_EQ(radicle_land_blend_weight_at(&weightless, 0, 0, &weight), RADICLE_STATUS_NOT_FOUND);
  radicle_landscape_blend_free(blend);
  radicle_landscape_blend_free(nullptr);
  ASSERT_EQ(radicle_env_winner(env, {"Terrain.esp", 0x801}, &record), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_landscape_decode(env, record, &land), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(land, nullptr);
  ASSERT_EQ(radicle_env_winner(env, {"Terrain.esp", 0x810}, &record), RADICLE_STATUS_OK);
  radicle_form_key set{};
  ASSERT_EQ(radicle_landscape_texture_get_set(env, record, &set), RADICLE_STATUS_OK);
  EXPECT_EQ(set.local_id, 0x820u);
  ASSERT_EQ(radicle_env_winner(env, {"Terrain.esp", 0x820}, &record), RADICLE_STATUS_OK);
  radicle_texture_set_info info{};
  ASSERT_EQ(radicle_texture_set_get_info(env, record, &info), RADICLE_STATUS_OK);
  EXPECT_STREQ(info.textures[0], "Landscape\\Dirt01_d.dds");
  EXPECT_EQ(info.textures[3], nullptr);
  EXPECT_STREQ(info.material, "Landscape\\Dirt01.BGSM");
  EXPECT_EQ(info.decal_count, 6u);
  EXPECT_EQ(info.decal[5], 6.0f);
  const char* diffuse = nullptr;
  ASSERT_EQ(radicle_env_landscape_texture_diffuse(env, {"Terrain.esp", 0x810}, &diffuse), RADICLE_STATUS_OK);
  EXPECT_STREQ(diffuse, "Landscape\\Dirt01_d.dds");
  EXPECT_EQ(radicle_env_landscape_texture_diffuse(env, {"Terrain.esp", 0x811}, &diffuse), RADICLE_STATUS_NOT_FOUND);
  radicle_landscape_free(nullptr);
  radicle_env_destroy(env);
}
}  // namespace sec_test_environment_terrain

namespace sec_test_environment_script_elements {
namespace {
struct Sub {
  std::string signature;
  std::vector<std::byte> data;
};
struct Rec {
  std::string signature;
  std::uint32_t form_id{0};
  std::vector<Sub> subrecords;
};
void wstring(fo4::test::ByteWriter& out, std::string_view text) {
  out.u16(static_cast<std::uint16_t>(text.size()));
  out.raw(text);
}
std::vector<std::byte> make_vmad_arrays() {
  fo4::test::ByteWriter out;
  out.u16(6);
  out.u16(2);
  out.u16(1);
  wstring(out, "ArrayScript");
  out.u8(0);
  out.u16(8);
  wstring(out, "Targets");
  out.u8(11);
  out.u8(1);
  out.u32(2);
  out.u16(0);
  out.u16(0xFFFF);
  out.u32(0x805);
  out.u16(0);
  out.u16(3);
  out.u32(0x806);
  wstring(out, "Labels");
  out.u8(12);
  out.u8(1);
  out.u32(2);
  wstring(out, "");
  wstring(out, "Alpha");
  wstring(out, "Numbers");
  out.u8(13);
  out.u8(1);
  out.u32(3);
  out.u32(0);
  out.u32(0xFFFFFFFF);
  out.u32(0x7FFFFFFF);
  wstring(out, "Ratios");
  out.u8(14);
  out.u8(1);
  out.u32(2);
  out.f32(1.5f);
  out.f32(-0.0f);
  wstring(out, "Switches");
  out.u8(15);
  out.u8(1);
  out.u32(3);
  out.u8(0);
  out.u8(1);
  out.u8(2);
  wstring(out, "Empty");
  out.u8(13);
  out.u8(1);
  out.u32(0);
  wstring(out, "Count");
  out.u8(3);
  out.u8(1);
  out.u32(7);
  wstring(out, "Holder");
  out.u8(7);
  out.u8(1);
  out.u32(1);
  wstring(out, "Inner");
  out.u8(3);
  out.u8(1);
  out.u32(5);
  return out.bytes;
}
std::vector<std::byte> make_vmad_structs() {
  fo4::test::ByteWriter out;
  out.u16(6);
  out.u16(2);
  out.u16(1);
  wstring(out, "StructScript");
  out.u8(0);
  out.u16(2);
  wstring(out, "Point");
  out.u8(7);
  out.u8(1);
  out.u32(3);
  wstring(out, "Target");
  out.u8(1);
  out.u8(0);
  out.u16(0);
  out.u16(3);
  out.u32(0x806);
  wstring(out, "Label");
  out.u8(2);
  out.u8(0);
  wstring(out, "Alpha");
  wstring(out, "Count");
  out.u8(3);
  out.u8(0);
  out.u32(0xFFFFFFFCu);
  wstring(out, "Pairs");
  out.u8(17);
  out.u8(0);
  out.u32(2);
  out.u32(1);
  wstring(out, "Flag");
  out.u8(5);
  out.u8(0);
  out.u8(1);
  out.u32(0);
  return out.bytes;
}
std::vector<std::byte> make_vmad_latin1_struct() {
  fo4::test::ByteWriter out;
  out.u16(6);
  out.u16(2);
  out.u16(1);
  wstring(out, "LatinScript");
  out.u8(0);
  out.u16(2);
  wstring(out, "Holder");
  out.u8(7);
  out.u8(0);
  out.u32(1);
  wstring(out, "Caf\xE9");
  out.u8(2);
  out.u8(0);
  wstring(out, "Caf\xC3\xA9");
  wstring(out, "Labels");
  out.u8(12);
  out.u8(1);
  out.u32(1);
  wstring(out, "Caf\xC3\xA9");
  return out.bytes;
}
std::vector<std::byte> make_plugin(const std::vector<Rec>& records) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0x900, 1.0f, 0);
  for (const auto& record : records) {
    const auto group = fo4::test::begin_group(out, record.signature, 0);
    const auto header = fo4::test::begin_record(out, record.signature, 0, record.form_id);
    for (const auto& sub : record.subrecords) fo4::test::write_subrecord(out, sub.signature, sub.data);
    fo4::test::end_record(out, header);
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}
class PlacedScriptElementTest : public ::testing::Test {
protected:
  void SetUp() override {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    root_ = std::filesystem::temp_directory_path() / ("radicle_script_elements_" + std::to_string(id));
    std::filesystem::create_directories(root_);
  }
  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }
  std::filesystem::path root_;
};
}  // namespace
TEST_F(PlacedScriptElementTest, CApiExposesDecodedScriptArrayElements) {
  const auto data = make_plugin({{"REFR", 0x800, {{"VMAD", make_vmad_arrays()}}}, {"ARMO", 0x805, {}}, {"STAT", 0x806, {}}});
  const auto path = root_ / "Elements.esp";
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  const auto utf8 = path.u8string();
  const std::string text(utf8.begin(), utf8.end());
  const char* raw[] = {text.c_str()};
  radicle_env* pointer = nullptr;
  ASSERT_EQ(radicle_env_load(raw, 1, &pointer), RADICLE_STATUS_OK) << radicle_last_error();
  const std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)> env(pointer, radicle_env_destroy);
  const radicle_record* record = nullptr;
  ASSERT_EQ(radicle_env_winner(env.get(), {"Elements.esp", 0x800}, &record), RADICLE_STATUS_OK);
  radicle_placed_ref* decoded = nullptr;
  ASSERT_EQ(radicle_placed_ref_decode(env.get(), record, &decoded), RADICLE_STATUS_OK) << radicle_last_error();
  const std::unique_ptr<radicle_placed_ref, decltype(&radicle_placed_ref_free)> ref(decoded, radicle_placed_ref_free);
  ASSERT_EQ(ref->script_count, 1u);
  ASSERT_EQ(ref->scripts[0].property_count, 8u);
  const radicle_script_property* props = ref->scripts[0].properties;
  const auto& targets = props[0];
  EXPECT_STREQ(targets.name, "Targets");
  EXPECT_EQ(targets.has_elements, 1);
  ASSERT_EQ(targets.element_value_count, 2u);
  ASSERT_NE(targets.elements, nullptr);
  EXPECT_STREQ(targets.elements[0].object.plugin, "Elements.esp");
  EXPECT_EQ(targets.elements[0].object.local_id, 0x805u);
  EXPECT_EQ(targets.elements[0].alias, -1);
  EXPECT_EQ(targets.elements[0].text, nullptr);
  EXPECT_EQ(targets.elements[1].object.local_id, 0x806u);
  EXPECT_EQ(targets.elements[1].alias, 3);
  EXPECT_EQ(targets.elements[1].integer, 0);
  const auto& labels = props[1];
  EXPECT_EQ(labels.has_elements, 1);
  ASSERT_EQ(labels.element_value_count, 2u);
  EXPECT_STREQ(labels.elements[0].text, "");
  EXPECT_STREQ(labels.elements[1].text, "Alpha");
  EXPECT_EQ(labels.elements[1].object.plugin, nullptr);
  EXPECT_EQ(labels.elements[1].alias, 0);
  const auto& numbers = props[2];
  EXPECT_EQ(numbers.has_elements, 1);
  ASSERT_EQ(numbers.element_value_count, 3u);
  EXPECT_EQ(numbers.elements[0].integer, 0);
  EXPECT_EQ(numbers.elements[1].integer, -1);
  EXPECT_EQ(numbers.elements[2].integer, 2147483647);
  EXPECT_EQ(numbers.elements[2].text, nullptr);
  const auto& ratios = props[3];
  EXPECT_EQ(ratios.has_elements, 1);
  ASSERT_EQ(ratios.element_value_count, 2u);
  EXPECT_EQ(ratios.elements[0].real, 1.5f);
  EXPECT_EQ(std::bit_cast<std::uint32_t>(ratios.elements[1].real), 0x80000000u);
  EXPECT_EQ(ratios.elements[1].integer, 0);
  const auto& switches = props[4];
  EXPECT_EQ(switches.has_elements, 1);
  ASSERT_EQ(switches.element_value_count, 3u);
  EXPECT_EQ(switches.elements[0].boolean, 0);
  EXPECT_EQ(switches.elements[1].boolean, 1);
  EXPECT_EQ(switches.elements[2].boolean, 1);
  EXPECT_EQ(switches.elements[2].real, 0.0f);
  const auto& empty = props[5];
  EXPECT_EQ(empty.has_elements, 1);
  EXPECT_EQ(empty.element_value_count, 0u);
  const auto& count = props[6];
  EXPECT_STREQ(count.name, "Count");
  EXPECT_EQ(count.has_elements, 0);
  EXPECT_EQ(count.elements, nullptr);
  EXPECT_EQ(count.element_value_count, 0u);
  EXPECT_EQ(count.has_integer, 1);
  EXPECT_EQ(count.integer, 7);
  const auto& holder = props[7];
  EXPECT_STREQ(holder.name, "Holder");
  EXPECT_EQ(holder.type, 7);
  EXPECT_EQ(holder.has_element_count, 1);
  EXPECT_EQ(holder.element_count, 1u);
  EXPECT_EQ(holder.has_elements, 0);
  EXPECT_EQ(holder.elements, nullptr);
  EXPECT_EQ(holder.element_value_count, 0u);
  EXPECT_EQ(holder.has_structs, 1);
  ASSERT_EQ(holder.struct_count, 1u);
  ASSERT_EQ(holder.structs[0].member_count, 1u);
  EXPECT_STREQ(holder.structs[0].members[0].name, "Inner");
  EXPECT_EQ(holder.structs[0].members[0].value.integer, 5);
}
TEST_F(PlacedScriptElementTest, CApiExposesDecodedStructMembersAndStructArrays) {
  const auto data = make_plugin({{"REFR", 0x800, {{"VMAD", make_vmad_structs()}}}, {"STAT", 0x806, {}}});
  const auto path = root_ / "Structs.esp";
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  const auto utf8 = path.u8string();
  const std::string text(utf8.begin(), utf8.end());
  const char* raw[] = {text.c_str()};
  radicle_env* pointer = nullptr;
  ASSERT_EQ(radicle_env_load(raw, 1, &pointer), RADICLE_STATUS_OK) << radicle_last_error();
  const std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)> env(pointer, radicle_env_destroy);
  const radicle_record* record = nullptr;
  ASSERT_EQ(radicle_env_winner(env.get(), {"Structs.esp", 0x800}, &record), RADICLE_STATUS_OK);
  radicle_placed_ref* decoded = nullptr;
  ASSERT_EQ(radicle_placed_ref_decode(env.get(), record, &decoded), RADICLE_STATUS_OK) << radicle_last_error();
  const std::unique_ptr<radicle_placed_ref, decltype(&radicle_placed_ref_free)> ref(decoded, radicle_placed_ref_free);
  ASSERT_EQ(ref->script_count, 1u);
  ASSERT_EQ(ref->scripts[0].property_count, 2u);
  const radicle_script_property* props = ref->scripts[0].properties;
  const auto& point = props[0];
  EXPECT_STREQ(point.name, "Point");
  EXPECT_EQ(point.has_elements, 0);
  EXPECT_EQ(point.has_structs, 1);
  ASSERT_EQ(point.struct_count, 1u);
  ASSERT_EQ(point.structs[0].member_count, 3u);
  const auto* members = point.structs[0].members;
  EXPECT_STREQ(members[0].name, "Target");
  EXPECT_EQ(members[0].type, 1);
  EXPECT_STREQ(members[0].value.object.plugin, "Structs.esp");
  EXPECT_EQ(members[0].value.object.local_id, 0x806u);
  EXPECT_EQ(members[0].value.alias, 3);
  EXPECT_STREQ(members[1].name, "Label");
  EXPECT_STREQ(members[1].value.text, "Alpha");
  EXPECT_EQ(members[1].value.object.plugin, nullptr);
  EXPECT_STREQ(members[2].name, "Count");
  EXPECT_EQ(members[2].value.integer, -4);
  const auto& pairs = props[1];
  EXPECT_STREQ(pairs.name, "Pairs");
  EXPECT_EQ(pairs.has_structs, 1);
  ASSERT_EQ(pairs.struct_count, 2u);
  ASSERT_EQ(pairs.structs[0].member_count, 1u);
  EXPECT_STREQ(pairs.structs[0].members[0].name, "Flag");
  EXPECT_EQ(pairs.structs[0].members[0].value.boolean, 1);
  EXPECT_EQ(pairs.structs[1].member_count, 0u);
}
TEST_F(PlacedScriptElementTest, CApiConvertsWindows1252NamesKeepsUtf8Text) {
  const auto data = make_plugin({{"REFR", 0x800, {{"VMAD", make_vmad_latin1_struct()}}}});
  const auto path = root_ / "Latin.esp";
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  const auto utf8 = path.u8string();
  const std::string text(utf8.begin(), utf8.end());
  const char* raw[] = {text.c_str()};
  radicle_env* pointer = nullptr;
  ASSERT_EQ(radicle_env_load(raw, 1, &pointer), RADICLE_STATUS_OK) << radicle_last_error();
  const std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)> env(pointer, radicle_env_destroy);
  const radicle_record* record = nullptr;
  ASSERT_EQ(radicle_env_winner(env.get(), {"Latin.esp", 0x800}, &record), RADICLE_STATUS_OK);
  radicle_placed_ref* decoded = nullptr;
  ASSERT_EQ(radicle_placed_ref_decode(env.get(), record, &decoded), RADICLE_STATUS_OK) << radicle_last_error();
  const std::unique_ptr<radicle_placed_ref, decltype(&radicle_placed_ref_free)> ref(decoded, radicle_placed_ref_free);
  ASSERT_EQ(ref->script_count, 1u);
  ASSERT_EQ(ref->scripts[0].property_count, 2u);
  const auto& holder = ref->scripts[0].properties[0];
  EXPECT_EQ(holder.has_structs, 1);
  ASSERT_EQ(holder.struct_count, 1u);
  ASSERT_EQ(holder.structs[0].member_count, 1u);
  EXPECT_STREQ(holder.structs[0].members[0].name, "Caf\xC3\xA9");
  EXPECT_STREQ(holder.structs[0].members[0].value.text, "Caf\xC3\xA9");
  const auto& labels = ref->scripts[0].properties[1];
  EXPECT_STREQ(labels.name, "Labels");
  ASSERT_EQ(labels.element_value_count, 1u);
  EXPECT_STREQ(labels.elements[0].text, "Caf\xC3\xA9");
}
}  // namespace sec_test_environment_script_elements
