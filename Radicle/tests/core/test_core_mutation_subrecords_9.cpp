#include "core_test_common.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/core/plugin_key.hpp"
#include <variant>
#include "fo4/schema/scalar.hpp"
#include "fo4/forms/copy_as_wrapper.hpp"
#include "fo4/forms/leveled_list.hpp"
namespace sec_test_subrecord_copy {
namespace {
constexpr auto k_armo = fo4::Signature::from_string("ARMO");
constexpr auto k_icon = fo4::Signature::from_string("ICON");
constexpr auto k_full = fo4::Signature::from_string("FULL");
constexpr auto k_eitm = fo4::Signature::from_string("EITM");
std::vector<std::byte> payload(std::uint8_t value) {
  return {std::byte{value}, std::byte{value}, std::byte{0}};
}
fo4::Record& only_record(fo4::Plugin& plugin) {
  return std::get<fo4::Record>(plugin.groups.front().children.front());
}
std::vector<std::vector<std::byte>> icons(const fo4::Plugin& plugin, const fo4::FormKey& key) {
  std::vector<std::vector<std::byte>> out;
  const auto* record = fo4::find_record(plugin, key);
  if (record == nullptr) return out;
  for (const auto& sub : record->subrecords) {
    if (sub.signature == k_icon) out.push_back(sub.data);
  }
  return out;
}
std::vector<std::vector<std::byte>> fulls(const fo4::Plugin& plugin, const fo4::FormKey& key) {
  std::vector<std::vector<std::byte>> out;
  const auto* record = fo4::find_record(plugin, key);
  if (record == nullptr) return out;
  for (const auto& sub : record->subrecords) {
    if (sub.signature == k_full) out.push_back(sub.data);
  }
  return out;
}
std::vector<std::vector<std::byte>> subrecords(const fo4::Plugin& plugin, const fo4::FormKey& key, fo4::Signature signature) {
  std::vector<std::vector<std::byte>> out;
  const auto* record = fo4::find_record(plugin, key);
  if (record == nullptr) return out;
  for (const auto& sub : record->subrecords) {
    if (sub.signature == signature) out.push_back(sub.data);
  }
  return out;
}
}  // namespace
TEST(SubrecordCopy, ReplacesAnOccurrenceTheDestinationAlreadyHas) {
  auto source = fo4::make_empty_plugin("Source.esp");
  const auto sourceKey = fo4::create_record(source, k_armo, "SourceArmor").key;
  only_record(source).subrecords.push_back({k_icon, payload(7), false});
  auto target = fo4::make_empty_plugin("Target.esp");
  const auto targetKey = fo4::create_record(target, k_armo, "TargetArmor").key;
  only_record(target).subrecords.push_back({k_icon, payload(3), false});
  ASSERT_EQ(fo4::copy_record_subrecord(target, targetKey, source, sourceKey, k_icon, 0),
            fo4::SubrecordCopyStatus::copied);
  const auto after = icons(target, targetKey);
  ASSERT_EQ(after.size(), 1u);
  EXPECT_EQ(after.front(), payload(7));
}
TEST(SubrecordCopy, AddsAMissingOccurrenceInSchemaOrderWhenTheDestinationLacksIt) {
  auto source = fo4::make_empty_plugin("Source.esp");
  const auto sourceKey = fo4::create_record(source, k_armo, "SourceArmor").key;
  only_record(source).subrecords.push_back({k_icon, payload(7), false});
  auto target = fo4::make_empty_plugin("Target.esp");
  const auto targetKey = fo4::create_record(target, k_armo, "TargetArmor").key;
  ASSERT_TRUE(icons(target, targetKey).empty());
  ASSERT_EQ(fo4::copy_record_subrecord(target, targetKey, source, sourceKey, k_icon, 0),
            fo4::SubrecordCopyStatus::copied);
  const auto after = icons(target, targetKey);
  ASSERT_EQ(after.size(), 1u);
  EXPECT_EQ(after.front(), payload(7));
}
TEST(SubrecordCopy, RefusesAnOccurrenceTheSourceDoesNotHaveWithoutWriting) {
  auto source = fo4::make_empty_plugin("Source.esp");
  const auto sourceKey = fo4::create_record(source, k_armo, "SourceArmor").key;
  auto target = fo4::make_empty_plugin("Target.esp");
  const auto targetKey = fo4::create_record(target, k_armo, "TargetArmor").key;
  EXPECT_EQ(fo4::copy_record_subrecord(target, targetKey, source, sourceKey, k_icon, 0),
            fo4::SubrecordCopyStatus::source_occurrence_missing);
  EXPECT_TRUE(icons(target, targetKey).empty());
}
TEST(SubrecordCopy, RefusesALocalizedStringIdAcrossPluginsWithoutWriting) {
  auto source = fo4::set_plugin_localized_flag(fo4::make_empty_plugin("Source.esp"), true);
  const auto sourceKey = fo4::create_record(source, k_armo, "SourceArmor").key;
  only_record(source).subrecords.push_back(
      {k_full, {std::byte{1}, std::byte{0}, std::byte{0}, std::byte{0}}, false});
  auto target = fo4::set_plugin_localized_flag(fo4::make_empty_plugin("Target.esp"), true);
  const auto targetKey = fo4::create_record(target, k_armo, "TargetArmor").key;
  const std::vector<std::byte> targetId{std::byte{9}, std::byte{0}, std::byte{0}, std::byte{0}};
  only_record(target).subrecords.push_back({k_full, targetId, false});
  EXPECT_EQ(fo4::copy_record_subrecord(target, targetKey, source, sourceKey, k_full, 0),
            fo4::SubrecordCopyStatus::localized_mismatch);
  const auto after = fulls(target, targetKey);
  ASSERT_EQ(after.size(), 1u);
  EXPECT_EQ(after.front(), targetId);
}
TEST(SubrecordCopy, RefusesAnInlineStringIntoALocalizedPluginWithoutWriting) {
  const std::vector<std::byte> sourceText{std::byte{'A'}, std::byte{'x'}, std::byte{0}};
  auto source = fo4::make_empty_plugin("Source.esp");
  const auto sourceKey = fo4::create_record(source, k_armo, "SourceArmor").key;
  only_record(source).subrecords.push_back({k_full, sourceText, false});
  auto target = fo4::set_plugin_localized_flag(fo4::make_empty_plugin("Target.esp"), true);
  const auto targetKey = fo4::create_record(target, k_armo, "TargetArmor").key;
  const std::vector<std::byte> targetId{std::byte{9}, std::byte{0}, std::byte{0}, std::byte{0}};
  only_record(target).subrecords.push_back({k_full, targetId, false});
  EXPECT_EQ(fo4::copy_record_subrecord(target, targetKey, source, sourceKey, k_full, 0),
            fo4::SubrecordCopyStatus::localized_mismatch);
  const auto after = fulls(target, targetKey);
  ASSERT_EQ(after.size(), 1u);
  EXPECT_EQ(after.front(), targetId);
}
TEST(SubrecordCopy, AllowsAnInlineStringBetweenNonLocalizedPlugins) {
  const std::vector<std::byte> sourceText{std::byte{'A'}, std::byte{'x'}, std::byte{0}};
  auto source = fo4::make_empty_plugin("Source.esp");
  const auto sourceKey = fo4::create_record(source, k_armo, "SourceArmor").key;
  only_record(source).subrecords.push_back({k_full, sourceText, false});
  auto target = fo4::make_empty_plugin("Target.esp");
  const auto targetKey = fo4::create_record(target, k_armo, "TargetArmor").key;
  only_record(target).subrecords.push_back(
      {k_full, {std::byte{'O'}, std::byte{0}}, false});
  ASSERT_EQ(fo4::copy_record_subrecord(target, targetKey, source, sourceKey, k_full, 0),
            fo4::SubrecordCopyStatus::copied);
  const auto after = fulls(target, targetKey);
  ASSERT_EQ(after.size(), 1u);
  EXPECT_EQ(after.front(), sourceText);
}
TEST(SubrecordCopy, RefusesALinkToARecordInAPluginThatIsNotAMasterWithoutWriting) {
  auto source = fo4::remap_plugin_masters(fo4::make_empty_plugin("Source.esp"),
                                          {fo4::PluginKey::from_filename("Fallout4.esm"),
                                           fo4::PluginKey::from_filename("Stranger.esm")});
  const auto sourceKey = fo4::create_record(source, k_armo, "SourceArmor").key;
  only_record(source).subrecords.push_back({k_eitm, {std::byte{0}, std::byte{8}, std::byte{0}, std::byte{1}}, false});
  auto target = fo4::remap_plugin_masters(fo4::make_empty_plugin("Target.esp"),
                                          {fo4::PluginKey::from_filename("Fallout4.esm")});
  const auto targetKey = fo4::create_record(target, k_armo, "TargetArmor").key;
  const std::vector<std::byte> targetLink{std::byte{9}, std::byte{9}, std::byte{9}, std::byte{9}};
  only_record(target).subrecords.push_back({k_eitm, targetLink, false});
  EXPECT_EQ(fo4::copy_record_subrecord(target, targetKey, source, sourceKey, k_eitm, 0),
            fo4::SubrecordCopyStatus::owner_not_master);
  EXPECT_EQ(subrecords(target, targetKey, k_eitm), std::vector<std::vector<std::byte>>{targetLink});
}
// Detects: a copy that links to an unmastered plugin must report that owner in missing_owners without writing, and must copy once the owner is declared.
TEST(SubrecordCopy, ReportsTheUnmasteredOwnerWithoutWritingAndCopiesOnceItIsMastered) {
  auto source = fo4::remap_plugin_masters(fo4::make_empty_plugin("Source.esp"),
                                          {fo4::PluginKey::from_filename("Fallout4.esm"),
                                           fo4::PluginKey::from_filename("Stranger.esm")});
  const auto sourceKey = fo4::create_record(source, k_armo, "SourceArmor").key;
  only_record(source).subrecords.push_back({k_eitm, {std::byte{0}, std::byte{8}, std::byte{0}, std::byte{1}}, false});
  auto target = fo4::remap_plugin_masters(fo4::make_empty_plugin("Target.esp"),
                                          {fo4::PluginKey::from_filename("Fallout4.esm")});
  const auto targetKey = fo4::create_record(target, k_armo, "TargetArmor").key;
  const std::vector<std::byte> targetLink{std::byte{9}, std::byte{9}, std::byte{9}, std::byte{9}};
  only_record(target).subrecords.push_back({k_eitm, targetLink, false});
  std::vector<fo4::PluginKey> missing;
  EXPECT_EQ(fo4::copy_record_subrecord(target, targetKey, source, sourceKey, k_eitm, 0, {&missing}),
            fo4::SubrecordCopyStatus::owner_not_master);
  EXPECT_EQ(missing, std::vector<fo4::PluginKey>{fo4::PluginKey::from_filename("Stranger.esm")});
  EXPECT_EQ(subrecords(target, targetKey, k_eitm), std::vector<std::vector<std::byte>>{targetLink});
  auto mastered = fo4::remap_plugin_masters(fo4::make_empty_plugin("Target.esp"),
                                            {fo4::PluginKey::from_filename("Fallout4.esm"),
                                             fo4::PluginKey::from_filename("Stranger.esm")});
  const auto masteredKey = fo4::create_record(mastered, k_armo, "TargetArmor").key;
  only_record(mastered).subrecords.push_back({k_eitm, targetLink, false});
  ASSERT_EQ(fo4::copy_record_subrecord(mastered, masteredKey, source, sourceKey, k_eitm, 0),
            fo4::SubrecordCopyStatus::copied);
  const std::vector<std::byte> expected{std::byte{0}, std::byte{8}, std::byte{0}, std::byte{1}};
  EXPECT_EQ(subrecords(mastered, masteredKey, k_eitm), std::vector<std::vector<std::byte>>{expected});
}
TEST(SubrecordCopy, ReencodesALinkToASharedMasterToTheDestinationsOwnMasterIndex) {
  auto source = fo4::remap_plugin_masters(fo4::make_empty_plugin("Source.esp"),
                                          {fo4::PluginKey::from_filename("Fallout4.esm"),
                                           fo4::PluginKey::from_filename("Shared.esm")});
  const auto sourceKey = fo4::create_record(source, k_armo, "SourceArmor").key;
  only_record(source).subrecords.push_back({k_eitm, {std::byte{0}, std::byte{8}, std::byte{0}, std::byte{1}}, false});
  auto target = fo4::remap_plugin_masters(fo4::make_empty_plugin("Target.esp"),
                                          {fo4::PluginKey::from_filename("Shared.esm"),
                                           fo4::PluginKey::from_filename("Fallout4.esm")});
  const auto targetKey = fo4::create_record(target, k_armo, "TargetArmor").key;
  only_record(target).subrecords.push_back({k_eitm, {std::byte{9}, std::byte{9}, std::byte{9}, std::byte{9}}, false});
  ASSERT_EQ(fo4::copy_record_subrecord(target, targetKey, source, sourceKey, k_eitm, 0),
            fo4::SubrecordCopyStatus::copied);
  const std::vector<std::byte> expected{std::byte{0}, std::byte{8}, std::byte{0}, std::byte{0}};
  EXPECT_EQ(subrecords(target, targetKey, k_eitm), std::vector<std::vector<std::byte>>{expected});
}
TEST(SubrecordCopy, ReportsMissingRecordsAndUnreachableOccurrencesWithoutWriting) {
  auto source = fo4::make_empty_plugin("Source.esp");
  const auto sourceKey = fo4::create_record(source, k_armo, "SourceArmor").key;
  only_record(source).subrecords.push_back({k_icon, payload(7), false});
  only_record(source).subrecords.push_back({k_icon, payload(8), false});
  auto target = fo4::make_empty_plugin("Target.esp");
  const auto targetKey = fo4::create_record(target, k_armo, "TargetArmor").key;
  EXPECT_EQ(fo4::copy_record_subrecord(target, fo4::FormKey::parse("000999:Target.esp"), source, sourceKey, k_icon, 0),
            fo4::SubrecordCopyStatus::record_missing);
  EXPECT_EQ(fo4::copy_record_subrecord(target, targetKey, source, fo4::FormKey::parse("000999:Source.esp"), k_icon, 0),
            fo4::SubrecordCopyStatus::source_missing);
  EXPECT_EQ(fo4::copy_record_subrecord(target, targetKey, source, sourceKey, k_icon, 1),
            fo4::SubrecordCopyStatus::occurrence_unreachable);
  EXPECT_TRUE(icons(target, targetKey).empty());
}
}  // namespace sec_test_subrecord_copy
namespace sec_test_uncounted_arrays {
namespace {
using Bytes = std::vector<std::byte>;
using fo4::test::ByteWriter;
constexpr auto k_clmt = fo4::Signature::from_string("CLMT");
constexpr auto k_acti = fo4::Signature::from_string("ACTI");
constexpr auto k_wlst = fo4::Signature::from_string("WLST");
constexpr auto k_prps = fo4::Signature::from_string("PRPS");
fo4::FormKey climate_key() { return fo4::FormKey::parse("000A01:Patch.esp"); }
fo4::FormKey activator_key() { return fo4::FormKey::parse("000A02:Patch.esp"); }
struct WeatherEntry {
  std::uint32_t weather;
  std::int32_t chance;
  std::uint32_t global;
};
Bytes weather_payload(std::initializer_list<WeatherEntry> entries) {
  ByteWriter out;
  for (const auto& [weather, chance, global] : entries) {
    out.u32(weather);
    out.i32(chance);
    out.u32(global);
  }
  return out.bytes;
}
Bytes property_payload(std::initializer_list<std::pair<std::uint32_t, float>> entries) {
  ByteWriter out;
  for (const auto& [actor_value, value] : entries) {
    out.u32(actor_value);
    out.f32(value);
  }
  return out.bytes;
}
Bytes make_plugin(const Bytes& weather, const Bytes& properties) {
  ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto clmt_group = fo4::test::begin_group(out, "CLMT", 0);
  const auto clmt = fo4::test::begin_record(out, "CLMT", 0, 0x00000A01);
  fo4::test::write_subrecord(out, "WLST", weather);
  fo4::test::end_record(out, clmt);
  fo4::test::end_group(out, clmt_group);
  const auto acti_group = fo4::test::begin_group(out, "ACTI", 0);
  const auto acti = fo4::test::begin_record(out, "ACTI", 0, 0x00000A02);
  fo4::test::write_subrecord(out, "PRPS", properties);
  fo4::test::end_record(out, acti);
  fo4::test::end_group(out, acti_group);
  return out.bytes;
}
Bytes payload(const fo4::Plugin& plugin, const fo4::FormKey& key, fo4::Signature signature) {
  const auto* record = fo4::find_record(plugin, key);
  if (record == nullptr) return {};
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature == signature) return subrecord.data;
  }
  return {};
}
std::uint32_t u32_at(const Bytes& data, std::size_t offset) {
  std::uint32_t value{};
  std::memcpy(&value, data.data() + offset, sizeof value);
  return value;
}
std::int32_t i32_at(const Bytes& data, std::size_t offset) {
  return static_cast<std::int32_t>(u32_at(data, offset));
}
float f32_at(const Bytes& data, std::size_t offset) {
  float value{};
  std::memcpy(&value, data.data() + offset, sizeof value);
  return value;
}
fo4::schema::CountedArrayDescriptor weather_types() {
  return fo4::schema::counted_array_descriptor(k_clmt, "CLMT\\WeatherTypes").value();
}
fo4::schema::CountedArrayDescriptor properties() {
  return fo4::schema::counted_array_descriptor(k_acti, "ACTI\\Properties").value();
}
fo4::Plugin reread(const fo4::Plugin& plugin) {
  return fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
}
}  // namespace
TEST(UncountedArray, DescriptorHasNoCountSubrecord) {
  const auto array = weather_types();
  EXPECT_EQ(array.record, k_clmt);
  EXPECT_EQ(array.subrecord, k_wlst);
  EXPECT_EQ(array.count_subrecord, fo4::Signature{});
  EXPECT_EQ(array.stride, 12u);
  EXPECT_FALSE(fo4::schema::is_counted_array_count_subrecord(k_clmt, fo4::Signature{}));
  EXPECT_FALSE(fo4::schema::is_counted_array_count_subrecord(k_clmt, k_wlst));
  EXPECT_EQ(properties().stride, 8u);
}
TEST(UncountedArray, InsertAtFrontZeroFillsAndKeepsTheOldEntry) {
  auto plugin = fo4::read_plugin(make_plugin(weather_payload({{0x00000A10u, 7, 0x00000A11u}}), {}), "Patch.esp");
  EXPECT_EQ(fo4::insert_record_counted_element(plugin, climate_key(), weather_types(), 0),
            fo4::CountedArrayMutationStatus::updated);
  const auto data = payload(reread(plugin), climate_key(), k_wlst);
  ASSERT_EQ(data.size(), 24u);
  EXPECT_EQ(u32_at(data, 0), 0u);
  EXPECT_EQ(i32_at(data, 4), 0);
  EXPECT_EQ(u32_at(data, 8), 0u);
  EXPECT_EQ(u32_at(data, 12), 0x00000A10u);
  EXPECT_EQ(i32_at(data, 16), 7);
  EXPECT_EQ(u32_at(data, 20), 0x00000A11u);
}
TEST(UncountedArray, InsertAtEndAppendsAndEditsTheNewMember) {
  auto plugin = fo4::read_plugin(make_plugin(weather_payload({{0x00000A10u, 7, 0x00000A11u}}), {}), "Patch.esp");
  EXPECT_EQ(fo4::insert_record_counted_element(plugin, climate_key(), weather_types(), 1),
            fo4::CountedArrayMutationStatus::updated);
  const auto chance = fo4::schema::scalar_field_descriptor("CLMT\\WeatherChance").value();
  EXPECT_EQ(fo4::set_record_scalar(plugin, climate_key(), chance, 1, "-3"),
            fo4::ScalarMutationStatus::updated);
  const auto data = payload(reread(plugin), climate_key(), k_wlst);
  ASSERT_EQ(data.size(), 24u);
  EXPECT_EQ(u32_at(data, 0), 0x00000A10u);
  EXPECT_EQ(i32_at(data, 4), 7);
  EXPECT_EQ(u32_at(data, 8), 0x00000A11u);
  EXPECT_EQ(u32_at(data, 12), 0u);
  EXPECT_EQ(i32_at(data, 16), -3);
  EXPECT_EQ(u32_at(data, 20), 0u);
}
TEST(UncountedArray, RemoveDropsTheElementAndRefusesToEmptyThePayload) {
  auto plugin = fo4::read_plugin(
      make_plugin(weather_payload({{0x00000A10u, 7, 0x00000A11u}, {0x00000A12u, 9, 0x00000A13u}}), {}),
      "Patch.esp");
  EXPECT_EQ(fo4::remove_record_counted_element(plugin, climate_key(), weather_types(), 0),
            fo4::CountedArrayMutationStatus::updated);
  const auto remaining = payload(reread(plugin), climate_key(), k_wlst);
  ASSERT_EQ(remaining.size(), 12u);
  EXPECT_EQ(u32_at(remaining, 0), 0x00000A12u);
  EXPECT_EQ(i32_at(remaining, 4), 9);
  EXPECT_EQ(u32_at(remaining, 8), 0x00000A13u);
  EXPECT_EQ(fo4::remove_record_counted_element(plugin, climate_key(), weather_types(), 0),
            fo4::CountedArrayMutationStatus::would_empty);
  const auto kept = payload(reread(plugin), climate_key(), k_wlst);
  ASSERT_EQ(kept.size(), 12u);
  EXPECT_EQ(u32_at(kept, 0), 0x00000A12u);
  EXPECT_EQ(u32_at(kept, 8), 0x00000A13u);
}
TEST(UncountedArray, InsertsAndEditsPropertiesOnAnActivator) {
  auto plugin = fo4::read_plugin(make_plugin({}, property_payload({{0x00000A20u, 1.5f}})), "Patch.esp");
  EXPECT_EQ(fo4::insert_record_counted_element(plugin, activator_key(), properties(), 0),
            fo4::CountedArrayMutationStatus::updated);
  const auto value = fo4::schema::scalar_field_descriptor("ACTI\\PropertyValue").value();
  EXPECT_EQ(fo4::set_record_scalar(plugin, activator_key(), value, 0, "2.5"),
            fo4::ScalarMutationStatus::updated);
  const auto data = payload(reread(plugin), activator_key(), k_prps);
  ASSERT_EQ(data.size(), 16u);
  EXPECT_EQ(u32_at(data, 0), 0u);
  EXPECT_EQ(f32_at(data, 4), 2.5f);
  EXPECT_EQ(u32_at(data, 8), 0x00000A20u);
  EXPECT_EQ(f32_at(data, 12), 1.5f);
}
TEST(UncountedArray, RefusesOutOfRangeIndexesWithoutMutation) {
  auto plugin = fo4::read_plugin(make_plugin(weather_payload({{0x00000A10u, 7, 0x00000A11u}}), {}), "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_EQ(fo4::insert_record_counted_element(plugin, climate_key(), weather_types(), 2),
            fo4::CountedArrayMutationStatus::index_out_of_range);
  EXPECT_EQ(fo4::remove_record_counted_element(plugin, climate_key(), weather_types(), 1),
            fo4::CountedArrayMutationStatus::index_out_of_range);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(UncountedArray, PayloadThatIsNotWholeElementsFailsClosed) {
  auto odd = weather_payload({{0x00000A10u, 7, 0x00000A11u}});
  odd.resize(20);
  auto plugin = fo4::read_plugin(make_plugin(odd, {}), "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_THROW(fo4::insert_record_counted_element(plugin, climate_key(), weather_types(), 0),
               fo4::schema::CountedArrayError);
  EXPECT_THROW(fo4::remove_record_counted_element(plugin, climate_key(), weather_types(), 0),
               fo4::schema::CountedArrayError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
}  // namespace sec_test_uncounted_arrays
namespace sec_test_deep_copy {
namespace {
const auto k_dial_key = fo4::FormKey::parse("000800:Base.esm");
const auto k_first_info = fo4::FormKey::parse("000801:Base.esm");
const auto k_second_info = fo4::FormKey::parse("000802:Base.esm");
const auto k_third_info = fo4::FormKey::parse("000803:Base.esm");
const auto k_gone_key = fo4::FormKey::parse("000900:Base.esm");
void write_edid(fo4::test::ByteWriter& out, std::string_view text) {
  std::string value(text);
  value.push_back('\0');
  fo4::test::write_subrecord(out, "EDID", std::string_view{value});
}
std::vector<std::byte> make_plugin_bytes(
    const std::vector<std::string_view>& masters,
    bool with_dial,
    const std::vector<std::pair<std::uint32_t, std::string_view>>& infos,
    bool with_misc = false,
    std::uint32_t dial_branch = 0) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(masters.size()));
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto master : masters) {
    std::string name(master);
    name.push_back('\0');
    fo4::test::write_subrecord(out, "MAST", std::string_view{name});
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  if (with_dial) {
    const auto top = fo4::test::begin_group(out, "DIAL", 0);
    const auto dial = fo4::test::begin_record(out, "DIAL", 0, 0x00000800);
    write_edid(out, "Greeting");
    if (dial_branch != 0) {
      fo4::test::ByteWriter link;
      link.u32(dial_branch);
      fo4::test::write_subrecord(out, "BNAM", link.bytes);
    }
    fo4::test::end_record(out, dial);
    const auto children = fo4::test::begin_group(out, std::string_view{"\0\x08\0\0", 4}, 7);
    for (const auto& info : infos) {
      const auto record = fo4::test::begin_record(out, "INFO", 0, info.first);
      write_edid(out, info.second);
      fo4::test::end_record(out, record);
    }
    fo4::test::end_group(out, children);
    fo4::test::end_group(out, top);
  }
  if (with_misc) {
    const auto top = fo4::test::begin_group(out, "MISC", 0);
    const auto record = fo4::test::begin_record(out, "MISC", 0, 0x00000810);
    write_edid(out, "Item");
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, top);
  }
  return out.bytes;
}
fo4::Plugin base_plugin(const std::vector<std::pair<std::uint32_t, std::string_view>>& infos) {
  return fo4::read_plugin(make_plugin_bytes({}, true, infos), "Base.esm");
}
fo4::Plugin empty_patch() {
  return fo4::read_plugin(make_plugin_bytes({}, false, {}), "Patch.esp");
}
std::string editor_id(const fo4::Record& record) {
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != fo4::sig_edid) continue;
    const auto* begin = reinterpret_cast<const char*>(subrecord.data.data());
    const auto* end = begin + subrecord.data.size();
    const auto* nul = std::find(begin, end, '\0');
    return std::string(begin, nul);
  }
  return {};
}
std::string editor_id_of(const fo4::Plugin& plugin, const fo4::FormKey& key) {
  const auto* record = fo4::find_record(plugin, key);
  return record == nullptr ? std::string{} : editor_id(*record);
}
const fo4::Group* topic_children(const fo4::Plugin& plugin) {
  const fo4::Group* found = nullptr;
  fo4::visit_groups(plugin, [&](const fo4::Group& group) {
    if (found == nullptr && group.header.group_type == 7) found = &group;
  });
  return found;
}
}  // namespace
TEST(RecordDeepCopy, CopiesTheDialogAndItsInfoRecords) {
  const auto source = base_plugin({{0x801, "Hello"}, {0x802, "Bye"}});
  auto destination = empty_patch();
  const auto result = fo4::copy_record_deep(destination, source, k_dial_key, false);
  EXPECT_EQ(result.status, fo4::RecordCopyStatus::inserted);
  EXPECT_EQ(result.key, k_dial_key);
  ASSERT_EQ(result.children.size(), 2u);
  EXPECT_EQ(result.children[0], k_first_info);
  EXPECT_EQ(result.children[1], k_second_info);
  EXPECT_EQ(editor_id_of(destination, k_dial_key), "Greeting");
  EXPECT_EQ(editor_id_of(destination, k_first_info), "Hello");
  EXPECT_EQ(editor_id_of(destination, k_second_info), "Bye");
  ASSERT_EQ(destination.header.masters.size(), 1u);
  EXPECT_EQ(destination.header.masters[0].key.filename(), "Base.esm");
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(destination), "Patch.esp");
  const auto* children = topic_children(reloaded);
  ASSERT_NE(children, nullptr);
  EXPECT_EQ(children->header.label_as_u32(), 0x00000800u);
  ASSERT_EQ(children->children.size(), 2u);
  EXPECT_EQ(editor_id_of(reloaded, k_first_info), "Hello");
}
TEST(RecordDeepCopy, RefusesAnExistingDialogWithoutOverwrite) {
  const auto source = base_plugin({{0x801, "Hello"}});
  auto destination = empty_patch();
  ASSERT_EQ(fo4::copy_record_deep(destination, source, k_dial_key, false).status,
            fo4::RecordCopyStatus::inserted);
  const auto before = fo4::write_plugin(destination);
  const auto again = fo4::copy_record_deep(destination, source, k_dial_key, false);
  EXPECT_EQ(again.status, fo4::RecordCopyStatus::already_exists);
  EXPECT_TRUE(again.children.empty());
  EXPECT_EQ(fo4::write_plugin(destination), before);
}
TEST(RecordDeepCopy, ReplacesAndAddsChildrenUnderOverwrite) {
  const auto source = base_plugin({{0x801, "Hello"}, {0x802, "Bye"}});
  auto destination = empty_patch();
  ASSERT_EQ(fo4::copy_record_deep(destination, source, k_dial_key, false).status,
            fo4::RecordCopyStatus::inserted);
  const auto changed = base_plugin({{0x801, "Changed"}, {0x802, "Bye"}, {0x803, "Extra"}});
  const auto result = fo4::copy_record_deep(destination, changed, k_dial_key, true);
  EXPECT_EQ(result.status, fo4::RecordCopyStatus::replaced);
  EXPECT_EQ(result.children.size(), 3u);
  EXPECT_EQ(editor_id_of(destination, k_first_info), "Changed");
  EXPECT_EQ(editor_id_of(destination, k_second_info), "Bye");
  EXPECT_EQ(editor_id_of(destination, k_third_info), "Extra");
  const auto* children = topic_children(destination);
  ASSERT_NE(children, nullptr);
  EXPECT_EQ(children->children.size(), 3u);
}
// Detects: overwriting existing parent and child records must preserve an unrelated stale HEDR count.
TEST(RecordDeepCopy, ReplacingExistingHierarchyPreservesHedrCount) {
  auto destination = fo4::read_plugin(
      make_plugin_bytes({"Base.esm"}, true, {{0x801, "Old"}, {0x802, "Bye"}}), "Patch.esp");
  ASSERT_EQ(destination.header.record_count, 1u);
  const auto source = base_plugin({{0x801, "Changed"}, {0x802, "Bye"}});
  ASSERT_EQ(fo4::copy_record_deep(destination, source, k_dial_key, true).status,
            fo4::RecordCopyStatus::replaced);
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(destination), "Patch.esp");
  EXPECT_EQ(reloaded.header.record_count, 1u);
  EXPECT_EQ(editor_id_of(reloaded, k_first_info), "Changed");
}
TEST(RecordDeepCopy, ARecordWithoutChildRecordsIsAPlainOverride) {
  const auto source = fo4::read_plugin(make_plugin_bytes({}, false, {}, true), "Base.esm");
  const auto misc = fo4::FormKey::parse("000810:Base.esm");
  auto destination = empty_patch();
  const auto result = fo4::copy_record_deep(destination, source, misc, false);
  EXPECT_EQ(result.status, fo4::RecordCopyStatus::inserted);
  EXPECT_TRUE(result.children.empty());
  EXPECT_EQ(editor_id_of(destination, misc), "Item");
  ASSERT_EQ(destination.header.masters.size(), 1u);
  EXPECT_EQ(destination.header.masters[0].key.filename(), "Base.esm");
}
TEST(RecordDeepCopy, RefusesANestedChildRecordAsSource) {
  const auto source = base_plugin({{0x801, "Hello"}});
  auto destination = empty_patch();
  const auto before = fo4::write_plugin(destination);
  const auto result = fo4::copy_record_deep(destination, source, k_first_info, false);
  EXPECT_EQ(result.status, fo4::RecordCopyStatus::source_containment_unsupported);
  EXPECT_TRUE(result.children.empty());
  EXPECT_EQ(fo4::write_plugin(destination), before);
}
TEST(RecordDeepCopy, ListsTheSourceOwnedLinksOutsideTheChildGroup) {
  auto bytes = make_plugin_bytes({}, true, {{0x801, "Hello"}}, true, 0x801);
  fo4::test::ByteWriter lists;
  const auto top = fo4::test::begin_group(lists, "FLST", 0);
  const auto write_list = [&](std::uint32_t form_id, const std::vector<std::uint32_t>& entries) {
    const auto record = fo4::test::begin_record(lists, "FLST", 0, form_id);
    for (const auto entry : entries) {
      fo4::test::ByteWriter link;
      link.u32(entry);
      fo4::test::write_subrecord(lists, "LNAM", link.bytes);
    }
    fo4::test::end_record(lists, record);
  };
  write_list(0x820, {0x821, 0x8FF});
  write_list(0x821, {0x810, 0x820});
  fo4::test::end_group(lists, top);
  bytes.insert(bytes.end(), lists.bytes.begin(), lists.bytes.end());
  const auto source = fo4::read_plugin(bytes, "Base.esm");
  const std::vector<fo4::FormKey> expected{fo4::FormKey::parse("000821:Base.esm"),
                                           fo4::FormKey::parse("000810:Base.esm")};
  EXPECT_EQ(fo4::collect_deep_copy_links(source, fo4::FormKey::parse("000820:Base.esm")), expected);
  EXPECT_TRUE(fo4::collect_deep_copy_links(source, k_dial_key).empty());
}
TEST(RecordDeepCopy, AMissingRecordIsReported) {
  const auto source = base_plugin({{0x801, "Hello"}});
  auto destination = empty_patch();
  const auto result = fo4::copy_record_deep(destination, source, k_gone_key, false);
  EXPECT_EQ(result.status, fo4::RecordCopyStatus::source_missing);
  EXPECT_TRUE(result.children.empty());
}
}  // namespace sec_test_deep_copy
namespace sec_test_copy_as_wrapper {
namespace {
struct Rec {
  std::string_view signature;
  std::uint32_t form_id;
};
std::vector<std::byte> make_plugin(std::initializer_list<Rec> records) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(records.size()));
  hedr.u32(0x800u + static_cast<std::uint32_t>(records.size()));
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  for (const auto& rec : records) {
    const auto group = fo4::test::begin_group(out, rec.signature, 0);
    const auto record = fo4::test::begin_record(out, rec.signature, 0, rec.form_id);
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}
fo4::forms::LeveledListEntry entry_for(std::string_view form_key) {
  fo4::forms::LeveledListEntry entry;
  entry.item = fo4::FormKey::parse(form_key);
  return entry;
}
std::string edid_of(const fo4::Record& record) {
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != fo4::sig_edid) continue;
    const std::string_view view(reinterpret_cast<const char*>(subrecord.data.data()),
                                subrecord.data.size());
    return std::string(view.substr(0, view.find('\0')));
  }
  return {};
}
std::vector<std::byte> lvlo_of(const fo4::Record& record) {
  const auto lvlo = fo4::Signature::from_string("LVLO");
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature == lvlo) return subrecord.data;
  }
  return {};
}
struct SourceFixture {
  fo4::Plugin plugin;
  fo4::FormKey key;
};
SourceFixture list_source(std::string_view signature) {
  auto plugin = fo4::read_plugin(make_plugin({{"WEAP", 0x800}, {"MISC", 0x801}}), "Source.esp");
  const auto key = fo4::forms::create_leveled_list(
      plugin, fo4::Signature::from_string(signature), std::string_view{"SourceList"}, 0, 0, 0);
  return SourceFixture{std::move(plugin), key};
}
void add_two_entries(SourceFixture& source) {
  const auto first = entry_for("000800:Source.esp");
  const auto second = entry_for("000801:Source.esp");
  ASSERT_TRUE(fo4::forms::insert_leveled_list_entry(source.plugin, source.key, 0, first));
  ASSERT_TRUE(fo4::forms::insert_leveled_list_entry(source.plugin, source.key, 1, second));
}
}  // namespace
TEST(CopyAsWrapper, MovesTheEntriesToACopyAndLeavesOneEntryBehind) {
  auto source = list_source("LVLI");
  add_two_entries(source);
  auto target = fo4::read_plugin(make_plugin({{"MISC", 0x800}}), "Patch.esp");
  const auto result =
      fo4::forms::copy_record_as_wrapper(target, source.plugin, source.key, "WrappedList");
  ASSERT_EQ(result.status, fo4::forms::WrapperCopyStatus::wrapped);
  EXPECT_EQ(result.wrapper, source.key);
  EXPECT_NE(result.copy, source.key);
  const auto* copy = fo4::find_record(target, result.copy);
  ASSERT_NE(copy, nullptr);
  EXPECT_EQ(copy->header.signature, fo4::Signature::from_string("LVLI"));
  EXPECT_EQ(edid_of(*copy), "WrappedList");
  const auto copied_list = fo4::forms::decode_leveled_list(target, result.copy);
  ASSERT_EQ(copied_list.entries.size(), 2u);
  EXPECT_EQ(copied_list.entries[0].item, fo4::FormKey::parse("000800:Source.esp"));
  EXPECT_EQ(copied_list.entries[1].item, fo4::FormKey::parse("000801:Source.esp"));
  const auto* wrapper = fo4::find_record(target, source.key);
  ASSERT_NE(wrapper, nullptr);
  EXPECT_EQ(edid_of(*wrapper), "SourceList");
  const auto wrapped_list = fo4::forms::decode_leveled_list(target, source.key);
  ASSERT_EQ(wrapped_list.entries.size(), 1u);
  EXPECT_EQ(wrapped_list.entries[0].item, result.copy);
  EXPECT_EQ(wrapped_list.entries[0].level, 1);
  EXPECT_EQ(wrapped_list.entries[0].count, 1);
  const auto lvlo = lvlo_of(*wrapper);
  ASSERT_EQ(lvlo.size(), 12u);
  EXPECT_EQ(lvlo[0], std::byte{1});
  EXPECT_EQ(lvlo[1], std::byte{0});
  EXPECT_EQ(lvlo[8], std::byte{1});
  EXPECT_EQ(lvlo[9], std::byte{0});
  EXPECT_EQ(lvlo[10], std::byte{0});
  ASSERT_EQ(target.header.masters.size(), 1u);
  EXPECT_EQ(target.header.masters[0].key.filename(), "Source.esp");
  const auto reread = fo4::read_plugin(fo4::write_plugin(target), "Patch.esp");
  ASSERT_EQ(fo4::forms::decode_leveled_list(reread, source.key).entries.size(), 1u);
  ASSERT_EQ(fo4::forms::decode_leveled_list(reread, result.copy).entries.size(), 2u);
  EXPECT_EQ(fo4::forms::decode_leveled_list(reread, source.key).entries[0].item, result.copy);
}
TEST(CopyAsWrapper, KeepsTheSourceEditorIdWhenNoWrapperEditorIdIsGiven) {
  auto source = list_source("LVLI");
  add_two_entries(source);
  auto target = fo4::read_plugin(make_plugin({{"MISC", 0x800}}), "Patch.esp");
  const auto result = fo4::forms::copy_record_as_wrapper(target, source.plugin, source.key);
  ASSERT_EQ(result.status, fo4::forms::WrapperCopyStatus::wrapped);
  EXPECT_EQ(edid_of(*fo4::find_record(target, result.copy)), "SourceList");
  EXPECT_EQ(edid_of(*fo4::find_record(target, source.key)), "SourceList");
  EXPECT_EQ(fo4::forms::decode_leveled_list(target, source.key).entries.size(), 1u);
}
TEST(CopyAsWrapper, RefusesASignatureThatIsNotALeveledList) {
  const auto source = fo4::read_plugin(make_plugin({{"MISC", 0x800}}), "Source.esp");
  auto target = fo4::read_plugin(make_plugin({{"MISC", 0x800}}), "Patch.esp");
  const auto original = fo4::test::original_bytes(target);
  const auto result = fo4::forms::copy_record_as_wrapper(
      target, source, fo4::FormKey::parse("000800:Source.esp"), "Copy");
  EXPECT_EQ(result.status, fo4::forms::WrapperCopyStatus::unsupported_signature);
  EXPECT_EQ(fo4::test::original_bytes(target), original);
  EXPECT_TRUE(target.header.masters.empty());
}
TEST(CopyAsWrapper, MissingSourceRecordDoesNotMutateTheDestination) {
  auto source = list_source("LVLI");
  add_two_entries(source);
  auto target = fo4::read_plugin(make_plugin({{"MISC", 0x800}}), "Patch.esp");
  const auto original = fo4::test::original_bytes(target);
  const auto result = fo4::forms::copy_record_as_wrapper(
      target, source.plugin, fo4::FormKey::parse("000900:Source.esp"), "Copy");
  EXPECT_EQ(result.status, fo4::forms::WrapperCopyStatus::source_missing);
  EXPECT_EQ(fo4::test::original_bytes(target), original);
  EXPECT_TRUE(target.header.masters.empty());
}
TEST(CopyAsWrapper, RefusesWhenTheDestinationAlreadyHoldsTheRecord) {
  auto source = list_source("LVLI");
  add_two_entries(source);
  auto target = fo4::read_plugin(make_plugin({{"MISC", 0x800}}), "Patch.esp");
  const auto first =
      fo4::forms::copy_record_as_wrapper(target, source.plugin, source.key, "WrappedList");
  ASSERT_EQ(first.status, fo4::forms::WrapperCopyStatus::wrapped);
  ASSERT_EQ(fo4::forms::decode_leveled_list(target, source.key).entries.size(), 1u);
  const auto second =
      fo4::forms::copy_record_as_wrapper(target, source.plugin, source.key, "SecondWrapper");
  EXPECT_EQ(second.status, fo4::forms::WrapperCopyStatus::override_failed);
  const auto wrapper = fo4::forms::decode_leveled_list(target, source.key);
  ASSERT_EQ(wrapper.entries.size(), 1u);
  EXPECT_EQ(wrapper.entries[0].item, first.copy);
  EXPECT_EQ(edid_of(*fo4::find_record(target, source.key)), "SourceList");
  std::size_t lists = 0;
  for (const auto* record : fo4::collect_records(target)) {
    if (record->header.signature == fo4::Signature::from_string("LVLI")) ++lists;
  }
  EXPECT_EQ(lists, 2u);
}
TEST(CopyAsWrapper, AnEmptyWrapperEditorIdLeavesTheCopyWithoutOne) {
  auto source = list_source("LVLI");
  auto target = fo4::read_plugin(make_plugin({{"MISC", 0x800}}), "Patch.esp");
  const auto result = fo4::forms::copy_record_as_wrapper(target, source.plugin, source.key, "");
  ASSERT_EQ(result.status, fo4::forms::WrapperCopyStatus::wrapped);
  const auto* copy = fo4::find_record(target, result.copy);
  ASSERT_NE(copy, nullptr);
  for (const auto& subrecord : copy->subrecords) EXPECT_NE(subrecord.signature, fo4::sig_edid);
}
TEST(CopyAsWrapper, RefusesTheSourceEditorIdForTheCopy) {
  auto source = list_source("LVLI");
  auto target = fo4::read_plugin(make_plugin({{"MISC", 0x800}}), "Patch.esp");
  const auto result = fo4::forms::copy_record_as_wrapper(target, source.plugin, source.key, "sourcelist");
  EXPECT_EQ(result.status, fo4::forms::WrapperCopyStatus::editor_id_unchanged);
  EXPECT_EQ(fo4::find_record(target, source.key), nullptr);
}
TEST(CopyAsWrapper, WrapsInPlaceAndTheWrapperDropsTheListSettings) {
  auto plugin = fo4::read_plugin(make_plugin({{"WEAP", 0x800}}), "Source.esp");
  const auto key = fo4::forms::create_leveled_list(
      plugin, fo4::Signature::from_string("LVLI"), std::string_view{"SourceList"}, 25, 0, 0);
  const auto source = plugin;
  const auto result = fo4::forms::copy_record_as_wrapper(plugin, source, key, "WrappedList");
  ASSERT_EQ(result.status, fo4::forms::WrapperCopyStatus::wrapped);
  EXPECT_EQ(fo4::forms::decode_leveled_list(plugin, key).chance_none, 0);
  EXPECT_EQ(fo4::forms::decode_leveled_list(plugin, result.copy).chance_none, 25);
  ASSERT_EQ(fo4::forms::decode_leveled_list(plugin, key).entries.size(), 1u);
}
TEST(CopyAsWrapper, RefusesAnOverrideThatOnlyRenamedTheRecord) {
  auto source = list_source("LVLI");
  auto target = fo4::read_plugin(make_plugin({{"MISC", 0x800}}), "Patch.esp");
  ASSERT_EQ(fo4::copy_record_as_override(target, source.plugin, source.key, false),
            fo4::RecordCopyStatus::inserted);
  ASSERT_TRUE(fo4::set_record_editor_id(target, source.key, "Renamed"));
  const auto result = fo4::forms::copy_record_as_wrapper(target, source.plugin, source.key, "WrappedList");
  EXPECT_EQ(result.status, fo4::forms::WrapperCopyStatus::override_failed);
}
TEST(CopyAsWrapper, AcceptsAnUnchangedOverrideAlreadyInTheDestination) {
  auto source = list_source("LVLI");
  add_two_entries(source);
  auto target = fo4::read_plugin(make_plugin({{"MISC", 0x800}}), "Patch.esp");
  ASSERT_EQ(fo4::copy_record_as_override(target, source.plugin, source.key, false),
            fo4::RecordCopyStatus::inserted);
  const auto result = fo4::forms::copy_record_as_wrapper(target, source.plugin, source.key, "WrappedList");
  ASSERT_EQ(result.status, fo4::forms::WrapperCopyStatus::wrapped);
  EXPECT_EQ(fo4::forms::decode_leveled_list(target, source.key).entries.size(), 1u);
}
}  // namespace sec_test_copy_as_wrapper
