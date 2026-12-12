#include "fo4/c_api_env.h"
#include "fo4/c_api_records.h"
#include "fo4/environment/base_records.hpp"
#include "fo4/environment/placed.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/plugin/writer.hpp"
#include "plugin_bytes.hpp"
#include "real_data_build.hpp"
#include "real_data.hpp"
#include "official_masters.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

struct Sub {
  std::string signature;
  std::vector<std::byte> data;
};

struct Node {
  bool group{false};
  std::string signature;
  std::uint32_t form_id{0};
  std::uint16_t form_version{131};
  std::vector<Sub> subrecords;
  std::uint32_t label{0};
  std::int32_t group_type{0};
  std::vector<Node> children;
};

Node rec(std::string signature, std::uint32_t form_id, std::vector<Sub> subrecords = {}) {
  Node node;
  node.signature = std::move(signature);
  node.form_id = form_id;
  node.subrecords = std::move(subrecords);
  return node;
}

Node grp(std::uint32_t label, std::int32_t type, std::vector<Node> children) {
  Node node;
  node.group = true;
  node.label = label;
  node.group_type = type;
  node.children = std::move(children);
  return node;
}

Node top(std::string_view signature, std::vector<Node> children) {
  std::uint32_t label = 0;
  std::memcpy(&label, signature.data(), 4);
  return grp(label, 0, std::move(children));
}

std::vector<std::byte> words(std::initializer_list<std::uint32_t> values) {
  fo4::test::ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}

std::vector<std::byte> floats(std::initializer_list<float> values) {
  fo4::test::ByteWriter out;
  for (const auto value : values) out.f32(value);
  return out.bytes;
}

void write_node(fo4::test::ByteWriter& out, const Node& node) {
  if (node.group) {
    std::string label(4, '\0');
    std::memcpy(label.data(), &node.label, 4);
    const auto header = fo4::test::begin_group(out, label, node.group_type);
    for (const auto& child : node.children) write_node(out, child);
    fo4::test::end_group(out, header);
    return;
  }
  const auto header = fo4::test::begin_record(out, node.signature, 0, node.form_id, node.form_version);
  for (const auto& sub : node.subrecords) fo4::test::write_subrecord(out, sub.signature, sub.data);
  fo4::test::end_record(out, header);
}

std::vector<std::byte> make_plugin(std::uint32_t flags, const std::vector<std::string>& masters,
                                   const std::vector<Node>& groups) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto& master : masters) {
    std::vector<std::byte> name;
    for (const char ch : master) name.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    name.push_back(std::byte{0});
    fo4::test::write_subrecord(out, "MAST", name);
    fo4::test::write_subrecord(out, "DATA", words({0, 0}));
  }
  fo4::test::end_record(out, tes4);
  for (const auto& group : groups) write_node(out, group);
  return out.bytes;
}


std::vector<std::byte> text(std::string_view value) {
  std::vector<std::byte> out;
  for (const char ch : value) out.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  out.push_back(std::byte{0});
  return out;
}

std::vector<std::byte> light_data(std::size_t size) {
  fo4::test::ByteWriter out;
  out.i32(-1);
  out.u32(512);
  out.u32(0x00804020);
  out.u32(0x00000400 | 0x00000008);
  for (float v : {1.5f, 90.0f, 10.0f, 0.2f, 0.3f, 0.4f, 1.0f, 2.0f, 3.0f, 4.0f}) out.f32(v);
  out.u32(25);
  out.f32(0.5f);
  out.bytes.resize(size);
  return out.bytes;
}

std::vector<std::byte> spline_data(std::size_t size) {
  fo4::test::ByteWriter out;
  out.f32(2.0f);
  out.u16(6);
  out.u16(1);
  for (float v : {0.25f, 0.5f, 0.75f, 0.1f, 0.2f}) out.f32(v);
  out.bytes.resize(size);
  return out.bytes;
}

std::vector<std::byte> lgtm_data() {
  fo4::test::ByteWriter out;
  out.u32(0x00030201);
  out.u32(0x00060504);
  out.u32(0x00090807);
  for (float v : {100.0f, 5000.0f}) out.f32(v);
  out.i32(10);
  out.i32(20);
  for (float v : {1.0f, 9000.0f, 2.0f}) out.f32(v);
  for (int i = 0; i < 32; ++i) out.u8(0);
  out.u32(0x000C0B0A);
  for (float v : {0.9f, 100.0f, 200.0f}) out.f32(v);
  out.u32(0xFFFFFFFF);
  for (float v : {300.0f, 400.0f}) out.f32(v);
  out.u32(0x00332211);
  out.u32(0x00664455);
  for (float v : {2.0f, 3.0f, 4.0f, 5.0f, 6.0f}) out.f32(v);
  for (float v : {500.0f, 600.0f}) out.f32(v);
  return out.bytes;
}

std::vector<std::byte> weather_colors(std::size_t groups, std::size_t times) {
  std::vector<std::byte> out;
  for (std::size_t g = 0; g < groups; ++g) {
    for (std::size_t t = 0; t < times; ++t) {
      for (const auto value : {g, t, g + t, std::size_t{0}}) out.push_back(std::byte{static_cast<std::uint8_t>(value)});
    }
  }
  return out;
}

std::vector<std::byte> placement(float base) {
  fo4::test::ByteWriter out;
  for (int i = 0; i < 6; ++i) out.f32(base + static_cast<float>(i));
  out.f32(1.5f);
  return out.bytes;
}

std::vector<std::byte> efit(float magnitude, std::uint32_t area, std::uint32_t duration) {
  fo4::test::ByteWriter out;
  out.f32(magnitude);
  out.u32(area);
  out.u32(duration);
  return out.bytes;
}

std::vector<std::byte> concat(std::vector<std::byte> a, const std::vector<std::byte>& b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}

Node versioned(Node node, std::uint16_t version) {
  node.form_version = version;
  return node;
}

std::vector<std::byte> make_base() {
  return make_plugin(0x1, {},
                     {top("LIGH", {rec("LIGH", 0x800, {{"DATA", light_data(64)}, {"FNAM", floats({0.75f})},
                                                        {"NAM0", text("Gobo.dds")}, {"LNAM", words({0x850})}}),
                                   rec("LIGH", 0x801, {{"DATA", light_data(48)}}),
                                   rec("LIGH", 0x802, {{"DATA", light_data(40)}}),
                                   rec("LIGH", 0x803, {{"DATA", light_data(50)}}),
                                   rec("LIGH", 0x804, {{"DATA", light_data(68)}})}),
                      top("BNDS", {rec("BNDS", 0x810, {{"DNAM", spline_data(28)}, {"TNAM", words({0x851})}}),
                                   rec("BNDS", 0x811, {{"DNAM", spline_data(24)}}),
                                   rec("BNDS", 0x812, {{"DNAM", spline_data(10)}})}),
                      top("LAYR", {rec("LAYR", 0x820), rec("LAYR", 0x821, {{"PNAM", words({0x820})}})}),
                      top("LGTM", {rec("LGTM", 0x830, {{"DATA", lgtm_data()}, {"WGDR", words({0x852})}})}),
                      top("CLMT", {rec("CLMT", 0x840, {{"WLST", words({0x841, 60, 0, 0x842, 40, 0x853})},
                                                        {"FNAM", text("Sun.dds")},
                                                        {"GNAM", text("Glare.dds")}}),
                                   rec("CLMT", 0x843, {{"WLST", words({0x841, 60})}})}),
                      top("WTHR", {rec("WTHR", 0x841, {{"NAM0", weather_colors(19, 8)},
                                                        {"FNAM", floats({100, 9000, 50, 4000, 1, 1, 1, 1, 0, 10000,
                                                                         0, 10000, 1, 1, 0, 0, 0, 0})}}),
                                   versioned(rec("WTHR", 0x842, {{"NAM0", weather_colors(17, 4)},
                                                                 {"FNAM", floats({1, 2, 3, 4, 5, 6, 7, 8})}}),
                                             100),
                                   rec("WTHR", 0x844, {{"NAM0", weather_colors(8, 8)}})}),
                      top("SCOL", {rec("SCOL", 0x860, {{"EDID", text("Pile")},
                                                        {"ONAM", words({0x870})},
                                                        {"DATA", concat(placement(0), placement(10))},
                                                        {"ONAM", words({0})},
                                                        {"ONAM", words({0x871})},
                                                        {"DATA", placement(20)}}),
                                   rec("SCOL", 0x861, {{"DATA", placement(0)}})}),
                      top("ALCH", {rec("ALCH", 0x890, {{"EDID", text("Stimpak")}, {"ENIT", std::vector<std::byte>(20)},
                                                        {"EFID", words({0x850})}, {"EFIT", efit(50.0f, 3, 0)},
                                                        {"EFID", words({0x851})}, {"EFIT", efit(2.5f, 0, 60)},
                                                        {"CTDA", std::vector<std::byte>(32)}, {"CIS1", text("x")}}),
                                   rec("ALCH", 0x891, {{"EDID", text("Plain")}}),
                                   rec("ALCH", 0x893, {{"EFID", words({0x850})}, {"EFID", words({0x851})}, {"EFIT", efit(1.0f, 0, 0)}}),
                                   rec("ALCH", 0x894, {{"EFID", words({0x850})}, {"EFIT", std::vector<std::byte>(11)}}),
                                   rec("ALCH", 0x895, {{"EFID", words({0x850})}, {"EFIT", efit(1.0f, 0, 0)}, {"DATA", words({1})}}),
                                   rec("ALCH", 0x896, {{"EFID", words({0x850})}, {"EFIT", efit(1.0f, 0, 0)}, {"CIS1", text("x")}}),
                                   rec("ALCH", 0x897, {{"EFID", words({0x850})}, {"EFIT", efit(1.0f, 0, 0)},
                                                       {"CTDA", std::vector<std::byte>(32)}, {"EFIT", efit(2.0f, 0, 0)}}),
                                   rec("ALCH", 0x898, {{"EFID", std::vector<std::byte>(3)}, {"EFIT", efit(1.0f, 0, 0)}})}),
                      top("SPEL", {rec("SPEL", 0x892, {{"EFID", words({0x850})}, {"EFIT", efit(1.0f, 0, 0)},
                                                       {"CTDA", std::vector<std::byte>(32)}, {"CIS1", text("a")},
                                                       {"CIS2", text("b")}, {"CTDA", std::vector<std::byte>(32)},
                                                       {"EFID", words({0})}, {"EFIT", efit(0.0f, 0, 0)}})}),
                      top("ADDN", {rec("ADDN", 0x880, {{"DATA", words({283})},
                                                       {"LNAM", words({0x800})},
                                                       {"MODL", text("Lights\\FireAddOn.nif")},
                                                       {"DNAM", words({0x0002011B})}}),
                                   rec("ADDN", 0x881, {{"DATA", words({282})},
                                                       {"MODL", text("Lights\\Klaxon.nif")},
                                                       {"DNAM", words({0x00030000})}}),
                                   rec("ADDN", 0x882, {{"DATA", words({281})},
                                                       {"LNAM", words({0x801})},
                                                       {"DNAM", words({0x00040001})}}),
                                   rec("ADDN", 0x883, {{"DATA", words({280})},
                                                       {"LNAM", words({0x800})},
                                                       {"MODL", text("Lights\\LunchBox.nif")}}),
                                   rec("ADDN", 0x884, {{"DNAM", words({1, 2})}}),
                                   rec("ADDN", 0x885, {{"DATA", {std::byte{1}, std::byte{2}}}})})});
}

class BaseRecordsTest : public ::testing::Test {
protected:
  void SetUp() override {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    root_ = std::filesystem::temp_directory_path() / ("radicle_base_records_" + std::to_string(id));
    std::filesystem::create_directories(root_);
    path_ = root_ / "Base.esm";
    const auto data = make_base();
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
  return fo4::FormKey{fo4::PluginKey::from_filename("Base.esm"), fo4::LocalFormId{local}};
}

}  // namespace

TEST_F(BaseRecordsTest, DecodesLightsSplinesAndLayers) {
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  const auto light = fo4::env::decode_light(env, *env.winner(key(0x800)));
  ASSERT_TRUE(light.data.has_value());
  EXPECT_EQ(light.data->radius, 512u);
  EXPECT_EQ(light.data->color.red, 0x20);
  EXPECT_EQ(light.data->color.blue, 0x80);
  EXPECT_EQ(light.data->flags, 0x408u);
  const auto flags = light.data->flag_info();
  EXPECT_TRUE(flags.shadow_spotlight);
  EXPECT_TRUE(flags.flicker);
  EXPECT_TRUE(flags.is_spot);
  EXPECT_TRUE(flags.casts_shadows);
  EXPECT_FALSE(flags.pulse);
  EXPECT_FALSE(flags.nonshadow_spotlight);
  EXPECT_EQ(light.data->fov, 90.0f);
  EXPECT_EQ(light.data->weight, std::optional<float>{0.5f});
  EXPECT_EQ(light.fade, std::optional<float>{0.75f});
  EXPECT_EQ(light.gobo, std::optional<std::string_view>{"Gobo.dds"});
  EXPECT_EQ(light.lens, key(0x850));
  const auto short_light = fo4::env::decode_light(env, *env.winner(key(0x801)));
  EXPECT_EQ(short_light.data->scalar, 2.0f);
  EXPECT_FALSE(short_light.data->exponent.has_value());
  EXPECT_THROW(fo4::env::decode_light(env, *env.winner(key(0x802))), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_light(env, *env.winner(key(0x803))), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_light(env, *env.winner(key(0x804))), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_light(env, *env.winner(key(0x810))), fo4::env::WorldDecodeError);

  const auto spline = fo4::env::decode_bendable_spline(env, *env.winner(key(0x810)));
  EXPECT_EQ(spline.default_slices, std::optional<std::uint16_t>{6});
  EXPECT_EQ(spline.tiles_relative_to_length, std::optional<bool>{true});
  EXPECT_EQ(spline.default_color, (std::optional<std::array<float, 3>>{{0.25f, 0.5f, 0.75f}}));
  EXPECT_EQ(spline.wind_flexibility, std::optional<float>{0.2f});
  EXPECT_EQ(spline.texture, key(0x851));
  EXPECT_FALSE(fo4::env::decode_bendable_spline(env, *env.winner(key(0x811))).wind_flexibility.has_value());
  EXPECT_THROW(fo4::env::decode_bendable_spline(env, *env.winner(key(0x812))), fo4::env::WorldDecodeError);

  EXPECT_FALSE(fo4::env::decode_layer_parent(env, *env.winner(key(0x820))).has_value());
  EXPECT_EQ(fo4::env::decode_layer_parent(env, *env.winner(key(0x821))), key(0x820));
}

// Regression: ADDN decode must keep a missing LNAM or MODL absent instead of inventing a key or an empty path.
TEST_F(BaseRecordsTest, DecodesAddOnNodesAndDistinguishesMissingLinksFromMissingModels) {
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);

  const auto full = fo4::env::decode_add_on_node(env, *env.winner(key(0x880)));
  EXPECT_EQ(full.node_index, std::optional<std::uint32_t>{283});
  EXPECT_EQ(full.light, key(0x800));
  EXPECT_EQ(full.model, std::optional<std::string_view>{"Lights\\FireAddOn.nif"});
  EXPECT_EQ(full.master_particle_cap, std::optional<std::uint16_t>{283});
  EXPECT_EQ(full.flags, std::optional<std::uint16_t>{2});

  const auto without_light = fo4::env::decode_add_on_node(env, *env.winner(key(0x881)));
  EXPECT_FALSE(without_light.light.has_value());
  EXPECT_EQ(without_light.model, std::optional<std::string_view>{"Lights\\Klaxon.nif"});

  const auto without_model = fo4::env::decode_add_on_node(env, *env.winner(key(0x882)));
  EXPECT_EQ(without_model.light, key(0x801));
  EXPECT_FALSE(without_model.model.has_value());

  const auto without_dnam = fo4::env::decode_add_on_node(env, *env.winner(key(0x883)));
  EXPECT_FALSE(without_dnam.master_particle_cap.has_value());
  EXPECT_FALSE(without_dnam.flags.has_value());

  EXPECT_THROW(fo4::env::decode_add_on_node(env, *env.winner(key(0x884))), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_add_on_node(env, *env.winner(key(0x885))), fo4::env::WorldDecodeError);
}

TEST_F(BaseRecordsTest, DecodesSkyRecords) {
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  const auto lgtm = fo4::env::decode_lighting_template(env, *env.winner(key(0x830)));
  ASSERT_TRUE(lgtm.lighting.has_value());
  EXPECT_EQ(lgtm.lighting->ambient.green, 2);
  EXPECT_EQ(lgtm.lighting->fog_far, 5000.0f);
  EXPECT_EQ(lgtm.lighting->fog_far_color->red, 0x0A);
  EXPECT_EQ(lgtm.lighting->light_fade_end, std::optional<float>{200.0f});
  EXPECT_FALSE(lgtm.lighting->inherits.has_value());
  EXPECT_EQ(lgtm.lighting->near_height_mid, std::optional<float>{300.0f});
  EXPECT_EQ(lgtm.lighting->near_height_range, std::optional<float>{400.0f});
  ASSERT_TRUE(lgtm.lighting->fog_color_high_far.has_value());
  EXPECT_EQ(lgtm.lighting->fog_color_high_far->blue, 0x66);
  EXPECT_EQ(lgtm.lighting->high_density_scale, std::optional<float>{2.0f});
  EXPECT_EQ(lgtm.lighting->fog_high_far_scale, std::optional<float>{6.0f});
  EXPECT_EQ(lgtm.lighting->far_height_range, std::optional<float>{600.0f});
  EXPECT_EQ(lgtm.god_rays, key(0x852));

  const auto climate = fo4::env::decode_climate(env, *env.winner(key(0x840)));
  ASSERT_EQ(climate.weathers.size(), 2u);
  EXPECT_EQ(climate.weathers[0].weather, key(0x841));
  EXPECT_EQ(climate.weathers[0].chance, 60);
  EXPECT_TRUE(climate.weathers[0].global.owner().empty());
  EXPECT_EQ(climate.weathers[1].global, key(0x853));
  EXPECT_EQ(climate.sun_texture, std::optional<std::string_view>{"Sun.dds"});
  EXPECT_THROW(fo4::env::decode_climate(env, *env.winner(key(0x843))), fo4::env::WorldDecodeError);

  using fo4::env::WeatherColorGroup;
  const auto weather = fo4::env::decode_weather(env, *env.winner(key(0x841)));
  ASSERT_TRUE(weather.colors.has_value());
  EXPECT_EQ(weather.colors->times, 8u);
  EXPECT_EQ(weather.colors->groups, 19u);
  const auto horizon = weather.colors->color(WeatherColorGroup::horizon, fo4::env::k_weather_day);
  ASSERT_TRUE(horizon.has_value());
  EXPECT_EQ(horizon->red, 8);
  EXPECT_EQ(horizon->green, 1);
  EXPECT_EQ(weather.colors->color(WeatherColorGroup::fog_far, 1)->red, 12);
  EXPECT_FALSE(weather.colors->color(WeatherColorGroup::sky_upper, 8).has_value());
  ASSERT_EQ(weather.fog_distances.size(), 18u);
  EXPECT_EQ(weather.fog_distances[1], 9000.0f);

  const auto old = fo4::env::decode_weather(env, *env.winner(key(0x842)));
  EXPECT_EQ(old.colors->times, 4u);
  EXPECT_EQ(old.colors->groups, 17u);
  EXPECT_FALSE(old.colors->color(WeatherColorGroup::fog_near_high, 0).has_value());
  EXPECT_EQ(old.colors->color(WeatherColorGroup::sky_lower, 3)->blue, 10);
  EXPECT_THROW(fo4::env::decode_weather(env, *env.winner(key(0x844))), fo4::env::WorldDecodeError);
}

TEST_F(BaseRecordsTest, RejectsFogDistanceSizesOutsideTheFormSet) {
  const auto data = make_plugin(0x1, {}, {top("WTHR", {rec("WTHR", 0x850, {{"FNAM", floats({1, 2, 3, 4, 5})}})})});
  {
    std::ofstream stream(path_, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  }
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  EXPECT_THROW(fo4::env::decode_weather(env, *env.winner(key(0x850))), fo4::env::WorldDecodeError);
}

TEST_F(BaseRecordsTest, RejectsFogDistanceSizeThatDisagreesWithFormVersion) {
  const auto data = make_plugin(0x1, {}, {top("WTHR", {versioned(rec("WTHR", 0x851, {{"FNAM", floats({1, 2, 3, 4, 5, 6, 7, 8})}}), 120)})});
  {
    std::ofstream stream(path_, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  }
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  EXPECT_THROW(fo4::env::decode_weather(env, *env.winner(key(0x851))), fo4::env::WorldDecodeError);
}

// Regression: the effect list read must keep the per-effect CTDA flag and effect order and must refuse a malformed effect block.
TEST_F(BaseRecordsTest, DecodesMagicEffectListsAndRefusesMalformedBlocks) {
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  const auto read = [&](std::uint32_t local) { return fo4::env::decode_magic_effects(env, *env.winner(key(local))); };

  const auto stimpak = read(0x890);
  ASSERT_EQ(stimpak.size(), 2u);
  EXPECT_EQ(stimpak[0].effect, key(0x850));
  EXPECT_EQ(stimpak[0].magnitude, 50.0f);
  EXPECT_EQ(stimpak[0].area, 3u);
  EXPECT_EQ(stimpak[0].duration, 0u);
  EXPECT_FALSE(stimpak[0].conditional);
  EXPECT_EQ(stimpak[1].effect, key(0x851));
  EXPECT_EQ(stimpak[1].magnitude, 2.5f);
  EXPECT_EQ(stimpak[1].duration, 60u);
  EXPECT_TRUE(stimpak[1].conditional);

  EXPECT_TRUE(read(0x891).empty());

  const auto spell = read(0x892);
  ASSERT_EQ(spell.size(), 2u);
  EXPECT_TRUE(spell[0].conditional);
  EXPECT_TRUE(spell[1].effect.owner().empty());
  EXPECT_FALSE(spell[1].conditional);

  for (const std::uint32_t local : {0x893u, 0x894u, 0x895u, 0x896u, 0x897u, 0x898u}) {
    EXPECT_THROW(read(local), fo4::env::WorldDecodeError) << std::hex << local;
  }
  EXPECT_THROW(read(0x880), fo4::env::WorldDecodeError);
}

TEST_F(BaseRecordsTest, DecodesStaticCollectionsAndListsPluginRecords) {
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  const auto parts = fo4::env::decode_static_collection(env, *env.winner(key(0x860)));
  ASSERT_EQ(parts.size(), 3u);
  EXPECT_EQ(parts[0].static_record, key(0x870));
  ASSERT_EQ(parts[0].placements.size(), 2u);
  EXPECT_EQ(parts[0].placements[1].position, (std::array<float, 3>{10, 11, 12}));
  EXPECT_EQ(parts[0].placements[1].rotation, (std::array<float, 3>{13, 14, 15}));
  EXPECT_EQ(parts[0].placements[1].scale, 1.5f);
  EXPECT_TRUE(parts[1].static_record.owner().empty());
  EXPECT_TRUE(parts[1].placements.empty());
  EXPECT_EQ(parts[2].placements.size(), 1u);
  EXPECT_THROW(fo4::env::decode_static_collection(env, *env.winner(key(0x861))), fo4::env::WorldDecodeError);

  const auto records = env.plugin_records(0);
  ASSERT_EQ(records.size(), 33u);
  EXPECT_EQ(records.front()->record->form_key, key(0x800));
  EXPECT_EQ(records.back()->record->form_key, key(0x885));
  EXPECT_TRUE(env.plugin_records(1).empty());
}

TEST(LightFlagsTest, NamedBitsMatchTheXEditDataFlagPositions) {
  using Field = std::int32_t radicle_light_flag_info::*;
  const std::pair<std::uint32_t, Field> named[] = {
      {0x2, &radicle_light_flag_info::can_be_carried},
      {0x8, &radicle_light_flag_info::flicker},
      {0x20, &radicle_light_flag_info::off_by_default},
      {0x80, &radicle_light_flag_info::pulse},
      {0x400, &radicle_light_flag_info::shadow_spotlight},
      {0x800, &radicle_light_flag_info::shadow_hemisphere},
      {0x1000, &radicle_light_flag_info::shadow_omnidirectional},
      {0x4000, &radicle_light_flag_info::nonshadow_spotlight},
      {0x8000, &radicle_light_flag_info::non_specular},
      {0x10000, &radicle_light_flag_info::attenuation_only},
      {0x20000, &radicle_light_flag_info::nonshadow_box},
      {0x40000, &radicle_light_flag_info::ignore_roughness},
      {0x80000, &radicle_light_flag_info::no_rim_lighting},
      {0x100000, &radicle_light_flag_info::ambient_only},
  };
  for (const auto& [bit, field] : named) {
    radicle_light_flag_info info{};
    ASSERT_EQ(radicle_light_describe_flags(bit, &info), RADICLE_STATUS_OK) << bit;
    for (const auto& [other_bit, other_field] : named) {
      EXPECT_EQ(info.*other_field, other_bit == bit ? 1 : 0) << std::hex << bit << " vs " << other_bit;
    }
    const bool spot = bit == 0x400 || bit == 0x4000;
    const bool shadows = bit == 0x400 || bit == 0x800 || bit == 0x1000;
    EXPECT_EQ(info.is_spot, spot ? 1 : 0) << std::hex << bit;
    EXPECT_EQ(info.casts_shadows, shadows ? 1 : 0) << std::hex << bit;
    const auto cpp = fo4::env::describe_light_flags(bit);
    EXPECT_EQ(cpp.is_spot, spot);
    EXPECT_EQ(cpp.casts_shadows, shadows);
  }
  radicle_light_flag_info unnamed{};
  ASSERT_EQ(radicle_light_describe_flags(0x1 | 0x4 | 0x10 | 0x40 | 0x100 | 0x200 | 0x2000 | 0x200000u, &unnamed),
            RADICLE_STATUS_OK);
  for (const auto& [bit, field] : named) EXPECT_EQ(unnamed.*field, 0) << std::hex << bit;
  EXPECT_EQ(unnamed.is_spot, 0);
  EXPECT_EQ(unnamed.casts_shadows, 0);
  EXPECT_EQ(radicle_light_describe_flags(0x400, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(BaseRecordsTest, CApiDecodesBaseRecords) {
  const std::string path = path_.string();
  const char* raw[] = {path.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(raw, 1, &env), RADICLE_STATUS_OK);
  const auto record = [&](std::uint32_t local) {
    const radicle_record* out = nullptr;
    EXPECT_EQ(radicle_env_winner(env, {"Base.esm", local}, &out), RADICLE_STATUS_OK);
    return out;
  };

  const radicle_record** records = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_env_plugin_records(env, 0, &records, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 33u);
  radicle_free_record_array(records);
  EXPECT_EQ(radicle_env_plugin_records(env, 1, &records, &count), RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_light_info light{};
  ASSERT_EQ(radicle_light_get_info(env, record(0x800), &light), RADICLE_STATUS_OK);
  EXPECT_EQ(light.radius, 512u);
  EXPECT_EQ(light.has_weight, 1);
  EXPECT_STREQ(light.gobo, "Gobo.dds");
  radicle_light_flag_info light_flags{};
  ASSERT_EQ(radicle_light_describe_flags(light.flags, &light_flags), RADICLE_STATUS_OK);
  EXPECT_EQ(light_flags.shadow_spotlight, 1);
  EXPECT_EQ(light_flags.flicker, 1);
  EXPECT_EQ(light_flags.is_spot, 1);
  EXPECT_EQ(light_flags.casts_shadows, 1);
  EXPECT_EQ(light_flags.pulse, 0);
  EXPECT_EQ(radicle_light_get_info(env, record(0x802), &light), RADICLE_STATUS_PARSE_ERROR);

  radicle_add_on_node_info addon{};
  ASSERT_EQ(radicle_add_on_node_get_info(env, record(0x880), &addon), RADICLE_STATUS_OK);
  EXPECT_EQ(addon.has_node_index, 1);
  EXPECT_EQ(addon.node_index, 283u);
  EXPECT_STREQ(addon.light.plugin, "Base.esm");
  EXPECT_EQ(addon.light.local_id, 0x800u);
  EXPECT_STREQ(addon.model, "Lights\\FireAddOn.nif");
  EXPECT_EQ(addon.has_dnam, 1);
  EXPECT_EQ(addon.master_particle_cap, 283);
  EXPECT_EQ(addon.flags, 2);
  ASSERT_EQ(radicle_add_on_node_get_info(env, record(0x881), &addon), RADICLE_STATUS_OK);
  EXPECT_EQ(addon.light.plugin, nullptr);
  EXPECT_STREQ(addon.model, "Lights\\Klaxon.nif");
  EXPECT_EQ(addon.flags, 3);
  ASSERT_EQ(radicle_add_on_node_get_info(env, record(0x882), &addon), RADICLE_STATUS_OK);
  EXPECT_EQ(addon.light.local_id, 0x801u);
  EXPECT_EQ(addon.model, nullptr);
  ASSERT_EQ(radicle_add_on_node_get_info(env, record(0x883), &addon), RADICLE_STATUS_OK);
  EXPECT_EQ(addon.has_dnam, 0);
  EXPECT_EQ(radicle_add_on_node_get_info(env, record(0x884), &addon), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_add_on_node_get_info(env, record(0x885), &addon), RADICLE_STATUS_PARSE_ERROR);

  // Invariant: a non-ADDN record must fail as a parse error and leave the out struct untouched.
  const char kUntouchedModel[] = "Untouched.nif";
  radicle_add_on_node_info wrong{};
  wrong.has_node_index = 7;
  wrong.node_index = 0x1234u;
  wrong.light.plugin = "Untouched.esp";
  wrong.light.local_id = 0x55u;
  wrong.model = kUntouchedModel;
  wrong.has_dnam = 1;
  wrong.master_particle_cap = 11;
  wrong.flags = 12;
  EXPECT_EQ(radicle_add_on_node_get_info(env, record(0x800), &wrong), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(wrong.has_node_index, 7);
  EXPECT_EQ(wrong.node_index, 0x1234u);
  EXPECT_STREQ(wrong.light.plugin, "Untouched.esp");
  EXPECT_EQ(wrong.light.local_id, 0x55u);
  EXPECT_TRUE(wrong.model == kUntouchedModel);
  EXPECT_EQ(wrong.has_dnam, 1);
  EXPECT_EQ(wrong.master_particle_cap, 11);
  EXPECT_EQ(wrong.flags, 12);

  radicle_bendable_spline_info spline{};
  ASSERT_EQ(radicle_bendable_spline_get_info(env, record(0x810), &spline), RADICLE_STATUS_OK);
  EXPECT_EQ(spline.default_slices, 6);
  EXPECT_EQ(spline.default_color[2], 0.75f);

  radicle_form_key parent{};
  ASSERT_EQ(radicle_layer_get_parent(env, record(0x821), &parent), RADICLE_STATUS_OK);
  EXPECT_EQ(parent.local_id, 0x820u);

  radicle_lighting_template_info lgtm{};
  ASSERT_EQ(radicle_lighting_template_get_info(env, record(0x830), &lgtm), RADICLE_STATUS_OK);
  EXPECT_EQ(lgtm.has_lighting, 1);
  EXPECT_EQ(lgtm.lighting.fog_near, 100.0f);
  EXPECT_EQ(lgtm.lighting.has_inherits, 0);

  radicle_climate* climate = nullptr;
  ASSERT_EQ(radicle_climate_decode(env, record(0x840), &climate), RADICLE_STATUS_OK);
  ASSERT_EQ(climate->weather_count, 2u);
  EXPECT_EQ(climate->weathers[1].chance, 40);
  EXPECT_STREQ(climate->sun_glare_texture, "Glare.dds");
  radicle_climate_free(climate);

  radicle_weather_info* weather = nullptr;
  ASSERT_EQ(radicle_weather_decode(env, record(0x841), &weather), RADICLE_STATUS_OK);
  EXPECT_EQ(weather->color_groups, 19u);
  EXPECT_EQ(weather->colors[(8 * weather->color_times + 1) * 4], 8);
  EXPECT_EQ(weather->fog_distance_count, 18u);
  radicle_weather_free(weather);

  radicle_static_collection* collection = nullptr;
  ASSERT_EQ(radicle_static_collection_decode(env, record(0x860), &collection), RADICLE_STATUS_OK);
  ASSERT_EQ(collection->part_count, 3u);
  EXPECT_EQ(collection->parts[0].placement_count, 2u);
  EXPECT_EQ(collection->parts[0].placements[1].scale, 1.5f);
  EXPECT_EQ(collection->parts[1].static_record.plugin, nullptr);
  radicle_static_collection_free(collection);

  radicle_magic_effect* effects = nullptr;
  size_t effect_count = 99;
  ASSERT_EQ(radicle_record_get_magic_effects(env, record(0x890), &effects, &effect_count), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(effect_count, 2u);
  EXPECT_STREQ(effects[0].effect.plugin, "Base.esm");
  EXPECT_EQ(effects[0].effect.local_id, 0x850u);
  EXPECT_EQ(effects[0].magnitude, 50.0f);
  EXPECT_EQ(effects[0].area, 3u);
  EXPECT_EQ(effects[0].conditional, 0);
  EXPECT_EQ(effects[1].effect.local_id, 0x851u);
  EXPECT_EQ(effects[1].duration, 60u);
  EXPECT_EQ(effects[1].conditional, 1);
  radicle_free_magic_effects(effects);
  ASSERT_EQ(radicle_record_get_magic_effects(env, record(0x892), &effects, &effect_count), RADICLE_STATUS_OK);
  ASSERT_EQ(effect_count, 2u);
  EXPECT_EQ(effects[1].effect.plugin, nullptr);
  radicle_free_magic_effects(effects);
  ASSERT_EQ(radicle_record_get_magic_effects(env, record(0x891), &effects, &effect_count), RADICLE_STATUS_OK);
  EXPECT_EQ(effects, nullptr);
  EXPECT_EQ(effect_count, 0u);
  EXPECT_EQ(radicle_record_get_magic_effects(env, record(0x893), &effects, &effect_count), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(effects, nullptr);
  EXPECT_EQ(radicle_record_get_magic_effects(env, record(0x880), &effects, &effect_count), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_record_get_magic_effects(env, nullptr, &effects, &effect_count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_record_get_magic_effects(env, record(0x890), nullptr, &effect_count), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(env);
}

TEST(BaseRecordsRealData, DecodesEveryShippedBaseRecord) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  std::vector<std::filesystem::path> order;
  for (const char* name : fo4::test::kOfficialMasters) {
    const auto path = std::filesystem::path(dir) / name;
    if (std::filesystem::exists(path)) order.push_back(path);
  }
  if (order.empty()) GTEST_SKIP() << "no official masters in FO4_DATA_DIR";
  record_game_build(detect_game_build(dir));
  const auto env = fo4::env::Environment::load(order);
  std::map<std::string, std::size_t> decoded;
  for (std::size_t plugin = 0; plugin < env.plugins().size(); ++plugin) {
    for (const auto* ref : env.plugin_records(plugin)) {
      const auto signature = ref->record->header.signature.to_string();
      SCOPED_TRACE(signature + " " + ref->record->form_key.to_string());
      if (signature == "LIGH") {
        EXPECT_NO_THROW(fo4::env::decode_light(env, *ref));
      } else if (signature == "BNDS") {
        EXPECT_NO_THROW(fo4::env::decode_bendable_spline(env, *ref));
      } else if (signature == "LAYR") {
        EXPECT_NO_THROW(fo4::env::decode_layer_parent(env, *ref));
      } else if (signature == "LGTM") {
        EXPECT_TRUE(fo4::env::decode_lighting_template(env, *ref).lighting.has_value());
      } else if (signature == "CLMT") {
        EXPECT_NO_THROW(fo4::env::decode_climate(env, *ref));
      } else if (signature == "WTHR") {
        const auto weather = fo4::env::decode_weather(env, *ref);
        ASSERT_TRUE(weather.colors.has_value());
        EXPECT_GE(weather.colors->groups, 17u);
        EXPECT_GE(weather.fog_distances.size(), 8u);
        if (!weather.cloud_alphas.empty()) {
          EXPECT_EQ(weather.cloud_alphas.size(), 32u * weather.colors->times);
        }
        if (weather.cloud_color_layers != 0) {
          EXPECT_EQ(weather.cloud_colors.size(), weather.cloud_color_layers * weather.cloud_color_times * 4);
        }
        EXPECT_TRUE(weather.max_cloud_layers.has_value());
        EXPECT_TRUE(weather.visual_effect.has_value());
        EXPECT_EQ(weather.image_spaces.size(), weather.colors->times);
        EXPECT_TRUE(weather.god_rays.empty() || weather.god_rays.size() == 8u);
        EXPECT_TRUE(weather.nam4.empty() || weather.nam4.size() == 32u);
      } else if (signature == "SCOL") {
        EXPECT_NO_THROW(fo4::env::decode_static_collection(env, *ref));
      } else if (signature == "ALCH" || signature == "ENCH" || signature == "INGR" || signature == "SPEL") {
        EXPECT_NO_THROW(fo4::env::decode_magic_effects(env, *ref));
      } else if (signature == "IMAD") {
        EXPECT_NO_THROW(fo4::env::decode_image_space_modifier(env, *ref));
      } else {
        continue;
      }
      ++decoded[signature];
    }
  }
  for (const char* signature : {"LIGH", "BNDS", "LAYR", "LGTM", "CLMT", "WTHR", "SCOL", "ALCH", "ENCH", "SPEL", "IMAD"}) {
    EXPECT_GT(decoded[signature], 0u) << signature;
    RecordProperty(signature, static_cast<int>(decoded[signature]));
  }
}

namespace {

std::vector<std::byte> make_imad_dnam(std::size_t size, std::uint32_t animatable, float duration,
                                      std::uint32_t radial_use_target, float center_x, float center_y,
                                      std::uint8_t dof_use_target, std::uint8_t dof_flags) {
  std::vector<std::byte> out(size, std::byte{0});
  auto put_u32 = [&](std::size_t offset, std::uint32_t value) {
    std::memcpy(out.data() + offset, &value, 4);
  };
  auto put_f32 = [&](std::size_t offset, float value) {
    std::memcpy(out.data() + offset, &value, 4);
  };
  if (size >= 8) {
    put_u32(0, animatable);
    put_f32(4, duration);
  }
  if (size >= 226) {
    put_u32(200, radial_use_target);
    put_f32(204, center_x);
    put_f32(208, center_y);
    out[224] = std::byte{dof_use_target};
    out[225] = std::byte{dof_flags};
  }
  return out;
}

}

TEST(BaseRecordsSynthetic, DecodesAndEvaluatesImageSpaceModifierCurves) {
  const std::string hdr_mult_sig("\x00IAD", 4);
  const std::string cin_sat_mult_sig("\x11IAD", 4);
  Node legacy = rec("IMAD", 0x901, {
      {"EDID", text("StaticLegacyImad")},
      {"DNAM", make_imad_dnam(244, 0, 0.0f, 0, 0.5f, 0.5f, 0, 0)},
      {"TNAM", floats({0.0f, 0.8f, 0.2f, 0.1f, 0.5f})},
      {"NAM5", floats({0.0f, 99.0f})},
      {"NAM6", floats({0.0f, 88.0f})},
  });
  legacy.form_version = 113;

  const auto bytes = make_plugin(0x1, {}, {
      top("IMAD", {
          rec("IMAD", 0x900, {
              {"EDID", text("VaultWhiteoutImad")},
              {"DNAM", make_imad_dnam(252, 1, 2.0f, 1, 0.25f, 0.75f, 1, 0x05)},
              {"TNAM", floats({0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 0.5f})},
              {"NAM3", floats({0.0f, 1.0f, 1.0f, 1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 2.0f, 1.0f, 1.0f, 1.0f, 0.0f})},
              {"BNAM", floats({0.0f, 0.0f, 1.0f, 4.0f})},
              {"RNAM", floats({0.0f, 0.5f, 2.0f, 1.5f})},
              {"WNAM", floats({0.5f, 0.8f})},
              {"NAM5", floats({0.0f, 0.2f, 1.0f, 0.6f})},
              {"NAM6", floats({0.0f, 0.1f, 1.0f, 0.9f})},
              {"NAM4", floats({0.0f, 0.25f})},
              {hdr_mult_sig, floats({0.0f, 1.0f, 2.0f, 3.0f})},
              {"@IAD", floats({0.0f, 0.5f, 1.0f, 1.5f})},
              {cin_sat_mult_sig, floats({0.0f, 1.0f, 1.0f, 0.0f})},
              {"RIAD", floats({0.0f, -0.25f, 1.0f, 0.25f})},
          }),
          legacy,
          rec("IMAD", 0x902, {{"DNAM", make_imad_dnam(240, 1, 1.0f, 0, 0.0f, 0.0f, 0, 0)}}),
          rec("IMAD", 0x903, {{"TNAM", std::vector<std::byte>(12, std::byte{0})}}),
          rec("IMAD", 0x904, {{"BNAM", std::vector<std::byte>(4, std::byte{0})}}),
          rec("IMAD", 0x905, {{"BNAM", floats({0.0f, 1.0f})}, {"BNAM", floats({1.0f, 2.0f})}}),
          rec("IMAD", 0x906, {{"EDID", text("EmptyImad")}}),
      }),
      top("LAYR", {rec("LAYR", 0x910, {})}),
  });

  const auto path = std::filesystem::temp_directory_path() /
                    ("radicle_imad_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".esm");
  {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  const auto cleanup = [&] { std::error_code ec; std::filesystem::remove(path, ec); };
  struct Guard {
    const decltype(cleanup)& fn;
    ~Guard() { fn(); }
  } guard{cleanup};

  const std::vector<std::filesystem::path> load_order{path};
  const auto env = fo4::env::Environment::load(load_order);
  const auto key = [&](std::uint32_t id) {
    return fo4::FormKey{fo4::PluginKey::from_filename(path.filename().string()), fo4::LocalFormId{id}};
  };

  const auto imad = fo4::env::decode_image_space_modifier(env, *env.winner(key(0x900)));
  ASSERT_TRUE(imad.data.has_value());
  EXPECT_EQ(imad.data->animatable_flags, 1u);
  EXPECT_TRUE(imad.data->animatable());
  EXPECT_FLOAT_EQ(imad.data->duration, 2.0f);
  EXPECT_EQ(imad.data->radial_blur_use_target, 1u);
  EXPECT_FLOAT_EQ(imad.data->radial_blur_center[0], 0.25f);
  EXPECT_FLOAT_EQ(imad.data->radial_blur_center[1], 0.75f);
  EXPECT_EQ(imad.data->dof_use_target, 1u);
  EXPECT_EQ(imad.data->dof_flags, 0x05u);
  ASSERT_EQ(imad.tint_keys.size(), 2u);
  ASSERT_EQ(imad.fade_keys.size(), 3u);
  EXPECT_EQ(imad.curve(fo4::env::ImadScalarCurve::blur_radius).size(), 2u);
  EXPECT_EQ(imad.curve(fo4::env::ImadScalarCurve::dof_vignette_radius).size(), 2u);
  EXPECT_EQ(imad.curve(fo4::env::ImadScalarCurve::dof_vignette_strength).size(), 2u);
  EXPECT_EQ(imad.curve(fo4::env::ImadScalarCurve::hdr_eye_adapt_speed_mult).size(), 2u);
  EXPECT_EQ(imad.curve(fo4::env::ImadScalarCurve::hdr_eye_adapt_speed_add).size(), 2u);
  EXPECT_EQ(imad.curve(fo4::env::ImadScalarCurve::cinematic_saturation_mult).size(), 2u);
  EXPECT_EQ(imad.curve(fo4::env::ImadScalarCurve::cinematic_brightness_add).size(), 2u);

  const auto fade_mid = fo4::env::evaluate_imad_color(imad.fade_keys, 0.5f);
  EXPECT_FLOAT_EQ(fade_mid.r, 1.0f);
  EXPECT_FLOAT_EQ(fade_mid.g, 1.0f);
  EXPECT_FLOAT_EQ(fade_mid.b, 1.0f);
  EXPECT_FLOAT_EQ(fade_mid.a, 0.5f);
  const auto fade_peak = fo4::env::evaluate_imad_color(imad.fade_keys, 1.0f);
  EXPECT_FLOAT_EQ(fade_peak.a, 1.0f);
  const auto fade_after = fo4::env::evaluate_imad_color(imad.fade_keys, 5.0f);
  EXPECT_FLOAT_EQ(fade_after.a, 0.0f);

  const auto tint_mid = fo4::env::evaluate_imad_color(imad.tint_keys, 0.5f);
  EXPECT_FLOAT_EQ(tint_mid.r, 0.5f);
  EXPECT_FLOAT_EQ(tint_mid.g, 0.5f);
  EXPECT_FLOAT_EQ(tint_mid.b, 0.0f);
  EXPECT_FLOAT_EQ(tint_mid.a, 0.25f);

  EXPECT_FLOAT_EQ(fo4::env::evaluate_imad_scalar(imad.curve(fo4::env::ImadScalarCurve::blur_radius), 0.5f), 2.0f);
  EXPECT_FLOAT_EQ(fo4::env::evaluate_imad_scalar(imad.curve(fo4::env::ImadScalarCurve::blur_radius), -1.0f), 0.0f);
  EXPECT_FLOAT_EQ(fo4::env::evaluate_imad_scalar(imad.curve(fo4::env::ImadScalarCurve::blur_radius), 4.0f), 4.0f);
  EXPECT_FLOAT_EQ(fo4::env::evaluate_imad_scalar(imad.curve(fo4::env::ImadScalarCurve::hdr_eye_adapt_speed_mult), 1.0f), 2.0f);
  EXPECT_FLOAT_EQ(fo4::env::evaluate_imad_scalar(imad.curve(fo4::env::ImadScalarCurve::cinematic_brightness_add), 0.5f), 0.0f);
  EXPECT_FLOAT_EQ(fo4::env::evaluate_imad_scalar(imad.curve(fo4::env::ImadScalarCurve::double_vision_strength), 0.5f, 7.0f), 7.0f);
  EXPECT_FLOAT_EQ(fo4::env::evaluate_imad_scalar(imad.curve(fo4::env::ImadScalarCurve::blur_radius),
                                                 std::numeric_limits<float>::quiet_NaN(), 3.0f),
                  3.0f);

  const std::vector<fo4::env::ImadScalarKey> dup_time{{1.0f, 2.0f}, {1.0f, 5.0f}};
  EXPECT_FLOAT_EQ(fo4::env::evaluate_imad_scalar(dup_time, 1.0f), 2.0f);
  const std::vector<fo4::env::ImadScalarKey> step_time{{0.0f, 1.0f}, {1.0f, 2.0f}, {1.0f, 6.0f}, {2.0f, 8.0f}};
  EXPECT_FLOAT_EQ(fo4::env::evaluate_imad_scalar(step_time, 1.5f), 7.0f);

  const auto stat = fo4::env::decode_image_space_modifier(env, *env.winner(key(0x901)));
  ASSERT_TRUE(stat.data.has_value());
  EXPECT_FALSE(stat.data->animatable());
  EXPECT_EQ(stat.tint_keys.size(), 1u);
  EXPECT_TRUE(stat.curve(fo4::env::ImadScalarCurve::dof_vignette_radius).empty());
  EXPECT_TRUE(stat.curve(fo4::env::ImadScalarCurve::dof_vignette_strength).empty());

  const auto empty = fo4::env::decode_image_space_modifier(env, *env.winner(key(0x906)));
  EXPECT_FALSE(empty.data.has_value());
  EXPECT_TRUE(empty.tint_keys.empty());
  EXPECT_TRUE(empty.fade_keys.empty());

  EXPECT_THROW(fo4::env::decode_image_space_modifier(env, *env.winner(key(0x902))), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_image_space_modifier(env, *env.winner(key(0x903))), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_image_space_modifier(env, *env.winner(key(0x904))), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_image_space_modifier(env, *env.winner(key(0x905))), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_image_space_modifier(env, *env.winner(key(0x910))), fo4::env::WorldDecodeError);

  const std::string path_str = path.string();
  const char* paths[] = {path_str.c_str()};
  radicle_env* c_env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &c_env), RADICLE_STATUS_OK);
  const auto c_record = [&](std::uint32_t id) {
    const radicle_record* out = nullptr;
    const std::string filename = path.filename().string();
    EXPECT_EQ(radicle_env_winner(c_env, {filename.c_str(), id}, &out), RADICLE_STATUS_OK);
    return out;
  };

  radicle_image_space_modifier* c_imad = nullptr;
  ASSERT_EQ(radicle_image_space_modifier_decode(c_env, c_record(0x900), &c_imad), RADICLE_STATUS_OK);
  ASSERT_NE(c_imad, nullptr);
  EXPECT_EQ(c_imad->has_data, 1);
  EXPECT_EQ(c_imad->animatable, 1);
  EXPECT_FLOAT_EQ(c_imad->duration, 2.0f);
  EXPECT_EQ(c_imad->fade_key_count, 3u);
  EXPECT_EQ(c_imad->tint_key_count, 2u);
  EXPECT_EQ(c_imad->scalar_curve_count, 10u);

  radicle_imad_color_sample c_fade{};
  ASSERT_EQ(radicle_imad_eval_color(c_imad->fade_keys, c_imad->fade_key_count, 0.5f, {0, 0, 0, 0}, &c_fade),
            RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(c_fade.a, 0.5f);

  float c_blur = 0.0f;
  ASSERT_EQ(radicle_imad_eval_scalar(c_imad->scalar_curves[0].keys, c_imad->scalar_curves[0].key_count, 0.5f, 0.0f,
                                     &c_blur),
            RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(c_blur, 2.0f);
  radicle_image_space_modifier_free(c_imad);

  radicle_image_space_modifier* bad = nullptr;
  EXPECT_EQ(radicle_image_space_modifier_decode(c_env, c_record(0x902), &bad), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(bad, nullptr);
  EXPECT_EQ(radicle_image_space_modifier_decode(c_env, c_record(0x910), &bad), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_imad_eval_scalar(nullptr, 1, 0.0f, 0.0f, &c_blur), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_imad_eval_color(nullptr, 1, 0.0f, {0, 0, 0, 0}, &c_fade), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(c_env);
}
