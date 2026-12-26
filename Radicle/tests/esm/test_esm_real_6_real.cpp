#include "esm_test_helpers.hpp"
#include "fo4/c_api_behavior.h"
#include "fo4/c_api_navmesh.h"
#include "fo4/environment/base_records.hpp"
#include "fo4/environment/placed.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/navmesh.hpp"
#include "fo4/environment/navmesh_rules.hpp"
#include "fo4/forms/weather.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/preflight.hpp"
#include "official_masters.hpp"
#include "real_data.hpp"
#include "real_data_build.hpp"
#include <bit>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>

namespace sec_test_climate_weather_real {
using fo4::test::esm::sig; using fo4::test::esm::Bytes;
namespace {
using Subs = std::vector<std::pair<std::string, Bytes>>;
class ClimateWeatherReal : public testing::TestWithParam<const char*> {};
bool is_sky(fo4::Signature signature) { return signature == fo4::Signature::from_string("CLMT") || signature == fo4::Signature::from_string("WTHR"); }
std::filesystem::path official(const char* name, bool& skip) {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  skip = dir == nullptr || !std::filesystem::exists(std::filesystem::path{dir} / name);
  return skip ? std::filesystem::path{} : std::filesystem::path{dir} / name;
}
Subs subs_of(const fo4::Plugin& plugin, const fo4::FormKey& key) {
  Subs out;
  if (const auto* record = fo4::find_record(plugin, key)) {
    for (const auto& sub : record->subrecords) { out.emplace_back(sub.signature.to_string(), sub.data); }
  }
  return out;
}
Subs without(Subs subs, const char* name) {
  subs.erase(std::remove_if(subs.begin(), subs.end(), [&](const auto& sub) { return sub.first == name; }), subs.end());
  return subs;
}
std::map<fo4::FormKey, Bytes> snapshot(const fo4::Plugin& plugin) {
  std::map<fo4::FormKey, Bytes> out;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature == fo4::Signature::from_string("TES4")) { return; }
    out[record.form_key] = fo4::test::record_original_bytes(plugin, record);
  });
  return out;
}
const std::map<std::string, fo4::FormKey>& base_targets(const std::filesystem::path& data) {
  static const auto targets = [&] {
    std::map<std::string, fo4::FormKey> out;
    const auto base = fo4::read_plugin_file(data / "Fallout4.esm");
    fo4::visit_records(base, [&](const fo4::Record& record) {
      const auto type = record.header.signature.to_string();
      if ((type == "WTHR" || type == "SNDR" || type == "STAT" || type == "IMGS") && !out.count(type)) { out[type] = record.form_key; }
    });
    return out;
  }();
  return targets;
}
}
TEST_P(ClimateWeatherReal, EveryOfficialRecordIsListedOrderedAndPreflightClean) {
  bool skip = false;
  const auto path = official(GetParam(), skip);
  if (skip) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  record_game_build(detect_game_build(path.parent_path()));
  auto plugin = fo4::read_plugin_file(path);
  std::map<std::string, int> totals;
  std::vector<std::string> violators;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (!is_sky(record.header.signature)) { return; }
    ++totals[record.header.signature.to_string()];
    const auto rules = fo4::schema::authoring_subrecords(*fo4::schema::record_authoring_constraint(record.header.signature));
    for (const auto& sub : record.subrecords) {
      const auto listed = std::any_of(rules.begin(), rules.end(), [&](const auto& rule) { return rule.signature == sub.signature; });
      EXPECT_TRUE(listed) << record.form_key.to_string() << ' ' << sub.signature.to_string();
    }
    for (const auto& issue : fo4::schema::preflight_authoring_record(plugin, record.form_key)) {
      if (issue.severity == fo4::schema::PreflightSeverity::error) { violators.push_back(record.form_key.to_string() + ' ' + issue.path); }
    }
    for (const auto& issue : fo4::schema::preflight_record(record)) {
      EXPECT_NE(issue.severity, fo4::schema::PreflightSeverity::error) << record.form_key.to_string() << ' ' << issue.path << ' ' << issue.message;
    }
  });
  EXPECT_TRUE(violators.empty()) << violators.front();
  for (const auto& [type, count] : totals) { RecordProperty(type, count); }
  RecordProperty("order_violations", static_cast<int>(violators.size()));
}
TEST_P(ClimateWeatherReal, EveryScalarAndStringPathEditsFirstAndLastSlotsWithoutTouchingOtherBytes) {
  bool skip = false;
  const auto path = official(GetParam(), skip);
  if (skip) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  record_game_build(detect_game_build(path.parent_path()));
  const auto full = fo4::read_plugin_file(path);
  auto sample = fo4::make_empty_plugin(full.key.filename());
  sample.header = full.header;
  sample.tes4 = full.tes4;
  sample.original_data = full.original_data;
  std::map<std::string, fo4::Group> groups;
  fo4::visit_records(full, [&](const fo4::Record& record) {
    if (!is_sky(record.header.signature)) { return; }
    const auto type = record.header.signature.to_string();
    auto& group = groups[type];
    group.header.label = {std::byte{static_cast<unsigned char>(type[0])}, std::byte{static_cast<unsigned char>(type[1])},
                          std::byte{static_cast<unsigned char>(type[2])}, std::byte{static_cast<unsigned char>(type[3])}};
    group.children.emplace_back(record);
  });
  for (auto& [type, group] : groups) { sample.groups.push_back(std::move(group)); }
  sample = fo4::read_plugin(fo4::write_plugin(sample), path);
  fo4::assign_record_form_keys(sample);
  const auto original = sample;
  std::map<fo4::FormKey, std::vector<Bytes>> expected;
  std::map<std::string, int> edits;
  fo4::visit_records(original, [&](const fo4::Record& record) {
    if (!is_sky(record.header.signature)) { return; }
    auto& want = expected[record.form_key];
    for (const auto& sub : record.subrecords) { want.push_back(sub.data); }
    for (const auto& field : fo4::schema::scalar_fields(record.header.signature)) {
      SCOPED_TRACE(record.form_key.to_string() + ' ' + std::string(field.path));
      const auto slots = fo4::schema::resolve_field_slots(record, fo4::schema::scalar_field_shape(field.scalar), field.scalar.address);
      std::set<std::size_t> picks;
      if (!slots.slots.empty()) { picks = {0, slots.slots.size() - 1}; }
      for (const auto index : picks) {
        const auto& slot = slots.slots[index];
        if (!slot.valid || slot.misfit) {
          EXPECT_EQ(fo4::set_record_scalar(sample, record.form_key, field, index, "1"), fo4::ScalarMutationStatus::subrecord_missing);
          continue;
        }
        if (field.scalar.storage == fo4::schema::ScalarStorage::zstring) {
          ASSERT_EQ(fo4::set_record_string(sample, record.form_key, field, index, "radicle\\edit.dds"), fo4::ScalarMutationStatus::updated);
          const std::string_view stored{"radicle\\edit.dds"};
          Bytes payload(reinterpret_cast<const std::byte*>(stored.data()), reinterpret_cast<const std::byte*>(stored.data()) + stored.size());
          payload.push_back(std::byte{0});
          want[slot.subrecord] = payload;
        } else {
          const auto existing = fo4::schema::scalar_slot_bytes(record.subrecords[slot.subrecord].data, slot, field.scalar);
          const std::string value = fo4::schema::encode_scalar("1", field.scalar) == Bytes(existing.begin(), existing.end()) ? "2" : "1";
          ASSERT_EQ(fo4::set_record_scalar(sample, record.form_key, field, index, value), fo4::ScalarMutationStatus::updated);
          const auto bytes = fo4::schema::encode_scalar(value, field.scalar);
          std::copy(bytes.begin(), bytes.end(), want[slot.subrecord].begin() + static_cast<std::ptrdiff_t>(slot.offset));
        }
        ++edits[std::string(field.path)];
      }
    }
  });
  const auto reread = fo4::read_plugin(fo4::write_plugin(sample), path);
  if (expected.empty()) { EXPECT_EQ(fo4::write_plugin(sample), fo4::write_plugin(original)); }
  int checked = 0;
  for (const auto& [key, want] : expected) {
    SCOPED_TRACE(key.to_string());
    const auto* after = fo4::find_record(reread, key);
    const auto* before = fo4::find_record(original, key);
    ASSERT_NE(after, nullptr);
    ASSERT_EQ(after->subrecords.size(), want.size());
    for (std::size_t i = 0; i < want.size(); ++i) {
      EXPECT_EQ(after->subrecords[i].signature, before->subrecords[i].signature);
      EXPECT_EQ(after->subrecords[i].data, want[i]) << before->subrecords[i].signature.to_string() << ' ' << i;
    }
    if (after->header.signature == sig("WTHR")) { EXPECT_NO_THROW(static_cast<void>(fo4::forms::decode_weather(reread, key))); }
    ++checked;
  }
  int total = 0;
  for (const auto& [name, count] : edits) { total += count; }
  RecordProperty("records", checked);
  RecordProperty("paths", static_cast<int>(edits.size()));
  RecordProperty("edits", total);
}
TEST_P(ClimateWeatherReal, LinksAndOptionalSubrecordsEditOfficialRecordsAndKeepEveryOtherRecordByteIdentical) {
  bool skip = false;
  const auto path = official(GetParam(), skip);
  if (skip) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  record_game_build(detect_game_build(path.parent_path()));
  const auto& pick = base_targets(path.parent_path());
  ASSERT_EQ(pick.size(), 4u);
  auto plugin = fo4::read_plugin_file(path);
  fo4::assign_record_form_keys(plugin);
  const auto original = snapshot(plugin);
  const auto field = [](const char* name) { return *fo4::schema::formlink_field_descriptor(name); };
  std::vector<std::pair<std::string, fo4::FormKey>> targets;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (is_sky(record.header.signature)) { targets.emplace_back(record.header.signature.to_string(), record.form_key); }
  });
  const auto untouched_bytes = targets.empty() ? fo4::write_plugin(plugin) : Bytes{};
  const auto changed = [](fo4::FormLinkFieldMutationStatus status) {
    return status == fo4::FormLinkFieldMutationStatus::updated || status == fo4::FormLinkFieldMutationStatus::unchanged;
  };
  int edits = 0, added = 0;
  for (const auto& [type, record] : targets) {
    SCOPED_TRACE(record.to_string());
    const auto start = subs_of(plugin, record);
    const auto has = [&](const char* name) { return std::any_of(start.begin(), start.end(), [&](const auto& sub) { return sub.first == name; }); };
    if (type == "CLMT") {
      EXPECT_TRUE(changed(fo4::set_record_formlink_field(plugin, record, field("CLMT\\Weather"), 0, pick.at("WTHR"))));
      EXPECT_TRUE(changed(fo4::set_record_formlink_field(plugin, record, field("CLMT\\WeatherGlobal"), 0, fo4::FormKey{})));
      edits += 2;
      if (!has("FNAM")) {
        ASSERT_EQ(fo4::add_record_subrecord(plugin, record, sig("FNAM")), fo4::SubrecordAddStatus::added);
        ASSERT_EQ(fo4::set_record_string(plugin, record, "CLMT\\SunTexture", 0, "sky\\sun.dds"), fo4::ScalarMutationStatus::updated);
        ++added;
      }
      EXPECT_EQ(fo4::remove_record_subrecord(plugin, record, sig("TNAM"), 0), fo4::SubrecordRemoveStatus::below_minimum);
      EXPECT_EQ(fo4::add_record_subrecord(plugin, record, sig("MODL")), fo4::SubrecordAddStatus::not_authorable);
      continue;
    }
    const auto statics = *fo4::record_field_count(plugin, record, "WTHR\\SkyStatic");
    if (statics > 0) {
      EXPECT_TRUE(changed(fo4::set_record_formlink_field(plugin, record, field("WTHR\\SkyStatic"), statics - 1, pick.at("STAT"))));
      ++edits;
    }
    const auto spaces = *fo4::record_field_count(plugin, record, "WTHR\\ImageSpace");
    ASSERT_TRUE(spaces == 4u || spaces == 8u);
    EXPECT_TRUE(changed(fo4::set_record_formlink_field(plugin, record, field("WTHR\\ImageSpace"), spaces - 1, pick.at("IMGS"))));
    EXPECT_EQ(fo4::set_record_formlink_field(plugin, record, field("WTHR\\ImageSpace"), spaces, pick.at("IMGS")),
              fo4::FormLinkFieldMutationStatus::subrecord_missing);
    EXPECT_TRUE(changed(fo4::set_record_formlink_field(plugin, record, field("WTHR\\Precipitation"), 0, fo4::FormKey{})));
    edits += 2;
    const auto sounds = *fo4::record_field_count(plugin, record, "WTHR\\Sound");
    const auto before_add = subs_of(plugin, record);
    ASSERT_EQ(fo4::add_record_subrecord(plugin, record, sig("TNAM")), fo4::SubrecordAddStatus::added);
    ASSERT_EQ(fo4::remove_record_subrecord(plugin, record, sig("TNAM"), statics), fo4::SubrecordRemoveStatus::removed);
    EXPECT_EQ(subs_of(plugin, record), before_add);
    ASSERT_EQ(fo4::add_record_subrecord(plugin, record, sig("SNAM")), fo4::SubrecordAddStatus::added);
    ASSERT_EQ(fo4::set_record_formlink_field(plugin, record, field("WTHR\\Sound"), sounds, pick.at("SNDR")), fo4::FormLinkFieldMutationStatus::updated);
    ASSERT_EQ(fo4::set_record_scalar(plugin, record, *fo4::schema::scalar_field_descriptor("WTHR\\SoundType"), sounds, "1"),
              fo4::ScalarMutationStatus::updated);
    ++added;
    EXPECT_EQ(fo4::remove_record_subrecord(plugin, record, sig("DALC"), 0), fo4::SubrecordRemoveStatus::not_authorable);
    EXPECT_EQ(fo4::remove_record_subrecord(plugin, record, sig("IMSP"), 0), fo4::SubrecordRemoveStatus::below_minimum);
  }
  const auto bytes = fo4::write_plugin(plugin);
  if (targets.empty()) { EXPECT_EQ(bytes, untouched_bytes); }
  auto reread = fo4::read_plugin(bytes, path);
  fo4::assign_record_form_keys(reread);
  const auto after = snapshot(reread);
  std::set<fo4::FormKey> touched;
  for (const auto& [type, record] : targets) { touched.insert(record); }
  for (const auto& [record, data] : original) {
    if (touched.count(record)) { continue; }
    ASSERT_TRUE(after.count(record)) << record.to_string();
    EXPECT_EQ(after.at(record), data) << record.to_string();
  }
  const std::filesystem::path paths[] = {path};
  const auto env = fo4::env::Environment::load(paths);
  for (const auto& [type, record] : targets) {
    SCOPED_TRACE(record.to_string());
    EXPECT_EQ(subs_of(reread, record), subs_of(plugin, record));
    for (const auto& issue : fo4::schema::preflight_authoring_record(reread, record)) {
      EXPECT_NE(issue.severity, fo4::schema::PreflightSeverity::error) << issue.path;
    }
    const auto* stored = fo4::find_record(reread, record);
    if (type == "CLMT") {
      const auto climate = fo4::env::decode_climate(env, fo4::env::RecordRef{0, stored});
      ASSERT_FALSE(climate.weathers.empty());
      EXPECT_EQ(climate.weathers[0].weather, pick.at("WTHR"));
      EXPECT_TRUE(climate.weathers[0].global.owner().empty());
      EXPECT_TRUE(climate.timing.has_value());
    } else {
      const auto weather = fo4::forms::decode_weather(reread, record);
      ASSERT_FALSE(weather.snam.empty());
      EXPECT_EQ(weather.snam.back().sound, pick.at("SNDR"));
      EXPECT_EQ(weather.snam.back().type, 1u);
      EXPECT_EQ(weather.imsp[weather.imsp_count - 1u], pick.at("IMGS"));
      EXPECT_EQ(weather.mnam, std::nullopt);
    }
  }
  RecordProperty("link_edits", edits);
  RecordProperty("subrecords_added", added);
  RecordProperty("records_edited", static_cast<int>(targets.size()));
}
TEST(ClimateWeatherEditReal, Fallout4ClimateAndWeatherEditsReDecodeAfterWriteAndReload) {
  bool skip = false;
  const auto path = official("Fallout4.esm", skip);
  if (skip) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  record_game_build(detect_game_build(path.parent_path()));
  auto plugin = fo4::read_plugin_file(path);
  std::optional<fo4::FormKey> climate;
  std::optional<fo4::FormKey> weather;
  std::size_t fnam_count = 0;
  std::size_t time_slots = 0;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    const auto type = record.header.signature;
    if (!climate && type == sig("CLMT")) { climate = record.form_key; }
    if (!weather && type == sig("WTHR")) {
      weather = record.form_key;
      fnam_count = fo4::forms::weather_fnam_size(record.header.form_version) / 4;
      time_slots = fo4::forms::weather_time_slots(record.header.form_version);
    }
  });
  ASSERT_TRUE(climate && weather);
  const auto climate_before = subs_of(plugin, *climate);
  const auto weather_before = subs_of(plugin, *weather);
  const std::vector<fo4::env::ClimateWeather> weathers{{*weather, 42, {}}};
  const std::vector<fo4::env::ByteColor> colours(time_slots, fo4::env::ByteColor{9, 8, 7});
  const std::vector<float> fog(fnam_count, 3.5f);
  ASSERT_TRUE(fo4::env::set_climate_weathers(plugin, *climate, weathers));
  ASSERT_TRUE(fo4::env::set_weather_colors(plugin, *weather, fo4::env::WeatherColorGroup::sun_glare, colours));
  ASSERT_TRUE(fo4::env::set_weather_fog(plugin, *weather, fog));
  ASSERT_TRUE(fo4::env::set_weather_transition(plugin, *weather, 77));
  auto reread = fo4::read_plugin(fo4::write_plugin(plugin), path);
  fo4::assign_record_form_keys(reread);
  EXPECT_EQ(without(subs_of(reread, *climate), "WLST"), without(climate_before, "WLST"));
  EXPECT_EQ(without(without(without(subs_of(reread, *weather), "NAM0"), "FNAM"), "DATA"), without(without(without(weather_before, "NAM0"), "FNAM"), "DATA"));
  const auto env = fo4::env::Environment::from_plugins(std::vector<fo4::Plugin>{std::move(reread)});
  const auto* climate_ref = env.winner(*climate);
  const auto* weather_ref = env.winner(*weather);
  ASSERT_NE(climate_ref, nullptr);
  ASSERT_NE(weather_ref, nullptr);
  const auto decoded_climate = fo4::env::decode_climate(env, *climate_ref);
  ASSERT_EQ(decoded_climate.weathers.size(), 1u);
  EXPECT_EQ(decoded_climate.weathers[0].weather, *weather);
  EXPECT_EQ(decoded_climate.weathers[0].chance, 42);
  const auto decoded = fo4::env::decode_weather(env, *weather_ref);
  ASSERT_TRUE(decoded.colors.has_value());
  const auto color = decoded.colors->color(fo4::env::WeatherColorGroup::sun_glare, fo4::env::k_weather_day);
  ASSERT_TRUE(color.has_value());
  EXPECT_EQ(color->red, 9);
  EXPECT_EQ(decoded.fog_distances, fog);
  ASSERT_TRUE(decoded.parameters.has_value());
  EXPECT_EQ(decoded.parameters->transition_delta, 77);
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, ClimateWeatherReal, testing::ValuesIn(fo4::test::kOfficialMasters));
}  // namespace sec_test_climate_weather_real

namespace sec_test_navmesh_real {
namespace {
class NavmeshReal : public testing::TestWithParam<const char*> {};
bool same_key(const fo4::FormKey& native, radicle_form_key value) {
  if (native.owner().empty()) return value.plugin == nullptr && value.local_id == 0;
  return value.plugin && fo4::PluginKey::from_filename(value.plugin) == native.owner() && value.local_id == native.local().value();
}
void expect_parent(const fo4::env::NavmeshParent& native, const radicle_navmesh_parent& value) {
  EXPECT_EQ(value.crc, native.crc);
  EXPECT_TRUE(same_key(native.world, value.world)); EXPECT_TRUE(same_key(native.cell, value.cell));
  EXPECT_EQ(value.grid_y, native.grid_y); EXPECT_EQ(value.grid_x, native.grid_x);
}
bool same_float(float a, float b) { return std::bit_cast<std::uint32_t>(a) == std::bit_cast<std::uint32_t>(b); }
bool same_vec3(const std::array<float, 3>& native, const radicle_navmesh_vertex& value) {
  return same_float(native[0], value.x) && same_float(native[1], value.y) && same_float(native[2], value.z);
}
void expect_geometry(const fo4::env::NavmeshGeometry& native, const radicle_navmesh& value) {
  EXPECT_EQ(value.version, native.version); expect_parent(native.parent, value.parent);
  ASSERT_EQ(value.vertex_count, native.vertices.size());
  EXPECT_TRUE(std::equal(native.vertices.begin(), native.vertices.end(), value.vertices, same_vec3));
  ASSERT_EQ(value.triangle_count, native.triangles.size());
  EXPECT_TRUE(std::equal(native.triangles.begin(), native.triangles.end(), value.triangles, [](const auto& a, const auto& b) {
        return std::equal(a.vertices.begin(), a.vertices.end(), b.vertices) && std::equal(a.edges.begin(), a.edges.end(), b.edges) &&
               same_float(a.clearance, b.clearance) && a.traversal == b.traversal && a.flags == b.flags;
      }));
  ASSERT_EQ(value.edge_count, native.edges.size());
  EXPECT_TRUE(std::equal(native.edges.begin(), native.edges.end(), value.edges, [](const auto& a, const auto& b) {
        return a.type == b.type && same_key(a.navmesh, b.navmesh) && a.triangle == b.triangle && a.edge == b.edge;
      }));
  ASSERT_EQ(value.door_count, native.doors.size());
  EXPECT_TRUE(std::equal(native.doors.begin(), native.doors.end(), value.doors, [](const auto& a, const auto& b) {
        return a.triangle == b.triangle && a.crc == b.crc && same_key(a.door, b.door);
      }));
  ASSERT_EQ(value.opaque_tail_size, native.opaque_tail.size());
  EXPECT_TRUE(std::equal(native.opaque_tail.begin(), native.opaque_tail.end(), value.opaque_tail,
      [](std::byte a, std::uint8_t b) { return std::to_integer<std::uint8_t>(a) == b; }));
}
void expect_info(const fo4::env::NavmeshInfo& native, const radicle_navmesh_info& value) {
  EXPECT_TRUE(same_key(native.navmesh, value.navmesh)); EXPECT_EQ(value.flags, native.flags);
  EXPECT_TRUE(same_vec3(native.location, value.location)); EXPECT_TRUE(same_float(native.preferred, value.preferred));
  ASSERT_EQ(value.edge_count, native.edges.size());
  EXPECT_TRUE(std::equal(native.edges.begin(), native.edges.end(), value.edges, same_key));
  ASSERT_EQ(value.preferred_edge_count, native.preferred_edges.size());
  EXPECT_TRUE(std::equal(native.preferred_edges.begin(), native.preferred_edges.end(), value.preferred_edges, same_key));
  ASSERT_EQ(value.door_count, native.doors.size());
  EXPECT_TRUE(std::equal(native.doors.begin(), native.doors.end(), value.doors,
      [](const auto& a, const auto& b) { return a.crc == b.crc && same_key(a.door, b.door); }));
  EXPECT_EQ(value.has_island, native.has_island ? 1 : 0);
  ASSERT_EQ(value.island_size, native.island.size());
  EXPECT_TRUE(std::equal(native.island.begin(), native.island.end(), value.island,
      [](std::byte a, std::uint8_t b) { return std::to_integer<std::uint8_t>(a) == b; }));
  expect_parent(native.parent, value.parent);
}
TEST_P(NavmeshReal, EveryOfficialNavmeshDecodesAndUnchangedMasterIsIdentical) {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  if (!dir) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  record_game_build(detect_game_build(dir));
  const auto path = std::filesystem::path{dir} / GetParam();
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "missing official master: " << path;
  const std::filesystem::path native_paths[] = {path}; const auto env = fo4::env::Environment::load(native_paths);
  const auto name = path.string(); const char* paths[] = {name.c_str()}; radicle_env* abi = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &abi), RADICLE_STATUS_OK);
  const radicle_record** records = nullptr; std::size_t count = 0;
  ASSERT_EQ(radicle_env_plugin_records(abi, 0, &records, &count), RADICLE_STATUS_OK);
  const auto refs = env.plugin_records(0); ASSERT_EQ(count, refs.size());
  std::size_t navm = 0, navm_failed = 0, navi = 0, navi_failed = 0, infos = 0, flag_bits = 0, extra_records = 0;
  for (std::size_t i = 0; i < count; ++i) {
    const auto type = refs[i]->record->header.signature;
    if (type == fo4::Signature::from_string("NAVM")) {
      SCOPED_TRACE(refs[i]->record->form_key.to_string()); ++navm;
      std::optional<fo4::env::NavmeshGeometry> native; bool native_ok = true;
      try { native = fo4::env::decode_navmesh(env, *refs[i]); } catch (...) { native_ok = false; }
      const radicle_navmesh* value = nullptr;
      const bool c_ok = radicle_navmesh_decode(abi, records[i], &value) == RADICLE_STATUS_OK && value != nullptr;
      if (!native_ok || !c_ok) ++navm_failed;
      if (native) {
        for (const auto& t : native->triangles) flag_bits += static_cast<std::size_t>(std::popcount(t.flags & 0x7u));
        extra_records += native->edges.size();
      }
      if (native_ok && c_ok) {
        EXPECT_EQ(value->has_geometry, native ? 1 : 0);
        if (native) { expect_geometry(*native, *value); }
      }
      if (value) radicle_navmesh_free(value);
    } else if (type == fo4::Signature::from_string("NAVI")) {
      SCOPED_TRACE(refs[i]->record->form_key.to_string()); ++navi;
      std::vector<fo4::env::NavmeshInfo> native; bool native_ok = true;
      try { native = fo4::env::decode_navmesh_info(env, *refs[i]); } catch (...) { native_ok = false; }
      const radicle_navi* value = nullptr;
      const bool c_ok = radicle_navi_decode(abi, records[i], &value) == RADICLE_STATUS_OK && value != nullptr && value->info_count == native.size();
      if (!native_ok || !c_ok) ++navi_failed;
      if (native_ok && c_ok) {
        infos += native.size();
        for (std::size_t j = 0; j < native.size(); ++j) { SCOPED_TRACE(j); expect_info(native[j], value->infos[j]); }
      }
      if (value) radicle_navi_free(value);
    }
  }
  radicle_free_record_array(records); radicle_env_destroy(abi);
  RecordProperty("NAVM", static_cast<int>(navm)); RecordProperty("NAVM_FAILED", static_cast<int>(navm_failed));
  RecordProperty("NAVI", static_cast<int>(navi)); RecordProperty("NAVI_FAILED", static_cast<int>(navi_failed));
  RecordProperty("NVMI", static_cast<int>(infos));
  RecordProperty("EXTRA_EDGE_FLAG_BITS", static_cast<int>(flag_bits)); RecordProperty("EXTRA_EDGE_RECORDS", static_cast<int>(extra_records));
  EXPECT_EQ(flag_bits, extra_records);
  EXPECT_EQ(navm_failed, 0u); EXPECT_EQ(navi_failed, 0u);
  const auto bytes = fo4::write_plugin(env.plugin(0)); const auto original = fo4::plugin_original_bytes(env.plugin(0));
  ASSERT_EQ(bytes.size(), original.size()); EXPECT_EQ(std::memcmp(bytes.data(), original.data(), bytes.size()), 0);
}
const fo4::env::RecordRef* fallout_record(const fo4::env::Environment& env, std::uint32_t id) {
  return env.winner(fo4::FormKey{fo4::PluginKey::from_filename("Fallout4.esm"), fo4::LocalFormId{id}});
}
std::size_t nvnm_size(const fo4::env::RecordRef& ref) {
  for (const auto& sub : ref.record->subrecords) { if (sub.signature == fo4::Signature::from_string("NVNM")) return sub.data.size(); }
  return 0;
}
TEST(NavmeshCorpus, Fallout4FixturesBoundaryCountsAndNvppSize) {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  if (!dir) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  const auto path = std::filesystem::path{dir} / "Fallout4.esm";
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "missing official master: " << path;
  const std::filesystem::path native_paths[] = {path}; const auto env = fo4::env::Environment::load(native_paths);
  const auto* blob = fallout_record(env, 0x00249B3E); ASSERT_NE(blob, nullptr);
  EXPECT_EQ(nvnm_size(*blob), 143u);
  const auto blob_mesh = fo4::env::decode_navmesh(env, *blob); ASSERT_TRUE(blob_mesh);
  EXPECT_EQ(blob_mesh->parent.cell.local().value(), 0x0004D414u);
  const auto* portal = fallout_record(env, 0x0015CD5F); ASSERT_NE(portal, nullptr);
  const auto portal_mesh = fo4::env::decode_navmesh(env, *portal); ASSERT_TRUE(portal_mesh);
  ASSERT_EQ(portal_mesh->edges.size(), 1u); EXPECT_EQ(portal_mesh->edges[0].type, 0u);
  const auto* ledge = fallout_record(env, 0x002492C4); ASSERT_NE(ledge, nullptr);
  const auto ledge_mesh = fo4::env::decode_navmesh(env, *ledge); ASSERT_TRUE(ledge_mesh);
  EXPECT_TRUE(std::any_of(ledge_mesh->edges.begin(), ledge_mesh->edges.end(), [](const auto& e) { return e.type == 1; }));
  const auto* door = fallout_record(env, 0x0024A19A); ASSERT_NE(door, nullptr);
  const auto door_mesh = fo4::env::decode_navmesh(env, *door); ASSERT_TRUE(door_mesh);
  ASSERT_FALSE(door_mesh->doors.empty());
  const auto door_triangle = static_cast<std::size_t>(door_mesh->doors[0].triangle);
  ASSERT_LT(door_triangle, door_mesh->triangles.size());
  EXPECT_NE(door_mesh->triangles[door_triangle].flags & 0x400u, 0u);
  const auto* traversal_16 = fallout_record(env, 0x002496F5); ASSERT_NE(traversal_16, nullptr);
  const auto traversal_16_mesh = fo4::env::decode_navmesh(env, *traversal_16); ASSERT_TRUE(traversal_16_mesh);
  EXPECT_TRUE(std::any_of(traversal_16_mesh->triangles.begin(), traversal_16_mesh->triangles.end(), [](const auto& t) { return t.traversal == 0x10; }));
  const auto* traversal_02 = fallout_record(env, 0x0023B4AE); ASSERT_NE(traversal_02, nullptr);
  const auto traversal_02_mesh = fo4::env::decode_navmesh(env, *traversal_02); ASSERT_TRUE(traversal_02_mesh);
  EXPECT_TRUE(std::any_of(traversal_02_mesh->triangles.begin(), traversal_02_mesh->triangles.end(), [](const auto& t) { return t.traversal == 0x02; }));
  const auto* traversal_01 = fallout_record(env, 0x002492C4); ASSERT_NE(traversal_01, nullptr);
  const auto traversal_01_mesh = fo4::env::decode_navmesh(env, *traversal_01); ASSERT_TRUE(traversal_01_mesh);
  EXPECT_TRUE(std::any_of(traversal_01_mesh->triangles.begin(), traversal_01_mesh->triangles.end(), [](const auto& t) { return t.traversal == 0x01; }));
  const auto* single = fallout_record(env, 0x002470C7); ASSERT_NE(single, nullptr);
  const auto single_mesh = fo4::env::decode_navmesh(env, *single); ASSERT_TRUE(single_mesh);
  ASSERT_EQ(single_mesh->triangles.size(), 1u);
  EXPECT_EQ(single_mesh->triangles[0].flags & 0x800u, 0u);
  const auto* counted = fallout_record(env, 0x0003970A); ASSERT_NE(counted, nullptr);
  const auto counted_mesh = fo4::env::decode_navmesh(env, *counted); ASSERT_TRUE(counted_mesh);
  EXPECT_EQ(counted_mesh->triangles.size(), 1146u);
  EXPECT_EQ(std::count_if(counted_mesh->triangles.begin(), counted_mesh->triangles.end(), [](const auto& t) { return (t.flags & 0x200u) != 0; }), 50);
  std::map<std::uint32_t, fo4::env::NavmeshGeometry> meshes;
  for (const auto* ref : env.winners_of(fo4::Signature::from_string("NAVM"))) {
    auto mesh = fo4::env::decode_navmesh(env, *ref);
    if (mesh) meshes.emplace(ref->record->form_key.local().value(), std::move(*mesh));
  }
  std::set<std::pair<std::uint32_t, std::size_t>> doors_without_bit10;
  std::size_t type0_unflagged = 0;
  for (const auto& [id, mesh] : meshes) {
    for (const auto& d : mesh.doors) {
      const auto triangle = static_cast<std::size_t>(d.triangle);
      ASSERT_LT(triangle, mesh.triangles.size());
      if ((mesh.triangles[triangle].flags & 0x400u) == 0) doors_without_bit10.emplace(id, triangle);
    }
    for (const auto& e : mesh.edges) {
      if (e.type != 0) continue;
      ASSERT_NE(env.winner(e.navmesh), nullptr);
      const auto destination = meshes.find(e.navmesh.local().value());
      const auto triangle = static_cast<std::size_t>(e.triangle);
      const bool flagged = destination != meshes.end() && triangle < destination->second.triangles.size() &&
                           ((destination->second.triangles[triangle].flags >> e.edge) & 1u) != 0;
      if (!flagged) ++type0_unflagged;
    }
  }
  EXPECT_EQ(type0_unflagged, 2u);
  EXPECT_EQ(doors_without_bit10.size(), 0u);
  const auto navi = env.winners_of(fo4::Signature::from_string("NAVI"));
  ASSERT_EQ(navi.size(), 1u);
  const auto paths = fo4::env::decode_navmesh_paths(env, *navi[0]);
  EXPECT_EQ(paths.paths.size(), 196u);
  EXPECT_EQ(paths.anchors.size(), 14u);
}
TEST(NavmeshCorpus, NonExtraEdgeSlotsShareTheirVertexPair) {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  if (!dir) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  const auto path = std::filesystem::path{dir} / "Fallout4.esm";
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "missing official master: " << path;
  const std::filesystem::path native_paths[] = {path}; const auto env = fo4::env::Environment::load(native_paths);
  std::size_t checked = 0, failures = 0, unlinked = 0;
  for (const auto* ref : env.winners_of(fo4::Signature::from_string("NAVM"))) {
    const auto mesh = fo4::env::decode_navmesh(env, *ref);
    if (!mesh) continue;
    for (const auto& tri : mesh->triangles) {
      for (std::size_t i = 0; i < 3; ++i) {
        if (((tri.flags >> i) & 1u) != 0 || ((tri.flags >> (16 + i)) & 1u) != 0) continue;
        const auto neighbour = tri.edges[i];
        if (neighbour == -1) { ++unlinked; continue; }  // invariant: -1 means no neighbour; bit 16 + i is not set on every such slot
        ++checked;
        if (neighbour < 0 || static_cast<std::size_t>(neighbour) >= mesh->triangles.size()) { ++failures; continue; }
        const auto& other = mesh->triangles[static_cast<std::size_t>(neighbour)].vertices;
        const auto a = tri.vertices[i], b = tri.vertices[(i + 1) % 3];
        if (std::find(other.begin(), other.end(), a) == other.end() || std::find(other.begin(), other.end(), b) == other.end()) { ++failures; }
      }
    }
  }
  RecordProperty("EDGE_SLOTS_CHECKED", static_cast<int>(checked));
  RecordProperty("EDGE_SLOTS_UNLINKED", static_cast<int>(unlinked));
  EXPECT_GT(checked, 0u);
  EXPECT_EQ(failures, 0u);
}
TEST(NavmeshCorpus, ExtraEdgeLinksNameAValidDestinationEdgeSlot) {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  if (!dir) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  const auto path = std::filesystem::path{dir} / "Fallout4.esm";
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "missing official master: " << path;
  const std::filesystem::path native_paths[] = {path}; const auto env = fo4::env::Environment::load(native_paths);
  std::size_t checked = 0, failures = 0;
  for (const auto* ref : env.winners_of(fo4::Signature::from_string("NAVM"))) {
    const auto mesh = fo4::env::decode_navmesh(env, *ref);
    if (!mesh) continue;
    for (const auto& link : mesh->edges) {
      const auto* destination_ref = env.winner(link.navmesh);
      if (destination_ref == nullptr) continue;
      const auto destination = fo4::env::decode_navmesh(env, *destination_ref);
      if (!destination) continue;
      ++checked;
      const bool in_range = link.triangle >= 0 && static_cast<std::size_t>(link.triangle) < destination->triangles.size();
      if (!in_range || link.edge >= 3) ++failures;
    }
  }
  RecordProperty("EXTRA_EDGE_LINKS_CHECKED", static_cast<int>(checked));
  EXPECT_GT(checked, 0u);
  EXPECT_EQ(failures, 0u);
}
TEST(NavmeshCorpus, LoadDoorLegsResolveToTheDestinationNavmesh) {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  if (!dir) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  const auto path = std::filesystem::path{dir} / "Fallout4.esm";
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "missing official master: " << path;
  const std::filesystem::path native_paths[] = {path}; const auto env = fo4::env::Environment::load(native_paths);
  std::size_t load_doors = 0, resolved = 0;
  for (const auto* ref : env.winners_of(fo4::Signature::from_string("REFR"))) {
    const auto placed = fo4::env::decode_placed_reference(env, *ref);
    if (!placed.teleport) continue;
    ++load_doors;
    const auto leg = fo4::env::teleport_leg(env, *ref, {false, false});
    if (!leg || !leg->navmesh) continue;
    ++resolved;
    EXPECT_GE(leg->triangle, 0);
    EXPECT_FALSE(leg->approach.has_value());
  }
  RecordProperty("LOAD_DOORS_RESOLVED", static_cast<int>(resolved));
  EXPECT_GT(load_doors, 0u);
  EXPECT_GT(resolved, 0u);
}
TEST(NavmeshCorpus, LockedReferencesDecodeToTheRequiresKeyVerdicts) {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  if (!dir) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  const auto path = std::filesystem::path{dir} / "Fallout4.esm";
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "missing official master: " << path;
  const std::filesystem::path native_paths[] = {path}; const auto env = fo4::env::Environment::load(native_paths);
  std::size_t requires_key = 0, null_key = 0;
  for (const auto* ref : env.winners_of(fo4::Signature::from_string("REFR"))) {
    const auto placed = fo4::env::decode_placed_reference(env, *ref);
    if (!placed.lock || placed.lock->level != fo4::env::k_lock_requires_key) continue;
    if (placed.lock->key.owner().empty()) {
      ++null_key;
      EXPECT_EQ(fo4::env::door_verdict(placed.lock, {true, false}), fo4::env::PathVerdict::unknown);
      EXPECT_EQ(fo4::env::door_verdict(placed.lock, {true, true}), fo4::env::PathVerdict::unknown);
      continue;
    }
    ++requires_key;
    EXPECT_EQ(fo4::env::door_verdict(placed.lock, {true, false}), fo4::env::PathVerdict::blocked);
    EXPECT_EQ(fo4::env::door_verdict(placed.lock, {true, true}), fo4::env::PathVerdict::needs_opening);
    EXPECT_EQ(fo4::env::door_verdict(placed.lock, {false, false}), fo4::env::PathVerdict::passable);
  }
  RecordProperty("REQUIRES_KEY_REFERENCES", static_cast<int>(requires_key));
  RecordProperty("REQUIRES_KEY_NULL_KEY_REFERENCES", static_cast<int>(null_key));
  EXPECT_GT(requires_key, 0u);
}
TEST(NavmeshWalkReal, WalkViewsMatchTheDecodedGeometryAndEveryLinkAndDoorResolves) {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  if (!dir) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  const auto path = std::filesystem::path{dir} / "Fallout4.esm";
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "missing official master: " << path;
  const std::filesystem::path native_paths[] = {path}; const auto env = fo4::env::Environment::load(native_paths);
  std::size_t meshes = 0, links = 0, doors = 0, skipped = 0, mismatches = 0, bad_links = 0, bad_doors = 0;
  for (const auto* ref : env.winners_of(fo4::Signature::from_string("NAVM"))) {
    const auto mesh = fo4::env::decode_navmesh(env, *ref);
    const auto view = fo4::env::build_walk_view(env, *ref, 0.1f);
    ASSERT_EQ(mesh.has_value(), view.has_value());
    if (!mesh) continue;
    ++meshes; skipped += view->skipped_triangles;
    if (view->vertices.size() != mesh->vertices.size() || view->triangles.size() != mesh->triangles.size() ||
        view->triangle_class.size() != mesh->triangles.size() || view->has_grid != !mesh->parent.world.owner().empty()) {
      ++mismatches;
      continue;
    }
    for (std::size_t i = 0; i < mesh->vertices.size(); ++i) {
      const auto& v = mesh->vertices[i];
      const auto& w = view->vertices[i];
      if (std::abs(w[0] - v[0] * fo4::env::k_walk_metres_per_unit) > 1e-3f || std::abs(w[1] - v[2] * fo4::env::k_walk_metres_per_unit) > 1e-3f ||
          std::abs(w[2] + v[1] * fo4::env::k_walk_metres_per_unit) > 1e-3f) {
        ++mismatches;
        break;
      }
    }
    for (std::size_t i = 0; i < mesh->triangles.size(); ++i) {
      for (const auto index : view->triangles[i]) if (index >= view->vertices.size()) ++mismatches;
      const bool dropped = view->triangles[i] == std::array<std::uint32_t, 3>{0, 0, 0};
      if (!dropped && view->triangle_class[i] != mesh->triangles[i].traversal) ++mismatches;
    }
    links += view->links.size();
    for (const auto& link : view->links) {
      if (link.source_triangle >= view->triangles.size()) { ++bad_links; continue; }
      const auto* destination_ref = env.winner(link.target_navmesh);
      const auto destination = destination_ref ? fo4::env::decode_navmesh(env, *destination_ref) : std::nullopt;
      if (!destination || link.target_triangle >= destination->triangles.size() || link.target_edge > 2) ++bad_links;
    }
    doors += view->doors.size();
    for (const auto& door : view->doors) {
      if (door.triangles.empty() || !std::is_sorted(door.triangles.begin(), door.triangles.end())) ++bad_doors;
      for (const auto triangle : door.triangles) if (triangle >= view->triangles.size()) ++bad_doors;
    }
  }
  RecordProperty("NAVMESHES_VIEWED", static_cast<int>(meshes));
  RecordProperty("WALK_LINKS", static_cast<int>(links));
  RecordProperty("WALK_DOORS", static_cast<int>(doors));
  RecordProperty("SKIPPED_TRIANGLES", static_cast<int>(skipped));
  EXPECT_GT(meshes, 0u);
  EXPECT_GT(links, 0u);
  EXPECT_GT(doors, 0u);
  EXPECT_EQ(mismatches, 0u);
  EXPECT_EQ(bad_links, 0u);
  EXPECT_EQ(bad_doors, 0u);
}
TEST(NavmeshWalkReal, EveryOfficialRaceYieldsAnAgentProfileWithTheLargeMaskOnlyWhenFlagged) {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  if (!dir) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  const auto path = std::filesystem::path{dir} / "Fallout4.esm";
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "missing official master: " << path;
  const std::filesystem::path native_paths[] = {path}; const auto env = fo4::env::Environment::load(native_paths);
  std::size_t races = 0, large = 0;
  for (const auto* ref : env.winners_of(fo4::Signature::from_string("RACE"))) {
    const auto profile = fo4::env::agent_profile(env, ref->record->form_key);
    ASSERT_TRUE(profile);
    ++races;
    if (profile->large) ++large;
    EXPECT_EQ(profile->forbidden_class, profile->large ? fo4::env::k_walk_class_large_forbidden : 0u);
    EXPECT_GT(profile->radius, 0.0f);
    EXPECT_GT(profile->height, profile->radius);
  }
  RecordProperty("RACES", static_cast<int>(races));
  RecordProperty("LARGE_PATHING_RACES", static_cast<int>(large));
  EXPECT_GT(races, 0u);
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, NavmeshReal, testing::ValuesIn(fo4::test::kOfficialMasters));
}
}  // namespace sec_test_navmesh_real

namespace sec_test_behavior_real {
namespace {
class BehaviorReal : public testing::TestWithParam<const char*> {};
TEST_P(BehaviorReal, EveryOfficialPackageCombatStyleAndIdleDecodesAndMasterIsByteIdentical) {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  if (!dir) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  record_game_build(detect_game_build(dir));
  const auto path = std::filesystem::path{dir} / GetParam();
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "missing official master: " << path;
  const std::filesystem::path native_paths[] = {path}; const auto env = fo4::env::Environment::load(native_paths);
  const auto name = path.string(); const char* paths[] = {name.c_str()}; radicle_env* abi = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &abi), RADICLE_STATUS_OK);
  const radicle_record** records = nullptr; std::size_t count = 0;
  ASSERT_EQ(radicle_env_plugin_records(abi, 0, &records, &count), RADICLE_STATUS_OK);
  const auto refs = env.plugin_records(0); ASSERT_EQ(count, refs.size()); std::map<std::string, int> totals, pack_types;
  std::map<std::string, std::string> pack_examples; int pack_templates = 0;
  std::map<std::string, int> leaf_counts; int pack_procedures = 0, pack_procedures_decoded = 0, leaf_input_mismatches = 0,
      pkcu_input_mismatches = 0, pldt_records = 0, pldt_nonzero_padding = 0;
  for (std::size_t i = 0; i < count; ++i) {
    const auto type = refs[i]->record->header.signature.to_string();
    if (type != "PACK" && type != "CSTY" && type != "IDLE") continue;
    SCOPED_TRACE(refs[i]->record->form_key.to_string()); ++totals[type];
    if (type == "PACK") {
      fo4::env::Package package; EXPECT_NO_THROW(package = fo4::env::decode_package(env, *refs[i])); const radicle_package_info* value = nullptr;
      EXPECT_EQ(radicle_package_decode(abi, records[i], &value), RADICLE_STATUS_OK); radicle_package_free(value);
      const auto slice = package.data ? "PACK_TYPE_" + std::to_string(package.data->type) : std::string{"PACK_TYPE_none"};
      ++pack_types[slice];
      if (package.counter && package.counter->template_package != fo4::FormKey{}) ++pack_templates;
      if (!package.locations.empty() || !package.targets.empty()) pack_examples.try_emplace(slice, refs[i]->record->form_key.to_string());
      const auto tree = fo4::env::decode_package_procedure(*refs[i]->record);
      EXPECT_TRUE(tree.decoded); ++pack_procedures; if (tree.decoded) ++pack_procedures_decoded;
      for (const auto& node : tree.nodes) {
        if (node.kind != fo4::env::PackageProcedureKind::leaf) continue;
        ++leaf_counts[node.name];
        const auto expected = fo4::env::expected_input_count(node.name);
        if (expected && *expected != tree.inputs.size()) ++leaf_input_mismatches;
      }
      if (tree.decoded && package.counter && package.counter->input_count != tree.inputs.size()) ++pkcu_input_mismatches;
      const radicle_package_procedure_tree* procedure = nullptr;
      EXPECT_EQ(radicle_package_procedure_decode(abi, records[i], &procedure), RADICLE_STATUS_OK); radicle_package_procedure_free(procedure);
      for (const auto& sub : refs[i]->record->subrecords) {
        if (sub.signature.view() != "PLDT") continue;
        ++pldt_records;
        if (sub.data.size() >= 4 && (sub.data[1] != std::byte{0} || sub.data[2] != std::byte{0} || sub.data[3] != std::byte{0})) ++pldt_nonzero_padding;
      }
    } else if (type == "CSTY") {
      EXPECT_NO_THROW(fo4::env::decode_combat_style(env, *refs[i])); radicle_combat_style_info value{};
      EXPECT_EQ(radicle_combat_style_get_info(abi, records[i], &value), RADICLE_STATUS_OK);
    } else {
      EXPECT_NO_THROW(fo4::env::decode_idle(env, *refs[i])); const radicle_idle_info* value = nullptr;
      EXPECT_EQ(radicle_idle_decode(abi, records[i], &value), RADICLE_STATUS_OK); radicle_idle_free(value);
    }
  }
  radicle_free_record_array(records); radicle_env_destroy(abi);
  for (const auto& [type, total] : totals) RecordProperty(type, total);
  for (const auto& [slice, pack_count] : pack_types) RecordProperty(slice, pack_count);
  for (const auto& [slice, example] : pack_examples) RecordProperty(slice + "_example", example);
  RecordProperty("PACK_template_packages", pack_templates);
  for (const auto& [leaf, leaf_count] : leaf_counts) RecordProperty("PACK_LEAF_" + leaf, leaf_count);
  RecordProperty("PACK_procedure_total", pack_procedures); RecordProperty("PACK_procedure_decoded", pack_procedures_decoded);
  RecordProperty("PACK_LEAF_INPUT_COUNT_MISMATCH", leaf_input_mismatches); RecordProperty("PACK_PKCU_INPUT_COUNT_MISMATCH", pkcu_input_mismatches);
  RecordProperty("PLDT_records", pldt_records); RecordProperty("PLDT_nonzero_padding", pldt_nonzero_padding);
  EXPECT_EQ(pldt_nonzero_padding, 0);
  const auto bytes = fo4::write_plugin(env.plugin(0)); const auto original = fo4::plugin_original_bytes(env.plugin(0));
  ASSERT_EQ(bytes.size(), original.size()); EXPECT_EQ(std::memcmp(bytes.data(), original.data(), bytes.size()), 0);
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, BehaviorReal, testing::ValuesIn(fo4::test::kOfficialMasters));
}
}  // namespace sec_test_behavior_real
