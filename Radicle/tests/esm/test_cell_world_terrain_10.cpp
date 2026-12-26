#include "esm_test_helpers.hpp"
#include "env_node_fixture.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_authoring.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_records.h"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/terrain.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/land/heightmap.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "temp_data_dir.hpp"
#include "esm_env_weather_water_fixture.hpp"
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <set>

namespace sec_test_terrain_writer {
using fo4::test::esm::words; using fo4::test::esm::Bytes;
namespace {
constexpr const char* k_plugin_name = "Land.esp";
constexpr std::size_t k_side = fo4::env::k_land_grid;
constexpr std::size_t k_vertices = fo4::env::k_land_vertices;
struct Sub {
  std::string signature;
  Bytes data;
};
struct Rec {
  std::string signature;
  std::uint32_t form_id;
  std::vector<Sub> subrecords;
};
fo4::FormKey key(std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename(k_plugin_name), fo4::LocalFormId{local}};
}
Bytes zstring(std::string_view text) {
  Bytes out;
  for (const char ch : text) out.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  out.push_back(std::byte{0});
  return out;
}
Bytes vhgt(std::uint8_t trailing = 0) {
  fo4::test::ByteWriter out;
  out.f32(0.0f);
  for (std::size_t i = 0; i < k_vertices; ++i) out.u8(0);
  out.u8(0xAA);
  out.u8(0xBB);
  out.u8(trailing);
  return out.bytes;
}
Bytes btxt(std::uint32_t texture, std::uint8_t quadrant) {
  fo4::test::ByteWriter out;
  out.u32(texture);
  out.u8(quadrant);
  out.u8(0);
  out.u16(0);
  return out.bytes;
}
Bytes grid3(std::uint8_t seed) {
  Bytes out(k_vertices * 3);
  for (std::size_t i = 0; i < out.size(); ++i) out[i] = std::byte{static_cast<std::uint8_t>(seed + i)};
  return out;
}
Bytes make_plugin(const std::vector<Rec>& records) {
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
      {"LAND", 0x800, {{"DATA", words({0})}, {"VNML", grid3(1)}, {"VHGT", vhgt(0x33)}, {"VCLR", grid3(9)}, {"BTXT", btxt(0x810, 0)}}},
      {"LAND", 0x801, {{"DATA", words({0})}, {"VNML", grid3(2)}}}, {"LTEX", 0x810, {{"EDID", zstring("Dirt")}}}, {"LTEX", 0x811, {{"EDID", zstring("Rock")}}},
  };
}
fo4::Plugin read_fixture() {
  auto plugin = fo4::read_plugin(make_plugin(fixture()), k_plugin_name);
  fo4::assign_record_form_keys(plugin);
  return plugin;
}
std::filesystem::path temp_root() {
  const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
  return std::filesystem::temp_directory_path() / ("radicle_terrain_writer_" + std::to_string(id));
}
struct Saved {
  std::filesystem::path root;
  fo4::env::Environment env;
};
Saved save_and_load(const fo4::Plugin& plugin) {
  const auto root = temp_root();
  std::filesystem::create_directories(root);
  fo4::write_plugin_file(plugin, root / k_plugin_name);
  const std::filesystem::path paths[] = {root / k_plugin_name};
  return Saved{root, fo4::env::Environment::load(paths)};
}
struct RemoveOnExit {
  std::filesystem::path root;
  ~RemoveOnExit() {
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
  }
};
std::optional<fo4::env::LandHeightGrid> decoded_heights(const fo4::Plugin& plugin, std::uint32_t id) {
  auto saved = save_and_load(plugin);
  RemoveOnExit cleanup{saved.root};
  const auto* ref = saved.env.winner(key(id));
  if (ref == nullptr) return std::nullopt;
  return fo4::env::decode_land_heights(fo4::env::decode_landscape(saved.env, *ref));
}
Bytes plugin_image(const fo4::Plugin& plugin) { return fo4::write_plugin(plugin); }
std::vector<float> stepped_grid(float base) {
  std::vector<float> out(k_vertices);
  for (std::size_t r = 0; r < k_side; ++r) {
    for (std::size_t c = 0; c < k_side; ++c) {
      const auto steps = static_cast<int>((r * 7 + c * 11) % 41) - 20 + static_cast<int>(r) - static_cast<int>(c) * 2;
      out[r * k_side + c] = base + 8.0f * static_cast<float>(steps);
    }
  }
  return out;
}
}  // namespace
TEST(TerrainWriterHeights, RoundTripsNegativeAndPositiveHeightsExactly) {
  auto plugin = read_fixture();
  const auto heights = stepped_grid(-2048.0f);
  EXPECT_EQ(fo4::set_land_heights(plugin, key(0x800), heights), fo4::LandMutationStatus::updated);
  const auto decoded = decoded_heights(plugin, 0x800);
  ASSERT_TRUE(decoded.has_value());
  for (std::size_t i = 0; i < k_vertices; ++i) EXPECT_EQ(decoded->heights[i], heights[i]) << i;
  const auto positive = stepped_grid(1600.0f);
  EXPECT_EQ(fo4::set_land_heights(plugin, key(0x800), positive), fo4::LandMutationStatus::updated);
  const auto second = decoded_heights(plugin, 0x800);
  ASSERT_TRUE(second.has_value());
  for (std::size_t i = 0; i < k_vertices; ++i) EXPECT_EQ(second->heights[i], positive[i]) << i;
}
TEST(TerrainWriterHeights, SameHeightsReportUnchanged) {
  auto plugin = read_fixture();
  const auto heights = stepped_grid(-512.0f);
  ASSERT_EQ(fo4::set_land_heights(plugin, key(0x800), heights), fo4::LandMutationStatus::updated);
  const auto before = plugin_image(plugin);
  EXPECT_EQ(fo4::set_land_heights(plugin, key(0x800), heights), fo4::LandMutationStatus::unchanged);
  EXPECT_EQ(plugin_image(plugin), before);
}
namespace {
std::optional<Bytes> subrecord_payload(const fo4::Plugin& plugin, std::uint32_t id, std::string_view signature) {
  const auto reloaded = fo4::read_plugin(plugin_image(plugin), k_plugin_name);
  const auto* record = fo4::find_record(reloaded, key(id));
  if (record == nullptr) return std::nullopt;
  for (const auto& sub : record->subrecords) { if (sub.signature == fo4::Signature::from_string(signature)) return sub.data; }
  return std::nullopt;
}
}  // namespace
TEST(TerrainWriterHeights, HeightsARecordAlreadyHasWriteBackUnchanged) {
  auto plugin = read_fixture();
  auto* record = const_cast<fo4::Record*>(fo4::find_record(plugin, key(0x800)));
  ASSERT_NE(record, nullptr);
  fo4::land::LandHeightmap stored;
  stored.offset = 100.5f;
  stored.deltas[0] = 3;
  stored.deltas[1] = -2;
  stored.deltas[k_side] = 5;
  const auto bytes = fo4::land::encode_land_heightmap(stored);
  bool replaced = false;
  for (auto& sub : record->subrecords) {
    if (sub.signature != fo4::Signature::from_string("VHGT")) continue;
    sub.data.assign(bytes.begin(), bytes.end());
    replaced = true;
  }
  ASSERT_TRUE(replaced);
  const auto own = fo4::land::land_heights(stored);
  const std::vector<float> heights(own.begin(), own.end());
  // The fixture's DATA lacks the height bit, so the first write only repairs it.
  EXPECT_EQ(fo4::set_land_heights(plugin, key(0x800), heights), fo4::LandMutationStatus::updated);
  EXPECT_EQ(subrecord_payload(plugin, 0x800, "DATA"), words({1}));
  EXPECT_EQ(subrecord_payload(plugin, 0x800, "VHGT"), Bytes(bytes.begin(), bytes.end()));
  const auto before = plugin_image(plugin);
  EXPECT_EQ(fo4::set_land_heights(plugin, key(0x800), heights), fo4::LandMutationStatus::unchanged);
  EXPECT_EQ(plugin_image(plugin), before);
}
TEST(TerrainWriterHeights, SteepEdgeAcceptsFullDeltaRangeAndRefusesBeyond) {
  auto plugin = read_fixture();
  std::vector<float> heights(k_vertices, 0.0f);
  heights[1] = 8.0f * 127.0f;
  EXPECT_EQ(fo4::set_land_heights(plugin, key(0x800), heights), fo4::LandMutationStatus::updated);
  const auto decoded = decoded_heights(plugin, 0x800);
  ASSERT_TRUE(decoded.has_value());
  EXPECT_EQ(decoded->heights[1], 8.0f * 127.0f);
  const auto accepted = plugin_image(plugin);
  heights[1] = 8.0f * 128.0f;
  EXPECT_EQ(fo4::set_land_heights(plugin, key(0x800), heights), fo4::LandMutationStatus::height_out_of_range);
  EXPECT_EQ(plugin_image(plugin), accepted);
  for (std::size_t column = 1; column < k_side; ++column) heights[column] = -8.0f * 128.0f;
  heights[k_side] = 8.0f * -1.0f;
  EXPECT_EQ(fo4::set_land_heights(plugin, key(0x800), heights), fo4::LandMutationStatus::updated);
  const auto settled = plugin_image(plugin);
  heights[2] = 0.0f;
  EXPECT_EQ(fo4::set_land_heights(plugin, key(0x800), heights), fo4::LandMutationStatus::height_out_of_range);
  EXPECT_EQ(plugin_image(plugin), settled);
}
TEST(TerrainWriterHeights, PreservesTrailingBytesOfExistingVhgt) {
  auto plugin = read_fixture();
  ASSERT_EQ(fo4::set_land_heights(plugin, key(0x800), stepped_grid(-64.0f)), fo4::LandMutationStatus::updated);
  const auto reloaded = fo4::read_plugin(plugin_image(plugin), k_plugin_name);
  const auto* record = fo4::find_record(reloaded, key(0x800));
  ASSERT_NE(record, nullptr);
  const auto it = std::find_if(record->subrecords.begin(), record->subrecords.end(),
                               [](const fo4::Subrecord& sub) { return sub.signature == fo4::Signature::from_string("VHGT"); });
  ASSERT_NE(it, record->subrecords.end());
  ASSERT_EQ(it->data.size(), fo4::land::k_vhgt_size);
  EXPECT_EQ(it->data[4 + k_vertices], std::byte{0xAA});
  EXPECT_EQ(it->data[4 + k_vertices + 1], std::byte{0xBB});
  EXPECT_EQ(it->data[4 + k_vertices + 2], std::byte{0x33});
}
TEST(TerrainWriterHeights, RefusalsLeaveBytesUnchanged) {
  auto plugin = read_fixture();
  const auto before = plugin_image(plugin);
  auto heights = stepped_grid(-256.0f);
  EXPECT_EQ(fo4::set_land_heights(plugin, key(0x999), heights), fo4::LandMutationStatus::record_missing);
  EXPECT_EQ(fo4::set_land_heights(plugin, key(0x810), heights), fo4::LandMutationStatus::record_mismatch);
  EXPECT_EQ(fo4::set_land_heights(plugin, key(0x801), heights), fo4::LandMutationStatus::subrecord_missing);
  const std::vector<float> short_grid(k_vertices - 1, 0.0f);
  EXPECT_EQ(fo4::set_land_heights(plugin, key(0x800), short_grid), fo4::LandMutationStatus::size_mismatch);
  heights[3] = std::numeric_limits<float>::quiet_NaN();
  EXPECT_EQ(fo4::set_land_heights(plugin, key(0x800), heights), fo4::LandMutationStatus::value_invalid);
  heights = stepped_grid(-256.0f);
  heights[5] += 3.0f;
  EXPECT_EQ(fo4::set_land_heights(plugin, key(0x800), heights), fo4::LandMutationStatus::height_unrepresentable);
  EXPECT_EQ(plugin_image(plugin), before);
}
TEST(TerrainWriterVectors, NormalsAndColorsRoundTripAndRefuseBadSizes) {
  auto plugin = read_fixture();
  const auto normals = grid3(5);
  const auto colors = grid3(77);
  EXPECT_EQ(fo4::set_land_normals(plugin, key(0x800), normals), fo4::LandMutationStatus::updated);
  EXPECT_EQ(fo4::set_land_vertex_colors(plugin, key(0x800), colors), fo4::LandMutationStatus::updated);
  EXPECT_EQ(subrecord_payload(plugin, 0x800, "VNML"), normals);
  EXPECT_EQ(subrecord_payload(plugin, 0x800, "VCLR"), colors);
  EXPECT_EQ(fo4::set_land_normals(plugin, key(0x800), normals), fo4::LandMutationStatus::unchanged);
  EXPECT_EQ(fo4::set_land_vertex_colors(plugin, key(0x800), colors), fo4::LandMutationStatus::unchanged);
  const auto before = plugin_image(plugin);
  const Bytes short_grid(k_vertices * 3 - 1, std::byte{1});
  const Bytes long_grid(k_vertices * 3 + 1, std::byte{1});
  EXPECT_EQ(fo4::set_land_normals(plugin, key(0x800), short_grid), fo4::LandMutationStatus::size_mismatch);
  EXPECT_EQ(fo4::set_land_vertex_colors(plugin, key(0x800), long_grid), fo4::LandMutationStatus::size_mismatch);
  EXPECT_EQ(fo4::set_land_vertex_colors(plugin, key(0x801), colors), fo4::LandMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_land_normals(plugin, key(0x999), normals), fo4::LandMutationStatus::record_missing);
  EXPECT_EQ(fo4::set_land_normals(plugin, key(0x811), normals), fo4::LandMutationStatus::record_mismatch);
  EXPECT_EQ(plugin_image(plugin), before);
}
namespace {
constexpr std::size_t k_alpha_count = fo4::env::k_land_alpha_grid * fo4::env::k_land_alpha_grid;
std::vector<std::string> signatures_of(const fo4::Plugin& plugin, std::uint32_t id) {
  std::vector<std::string> out;
  const auto reloaded = fo4::read_plugin(plugin_image(plugin), k_plugin_name);
  const auto* record = fo4::find_record(reloaded, key(id));
  if (record == nullptr) return out;
  for (const auto& sub : record->subrecords) out.push_back(std::string{sub.signature.to_string()});
  return out;
}
Bytes texture_payload(std::uint32_t texture, std::uint8_t quadrant, std::uint16_t layer) {
  fo4::test::ByteWriter out;
  out.u32(texture);
  out.u8(quadrant);
  out.u8(0);
  out.u16(layer);
  return out.bytes;
}
Bytes alpha_cell(std::uint16_t cell, float opacity) {
  fo4::test::ByteWriter out;
  out.u16(cell);
  out.u16(0);
  out.f32(opacity);
  return out.bytes;
}
Bytes joined(Bytes first, const Bytes& second) {
  first.insert(first.end(), second.begin(), second.end());
  return first;
}
std::vector<float> alpha_grid(std::initializer_list<std::pair<std::size_t, float>> cells) {
  std::vector<float> out(k_alpha_count, 0.0f);
  for (const auto& [cell, value] : cells) out[cell] = value;
  return out;
}
struct BaseRow {
  std::uint8_t quadrant;
  std::uint16_t layer;
  fo4::FormKey texture;
};
struct AlphaRow {
  std::uint8_t quadrant;
  std::uint16_t layer;
  std::optional<fo4::FormKey> texture;
  std::vector<float> alpha;
};
std::vector<BaseRow> decoded_base_layers(const fo4::Plugin& plugin, std::uint32_t id) {
  std::vector<BaseRow> out;
  auto saved = save_and_load(plugin);
  RemoveOnExit cleanup{saved.root};
  const auto* ref = saved.env.winner(key(id));
  if (ref == nullptr) return out;
  const auto land = fo4::env::decode_landscape(saved.env, *ref);
  for (const auto& layer : land.layers) {
    if (layer.base) out.push_back(BaseRow{layer.quadrant, layer.layer, layer.texture});
  }
  return out;
}
std::vector<AlphaRow> decoded_alpha_layers(const fo4::Plugin& plugin, std::uint32_t id) {
  std::vector<AlphaRow> out;
  auto saved = save_and_load(plugin);
  RemoveOnExit cleanup{saved.root};
  const auto* ref = saved.env.winner(key(id));
  if (ref == nullptr) return out;
  const auto land = fo4::env::decode_landscape(saved.env, *ref);
  for (const auto& layer : fo4::env::decode_layer_alpha(land)) {
    out.push_back(AlphaRow{layer.quadrant, layer.layer, layer.texture, std::vector<float>(layer.alpha.begin(), layer.alpha.end())});
  }
  return out;
}
const std::vector<std::string> k_base_only{"DATA", "VNML", "VHGT", "VCLR", "BTXT"};
}  // namespace
TEST(TerrainWriterBaseTexture, SetsTheMissingLayerBitForAnUnchangedTexture) {
  auto plugin = read_fixture();
  EXPECT_EQ(fo4::set_land_base_texture(plugin, key(0x800), 0, key(0x810), 0), fo4::LandMutationStatus::updated);
  EXPECT_EQ(subrecord_payload(plugin, 0x800, "DATA"), words({4}));
  EXPECT_EQ(fo4::set_land_base_texture(plugin, key(0x800), 0, key(0x810), 0), fo4::LandMutationStatus::unchanged);
}
TEST(TerrainWriterBaseTexture, AnAddedAlphaLayerSetsTheLayerBit) {
  auto plugin = read_fixture();
  std::size_t index = 0;
  ASSERT_EQ(fo4::add_land_alpha_layer(plugin, key(0x800), 1, key(0x811), 3, alpha_grid({{0, 0.5f}}), &index), fo4::LandMutationStatus::updated);
  EXPECT_EQ(subrecord_payload(plugin, 0x800, "DATA"), words({4}));
}
TEST(TerrainWriterBaseTexture, RoundTripsAndReplacesPerQuadrant) {
  auto plugin = read_fixture();
  EXPECT_EQ(fo4::set_land_base_texture(plugin, key(0x800), 0, key(0x811), 0), fo4::LandMutationStatus::updated);
  auto base = decoded_base_layers(plugin, 0x800);
  ASSERT_EQ(base.size(), 1u);
  EXPECT_EQ(base[0].quadrant, 0);
  EXPECT_EQ(base[0].texture, key(0x811));
  EXPECT_EQ(subrecord_payload(plugin, 0x800, "BTXT"), texture_payload(0x811, 0, 0));
  EXPECT_NE(std::to_integer<int>(subrecord_payload(plugin, 0x800, "DATA").value()[0]) & 0x4, 0);
  EXPECT_EQ(fo4::set_land_base_texture(plugin, key(0x800), 3, key(0x810), 7), fo4::LandMutationStatus::updated);
  base = decoded_base_layers(plugin, 0x800);
  ASSERT_EQ(base.size(), 2u);
  EXPECT_EQ(base[1].quadrant, 3);
  EXPECT_EQ(base[1].layer, 7);
  EXPECT_EQ(base[1].texture, key(0x810));
  EXPECT_EQ(signatures_of(plugin, 0x800), (std::vector<std::string>{"DATA", "VNML", "VHGT", "VCLR", "BTXT", "BTXT"}));
}
TEST(TerrainWriterBaseTexture, InsertsBeforeAlphaLayersAndReportsUnchanged) {
  auto plugin = read_fixture();
  std::size_t index = 0;
  ASSERT_EQ(fo4::add_land_alpha_layer(plugin, key(0x800), 1, key(0x811), 3, alpha_grid({{0, 0.5f}}), &index), fo4::LandMutationStatus::updated);
  EXPECT_EQ(fo4::set_land_base_texture(plugin, key(0x800), 1, key(0x810), 0), fo4::LandMutationStatus::updated);
  EXPECT_EQ(signatures_of(plugin, 0x800), (std::vector<std::string>{"DATA", "VNML", "VHGT", "VCLR", "BTXT", "BTXT", "ATXT", "VTXT"}));
  const auto before = plugin_image(plugin);
  EXPECT_EQ(fo4::set_land_base_texture(plugin, key(0x800), 1, key(0x810), 0), fo4::LandMutationStatus::unchanged);
  EXPECT_EQ(plugin_image(plugin), before);
}
TEST(TerrainWriterBaseTexture, RefusalsLeaveBytesUnchanged) {
  auto plugin = read_fixture();
  const auto before = plugin_image(plugin);
  EXPECT_EQ(fo4::set_land_base_texture(plugin, key(0x999), 0, key(0x810), 0), fo4::LandMutationStatus::record_missing);
  EXPECT_EQ(fo4::set_land_base_texture(plugin, key(0x811), 0, key(0x810), 0), fo4::LandMutationStatus::record_mismatch);
  EXPECT_EQ(fo4::set_land_base_texture(plugin, key(0x800), 4, key(0x810), 0), fo4::LandMutationStatus::quadrant_invalid);
  EXPECT_EQ(fo4::set_land_base_texture(plugin, key(0x800), 0, fo4::FormKey{}, 0), fo4::LandMutationStatus::texture_missing);
  EXPECT_EQ(fo4::set_land_base_texture(plugin, key(0x800), 0, key(0x800), 0), fo4::LandMutationStatus::texture_mismatch);
  EXPECT_EQ(fo4::set_land_base_texture(plugin, key(0x800), 0, key(0x999), 0), fo4::LandMutationStatus::texture_mismatch);
  EXPECT_EQ(plugin_image(plugin), before);
}
TEST(TerrainWriterAlphaLayers, RoundTripsLayersInOrderWithIndexes) {
  auto plugin = read_fixture();
  const auto first = alpha_grid({{0, 0.5f}, {17 * 2 + 5, 1.0f}});
  std::size_t index = 99;
  ASSERT_EQ(fo4::add_land_alpha_layer(plugin, key(0x800), 1, key(0x811), 3, first, &index), fo4::LandMutationStatus::updated);
  EXPECT_EQ(index, 0u);
  const auto second = alpha_grid({{16, 0.25f}});
  ASSERT_EQ(fo4::add_land_alpha_layer(plugin, key(0x800), 0, key(0x810), 9, second, &index), fo4::LandMutationStatus::updated);
  EXPECT_EQ(index, 1u);
  EXPECT_EQ(signatures_of(plugin, 0x800), (std::vector<std::string>{"DATA", "VNML", "VHGT", "VCLR", "BTXT", "ATXT", "VTXT", "ATXT", "VTXT"}));
  EXPECT_EQ(subrecord_payload(plugin, 0x800, "ATXT"), texture_payload(0x811, 1, 3));
  EXPECT_EQ(subrecord_payload(plugin, 0x800, "VTXT"), joined(alpha_cell(0, 0.5f), alpha_cell(39, 1.0f)));
  const auto layers = decoded_alpha_layers(plugin, 0x800);
  ASSERT_EQ(layers.size(), 2u);
  EXPECT_EQ(layers[0].quadrant, 1);
  EXPECT_EQ(layers[0].layer, 3);
  ASSERT_TRUE(layers[0].texture.has_value());
  EXPECT_EQ(*layers[0].texture, key(0x811));
  EXPECT_EQ(layers[0].alpha, first);
  EXPECT_EQ(layers[1].quadrant, 0);
  EXPECT_EQ(layers[1].layer, 9);
  EXPECT_EQ(layers[1].alpha, second);
}
TEST(TerrainWriterAlphaLayers, RemoveDropsOneLayerWithItsAlphaAndKeepsBaseLayers) {
  auto plugin = read_fixture();
  const auto first = alpha_grid({{0, 0.5f}, {17 * 2 + 5, 1.0f}});
  const auto second = alpha_grid({{16, 0.25f}});
  ASSERT_EQ(fo4::add_land_alpha_layer(plugin, key(0x800), 1, key(0x811), 3, first), fo4::LandMutationStatus::updated);
  ASSERT_EQ(fo4::add_land_alpha_layer(plugin, key(0x800), 0, key(0x810), 9, second), fo4::LandMutationStatus::updated);
  EXPECT_EQ(fo4::remove_land_alpha_layer(plugin, key(0x800), 0), fo4::LandMutationStatus::updated);
  const auto layers = decoded_alpha_layers(plugin, 0x800);
  ASSERT_EQ(layers.size(), 1u);
  EXPECT_EQ(layers[0].layer, 9);
  EXPECT_EQ(layers[0].alpha, second);
  EXPECT_EQ(signatures_of(plugin, 0x800), (std::vector<std::string>{"DATA", "VNML", "VHGT", "VCLR", "BTXT", "ATXT", "VTXT"}));
  EXPECT_EQ(fo4::remove_land_alpha_layer(plugin, key(0x800), 1), fo4::LandMutationStatus::index_out_of_range);
  EXPECT_EQ(fo4::remove_land_alpha_layer(plugin, key(0x800), 0), fo4::LandMutationStatus::updated);
  EXPECT_EQ(signatures_of(plugin, 0x800), k_base_only);
  EXPECT_EQ(decoded_base_layers(plugin, 0x800).size(), 1u);
  EXPECT_EQ(fo4::remove_land_alpha_layer(plugin, key(0x800), 0), fo4::LandMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::remove_land_alpha_layer(plugin, key(0x801), 0), fo4::LandMutationStatus::subrecord_missing);
}
TEST(TerrainWriterAlphaLayers, RefusalsLeaveBytesAndIndexUnchanged) {
  auto plugin = read_fixture();
  const auto before = plugin_image(plugin);
  const auto valid = alpha_grid({{0, 0.5f}});
  std::size_t index = 99;
  EXPECT_EQ(fo4::add_land_alpha_layer(plugin, key(0x999), 0, key(0x810), 0, valid, &index), fo4::LandMutationStatus::record_missing);
  EXPECT_EQ(fo4::add_land_alpha_layer(plugin, key(0x811), 0, key(0x810), 0, valid, &index), fo4::LandMutationStatus::record_mismatch);
  EXPECT_EQ(fo4::add_land_alpha_layer(plugin, key(0x800), 4, key(0x810), 0, valid, &index), fo4::LandMutationStatus::quadrant_invalid);
  const std::vector<float> short_alpha(k_alpha_count - 1, 0.0f);
  EXPECT_EQ(fo4::add_land_alpha_layer(plugin, key(0x800), 0, key(0x810), 0, short_alpha, &index), fo4::LandMutationStatus::size_mismatch);
  auto not_a_number = valid;
  not_a_number[3] = std::numeric_limits<float>::quiet_NaN();
  EXPECT_EQ(fo4::add_land_alpha_layer(plugin, key(0x800), 0, key(0x810), 0, not_a_number, &index), fo4::LandMutationStatus::value_invalid);
  auto negative = valid;
  negative[3] = -0.1f;
  EXPECT_EQ(fo4::add_land_alpha_layer(plugin, key(0x800), 0, key(0x810), 0, negative, &index), fo4::LandMutationStatus::value_invalid);
  auto over = valid;
  over[3] = 1.5f;
  EXPECT_EQ(fo4::add_land_alpha_layer(plugin, key(0x800), 0, key(0x810), 0, over, &index), fo4::LandMutationStatus::value_invalid);
  const std::vector<float> covers_nothing(k_alpha_count, 0.0f);
  EXPECT_EQ(fo4::add_land_alpha_layer(plugin, key(0x800), 0, key(0x810), 0, covers_nothing, &index), fo4::LandMutationStatus::value_invalid);
  EXPECT_EQ(fo4::add_land_alpha_layer(plugin, key(0x800), 0, fo4::FormKey{}, 0, valid, &index), fo4::LandMutationStatus::texture_missing);
  EXPECT_EQ(fo4::add_land_alpha_layer(plugin, key(0x800), 0, key(0x800), 0, valid, &index), fo4::LandMutationStatus::texture_mismatch);
  EXPECT_EQ(index, 0u);
  EXPECT_EQ(plugin_image(plugin), before);
  EXPECT_EQ(fo4::remove_land_alpha_layer(plugin, key(0x999), 0), fo4::LandMutationStatus::record_missing);
  EXPECT_EQ(fo4::remove_land_alpha_layer(plugin, key(0x800), 0), fo4::LandMutationStatus::subrecord_missing);
  EXPECT_EQ(plugin_image(plugin), before);
}
TEST(TerrainWriterAlphaLayers, LayersAboveElevenAndTakenSlotsAreRefused) {
  auto plugin = read_fixture();
  const auto alpha = alpha_grid({{0, 0.5f}});
  ASSERT_EQ(fo4::add_land_alpha_layer(plugin, key(0x800), 1, key(0x811), 11, alpha), fo4::LandMutationStatus::updated);
  const auto before = plugin_image(plugin);
  EXPECT_EQ(fo4::add_land_alpha_layer(plugin, key(0x800), 1, key(0x810), 11, alpha), fo4::LandMutationStatus::layer_exists);
  EXPECT_EQ(fo4::add_land_alpha_layer(plugin, key(0x800), 1, key(0x810), 12, alpha), fo4::LandMutationStatus::layer_invalid);
  EXPECT_EQ(plugin_image(plugin), before);
  EXPECT_EQ(fo4::add_land_alpha_layer(plugin, key(0x800), 2, key(0x810), 11, alpha), fo4::LandMutationStatus::updated);
}
TEST(TerrainWriterAlphaLayers, PercentOpacityAndAVtxtAfterOtherSubrecordsAreRead) {
  auto plugin = fo4::read_plugin(make_plugin({{"LAND", 0x800, {{"ATXT", btxt(0x810, 0)}, {"BTXT", btxt(0x810, 1)}, {"VTXT", alpha_cell(0, 50.0f)}}},
                                              {"LTEX", 0x810, {{"EDID", zstring("Dirt")}}}}),
                                 k_plugin_name);
  fo4::assign_record_form_keys(plugin);
  const auto layers = decoded_alpha_layers(plugin, 0x800);
  ASSERT_EQ(layers.size(), 1u);
  EXPECT_EQ(layers[0].alpha, alpha_grid({{0, 0.5f}}));
  EXPECT_EQ(fo4::remove_land_alpha_layer(plugin, key(0x800), 0), fo4::LandMutationStatus::updated);
  EXPECT_EQ(signatures_of(plugin, 0x800), (std::vector<std::string>{"BTXT"}));
}
TEST(TerrainWriterHeights, VertexWritesSetTheDataFlagsTheGameChecks) {
  auto plugin = read_fixture();
  ASSERT_EQ(fo4::set_land_heights(plugin, key(0x800), stepped_grid(-64.0f)), fo4::LandMutationStatus::updated);
  EXPECT_EQ(subrecord_payload(plugin, 0x800, "DATA"), words({1}));
  ASSERT_EQ(fo4::set_land_vertex_colors(plugin, key(0x800), grid3(4)), fo4::LandMutationStatus::updated);
  EXPECT_EQ(subrecord_payload(plugin, 0x800, "DATA"), words({3}));
  ASSERT_EQ(fo4::set_land_normals(plugin, key(0x801), grid3(4)), fo4::LandMutationStatus::updated);
  EXPECT_EQ(subrecord_payload(plugin, 0x801, "DATA"), words({1}));
}
TEST(TerrainWriterHeights, AnEmptyDataPayloadIsRepaired) {
  auto plugin = fo4::read_plugin(make_plugin({{"LAND", 0x800, {{"DATA", {}}, {"VNML", grid3(1)}}}}), k_plugin_name);
  fo4::assign_record_form_keys(plugin);
  EXPECT_EQ(fo4::set_land_normals(plugin, key(0x800), grid3(1)), fo4::LandMutationStatus::updated);
  EXPECT_EQ(subrecord_payload(plugin, 0x800, "DATA"), words({1}));
}
TEST(TerrainWriterAlphaLayers, NewLayersInsertBeforeVtexWhenNoLayersExist) {
  auto plugin = fo4::read_plugin(make_plugin({
                                     {"LAND", 0x802, {{"DATA", words({0})}, {"VTEX", words({0x810})}}}, {"LTEX", 0x810, {{"EDID", zstring("Dirt")}}}, }),
                                 k_plugin_name);
  fo4::assign_record_form_keys(plugin);
  EXPECT_EQ(fo4::set_land_base_texture(plugin, key(0x802), 0, key(0x810), 0), fo4::LandMutationStatus::updated);
  EXPECT_EQ(signatures_of(plugin, 0x802), (std::vector<std::string>{"DATA", "BTXT", "VTEX"}));
  std::size_t index = 99;
  EXPECT_EQ(fo4::add_land_alpha_layer(plugin, key(0x802), 1, key(0x810), 3, alpha_grid({{0, 0.5f}}), &index), fo4::LandMutationStatus::updated);
  EXPECT_EQ(index, 0u);
  EXPECT_EQ(signatures_of(plugin, 0x802), (std::vector<std::string>{"DATA", "BTXT", "ATXT", "VTXT", "VTEX"}));
}
}  // namespace sec_test_terrain_writer

namespace sec_test_water_c_api {
namespace {
using namespace fo4::test::water;
radicle_form_key rkey(std::uint32_t id) { return radicle_form_key{k_plugin, id}; }
void write_file(const std::filesystem::path& path, const Bytes& bytes) {
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
}
TEST(WaterCApi, FieldLinkAuthoringAndCreateStatusesMapAndSurviveReload) {
  const TempDir dir;
  std::filesystem::create_directories(dir.path() / "out");
  const auto source = dir.path() / k_plugin;
  write_file(source, build(fixture()));
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(source.string().c_str(), &plugin), RADICLE_STATUS_OK);
  const radicle_form_key full = rkey(k_full), old = rkey(k_short), bare = rkey(k_bare);
  const radicle_form_key sndr = rkey(k_sndr), spel = rkey(k_spel), imgs = rkey(k_imgs), misc = rkey(k_misc);
  const radicle_form_key unknown_master{"Other.esm", 1};
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, full, "WATR\\DepthAmount", 0, "2048"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, full, "WATR\\DeepColorBlue", 0, "77"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, full, "WATR\\DeepColorBlue", 1, "77"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, full, "WATR\\DeepColorBlue", 0, "256"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, old, "WATR\\SiltAmount", 0, "1"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, old, "WATR\\ScreenSpaceReflections", 0, "1"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, full, "WATR\\ScreenSpaceReflections", 0, "2"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, full, "WATR\\NoSuchField", 0, "1"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, rkey(k_misc), "WATR\\Flags", 0, "1"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, rkey(0x999), "WATR\\Flags", 0, "1"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, full, "WATR\\Flags", 0, "4"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, full, "WATR\\AngularVelocityY", 0, "9"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_string(plugin, full, "WATR\\Layer2NoiseTexture", 0, "water\\b\xC3\xA4.dds"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_string(plugin, full, "WATR\\Name", 0, "\xE4"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_string(plugin, bare, "WATR\\Name", 0, "Pond"), RADICLE_STATUS_NOT_FOUND);
  size_t count = 9;
  EXPECT_EQ(radicle_plugin_record_field_count(plugin, full, "WATR\\ImageSpace", &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 1u);
  EXPECT_EQ(radicle_plugin_record_field_count(plugin, bare, "WATR\\OpenSound", &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, full, "WATR\\OpenSound", 0, nullptr), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, full, "WATR\\ImageSpace", 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, full, "WATR\\ImageSpace", 0, &misc), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, full, "WATR\\ConsumeSpell", 0, &unknown_master), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, old, "WATR\\ContactSpell", 0, &spel), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, old, "WATR\\ImageSpace", 0, &imgs), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_add_subrecord(plugin, bare, "SNAM"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_add_subrecord(plugin, bare, "SNAM"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, bare, "WATR\\OpenSound", 0, &sndr), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_add_subrecord(plugin, bare, "NAM0"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_add_subrecord(plugin, bare, "INAM"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_subrecord(plugin, bare, "GNAM"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_subrecord(plugin, rkey(0x999), "NAM0"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_remove_subrecord(plugin, bare, "DNAM", 0), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_remove_subrecord(plugin, bare, "FNAM", 0), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_remove_subrecord(plugin, full, "GNAM", 0), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_remove_subrecord(plugin, full, "GNAM", 0), RADICLE_STATUS_NOT_FOUND);
  radicle_form_key created{};
  ASSERT_EQ(radicle_plugin_create_record(plugin, "WATR", "CWater", &created), RADICLE_STATUS_OK);
  const auto created_id = created.local_id;
  EXPECT_EQ(created_id, 0x900u);
  ASSERT_EQ(radicle_plugin_set_record_scalar_at(plugin, created, "WATR\\Layer1UVScale", 0, "64"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_add_subrecord(plugin, created, "NAM2"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_record_string(plugin, created, "WATR\\Layer1NoiseTexture", 0, "water\\c.dds"), RADICLE_STATUS_OK);
  const auto saved = (dir.path() / "out" / k_plugin).string();
  ASSERT_EQ(radicle_plugin_write_file(plugin, saved.c_str()), RADICLE_STATUS_OK);
  radicle_plugin_destroy(plugin);
  const char* paths[] = {saved.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_record* handle = nullptr;
  radicle_water_info water{};
  ASSERT_EQ(radicle_env_winner(env, full, &handle), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_water_get_info(env, handle, &water), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(water.fog_depth_amount, 2048.0f);
  EXPECT_EQ(water.fog_deep_color.blue, 77);
  EXPECT_EQ(water.flags, 4);
  EXPECT_FLOAT_EQ(water.angular_velocity[1], 9.0f);
  EXPECT_STREQ(water.noise_textures[1], "water\\b\xC3\xA4.dds");
  ASSERT_EQ(radicle_env_winner(env, rkey(created_id), &handle), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_water_get_info(env, handle, &water), RADICLE_STATUS_OK);
  EXPECT_EQ(water.has_visual, 1);
  EXPECT_FLOAT_EQ(water.fog_depth_amount, 8192.0f);
  EXPECT_FLOAT_EQ(water.noise_uv_scale[0], 64.0f);
  EXPECT_FLOAT_EQ(water.noise_uv_scale[1], 100.0f);
  EXPECT_EQ(water.screen_space_reflections, 1);
  EXPECT_STREQ(water.noise_textures[0], "water\\c.dds");
  ASSERT_EQ(radicle_env_winner(env, bare, &handle), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_water_get_info(env, handle, &water), RADICLE_STATUS_OK);
  EXPECT_EQ(water.has_linear_velocity, 1);
  radicle_env_destroy(env);
  std::ifstream file(saved, std::ios::binary);
  const std::vector<char> chars{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  Bytes bytes(chars.size());
  std::memcpy(bytes.data(), chars.data(), chars.size());
  const auto reread = read(bytes);
  EXPECT_EQ(payload(reread, k_bare, "SNAM"), words({k_sndr}));
  EXPECT_EQ(payload(reread, k_full, "SNAM"), words({0}));
  EXPECT_EQ(order(reread, k_full), (Order{"EDID", "FULL", "ANAM", "FNAM", "TNAM", "SNAM", "XNAM", "YNAM", "INAM", "DATA", "DNAM",
                                          "NAM0", "NAM1", "NAM2", "NAM3", "NAM4"}));
  for (const auto id : {k_full, k_short, k_bare, created_id}) { EXPECT_TRUE(authoring_clean(reread, key(id))) << id; }
}
TEST(WaterCApi, ResolveRejectsARecordFromAnotherEnvironment) {
  const TempDir dir;
  const auto source = (dir.path() / k_plugin).string();
  write_file(source, build(fixture()));
  const char* paths[] = {source.c_str()};
  radicle_env* env_a = nullptr;
  radicle_env* env_b = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env_a), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_env_load(paths, 1, &env_b), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_record* handle = nullptr;
  ASSERT_EQ(radicle_env_winner(env_a, rkey(k_full), &handle), RADICLE_STATUS_OK);
  radicle_water_selection selection{};
  selection.uses_default_water = 7;
  EXPECT_EQ(radicle_water_resolve(env_b, handle, &selection), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("does not belong"), std::string::npos);
  EXPECT_EQ(selection.uses_default_water, 7);
  radicle_env_destroy(env_b);
  radicle_env_destroy(env_a);
}
}  // namespace sec_test_water_c_api

namespace sec_test_cell_audit {
namespace {
using namespace fo4::test::envnode;
using fo4::FormKey;
using fo4::forms::apply_cell_audit;
using fo4::forms::audit_plugin_cells;
using fo4::forms::CleanupApplyStatus;
using fo4::forms::CleanupReason;
constexpr std::uint32_t k_cell = 0x810;
Node statics() {
  return top("STAT", {rec("STAT", 0x900, {{"EDID", zstring("Crate")}}), rec("STAT", 0x902, {{"EDID", zstring("Barrel")}}),
                      rec("STAT", 0x903, {{"EDID", zstring("Lamp")}})});
}
Node placed(std::uint32_t id, std::uint32_t base, float x, float y, float z, float rot_z = 0.0f, std::uint32_t flags = 0) {
  return rec("REFR", id, {{"NAME", bytes_of({base})}, {"DATA", floats({x, y, z, 0.0f, 0.0f, rot_z})}}, flags);
}
Node cell_block(std::vector<Node> temporary) {
  return top("CELL", {grp(0, 2, {grp(0, 3, {rec("CELL", k_cell, {{"DATA", {std::byte{0x01}, std::byte{0}}}}),
                                              grp(k_cell, 6, {grp(k_cell, 9, std::move(temporary))})})})});
}
void write_fixture(fo4::test::TempDataDir& dir) {
  dir.write("Base.esm", make_plugin({}, {statics(), cell_block({placed(0x811, 0x900, 100, 200, 0), placed(0x812, 0x902, 300, 0, 0),
                                         placed(0x813, 0x902, 300, 0, 0), placed(0x817, 0x903, 900, 0, 0)})}), 0);
  dir.write("Patch.esp", make_plugin({"Base.esm"}, {cell_block({placed(0x01000820, 0x900, 500, 0, 0), placed(0x01000821, 0x900, 500, 0, 0),
                                     placed(0x01000822, 0x900, 500, 0, 0, 0.3f), placed(0x01000823, 0x900, 100, 200, 0), placed(0x812, 0x902, 300, 0, 0),
                                     rec("REFR", 0x817, {}, 0x20)})}), 1);
}
fo4::env::Environment load(fo4::test::TempDataDir& dir, const std::vector<std::string>& names) {
  std::vector<std::filesystem::path> paths;
  for (const auto& name : names) paths.push_back(dir.path() / name);
  return fo4::env::Environment::load(paths);
}
std::set<FormKey> survivors(const fo4::env::Environment& env, const FormKey& cell) {
  std::set<FormKey> keys;
  for (const auto& child : env.cell_children(cell)) keys.insert(child.ref->record->form_key);
  return keys;
}
}  // namespace
// Catches a report that lists a master's own duplicates: only the plugin's own duplicates must be listed, and 0.3 rad apart must not merge.
TEST(CellAudit, ReportsOnlyThePluginsOwnDuplicatesIdenticalOverridesAndDeletedReferences) {
  fo4::test::TempDataDir dir;
  write_fixture(dir);
  const auto env = load(dir, {"Base.esm", "Patch.esp"});
  const auto audit = audit_plugin_cells(env, *env.find_plugin("Patch.esp"), false);
  ASSERT_EQ(audit.duplicates.size(), 1u);
  const auto& entries = audit.duplicates.front().entries;
  ASSERT_EQ(entries.size(), 2u);
  EXPECT_EQ(entries[0].reference, FormKey::parse("000821:Patch.esp"));
  EXPECT_EQ(entries[0].kept, FormKey::parse("000820:Patch.esp"));
  EXPECT_EQ(entries[0].reason, CleanupReason::duplicate);
  EXPECT_EQ(entries[1].reference, FormKey::parse("000823:Patch.esp"));
  EXPECT_EQ(entries[1].kept, FormKey::parse("000811:Base.esm"));
  ASSERT_EQ(audit.identical.size(), 1u);
  EXPECT_EQ(audit.identical.front().key, FormKey::parse("000812:Base.esm"));
  EXPECT_EQ(audit.deleted_references, 1u);
  const auto base_only = audit_plugin_cells(env, *env.find_plugin("Base.esm"), false);
  EXPECT_TRUE(base_only.identical.empty());
}
// Catches an apply that leaves findings behind: the plugin must hold no listed finding afterwards and no unlisted reference may go.
TEST(CellAudit, ApplyRemovesWhatTheDryRunListedAndNothingElse) {
  fo4::test::TempDataDir dir;
  write_fixture(dir);
  const auto env = load(dir, {"Base.esm", "Patch.esp"});
  const auto index = *env.find_plugin("Patch.esp");
  const auto audit = audit_plugin_cells(env, index, false);
  auto patch = env.plugin(index);
  const auto result = apply_cell_audit(patch, env, audit);
  EXPECT_EQ(result.status, CleanupApplyStatus::applied);
  EXPECT_EQ(result.duplicates, 2u);
  EXPECT_EQ(result.identical, 1u);
  dir.write("Readback.esp", fo4::write_plugin(patch), 2);
  const auto after_env = load(dir, {"Base.esm", "Readback.esp"});
  EXPECT_EQ(survivors(after_env, FormKey::parse("000810:Base.esm")), (std::set<FormKey>{FormKey::parse("000811:Base.esm"), FormKey::parse("000812:Base.esm"),
                               FormKey::parse("000813:Base.esm"), FormKey::parse("000820:Readback.esp"), FormKey::parse("000822:Readback.esp")}));
  const auto again = audit_plugin_cells(after_env, *after_env.find_plugin("Readback.esp"), false);
  EXPECT_TRUE(again.duplicates.empty());
  EXPECT_TRUE(again.identical.empty());
}
TEST(CellAudit, OnlyCellNarrowsEveryList) {
  fo4::test::TempDataDir dir;
  write_fixture(dir);
  const auto env = load(dir, {"Base.esm", "Patch.esp"});
  const auto other = audit_plugin_cells(env, *env.find_plugin("Patch.esp"), false, FormKey::parse("000999:Base.esm"));
  EXPECT_TRUE(other.duplicates.empty());
  EXPECT_TRUE(other.identical.empty());
  EXPECT_EQ(other.deleted_references, 0u);
}
}  // namespace sec_test_cell_audit

namespace sec_test_exterior_cell_grid {
namespace {
void expect_layout(std::int32_t x, std::int32_t y, std::int32_t block_x, std::int32_t block_y, std::int32_t subblock_x, std::int32_t subblock_y) {
  const auto layout = fo4::forms::exterior_cell_grid_layout(x, y);
  EXPECT_EQ(layout.cell_x, x);
  EXPECT_EQ(layout.cell_y, y);
  EXPECT_EQ(layout.block_x, block_x);
  EXPECT_EQ(layout.block_y, block_y);
  EXPECT_EQ(layout.subblock_x, subblock_x);
  EXPECT_EQ(layout.subblock_y, subblock_y);
}
}
TEST(ExteriorCellGrid, UsesFloorDivisionAcrossPositiveAndNegativeBoundaries) {
  expect_layout(0, 0, 0, 0, 0, 0);
  expect_layout(7, 7, 0, 0, 0, 0);
  expect_layout(8, 8, 0, 0, 1, 1);
  expect_layout(31, 31, 0, 0, 3, 3);
  expect_layout(32, 32, 1, 1, 4, 4);
  expect_layout(-1, -1, -1, -1, -1, -1);
  expect_layout(-8, -8, -1, -1, -1, -1);
  expect_layout(-9, -9, -1, -1, -2, -2);
  expect_layout(-31, -31, -1, -1, -4, -4);
  expect_layout(-32, -32, -1, -1, -4, -4);
  expect_layout(-33, -33, -2, -2, -5, -5);
  expect_layout(-33, 32, -2, 1, -5, 4);
}
TEST(ExteriorCellGrid, EnforcesCreationKitCoordinateRange) {
  EXPECT_TRUE(fo4::forms::exterior_cell_coordinate_valid(-110));
  EXPECT_TRUE(fo4::forms::exterior_cell_coordinate_valid(110));
  EXPECT_FALSE(fo4::forms::exterior_cell_coordinate_valid(-111));
  EXPECT_FALSE(fo4::forms::exterior_cell_coordinate_valid(111));
  EXPECT_NO_THROW(static_cast<void>( fo4::forms::exterior_cell_grid_layout(-110, 110)));
  EXPECT_THROW( static_cast<void>(fo4::forms::exterior_cell_grid_layout(-111, 0)), fo4::forms::CellError);
  EXPECT_THROW( static_cast<void>(fo4::forms::exterior_cell_grid_layout(0, 111)), fo4::forms::CellError);
}
TEST(ExteriorCellGrid, PacksGroupLabelAsXHigh16YLow16) {
  EXPECT_EQ(fo4::forms::exterior_grid_group_label_u32(1, 2), 0x00010002u);
  EXPECT_EQ(fo4::forms::exterior_grid_group_label_u32(-1, -2), 0xFFFFFFFEu);
  EXPECT_EQ(fo4::forms::exterior_grid_group_label_u32(-2, 4), 0xFFFE0004u);
  const auto label = fo4::forms::exterior_grid_group_label(-2, 4);
  const std::array<std::byte, 4> expected{
      std::byte{0x04}, std::byte{0x00}, std::byte{0xFE}, std::byte{0xFF}};
  EXPECT_EQ(label, expected);
}
TEST(ExteriorCellGrid, RejectsGroupCoordinatesThatCannotFitTheHeader) {
  EXPECT_THROW( static_cast<void>(fo4::forms::exterior_grid_group_label_u32(32768, 0)), fo4::forms::CellError);
  EXPECT_THROW( static_cast<void>(fo4::forms::exterior_grid_group_label_u32(0, -32769)), fo4::forms::CellError);
}
}  // namespace sec_test_exterior_cell_grid
