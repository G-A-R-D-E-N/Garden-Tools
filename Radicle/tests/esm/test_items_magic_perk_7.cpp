#include "esm_test_helpers.hpp"
#include "fo4/forms/typed_rpg.hpp"
#include "fo4/schema/field_address.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/preflight.hpp"
#include "fo4/schema/record_constraints.hpp"

namespace sec_test_obts_rows {
using fo4::test::esm::Bytes;
namespace {
struct Include {
  std::uint32_t mod{0};
  std::uint8_t attach_point{0};
  std::uint8_t optional{0};
  std::uint8_t dont_use_all{0};
};
struct Property {
  std::uint8_t value_type{0};
  std::uint8_t function_type{0};
  std::uint16_t property{0};
  std::uint32_t value1{0};
  std::uint32_t value2{0};
  float step{0.0f};
};
struct Combination {
  std::uint8_t level_min{0};
  std::uint8_t level_max{0};
  std::int16_t parent{-1};
  std::uint8_t is_default{0};
  std::vector<std::uint32_t> keywords{};
  std::uint8_t min_level_for_ranks{0};
  std::uint8_t alt_levels_per_tier{0};
  std::vector<Include> includes{};
  std::vector<Property> properties{};
};
Bytes obts_payload(const Combination& combo) {
  fo4::test::ByteWriter out;
  out.u32(static_cast<std::uint32_t>(combo.includes.size()));
  out.u32(static_cast<std::uint32_t>(combo.properties.size()));
  out.u8(combo.level_min);
  out.u8(0);
  out.u8(combo.level_max);
  out.u8(0);
  out.u16(static_cast<std::uint16_t>(combo.parent));
  out.u8(combo.is_default);
  out.u8(static_cast<std::uint8_t>(combo.keywords.size()));
  for (const auto keyword : combo.keywords) out.u32(keyword);
  out.u8(combo.min_level_for_ranks);
  out.u8(combo.alt_levels_per_tier);
  for (const auto& include : combo.includes) {
    out.u32(include.mod);
    out.u8(include.attach_point);
    out.u8(include.optional);
    out.u8(include.dont_use_all);
  }
  for (const auto& property : combo.properties) {
    out.u8(property.value_type);
    out.u8(0);
    out.u8(0);
    out.u8(0);
    out.u8(property.function_type);
    out.u8(0);
    out.u8(0);
    out.u8(0);
    out.u16(property.property);
    out.u16(0);
    out.u32(property.value1);
    out.u32(property.value2);
    out.f32(property.step);
  }
  return out.bytes;
}
Bytes make_plugin(std::string_view record_signature, const std::vector<Bytes>& payloads) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x801, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, record_signature, 0);
  const auto record = fo4::test::begin_record(out, record_signature, 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"TemplateHost\0", 13});
  fo4::test::ByteWriter count;
  count.u32(static_cast<std::uint32_t>(payloads.size()));
  fo4::test::write_subrecord(out, "OBTE", count.bytes);
  for (const auto& payload : payloads) { fo4::test::write_subrecord(out, "OBTS", payload); }
  fo4::test::write_subrecord(out, "STOP", std::span<const std::byte>{});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
fo4::schema::ScalarFieldDescriptor row(std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(path);
  if (!field) throw std::invalid_argument("unknown scalar row " + std::string(path));
  return *field;
}
std::optional<std::string> text(const fo4::Plugin& plugin, const fo4::Record& record, std::string_view path, std::size_t index) {
  return fo4::record_scalar_text(plugin, record, row(path), index);
}
std::size_t field_count(const fo4::Plugin& plugin, const fo4::FormKey& key, std::string_view path) {
  const auto result = fo4::record_field_count(plugin, key, row(path));
  return result.value_or(~std::size_t{0});
}
std::vector<Bytes> obts_payloads(const fo4::Record& record) {
  std::vector<Bytes> out;
  for (const auto& subrecord : record.subrecords) { if (subrecord.signature == fo4::Signature::from_string("OBTS")) out.push_back(subrecord.data); }
  return out;
}
Combination first_combination() {
  Combination combo;
  combo.level_min = 1;
  combo.level_max = 5;
  combo.parent = -1;
  combo.is_default = 1;
  combo.keywords = {0x00000111u, 0x00000222u};
  combo.min_level_for_ranks = 3;
  combo.alt_levels_per_tier = 4;
  combo.includes = {{0x0000AAAAu, 1, 1, 0}, {0x0000BBBBu, 2, 0, 1}};
  combo.properties = {{1, 2, 0x0102, 0x3F800000u, 0, 0.5f}, {0, 1, 7, 12, 34, -2.0f}};
  return combo;
}
Combination second_combination() {
  Combination combo;
  combo.level_min = 7;
  combo.level_max = 9;
  combo.parent = 3;
  combo.is_default = 0;
  combo.min_level_for_ranks = 5;
  combo.alt_levels_per_tier = 6;
  combo.properties = {{2, 0, 0x0900, 1, 0, 1.0f}};
  return combo;
}
}
TEST(ObtsRows, SchemaCarriesRunRowsForEveryRecordThatHasObjectTemplates) {
  for (const auto* record : {"ARMO", "FURN", "NPC_", "WEAP"}) {
    const std::string prefix = std::string(record) + "\\ObjectTemplate";
    for (const auto* leaf : {"LevelMin", "LevelMax", "ParentCombinationIndex", "Default"}) {
      EXPECT_TRUE(fo4::schema::scalar_field_descriptor(prefix + leaf).has_value()) << prefix << leaf;
    }
    for (const auto* leaf : {"Keyword", "MinLevelForRanks", "AltLevelsPerTier", "IncludeMod", "IncludeAttachPointIndex", "IncludeOptional", "IncludeDontUseAll",
                             "PropertyValueType", "PropertyFunctionType", "PropertyProperty", "PropertyValue1", "PropertyValue2", "PropertyStep"}) {
      const auto field = fo4::schema::scalar_field_descriptor(prefix + leaf);
      ASSERT_TRUE(field.has_value()) << prefix << leaf;
      EXPECT_NE(field->scalar.address.run.count, 0u) << prefix << leaf;
      EXPECT_TRUE(field->scalar.address.repeated) << prefix << leaf;
    }
  }
}
TEST(ObtsRows, RunSpanSplitsKeywordRankIncludeAndPropertySections) {
  const auto combo = first_combination();
  const auto payload = obts_payload(combo);
  const auto field = row("ARMO\\ObjectTemplatePropertyStep");
  const auto& run = field.scalar.address.run;
  const auto properties = fo4::schema::run_span(payload, run);
  ASSERT_TRUE(properties.has_value());
  EXPECT_EQ(properties->count, 2u);
  EXPECT_EQ(properties->base, 0x10u + 4u * 2u + 2u + 7u * 2u);
  auto includes_run = row("ARMO\\ObjectTemplateIncludeOptional").scalar.address.run;
  const auto includes = fo4::schema::run_span(payload, includes_run);
  ASSERT_TRUE(includes.has_value());
  EXPECT_EQ(includes->count, 2u);
  EXPECT_EQ(includes->base, 0x10u + 4u * 2u + 2u);
  const auto keywords = fo4::schema::run_span(payload, row("ARMO\\ObjectTemplateKeyword").scalar.address.run);
  ASSERT_TRUE(keywords.has_value());
  EXPECT_EQ(keywords->count, 2u);
  EXPECT_EQ(keywords->base, 0x10u);
  auto ranks_run = row("ARMO\\ObjectTemplateMinLevelForRanks").scalar.address.run;
  const auto ranks = fo4::schema::run_span(payload, ranks_run);
  ASSERT_TRUE(ranks.has_value());
  EXPECT_EQ(ranks->count, 1u);
  EXPECT_EQ(ranks->base, 0x10u + 4u * 2u);
}
TEST(ObtsRows, RunSpanFailsClosedWhenTheSectionsDoNotEndAtThePayloadEnd) {
  const auto field = row("ARMO\\ObjectTemplatePropertyStep");
  const auto& run = field.scalar.address.run;
  auto long_payload = obts_payload(first_combination());
  long_payload.push_back(std::byte{0});
  EXPECT_FALSE(fo4::schema::run_span(long_payload, run).has_value());
  auto short_payload = obts_payload(first_combination());
  short_payload.pop_back();
  EXPECT_FALSE(fo4::schema::run_span(short_payload, run).has_value());
  auto huge_count = obts_payload(first_combination());
  huge_count[4] = std::byte{0xFF};
  huge_count[5] = std::byte{0xFF};
  huge_count[6] = std::byte{0xFF};
  huge_count[7] = std::byte{0xFF};
  EXPECT_FALSE(fo4::schema::run_span(huge_count, run).has_value());
  const Bytes empty;
  EXPECT_FALSE(fo4::schema::run_span(empty, run).has_value());
}
TEST(ObtsRows, ArmoRowsReadEveryEntryAcrossTwoCombinations) {
  const auto plugin = fo4::read_plugin( make_plugin("ARMO", {obts_payload(first_combination()), obts_payload(second_combination())}), "Templates.esp");
  const auto key = fo4::FormKey::parse("000800:Templates.esp");
  const auto* record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(field_count(plugin, key, "ARMO\\ObjectTemplateIncludeCount"), 2u);
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateIncludeCount", 0), "2");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateIncludeCount", 1), "0");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplatePropertyCount", 0), "2");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplatePropertyCount", 1), "1");
  EXPECT_EQ(field_count(plugin, key, "ARMO\\ObjectTemplateLevelMin"), 2u);
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateLevelMin", 0), "1");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateLevelMin", 1), "7");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateLevelMax", 0), "5");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateLevelMax", 1), "9");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateParentCombinationIndex", 0), "-1");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateParentCombinationIndex", 1), "3");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateDefault", 0), "1");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateDefault", 1), "0");
  EXPECT_EQ(field_count(plugin, key, "ARMO\\ObjectTemplateKeyword"), 2u);
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateKeyword", 0), "273");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateKeyword", 1), "546");
  EXPECT_FALSE(text(plugin, *record, "ARMO\\ObjectTemplateKeyword", 2).has_value());
  EXPECT_EQ(field_count(plugin, key, "ARMO\\ObjectTemplateMinLevelForRanks"), 2u);
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateMinLevelForRanks", 0), "3");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateMinLevelForRanks", 1), "5");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateAltLevelsPerTier", 0), "4");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateAltLevelsPerTier", 1), "6");
  EXPECT_EQ(field_count(plugin, key, "ARMO\\ObjectTemplateIncludeOptional"), 2u);
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateIncludeMod", 0), "43690");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateIncludeMod", 1), "48059");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateIncludeAttachPointIndex", 0), "1");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateIncludeAttachPointIndex", 1), "2");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateIncludeOptional", 0), "1");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateIncludeOptional", 1), "0");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateIncludeDontUseAll", 0), "0");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateIncludeDontUseAll", 1), "1");
  EXPECT_FALSE(text(plugin, *record, "ARMO\\ObjectTemplateIncludeOptional", 2).has_value());
  EXPECT_EQ(field_count(plugin, key, "ARMO\\ObjectTemplatePropertyStep"), 3u);
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplatePropertyValueType", 0), "1");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplatePropertyValueType", 1), "0");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplatePropertyValueType", 2), "2");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplatePropertyFunctionType", 0), "2");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplatePropertyFunctionType", 1), "1");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplatePropertyFunctionType", 2), "0");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplatePropertyProperty", 0), "258");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplatePropertyProperty", 1), "7");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplatePropertyProperty", 2), "2304");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplatePropertyValue1", 0), "1065353216");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplatePropertyValue1", 1), "12");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplatePropertyValue1", 2), "1");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplatePropertyValue2", 0), "0");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplatePropertyValue2", 1), "34");
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplatePropertyValue2", 2), "0");
  const auto step0 = text(plugin, *record, "ARMO\\ObjectTemplatePropertyStep", 0);
  const auto step1 = text(plugin, *record, "ARMO\\ObjectTemplatePropertyStep", 1);
  const auto step2 = text(plugin, *record, "ARMO\\ObjectTemplatePropertyStep", 2);
  ASSERT_TRUE(step0.has_value());
  ASSERT_TRUE(step1.has_value());
  ASSERT_TRUE(step2.has_value());
  EXPECT_FLOAT_EQ(std::stof(*step0), 0.5f);
  EXPECT_FLOAT_EQ(std::stof(*step1), -2.0f);
  EXPECT_FLOAT_EQ(std::stof(*step2), 1.0f);
}
TEST(ObtsRows, EveryRecordTypeReadsThroughItsOwnRows) {
  for (const auto* signature : {"FURN", "NPC_", "WEAP"}) {
    const auto plugin = fo4::read_plugin( make_plugin(signature, {obts_payload(first_combination())}), "Templates.esp");
    const auto key = fo4::FormKey::parse("000800:Templates.esp");
    const auto* record = fo4::find_record(plugin, key);
    ASSERT_NE(record, nullptr) << signature;
    const std::string prefix = std::string(signature) + "\\ObjectTemplate";
    EXPECT_EQ(text(plugin, *record, prefix + "LevelMax", 0), "5") << signature;
    EXPECT_EQ(text(plugin, *record, prefix + "AltLevelsPerTier", 0), "4") << signature;
    EXPECT_EQ(text(plugin, *record, prefix + "IncludeDontUseAll", 1), "1") << signature;
    EXPECT_EQ(text(plugin, *record, prefix + "PropertyProperty", 1), "7") << signature;
  }
}
TEST(ObtsRows, ZeroIncludesAndZeroPropertiesLeaveOnlyTheRankRow) {
  Combination combo = second_combination();
  combo.properties.clear();
  const auto plugin = fo4::read_plugin(make_plugin("ARMO", {obts_payload(combo)}), "Templates.esp");
  const auto key = fo4::FormKey::parse("000800:Templates.esp");
  const auto* record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(field_count(plugin, key, "ARMO\\ObjectTemplateIncludeOptional"), 0u);
  EXPECT_EQ(field_count(plugin, key, "ARMO\\ObjectTemplatePropertyStep"), 0u);
  EXPECT_EQ(field_count(plugin, key, "ARMO\\ObjectTemplateMinLevelForRanks"), 1u);
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateAltLevelsPerTier", 0), "6");
}
TEST(ObtsRows, MalformedPayloadFailsTheRunRowsInsteadOfDroppingSlots) {
  auto payload = obts_payload(first_combination());
  payload.push_back(std::byte{0});
  auto plugin = fo4::read_plugin(make_plugin("ARMO", {payload}), "Templates.esp");
  const auto key = fo4::FormKey::parse("000800:Templates.esp");
  const auto* record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  EXPECT_THROW(field_count(plugin, key, "ARMO\\ObjectTemplatePropertyStep"), fo4::schema::ScalarError);
  EXPECT_THROW(field_count(plugin, key, "ARMO\\ObjectTemplateIncludeOptional"), fo4::schema::ScalarError);
  EXPECT_THROW(text(plugin, *record, "ARMO\\ObjectTemplatePropertyStep", 0), fo4::schema::ScalarError);
  const auto before = fo4::test::plugin_state(plugin);
  EXPECT_THROW(fo4::set_record_scalar(plugin, key, row("ARMO\\ObjectTemplatePropertyStep"), 0, "9"), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::test::plugin_state(plugin), before);
}
TEST(ObtsRows, ABadCombinationDoesNotShiftTheSlotsOfTheNextOne) {
  auto bad = obts_payload(first_combination());
  bad.push_back(std::byte{0});
  auto plugin = fo4::read_plugin(make_plugin("ARMO", {bad, obts_payload(second_combination())}), "Templates.esp");
  const auto key = fo4::FormKey::parse("000800:Templates.esp");
  const auto* record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  const auto step = row("ARMO\\ObjectTemplatePropertyStep");
  const auto resolved = fo4::schema::resolve_field_slots( *record, fo4::schema::scalar_field_shape(step.scalar), step.scalar.address);
  EXPECT_TRUE(resolved.malformed);
  EXPECT_THROW(text(plugin, *record, "ARMO\\ObjectTemplatePropertyStep", 0), fo4::schema::ScalarError);
  EXPECT_THROW(text(plugin, *record, "ARMO\\ObjectTemplateMinLevelForRanks", 0), fo4::schema::ScalarError);
  const auto before = fo4::test::plugin_state(plugin);
  EXPECT_THROW(fo4::set_record_scalar(plugin, key, step, 0, "9"), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::set_record_scalar(plugin, key, row("ARMO\\ObjectTemplatePropertyProperty"), 0, "9"), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::test::plugin_state(plugin), before);
  EXPECT_EQ(text(plugin, *record, "ARMO\\ObjectTemplateLevelMin", 1), "7");
  bool flagged = false;
  for (const auto& issue : fo4::schema::preflight_record(*record)) {
    if (issue.code == "invalid_scalar_storage" && issue.path == "ARMO\\ObjectTemplatePropertyStep") { flagged = true; }
  }
  EXPECT_TRUE(flagged);
}
TEST(ObtsRows, TheIncludeAndPropertyCountRowsRefuseWrites) {
  for (const auto* signature : {"ARMO", "FURN", "NPC_", "WEAP"}) {
    auto plugin = fo4::read_plugin(make_plugin(signature, {obts_payload(first_combination())}), "Templates.esp");
    const auto key = fo4::FormKey::parse("000800:Templates.esp");
    const auto* record = fo4::find_record(plugin, key);
    ASSERT_NE(record, nullptr) << signature;
    const std::string prefix = std::string(signature) + "\\ObjectTemplate";
    EXPECT_EQ(text(plugin, *record, prefix + "IncludeCount", 0), "2") << signature;
    EXPECT_EQ(text(plugin, *record, prefix + "PropertyCount", 0), "2") << signature;
    const auto before = fo4::test::plugin_state(plugin);
    EXPECT_THROW(fo4::set_record_scalar(plugin, key, row(prefix + "IncludeCount"), 0, "0"), fo4::schema::ScalarError) << signature;
    EXPECT_THROW(fo4::set_record_scalar(plugin, key, row(prefix + "PropertyCount"), 0, "5"), fo4::schema::ScalarError) << signature;
    EXPECT_EQ(fo4::test::plugin_state(plugin), before) << signature;
    EXPECT_EQ(fo4::set_record_scalar(plugin, key, row(prefix + "LevelMax"), 0, "6"), fo4::ScalarMutationStatus::updated) << signature;
  }
  for (const auto* signature : {"FURN", "NPC_"}) {
    auto plugin = fo4::read_plugin(make_plugin(signature, {obts_payload(first_combination())}), "Templates.esp");
    const auto key = fo4::FormKey::parse("000800:Templates.esp");
    const std::string prefix = std::string(signature) + "\\ObjectTemplate";
    const std::array<std::pair<const char*, const char*>, 7> edits{{{"MinLevelForRanks", "0"}, {"AltLevelsPerTier", "0"}, {"IncludeAttachPointIndex", "0"},
                                                                    {"IncludeOptional", "0"}, {"IncludeDontUseAll", "1"}, {"PropertyValueType", "0"},
                                                                    {"PropertyFunctionType", "0"}}};
    for (const auto& [leaf, value] : edits) {
      EXPECT_EQ(fo4::set_record_scalar(plugin, key, row(prefix + leaf), 0, value), fo4::ScalarMutationStatus::updated) << signature << leaf;
    }
  }
}
TEST(ObtsRows, WritesLandOnTheRightBytesAndNothingElseMoves) {
  auto plugin = fo4::read_plugin( make_plugin("FURN", {obts_payload(first_combination()), obts_payload(second_combination())}), "Templates.esp");
  const auto key = fo4::FormKey::parse("000800:Templates.esp");
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, row("FURN\\ObjectTemplateIncludeOptional"), 1, "1"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, row("FURN\\ObjectTemplateMinLevelForRanks"), 1, "11"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, row("FURN\\ObjectTemplatePropertyProperty"), 2, "4660"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, row("FURN\\ObjectTemplatePropertyStep"), 1, "3.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, row("FURN\\ObjectTemplateLevelMax"), 1, "20"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, row("FURN\\ObjectTemplateKeyword"), 1, "4660"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, row("FURN\\ObjectTemplateIncludeMod"), 1, "255"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, row("FURN\\ObjectTemplatePropertyValue1"), 2, "77"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, row("FURN\\ObjectTemplatePropertyValue2"), 0, "5"), fo4::ScalarMutationStatus::updated);
  auto first = first_combination();
  first.includes[1].optional = 1;
  first.properties[1].step = 3.5f;
  first.keywords[1] = 4660;
  first.includes[1].mod = 255;
  first.properties[0].value2 = 5;
  auto second = second_combination();
  second.min_level_for_ranks = 11;
  second.properties[0].property = 4660;
  second.level_max = 20;
  second.properties[0].value1 = 77;
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Templates.esp");
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(obts_payloads(*record), (std::vector<Bytes>{obts_payload(first), obts_payload(second)}));
}
TEST(ObtsRows, OutOfRangeIndexAndBadValuesDoNotTouchTheRecord) {
  auto plugin = fo4::read_plugin(make_plugin("WEAP", {obts_payload(first_combination())}), "Templates.esp");
  const auto key = fo4::FormKey::parse("000800:Templates.esp");
  const auto before = fo4::test::plugin_state(plugin);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, row("WEAP\\ObjectTemplateIncludeOptional"), 2, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, row("WEAP\\ObjectTemplatePropertyStep"), 2, "1.0"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_THROW(fo4::set_record_scalar(plugin, key, row("WEAP\\ObjectTemplateIncludeOptional"), 0, "2"), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::test::plugin_state(plugin), before);
}
}  // namespace sec_test_obts_rows

namespace sec_test_item_mod_records {
using fo4::test::esm::u16_bytes; using fo4::test::esm::zeros; using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter;
using fo4::test::esm::u32_bytes; using fo4::test::esm::zstr;
namespace {
struct Sub {
  std::string_view signature;
  Bytes data;
};
struct Entry {
  std::uint32_t local_id;
  std::vector<Sub> subs;
};
struct Item {
  std::string_view signature;
  std::string_view key;
  std::string_view scalar_path;
  std::string_view scalar_value;
  std::string_view text_path;
  std::string_view link_path;
  std::string_view link_target;
};
constexpr Item k_items[] = {
    {"NOTE", "000810:Patch.esp", "NOTE\\Value", "250", "NOTE\\Model", "NOTE\\PickUpSound", "000808:Patch.esp"},
    {"ENCH", "000811:Patch.esp", "ENCH\\Cost", "7", "", "ENCH\\BaseEnchantment", "000817:Patch.esp"},
    {"AMDL", "000812:Patch.esp", "AMDL\\RunawayRecoilShots", "13","", "", ""}, {"AORU", "000813:Patch.esp", "AORU\\Radius", "700", "", "", ""},
    {"PKIN", "000814:Patch.esp", "PKIN\\Version", "2", "PKIN\\Filter", "PKIN\\Cell", "00081B:Patch.esp"}, {"DOBJ", "000815:Patch.esp", "", "", "", "", ""},
    {"INNR", "000816:Patch.esp", "INNR\\Target", "43", "", "", ""}, };
constexpr std::uint32_t raw_id(std::uint32_t local_id) { return 0x02000000u | local_id; }
Bytes kwda_ids(std::initializer_list<std::uint32_t> ids) {
  ByteWriter out;
  for (const auto id : ids) { out.u32(raw_id(id)); }
  return out.bytes;
}
Bytes innr_property(float value, std::uint8_t target, std::uint8_t operation) {
  ByteWriter out;
  out.f32(value);
  out.u8(target);
  out.u8(operation);
  return out.bytes;
}
Bytes note_type_dnam() {
  ByteWriter out;
  out.u8(1);
  return out.bytes;
}
Bytes note_data() {
  ByteWriter out;
  out.u32(100);
  out.f32(2.5f);
  return out.bytes;
}
Bytes note_modt(const std::vector<std::uint32_t>& addon_nodes = {42u}) {
  ByteWriter out;
  out.u32(4);
  out.u32(1);
  out.u32(static_cast<std::uint32_t>(addon_nodes.size()));
  out.u32(0);
  out.u32(1);
  out.u32(0x0A0B0C0Du);
  out.sig("dds");
  out.u32(0x11121314u);
  for (const auto node : addon_nodes) { out.u32(node); }
  out.u32(0x71727374u);
  out.sig("bgsm");
  out.u32(0x81828384u);
  return out.bytes;
}
Bytes ench_enit() {
  ByteWriter out;
  out.i32(5);
  out.u32(0x4u);
  out.u32(0);
  out.i32(10);
  out.u32(0);
  out.u32(6);
  out.f32(1.0f);
  out.u32(0);
  out.u32(0);
  return out.bytes;
}
Bytes amdl_dnam() {
  ByteWriter out;
  for (std::uint32_t index = 0; index < 16; ++index) {
    if (index == 4 || index == 11) {
      out.u32(index + 1);
    } else { out.f32(1.0f + static_cast<float>(index)); }
  }
  return out.bytes;
}
Bytes aor2() {
  ByteWriter out;
  out.f32(600.0f);
  out.f32(1.0f);
  out.f32(30.0f);
  out.u8(1);
  out.u8(0);
  out.u8(0);
  out.u8(0);
  return out.bytes;
}
void write_group(ByteWriter& out, std::string_view label, const std::vector<Entry>& entries) {
  const auto group = fo4::test::begin_group(out, label, 0);
  for (const auto& entry : entries) {
    const auto record = fo4::test::begin_record(out, label, 0, raw_id(entry.local_id));
    for (const auto& sub : entry.subs) { fo4::test::write_subrecord(out, sub.signature, sub.data); }
    fo4::test::end_record(out, record);
  }
  fo4::test::end_group(out, group);
}
std::vector<std::byte> make_plugin() {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm", "MagicMaster.esp"}, 2, 0x900, 1.0f, 0);
  write_group(out, "SNDR", {{0x800, {{"EDID", zstr("RadicleSoundA")}}}, {0x808, {{"EDID", zstr("RadicleSoundB")}}}});
  write_group(out, "CELL", {{0x81A, {{"EDID", zstr("RadicleCellA")}}}, {0x81B, {{"EDID", zstr("RadicleCellB")}}}});
  write_group(out, "NOTE", {{0x810, {{"EDID", zstr("RadicleNote")}, {"OBND", zeros(12)}, {"FULL", zstr("Note")}, {"MODL", zstr("Note.nif")},
                                     {"MODT", note_modt()}, {"ICON", zstr("Icon.dds")}, {"YNAM", u32_bytes(raw_id(0x800))}, {"ZNAM", u32_bytes(raw_id(0x800))},
                                     {"DNAM", note_type_dnam()}, {"DATA", note_data()}, {"PNAM", zstr("Program.psc")}}}});
  write_group(out, "ENCH", {{0x811, {{"EDID", zstr("RadicleEnchant")}, {"OBND", zeros(12)}, {"FULL", zstr("Enchant")}, {"ENIT", ench_enit()},
                                     {"EFID", u32_bytes(raw_id(0x800))}, {"EFIT", zeros(12)}}}, {0x817, {{"EDID", zstr("RadicleEnchantB")}, {"OBND", zeros(12)},
                                     {"ENIT", ench_enit()}}}});
  write_group(out, "AMDL", {{0x812, {{"EDID", zstr("RadicleAimModel")}, {"DNAM", amdl_dnam()}}}});
  write_group(out, "AORU", {{0x813, {{"EDID", zstr("RadicleAttraction")}, {"AOR2", aor2()}}}});
  write_group(out, "PKIN", {{0x814, {{"EDID", zstr("RadiclePackIn")}, {"OBND", zeros(12)}, {"FLTR", zstr("Filter.txt")}, {"CNAM", u32_bytes(raw_id(0x81A))},
                                     {"VNAM", u32_bytes(1)}}}});
  write_group(out, "DOBJ", {{0x815, {{"EDID", zstr("RadicleObjects")}, {"DNAM", zeros(8)}}}});
  write_group(out, "INNR", {{0x816, {{"EDID", zstr("RadicleNaming")}, {"UNAM", u32_bytes(29)}, {"VNAM", u32_bytes(2)}, {"WNAM", zstr("RadicleRuleA")},
                                     {"KSIZ", u32_bytes(1)}, {"KWDA", kwda_ids({0x81A})}, {"XNAM", innr_property(1.5f, 4, 0)}, {"YNAM", u16_bytes(0)},
                                     {"WNAM", zstr("RadicleRuleB")}, {"KSIZ", u32_bytes(2)}, {"KWDA", kwda_ids({0x81A, 0x81B})},
                                     {"XNAM", innr_property(1.5f, 4, 0)}, {"YNAM", u16_bytes(7)}}}});
  return out.bytes;
}
Bytes subrecord_at(const fo4::Record& record, std::string_view signature, std::size_t ordinal) {
  const auto wanted = fo4::Signature::from_string(signature);
  std::size_t seen = 0;
  for (const auto& sub : record.subrecords) {
    if (sub.signature != wanted) continue;
    if (seen++ == ordinal) return sub.data;
  }
  return {};
}
}  // namespace
TEST(ItemModRecordsSynthetic, EveryScalarRowDecodesOnTheFixture) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  for (const auto& item : k_items) {
    const auto signature = fo4::Signature::from_string(item.signature);
    const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(item.key));
    ASSERT_NE(record, nullptr) << item.signature;
    const auto fields = fo4::schema::scalar_fields(signature);
    std::size_t decoded = 0;
    for (const auto& field : fields) {
      const auto* sub = find_subrecord(*record, field.scalar.subrecord);
      ASSERT_NE(sub, nullptr) << field.path;
      const auto bytes = fo4::schema::scalar_field_bytes(sub->data, field.scalar);
      ASSERT_FALSE(bytes.empty()) << field.path;
      EXPECT_NO_THROW(static_cast<void>(fo4::schema::decode_scalar(bytes, field.scalar))) << field.path;
      ++decoded;
    }
    EXPECT_EQ(decoded, fields.size()) << item.signature;
  }
}
TEST(ItemModRecordsSynthetic, ModelInfoSegmentRowsReadAndWriteAtTheirSegmentBase) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto key = fo4::FormKey::parse("000810:Patch.esp");
  const auto* record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  const auto read_row = [](const fo4::Record& from, std::string_view path) {
    const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("NOTE"), path);
    EXPECT_TRUE(field.has_value()) << path;
    if (!field) return std::string{};
    const auto* sub = find_subrecord(from, field->scalar.subrecord);
    EXPECT_NE(sub, nullptr) << path;
    if (sub == nullptr) return std::string{};
    return fo4::schema::decode_scalar(fo4::schema::scalar_field_bytes(sub->data, field->scalar), field->scalar);
  };
  EXPECT_EQ(read_row(*record, "NOTE\\ModelInfoTextureFileHash"), std::to_string(0x0A0B0C0Du));
  EXPECT_EQ(read_row(*record, "NOTE\\ModelInfoAddonNode"), "42");
  EXPECT_EQ(read_row(*record, "NOTE\\ModelInfoMaterialFileHash"), std::to_string(0x71727374u));
  const auto addon = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("NOTE"), "NOTE\\ModelInfoAddonNode");
  ASSERT_TRUE(addon.has_value());
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *addon, 0, "7"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* saved = fo4::find_record(reread, key);
  ASSERT_NE(saved, nullptr);
  EXPECT_EQ(read_row(*saved, "NOTE\\ModelInfoAddonNode"), "7");
  EXPECT_EQ(read_row(*saved, "NOTE\\ModelInfoTextureFileHash"), std::to_string(0x0A0B0C0Du));
  EXPECT_EQ(read_row(*saved, "NOTE\\ModelInfoMaterialFileHash"), std::to_string(0x71727374u));
  const auto* modt = find_subrecord(*saved, fo4::Signature::from_string("MODT"));
  ASSERT_NE(modt, nullptr);
  EXPECT_EQ(modt->data, note_modt({7u}));
  EXPECT_TRUE(fo4::schema::scalar_field_bytes(note_modt({}), addon->scalar).empty());
}
TEST(ItemModRecordsSynthetic, FlagsRowNamesComeFromXEdit) {
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("ENCH"), "ENCH\\Flags");
  ASSERT_TRUE(field.has_value());
  const auto name = fo4::schema::scalar_value_name(field->scalar, 4);
  ASSERT_TRUE(name.has_value());
  EXPECT_EQ(*name, "Extend Duration On Recast");
}
TEST(ItemModRecordsSynthetic, EditsOneRowPerRecordAndRereads) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  for (const auto& item : k_items) {
    const auto signature = fo4::Signature::from_string(item.signature);
    const auto record = fo4::FormKey::parse(item.key);
    if (!item.scalar_path.empty()) {
      const auto scalar = fo4::schema::scalar_field_descriptor(signature, item.scalar_path);
      ASSERT_TRUE(scalar.has_value()) << item.scalar_path;
      EXPECT_EQ(fo4::set_record_scalar(plugin, record, *scalar, item.scalar_value), fo4::ScalarMutationStatus::updated) << item.scalar_path;
    }
    if (!item.text_path.empty()) {
      EXPECT_EQ(fo4::set_record_string(plugin, record, item.text_path, 0, "Edited.nif"), fo4::ScalarMutationStatus::updated) << item.text_path;
    }
    if (!item.link_path.empty()) {
      const auto link = fo4::schema::formlink_field_descriptor(signature, item.link_path);
      ASSERT_TRUE(link.has_value()) << item.link_path;
      EXPECT_EQ(fo4::set_record_formlink_field(plugin, record, *link, fo4::FormKey::parse(item.link_target)), fo4::FormLinkFieldMutationStatus::updated)
          << item.link_path;
    }
  }
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto hits = fo4::collect_form_links(reread);
  for (const auto& item : k_items) {
    const auto signature = fo4::Signature::from_string(item.signature);
    const auto record_key = fo4::FormKey::parse(item.key);
    const auto* record = fo4::find_record(reread, record_key);
    ASSERT_NE(record, nullptr) << item.signature;
    if (!item.scalar_path.empty()) {
      const auto scalar = fo4::schema::scalar_field_descriptor(signature, item.scalar_path);
      ASSERT_TRUE(scalar.has_value());
      const auto* scalar_sub = find_subrecord(*record, scalar->scalar.subrecord);
      ASSERT_NE(scalar_sub, nullptr);
      const auto expected = fo4::schema::encode_scalar(item.scalar_value, scalar->scalar);
      const auto actual = fo4::schema::scalar_field_bytes(scalar_sub->data, scalar->scalar);
      EXPECT_EQ(Bytes(actual.begin(), actual.end()), expected) << item.scalar_path;
    }
    if (!item.text_path.empty()) {
      const auto text = fo4::schema::scalar_field_descriptor(signature, item.text_path);
      ASSERT_TRUE(text.has_value());
      const auto* text_sub = find_subrecord(*record, text->scalar.subrecord);
      ASSERT_NE(text_sub, nullptr);
      EXPECT_EQ(text_sub->data, zstr("Edited.nif")) << item.text_path;
    }
    if (!item.link_path.empty()) {
      const auto link = fo4::schema::formlink_field_descriptor(signature, item.link_path);
      ASSERT_TRUE(link.has_value());
      const auto target = fo4::FormKey::parse(item.link_target);
      const bool found = std::any_of(hits.begin(), hits.end(), [&](const fo4::FormLinkHit& hit) {
        return hit.record == record_key && hit.subrecord == link->subrecord && hit.key == target;
      });
      EXPECT_TRUE(found) << item.link_path;
    }
  }
}
TEST(ItemModRecordsSynthetic, InnrNamingRuleRowsAddressEachName) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto innr = fo4::Signature::from_string("INNR");
  const auto key = fo4::FormKey::parse("000816:Patch.esp");
  const auto rulesets = fo4::schema::scalar_field_descriptor(innr, "INNR\\RulesetCount");
  const auto text = fo4::schema::scalar_field_descriptor(innr, "INNR\\NameText");
  const auto count = fo4::schema::scalar_field_descriptor(innr, "INNR\\KeywordCount");
  const auto index = fo4::schema::scalar_field_descriptor(innr, "INNR\\NameIndex");
  const auto value = fo4::schema::scalar_field_descriptor(innr, "INNR\\PropertyValue");
  const auto target = fo4::schema::scalar_field_descriptor(innr, "INNR\\PropertyTarget");
  const auto operation = fo4::schema::scalar_field_descriptor(innr, "INNR\\PropertyOperator");
  ASSERT_TRUE(rulesets.has_value());
  ASSERT_TRUE(text.has_value());
  ASSERT_TRUE(count.has_value());
  ASSERT_TRUE(index.has_value());
  ASSERT_TRUE(value.has_value());
  ASSERT_TRUE(target.has_value());
  ASSERT_TRUE(operation.has_value());
  EXPECT_EQ(fo4::record_field_count(plugin, key, *rulesets), 1u);
  EXPECT_EQ(fo4::record_field_count(plugin, key, *text), 2u);
  EXPECT_EQ(fo4::record_field_count(plugin, key, *count), 2u);
  EXPECT_EQ(fo4::record_field_count(plugin, key, *index), 2u);
  EXPECT_EQ(fo4::record_field_count(plugin, key, *value), 2u);
  const auto* before = fo4::find_record(plugin, key);
  ASSERT_NE(before, nullptr);
  EXPECT_EQ(subrecord_at(*before, "WNAM", 0), zstr("RadicleRuleA"));
  EXPECT_EQ(subrecord_at(*before, "WNAM", 1), zstr("RadicleRuleB"));
  EXPECT_EQ(subrecord_at(*before, "KSIZ", 1), u32_bytes(2));
  EXPECT_EQ(subrecord_at(*before, "YNAM", 1), u16_bytes(7));
  EXPECT_EQ(subrecord_at(*before, "XNAM", 1), innr_property(1.5f, 4, 0));
  const auto xnam = subrecord_at(*before, "XNAM", 0);
  const auto ynam = subrecord_at(*before, "YNAM", 1);
  const auto ksiz = subrecord_at(*before, "KSIZ", 1);
  const auto value_bytes = fo4::schema::scalar_field_bytes(xnam, value->scalar);
  EXPECT_EQ(Bytes(value_bytes.begin(), value_bytes.end()), u32_bytes(0x3FC00000u));
  EXPECT_EQ(fo4::schema::decode_scalar(value_bytes, value->scalar), "1.5");
  EXPECT_EQ(fo4::schema::decode_scalar(fo4::schema::scalar_field_bytes(xnam, target->scalar), target->scalar), "4");
  EXPECT_EQ(fo4::schema::decode_scalar(fo4::schema::scalar_field_bytes(xnam, operation->scalar), operation->scalar), "0");
  EXPECT_EQ(fo4::schema::decode_scalar(ynam, index->scalar), "7");
  EXPECT_EQ(fo4::schema::decode_scalar(ksiz, count->scalar), "2");
  const auto untouched = fo4::read_plugin(make_plugin(), "Patch.esp");
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *index, 2, "4"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_string(plugin, key, *text, 2, "RadicleRuleD"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_THROW(fo4::set_record_scalar(plugin, key, *rulesets, 0, "9"), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::set_record_scalar(plugin, key, *count, 0, "3"), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::write_plugin(plugin), fo4::write_plugin(untouched));
  EXPECT_EQ(fo4::set_record_string(plugin, key, *text, 1, "RadicleRuleC"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *index, 1, "9"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* after = fo4::find_record(reread, key);
  ASSERT_NE(after, nullptr);
  EXPECT_EQ(subrecord_at(*after, "WNAM", 0), zstr("RadicleRuleA"));
  EXPECT_EQ(subrecord_at(*after, "WNAM", 1), zstr("RadicleRuleC"));
  EXPECT_EQ(subrecord_at(*after, "YNAM", 0), u16_bytes(0));
  EXPECT_EQ(subrecord_at(*after, "YNAM", 1), u16_bytes(9));
  EXPECT_EQ(subrecord_at(*after, "KSIZ", 1), u32_bytes(2));
  EXPECT_EQ(subrecord_at(*after, "KWDA", 0), kwda_ids({0x81A}));
  EXPECT_EQ(subrecord_at(*after, "KWDA", 1), kwda_ids({0x81A, 0x81B}));
  EXPECT_EQ(subrecord_at(*after, "XNAM", 1), innr_property(1.5f, 4, 0));
  EXPECT_EQ(subrecord_at(*after, "VNAM", 0), u32_bytes(2));
}
TEST(ItemModRecordsSynthetic, EmbeddedRunMemberStringResizesToTheNewText) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto key = fo4::FormKey::parse("000816:Patch.esp");
  auto text = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("INNR"), "INNR\\NameText");
  ASSERT_TRUE(text.has_value());
  text->scalar.embedded = true;
  EXPECT_EQ(fo4::set_record_string(plugin, key, *text, 1, "RadicleRuleLonger"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* after = fo4::find_record(reread, key);
  ASSERT_NE(after, nullptr);
  EXPECT_EQ(subrecord_at(*after, "WNAM", 1), zstr("RadicleRuleLonger"));
}
TEST(ItemModRecordsSynthetic, FixtureRecordsPassAuthoringPreflight) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  for (const auto& item : k_items) {
    const auto issues = fo4::schema::preflight_authoring_record(plugin, fo4::FormKey::parse(item.key));
    EXPECT_TRUE(issues.empty()) << item.signature;
  }
}
}  // namespace sec_test_item_mod_records

namespace sec_test_weapon_damage_api {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter;
namespace {
Bytes u32_words(std::initializer_list<std::uint32_t> values) {
  ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}
fo4::Plugin weapon_plugin(std::string_view signature, const Bytes& dama, std::uint16_t form_version) {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm"}, 1, 0x900, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, 0x01000B01u, form_version);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Gun\0", 4});
  fo4::test::write_subrecord(out, "DAMA", dama);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Guns.esp");
}
const auto k_weapon = fo4::FormKey::parse("000B01:Guns.esp");
struct RefusalCase {
  const char* name;
  const char* signature;
  std::vector<std::uint32_t> dama;
  std::uint16_t form_version;
  const char* message;
};
class WeaponDamageApiRefusal : public testing::TestWithParam<RefusalCase> {};
}
TEST(WeaponDamageApi, ReadsEightByteEntriesBeforeTheCurveFormVersion) {
  const auto plugin = weapon_plugin("WEAP", u32_words({0x00000C10u, 5u, 0x00000C11u, 9u}), 131);
  const auto entries = fo4::forms::read_weapon_damage_types(plugin, k_weapon);
  ASSERT_EQ(entries.size(), 2U);
  EXPECT_EQ(entries[0].type.to_string(), "000C10:Fallout4.esm");
  EXPECT_EQ(entries[0].amount, 5U);
  EXPECT_EQ(entries[0].curve_table, fo4::FormKey{});
  EXPECT_EQ(entries[1].type.to_string(), "000C11:Fallout4.esm");
  EXPECT_EQ(entries[1].amount, 9U);
}
TEST(WeaponDamageApi, ReadsTwelveByteEntriesWithTheirCurveTable) {
  const auto plugin = weapon_plugin("WEAP", u32_words({0x00000C10u, 7u, 0x00000D20u, 0x00000C11u, 3u, 0u}), 152);
  const auto entries = fo4::forms::read_weapon_damage_types(plugin, k_weapon);
  ASSERT_EQ(entries.size(), 2U);
  EXPECT_EQ(entries[0].amount, 7U);
  EXPECT_EQ(entries[0].curve_table.to_string(), "000D20:Fallout4.esm");
  EXPECT_EQ(entries[1].amount, 3U);
  EXPECT_EQ(entries[1].curve_table, fo4::FormKey{});
}
TEST_P(WeaponDamageApiRefusal, Throws) {
  const auto& c = GetParam();
  ByteWriter dama;
  for (const auto word : c.dama) dama.u32(word);
  const auto plugin = weapon_plugin(c.signature, dama.bytes, c.form_version);
  try {
    (void)fo4::forms::read_weapon_damage_types(plugin, k_weapon);
    ADD_FAILURE() << "expected a refusal";
  } catch (const std::runtime_error& error) { EXPECT_NE(std::string(error.what()).find(c.message), std::string::npos) << error.what(); }
}
INSTANTIATE_TEST_SUITE_P( Cases, WeaponDamageApiRefusal,
    testing::Values(RefusalCase{"NotAWeapon", "ARMO", {0x00000C10u, 5u}, 131, "does not resolve to a WEAP"},
                    RefusalCase{"PartialEntry", "WEAP", {0x00000C10u, 5u, 0x00000C11u}, 131, "whole number of entries"},
                    RefusalCase{"LinkOutsideMasters", "WEAP", {0x05000C10u, 5u}, 131, "outside the master table"}),
    [](const testing::TestParamInfo<RefusalCase>& info) { return std::string(info.param.name); });
}  // namespace sec_test_weapon_damage_api
