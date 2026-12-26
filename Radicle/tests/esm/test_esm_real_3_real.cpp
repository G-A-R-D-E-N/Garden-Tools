#include "esm_test_helpers.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/environment/gameplay_systems.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/plugin/vmad_writer.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/schema/preflight.hpp"
#include "fo4/schema/record_constraints.hpp"
#include "fo4/schema/vmad.hpp"
#include "official_masters.hpp"
#include "real_data.hpp"
#include "real_data_build.hpp"
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <set>

namespace sec_test_struct_payload_formlinks_real {
namespace {
struct Slot {
  const char* record;
  const char* subrecord;
  std::size_t offset;
  std::set<std::string> expected;  // record types the slot may name
};
const std::vector<Slot>& slots() {
  static const std::vector<Slot> value{
      {"EXPL", "DATA", 0, {"LIGH"}}, {"EXPL", "DATA", 4, {"SNDR"}}, {"EXPL", "DATA", 8, {"SNDR"}}, {"EXPL", "DATA", 12, {"IPDS"}}, {"EXPL", "DATA", 16, {}},
      {"EXPL", "DATA", 20, {"PROJ"}}, {"PROJ", "DNAM", 16, {"LIGH"}}, {"PROJ", "DNAM", 20, {"LIGH"}}, {"PROJ", "DNAM", 32, {"EXPL"}},
      {"PROJ", "DNAM", 36, {"SNDR"}}, {"PROJ", "DNAM", 52, {"SNDR"}}, {"PROJ", "DNAM", 56, {"SNDR"}}, {"PROJ", "DNAM", 60, {"WEAP"}},
      {"PROJ", "DNAM", 80, {"TXST"}}, {"PROJ", "DNAM", 84, {"COLL"}}, {"PROJ", "DNAM", 89, {"PROJ"}}, {"HAZD", "DNAM", 24, {"SPEL", "ENCH"}},
      {"HAZD", "DNAM", 28, {"LIGH"}}, {"HAZD", "DNAM", 32, {"IPDS"}}, {"HAZD", "DNAM", 36, {"SNDR"}}, };
  return value;
}
}  // namespace
TEST(StructPayloadFormLinksRealData, EverySlotResolvesToItsDocumentedType) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) { GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this"; }
  record_game_build(detect_game_build(dir));
  std::vector<std::filesystem::path> present;
  std::vector<std::string> missing;
  for (const char* name : fo4::test::kOfficialMasters) {
    auto path = std::filesystem::path{dir} / name;
    if (!std::filesystem::exists(path)) {
      missing.push_back(name);
      continue;
    }
    present.push_back(std::move(path));
  }
  if (present.empty()) { GTEST_SKIP() << "no official masters found under " << dir; }
  std::map<std::string, std::string> kinds;
  for (const auto& path : present) {
    auto plugin = fo4::read_plugin_file(path);
    for (const auto* record : fo4::collect_records(plugin)) { kinds[record->form_key.to_string()] = record->header.signature.to_string(); }
  }
  std::map<std::string, std::size_t> resolved;
  std::vector<std::string> wrong;
  // Constraint: the unclaimed count carried here is what strict remap refuses on, so it must stay at zero.
  std::vector<std::string> unclaimed;
  for (const auto& path : present) {
    auto plugin = fo4::read_plugin_file(path);
    const auto collection = fo4::collect_form_links_detailed(plugin);
    for (const auto& payload : collection.unclaimed_link_payloads) {
      unclaimed.push_back(path.filename().string() + " " + payload.record.to_string() + " " + payload.subrecord.to_string() + "#" +
                          std::to_string(payload.subrecord_ordinal) + " (" + std::to_string(payload.size) + " bytes)");
    }
    for (const auto& hit : collection.links) {
      if (hit.raw.is_null()) continue;
      const auto record = kinds.count(hit.record.to_string()) ? kinds[hit.record.to_string()] : std::string{};
      for (const auto& slot : slots()) {
        if (record != slot.record) continue;
        if (hit.subrecord.to_string() != slot.subrecord) continue;
        if (hit.offset != slot.offset) continue;
        const auto key = std::string{slot.record} + " " + slot.subrecord + "+" + std::to_string(slot.offset);
        const auto target = kinds.count(hit.key.to_string()) ? kinds[hit.key.to_string()] : std::string{};
        if (target.empty()) continue;  // points into a master we did not index
        ++resolved[key];
        if (!slot.expected.empty() && !slot.expected.count(target)) { wrong.push_back(key + " resolved to " + target + " (" + hit.key.to_string() + ")"); }
      }
    }
  }
  for (std::size_t i = 0; i < wrong.size() && i < 20; ++i) ADD_FAILURE() << wrong[i];
  EXPECT_TRUE(wrong.empty()) << wrong.size() << " slot(s) resolved to an unexpected type";
  // Constraint: this must be asserted before the all-seven-masters skip, because it holds for any subset.
  for (std::size_t i = 0; i < unclaimed.size() && i < 20; ++i) ADD_FAILURE() << unclaimed[i];
  EXPECT_TRUE(unclaimed.empty()) << unclaimed.size() << " unclaimed listed payload(s) in the vanilla masters";
  if (!missing.empty()) {
    GTEST_SKIP() << "coverage of every slot needs all seven masters; missing "
                 << missing.size() << " (" << missing.front() << (missing.size() > 1 ? ", ..." : "") << ")";
  }
  for (const auto& slot : slots()) {
    const auto key = std::string{slot.record} + " " + slot.subrecord + "+" + std::to_string(slot.offset);
    EXPECT_GT(resolved[key], 0u) << key << " was never exercised";
  }
}
}  // namespace sec_test_struct_payload_formlinks_real

namespace sec_test_image_fx_records_real {
namespace {
constexpr std::string_view k_batch[] = {"EFSH", "IMGS", "IMAD", "ZOOM", "CAMS", "SPGD", "GDRY"};
bool in_batch(fo4::Signature signature) {
  return std::any_of(std::begin(k_batch), std::end(k_batch), [&](std::string_view name) {
    return signature == fo4::Signature::from_string(name);
  });
}
bool printable(const std::string& text) {
  return std::all_of(text.begin(), text.end(), [](char ch) { return ch >= 0x20 && ch <= 0x7E; });
}
class ImageFxRecordsReal : public testing::TestWithParam<const char*> {};
TEST_P(ImageFxRecordsReal, EveryBatchRecordMatchesItsAuthoringAndDecodesEveryRow) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path(directory) / GetParam();
  ASSERT_TRUE(std::filesystem::is_regular_file(path));
  auto plugin = fo4::read_plugin_file(path);
  std::size_t batch_records = 0;
  std::map<std::string, std::size_t> sampled;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    const auto signature = record.header.signature;
    if (!in_batch(signature)) return;
    ++batch_records;
    const auto constraint = fo4::schema::record_authoring_constraint(signature);
    ASSERT_TRUE(constraint.has_value()) << signature.to_string();
    const auto rules = fo4::schema::authoring_subrecords(*constraint);
    std::size_t last_index = 0;
    for (const auto& subrecord : record.subrecords) {
      if (!printable(subrecord.signature.to_string())) continue;
      const auto rule = std::find_if(rules.begin(), rules.end(), [&](const auto& candidate) {
        return candidate.signature == subrecord.signature;
      });
      if (rule == rules.end()) continue;
      const auto index = static_cast<std::size_t>(std::distance(rules.begin(), rule));
      EXPECT_GE(index, last_index) << record.form_key.to_string() << ' ' << subrecord.signature.to_string();
      last_index = index;
    }
    for (const auto& rule : rules) {
      const auto count = static_cast<std::size_t>(std::count_if( record.subrecords.begin(), record.subrecords.end(),
          [&](const auto& subrecord) { return subrecord.signature == rule.signature; }));
      EXPECT_GE(count, static_cast<std::size_t>(rule.minimum)) << record.form_key.to_string() << ' ' << rule.signature.to_string();
      EXPECT_LE(count, static_cast<std::size_t>(rule.maximum)) << record.form_key.to_string() << ' ' << rule.signature.to_string();
    }
    for (const auto& field : fo4::schema::scalar_fields(signature)) {
      for (const auto& subrecord : record.subrecords) {
        if (subrecord.signature != field.scalar.subrecord) continue;
        const auto bytes = fo4::schema::scalar_field_bytes(subrecord.data, field.scalar);
        if (!bytes.empty()) static_cast<void>(fo4::schema::decode_scalar(bytes, field.scalar));
      }
    }
    if (sampled[signature.to_string()]++ < 64) {
      for (const auto& field : fo4::schema::formlink_fields(signature)) { static_cast<void>(fo4::record_field_count(plugin, record.form_key, field)); }
    }
  });
  if (std::string_view(GetParam()) == "Fallout4.esm") { EXPECT_GT(batch_records, 0u); }
}
TEST(ImageFxRecordsReal, EveryImadRecordDecodesTheHdrMultInterpolatorRows) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path(directory) / "Fallout4.esm";
  ASSERT_TRUE(std::filesystem::is_regular_file(path));
  auto plugin = fo4::read_plugin_file(path);
  const auto time = fo4::schema::scalar_field_descriptor("IMAD\\HDREyeAdaptSpeedMultTime");
  const auto value = fo4::schema::scalar_field_descriptor("IMAD\\HDREyeAdaptSpeedMultValue");
  ASSERT_TRUE(time.has_value());
  ASSERT_TRUE(value.has_value());
  std::size_t records = 0;
  std::size_t elements = 0;
  std::string known_time;
  std::string known_value;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature != fo4::Signature::from_string("IMAD")) return;
    ++records;
    std::span<const std::byte> mult;
    for (const auto& subrecord : record.subrecords) { if (subrecord.signature == time->scalar.subrecord) mult = subrecord.data; }
    ASSERT_FALSE(mult.empty()) << record.form_key.to_string();
    ASSERT_EQ(mult.size() % 8, 0u) << record.form_key.to_string();
    const auto times = fo4::schema::scalar_field_bytes(mult, time->scalar);
    const auto values = fo4::schema::scalar_field_bytes(mult, value->scalar);
    const auto width = fo4::schema::scalar_storage_size(time->scalar.storage);
    EXPECT_EQ(times.size(), width) << record.form_key.to_string();
    EXPECT_EQ(values.size(), width) << record.form_key.to_string();
    EXPECT_EQ(values.size(), times.size()) << record.form_key.to_string();
    elements += mult.size() / 8;
    if (record.form_key.local().value() != 0x24A3C4u) return;
    known_time = fo4::schema::decode_scalar(fo4::schema::scalar_field_bytes(mult, time->scalar), time->scalar);
    known_value = fo4::schema::decode_scalar(fo4::schema::scalar_field_bytes(mult, value->scalar), value->scalar);
  });
  EXPECT_EQ(records, 247u);
  EXPECT_EQ(elements, 494u);
  EXPECT_EQ(known_time, "0");
  EXPECT_EQ(known_value, "1");
}
TEST(ImageFxRecordsReal, ImadMultAndAddCountsMatchTheDnamPairs) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path(directory) / "Fallout4.esm";
  ASSERT_TRUE(std::filesystem::is_regular_file(path));
  auto plugin = fo4::read_plugin_file(path);
  const std::array<std::string_view, 21> names = {
      "HDREyeAdaptSpeed", "HDRBloomBlurRadius", "HDRBloomThreshold", "HDRBloomScale", "HDRTargetLumMin", "HDRTargetLumMax", "HDRSunlightScale", "HDRSkyScale",
      "HDRUnused8", "HDRUnused9", "HDRUnused10", "HDRUnused11", "HDRUnused12", "HDRUnused13", "HDRUnused14", "HDRUnused15", "HDRUnused16",
      "CinematicSaturation", "CinematicBrightness", "CinematicContrast", "CinematicUnused"};
  struct Slot {
    fo4::schema::ScalarFieldDescriptor mult;
    fo4::schema::ScalarFieldDescriptor add;
  };
  std::vector<Slot> slots;
  for (std::size_t index = 0; index < names.size(); ++index) {
    const auto prefix = std::string("IMAD\\") + std::string(names[index]);
    const auto mult_time = fo4::schema::scalar_field_descriptor(prefix + "MultTime");
    const auto mult_value = fo4::schema::scalar_field_descriptor(prefix + "MultValue");
    const auto add_time = fo4::schema::scalar_field_descriptor(prefix + "AddTime");
    const auto add_value = fo4::schema::scalar_field_descriptor(prefix + "AddValue");
    ASSERT_TRUE(mult_time.has_value()) << prefix;
    ASSERT_TRUE(mult_value.has_value()) << prefix;
    ASSERT_TRUE(add_time.has_value()) << prefix;
    ASSERT_TRUE(add_value.has_value()) << prefix;
    EXPECT_EQ(mult_time->scalar.subrecord, fo4::Signature::from_bytes(static_cast<std::uint32_t>(0x44414900u + index))) << prefix;
    EXPECT_EQ(add_time->scalar.subrecord, fo4::Signature::from_bytes(static_cast<std::uint32_t>(0x44414940u + index))) << prefix;
    EXPECT_EQ(mult_value->scalar.subrecord, mult_time->scalar.subrecord) << prefix;
    EXPECT_EQ(add_value->scalar.subrecord, add_time->scalar.subrecord) << prefix;
    EXPECT_EQ(mult_time->scalar.offset, 0u) << prefix;
    EXPECT_EQ(mult_value->scalar.offset, 4u) << prefix;
    EXPECT_EQ(add_time->scalar.offset, 0u) << prefix;
    EXPECT_EQ(add_value->scalar.offset, 4u) << prefix;
    slots.push_back({*mult_time, *add_time});
  }
  ASSERT_EQ(slots.size(), names.size());
  const auto imad = fo4::Signature::from_string("IMAD");
  const auto dnam = fo4::Signature::from_string("DNAM");
  std::size_t records = 0;
  std::size_t pairs = 0;
  std::size_t mismatched = 0;
  std::size_t odd_sizes = 0;
  std::size_t first_slot_elements = 0;
  std::size_t missing = 0;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature != imad) return;
    ++records;
    std::span<const std::byte> counts;
    for (const auto& subrecord : record.subrecords) { if (subrecord.signature == dnam) counts = subrecord.data; }
    ASSERT_GE(counts.size(), 176u) << record.form_key.to_string();
    for (std::size_t slot = 0; slot < slots.size(); ++slot) {
      std::size_t mult_bytes = 0;
      std::size_t add_bytes = 0;
      for (const auto& subrecord : record.subrecords) {
        if (subrecord.signature == slots[slot].mult.scalar.subrecord) mult_bytes = subrecord.data.size();
        if (subrecord.signature == slots[slot].add.scalar.subrecord) add_bytes = subrecord.data.size();
      }
      std::uint32_t mult_count = 0;
      std::uint32_t add_count = 0;
      std::memcpy(&mult_count, counts.data() + 8 + 8 * slot, sizeof(mult_count));
      std::memcpy(&add_count, counts.data() + 12 + 8 * slot, sizeof(add_count));
      ++pairs;
      if (mult_bytes == 0 || add_bytes == 0) ++missing;
      if (mult_bytes % 8 != 0 || add_bytes % 8 != 0) ++odd_sizes;
      if (mult_count != mult_bytes / 8 || add_count != add_bytes / 8) ++mismatched;
      if (slot == 0) first_slot_elements += mult_bytes / 8;
    }
  });
  EXPECT_EQ(records, 247u);
  EXPECT_EQ(pairs, 247u * 21u);
  EXPECT_EQ(missing, 0u);
  EXPECT_EQ(odd_sizes, 0u);
  EXPECT_EQ(mismatched, 0u);
  EXPECT_EQ(first_slot_elements, 494u);
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, ImageFxRecordsReal, testing::ValuesIn(fo4::test::kOfficialMasters));
}  // namespace
}  // namespace sec_test_image_fx_records_real

namespace sec_test_world_misc_records_real {
namespace {
constexpr std::string_view k_batch[] = {"LSCR", "OVIS", "NOCM", "DEBR", "RFGP", "MESG"};
constexpr std::size_t k_link_sample_limit = 64;
std::size_t batch_index(fo4::Signature signature) {
  for (std::size_t index = 0; index < std::size(k_batch); ++index) { if (signature == fo4::Signature::from_string(k_batch[index])) return index; }
  return std::size(k_batch);
}
class WorldMiscRecordsReal : public testing::TestWithParam<const char*> {};
TEST_P(WorldMiscRecordsReal, EveryBatchRecordMatchesItsAuthoringAndDecodesEveryRow) {
  FO4_REQUIRE_DATA_DIR(directory, "set FO4_DATA_DIR to run official-master coverage");
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path(directory) / GetParam();
  ASSERT_TRUE(std::filesystem::is_regular_file(path));
  auto plugin = fo4::read_plugin_file(path);
  std::size_t batch_records = 0;
  std::size_t linked[std::size(k_batch)] = {};
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    const auto signature = record.header.signature;
    const auto index = batch_index(signature);
    if (index == std::size(k_batch)) return;
    ++batch_records;
    const auto rules = fo4::schema::authoring_subrecords(*fo4::schema::record_authoring_constraint(signature));
    std::size_t last_rule = 0;
    for (const auto& subrecord : record.subrecords) {
      const auto found = std::find_if(rules.begin(), rules.end(), [&](const auto& rule) {
        return rule.signature == subrecord.signature;
      });
      if (found == rules.end()) continue;
      const auto rule_index = static_cast<std::size_t>(found - rules.begin());
      EXPECT_GE(rule_index, last_rule) << record.form_key.to_string() << ' ' << subrecord.signature.to_string();
      last_rule = rule_index;
    }
    for (const auto& rule : rules) {
      const auto count = static_cast<std::size_t>(std::count_if( record.subrecords.begin(), record.subrecords.end(),
          [&](const auto& subrecord) { return subrecord.signature == rule.signature; }));
      EXPECT_GE(count, static_cast<std::size_t>(rule.minimum)) << record.form_key.to_string() << ' ' << rule.signature.to_string();
      EXPECT_LE(count, static_cast<std::size_t>(rule.maximum)) << record.form_key.to_string() << ' ' << rule.signature.to_string();
    }
    for (const auto& field : fo4::schema::scalar_fields(signature)) {
      for (const auto& subrecord : record.subrecords) {
        if (subrecord.signature != field.scalar.subrecord) continue;
        const auto bytes = fo4::schema::scalar_field_bytes(subrecord.data, field.scalar);
        if (bytes.empty()) continue;
        if (field.scalar.storage == fo4::schema::ScalarStorage::zstring && !field.scalar.embedded && (field.scalar.localized ||
             fo4::schema::is_localized_field(signature, subrecord.signature))) {
          static_cast<void>( fo4::schema::read_localized_string(plugin, signature, subrecord.signature, subrecord));
          continue;
        }
        static_cast<void>(fo4::schema::decode_scalar(bytes, field.scalar));
      }
    }
    if (linked[index]++ < k_link_sample_limit) {
      for (const auto& field : fo4::schema::formlink_fields(signature)) { static_cast<void>(fo4::record_field_count(plugin, record.form_key, field)); }
    }
  });
  if (std::string_view(GetParam()) == "Fallout4.esm") { EXPECT_GT(batch_records, 0u); }
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, WorldMiscRecordsReal, testing::ValuesIn(fo4::test::kOfficialMasters));
TEST(NavmeshObstacleReal, NocmRecordKeepsEveryUncountedRunUnderOneModel) {
  FO4_REQUIRE_DATA_DIR(directory, "set FO4_DATA_DIR to run official-master coverage");
  record_game_build(detect_game_build(directory));
  auto plugin = fo4::read_plugin_file(std::filesystem::path(directory) / "Fallout4.esm");
  const auto group = fo4::schema::subrecord_group_descriptor(
      fo4::Signature::from_string("NOCM"), R"(NOCM\Obstacle)");
  ASSERT_TRUE(group.has_value());
  const auto nocm = fo4::Signature::from_string("NOCM");
  const auto indx = fo4::Signature::from_string("INDX");
  const auto intv = fo4::Signature::from_string("INTV");
  const auto data = fo4::Signature::from_string("DATA");
  const auto nam1 = fo4::Signature::from_string("NAM1");
  std::size_t records = 0;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature != nocm) return;
    ++records;
    const auto scoped = fo4::subrecord_group_spans(plugin, record.form_key, *group);
    ASSERT_TRUE(scoped.has_value());
    std::size_t runs = 0;
    std::size_t datas = 0;
    std::size_t models = 0;
    for (const auto& subrecord : record.subrecords) {
      if (subrecord.signature == data) ++datas;
      if (subrecord.signature == nam1) ++models;
    }
    for (const auto& span : *scoped) {
      runs += span.runs.size();
      ASSERT_LT(span.first, span.end);
      ASSERT_LE(span.end, record.subrecords.size());
      EXPECT_EQ(record.subrecords[span.first].signature, indx);
      EXPECT_EQ(record.subrecords[span.end - 1].signature, nam1);
      for (const auto& run : span.runs) {
        ASSERT_GE(run.first, span.first);
        ASSERT_LE(run.end, span.end);
        EXPECT_EQ(record.subrecords[run.first].signature, indx);
        EXPECT_EQ(record.subrecords[run.end - 1].signature, intv);
      }
    }
    EXPECT_EQ(scoped->size(), 87u);
    EXPECT_EQ(runs, 197u);
    EXPECT_EQ(datas, 1589u);
    EXPECT_EQ(models, 87u);
    const auto index = fo4::schema::scalar_field_descriptor("NOCM\\Index");
    ASSERT_TRUE(index.has_value());
    EXPECT_EQ(fo4::record_field_count(plugin, record.form_key, *index), 197u);
  });
  EXPECT_EQ(records, 1u);
}
}  // namespace
}  // namespace sec_test_world_misc_records_real

namespace sec_test_dialogue_writer_real {
using fo4::test::esm::sig; using fo4::test::esm::Bytes;
namespace {
class DialogueWriterReal : public testing::TestWithParam<const char*> {};
constexpr int k_path_cap = 10;
constexpr int k_record_cap = 20;
constexpr int k_preflight_sample = 40;
bool is_dialogue(fo4::Signature s) { return s == sig("DIAL") || s == sig("INFO") || s == sig("SCEN"); }
bool has(const fo4::Record& record, const char* name) {
  return std::any_of(record.subrecords.begin(), record.subrecords.end(), [&](const fo4::Subrecord& sub) { return sub.signature == sig(name); });
}
std::filesystem::path official(const char* name, bool& skip) {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  skip = dir == nullptr || !std::filesystem::exists(std::filesystem::path{dir} / name);
  return skip ? std::filesystem::path{} : std::filesystem::path{dir} / name;
}
void walk(const fo4::Group& group, const std::function<void(const fo4::Record&, std::int32_t)>& visit) {
  for (const auto& child : group.children) {
    if (const auto* record = std::get_if<fo4::Record>(&child)) {
      visit(*record, group.header.group_type);
    } else { walk(std::get<fo4::Group>(child), visit); }
  }
}
std::string order_problem(const fo4::Record& record, std::int32_t parent) {
  const auto constraint = fo4::schema::record_authoring_constraint(record.header.signature);
  const auto rules = fo4::schema::authoring_subrecords(*constraint);
  const auto wanted = constraint->placement == fo4::schema::RecordPlacement::topic_children ? 7 : 10;
  if (parent != wanted) { return "placement"; }
  std::vector<int> counts(rules.size(), 0);
  std::size_t last = 0;
  for (const auto& sub : record.subrecords) {
    const auto it = std::find_if(rules.begin(), rules.end(), [&](const auto& rule) { return rule.signature == sub.signature; });
    if (it == rules.end()) { continue; }
    const auto index = static_cast<std::size_t>(it - rules.begin());
    if (index < last) { return "order " + sub.signature.to_string(); }
    last = index;
    ++counts[index];
  }
  for (std::size_t i = 0; i < rules.size(); ++i) {
    if (counts[i] < rules[i].minimum || counts[i] > rules[i].maximum) { return "count " + rules[i].signature.to_string(); }
  }
  return {};
}
bool responses_are_complete(const fo4::Record& record) {
  const auto& subs = record.subrecords;
  const char* members[] = {"NAM1", "NAM2", "NAM3", "NAM4"};
  std::map<std::string, int> counts;
  for (std::size_t i = 0; i < subs.size(); ++i) {
    ++counts[subs[i].signature.to_string()];
    if (subs[i].signature != sig("TRDA")) { continue; }
    if (subs[i].data.size() != 20 || i + 4 >= subs.size()) { return false; }
    for (std::size_t m = 0; m < 4; ++m) {
      if (subs[i + 1 + m].signature != sig(members[m])) { return false; }
    }
  }
  for (const char* member : members) {
    if (counts[member] != counts["TRDA"]) { return false; }
  }
  return true;
}
std::map<fo4::FormKey, Bytes> snapshot(const fo4::Plugin& plugin) {
  std::map<fo4::FormKey, Bytes> out;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature == sig("TES4")) { return; }
    out[record.form_key] = fo4::test::record_original_bytes(plugin, record);
  });
  return out;
}
}
TEST_P(DialogueWriterReal, EveryOfficialRecordFollowsTheAuthoringOrderPlacementAndResponseShape) {
  bool skip = false;
  const auto path = official(GetParam(), skip);
  if (skip) { GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data"; }
  record_game_build(detect_game_build(path.parent_path()));
  auto plugin = fo4::read_plugin_file(path);
  fo4::assign_record_form_keys(plugin);
  std::map<std::string, int> totals{{"DIAL", 0}, {"INFO", 0}, {"SCEN", 0}}, unlisted, sampled;
  std::vector<std::string> violators, incomplete, preflight;
  for (const auto& group : plugin.groups) {
    walk(group, [&](const fo4::Record& record, std::int32_t parent) {
      if (!is_dialogue(record.header.signature)) { return; }
      const auto type = record.header.signature.to_string();
      ++totals[type];
      if (const auto problem = order_problem(record, parent); !problem.empty()) { violators.push_back(record.form_key.to_string() + ' ' + problem); }
      const auto rules = fo4::schema::authoring_subrecords(*fo4::schema::record_authoring_constraint(record.header.signature));
      const bool extra = std::any_of(record.subrecords.begin(), record.subrecords.end(), [&](const fo4::Subrecord& sub) {
        return std::none_of(rules.begin(), rules.end(), [&](const auto& rule) { return rule.signature == sub.signature; });
      });
      unlisted[type] += extra ? 1 : 0;
      if (type == "INFO" && !responses_are_complete(record)) { incomplete.push_back(record.form_key.to_string()); }
      for (const auto& issue : fo4::schema::preflight_record(record, plugin.header.tes4_flags.is_localized())) {
        if (issue.severity == fo4::schema::PreflightSeverity::error) {
          preflight.push_back(record.form_key.to_string() + ' ' + issue.path + ' ' + issue.message);
        }
      }
      if (sampled[type]++ < k_preflight_sample) {
        for (const auto& issue : fo4::schema::preflight_authoring_record(plugin, record.form_key)) {
          EXPECT_NE(issue.severity, fo4::schema::PreflightSeverity::error) << record.form_key.to_string() << ' ' << issue.code;
        }
      }
    });
  }
  EXPECT_TRUE(violators.empty()) << violators.size() << " violators, first " << violators.front();
  EXPECT_TRUE(incomplete.empty()) << incomplete.size() << " INFO with an incomplete response, first " << incomplete.front();
  EXPECT_TRUE(preflight.empty()) << preflight.size() << " preflight errors, first " << preflight.front();
  for (const auto& [type, count] : totals) {
    RecordProperty(type, count);
    RecordProperty(type + "_with_unlisted_subrecords", unlisted[type]);
  }
}
TEST_P(DialogueWriterReal, CappedFieldSceneAndSubrecordEditsKeepEveryOtherRecordByteIdentical) {
  bool skip = false;
  const auto path = official(GetParam(), skip);
  if (skip) { GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data"; }
  record_game_build(detect_game_build(path.parent_path()));
  auto plugin = fo4::read_plugin_file(path);
  fo4::assign_record_form_keys(plugin);
  const auto original = snapshot(plugin);
  const bool localized = plugin.header.tes4_flags.is_localized();
  const auto context = fo4::plugin_form_id_context(plugin);
  std::map<fo4::Signature, fo4::FormKey> first_of;
  std::vector<const fo4::Record*> records;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    first_of.emplace(record.header.signature, record.form_key);
    if (is_dialogue(record.header.signature)) { records.push_back(&record); }
  });
  std::map<fo4::FormKey, std::vector<Bytes>> expected;
  std::map<std::string, int> per_path;
  int edits = 0, refusals = 0;
  for (const auto* record : records) {
    const auto key = record->form_key;
    for (const auto& field : fo4::schema::scalar_fields(record->header.signature)) {
      const auto slots = fo4::schema::resolve_field_slots(*record, fo4::schema::scalar_field_shape(field.scalar), field.scalar.address);
      if (slots.slots.empty() || per_path[std::string(field.path)] >= k_path_cap) { continue; }
      ++per_path[std::string(field.path)];
      SCOPED_TRACE(key.to_string() + ' ' + std::string(field.path));
      if (!expected.count(key)) {
        for (const auto& sub : record->subrecords) { expected[key].push_back(sub.data); }
      }
      auto& want = expected[key];
      for (const auto index : std::set<std::size_t>{0, slots.slots.size() - 1}) {
        const auto& slot = slots.slots[index];
        ASSERT_TRUE(slot.valid);
        if (field.scalar.storage == fo4::schema::ScalarStorage::zstring) {
          if (localized && fo4::schema::is_localized_field(record->header.signature, field.scalar.subrecord)) {
            EXPECT_THROW(static_cast<void>(fo4::set_record_string(plugin, key, field, index, "x")), fo4::schema::ScalarError);
            ++refusals;
            continue;
          }
          ASSERT_EQ(fo4::set_record_string(plugin, key, field, index, "radicle edit"), fo4::ScalarMutationStatus::updated);
          want[slot.subrecord] = fo4::schema::encode_scalar("radicle edit", field.scalar);
        } else if (field.scalar.storage == fo4::schema::ScalarStorage::bytes) {
          const std::string value = fo4::schema::decode_scalar(want[slot.subrecord], field.scalar) == "00" ? "00ff" : "00";
          ASSERT_EQ(fo4::set_record_scalar(plugin, key, field, index, value), fo4::ScalarMutationStatus::updated);
          want[slot.subrecord] = fo4::schema::encode_scalar(value, field.scalar);
        } else {
          const auto existing = fo4::schema::scalar_slot_bytes(want[slot.subrecord], slot, field.scalar);
          const std::string value = fo4::schema::encode_scalar("1", field.scalar) == Bytes(existing.begin(), existing.end()) ? "0" : "1";
          ASSERT_EQ(fo4::set_record_scalar(plugin, key, field, index, value), fo4::ScalarMutationStatus::updated);
          const auto bytes = fo4::schema::encode_scalar(value, field.scalar);
          std::copy(bytes.begin(), bytes.end(), want[slot.subrecord].begin() + static_cast<std::ptrdiff_t>(slot.offset));
        }
        ++edits;
      }
    }
    for (const auto& field : fo4::schema::formlink_fields(record->header.signature)) {
      const fo4::schema::FieldShape shape{field.subrecord, field.offset, 4, 0, false};
      const auto slots = fo4::schema::resolve_field_slots(*record, shape, field.address);
      if (slots.slots.empty() || per_path[std::string(field.path)] >= k_path_cap) { continue; }
      const auto targets = fo4::schema::formlink_field_targets(field);
      const auto found = first_of.find(targets[0]);
      if (!field.nullable && found == first_of.end()) { continue; }
      ++per_path[std::string(field.path)];
      SCOPED_TRACE(key.to_string() + ' ' + std::string(field.path));
      if (!expected.count(key)) {
        for (const auto& sub : record->subrecords) { expected[key].push_back(sub.data); }
      }
      const auto index = slots.slots.size() - 1;
      const auto& slot = slots.slots[index];
      const auto target = field.nullable ? fo4::FormKey{} : found->second;
      const auto status = fo4::set_record_formlink_field(plugin, key, field, index, target);
      ASSERT_TRUE(status == fo4::FormLinkFieldMutationStatus::updated || status == fo4::FormLinkFieldMutationStatus::unchanged);
      const auto raw = field.nullable ? 0u : fo4::encode_plugin_form_id(target, context).value();
      for (std::size_t i = 0; i < 4; ++i) {
        expected[key][slot.subrecord][slot.offset + i] = std::byte{static_cast<std::uint8_t>(raw >> (8 * i))};
      }
      ++edits;
    }
  }
  std::map<std::string, int> per_type;
  std::set<fo4::FormKey> structural, flagged;
  int scene_edits = 0, added = 0, removed = 0;
  for (const auto* record : records) {
    const auto type = record->header.signature.to_string();
    const auto key = record->form_key;
    const bool optional_present = type == "SCEN" || has(*record, "BNAM") || has(*record, "KNAM") || has(*record, "FULL") ||
        (type == "INFO" && (!has(*record, "TRDA") || has(*record, "ONAM") || has(*record, "ALFA") || has(*record, "GREE")));
    if (expected.count(key) || !optional_present || per_type[type]++ >= k_record_cap) { continue; }
    SCOPED_TRACE(key.to_string());
    structural.insert(key);
    if (type == "DIAL") {
      EXPECT_EQ(fo4::remove_record_subrecord(plugin, key, sig("QNAM"), 0), fo4::SubrecordRemoveStatus::not_authorable);
      EXPECT_EQ(fo4::remove_record_subrecord(plugin, key, sig("PNAM"), 0), fo4::SubrecordRemoveStatus::below_minimum);
      for (const char* optional : {"BNAM", "KNAM", "FULL"}) {
        if (has(*record, optional)) {
          ASSERT_EQ(fo4::remove_record_subrecord(plugin, key, sig(optional), 0), fo4::SubrecordRemoveStatus::removed);
          ++removed;
        }
      }
      EXPECT_EQ(fo4::add_record_subrecord(plugin, key, sig("FULL")), localized ? fo4::SubrecordAddStatus::no_default : fo4::SubrecordAddStatus::added);
    } else if (type == "INFO") {
      const bool grouped = has(*record, "TRDA") || has(*record, "CIS1") || has(*record, "CIS2");
      const auto status = fo4::add_record_subrecord(plugin, key, sig("IOVR"));
      EXPECT_EQ(status, grouped ? fo4::SubrecordAddStatus::unknown_order : fo4::SubrecordAddStatus::added);
      added += status == fo4::SubrecordAddStatus::added ? 1 : 0;
      for (const char* optional : {"ONAM", "ALFA", "GREE", "TIQS", "INCC"}) {
        if (has(*record, optional)) {
          ASSERT_EQ(fo4::remove_record_subrecord(plugin, key, sig(optional), 0), fo4::SubrecordRemoveStatus::removed);
          ++removed;
        }
      }
      EXPECT_EQ(fo4::remove_record_subrecord(plugin, key, sig("TRDA"), 0), fo4::SubrecordRemoveStatus::not_authorable);
    } else {
      EXPECT_EQ(fo4::add_record_subrecord(plugin, key, sig("NNAM")), fo4::SubrecordAddStatus::unknown_order);
      for (const char* optional : {"NNAM", "XNAM"}) {
        if (has(*record, optional)) {
          ASSERT_EQ(fo4::remove_record_subrecord(plugin, key, sig(optional), 0), fo4::SubrecordRemoveStatus::removed);
          ++removed;
        }
      }
      EXPECT_EQ(fo4::remove_record_subrecord(plugin, key, sig("FNAM"), 0), fo4::SubrecordRemoveStatus::not_authorable);
      const auto actions = *fo4::scene_group_count(plugin, key, fo4::ScenePart::action);
      const auto phases = *fo4::scene_group_count(plugin, key, fo4::ScenePart::phase);
      if (actions > 0) {
        const auto start = fo4::set_scene_scalar(plugin, key, "SCEN\\Action\\StartPhase", actions - 1, "0");
        const auto end = fo4::set_scene_scalar(plugin, key, "SCEN\\Action\\EndPhase", actions - 1, std::to_string(phases > 0 ? phases - 1 : 0));
        EXPECT_NE(start, fo4::ScalarMutationStatus::record_missing);
        EXPECT_NE(end, fo4::ScalarMutationStatus::record_missing);
        ++scene_edits;
      }
      const auto flags = fo4::set_scene_scalar(plugin, key, "SCEN\\Flags", 0, "4");
      EXPECT_NE(flags, fo4::ScalarMutationStatus::record_missing);
      if (flags != fo4::ScalarMutationStatus::subrecord_missing) { flagged.insert(key); }
      EXPECT_TRUE(fo4::set_scene_formlink(plugin, key, "SCEN\\ParentQuest", first_of.at(sig("QUST"))) != fo4::FormLinkFieldMutationStatus::subrecord_missing);
      scene_edits += 2;
    }
  }
  auto reread = fo4::read_plugin(fo4::write_plugin(plugin), path);
  fo4::assign_record_form_keys(reread);
  const auto after = snapshot(reread);
  for (const auto& [record, data] : original) {
    if (expected.count(record) || structural.count(record)) { continue; }
    ASSERT_TRUE(after.count(record)) << record.to_string();
    EXPECT_EQ(after.at(record), data) << record.to_string();
  }
  for (const auto& [key, want] : expected) {
    SCOPED_TRACE(key.to_string());
    const auto* edited = fo4::find_record(reread, key);
    ASSERT_NE(edited, nullptr);
    ASSERT_EQ(edited->subrecords.size(), want.size());
    for (std::size_t i = 0; i < want.size(); ++i) { EXPECT_EQ(edited->subrecords[i].data, want[i]) << i; }
  }
  const auto root = std::filesystem::temp_directory_path() / ("radicle_dialogue_real_" + std::string(GetParam()));
  std::filesystem::create_directories(root);
  fo4::write_plugin_file(reread, root / GetParam());
  {
    const std::filesystem::path paths[] = {root / GetParam()};
    const auto env = fo4::env::Environment::load(paths);
    for (const auto* ref : env.plugin_records(0)) {
      const auto key = ref->record->form_key;
      if (!expected.count(key) && !structural.count(key)) { continue; }
      SCOPED_TRACE(key.to_string());
      const auto type = ref->record->header.signature;
      if (type == sig("DIAL")) { EXPECT_NO_THROW(static_cast<void>(fo4::env::decode_dialogue_topic(env, *ref))); }
      if (type == sig("INFO")) { EXPECT_NO_THROW(static_cast<void>(fo4::env::decode_dialogue_info(env, *ref))); }
      if (type == sig("SCEN")) {
        EXPECT_NO_THROW(static_cast<void>(fo4::env::decode_scene(env, *ref)));
        if (flagged.count(key)) { EXPECT_EQ(fo4::env::decode_scene(env, *ref).flags, 4u); }
      }
    }
  }
  std::error_code error;
  std::filesystem::remove_all(root, error);
  RecordProperty("field_edits", edits);
  RecordProperty("localized_refusals", refusals);
  RecordProperty("paths", static_cast<int>(per_path.size()));
  RecordProperty("scene_edits", scene_edits);
  RecordProperty("subrecords_added", added);
  RecordProperty("subrecords_removed", removed);
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, DialogueWriterReal, testing::ValuesIn(fo4::test::kOfficialMasters));
}  // namespace sec_test_dialogue_writer_real

namespace sec_test_vmad_fragment_readers_real {
namespace {
struct SignatureTally {
  std::size_t records{0};
  std::size_t decoded{0};
  std::size_t failed{0};
  std::size_t script_unsupported{0};
  std::size_t fragments{0};
};
enum class Kind { perk, term, pack };
void tally_record(const fo4::Record& record, Kind kind, SignatureTally& tally) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature.to_string() != "VMAD") continue;
    const auto scripts = fo4::read_vmad_scripts(sub.data);
    if (scripts.unsupported) {
      ++tally.script_unsupported;
      continue;
    }
    if (scripts.trailing_bytes == 0) continue;
    ++tally.records;
    const auto extras = std::span<const std::byte>(sub.data).subspan(sub.data.size() - scripts.trailing_bytes);
    const auto coverage = fo4::vmad_coverage(sub.data, record.header.signature);
    std::size_t fragments = 0;
    bool ok = false;
    if (kind == Kind::pack) {
      const auto decoded = fo4::read_pack_vmad_extras(extras, scripts.object_format);
      fragments = decoded.fragments.size();
      ok = !decoded.unsupported && decoded.fully_consumed;
    } else {
      const auto decoded = kind == Kind::perk ? fo4::read_perk_vmad_extras(extras, scripts.object_format)
                               : fo4::read_term_vmad_extras(extras, scripts.object_format);
      fragments = decoded.fragments.size();
      ok = !decoded.unsupported && decoded.fully_consumed;
    }
    ok = ok && coverage.complete() && coverage.fragment_count == fragments;
    if (ok) {
      ++tally.decoded;
      tally.fragments += fragments;
    } else { ++tally.failed; }
    return;
  }
}
void print_tally(const std::string& name, const SignatureTally& tally) {
  std::cout << "[vmad-fragments] " << name << " records=" << tally.records << " decoded=" << tally.decoded << " failed=" << tally.failed
            << " fragments=" << tally.fragments << " script_unsupported=" << tally.script_unsupported << "\n";
}
}  // namespace
TEST(VmadFragmentReadersReal, PerkTermPackFragmentsDecodeFullyOnFallout4Esm) {
  const char* dir = std::getenv("FO4_DATA_DIR");
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR for read-only official coverage";
  record_game_build(detect_game_build(dir));
  const auto path = std::filesystem::path(dir) / "Fallout4.esm";
  ASSERT_TRUE(std::filesystem::exists(path));
  SignatureTally perk;
  SignatureTally term;
  SignatureTally pack;
  {
    const auto plugin = fo4::read_plugin_file(path);
    fo4::visit_records(plugin, [&](const fo4::Record& record) {
      if (&record == &plugin.tes4) return;
      if (record.header.signature == fo4::sig_perk) {
        tally_record(record, Kind::perk, perk);
      } else if (record.header.signature == fo4::sig_term) {
        tally_record(record, Kind::term, term);
      } else if (record.header.signature == fo4::sig_pack) { tally_record(record, Kind::pack, pack); }
    });
  }
  print_tally("PERK", perk);
  print_tally("TERM", term);
  print_tally("PACK", pack);
  for (const auto* tally : {&perk, &term, &pack}) {
    EXPECT_GT(tally->records, 0u);
    EXPECT_EQ(tally->failed, 0u);
    EXPECT_EQ(tally->decoded, tally->records);
    EXPECT_EQ(tally->script_unsupported, 0u);
  }
}
}  // namespace sec_test_vmad_fragment_readers_real
