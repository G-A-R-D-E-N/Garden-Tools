#include "esm_test_helpers.hpp"
#include "fo4/c_api_records.h"
#include "fo4/c_api_ui_records.h"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/forms/settlement_blueprint.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/schema/preflight.hpp"
#include "fo4/schema/record_constraints.hpp"
#include "official_masters.hpp"
#include "real_data.hpp"
#include "real_data_build.hpp"
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <map>
#include <memory>
#include <nlohmann/json.hpp>
#include <set>

namespace sec_test_item_mod_records_real {
namespace {
constexpr std::string_view k_signatures[] = {"NOTE", "ENCH", "AMDL", "AORU", "PKIN", "DOBJ", "INNR"};
class ItemModRecordsReal : public testing::TestWithParam<const char*> {};
struct OmodRecordValidation {
  std::vector<std::string> errors;
  bool has_attach_point{false};
  std::size_t include_rows{0};
  std::size_t attach_parent_slot_rows{0};
};
OmodRecordValidation validate_omod_record(const fo4::Plugin& plugin, const fo4::Record& record, const fo4::PluginFormIdContext& context,
                                          const fo4::schema::ScalarFieldDescriptor& include_count, const fo4::schema::ScalarFieldDescriptor& property_count,
                                          const fo4::schema::ScalarFieldDescriptor& form_type, const fo4::schema::ScalarFieldDescriptor& include_mod,
                                          const fo4::schema::ScalarFieldDescriptor& include_minimum_level,
                                          const fo4::schema::ScalarFieldDescriptor& property_value_type,
                                          const fo4::schema::ScalarFieldDescriptor& attach_parent_slot,
                                          const fo4::schema::FormLinkFieldDescriptor& attach_point) {
  OmodRecordValidation result;
  const auto word = [&](const fo4::schema::ScalarFieldDescriptor& field, std::size_t index) {
    const auto text = fo4::record_scalar_text(plugin, record, field, index);
    if (!text) throw std::runtime_error(std::string(field.path) + '[' + std::to_string(index) + "] is absent");
    return static_cast<std::uint32_t>(std::stoull(*text));
  };
  const auto expect_resolves = [&](const fo4::schema::ScalarFieldDescriptor& field, std::size_t index) {
    const fo4::RawFormId raw{word(field, index)};
    if (!raw.is_none() && !raw.is_null() && (raw.is_created() || raw.index_byte() > context.masters.size())) {
      result.errors.push_back(std::string(field.path) + '[' + std::to_string(index) + "] has an invalid FormID");
    }
  };
  const auto collect = [&](auto&& check) {
    try {
      check();
    } catch (const std::exception& error) { result.errors.push_back(error.what()); }
  };
  constexpr std::uint32_t form_types[] = {1330467393u, 1598246990u, 1346454871u, 1162760014u};
  collect([&] {
    const auto type = word(form_type, 0);
    if (std::find(std::begin(form_types), std::end(form_types), type) == std::end(form_types))
      result.errors.push_back("invalid OMOD form type " + std::to_string(type));
  });
  std::optional<std::size_t> includes;
  collect([&] { includes = fo4::record_field_count(record, include_mod); result.include_rows = *includes; });
  if (includes) {
    collect([&] {
      if (*includes != word(include_count, 0)) result.errors.push_back("include count does not match rows");
    });
    collect([&] {
      if (fo4::record_field_count(record, include_minimum_level) != *includes) result.errors.push_back("include minimum-level rows do not match");
    });
    for (std::size_t index = 0; index < *includes; ++index) collect([&] { expect_resolves(include_mod, index); });
  }
  collect([&] {
    if (fo4::record_field_count(record, property_value_type) != word(property_count, 0)) result.errors.push_back("property count does not match rows");
  });
  collect([&] {
    result.attach_parent_slot_rows = fo4::record_field_count(record, attach_parent_slot);
  });
  for (std::size_t index = 0; index < result.attach_parent_slot_rows; ++index) collect([&] { expect_resolves(attach_parent_slot, index); });
  collect([&] {
    const auto point = fo4::record_formlink_field_raw(record, attach_point, 0);
    result.has_attach_point = point && !point->is_null() && !point->is_none();
  });
  return result;
}
std::size_t count_subrecords(const fo4::Record& record, fo4::Signature signature) {
  return static_cast<std::size_t>(std::count_if( record.subrecords.begin(), record.subrecords.end(),
      [&](const fo4::Subrecord& sub) { return sub.signature == signature; }));
}
TEST_P(ItemModRecordsReal, RowsDecodeAndAuthoringLimitsHold) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path(directory) / GetParam();
  ASSERT_TRUE(std::filesystem::is_regular_file(path));
  auto plugin = fo4::read_plugin_file(path);
  std::size_t total = 0;
  for (const auto signature_text : k_signatures) {
    const auto signature = fo4::Signature::from_string(signature_text);
    const auto constraint = fo4::schema::record_authoring_constraint(signature);
    ASSERT_TRUE(constraint.has_value()) << signature_text;
    const auto rules = fo4::schema::authoring_subrecords(*constraint);
    const auto scalars = fo4::schema::scalar_fields(signature);
    const auto links = fo4::schema::formlink_fields(signature);
    fo4::visit_records(plugin, [&](const fo4::Record& record) {
      if (record.header.signature != signature) return;
      ++total;
      for (const auto& sub : record.subrecords) {
        for (const auto& field : scalars) {
          if (sub.signature != field.scalar.subrecord) continue;
          if (field.scalar.localized && plugin.header.tes4_flags.is_localized()) continue;
          if (field.scalar.payload_size != 0 && sub.data.size() != field.scalar.payload_size) {
            ADD_FAILURE() << GetParam() << ' ' << record.form_key.to_string() << ' ' << field.path << ": "
                          << sub.signature.to_string() << " is " << sub.data.size() << " bytes, expected " << field.scalar.payload_size;
            continue;
          }
          try {
            const auto bytes = fo4::schema::scalar_field_bytes(sub.data, field.scalar);
            if (bytes.empty()) continue;
            if (field.scalar.storage == fo4::schema::ScalarStorage::zstring && !field.scalar.embedded && (field.scalar.localized ||
                 fo4::schema::is_localized_field(signature, sub.signature))) {
              static_cast<void>( fo4::schema::read_localized_string(plugin, signature, sub.signature, sub));
              continue;
            }
            static_cast<void>(fo4::schema::decode_scalar(bytes, field.scalar));
          } catch (const std::exception& error) {
            ADD_FAILURE() << GetParam() << ' ' << record.form_key.to_string() << ' ' << field.path << ": " << error.what();
          }
        }
        for (const auto& field : links) {
          if (sub.signature != field.subrecord) continue;
          const auto& sizes = field.payload_sizes;
          if (sizes[0] != 0 && sub.data.size() != sizes[0] && sub.data.size() != sizes[1]) {
            ADD_FAILURE() << GetParam() << ' ' << record.form_key.to_string() << ' ' << field.path << ": "
                          << sub.signature.to_string() << " is " << sub.data.size() << " bytes";
          }
        }
      }
      for (const auto& rule : rules) {
        const auto count = count_subrecords(record, rule.signature);
        EXPECT_GE(count, static_cast<std::size_t>(rule.minimum)) << GetParam() << ' ' << record.form_key.to_string() << ' '
                                       << signature_text << ' ' << rule.signature.to_string();
        EXPECT_LE(count, static_cast<std::size_t>(rule.maximum)) << GetParam() << ' ' << record.form_key.to_string() << ' '
                                       << signature_text << ' ' << rule.signature.to_string();
      }
    });
  }
  if (std::string_view{GetParam()} == "Fallout4.esm") { EXPECT_GT(total, 0u); }
}
// Constraint: OMOD reads go through the generic OMOD\ rows (FLAT_WRAPPERS_FREEZE.md), so on every official OMOD the DATA run rows must line up with the counts in the DATA header, the form type must be one the schema names, and every include and attach parent slot word must resolve the way radicle_record_resolve_form_id resolves it.
TEST_P(ItemModRecordsReal, EveryObjectModReadsThroughTheGenericRows) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path(directory) / GetParam();
  ASSERT_TRUE(std::filesystem::is_regular_file(path));
  const auto plugin = fo4::read_plugin_file(path);
  const auto context = fo4::plugin_form_id_context(plugin);
  const auto scalar = [](std::string_view row) {
    auto field = fo4::schema::scalar_field_descriptor(row);
    EXPECT_TRUE(field.has_value()) << row;
    return field;
  };
  const auto include_count = scalar("OMOD\\IncludeCount");
  const auto property_count = scalar("OMOD\\PropertyCount");
  const auto form_type = scalar("OMOD\\FormType");
  const auto include_mod = scalar("OMOD\\IncludeMod");
  const auto include_minimum_level = scalar("OMOD\\IncludeMinimumLevel");
  const auto property_value_type = scalar("OMOD\\PropertyValueType");
  const auto attach_parent_slot = scalar("OMOD\\AttachParentSlot");
  const auto attach_point = fo4::schema::formlink_field_descriptor("OMOD\\AttachPoint");
  ASSERT_TRUE(include_count && property_count && form_type && include_mod && include_minimum_level && property_value_type && attach_parent_slot);
  ASSERT_TRUE(attach_point.has_value());
  const auto signature = fo4::Signature::from_string("OMOD");
  std::size_t object_mods = 0;
  std::size_t with_attach_point = 0;
  std::size_t include_rows = 0;
  std::size_t attach_parent_slot_rows = 0;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature != signature) return;
    ++object_mods;
    const auto where = std::string(GetParam()) + ' ' + record.form_key.to_string();
    const auto validation = validate_omod_record(plugin, record, context, *include_count, *property_count, *form_type,
                                                 *include_mod, *include_minimum_level, *property_value_type,
                                                 *attach_parent_slot, *attach_point);
    for (const auto& error : validation.errors) ADD_FAILURE() << where << ": " << error;
    include_rows += validation.include_rows;
    attach_parent_slot_rows += validation.attach_parent_slot_rows;
    if (validation.has_attach_point) ++with_attach_point;
  });
  RecordProperty("object_mods", std::to_string(object_mods));
  RecordProperty("object_mods_with_attach_point", std::to_string(with_attach_point));
  RecordProperty("include_rows", std::to_string(include_rows));
  RecordProperty("attach_parent_slot_rows", std::to_string(attach_parent_slot_rows));
  if (std::string_view{GetParam()} == "Fallout4.esm") {
    EXPECT_GT(object_mods, 0u);
    EXPECT_GT(with_attach_point, 0u);
    EXPECT_GT(include_rows, 0u);
  }
}
TEST(ItemModRecordsDecodeReal, EveryShippedObjectModPropertyRowMatchesTheGenericRowsAndTheResolveExport) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path(directory) / "Fallout4.esm";
  ASSERT_TRUE(std::filesystem::is_regular_file(path)) << path.string();
  const auto path_text = path.string();
  const char* paths[] = {path_text.c_str()};
  radicle_env* loaded = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &loaded), RADICLE_STATUS_OK) << radicle_last_error();
  const std::unique_ptr<radicle_env, void (*)(radicle_env*)> env(loaded, radicle_env_destroy);
  auto plugin = fo4::read_plugin_file(path);
  const auto scalar = [](std::string_view row) {
    auto field = fo4::schema::scalar_field_descriptor(row);
    EXPECT_TRUE(field.has_value()) << row;
    return field;
  };
  const auto property_value_type = scalar("OMOD\\PropertyValueType");
  const auto property_count = scalar("OMOD\\PropertyCount");
  const auto attach_point = fo4::schema::formlink_field_descriptor("OMOD\\AttachPoint");
  ASSERT_TRUE(property_value_type && property_count && attach_point);
  const auto signature = fo4::Signature::from_string("OMOD");
  std::size_t object_mods = 0;
  std::size_t property_rows = 0;
  std::size_t form_rows = 0;
  std::size_t attach_points = 0;
  std::size_t declared_mismatches = 0;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature != signature) return;
    ++object_mods;
    const auto where = record.form_key.to_string();
    const radicle_record* wired = nullptr;
    ASSERT_EQ(radicle_env_winner(env.get(), radicle_form_key{"Fallout4.esm", static_cast<std::uint32_t>(record.form_key.local().value())}, &wired),
              RADICLE_STATUS_OK) << where;
    radicle_omod_properties_info* info = nullptr;
    EXPECT_EQ(radicle_omod_properties_decode(env.get(), wired, &info), RADICLE_STATUS_OK) << where << ": " << radicle_last_error();
    if (info == nullptr) return;
    const std::unique_ptr<radicle_omod_properties_info, void (*)(radicle_omod_properties_info*)> owned_info(info, radicle_omod_properties_free);
    EXPECT_EQ(info->property_count, fo4::record_field_count(record, *property_value_type)) << where;
    const auto declared = fo4::record_scalar_text(plugin, record, *property_count, 0);
    if (declared && static_cast<std::size_t>(std::stoull(*declared)) != info->property_count) ++declared_mismatches;
    property_rows += info->property_count;
    for (std::size_t index = 0; index < info->property_count; ++index) {
      const auto& row = info->properties[index];
      if (row.value_type != 4 && row.value_type != 6) {
        EXPECT_EQ(row.value1_form.plugin, nullptr) << where << " property " << index;
        continue;
      }
      ++form_rows;
      std::uint32_t raw = 0;
      std::memcpy(&raw, row.value1, sizeof(raw));
      radicle_form_key resolved{nullptr, 0};
      ASSERT_EQ(radicle_record_resolve_form_id(env.get(), wired, raw, &resolved), RADICLE_STATUS_OK) << where << " property " << index;
      EXPECT_STREQ(row.value1_form.plugin, resolved.plugin) << where << " property " << index;
      EXPECT_EQ(row.value1_form.local_id, resolved.local_id) << where << " property " << index;
    }
    const auto point = fo4::record_formlink_field_raw(record, *attach_point, 0);
    if (!point || point->is_null() || point->is_none()) return;
    radicle_form_key resolved_point{nullptr, 0};
    ASSERT_EQ(radicle_record_resolve_form_id(env.get(), wired, point->value(), &resolved_point), RADICLE_STATUS_OK) << where;
    ASSERT_NE(resolved_point.plugin, nullptr) << where;
    ++attach_points;
  });
  RecordProperty("object_mods", std::to_string(object_mods));
  RecordProperty("property_rows", std::to_string(property_rows));
  RecordProperty("form_value_rows", std::to_string(form_rows));
  RecordProperty("attach_points", std::to_string(attach_points));
  EXPECT_GT(object_mods, 0u);
  EXPECT_GT(property_rows, 0u);
  EXPECT_GT(form_rows, 0u);
  EXPECT_GT(attach_points, 0u);
  EXPECT_EQ(declared_mismatches, 0u);
}
TEST(ItemModRecordsDecodeReal, SampledFalloutEsmObjectModAttachPointAndKeywordsDecodeThroughTheExport) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path(directory) / "Fallout4.esm";
  ASSERT_TRUE(std::filesystem::is_regular_file(path)) << path.string();
  const auto path_text = path.string();
  const char* paths[] = {path_text.c_str()};
  radicle_env* loaded = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &loaded), RADICLE_STATUS_OK) << radicle_last_error();
  const std::unique_ptr<radicle_env, void (*)(radicle_env*)> env(loaded, radicle_env_destroy);
  auto plugin = fo4::read_plugin_file(path);
  const auto signature = fo4::Signature::from_string("OMOD");
  const auto keywords = fo4::schema::formlink_list_descriptor(signature, "OMOD\\TargetOMODKeywords");
  const auto attach_point = fo4::schema::formlink_field_descriptor("OMOD\\AttachPoint");
  const auto property_value_type = fo4::schema::scalar_field_descriptor("OMOD\\PropertyValueType");
  ASSERT_TRUE(keywords && attach_point && property_value_type);
  bool found = false;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (found || record.header.signature != signature) return;
    const auto point = fo4::record_formlink_field_raw(record, *attach_point, 0);
    if (!point || point->is_null() || point->is_none()) return;
    const auto keyword_count = fo4::schema::record_formlink_list_size(plugin, record.form_key, *keywords);
    ASSERT_TRUE(keyword_count.has_value()) << record.form_key.to_string();
    if (*keyword_count == 0) return;
    found = true;
    const auto where = record.form_key.to_string();
    RecordProperty("sample_form", where);
    RecordProperty("target_keyword_count", std::to_string(*keyword_count));
    const radicle_record* wired = nullptr;
    ASSERT_EQ(radicle_env_winner(env.get(), radicle_form_key{"Fallout4.esm", static_cast<std::uint32_t>(record.form_key.local().value())}, &wired),
              RADICLE_STATUS_OK) << where;
    radicle_form_key resolved_point{nullptr, 0};
    ASSERT_EQ(radicle_record_resolve_form_id(env.get(), wired, point->value(), &resolved_point), RADICLE_STATUS_OK) << where;
    ASSERT_NE(resolved_point.plugin, nullptr) << where;
    RecordProperty("attach_point_plugin", resolved_point.plugin);
    RecordProperty("attach_point_local_id", std::to_string(resolved_point.local_id));
    radicle_omod_properties_info* info = nullptr;
    ASSERT_EQ(radicle_omod_properties_decode(env.get(), wired, &info), RADICLE_STATUS_OK) << where << ": " << radicle_last_error();
    ASSERT_NE(info, nullptr);
    EXPECT_EQ(info->property_count, fo4::record_field_count(record, *property_value_type)) << where;
    RecordProperty("property_row_count", std::to_string(info->property_count));
    radicle_omod_properties_free(info);
  });
  ASSERT_TRUE(found) << "Fallout4.esm has no OMOD with attach point and target keywords";
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, ItemModRecordsReal, testing::ValuesIn(fo4::test::kOfficialMasters));
}
}  // namespace sec_test_item_mod_records_real

namespace sec_test_sound_writer_real {
using fo4::test::esm::sig; using fo4::test::esm::Bytes;
namespace {
using Subs = std::vector<std::pair<std::string, Bytes>>;
class SoundWriterReal : public testing::TestWithParam<const char*> {};
constexpr int k_sweep_per_type = 60;
bool is_sound(fo4::Signature signature) {
  return signature == sig("SNDR") || signature == sig("SOUN") || signature == sig("MUSC") || signature == sig("FSTP") || signature == sig("FSTS");
}
bool rate_group_member(fo4::Signature signature) {
  return signature == sig("ITMS") || signature == sig("INTV") || signature == sig("FNAM") || signature == sig("ITME");
}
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
std::map<fo4::FormKey, Bytes> snapshot(const fo4::Plugin& plugin) {
  std::map<fo4::FormKey, Bytes> out;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature == sig("TES4")) { return; }
    out[record.form_key] = fo4::test::record_original_bytes(plugin, record);
  });
  return out;
}
fo4::Plugin sound_sample(const fo4::Plugin& full, const std::filesystem::path& path) {
  auto sample = fo4::make_empty_plugin(full.key.filename());
  sample.header = full.header;
  sample.tes4 = full.tes4;
  sample.original_data = full.original_data;
  std::map<std::string, fo4::Group> groups;
  fo4::visit_records(full, [&](const fo4::Record& record) {
    if (!is_sound(record.header.signature)) { return; }
    const auto type = record.header.signature.to_string();
    auto& group = groups[type];
    group.header.label = {std::byte{static_cast<unsigned char>(type[0])}, std::byte{static_cast<unsigned char>(type[1])},
                          std::byte{static_cast<unsigned char>(type[2])}, std::byte{static_cast<unsigned char>(type[3])}};
    group.children.emplace_back(record);
  });
  for (auto& [type, group] : groups) { sample.groups.push_back(std::move(group)); }
  sample = fo4::read_plugin(fo4::write_plugin(sample), path);
  fo4::assign_record_form_keys(sample);
  return sample;
}
void decode(const fo4::env::Environment& env, const fo4::env::RecordRef& ref) {
  const auto type = ref.record->header.signature;
  if (type == sig("SNDR")) { static_cast<void>(fo4::env::decode_sound_descriptor(env, ref)); }
  if (type == sig("SOUN")) { static_cast<void>(fo4::env::decode_sound_marker(env, ref)); }
  if (type == sig("MUSC")) { static_cast<void>(fo4::env::decode_music_type(env, ref)); }
  if (type == sig("FSTP")) { static_cast<void>(fo4::env::decode_footstep(env, ref)); }
  if (type == sig("FSTS")) { static_cast<void>(fo4::env::decode_footstep_set(env, ref)); }
}
}
TEST_P(SoundWriterReal, EveryOfficialRecordIsListedOrderedAndPreflightClean) {
  bool skip = false;
  const auto path = official(GetParam(), skip);
  if (skip) { GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data"; }
  record_game_build(detect_game_build(path.parent_path()));
  auto plugin = sound_sample(fo4::read_plugin_file(path), path);
  std::map<std::string, int> totals;
  std::vector<std::string> violators;
  int rate_group_records = 0;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (!is_sound(record.header.signature)) { return; }
    ++totals[record.header.signature.to_string()];
    const auto rules = fo4::schema::authoring_subrecords(*fo4::schema::record_authoring_constraint(record.header.signature));
    bool grouped = false;
    for (const auto& sub : record.subrecords) {
      const auto listed = std::any_of(rules.begin(), rules.end(), [&](const auto& rule) { return rule.signature == sub.signature; });
      if (!listed && record.header.signature == sig("SNDR") && rate_group_member(sub.signature)) {
        grouped = true;
        continue;
      }
      EXPECT_TRUE(listed) << record.form_key.to_string() << ' ' << sub.signature.to_string();
    }
    rate_group_records += grouped ? 1 : 0;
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
  RecordProperty("rate_group_records", rate_group_records);
}
TEST_P(SoundWriterReal, EveryScalarStringAndLinkPathEditsFirstAndLastSlotsWithoutTouchingOtherBytes) {
  bool skip = false;
  const auto path = official(GetParam(), skip);
  if (skip) { GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data"; }
  record_game_build(detect_game_build(path.parent_path()));
  const auto full = fo4::read_plugin_file(path);
  auto sample = sound_sample(full, path);
  const auto original = sample;
  std::map<fo4::FormKey, fo4::FormKey> self_targets;
  std::map<fo4::FormKey, std::vector<Bytes>> expected;
  std::map<std::string, int> edits;
  int derived_rows = 0;
  fo4::visit_records(original, [&](const fo4::Record& record) {
    if (!is_sound(record.header.signature)) { return; }
    auto& want = expected[record.form_key];
    for (const auto& sub : record.subrecords) { want.push_back(sub.data); }
    for (const auto& field : fo4::schema::scalar_fields(record.header.signature)) {
      SCOPED_TRACE(record.form_key.to_string() + ' ' + std::string(field.path));
      if (fo4::schema::is_derived_scalar_row(field.record, field.scalar.subrecord)) { ++derived_rows; continue; }
      const auto* live = fo4::find_record(sample, record.form_key);
      ASSERT_NE(live, nullptr);
      const auto slots = fo4::schema::resolve_field_slots(*live, fo4::schema::scalar_field_shape(field.scalar), field.scalar.address);
      std::set<std::size_t> picks;
      if (!slots.slots.empty()) { picks = {0, slots.slots.size() - 1}; }
      for (const auto index : picks) {
        const auto& slot = slots.slots[index];
        if (!slot.valid || slot.misfit) {
          EXPECT_EQ(fo4::set_record_scalar(sample, record.form_key, field, index, "1"), fo4::ScalarMutationStatus::subrecord_missing);
          continue;
        }
        if (field.scalar.storage == fo4::schema::ScalarStorage::zstring) {
          ASSERT_EQ(fo4::set_record_string(sample, record.form_key, field, index, "radicle\\edit.wav"), fo4::ScalarMutationStatus::updated);
          const std::string_view stored{"radicle\\edit.wav"};
          Bytes payload(reinterpret_cast<const std::byte*>(stored.data()), reinterpret_cast<const std::byte*>(stored.data()) + stored.size());
          payload.push_back(std::byte{0});
          want[slot.subrecord] = payload;
        } else {
          const auto existing = fo4::schema::scalar_slot_bytes(live->subrecords[slot.subrecord].data, slot, field.scalar);
          const std::string value = fo4::schema::encode_scalar("1", field.scalar) == Bytes(existing.begin(), existing.end()) ? "0" : "1";
          ASSERT_EQ(fo4::set_record_scalar(sample, record.form_key, field, index, value), fo4::ScalarMutationStatus::updated);
          const auto bytes = fo4::schema::encode_scalar(value, field.scalar);
          std::copy(bytes.begin(), bytes.end(), want[slot.subrecord].begin() + static_cast<std::ptrdiff_t>(slot.offset));
        }
        ++edits[std::string(field.path)];
      }
    }
    for (const auto& field : fo4::schema::formlink_fields(record.header.signature)) {
      SCOPED_TRACE(record.form_key.to_string() + ' ' + std::string(field.path));
      const fo4::schema::FieldShape shape{field.subrecord, field.offset, 4, 0, false};
      const auto* live = fo4::find_record(sample, record.form_key);
      ASSERT_NE(live, nullptr);
      const auto slots = fo4::schema::resolve_field_slots(*live, shape, field.address);
      if (slots.slots.empty()) { continue; }
      const auto index = slots.slots.size() - 1;
      const auto& slot = slots.slots[index];
      const auto targets = fo4::schema::formlink_field_targets(field);
      const bool self = std::find(targets.begin(), targets.end(), record.header.signature) != targets.end();
      if (!field.nullable && !self) { continue; }
      if (!slot.valid) {
        EXPECT_EQ(fo4::set_record_formlink_field(sample, record.form_key, field, index, record.form_key), fo4::FormLinkFieldMutationStatus::subrecord_missing);
        continue;
      }
      const auto target = field.nullable ? fo4::FormKey{} : record.form_key;
      const auto status = fo4::set_record_formlink_field(sample, record.form_key, field, index, target);
      ASSERT_TRUE(status == fo4::FormLinkFieldMutationStatus::updated || status == fo4::FormLinkFieldMutationStatus::unchanged);
      const auto raw = field.nullable ? 0u : record.header.form_id.value();
      for (std::size_t i = 0; i < 4; ++i) {
        want[slot.subrecord][slot.offset + i] = std::byte{static_cast<std::uint8_t>(raw >> (8 * i))};
      }
      ++edits[std::string(field.path)];
    }
  });
  const auto reread = fo4::read_plugin(fo4::write_plugin(sample), path);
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
    ++checked;
  }
  int total = 0;
  for (const auto& [name, count] : edits) { total += count; }
  RecordProperty("records", checked);
  RecordProperty("paths", static_cast<int>(edits.size()));
  RecordProperty("edits", total);
  RecordProperty("derived_rows", derived_rows);
}
TEST_P(SoundWriterReal, LinksAndOptionalSubrecordsEditOfficialRecordsAndKeepEveryOtherRecordByteIdentical) {
  bool skip = false;
  const auto path = official(GetParam(), skip);
  if (skip) { GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data"; }
  record_game_build(detect_game_build(path.parent_path()));
  auto plugin = fo4::read_plugin_file(path);
  fo4::assign_record_form_keys(plugin);
  const auto original = snapshot(plugin);
  const auto field = [](const char* name) { return *fo4::schema::formlink_field_descriptor(name); };
  std::vector<std::pair<std::string, fo4::FormKey>> targets;
  std::map<std::string, fo4::FormKey> first;
  std::map<std::string, int> per_type;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (!is_sound(record.header.signature)) { return; }
    const auto type = record.header.signature.to_string();
    first.emplace(type, record.form_key);
    const bool grouped = std::any_of(record.subrecords.begin(), record.subrecords.end(),
                                     [](const fo4::Subrecord& sub) { return sub.signature == sig("ITMS"); });
    if (per_type[type]++ < k_sweep_per_type || grouped) { targets.emplace_back(type, record.form_key); }
  });
  if (targets.empty()) {
    const auto bytes = fo4::write_plugin(plugin);
    const auto original_bytes = fo4::plugin_original_bytes(plugin);
    EXPECT_EQ(bytes, Bytes(original_bytes.begin(), original_bytes.end()));
  }
  const auto changed = [](fo4::FormLinkFieldMutationStatus status) {
    return status == fo4::FormLinkFieldMutationStatus::updated || status == fo4::FormLinkFieldMutationStatus::unchanged;
  };
  const auto list_changed = [](fo4::schema::FormLinkListMutationStatus status) {
    return status == fo4::schema::FormLinkListMutationStatus::updated || status == fo4::schema::FormLinkListMutationStatus::unchanged;
  };
  int edits = 0, added = 0, removed = 0;
  std::set<fo4::FormKey> touched;
  for (const auto& [type, record] : targets) {
    SCOPED_TRACE(record.to_string());
    const auto start = subs_of(plugin, record);
    const auto has = [&](const char* name) { return std::any_of(start.begin(), start.end(), [&](const auto& sub) { return sub.first == name; }); };
    const auto grouped = has("ITMS");
    if (type == "SNDR") {
      if (has("DNAM")) {
        const auto n = *fo4::record_field_count(plugin, record, "SNDR\\Descriptors");
        EXPECT_TRUE(list_changed(fo4::schema::set_record_formlink_list_element(plugin, record, *fo4::schema::formlink_list_descriptor(fo4::Signature::from_string("SNDR"), "SNDR\\Descriptors"), n - 1, first.at("SNDR"))));
        ++edits;
      }
      EXPECT_EQ(fo4::remove_record_subrecord(plugin, record, sig("CNAM"), 0), fo4::SubrecordRemoveStatus::not_authorable);
      EXPECT_EQ(fo4::remove_record_subrecord(plugin, record, sig("BNAM"), 0), fo4::SubrecordRemoveStatus::not_authorable);
      if (grouped) {
        EXPECT_EQ(fo4::add_record_subrecord(plugin, record, sig("NNAM")), fo4::SubrecordAddStatus::unknown_order);
        EXPECT_TRUE(changed(fo4::set_record_formlink_field(plugin, record, field("SNDR\\BaseDescriptor"), 0, first.at("SNDR"))));
        ++edits;
      } else if (!has("NNAM")) {
        ASSERT_EQ(fo4::add_record_subrecord(plugin, record, sig("NNAM")), fo4::SubrecordAddStatus::added);
        ASSERT_EQ(fo4::set_record_string(plugin, record, "SNDR\\Notes", 0, "radicle"), fo4::ScalarMutationStatus::updated);
        ++added;
      }
      if (has("ANAM") && !grouped) {
        ASSERT_EQ(fo4::add_record_subrecord(plugin, record, sig("ANAM")), fo4::SubrecordAddStatus::added);
        const auto n = *fo4::record_field_count(plugin, record, "SNDR\\Sounds");
        ASSERT_EQ(fo4::remove_record_subrecord(plugin, record, sig("ANAM"), n - 1), fo4::SubrecordRemoveStatus::removed);
      }
    } else if (type == "SOUN") {
      if (has("REPT")) {
        ASSERT_EQ(fo4::remove_record_subrecord(plugin, record, sig("REPT"), 0), fo4::SubrecordRemoveStatus::removed);
        ++removed;
      } else {
        ASSERT_EQ(fo4::add_record_subrecord(plugin, record, sig("REPT")), fo4::SubrecordAddStatus::added);
        ++added;
      }
      EXPECT_EQ(fo4::remove_record_subrecord(plugin, record, sig("SDSC"), 0), fo4::SubrecordRemoveStatus::below_minimum);
      EXPECT_TRUE(changed(fo4::set_record_formlink_field(plugin, record, field("SOUN\\SoundDescriptor"), 0, first.at("SNDR"))));
      ++edits;
    } else if (type == "MUSC") {
      if (has("TNAM")) {
        EXPECT_TRUE(list_changed(fo4::schema::set_record_formlink_list_element(plugin, record, *fo4::schema::formlink_list_descriptor(fo4::Signature::from_string("MUSC"), "MUSC\\Tracks"), 0, fo4::FormKey{})));
        ++edits;
      } else {
        ASSERT_EQ(fo4::add_record_subrecord(plugin, record, sig("TNAM")), fo4::SubrecordAddStatus::added);
        ++added;
      }
      EXPECT_EQ(fo4::remove_record_subrecord(plugin, record, sig("PNAM"), 0), fo4::SubrecordRemoveStatus::below_minimum);
    } else if (type == "FSTP") {
      EXPECT_TRUE(changed(fo4::set_record_formlink_field(plugin, record, field("FSTP\\ImpactDataSet"), 0, fo4::FormKey{})));
      ++edits;
    } else {
      const auto n = *fo4::record_field_count(plugin, record, "FSTS\\Footsteps");
      ASSERT_GT(n, 0u);
      EXPECT_TRUE(changed(fo4::set_record_formlink_field(plugin, record, field("FSTS\\Footsteps"), n - 1, first.at("FSTP"))));
      EXPECT_EQ(fo4::remove_record_subrecord(plugin, record, sig("DATA"), 0), fo4::SubrecordRemoveStatus::not_authorable);
      ++edits;
    }
    touched.insert(record);
  }
  auto reread = fo4::read_plugin(fo4::write_plugin(plugin), path);
  fo4::assign_record_form_keys(reread);
  const auto after = snapshot(reread);
  for (const auto& [record, data] : original) {
    if (touched.count(record)) { continue; }
    ASSERT_TRUE(after.count(record)) << record.to_string();
    EXPECT_EQ(after.at(record), data) << record.to_string();
  }
  const auto edited_sample = sound_sample(reread, path);
  for (const auto& [type, record] : targets) {
    SCOPED_TRACE(record.to_string());
    EXPECT_EQ(subs_of(reread, record), subs_of(plugin, record));
    for (const auto& issue : fo4::schema::preflight_authoring_record(edited_sample, record)) {
      EXPECT_NE(issue.severity, fo4::schema::PreflightSeverity::error) << issue.path;
    }
  }
  const auto root = std::filesystem::temp_directory_path() / ("radicle_sound_real_" + std::string(GetParam()));
  std::filesystem::create_directories(root);
  fo4::write_plugin_file(reread, root / GetParam());
  {
    const std::filesystem::path paths[] = {root / GetParam()};
    const auto env = fo4::env::Environment::load(paths);
    for (const auto* ref : env.plugin_records(0)) {
      if (!is_sound(ref->record->header.signature)) { continue; }
      SCOPED_TRACE(ref->record->form_key.to_string());
      EXPECT_NO_THROW(decode(env, *ref));
    }
  }
  std::error_code error;
  std::filesystem::remove_all(root, error);
  RecordProperty("link_edits", edits);
  RecordProperty("subrecords_added", added);
  RecordProperty("subrecords_removed", removed);
  RecordProperty("records_edited", static_cast<int>(targets.size()));
}
TEST_P(SoundWriterReal, AddsAndRemovesFilesAndBaseLinksOnOfficialDescriptors) {
  bool skip = false;
  const auto path = official(GetParam(), skip);
  if (skip) { GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data"; }
  record_game_build(detect_game_build(path.parent_path()));
  auto sample = sound_sample(fo4::read_plugin_file(path), path);
  auto original = sample;
  int file_edits = 0;
  int base_edits = 0;
  bool base_proven = false;
  std::vector<fo4::FormKey> touched;
  fo4::FormKey first_descriptor{};
  fo4::visit_records(original, [&](const fo4::Record& record) {
    if (record.header.signature != sig("SNDR")) { return; }
    if (first_descriptor.owner().empty()) first_descriptor = record.form_key;
    const auto subs = subs_of(original, record.form_key);
    bool has_rate_group = false;
    bool auto_weapon = false;
    for (const auto& [name, bytes] : subs) {
      if (rate_group_member(sig(name.c_str()))) has_rate_group = true;
      if (name == "CNAM" && bytes.size() == 4) {
        std::uint32_t kind = 0;
        std::memcpy(&kind, bytes.data(), 4);
        auto_weapon = kind == 0xED157AE3u;
      }
    }
    const auto* live = fo4::find_record(sample, record.form_key);
    ASSERT_NE(live, nullptr);
    if (!has_rate_group || file_edits != 0) {
      if (auto_weapon && !base_proven) {
        const auto snapshot = *live;
        const auto removed = fo4::remove_sound_descriptor_base(sample, record.form_key);
        if (removed == fo4::SoundDescriptorMutationStatus::updated) {
          const auto added = fo4::add_sound_descriptor_base(sample, record.form_key, first_descriptor);
          if (added == fo4::SoundDescriptorMutationStatus::updated) {
            const auto restored = fo4::remove_sound_descriptor_base(sample, record.form_key);
            if (restored == fo4::SoundDescriptorMutationStatus::updated) {
              base_proven = true;
              ++base_edits;
              touched.push_back(record.form_key);
            }
          }
        }
        if (subs_of(sample, record.form_key) != subs_of(original, record.form_key)) {
          fo4::Record* restore = nullptr;
          fo4::visit_records(sample, [&](fo4::Record& candidate) {
            if (restore == nullptr && candidate.form_key == record.form_key) restore = &candidate;
          });
          if (restore != nullptr) *restore = snapshot;
        }
      }
      return;
    }
    if (fo4::add_sound_descriptor_file(sample, record.form_key, "radicle\\real.wav") != fo4::SoundDescriptorMutationStatus::updated) { return; }
    const auto* record_now = fo4::find_record(sample, record.form_key);
    ASSERT_NE(record_now, nullptr);
    bool found_file = false;
    for (const auto& sub : record_now->subrecords) {
      if (sub.signature.to_string() != "ANAM") continue;
      const std::string_view text(reinterpret_cast<const char*>(sub.data.data()), sub.data.size());
      if (!text.empty() && text.back() == '\0' && text.substr(0, text.size() - 1) == "radicle\\real.wav") { found_file = true; }
    }
    EXPECT_TRUE(found_file);
    std::size_t file_index = 0;
    std::size_t seen = 0;
    for (const auto& sub : record_now->subrecords) {
      if (sub.signature.to_string() != "ANAM") continue;
      const std::string_view text(reinterpret_cast<const char*>(sub.data.data()), sub.data.size());
      if (!text.empty() && text.back() == '\0' && text.substr(0, text.size() - 1) == "radicle\\real.wav") { file_index = seen; }
      ++seen;
    }
    EXPECT_EQ(fo4::remove_sound_descriptor_file(sample, record.form_key, file_index), fo4::SoundDescriptorMutationStatus::updated);
    const auto restored = subs_of(sample, record.form_key);
    EXPECT_EQ(restored, subs);
    ++file_edits;
    touched.push_back(record.form_key);
  });
  for (const auto& key : touched) {
    const auto* live = fo4::find_record(sample, key);
    ASSERT_NE(live, nullptr);
    const auto before = subs_of(original, key);
    const auto after = subs_of(sample, key);
    EXPECT_EQ(after, before) << key.to_string();
  }
  const auto reread = fo4::read_plugin(fo4::write_plugin(sample), path);
  for (const auto& key : touched) {
    const auto* live = fo4::find_record(reread, key);
    ASSERT_NE(live, nullptr);
    EXPECT_EQ(subs_of(reread, key), subs_of(original, key)) << key.to_string();
  }
  RecordProperty("file_edits", file_edits);
  RecordProperty("base_edits", base_edits);
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, SoundWriterReal, testing::ValuesIn(fo4::test::kOfficialMasters));
}  // namespace sec_test_sound_writer_real

namespace sec_test_settlement_blueprint_real {
// Must catch: a blueprint item id that names a placed reference instead of a base object, which would map nothing in a real load order.
TEST(SettlementBlueprintReal, WorkshopItemIdsAreBaseRecordsInTheMasterPlugin) {
  FO4_REQUIRE_DATA_DIR(data_dir, "set FO4_DATA_DIR to installed Fallout 4 data");
  const auto master = std::filesystem::path{data_dir} / "Fallout4.esm";
  if (!std::filesystem::exists(master)) GTEST_SKIP() << "Fallout4.esm is not in FO4_DATA_DIR";
  const std::filesystem::path paths[] = {master};
  const auto env = fo4::env::Environment::load(paths);
  nlohmann::json items = nlohmann::json::array();
  for (const char* id : {"14FBCD", "12EA9B", "157FEB"}) {
    items.push_back({{"name", id}, {"plugin_name", "Fallout4.esm"}, {"FormID", id}, {"posX", 0.0}, {"posY", 0.0},
                     {"posZ", 0.0}, {"rotX", 0.0}, {"rotY", 0.0}, {"rotZ", 0.0}});
  }
  const auto blueprint = fo4::forms::parse_settlement_blueprint(nlohmann::json{{"items", items}}.dump());
  for (const auto& entry : blueprint.items) {
    const auto* winner = env.winner(fo4::FormKey{env.plugins()[0].key, fo4::LocalFormId{static_cast<std::uint32_t>(std::stoul(entry.form_id, nullptr, 16))}});
    ASSERT_NE(winner, nullptr) << entry.form_id;
    const auto signature = winner->record->header.signature.to_string();
    EXPECT_EQ(signature, "FURN") << entry.form_id;
  }
}
}  // namespace sec_test_settlement_blueprint_real
