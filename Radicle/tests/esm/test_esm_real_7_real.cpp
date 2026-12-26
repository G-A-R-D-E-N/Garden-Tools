#include "esm_test_helpers.hpp"
#include "previs_test_includes.hpp"
#include "fo4/c_api_dialogue.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_records.h"
#include "fo4/environment/base_records.hpp"
#include "fo4/environment/placed.hpp"
#include "fo4/environment/gameplay_systems.hpp"
#include "fo4/forms/proj_expl_hazd.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/field_address.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/schema/preflight.hpp"
#include "fo4/schema/record_constraints.hpp"
#include "fo4/text/encoding.hpp"
#include "official_masters.hpp"
#include "real_sample_plugin.hpp"
#include <bit>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <type_traits>

namespace sec_test_water_real {
using fo4::test::esm::sig; using fo4::test::esm::Bytes;
namespace {
class WaterRealData : public testing::TestWithParam<const char*> {
protected:
  void SetUp() override {
    const auto* dir = ::fo4::test::fo4_data_dir_cstr();
    if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
    path_ = std::filesystem::path{dir} / GetParam();
    if (!std::filesystem::exists(path_)) GTEST_SKIP() << "missing official master: " << path_;
    build_ = detect_game_build(dir);
    record_game_build(build_);
  }
  std::filesystem::path path_;
  GameBuild build_ = game_build_from_version("");
};
TEST_P(WaterRealData, DecodesEveryWaterAndPreservesMasterBytes) {
  const std::filesystem::path paths[] = {path_};
  const auto env = fo4::env::Environment::load(paths);
  std::size_t seen = 0;
  std::map<std::size_t, int> sizes;
  std::map<std::string, int> populated{{"DNAM", 0}, {"NAM0", 0}, {"NAM1", 0}, {"NAM2", 0}, {"NAM3", 0}, {"NAM4", 0}};
  const auto nonzero = [](const auto& vec) {
    return vec && std::any_of(vec->begin(), vec->end(), [](float x) { return x != 0.0f; });
  };
  for (const auto* ref : env.plugin_records(0)) {
    if (ref->record->header.signature != fo4::Signature::from_string("WATR")) continue;
    SCOPED_TRACE(ref->record->form_key.to_string());
    const auto water = fo4::env::decode_water(env, *ref);
    EXPECT_TRUE(water.visual.has_value());
    if (water.visual) ++populated["DNAM"];
    if (nonzero(water.linear_velocity)) ++populated["NAM0"];
    if (nonzero(water.angular_velocity)) ++populated["NAM1"];
    for (std::size_t i = 0; i < water.noise_textures.size(); ++i) {
      if (water.noise_textures[i] && !water.noise_textures[i]->empty()) ++populated["NAM" + std::to_string(i + 2)];
    }
    for (const auto& sub : ref->record->subrecords) { if (sub.signature == fo4::Signature::from_string("DNAM")) ++sizes[sub.data.size()]; }
    ++seen;
  }
  RecordProperty("WATR", static_cast<int>(seen));
  for (const auto& [size, count] : sizes) RecordProperty("DNAM_" + std::to_string(size), count);
  for (const auto& [name, count] : populated) RecordProperty("populated_" + name, count);
  const auto& plugin = env.plugin(0);
  const auto bytes = fo4::write_plugin(plugin);
  const auto original = fo4::plugin_original_bytes(plugin);
  ASSERT_EQ(bytes.size(), original.size());
  EXPECT_EQ(std::memcmp(bytes.data(), original.data(), bytes.size()), 0);
}
TEST_P(WaterRealData, CApiExposesEveryWater) {
  const auto utf8 = path_.u8string();
  const std::string path{utf8.begin(), utf8.end()};
  const char* paths[] = {path.c_str()};
  radicle_env* loaded = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &loaded), RADICLE_STATUS_OK) << radicle_last_error();
  const std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)> env{loaded, radicle_env_destroy};
  const radicle_record** records = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_env_winners_of(env.get(), "WATR", &records, &count), RADICLE_STATUS_OK);
  const std::unique_ptr<const radicle_record*, decltype(&radicle_free_record_array)> array{
      records, radicle_free_record_array};
  for (std::size_t i = 0; i < count; ++i) {
    radicle_record_info record{};
    ASSERT_EQ(radicle_record_get_info(env.get(), records[i], &record), RADICLE_STATUS_OK);
    SCOPED_TRACE(std::to_string(record.local_id));
    radicle_water_info water{};
    ASSERT_EQ(radicle_water_get_info(env.get(), records[i], &water), RADICLE_STATUS_OK) << radicle_last_error();
    EXPECT_EQ(water.has_visual, 1);
  }
  RecordProperty("WATR", static_cast<int>(count));
}
TEST_P(WaterRealData, MasterHasExpectedWaterCountAndDnamSizes) {
  const std::map<std::string, std::size_t> expected{
      {"Fallout4.esm", 42},      {"DLCCoast.esm", 2},       {"DLCNukaWorld.esm", 3}, {"DLCRobot.esm", 0},
      {"DLCworkshop01.esm", 0}, {"DLCworkshop02.esm", 0}, {"DLCworkshop03.esm", 0}};
  auto plugin = fo4::read_plugin_file(path_);
  std::size_t count = 0;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature != fo4::Signature::from_string("WATR")) { return; }
    ++count;
    SCOPED_TRACE(record.form_key.to_string());
    for (const auto& sub : record.subrecords) {
      if (sub.signature != fo4::Signature::from_string("DNAM")) { continue; }
      EXPECT_TRUE(sub.data.size() == 188 || sub.data.size() == 201) << sub.data.size();
    }
  });
  RecordProperty("WATR_master", static_cast<int>(count));
  if (exact_counts_known(build_)) { EXPECT_EQ(count, expected.at(GetParam())); }
}
INSTANTIATE_TEST_SUITE_P( OfficialMasters, WaterRealData, testing::ValuesIn(fo4::test::kOfficialMasters));
const fo4::Signature k_watr = fo4::Signature::from_string("WATR");
using fo4::test::snapshot;
using fo4::test::subs_of;
const std::map<std::string, fo4::FormKey>& base_targets(const std::filesystem::path& data) {
  static const auto targets = [&] {
    std::map<std::string, fo4::FormKey> out;
    const auto base = fo4::read_plugin_file(data / "Fallout4.esm");
    fo4::visit_records(base, [&](const fo4::Record& record) {
      const auto type = record.header.signature.to_string();
      if ((type == "MATT" || type == "SNDR" || type == "SPEL" || type == "IMGS") && !out.count(type)) { out[type] = record.form_key; }
    });
    return out;
  }();
  return targets;
}
fo4::Plugin water_sample(const std::filesystem::path& path) {
  std::set<fo4::FormKey> anchors;
  for (const auto& [type, key] : base_targets(path.parent_path())) { anchors.insert(key); }
  return fo4::test::make_sample(fo4::read_plugin_file(path), [&](const fo4::Record& record) {
    return record.header.signature == k_watr || anchors.count(record.form_key) > 0;
  }, 100);
}
TEST_P(WaterRealData, EveryOfficialWaterIsListedInXEditOrderAndPreflightClean) {
  auto plugin = fo4::read_plugin_file(path_);
  const auto rules = fo4::schema::authoring_subrecords(*fo4::schema::record_authoring_constraint(k_watr));
  int seen = 0;
  std::vector<std::string> violators;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature != k_watr) { return; }
    ++seen;
    std::size_t last = 0;
    for (const auto& sub : record.subrecords) {
      const auto rule = std::find_if(rules.begin(), rules.end(), [&](const auto& item) { return item.signature == sub.signature; });
      EXPECT_NE(rule, rules.end()) << record.form_key.to_string() << ' ' << sub.signature.to_string();
      if (rule == rules.end()) { continue; }
      const auto index = static_cast<std::size_t>(rule - rules.begin());
      EXPECT_GE(index, last) << record.form_key.to_string() << ' ' << sub.signature.to_string();
      last = index;
    }
    for (const auto& issue : fo4::schema::preflight_authoring_record(plugin, record.form_key)) {
      if (issue.severity == fo4::schema::PreflightSeverity::error) { violators.push_back(record.form_key.to_string() + ' ' + issue.path); }
    }
    for (const auto& issue : fo4::schema::preflight_record(record)) {
      EXPECT_NE(issue.severity, fo4::schema::PreflightSeverity::error) << record.form_key.to_string() << ' ' << issue.path << ' ' << issue.message;
    }
  });
  EXPECT_TRUE(violators.empty()) << (violators.empty() ? std::string{} : violators.front());
  RecordProperty("WATR", seen);
  RecordProperty("order_violations", static_cast<int>(violators.size()));
}
TEST_P(WaterRealData, EveryScalarAndStringPathEditsWithoutTouchingOtherBytes) {
  auto plugin = water_sample(path_);
  fo4::assign_record_form_keys(plugin);
  const auto original = plugin;
  const auto before = snapshot(plugin);
  std::map<fo4::FormKey, std::vector<Bytes>> expected;
  int edits = 0, refusals = 0;
  fo4::visit_records(original, [&](const fo4::Record& record) {
    if (record.header.signature != k_watr) { return; }
    auto& want = expected[record.form_key];
    for (const auto& sub : record.subrecords) { want.push_back(sub.data); }
    for (const auto& field : fo4::schema::scalar_fields(k_watr)) {
      SCOPED_TRACE(record.form_key.to_string() + ' ' + std::string(field.path));
      const auto slots = fo4::schema::resolve_field_slots(record, fo4::schema::scalar_field_shape(field.scalar), field.scalar.address);
      const auto is_string = field.scalar.storage == fo4::schema::ScalarStorage::zstring;
      if (slots.slots.empty()) {
        const auto status = is_string ? fo4::set_record_string(plugin, record.form_key, field, 0, "x")
                                      : fo4::set_record_scalar(plugin, record.form_key, field, 0, "1");
        EXPECT_EQ(status, fo4::ScalarMutationStatus::subrecord_missing);
        continue;
      }
      ASSERT_EQ(slots.slots.size(), 1u);
      const auto& slot = slots.slots[0];
      if (!slot.valid || slot.misfit) {
        EXPECT_EQ(fo4::set_record_scalar(plugin, record.form_key, field, 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
        ++refusals;
        continue;
      }
      if (is_string) {
        if (plugin.header.tes4_flags.is_localized() && fo4::schema::is_localized_field(k_watr, field.scalar.subrecord)) {
          EXPECT_THROW(fo4::set_record_string(plugin, record.form_key, field, 0, "x"), fo4::schema::ScalarError);
          ++refusals;
          continue;
        }
        ASSERT_EQ(fo4::set_record_string(plugin, record.form_key, field, 0, "radicle\\edit.dds"), fo4::ScalarMutationStatus::updated);
        const std::string_view stored{"radicle\\edit.dds"};
        Bytes text(reinterpret_cast<const std::byte*>(stored.data()), reinterpret_cast<const std::byte*>(stored.data()) + stored.size());
        text.push_back(std::byte{0});
        want[slot.subrecord] = text;
      } else {
        const auto existing = fo4::schema::scalar_slot_bytes(record.subrecords[slot.subrecord].data, slot, field.scalar);
        const std::string value = fo4::schema::encode_scalar("1", field.scalar) == Bytes(existing.begin(), existing.end()) ? "0" : "1";
        ASSERT_EQ(fo4::set_record_scalar(plugin, record.form_key, field, 0, value), fo4::ScalarMutationStatus::updated);
        const auto bytes = fo4::schema::encode_scalar(value, field.scalar);
        std::copy(bytes.begin(), bytes.end(), want[slot.subrecord].begin() + static_cast<std::ptrdiff_t>(slot.offset));
      }
      ++edits;
    }
  });
  auto reread = fo4::read_plugin(fo4::write_plugin(plugin), path_);
  fo4::assign_record_form_keys(reread);
  for (const auto& [key, want] : expected) {
    SCOPED_TRACE(key.to_string());
    const auto* after = fo4::find_record(reread, key);
    const auto* start = fo4::find_record(original, key);
    ASSERT_NE(after, nullptr);
    ASSERT_EQ(after->subrecords.size(), want.size());
    for (std::size_t i = 0; i < want.size(); ++i) {
      EXPECT_EQ(after->subrecords[i].signature, start->subrecords[i].signature);
      EXPECT_EQ(after->subrecords[i].data, want[i]) << start->subrecords[i].signature.to_string();
    }
  }
  for (const auto& [record, bytes] : snapshot(reread)) {
    if (!expected.count(record)) { EXPECT_EQ(before.at(record), bytes) << record.to_string(); }
  }
  RecordProperty("records", static_cast<int>(expected.size()));
  RecordProperty("edits", edits);
  RecordProperty("refusals", refusals);
}
TEST_P(WaterRealData, LinksAndOptionalSubrecordsEditAndKeepEveryOtherRecordByteIdentical) {
  const auto& pick = base_targets(path_.parent_path());
  ASSERT_EQ(pick.size(), 4u);
  auto plugin = water_sample(path_);
  fo4::assign_record_form_keys(plugin);
  const auto original = snapshot(plugin);
  const auto field = [](const char* name) { return *fo4::schema::formlink_field_descriptor(name); };
  const auto changed = [](fo4::FormLinkFieldMutationStatus status) {
    return status == fo4::FormLinkFieldMutationStatus::updated || status == fo4::FormLinkFieldMutationStatus::unchanged;
  };
  std::vector<fo4::FormKey> targets;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature == k_watr) { targets.push_back(record.form_key); }
  });
  int edits = 0, added = 0;
  const std::pair<const char*, const char*> links[] = {
      {"WATR\\MaterialUnused", "MATT"}, {"WATR\\ConsumeSpell", "SPEL"}, {"WATR\\ContactSpell", "SPEL"}, {"WATR\\ImageSpace", "IMGS"}};
  for (const auto& record : targets) {
    SCOPED_TRACE(record.to_string());
    for (const auto& [path, type] : links) {
      const auto present = *fo4::record_field_count(plugin, record, path) == 1u;
      const auto status = fo4::set_record_formlink_field(plugin, record, field(path), 0, pick.at(type));
      if (present) {
        EXPECT_TRUE(changed(status)) << path;
        ++edits;
      } else { EXPECT_EQ(status, fo4::FormLinkFieldMutationStatus::subrecord_missing) << path; }
    }
    if (*fo4::record_field_count(plugin, record, "WATR\\OpenSound") == 1u) {
      EXPECT_TRUE(changed(fo4::set_record_formlink_field(plugin, record, field("WATR\\OpenSound"), 0, fo4::FormKey{})));
      ASSERT_EQ(fo4::remove_record_subrecord(plugin, record, sig("SNAM"), 0), fo4::SubrecordRemoveStatus::removed);
    }
    ASSERT_EQ(fo4::add_record_subrecord(plugin, record, sig("SNAM")), fo4::SubrecordAddStatus::added);
    ASSERT_EQ(fo4::set_record_formlink_field(plugin, record, field("WATR\\OpenSound"), 0, pick.at("SNDR")), fo4::FormLinkFieldMutationStatus::updated);
    ++added;
    EXPECT_EQ(fo4::add_record_subrecord(plugin, record, sig("GNAM")), fo4::SubrecordAddStatus::already_present);
    EXPECT_EQ(fo4::remove_record_subrecord(plugin, record, sig("DNAM"), 0), fo4::SubrecordRemoveStatus::below_minimum);
    EXPECT_EQ(fo4::remove_record_subrecord(plugin, record, sig("FNAM"), 0), fo4::SubrecordRemoveStatus::below_minimum);
    if (fo4::record_field_count(plugin, record, "WATR\\Name").value_or(0) == 0) {
      EXPECT_EQ(fo4::add_record_subrecord(plugin, record, sig("FULL")), fo4::SubrecordAddStatus::no_default);
    }
  }
  auto reread = fo4::read_plugin(fo4::write_plugin(plugin), path_);
  fo4::assign_record_form_keys(reread);
  const auto after = snapshot(reread);
  const std::set<fo4::FormKey> touched(targets.begin(), targets.end());
  for (const auto& [record, data] : original) {
    if (touched.count(record)) { continue; }
    ASSERT_TRUE(after.count(record)) << record.to_string();
    EXPECT_EQ(after.at(record), data) << record.to_string();
  }
  const std::filesystem::path paths[] = {path_};
  const auto env = fo4::env::Environment::load(paths);
  const auto image = fo4::schema::formlink_field_descriptor("WATR\\ImageSpace");
  const auto sound = fo4::schema::formlink_field_descriptor("WATR\\OpenSound");
  ASSERT_TRUE(image.has_value() && sound.has_value());
  for (const auto& record : targets) {
    SCOPED_TRACE(record.to_string());
    EXPECT_EQ(subs_of(reread, record), subs_of(plugin, record));
    for (const auto& issue : fo4::schema::preflight_authoring_record(reread, record)) {
      EXPECT_NE(issue.severity, fo4::schema::PreflightSeverity::error) << issue.path;
    }
    const auto* stored = fo4::find_record(reread, record);
    EXPECT_TRUE(fo4::env::decode_water(env, fo4::env::RecordRef{0, stored}).visual.has_value());
    EXPECT_EQ(fo4::set_record_formlink_field(reread, record, *image, 0, pick.at("IMGS")), fo4::FormLinkFieldMutationStatus::unchanged);
    EXPECT_EQ(fo4::set_record_formlink_field(reread, record, *sound, 0, pick.at("SNDR")), fo4::FormLinkFieldMutationStatus::unchanged);
  }
  RecordProperty("link_edits", edits);
  RecordProperty("subrecords_added", added);
  RecordProperty("records_edited", static_cast<int>(targets.size()));
}
}
}  // namespace sec_test_water_real

namespace sec_test_behavior_writer_real {
using fo4::test::esm::sig; using fo4::test::esm::Bytes;
namespace {
bool behavior(fo4::Signature type) { return type == sig("PACK") || type == sig("CSTY") || type == sig("IDLE"); }
class BehaviorWriterReal : public testing::TestWithParam<const char*> {};
TEST_P(BehaviorWriterReal, EveryOfficialRecordHasOrderedKnownSectionsAndValidWriterShapes) {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  if (!dir) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  record_game_build(detect_game_build(dir));
  const auto path = std::filesystem::path{dir} / GetParam();
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "missing official master";
  auto plugin = fo4::read_plugin_file(path);
  std::map<std::string, int> totals;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (!behavior(record.header.signature)) return;
    SCOPED_TRACE(record.form_key.to_string());
    ++totals[record.header.signature.to_string()];
    for (const auto& issue : fo4::schema::preflight_record(record)) {
      EXPECT_NE(issue.severity, fo4::schema::PreflightSeverity::error) << issue.path << ' ' << issue.message;
    }
    const auto rules = fo4::schema::authoring_subrecords(*fo4::schema::record_authoring_constraint(record.header.signature));
    std::size_t last_rule = 0;
    for (std::size_t rank = 0; rank < rules.size(); ++rank) {
      const auto count = static_cast<std::size_t>(std::count_if(record.subrecords.begin(),record.subrecords.end(),
        [&](const fo4::Subrecord& sub) { return sub.signature == rules[rank].signature; }));
      EXPECT_GE(count,rules[rank].minimum); EXPECT_LE(count,rules[rank].maximum);
    }
    for (const auto& sub : record.subrecords) {
      for (std::size_t rank = 0; rank < rules.size(); ++rank) {
        if (sub.signature != rules[rank].signature) continue;
        EXPECT_GE(rank,last_rule); last_rule = rank;
      }
    }
    if (record.header.signature == sig("PACK")) {
      const auto idle_slots = fo4::behavior_field_candidates(record, sig("INAM"), false);
      ASSERT_TRUE(idle_slots); EXPECT_EQ(idle_slots->size(), 3u);
      const std::vector<std::string> prefix{"EDID","VMAD","PKDT","PSDT","IDLF","IDLC","IDLT","IDLA","IDLB","CNAM","QNAM","PKCU"};
      std::size_t last = 0;
      for (const auto& sub : record.subrecords) {
        const auto tag = sub.signature.to_string();
        const auto found = std::find(prefix.begin(), prefix.end(), tag);
        if (found == prefix.end()) continue;
        const auto rank = static_cast<std::size_t>(found - prefix.begin());
        EXPECT_GE(rank, last); last = rank;
        if (tag == "PKCU") break;
      }
      for (const auto& sub : record.subrecords) {
        if (sub.signature == sig("PLDT") || sub.signature == sig("PTDA")) { EXPECT_TRUE(fo4::behavior_field_payload_valid(record, sub)); }
      }
    }
    if (record.header.signature == sig("IDLE")) {
      bool body = false;
      for (const auto& sub : record.subrecords) {
        const auto tag = sub.signature.to_string();
        if (tag == "DNAM" || tag == "ENAM" || tag == "ANAM") body = true;
        if (tag == "CTDA" || tag == "CIS1" || tag == "CIS2") { EXPECT_FALSE(body); }
      }
    }
  });
  for (const auto& [type, count] : totals) RecordProperty(type, count);
}
TEST_P(BehaviorWriterReal, CappedMutationSweepReparsesAndPreservesEveryUntouchedRecordAndPayloadByte) {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  if (!dir) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  record_game_build(detect_game_build(dir));
  const auto path = std::filesystem::path{dir} / GetParam();
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "missing official master";
  auto plugin = fo4::read_plugin_file(path);
  const auto original = plugin;
  std::map<std::string, int> counts;
  std::map<fo4::FormKey, std::vector<Bytes>> expected;
  std::set<std::string> paths;
  int edits = 0;
  fo4::visit_records(original, [&](const fo4::Record& record) {
    if (!behavior(record.header.signature) || counts[record.header.signature.to_string()]++ >= 12) return;
    auto& want = expected[record.form_key];
    for (const auto& sub : record.subrecords) want.push_back(sub.data);
    for (const auto& field : fo4::schema::scalar_fields(record.header.signature)) {
      SCOPED_TRACE(record.form_key.to_string() + ' ' + std::string(field.path));
      const auto slots = fo4::schema::resolve_field_slots(record, fo4::schema::scalar_field_shape(field.scalar), field.scalar.address);
      std::set<std::size_t> picks;
      if (!slots.slots.empty()) picks = {0, slots.slots.size()-1};
      for (const auto index : picks) {
        const auto& slot = slots.slots[index];
        if (!slot.valid) continue;
        const bool string = field.scalar.storage == fo4::schema::ScalarStorage::zstring;
        const auto existing = fo4::schema::scalar_slot_bytes(record.subrecords[slot.subrecord].data, slot, field.scalar);
        const auto value = string ? "radicle_edit" : fo4::schema::encode_scalar("1", field.scalar) == Bytes(existing.begin(),existing.end()) ? "0" : "1";
        const auto status = string ? fo4::set_record_string(plugin,record.form_key,field,index,value)
                                   : fo4::set_record_scalar(plugin,record.form_key,field,index,value);
        ASSERT_EQ(status,fo4::ScalarMutationStatus::updated);
        const auto encoded = fo4::schema::encode_scalar(value,field.scalar);
        if (string) want[slot.subrecord] = encoded;
        else std::copy(encoded.begin(),encoded.end(),want[slot.subrecord].begin()+static_cast<std::ptrdiff_t>(slot.offset));
        paths.emplace(field.path); ++edits;
      }
    }
    for (const auto& field : fo4::schema::formlink_fields(record.header.signature)) {
      if (!field.nullable) continue;
      const fo4::schema::FieldShape shape{field.subrecord,field.offset,4,0,false};
      const auto slots = fo4::schema::resolve_field_slots(record,shape,field.address);
      for (std::size_t index = 0; index < slots.slots.size(); ++index) {
        const auto& slot = slots.slots[index];
        if (!slot.valid) continue;
        const auto status = fo4::set_record_formlink_field(plugin,record.form_key,field,index,{});
        EXPECT_TRUE(status == fo4::FormLinkFieldMutationStatus::updated || status == fo4::FormLinkFieldMutationStatus::unchanged);
        std::fill_n(want[slot.subrecord].begin()+static_cast<std::ptrdiff_t>(slot.offset),4,std::byte{0});
        paths.emplace(field.path); ++edits;
      }
    }
  });
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin),path);
  std::map<fo4::FormKey,const fo4::Record*> reparsed;
  fo4::visit_records(reread,[&](const fo4::Record& record) {
    if (record.header.signature != sig("TES4")) reparsed.emplace(record.form_key,&record);
  });
  int unchanged = 0;
  fo4::visit_records(original,[&](const fo4::Record& before) {
    if (before.header.signature == sig("TES4")) return;
    const auto match = reparsed.find(before.form_key);
    ASSERT_NE(match,reparsed.end());
    const auto* after = match->second;
    const auto found = expected.find(before.form_key);
    if (found == expected.end()) {
      EXPECT_EQ(fo4::test::record_original_bytes(original,before),fo4::test::record_original_bytes(reread,*after));
      ++unchanged; return;
    }
    ASSERT_EQ(after->subrecords.size(),found->second.size());
    for (std::size_t i = 0; i < after->subrecords.size(); ++i) {
      EXPECT_EQ(after->subrecords[i].signature,before.subrecords[i].signature);
      EXPECT_EQ(after->subrecords[i].data,found->second[i]);
    }
  });
  RecordProperty("edited_records",static_cast<int>(expected.size()));
  RecordProperty("edits",edits); RecordProperty("paths",static_cast<int>(paths.size()));
  RecordProperty("untouched_records",unchanged);
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters,BehaviorWriterReal, testing::ValuesIn(fo4::test::kOfficialMasters));
}
}  // namespace sec_test_behavior_writer_real

namespace sec_test_dialogue_real {
namespace {
class DialogueReal : public testing::TestWithParam<const char*> {};
template <typename T> void optional_value(const std::optional<T>& native, std::int32_t has, T value) {
  EXPECT_EQ(has, native.has_value() ? 1 : 0);
  if (!native) { return; }
  if constexpr (std::is_same_v<T, float>) {
    EXPECT_EQ(std::bit_cast<std::uint32_t>(value), std::bit_cast<std::uint32_t>(*native));
  } else { EXPECT_EQ(value, *native); }
}
void key(const std::optional<fo4::FormKey>& native, radicle_form_key value) {
  const bool present = native && !native->owner().empty();
  ASSERT_EQ(value.plugin != nullptr, present);
  if (present) {
    EXPECT_EQ(fo4::PluginKey::from_filename(value.plugin), native->owner());
    EXPECT_EQ(value.local_id, native->local().value());
  } else { EXPECT_EQ(value.local_id, 0u); }
}
void text(const std::optional<std::string_view>& native, const char* value) {
  ASSERT_EQ(value != nullptr, native.has_value());
  if (native) { EXPECT_EQ(value, fo4::text::windows1252_to_utf8(*native)); }
}
void name(const fo4::env::RecordName& native, const radicle_dialogue_text& value) {
  EXPECT_EQ(value.kind, static_cast<radicle_name_kind>(native.kind));
  EXPECT_EQ(value.string_id, native.string_id);
  text(native.kind == fo4::env::NameKind::inline_text ? std::optional{native.text} : std::nullopt, value.text);
}
void conditions(const std::vector<fo4::CtdaCondition>& native, const radicle_dialogue_condition* values, std::size_t count) {
  ASSERT_EQ(count, native.size());
  for (std::size_t i = 0; i < count; ++i) {
    SCOPED_TRACE("condition=" + std::to_string(i));
    const auto& n = native[i];
    const auto& v = values[i];
    EXPECT_EQ(v.flags_byte, n.flags_byte);
    EXPECT_EQ(v.comparison_raw, n.comparison_raw);
    EXPECT_EQ(v.function, n.function);
    EXPECT_EQ(v.unknown2, n.unknown2);
    EXPECT_EQ(v.param1, n.param1);
    EXPECT_EQ(v.param2, n.param2);
    EXPECT_EQ(v.run_on, n.run_on);
    EXPECT_EQ(v.reference, n.reference);
    EXPECT_EQ(v.unknown3, n.unknown3);
    text(n.parameter1_string ? std::optional<std::string_view>{*n.parameter1_string} : std::nullopt, v.parameter1_string);
    text(n.parameter2_string ? std::optional<std::string_view>{*n.parameter2_string} : std::nullopt, v.parameter2_string);
  }
}
void topic(const fo4::env::DialogueTopic& n, const radicle_dialogue_topic_info& v) {
  EXPECT_EQ(v.has_data, n.data.has_value() ? 1 : 0);
  if (n.data) {
    EXPECT_EQ(v.flags, n.data->flags);
    EXPECT_EQ(v.category, n.data->category);
    EXPECT_EQ(v.subtype, n.data->subtype);
  }
  optional_value(n.priority, v.has_priority, v.priority);
  optional_value(n.info_count, v.has_info_count, v.info_count);
  EXPECT_EQ(v.has_subtype_name, n.subtype_name.has_value() ? 1 : 0);
  if (n.subtype_name) { EXPECT_EQ(std::memcmp(v.subtype_name, n.subtype_name->data(), 4), 0); }
  key(n.branch, v.branch);
  key(n.quest, v.quest);
  key(n.keyword, v.keyword);
}
void info(const fo4::env::DialogueInfo& n, const radicle_dialogue_info& v) {
  EXPECT_EQ(v.has_data, n.data.has_value() ? 1 : 0);
  if (n.data) {
    EXPECT_EQ(v.flags, (*n.data)[0]);
    EXPECT_EQ(v.reset_time_encoded, (*n.data)[1]);
  }
  optional_value(n.reset_hours(), v.has_reset_hours, v.reset_hours);
  key(n.previous_topic, v.previous_topic);
  key(n.previous_info, v.previous_info);
  key(n.shared_info, v.shared_info);
  key(n.info_group, v.info_group);
  key(n.speaker, v.speaker);
  key(n.start_scene, v.start_scene);
  name(n.prompt, v.prompt);
  ASSERT_EQ(v.response_count, n.responses.size());
  for (std::size_t i = 0; i < v.response_count; ++i) {
    SCOPED_TRACE("response=" + std::to_string(i));
    const auto& a = n.responses[i];
    const auto& b = v.responses[i];
    key(a.emotion, b.emotion);
    key(a.sound, b.sound);
    EXPECT_EQ(b.number, a.number);
    EXPECT_EQ(b.unknown, a.unknown);
    EXPECT_EQ(b.interrupt_percent, a.interrupt_percent);
    EXPECT_EQ(b.camera_target_alias, a.camera_target_alias);
    EXPECT_EQ(b.camera_location_alias, a.camera_location_alias);
    name(a.text, b.text);
    key(a.speaker_idle, b.speaker_idle);
    key(a.listener_idle, b.listener_idle);
  }
  conditions(n.conditions, v.conditions, v.condition_count);
}
void scene(const fo4::env::Scene& n, const radicle_scene_info& v) {
  optional_value(n.flags, v.has_flags, v.flags);
  key(n.parent_quest, v.parent_quest);
  ASSERT_EQ(v.phase_count, n.phases.size());
  for (std::size_t i = 0; i < v.phase_count; ++i) {
    SCOPED_TRACE("phase=" + std::to_string(i));
    const auto& a = n.phases[i];
    const auto& b = v.phases[i];
    text(a.name, b.name);
    optional_value(a.editor_width, b.has_editor_width, b.editor_width);
    optional_value(a.flags, b.has_flags, b.flags);
    EXPECT_EQ(b.has_quest_stages, a.quest_stages.has_value() ? 1 : 0);
    if (a.quest_stages) {
      EXPECT_EQ(b.start_quest_stage, (*a.quest_stages)[0]);
      EXPECT_EQ(b.completion_quest_stage, (*a.quest_stages)[1]);
    }
    conditions(a.start_conditions, b.start_conditions, b.start_condition_count);
    conditions(a.completion_conditions, b.completion_conditions, b.completion_condition_count);
  }
  ASSERT_EQ(v.actor_count, n.actors.size());
  for (std::size_t i = 0; i < v.actor_count; ++i) {
    SCOPED_TRACE("actor=" + std::to_string(i));
    EXPECT_EQ(v.actors[i].alias, n.actors[i].alias);
    EXPECT_EQ(v.actors[i].flags, n.actors[i].flags);
    EXPECT_EQ(v.actors[i].behavior_flags, n.actors[i].behavior_flags);
  }
  ASSERT_EQ(v.action_count, n.actions.size());
  for (std::size_t i = 0; i < v.action_count; ++i) {
    SCOPED_TRACE("action=" + std::to_string(i));
    const auto& a = n.actions[i];
    const auto& b = v.actions[i];
    EXPECT_EQ(b.type, a.type);
    text(a.name, b.name);
    optional_value(a.actor_alias, b.has_actor_alias, b.actor_alias);
    optional_value(a.index, b.has_index, b.index);
    optional_value(a.flags, b.has_flags, b.flags);
    optional_value(a.start_phase, b.has_start_phase, b.start_phase);
    optional_value(a.end_phase, b.has_end_phase, b.end_phase);
    ASSERT_EQ(b.payload_count, a.payload.size());
    for (std::size_t p = 0; p < b.payload_count; ++p) {
      SCOPED_TRACE("payload=" + std::to_string(p));
      EXPECT_EQ(b.payload[p].signature, a.payload[p].signature.to_string());
      ASSERT_EQ(b.payload[p].size, a.payload[p].data.size());
      if (b.payload[p].size != 0) { EXPECT_EQ(std::memcmp(b.payload[p].bytes, a.payload[p].data.data(), b.payload[p].size), 0); }
    }
  }
  conditions(n.conditions, v.conditions, v.condition_count);
}
TEST_P(DialogueReal, EveryOfficialDialogueAndSceneDecodesAndMasterIsByteIdentical) {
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
  std::map<std::string, int> totals{{"DIAL", 0}, {"INFO", 0}, {"SCEN", 0}, {"SCEN_actions_with_ENAM", 0}};
  std::map<std::string, int> failures{{"DIAL", 0}, {"INFO", 0}, {"SCEN", 0}};
  std::map<std::uint16_t, int> action_types;
  const auto* result = testing::UnitTest::GetInstance()->current_test_info()->result();
  int parts_seen = 0;
  const auto new_failed_parts = [&] {
    int failed = 0;
    for (; parts_seen < result->total_part_count(); ++parts_seen) { failed += result->GetTestPartResult(parts_seen).failed(); }
    return failed;
  };
  for (std::size_t i = 0; i < count; ++i) {
    const auto type = refs[i]->record->header.signature.to_string();
    if (type != "DIAL" && type != "INFO" && type != "SCEN") { continue; }
    SCOPED_TRACE(refs[i]->record->form_key.to_string());
    ++totals[type];
    try {
      if (type == "DIAL") {
        const auto native = fo4::env::decode_dialogue_topic(env, *refs[i]);
        radicle_dialogue_topic_info value{};
        EXPECT_EQ(radicle_dialogue_topic_get_info(abi, records[i], &value), RADICLE_STATUS_OK);
        topic(native, value);
      } else if (type == "INFO") {
        const auto native = fo4::env::decode_dialogue_info(env, *refs[i]);
        const radicle_dialogue_info* value = nullptr;
        EXPECT_EQ(radicle_dialogue_info_decode(abi, records[i], &value), RADICLE_STATUS_OK);
        EXPECT_NE(value, nullptr);
        if (value) {
          info(native, *value);
          radicle_dialogue_info_free(value);
        }
      } else {
        const auto native = fo4::env::decode_scene(env, *refs[i]);
        for (const auto& action : native.actions) {
          EXPECT_TRUE(action.end_phase.has_value());
          ++totals["SCEN_actions_with_ENAM"];
          ++action_types[action.type];
        }
        const radicle_scene_info* value = nullptr;
        EXPECT_EQ(radicle_scene_decode(abi, records[i], &value), RADICLE_STATUS_OK);
        EXPECT_NE(value, nullptr);
        if (value) {
          scene(native, *value);
          for (std::size_t a = 0; a < value->action_count; ++a) { EXPECT_EQ(value->actions[a].has_end_phase, 1); }
          radicle_scene_free(value);
        }
      }
    } catch (const std::exception& error) { ADD_FAILURE() << "decode threw: " << error.what(); }
    if (new_failed_parts() != 0) { ++failures[type]; }
  }
  radicle_free_record_array(records);
  radicle_env_destroy(abi);
  for (const auto& [type, total] : totals) { RecordProperty(type, total); }
  for (const auto& [type, total] : action_types) { RecordProperty("SCEN_action_type_" + std::to_string(type), total); }
  for (const auto& [type, failed] : failures) {
    RecordProperty(type + "_decode_failures", failed);
    EXPECT_EQ(failed, 0) << type;
  }
  if (std::strcmp(GetParam(), "Fallout4.esm") == 0 && exact_counts_known(build)) {
    EXPECT_EQ(totals["DIAL"], 35443);
    EXPECT_EQ(totals["INFO"], 78087);
    EXPECT_EQ(totals["SCEN"], 3568);
  }
  std::cout << GetParam();
  for (const auto& [type, total] : totals) { std::cout << ' ' << type << '=' << total; }
  for (const auto& [type, failed] : failures) { std::cout << ' ' << type << "_decode_failures=" << failed; }
  std::cout << '\n';
  const auto bytes = fo4::write_plugin(env.plugin(0));
  const auto original = fo4::plugin_original_bytes(env.plugin(0));
  ASSERT_EQ(bytes.size(), original.size());
  EXPECT_EQ(std::memcmp(bytes.data(), original.data(), bytes.size()), 0);
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, DialogueReal, testing::ValuesIn(fo4::test::kOfficialMasters));
}
}  // namespace sec_test_dialogue_real

namespace sec_test_proj_expl_hazd_reencode_real {
namespace {
const fo4::Subrecord* find_subrecord(const fo4::Record& record, std::string_view signature) {
  for (const auto& sub : record.subrecords) { if (sub.signature.to_string() == signature) return &sub; }
  return nullptr;
}
}  // namespace
TEST(ProjExplHazdReencodeRealData, ReproducesEveryShippedPayloadByteForByte) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) { GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this"; }
  record_game_build(detect_game_build(dir));
  std::map<std::string, std::size_t> seen;
  std::vector<std::string> failures;
  int files = 0;
  for (const char* name : fo4::test::kOfficialMasters) {
    const auto path = std::filesystem::path{dir} / name;
    if (!std::filesystem::exists(path)) continue;
    ++files;
    auto plugin = fo4::read_plugin_file(path);
    for (const auto* record : fo4::collect_records(plugin)) {
      const auto signature = record->header.signature.to_string();
      const auto key = record->form_key;
      auto compare = [&](std::string_view subrecord, const std::vector<std::byte>& encoded) {
        const auto* original = find_subrecord(*record, subrecord);
        if (original == nullptr) return;
        ++seen[signature];
        const auto span = original->data.size();
        if (encoded.size() < span) {
          failures.push_back(std::string{name} + " " + key.to_string() + " " + signature + " " + std::string{subrecord} + ": re-encoded " +
                             std::to_string(encoded.size()) + " bytes, original is " + std::to_string(span));
          return;
        }
        for (std::size_t i = 0; i < span; ++i) {
          if (encoded[i] != original->data[i]) {
            failures.push_back(std::string{name} + " " + key.to_string() + " " + signature + " " + std::string{subrecord} + ": byte " + std::to_string(i) +
                               " differs after re-encode");
            return;
          }
        }
      };
      if (signature == "PROJ") {
        const auto decoded = fo4::forms::decode_projectile(plugin, key);
        compare("DNAM", fo4::forms::encode_projectile_dnam(plugin, decoded));
      } else if (signature == "EXPL") {
        const auto decoded = fo4::forms::decode_explosion(plugin, key);
        compare("DATA", fo4::forms::encode_explosion_data(plugin, decoded));
      } else if (signature == "HAZD") {
        const auto decoded = fo4::forms::decode_hazard(plugin, key);
        compare("DNAM", fo4::forms::encode_hazard_dnam(plugin, decoded));
      }
    }
  }
  if (files == 0) GTEST_SKIP() << "no official masters found under " << dir;
  for (std::size_t i = 0; i < failures.size() && i < 25; ++i) ADD_FAILURE() << failures[i];
  EXPECT_TRUE(failures.empty()) << failures.size() << " payload(s) did not survive a re-encode";
  EXPECT_GE(seen["PROJ"], 200u);
  EXPECT_GE(seen["EXPL"], 300u);
  EXPECT_GE(seen["HAZD"], 70u);
}
}  // namespace sec_test_proj_expl_hazd_reencode_real
