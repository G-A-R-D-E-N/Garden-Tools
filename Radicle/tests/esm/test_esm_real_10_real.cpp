#include "esm_test_helpers.hpp"
#include "previs_test_includes.hpp"
#include "../../src/forms/cell/land_normals.hpp"
#include "fo4/c_api_dialogue.h"
#include "fo4/c_api_records.h"
#include "fo4/c_api_vmad.h"
#include "fo4/environment/base_records.hpp"
#include "fo4/environment/placed.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/environment/gameplay_systems.hpp"
#include "fo4/environment/terrain.hpp"
#include "fo4/forms/impact_records.hpp"
#include "fo4/forms/leveled_list.hpp"
#include "fo4/forms/ui_records.hpp"
#include "fo4/forms/weather.hpp"
#include "fo4/patch/list_merge.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "official_masters.hpp"
#include <cstdlib>
#include <exception>
#include <iomanip>
#include <iostream>

namespace sec_test_dialogue_results_real {
namespace {
class DialogueResultsReal : public testing::TestWithParam<const char*> {};
const fo4::env::RecordRef& master_record(const fo4::env::Environment& env, std::uint32_t id) {
  return *env.winner(fo4::FormKey{fo4::PluginKey::from_filename("Fallout4.esm"), fo4::LocalFormId{id}});
}
void pinned_scenes(const fo4::env::Environment& env) {
  const auto stages = [&](std::uint32_t id) { return fo4::env::decode_scene_targets(env, master_record(env, id)).quest_stages; };
  const auto begin_end = stages(0x17B58);
  ASSERT_TRUE(begin_end); EXPECT_EQ((*begin_end)[0], 102); EXPECT_EQ((*begin_end)[1], 91);
  const auto begin_only = stages(0x19E146);
  ASSERT_TRUE(begin_only); EXPECT_EQ((*begin_only)[0], 105); EXPECT_EQ((*begin_only)[1], -1);
  const auto end_only = stages(0x71407);
  ASSERT_TRUE(end_only); EXPECT_EQ((*end_only)[0], -1); EXPECT_EQ((*end_only)[1], 45);
  int timer_stage = -1;
  for (const auto& action : fo4::env::decode_scene_targets(env, master_record(env, 0x36FDF)).actions) {
    if (action.quest_stage) timer_stage = *action.quest_stage;
  }
  EXPECT_EQ(timer_stage, 20);
  const auto entries = [&](std::uint32_t id) {
    std::size_t total = 0;
    for (const auto& action : fo4::env::decode_scene_targets(env, master_record(env, id)).actions) total += action.start_entries.size();
    return total;
  };
  EXPECT_EQ(entries(0x23A00), 3u); EXPECT_EQ(entries(0x1B762), 4u); EXPECT_EQ(entries(0xDED2E), 6u);
  bool greeting = false;
  for (const auto& action : fo4::env::decode_scene_targets(env, master_record(env, 0x2F42F)).actions) {
    if (action.type == 4) { greeting = action.end_scene_greeting; EXPECT_TRUE(action.start_entries.empty()); }
  }
  EXPECT_TRUE(greeting);
}
void pinned_infos(const fo4::env::Environment& env) {
  using fo4::env::InfoFragmentKind;
  const auto result = [&](std::uint32_t id) { return fo4::env::decode_info_result(env, master_record(env, id)); };
  const auto begin = result(0x17D124);
  EXPECT_EQ(begin.fragment_state, fo4::env::InfoFragmentState::present); EXPECT_EQ(begin.fragment_flags, 1);
  ASSERT_EQ(begin.rows.size(), 1u); EXPECT_EQ(begin.rows[0].kind, InfoFragmentKind::on_begin);
  EXPECT_EQ(begin.rows[0].script, "Fragments:TopicInfos:TIF_DialogueDiamondCity_0017D124");
  EXPECT_EQ(begin.rows[0].function, "Fragment_Begin");
  ASSERT_EQ(begin.fragment_script.properties.size(), 1u); EXPECT_EQ(begin.fragment_script.properties[0].name, "Caps001");
  const auto end = result(0x23BAD);
  ASSERT_EQ(end.rows.size(), 1u); EXPECT_EQ(end.rows[0].kind, InfoFragmentKind::on_end);
  EXPECT_EQ(end.rows[0].function, "Fragment_End");
  const auto both = result(0x34CF6);
  ASSERT_EQ(both.rows.size(), 2u); EXPECT_EQ(both.rows[0].function, "Fragment_Begin"); EXPECT_EQ(both.rows[1].function, "Fragment_End");
  const auto both_stages = result(0x3A487).stages;
  ASSERT_TRUE(both_stages); EXPECT_EQ((*both_stages)[0], 57); EXPECT_EQ((*both_stages)[1], 62);
  const auto end_stage = result(0x1DAA2).stages;
  ASSERT_TRUE(end_stage); EXPECT_EQ((*end_stage)[0], 0xFFFF); EXPECT_EQ((*end_stage)[1], 35);
  const auto begin_stage = result(0xA4744).stages;
  ASSERT_TRUE(begin_stage); EXPECT_EQ((*begin_stage)[0], 8); EXPECT_EQ((*begin_stage)[1], 0xFFFF);
  EXPECT_EQ(result(0x673E3).start_scene_phase, "Barter");
}
TEST_P(DialogueResultsReal, EveryOfficialSceneTargetAndInfoResultDecodesCleanAndMatchesTheAbi) {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  if (!dir) { GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data"; }
  const auto path = std::filesystem::path{dir} / GetParam();
  if (!std::filesystem::exists(path)) { GTEST_SKIP() << "missing official master: " << path; }
  const auto build = detect_game_build(dir);
  record_game_build(build);
  const std::filesystem::path native_paths[] = {path};
  const auto env = fo4::env::Environment::load(native_paths);
  const auto filename = path.string();
  const char* paths[] = {filename.c_str()};
  radicle_env* abi = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &abi), RADICLE_STATUS_OK);
  const radicle_record** records = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_env_plugin_records(abi, 0, &records, &count), RADICLE_STATUS_OK);
  const auto refs = env.plugin_records(0);
  ASSERT_EQ(count, refs.size());
  std::map<std::string, int> totals;
  std::map<std::uint16_t, int> action_types;
  std::size_t start_entries = 0;
  int greetings = 0, failures = 0;
  for (std::size_t i = 0; i < count; ++i) {
    const auto type = refs[i]->record->header.signature.to_string();
    if (type != "SCEN" && type != "INFO") continue;
    ++totals[type];
    const int before = testing::UnitTest::GetInstance()->current_test_info()->result()->total_part_count();
    try {
      if (type == "SCEN") {
        const auto native = fo4::env::decode_scene_targets(env, *refs[i]);
        const auto scene = fo4::env::decode_scene(env, *refs[i]);
        ASSERT_EQ(native.actions.size(), scene.actions.size());
        const radicle_scene_targets* view = nullptr;
        ASSERT_EQ(radicle_scene_targets_decode(abi, records[i], &view), RADICLE_STATUS_OK);
        ASSERT_EQ(view->action_count, native.actions.size());
        EXPECT_EQ(view->has_quest_stages, native.quest_stages ? 1 : 0);
        if (native.quest_stages) {
          EXPECT_EQ(view->quest_begin_stage, (*native.quest_stages)[0]);
          EXPECT_EQ(view->quest_end_stage, (*native.quest_stages)[1]);
        }
        for (std::size_t a = 0; a < native.actions.size(); ++a) {
          const auto& action = native.actions[a];
          EXPECT_EQ(action.type, scene.actions[a].type);
          EXPECT_FALSE(action.malformed);
          EXPECT_EQ(view->actions[a].type, action.type);
          EXPECT_EQ(view->actions[a].malformed, action.malformed ? 1 : 0);
          EXPECT_EQ(view->actions[a].link_count, action.links.size());
          EXPECT_EQ(view->actions[a].package_count, action.packages.size());
          EXPECT_EQ(view->actions[a].head_tracking_count, action.head_tracking.size());
          EXPECT_EQ(view->actions[a].start_entry_count, action.start_entries.size());
          ++action_types[action.type];
          start_entries += action.start_entries.size();
          if (action.end_scene_greeting) ++greetings;
        }
        radicle_scene_targets_free(view);
      } else {
        const auto native = fo4::env::decode_info_result(env, *refs[i]);
        EXPECT_NE(native.fragment_state, fo4::env::InfoFragmentState::unreadable) << native.fragment_failure;
        ++totals["INFO_state_" + std::to_string(static_cast<int>(native.fragment_state))];
        if (native.fragment_state == fo4::env::InfoFragmentState::present) ++totals["INFO_flags_" + std::to_string(native.fragment_flags)];
        if (native.stages && (*native.stages)[0] == 0xFFFF && (*native.stages)[1] != 0xFFFF) ++totals["INFO_end_only"];
        if (native.stages && (*native.stages)[1] == 0xFFFF && (*native.stages)[0] != 0xFFFF) ++totals["INFO_begin_only"];
        if (native.stages && (*native.stages)[0] != 0xFFFF && (*native.stages)[1] != 0xFFFF) ++totals["INFO_both_stages"];
        const radicle_info_result* view = nullptr;
        ASSERT_EQ(radicle_info_result_decode(abi, records[i], &view), RADICLE_STATUS_OK);
        EXPECT_EQ(view->fragment_state, static_cast<radicle_info_fragment_state>(native.fragment_state));
        EXPECT_EQ(view->row_count, native.rows.size());
        EXPECT_EQ(view->has_stages, native.stages ? 1 : 0);
        radicle_info_result_free(view);
        radicle_vmad_scripts* scripts = nullptr;
        const auto status = radicle_info_fragment_script(abi, records[i], &scripts);
        EXPECT_EQ(status, native.fragment_state == fo4::env::InfoFragmentState::present ? RADICLE_STATUS_OK : RADICLE_STATUS_NOT_FOUND);
        if (status == RADICLE_STATUS_OK) radicle_vmad_scripts_destroy(scripts);
      }
    } catch (const std::exception& error) { ADD_FAILURE() << "decode threw: " << error.what(); }
    if (testing::UnitTest::GetInstance()->current_test_info()->result()->total_part_count() != before) ++failures;
  }
  radicle_free_record_array(records);
  radicle_env_destroy(abi);
  EXPECT_EQ(failures, 0);
  for (const auto& [name, total] : totals) { RecordProperty(name, total); }
  for (const auto& [type, total] : action_types) { RecordProperty("SCEN_action_type_" + std::to_string(type), total); }
  if (std::strcmp(GetParam(), "Fallout4.esm") == 0 && exact_counts_known(build)) {
    EXPECT_EQ(totals["SCEN"], 3568);
    EXPECT_EQ(action_types[0], 10288); EXPECT_EQ(action_types[1], 2391); EXPECT_EQ(action_types[2], 854);
    EXPECT_EQ(action_types[3], 2422); EXPECT_EQ(action_types[4], 687); EXPECT_EQ(action_types[5], 437);
    EXPECT_EQ(action_types[6], 1748);
    EXPECT_EQ(start_entries, 727u); EXPECT_EQ(greetings, 24);
    EXPECT_EQ(totals["INFO_state_0"], 73543); EXPECT_EQ(totals["INFO_state_1"], 2748); EXPECT_EQ(totals["INFO_state_3"], 1796);
    EXPECT_EQ(totals["INFO_flags_1"], 861); EXPECT_EQ(totals["INFO_flags_2"], 848); EXPECT_EQ(totals["INFO_flags_3"], 87);
    EXPECT_EQ(totals["INFO_end_only"], 3385); EXPECT_EQ(totals["INFO_begin_only"], 679); EXPECT_EQ(totals["INFO_both_stages"], 48);
    pinned_scenes(env);
    pinned_infos(env);
  }
  std::cout << GetParam() << " SCEN=" << totals["SCEN"] << " INFO=" << totals["INFO"] << " failures=" << failures << '\n';
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, DialogueResultsReal, testing::ValuesIn(fo4::test::kOfficialMasters));
}
}  // namespace sec_test_dialogue_results_real

namespace sec_test_furniture_package_enums_real {
namespace {
using fo4::env::PackageLocationType;
using fo4::env::PackageTargetType;
static_assert(static_cast<int>(PackageLocationType::near_reference) == 0);
static_assert(static_cast<int>(PackageLocationType::near_package_start) == 2);
static_assert(static_cast<int>(PackageLocationType::near_editor_location) == 3);
static_assert(static_cast<int>(PackageLocationType::near_self) == 12);
static_assert(static_cast<int>(PackageLocationType::alias_collection_item) == 14);
static_assert(static_cast<int>(PackageTargetType::specific_reference) == 0);
static_assert(static_cast<int>(PackageTargetType::alias_collection_item) == 8);
constexpr std::uint32_t k_sleep_marker_flag = 0x80000000u;
constexpr std::uint32_t k_power_armor_record_flag = 0x02000000u;
fo4::FormKey master_key(std::uint32_t id) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Fallout4.esm"), fo4::LocalFormId{id}};
}
std::optional<std::filesystem::path> master_path() {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) return std::nullopt;
  record_game_build(detect_game_build(dir));
  auto path = std::filesystem::path(dir) / "Fallout4.esm";
  if (!std::filesystem::exists(path)) return std::nullopt;
  return path;
}
const fo4::env::RecordRef& ref_of(const fo4::env::Environment& env, std::uint32_t id) {
  const auto* found = env.winner(master_key(id));
  if (found == nullptr) throw std::runtime_error("anchor record missing from the load order");
  return *found;
}
}  // namespace
TEST(FurnitureEnumsReal, VanillaFurnitureCarriesTheSleepMarkerFlagAndTheAnimTypesTheEngineNames) {
  const auto path = master_path();
  if (!path) GTEST_SKIP() << "set FO4_DATA_DIR for read-only official coverage";
  const std::filesystem::path paths[] = {*path};
  const auto env = fo4::env::Environment::load(paths);
  const auto decode = [&](std::uint32_t id) {
    return fo4::forms::decode_furniture_info(env.plugin(0), *ref_of(env, id).record);
  };
  const auto sit = decode(0x4CD2);
  EXPECT_EQ(sit.marker_flags, 0x40000001u);
  for (const auto& entry : sit.entry_points) {
    EXPECT_EQ(static_cast<std::uint32_t>(entry.anim_type), 1u);
    EXPECT_EQ(static_cast<std::uint32_t>(entry.entry_points), 0x0Du);
  }
  const auto bed = decode(0x20C40);
  ASSERT_TRUE(bed.marker_flags.has_value());
  EXPECT_EQ(*bed.marker_flags, 0x88000001u);
  EXPECT_NE(*bed.marker_flags & k_sleep_marker_flag, 0u);
  EXPECT_EQ(*sit.marker_flags & k_sleep_marker_flag, 0u);
  const auto& frame = ref_of(env, 0x34309);
  EXPECT_NE(frame.record->header.flags.value() & k_power_armor_record_flag, 0u);
  EXPECT_EQ(decode(0x34309).bench_type, 8);
  EXPECT_EQ(ref_of(env, 0x4CD2).record->header.flags.value() & k_power_armor_record_flag, 0u);
  std::set<std::uint16_t> anim_types;
  int sleepers = 0, frames = 0;
  for (const auto* ref : env.winners_of(fo4::Signature::from_string("FURN"))) {
    const auto info = fo4::forms::decode_furniture_info(env.plugin(ref->plugin), *ref->record);
    for (const auto& entry : info.entry_points) {
      anim_types.insert(entry.anim_type);
      EXPECT_EQ(static_cast<std::uint32_t>(entry.entry_points) & ~0x1Fu, 0u);
    }
    if (info.marker_flags && (*info.marker_flags & k_sleep_marker_flag) != 0) ++sleepers;
    if ((ref->record->header.flags.value() & k_power_armor_record_flag) != 0) ++frames;
  }
  EXPECT_TRUE(anim_types.count(1) == 1);
  for (const auto type : anim_types) EXPECT_TRUE(type == 0 || type == 1 || type == 2 || type == 4) << type;
  EXPECT_GT(sleepers, 0);
  EXPECT_GT(frames, 0);
}
TEST(PackageEnumsReal, VanillaPackagesUseOnlyTheDefinedLocationAndTargetTypes) {
  const auto path = master_path();
  if (!path) GTEST_SKIP() << "set FO4_DATA_DIR for read-only official coverage";
  const std::filesystem::path paths[] = {*path};
  const auto env = fo4::env::Environment::load(paths);
  const auto package_of = [&](std::uint32_t id) { return fo4::env::decode_package(env, ref_of(env, id)); };
  const auto has_location = [&](std::uint32_t id, PackageLocationType type) {
    for (const auto& location : package_of(id).locations) if (location.type == static_cast<std::int32_t>(type)) return true;
    return false;
  };
  const auto has_target = [&](std::uint32_t id, PackageTargetType type) {
    for (const auto& target : package_of(id).targets) if (target.type == static_cast<std::int32_t>(type)) return true;
    return false;
  };
  EXPECT_TRUE(has_location(0x2CBC, PackageLocationType::near_reference));
  EXPECT_TRUE(has_location(0x2CC8, PackageLocationType::in_cell));
  EXPECT_TRUE(has_location(0x2A838, PackageLocationType::near_package_start));
  EXPECT_TRUE(has_location(0x2CB1, PackageLocationType::near_editor_location));
  EXPECT_TRUE(has_location(0x2CB5, PackageLocationType::editor_location_cell));
  EXPECT_TRUE(has_target(0x2CB6, PackageTargetType::specific_reference));
  EXPECT_TRUE(has_target(0x20C3F, PackageTargetType::object_id));
  EXPECT_TRUE(has_target(0x2CE0, PackageTargetType::linked_reference));
  std::set<std::int32_t> locations, targets;
  for (const auto* ref : env.winners_of(fo4::Signature::from_string("PACK"))) {
    const auto package = fo4::env::decode_package(env, *ref);
    for (const auto& location : package.locations) locations.insert(location.type);
    for (const auto& target : package.targets) targets.insert(target.type);
  }
  for (const auto type : locations) {
    EXPECT_GE(type, 0);
    EXPECT_LE(type, static_cast<std::int32_t>(PackageLocationType::alias_collection_item));
  }
  for (const auto type : targets) {
    EXPECT_GE(type, 0);
    EXPECT_LE(type, static_cast<std::int32_t>(PackageTargetType::alias_collection_item));
  }
  for (const auto expected : {PackageLocationType::near_reference, PackageLocationType::in_cell,
                              PackageLocationType::near_package_start, PackageLocationType::near_editor_location,
                              PackageLocationType::near_linked_reference, PackageLocationType::quest_alias_8,
                              PackageLocationType::location_handle_9, PackageLocationType::named_special_reference,
                              PackageLocationType::data_input_id_match, PackageLocationType::near_self,
                              PackageLocationType::editor_location_cell, PackageLocationType::alias_collection_item})
    EXPECT_EQ(locations.count(static_cast<std::int32_t>(expected)), 1u) << static_cast<int>(expected);
  EXPECT_EQ(targets.size(), 9u);
}
}  // namespace sec_test_furniture_package_enums_real

namespace sec_test_sky_real {
namespace {
class SkyRealData : public testing::TestWithParam<const char*> {};
struct SkyCounts {
  std::size_t weathers;
  std::size_t climates;
};
const std::map<std::string, SkyCounts> kOfficialSkyCounts = {
    {"Fallout4.esm", {71, 7}}, {"DLCRobot.esm", {0, 0}}, {"DLCworkshop01.esm", {0, 0}}, {"DLCCoast.esm", {16, 3}}, {"DLCworkshop02.esm", {3, 0}},
    {"DLCworkshop03.esm", {0, 0}}, {"DLCNukaWorld.esm", {17, 1}}, };
TEST_P(SkyRealData, DecodesSkyAndEditsOfficialClimateSamplesWithoutLosingData) {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  const auto path = std::filesystem::path{dir} / GetParam();
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "missing official master: " << path;
  const auto build = detect_game_build(dir);
  record_game_build(build);
  const std::filesystem::path paths[] = {path};
  const auto env = fo4::env::Environment::load(paths);
  std::size_t climates = 0;
  std::size_t weathers = 0;
  std::map<std::size_t, int> sizes;
  for (const auto* ref : env.plugin_records(0)) {
    const auto signature = ref->record->header.signature;
    SCOPED_TRACE(ref->record->form_key.to_string());
    if (signature == fo4::Signature::from_string("CLMT")) {
      const auto climate = fo4::env::decode_climate(env, *ref);
      ASSERT_TRUE(climate.timing.has_value());
      auto sample = fo4::make_empty_plugin(env.plugin(0).key.filename());
      sample.header = env.plugin(0).header;
      sample.tes4 = env.plugin(0).tes4;
      sample.original_data = env.plugin(0).original_data;
      fo4::Group group;
      group.header.label = {std::byte{'C'}, std::byte{'L'}, std::byte{'M'}, std::byte{'T'}};
      group.children.emplace_back(*ref->record);
      sample.groups.push_back(std::move(group));
      sample = fo4::read_plugin(fo4::write_plugin(sample), path);
      const auto before = fo4::write_plugin(sample);
      ASSERT_TRUE(fo4::env::set_climate_timing(sample, ref->record->form_key, *climate.timing));
      EXPECT_EQ(fo4::write_plugin(sample), before);
      auto requested = *climate.timing;
      requested.sunrise_begin ^= 1;
      requested.sunrise_end ^= 1;
      requested.sunset_begin ^= 1;
      requested.sunset_end ^= 1;
      requested.volatility ^= 1;
      requested.moons_phase_length ^= 1;
      ASSERT_TRUE(fo4::env::set_climate_timing(sample, ref->record->form_key, requested));
      const auto reread = fo4::read_plugin(fo4::write_plugin(sample), path);
      const auto* record = fo4::find_record(reread, ref->record->form_key);
      ASSERT_NE(record, nullptr);
      const auto actual = fo4::env::decode_climate(env, fo4::env::RecordRef{0, record});
      ASSERT_TRUE(actual.timing);
      EXPECT_EQ(actual.timing->sunrise_begin, requested.sunrise_begin);
      EXPECT_EQ(actual.timing->sunrise_end, requested.sunrise_end);
      EXPECT_EQ(actual.timing->sunset_begin, requested.sunset_begin);
      EXPECT_EQ(actual.timing->sunset_end, requested.sunset_end);
      EXPECT_EQ(actual.timing->volatility, requested.volatility);
      EXPECT_EQ(actual.timing->moons_phase_length, requested.moons_phase_length);
      ASSERT_EQ(record->subrecords.size(), ref->record->subrecords.size());
      for (std::size_t i = 0; i < record->subrecords.size(); ++i) {
        const auto& original = ref->record->subrecords[i];
        const auto& stored = record->subrecords[i];
        EXPECT_EQ(stored.signature, original.signature);
        EXPECT_EQ(stored.extended_size, original.extended_size);
        if (original.signature != fo4::Signature::from_string("TNAM")) { EXPECT_EQ(stored.data, original.data); }
      }
      ++climates;
    } else if (signature == fo4::Signature::from_string("WTHR")) {
      const auto weather = fo4::env::decode_weather(env, *ref);
      EXPECT_TRUE(weather.parameters.has_value());
      const auto model = fo4::forms::decode_weather(env.plugin(0), ref->record->form_key);
      EXPECT_EQ(model.cloud_color_layer_count, ref->record->header.form_version < 35 ? 4u : 32u);
      for (const auto& sub : ref->record->subrecords) {
        if (sub.signature == fo4::Signature::from_string("DATA")) ++sizes[sub.data.size()];
        if (sub.signature == fo4::Signature::from_string("RNAM") || sub.signature == fo4::Signature::from_string("QNAM")) {
          ASSERT_EQ(sub.data.size(), fo4::forms::k_weather_cloud_layer_slots);
          const auto& speeds = sub.signature == fo4::Signature::from_string("RNAM") ? model.cloud_speed_y : model.cloud_speed_x;
          for (std::size_t i = 0; i < speeds.size(); ++i) { EXPECT_EQ(speeds[i], static_cast<std::uint8_t>(sub.data[i])) << i; }
        }
      }
      ++weathers;
    }
  }
  const auto& expected = kOfficialSkyCounts.at(GetParam());
  if (exact_counts_known(build)) {
    EXPECT_EQ(weathers, expected.weathers);
    EXPECT_EQ(climates, expected.climates);
  }
  RecordProperty("CLMT", static_cast<int>(climates));
  RecordProperty("WTHR", static_cast<int>(weathers));
  for (const auto& [size, count] : sizes) RecordProperty("DATA_" + std::to_string(size), count);
  const auto& plugin = env.plugin(0);
  const auto bytes = fo4::write_plugin(plugin);
  const auto original = fo4::plugin_original_bytes(plugin);
  ASSERT_EQ(bytes.size(), original.size());
  EXPECT_EQ(std::memcmp(bytes.data(), original.data(), bytes.size()), 0);
}
INSTANTIATE_TEST_SUITE_P( OfficialMasters, SkyRealData, testing::ValuesIn(fo4::test::kOfficialMasters));
}
}  // namespace sec_test_sky_real

namespace sec_test_actor_value_perk_real {
namespace {
class ActorValuePerkReal : public testing::TestWithParam<const char*> {};
TEST_P(ActorValuePerkReal, NativeAndCAbiPayloadsAgreeAndReparseIdempotently) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (directory == nullptr) { GTEST_SKIP() << "set FO4_DATA_DIR to run the official-master payload checks"; }
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path{directory} / GetParam();
  ASSERT_TRUE(std::filesystem::is_regular_file(path)) << path;
  const auto native = fo4::read_plugin_file(path);
  std::map<fo4::FormKey, const fo4::Record*> expected;
  fo4::visit_records(native, [&](const fo4::Record& record) {
    const auto signature = record.header.signature.to_string();
    if (signature == "AVIF" || signature == "PERK") { ASSERT_TRUE(expected.emplace(record.form_key, &record).second); }
  });
  ASSERT_FALSE(HasFatalFailure());
  radicle_env* raw_env = nullptr;
  const auto filename = path.string();
  const char* paths[] = {filename.c_str()};
  ASSERT_EQ(radicle_env_load(paths, 1, &raw_env), RADICLE_STATUS_OK) << radicle_last_error();
  const std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)> env(raw_env, &radicle_env_destroy);
  ASSERT_NE(env, nullptr);
  const radicle_record** raw_records = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_env_plugin_records(env.get(), 0, &raw_records, &count), RADICLE_STATUS_OK) << radicle_last_error();
  const std::unique_ptr<const radicle_record*, decltype(&radicle_free_record_array)> records(raw_records, &radicle_free_record_array);
  std::set<fo4::FormKey> seen;
  std::map<std::string, std::size_t> families;
  std::map<std::string, std::size_t> shapes;
  for (std::size_t index = 0; index < count; ++index) {
    radicle_record_info info{};
    ASSERT_EQ(radicle_record_get_info(env.get(), raw_records[index], &info), RADICLE_STATUS_OK) << radicle_last_error();
    const std::string signature{info.signature};
    if (signature != "AVIF" && signature != "PERK") { continue; }
    ASSERT_NE(info.owner_plugin, nullptr);
    const fo4::FormKey key{fo4::PluginKey::from_filename(info.owner_plugin), fo4::LocalFormId{info.local_id}};
    SCOPED_TRACE(filename + " " + key.to_string());
    ASSERT_TRUE(seen.insert(key).second);
    const auto found = expected.find(key);
    ASSERT_NE(found, expected.end());
    const auto& record = *found->second;
    EXPECT_EQ(signature, record.header.signature.to_string());
    EXPECT_EQ(info.record_flags, record.header.flags.value());
    std::uint16_t version = 0;
    std::size_t subrecord_count = 0;
    ASSERT_EQ(radicle_record_payload_info(env.get(), raw_records[index], &version, &subrecord_count), RADICLE_STATUS_OK) << radicle_last_error();
    EXPECT_EQ(version, record.header.form_version);
    ASSERT_EQ(subrecord_count, record.subrecords.size());
    bool after_first_prke = false;
    for (std::size_t at = 0; at < subrecord_count; ++at) {
      SCOPED_TRACE(at);
      const auto& sub = record.subrecords[at];
      std::uint8_t c_signature[4]{};
      std::uint8_t* raw_bytes = nullptr;
      std::size_t size = 0;
      std::int32_t extended = 0;
      ASSERT_EQ(radicle_record_copy_subrecord(env.get(), raw_records[index], at, c_signature, &raw_bytes, &size, &extended), RADICLE_STATUS_OK)
          << radicle_last_error();
      const std::unique_ptr<std::uint8_t, decltype(&radicle_free_bytes)> bytes(raw_bytes, &radicle_free_bytes);
      EXPECT_EQ(std::memcmp(c_signature, sub.signature.bytes().data(), 4), 0);
      EXPECT_EQ(extended != 0, sub.extended_size);
      ASSERT_EQ(size, sub.data.size());
      if (size != 0) {
        ASSERT_NE(bytes, nullptr);
        EXPECT_EQ(std::memcmp(bytes.get(), sub.data.data(), size), 0);
      } else { EXPECT_EQ(bytes, nullptr); }
      const auto sub_signature = sub.signature.to_string();
      if (sub_signature == "PRKE") { after_first_prke = true; }
      const auto region = signature == "PERK" && sub_signature == "DATA" ? (after_first_prke ? "/after-first-PRKE" : "/before-first-PRKE") : "";
      ++shapes[signature + "/" + sub_signature + region + "/" + std::to_string(size)];
    }
    ++families[signature];
  }
  EXPECT_EQ(seen.size(), expected.size());
  const auto encoded = fo4::write_plugin(native);
  const auto reread = fo4::read_plugin(encoded, path);
  for (const auto& [key, record] : expected) {
    SCOPED_TRACE(key.to_string());
    const auto* restored = fo4::find_record(reread, key);
    ASSERT_NE(restored, nullptr);
    EXPECT_EQ(restored->header.signature, record->header.signature);
    EXPECT_EQ(restored->header.form_version, record->header.form_version);
    EXPECT_EQ(restored->header.flags, record->header.flags);
    ASSERT_EQ(restored->subrecords.size(), record->subrecords.size());
    for (std::size_t at = 0; at < record->subrecords.size(); ++at) {
      EXPECT_EQ(restored->subrecords[at].signature, record->subrecords[at].signature);
      EXPECT_EQ(restored->subrecords[at].data, record->subrecords[at].data);
      EXPECT_EQ(restored->subrecords[at].extended_size, record->subrecords[at].extended_size);
    }
  }
  RecordProperty("AVIF_records", std::to_string(families["AVIF"]));
  RecordProperty("PERK_records", std::to_string(families["PERK"]));
  std::cout << GetParam() << ": AVIF=" << families["AVIF"] << " PERK=" << families["PERK"] << '\n';
  for (const auto& [shape, occurrences] : shapes) { std::cout << shape << "=" << occurrences << '\n'; }
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, ActorValuePerkReal, testing::ValuesIn(fo4::test::kOfficialMasters));
}
}  // namespace sec_test_actor_value_perk_real

namespace sec_test_leveled_list_real {
namespace {
class LeveledListReal : public testing::TestWithParam<const char*> {};
TEST_P(LeveledListReal, EveryLeveledItemAndNpcDecodesWithoutFailure) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path(directory) / GetParam();
  if (!std::filesystem::is_regular_file(path)) { GTEST_SKIP() << GetParam() << " is not installed"; }
  auto plugin = fo4::read_plugin_file(path);
  const auto item = fo4::Signature::from_string("LVLI");
  const auto npc = fo4::Signature::from_string("LVLN");
  std::vector<fo4::FormKey> lists;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature == item || record.header.signature == npc) { lists.push_back(record.form_key); }
  });
  std::size_t failures = 0;
  for (const auto& key : lists) {
    try {
      static_cast<void>(fo4::forms::decode_leveled_list(plugin, key));
    } catch (const std::exception& error) {
      ++failures;
      ADD_FAILURE() << GetParam() << ' ' << key.to_string() << ": " << error.what();
    }
  }
  EXPECT_EQ(failures, 0u) << GetParam() << " has " << failures << " of " << lists.size() << " leveled lists that failed to decode";
  if (std::string(GetParam()) == "Fallout4.esm") { EXPECT_GT(lists.size(), 0u); }
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, LeveledListReal, testing::ValuesIn(fo4::test::kOfficialMasters));
TEST(LeveledListMergeReal, Lvli210B67MergesToTheThreeRowsOfItsNukaWorldWinner) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  record_game_build(detect_game_build(directory));
  const auto data = std::filesystem::path(directory);
  const std::filesystem::path paths[] = {data / "Fallout4.esm", data / "DLCNukaWorld.esm"};
  const auto env = fo4::env::Environment::load(paths);
  const auto key = fo4::FormKey::parse("210B67:Fallout4.esm");
  const auto winner = env.find_plugin("DLCNukaWorld.esm");
  ASSERT_TRUE(winner.has_value());
  EXPECT_EQ(fo4::forms::decode_leveled_list(env.plugin(*winner), key).entries.size(), 3u);
  const auto result = fo4::patch::build_list_merge_patch(env, fo4::Signature::from_string("LVLI"), "Merged.esp");
  std::size_t written = 0;
  fo4::visit_records(result.patch, [&](const fo4::Record& record) {
    if (record.form_key == key) ++written;
  });
  EXPECT_EQ(written, 0u) << "the merged rows differ from the winner's three rows";
}
}  // namespace
}  // namespace sec_test_leveled_list_real

namespace sec_test_impact_records_real {
TEST(ImpactRecordsRealData, DecodesEveryShippedIpctAndIpds) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) { GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this"; }
  record_game_build(detect_game_build(dir));
  std::size_t impacts = 0;
  std::size_t sets = 0;
  std::size_t pairs = 0;
  std::size_t decals = 0;
  std::vector<std::string> failures;
  int files = 0;
  for (const char* name : fo4::test::kOfficialMasters) {
    const auto path = std::filesystem::path{dir} / name;
    if (!std::filesystem::exists(path)) continue;
    ++files;
    const auto plugin = fo4::read_plugin_file(path);
    for (const auto* record : fo4::collect_records(plugin)) {
      const auto signature = record->header.signature.to_string();
      try {
        if (signature == "IPCT") {
          const auto impact = fo4::forms::decode_impact(plugin, record->form_key);
          ++impacts;
          if (impact.decal) ++decals;
          if (impact.effect_orientation > 2 || impact.sound_level > 4 || impact.impact_result > 4) {
            failures.push_back(std::string{name} + " " + record->form_key.to_string() + ": enum out of range");
          }
        } else if (signature == "IPDS") {
          const auto set = fo4::forms::decode_impact_data_set(plugin, record->form_key);
          ++sets;
          pairs += set.impacts.size();
        }
      } catch (const std::exception& e) {
        failures.push_back(std::string{name} + " " + record->form_key.to_string() + " " + signature + ": " + e.what());
      }
    }
  }
  if (files == 0) GTEST_SKIP() << "no official masters found under " << dir;
  for (std::size_t i = 0; i < failures.size() && i < 25; ++i) ADD_FAILURE() << failures[i];
  EXPECT_TRUE(failures.empty()) << failures.size() << " record(s) failed to decode";
  EXPECT_GT(impacts, 0u);
  EXPECT_GT(sets, 0u);
  EXPECT_GT(pairs, 0u);
  EXPECT_GT(decals, 0u);
}
}  // namespace sec_test_impact_records_real

namespace sec_test_environment_terrain_real {
namespace {
constexpr std::uint64_t k_fnv_offset = 0xCBF29CE484222325ull;
constexpr std::uint64_t k_fnv_prime = 0x100000001B3ull;
std::uint64_t fnv1a(std::uint64_t hash, const void* data, std::size_t size) {
  const auto* bytes = static_cast<const unsigned char*>(data);
  for (std::size_t i = 0; i < size; ++i) {
    hash ^= bytes[i];
    hash *= k_fnv_prime;
  }
  return hash;
}
}
TEST(TerrainLandReal, CommonwealthCellsDecodeWithinInvariants) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  const std::filesystem::path master = std::filesystem::path(dir) / "Fallout4.esm";
  if (!std::filesystem::exists(master)) GTEST_SKIP() << "no Fallout4.esm under " << dir;
  const std::vector<std::filesystem::path> paths{master};
  const auto env = fo4::env::Environment::load(paths);
  auto plugin = fo4::PluginKey::from_filename("Fallout4.esm");
  std::size_t decoded = 0;
  for (const std::uint32_t local : {0x00F540u, 0x00F53Fu, 0x00F53Eu}) {
    SCOPED_TRACE(local);
    const auto* record = env.winner(fo4::FormKey{plugin, fo4::LocalFormId{local}});
    ASSERT_NE(record, nullptr);
    const auto land = fo4::env::decode_landscape(env, *record);
    const auto heights = fo4::env::decode_land_heights(land);
    ASSERT_TRUE(heights.has_value());
    for (const float height : heights->heights) EXPECT_TRUE(std::isfinite(height));
    const std::uint64_t heights_hash = fnv1a(k_fnv_offset, heights->heights.data(), sizeof(heights->heights));
    for (const auto& layer : fo4::env::decode_layer_alpha(land)) {
      for (const float alpha : layer.alpha) {
        EXPECT_TRUE(std::isfinite(alpha));
        EXPECT_GE(alpha, 0.0f);
        EXPECT_LE(alpha, 1.0f);
      }
    }
    const auto blend = fo4::env::blend_cell_weights(land);
    EXPECT_FALSE(blend.layers.empty());
    std::uint64_t blend_hash = k_fnv_offset;
    for (const auto& base : blend.base) {
      const std::uint32_t id = base ? base->local().value() : 0u;
      blend_hash = fnv1a(blend_hash, &id, sizeof(id));
    }
    std::vector<float> totals(fo4::env::k_land_vertices, 0.0f);
    for (const auto& [texture, weights] : blend.layers) {
      const std::uint32_t id = texture.local().value();
      blend_hash = fnv1a(blend_hash, &id, sizeof(id));
      blend_hash = fnv1a(blend_hash, weights.data(), sizeof(weights));
      for (std::size_t i = 0; i < weights.size(); ++i) {
        EXPECT_TRUE(std::isfinite(weights[i]));
        EXPECT_GE(weights[i], 0.0f);
        totals[i] += weights[i];
      }
    }
    for (const float total : totals) EXPECT_LE(total, 1.0f + 1e-5f);
    std::cout << "LAND 0x" << std::hex << local << " heights=" << std::setw(16) << std::setfill('0') << heights_hash
              << " blend=" << std::setw(16) << blend_hash << std::setfill(' ') << std::dec << "\n";
    ++decoded;
  }
  EXPECT_GT(decoded, 0u);
}
TEST(TerrainLandReal, NeighbouringCellsMatchAtSharedEdges) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  const std::filesystem::path master = std::filesystem::path(dir) / "Fallout4.esm";
  if (!std::filesystem::exists(master)) GTEST_SKIP() << "no Fallout4.esm under " << dir;
  const std::vector<std::filesystem::path> paths{master};
  const auto env = fo4::env::Environment::load(paths);
  const auto* world = env.find_by_editor_id("Commonwealth", fo4::Signature::from_string("WRLD"));
  ASSERT_NE(world, nullptr);
  std::map<std::pair<int, int>, fo4::env::LandHeightGrid> grids;
  for (const auto* cell : env.worldspace_cells(world->record->form_key)) {
    const auto data = fo4::env::decode_cell(env, *cell);
    if (!data.grid) continue;
    const auto* landscape = env.cell_landscape(cell->record->form_key);
    if (landscape == nullptr) continue;
    const auto heights = fo4::env::decode_land_heights(fo4::env::decode_landscape(env, *landscape));
    if (heights) grids.emplace(std::pair{data.grid->x, data.grid->y}, *heights);
  }
  ASSERT_GT(grids.size(), 0u);
  std::size_t east_pairs = 0;
  std::size_t east_matches = 0;
  std::size_t north_pairs = 0;
  std::size_t north_matches = 0;
  constexpr std::size_t side = fo4::env::k_land_grid;
  for (const auto& [key, grid] : grids) {
    const auto east = grids.find({key.first + 1, key.second});
    if (east != grids.end()) {
      for (std::size_t y = 0; y < side; ++y) {
        ++east_pairs;
        if (std::fabs(grid.heights[y * side + side - 1] - east->second.heights[y * side]) < 1e-2f) ++east_matches;
      }
    }
    const auto north = grids.find({key.first, key.second + 1});
    if (north != grids.end()) {
      for (std::size_t x = 0; x < side; ++x) {
        ++north_pairs;
        if (std::fabs(grid.heights[(side - 1) * side + x] - north->second.heights[x]) < 1e-2f) ++north_matches;
      }
    }
  }
  std::cout << "LAND shared-edge east " << east_matches << "/" << east_pairs << " north " << north_matches << "/" << north_pairs << "\n";
  ASSERT_GT(east_pairs, 0u);
  ASSERT_GT(north_pairs, 0u);
  EXPECT_GE(static_cast<double>(east_matches), 0.99 * static_cast<double>(east_pairs));
  EXPECT_GE(static_cast<double>(north_matches), 0.99 * static_cast<double>(north_pairs));
}
TEST(TerrainLandReal, RecomputedNormalsTrackTheShippedVnmlOnCommonwealthCells) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  const std::filesystem::path master = std::filesystem::path(dir) / "Fallout4.esm";
  if (!std::filesystem::exists(master)) GTEST_SKIP() << "no Fallout4.esm under " << dir;
  const std::vector<std::filesystem::path> paths{master};
  const auto env = fo4::env::Environment::load(paths);
  const auto* world = env.find_by_editor_id("Commonwealth", fo4::Signature::from_string("WRLD"));
  ASSERT_NE(world, nullptr);
  constexpr std::size_t side = fo4::env::k_land_grid;
  struct Cell {
    fo4::land::HeightGrid heights;
    std::array<std::int8_t, 3 * side * side> normals;
  };
  std::map<std::pair<int, int>, Cell> cells;
  for (const auto* cell : env.worldspace_cells(world->record->form_key)) {
    const auto data = fo4::env::decode_cell(env, *cell);
    if (!data.grid) continue;
    const auto* landscape = env.cell_landscape(cell->record->form_key);
    if (landscape == nullptr) continue;
    const auto land = fo4::env::decode_landscape(env, *landscape);
    const auto heights = fo4::env::decode_land_heights(land);
    if (!heights || land.normals.size() != 3 * side * side) continue;
    Cell entry{};
    std::copy(heights->heights.begin(), heights->heights.end(), entry.heights.begin());
    for (std::size_t i = 0; i < entry.normals.size(); ++i) entry.normals[i] = static_cast<std::int8_t>(land.normals[i]);
    cells.emplace(std::pair{data.grid->x, data.grid->y}, entry);
  }
  ASSERT_GT(cells.size(), 0u);
  std::size_t vertices = 0;
  std::size_t exact = 0;
  double angle_sum = 0.0;
  std::size_t stride = 0;
  for (const auto& [key, cell] : cells) {
    if (++stride % 20 != 0) continue;
    if (std::all_of(cell.heights.begin(), cell.heights.end(), [&](float h) { return h == cell.heights[0]; })) continue;
    const auto lookup = [&](int dx, int dy) -> const fo4::land::HeightGrid* {
      const auto found = cells.find({key.first + dx, key.second + dy});
      return found == cells.end() ? nullptr : &found->second.heights;
    };
    const auto computed = fo4::land::compute_land_normals(
        cell.heights, {lookup(1, 0), lookup(-1, 0), lookup(0, 1), lookup(0, -1), lookup(1, 1), lookup(-1, 1), lookup(1, -1), lookup(-1, -1)});
    for (std::size_t row = 1; row + 1 < side; ++row) {
      for (std::size_t column = 1; column + 1 < side; ++column) {
        const auto base = (row * side + column) * 3;
        double dot = 0.0;
        double a_length = 0.0;
        double b_length = 0.0;
        bool same = true;
        for (std::size_t axis = 0; axis < 3; ++axis) {
          const double a = computed[base + axis];
          const double b = cell.normals[base + axis];
          dot += a * b;
          a_length += a * a;
          b_length += b * b;
          same = same && computed[base + axis] == cell.normals[base + axis];
        }
        ++vertices;
        exact += same ? 1 : 0;
        angle_sum += std::acos(std::clamp(dot / std::sqrt(a_length * b_length), -1.0, 1.0)) * 180.0 / 3.14159265358979323846;
      }
    }
  }
  ASSERT_GT(vertices, 0u);
  const double exact_rate = static_cast<double>(exact) / static_cast<double>(vertices);
  const double mean_angle = angle_sum / static_cast<double>(vertices);
  std::cout << "LAND normals interior vertices=" << vertices << " exact=" << exact_rate << " mean_degrees=" << mean_angle << std::endl;
  EXPECT_GE(exact_rate, 0.33);
  EXPECT_LE(mean_angle, 0.6);
}
}  // namespace sec_test_environment_terrain_real
