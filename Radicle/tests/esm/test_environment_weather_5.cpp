#include "esm_test_helpers.hpp"
#include "fo4/schema/form_links.hpp"
#include "test_environment_base_records_fixture.hpp"
#include <ostream>

namespace sec_test_environment_base_records_p1 {
using namespace test_environment_base_records_shared;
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
      {0x2, &radicle_light_flag_info::can_be_carried}, {0x8, &radicle_light_flag_info::flicker}, {0x20, &radicle_light_flag_info::off_by_default},
      {0x80, &radicle_light_flag_info::pulse}, {0x400, &radicle_light_flag_info::shadow_spotlight}, {0x800, &radicle_light_flag_info::shadow_hemisphere},
      {0x1000, &radicle_light_flag_info::shadow_omnidirectional}, {0x4000, &radicle_light_flag_info::nonshadow_spotlight},
      {0x8000, &radicle_light_flag_info::non_specular}, {0x10000, &radicle_light_flag_info::attenuation_only},
      {0x20000, &radicle_light_flag_info::nonshadow_box}, {0x40000, &radicle_light_flag_info::ignore_roughness},
      {0x80000, &radicle_light_flag_info::no_rim_lighting}, {0x100000, &radicle_light_flag_info::ambient_only}, };
  for (const auto& [bit, field] : named) {
    radicle_light_flag_info info{};
    ASSERT_EQ(radicle_light_describe_flags(bit, &info), RADICLE_STATUS_OK) << bit;
    for (const auto& [other_bit, other_field] : named) { EXPECT_EQ(info.*other_field, other_bit == bit ? 1 : 0) << std::hex << bit << " vs " << other_bit; }
    const bool spot = bit == 0x400 || bit == 0x4000;
    const bool shadows = bit == 0x400 || bit == 0x800 || bit == 0x1000;
    EXPECT_EQ(info.is_spot, spot ? 1 : 0) << std::hex << bit;
    EXPECT_EQ(info.casts_shadows, shadows ? 1 : 0) << std::hex << bit;
    const auto cpp = fo4::env::describe_light_flags(bit);
    EXPECT_EQ(cpp.is_spot, spot);
    EXPECT_EQ(cpp.casts_shadows, shadows);
  }
  radicle_light_flag_info unnamed{};
  ASSERT_EQ(radicle_light_describe_flags(0x1 | 0x4 | 0x10 | 0x40 | 0x100 | 0x200 | 0x2000 | 0x200000u, &unnamed), RADICLE_STATUS_OK);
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
  ASSERT_EQ(radicle_record_get_magic_effects(env, record(0x890), &effects, &effect_count), RADICLE_STATUS_OK) << radicle_last_error();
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
        if (!weather.cloud_alphas.empty()) { EXPECT_EQ(weather.cloud_alphas.size(), 32u * weather.colors->times); }
        if (weather.cloud_color_layers != 0) { EXPECT_EQ(weather.cloud_colors.size(), weather.cloud_color_layers * weather.cloud_color_times * 4); }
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
      } else { continue; }
      ++decoded[signature];
    }
  }
  for (const char* signature : {"LIGH", "BNDS", "LAYR", "LGTM", "CLMT", "WTHR", "SCOL", "ALCH", "ENCH", "SPEL", "IMAD"}) {
    EXPECT_GT(decoded[signature], 0u) << signature;
    RecordProperty(signature, static_cast<int>(decoded[signature]));
  }
}
TEST(BaseRecordsSynthetic, DecodesAndEvaluatesImageSpaceModifierCurves) {
  const std::string hdr_mult_sig("\x00IAD", 4);
  const std::string cin_sat_mult_sig("\x11IAD", 4);
  Node legacy = rec("IMAD", 0x901, {
      {"EDID", text("StaticLegacyImad")}, {"DNAM", make_imad_dnam(244, 0, 0.0f, 0, 0.5f, 0.5f, 0, 0)}, {"TNAM", floats({0.0f, 0.8f, 0.2f, 0.1f, 0.5f})},
      {"NAM5", floats({0.0f, 99.0f})}, {"NAM6", floats({0.0f, 88.0f})}, });
  legacy.form_version = 113;
  const auto bytes = make_plugin(0x1, {}, {
      top("IMAD", {
          rec("IMAD", 0x900, {
              {"EDID", text("VaultWhiteoutImad")}, {"DNAM", make_imad_dnam(252, 1, 2.0f, 1, 0.25f, 0.75f, 1, 0x05)},
              {"TNAM", floats({0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 0.5f})},
              {"NAM3", floats({0.0f, 1.0f, 1.0f, 1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 2.0f, 1.0f, 1.0f, 1.0f, 0.0f})},
              {"BNAM", floats({0.0f, 0.0f, 1.0f, 4.0f})}, {"RNAM", floats({0.0f, 0.5f, 2.0f, 1.5f})}, {"WNAM", floats({0.5f, 0.8f})},
              {"NAM5", floats({0.0f, 0.2f, 1.0f, 0.6f})}, {"NAM6", floats({0.0f, 0.1f, 1.0f, 0.9f})}, {"NAM4", floats({0.0f, 0.25f})},
              {hdr_mult_sig, floats({0.0f, 1.0f, 2.0f, 3.0f})}, {"@IAD", floats({0.0f, 0.5f, 1.0f, 1.5f})},
              {cin_sat_mult_sig, floats({0.0f, 1.0f, 1.0f, 0.0f})}, {"RIAD", floats({0.0f, -0.25f, 1.0f, 0.25f})}, }), legacy,
          rec("IMAD", 0x902, {{"DNAM", make_imad_dnam(240, 1, 1.0f, 0, 0.0f, 0.0f, 0, 0)}}),
          rec("IMAD", 0x903, {{"TNAM", std::vector<std::byte>(12, std::byte{0})}}), rec("IMAD", 0x904, {{"BNAM", std::vector<std::byte>(4, std::byte{0})}}),
          rec("IMAD", 0x905, {{"BNAM", floats({0.0f, 1.0f})}, {"BNAM", floats({1.0f, 2.0f})}}), rec("IMAD", 0x906, {{"EDID", text("EmptyImad")}}), }),
      top("LAYR", {rec("LAYR", 0x910, {})}), });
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
  EXPECT_FLOAT_EQ(fo4::env::evaluate_imad_scalar(imad.curve(fo4::env::ImadScalarCurve::blur_radius), std::numeric_limits<float>::quiet_NaN(), 3.0f), 3.0f);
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
  ASSERT_EQ(radicle_imad_eval_color(c_imad->fade_keys, c_imad->fade_key_count, 0.5f, {0, 0, 0, 0}, &c_fade), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(c_fade.a, 0.5f);
  float c_blur = 0.0f;
  ASSERT_EQ(radicle_imad_eval_scalar(c_imad->scalar_curves[0].keys, c_imad->scalar_curves[0].key_count, 0.5f, 0.0f, &c_blur), RADICLE_STATUS_OK);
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
}  // namespace sec_test_environment_base_records_p1

namespace sec_test_weather_formlinks {
using fo4::test::esm::zeros; using fo4::test::esm::u32_bytes;
namespace {
struct WthrSub {
  std::string_view signature;
  std::vector<std::byte> data;
};
std::vector<std::byte> u16_pair(std::uint16_t first, std::uint16_t second) {
  fo4::test::ByteWriter out;
  out.u16(first);
  out.u16(second);
  return out.bytes;
}
std::vector<std::byte> float_bits(float value) {
  fo4::test::ByteWriter out;
  out.f32(value);
  return out.bytes;
}
std::uint32_t read_u32(const std::vector<std::byte>& data, std::size_t offset) {
  std::uint32_t value = 0;
  std::memcpy(&value, data.data() + offset, 4);
  return value;
}
void write_master(fo4::test::ByteWriter& out, std::string_view filename) {
  std::string mast{filename};
  mast.push_back('\0');
  fo4::test::write_subrecord(out, "MAST", mast);
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  fo4::test::write_subrecord(out, "DATA", data.bytes);
}
std::vector<std::byte> make_weather_plugin(const std::vector<WthrSub>& subs) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x801);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  write_master(out, "Fallout4.esm");
  write_master(out, "DropMe.esm");
  write_master(out, "KeepMe.esm");
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "WTHR", 0);
  const auto record = fo4::test::begin_record(out, "WTHR", 0, 0x03000800);
  for (const auto& sub : subs) { fo4::test::write_subrecord(out, sub.signature, sub.data); }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
std::vector<fo4::PluginKey> target_masters() {
  return {fo4::PluginKey::from_filename("Fallout4.esm"), fo4::PluginKey::from_filename("KeepMe.esm")};
}
const fo4::Subrecord* find_sub(const fo4::Record& record, std::string_view signature) {
  for (const auto& sub : record.subrecords) { if (sub.signature.to_string() == signature) return &sub; }
  return nullptr;
}
std::vector<fo4::FormLinkHit> hits_for(const fo4::Plugin& plugin, const fo4::FormKey& key, std::string_view subrecord) {
  std::vector<fo4::FormLinkHit> result;
  for (const auto& hit : fo4::collect_form_links(plugin)) {
    if (hit.record == key && hit.subrecord.to_string() == subrecord) { result.push_back(hit); }
  }
  return result;
}
const fo4::FormKey k_weather_key = fo4::FormKey::parse("000800:WeatherPatch.esp");
std::vector<WthrSub> mixed_subrecords() {
  fo4::test::ByteWriter imsp;
  for (std::uint32_t slot = 0; slot < 8; ++slot) { imsp.u32(0x02000900u + slot); }
  fo4::test::ByteWriter snam;
  snam.u32(0x02000820u);
  snam.u32(0x0000002Au);
  fo4::test::ByteWriter unam;
  unam.u32(0x02000840u);
  unam.f32(0.25f);
  unam.u32(0x02000850u);
  return {
      {"LNAM", u32_bytes(0x0000ABCDu)}, {"MNAM", u32_bytes(0x02000810u)}, {"GNAM", u32_bytes(0x02000860u)}, {"VNAM", float_bits(1.0f)},
      {"WNAM", float_bits(2.0f)}, {"NAM1", u32_bytes(0x12345678u)}, {"PNAM", u16_pair(0x0200u, 0x0812u)}, {"JNAM", u16_pair(0x0200u, 0x0813u)},
      {"SNAM", snam.bytes}, {"TNAM", u32_bytes(0x02000830u)}, {"IMSP", imsp.bytes}, {"UNAM", unam.bytes}, };
}
}
TEST(WeatherFormLinkRemap, ProvenSlotsRemapWhileQuarantinedCollisionsStayByteIdentical) {
  const auto subs = mixed_subrecords();
  auto plugin = fo4::read_plugin(make_weather_plugin(subs), "WeatherPatch.esp");
  plugin = fo4::remap_plugin_masters(std::move(plugin), target_masters());
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "WeatherPatch.esp");
  const auto* record = fo4::find_record(reread, k_weather_key);
  ASSERT_NE(record, nullptr);
  const auto* lnam = find_sub(*record, "LNAM");
  const auto* mnam = find_sub(*record, "MNAM");
  const auto* gnam = find_sub(*record, "GNAM");
  const auto* vnam = find_sub(*record, "VNAM");
  const auto* wnam = find_sub(*record, "WNAM");
  const auto* nam1 = find_sub(*record, "NAM1");
  const auto* pnam = find_sub(*record, "PNAM");
  const auto* jnam = find_sub(*record, "JNAM");
  const auto* snam = find_sub(*record, "SNAM");
  const auto* tnam = find_sub(*record, "TNAM");
  const auto* imsp = find_sub(*record, "IMSP");
  const auto* unam = find_sub(*record, "UNAM");
  ASSERT_NE(lnam, nullptr);
  ASSERT_NE(mnam, nullptr);
  ASSERT_NE(gnam, nullptr);
  ASSERT_NE(vnam, nullptr);
  ASSERT_NE(wnam, nullptr);
  ASSERT_NE(nam1, nullptr);
  ASSERT_NE(pnam, nullptr);
  ASSERT_NE(jnam, nullptr);
  ASSERT_NE(snam, nullptr);
  ASSERT_NE(tnam, nullptr);
  ASSERT_NE(imsp, nullptr);
  ASSERT_NE(unam, nullptr);
  ASSERT_EQ(mnam->data.size(), 4u);
  EXPECT_EQ(read_u32(mnam->data, 0), 0x01000810u);
  ASSERT_EQ(gnam->data.size(), 4u);
  EXPECT_EQ(read_u32(gnam->data, 0), 0x01000860u);
  ASSERT_EQ(tnam->data.size(), 4u);
  EXPECT_EQ(read_u32(tnam->data, 0), 0x01000830u);
  ASSERT_EQ(snam->data.size(), 8u);
  EXPECT_EQ(read_u32(snam->data, 0), 0x01000820u);
  EXPECT_EQ(read_u32(snam->data, 4), 0x0000002Au);
  ASSERT_EQ(imsp->data.size(), 32u);
  for (std::uint32_t slot = 0; slot < 8; ++slot) { EXPECT_EQ(read_u32(imsp->data, slot * 4u), 0x01000900u + slot); }
  ASSERT_EQ(unam->data.size(), 12u);
  EXPECT_EQ(read_u32(unam->data, 0), 0x01000840u);
  EXPECT_EQ(read_u32(unam->data, 4), read_u32(float_bits(0.25f), 0));
  EXPECT_EQ(read_u32(unam->data, 8), 0x01000850u);
  EXPECT_EQ(lnam->data, u32_bytes(0x0000ABCDu));
  EXPECT_EQ(vnam->data, float_bits(1.0f));
  EXPECT_EQ(wnam->data, float_bits(2.0f));
  EXPECT_EQ(nam1->data, u32_bytes(0x12345678u));
  EXPECT_EQ(pnam->data, u16_pair(0x0200u, 0x0812u));
  EXPECT_EQ(jnam->data, u16_pair(0x0200u, 0x0813u));
}
TEST(WeatherFormLinkRemap, QuarantinedSignaturesReportNoLinksAtProvenOffsetsOnly) {
  auto plugin = fo4::read_plugin(make_weather_plugin(mixed_subrecords()), "WeatherPatch.esp");
  for (const auto* signature : {"LNAM", "VNAM", "WNAM", "NAM1", "PNAM", "JNAM"}) {
    EXPECT_TRUE(hits_for(plugin, k_weather_key, signature).empty()) << signature;
  }
  const auto mnam = hits_for(plugin, k_weather_key, "MNAM");
  const auto gnam = hits_for(plugin, k_weather_key, "GNAM");
  const auto snam = hits_for(plugin, k_weather_key, "SNAM");
  const auto tnam = hits_for(plugin, k_weather_key, "TNAM");
  const auto imsp = hits_for(plugin, k_weather_key, "IMSP");
  const auto unam = hits_for(plugin, k_weather_key, "UNAM");
  ASSERT_EQ(mnam.size(), 1u);
  ASSERT_EQ(gnam.size(), 1u);
  ASSERT_EQ(snam.size(), 1u);
  ASSERT_EQ(tnam.size(), 1u);
  ASSERT_EQ(imsp.size(), 8u);
  ASSERT_EQ(unam.size(), 2u);
  EXPECT_EQ(mnam[0].offset, 0u);
  EXPECT_EQ(gnam[0].offset, 0u);
  EXPECT_EQ(snam[0].offset, 0u);
  EXPECT_EQ(tnam[0].offset, 0u);
  for (std::size_t slot = 0; slot < imsp.size(); ++slot) { EXPECT_EQ(imsp[slot].offset, slot * 4u); }
  EXPECT_EQ(unam[0].offset, 0u);
  EXPECT_EQ(unam[1].offset, 8u);
}
struct MalformedFormLinkCase {
  const char* name;
  std::string_view signature;
  std::vector<std::byte> data;
};
std::ostream& operator<<(std::ostream& out, const MalformedFormLinkCase& value) { return out << value.name; }
const std::array<MalformedFormLinkCase, 11> kMalformedFormLinkCases{{
    {"mnam-2-bytes", "MNAM", zeros(2)}, {"nnam-8-bytes", "NNAM", zeros(8)}, {"gnam-8-bytes", "GNAM", zeros(8)}, {"tnam-8-bytes", "TNAM", zeros(8)},
    {"snam-7-bytes", "SNAM", zeros(7)}, {"snam-12-bytes", "SNAM", zeros(12)}, {"unam-16-bytes", "UNAM", zeros(16)}, {"imsp-4-bytes", "IMSP", zeros(4)},
    {"imsp-12-bytes", "IMSP", zeros(12)}, {"wgdr-16-bytes", "WGDR", zeros(16)}, {"znam-4-bytes-not-a-wthr-link", "ZNAM", u32_bytes(0x02000812u)}, }};
class WthrMalformedFormLink : public testing::TestWithParam<MalformedFormLinkCase> {};
TEST_P(WthrMalformedFormLink, StrictRemapFailsClosedAndLeavesPluginUntouched) {
  const auto& param = GetParam();
  auto plugin = fo4::read_plugin( make_weather_plugin({{param.signature, param.data}}), "WeatherPatch.esp");
  EXPECT_TRUE(hits_for(plugin, k_weather_key, param.signature).empty());
  const auto before = fo4::write_plugin(plugin);
  EXPECT_THROW(fo4::remap_plugin_masters(plugin, target_masters()), fo4::FormIdError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
INSTANTIATE_TEST_SUITE_P(WeatherFormLinkRemap, WthrMalformedFormLink, testing::ValuesIn(kMalformedFormLinkCases));
TEST(WeatherFormLinkRemap, WellFormedPayloadsOfTheSameSignaturesDoNotThrow) {
  fo4::test::ByteWriter imsp;
  for (std::uint32_t slot = 0; slot < 4; ++slot) { imsp.u32(0x02000900u + slot); }
  fo4::test::ByteWriter snam;
  snam.u32(0x02000820u);
  snam.u32(0x0000002Au);
  fo4::test::ByteWriter wgdr;
  for (std::uint32_t slot = 0; slot < 8; ++slot) { wgdr.u32(0x02000A00u + slot); }
  fo4::test::ByteWriter unam;
  unam.u32(0x02000840u);
  unam.f32(0.25f);
  unam.u32(0x02000850u);
  const std::vector<WthrSub> subs{
      {"MNAM", u32_bytes(0x02000810u)}, {"NNAM", u32_bytes(0x02000811u)}, {"GNAM", u32_bytes(0x02000812u)}, {"TNAM", u32_bytes(0x02000830u)},
      {"SNAM", snam.bytes}, {"WGDR", wgdr.bytes}, {"IMSP", imsp.bytes}, {"UNAM", unam.bytes}, };
  auto plugin = fo4::read_plugin(make_weather_plugin(subs), "WeatherPatch.esp");
  ASSERT_NO_THROW(plugin = fo4::remap_plugin_masters(std::move(plugin), target_masters()));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "WeatherPatch.esp");
  const auto* record = fo4::find_record(reread, k_weather_key);
  ASSERT_NE(record, nullptr);
  const auto* nnam = find_sub(*record, "NNAM");
  const auto* snam_after = find_sub(*record, "SNAM");
  const auto* wgdr_after = find_sub(*record, "WGDR");
  const auto* unam_after = find_sub(*record, "UNAM");
  ASSERT_NE(nnam, nullptr);
  ASSERT_NE(snam_after, nullptr);
  ASSERT_NE(wgdr_after, nullptr);
  ASSERT_NE(unam_after, nullptr);
  EXPECT_EQ(read_u32(nnam->data, 0), 0x01000811u);
  EXPECT_EQ(read_u32(snam_after->data, 0), 0x01000820u);
  EXPECT_EQ(read_u32(snam_after->data, 4), 0x0000002Au);
  for (std::uint32_t slot = 0; slot < 8; ++slot) { EXPECT_EQ(read_u32(wgdr_after->data, slot * 4u), 0x01000A00u + slot); }
  ASSERT_EQ(unam_after->data.size(), 12u);
  EXPECT_EQ(read_u32(unam_after->data, 0), 0x01000840u);
  EXPECT_EQ(read_u32(unam_after->data, 8), 0x01000850u);
}
}  // namespace sec_test_weather_formlinks
