#include "esm_test_helpers.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_conditions.h"
#include "fo4/c_api_env.h"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/condition_scopes.hpp"
#include "fo4/schema/ctda.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>

namespace sec_test_ctda_model {
namespace {
fo4::test::ByteWriter make_ctda(std::uint8_t flags_byte, std::uint32_t comparison, std::uint16_t function, std::uint16_t unknown2,
                                std::int32_t param1, std::int32_t param2, std::uint32_t run_on, std::uint32_t reference, std::int32_t unknown3) {
  fo4::test::ByteWriter ctda;
  ctda.u8(flags_byte);
  ctda.u8(0);
  ctda.u8(0);
  ctda.u8(0);
  ctda.u32(comparison);
  ctda.u16(function);
  ctda.u16(unknown2);
  ctda.u32(static_cast<std::uint32_t>(param1));
  ctda.u32(static_cast<std::uint32_t>(param2));
  ctda.u32(run_on);
  ctda.u32(reference);
  ctda.u32(static_cast<std::uint32_t>(unknown3));
  return ctda;
}
fo4::Record* find_record_mutable(fo4::Plugin& plugin, std::string_view key) {
  fo4::Record* found = nullptr;
  const auto target = fo4::FormKey::parse(key);
  fo4::visit_records(plugin, [&](fo4::Record& record) {
    if (found == nullptr && record.header.signature != fo4::sig_tes4 && record.form_key == target) { found = &record; }
  });
  return found;
}
fo4::Plugin make_plugin_with_conditions() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x800, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, "WEAP", 0);
  const auto record = fo4::test::begin_record(out, "WEAP", 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"CondWeapon\0", 11});
  fo4::test::ByteWriter citc;
  citc.u32(2);
  fo4::test::write_subrecord(out, "CITC", citc.bytes);
  fo4::test::write_subrecord(out, "CTDA", make_ctda(0xE0 | 0x04, 0, 1, 0, 0x02000812, 0, 0, 0, -1).bytes);
  fo4::test::write_subrecord(out, "CTDA", make_ctda(0, 0x3F800000u, 8, 0, 1, 0, 2, 0x00000800, -1).bytes);
  fo4::test::write_subrecord(out, "CIS1", std::string_view{"SomeKeyword\0", 12});
  fo4::test::write_subrecord(out, "CIS2", std::string_view{"TargetName\0", 11});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Cond.esp");
}
const fo4::Record* find_cond_record(const fo4::Plugin& plugin) { return fo4::find_record(plugin, fo4::FormKey::parse("000800:Cond.esp")); }
}  // namespace
TEST(CtdaModel, ParseSerializesFunctionConditionByteIdentically) {
  auto bytes = make_ctda(0xE0 | 0x04, 0x3F800000u, 277, 0, 0x02000812, 7, 3, 0x01000800, -1).bytes;
  const auto condition = fo4::parse_ctda_condition(bytes);
  EXPECT_EQ(condition.flags_byte, 0xE4u);
  EXPECT_EQ(condition.flags(), 0x04u);            // UseGlobal
  EXPECT_EQ(condition.compare_operator(), 0x7u);  // high 3 bits
  EXPECT_TRUE(condition.use_global());
  EXPECT_FALSE(condition.is_event_data());
  EXPECT_EQ(condition.comparison_raw, 0x3F800000u);
  EXPECT_FLOAT_EQ(condition.comparison_float(), 1.0f);
  EXPECT_EQ(condition.function, 277);
  EXPECT_EQ(condition.param1, 0x02000812);
  EXPECT_EQ(condition.param2, 7);
  EXPECT_EQ(condition.run_on, 3);
  EXPECT_EQ(condition.reference, 0x01000800);
  EXPECT_EQ(condition.unknown3, -1);
  EXPECT_EQ(fo4::serialize_ctda_condition(condition), bytes);
}
TEST(CtdaModel, GetEventDataLayoutParsesAndSerializes) {
  auto bytes = make_ctda(0, 0x3F800000u, 576, 0x314F, 0x02000812, 0x55, 7, 0x01000800, -1).bytes;
  const auto condition = fo4::parse_ctda_condition(bytes);
  EXPECT_TRUE(condition.is_event_data());
  EXPECT_EQ(condition.function, 576);
  EXPECT_EQ(condition.comparison_raw, 0x3F800000u);
  EXPECT_EQ(condition.unknown2, 0x314F);
  EXPECT_EQ(condition.param1, 0x02000812);
  EXPECT_EQ(condition.param2, 0x55);
  EXPECT_EQ(condition.run_on, 7u);
  EXPECT_EQ(condition.reference, 0x01000800u);
  EXPECT_EQ(condition.unknown3, -1);
  EXPECT_EQ(fo4::serialize_ctda_condition(condition), bytes);
}
TEST(CtdaModel, FunctionFourThousandSixHundredSeventyTwoIsNotGetEventData) {
  auto bytes = make_ctda(0, 0, 4672, 0, 0x314B0000, 0, 0, 0, -1).bytes;
  const auto condition = fo4::parse_ctda_condition(bytes);
  EXPECT_FALSE(condition.is_event_data());
  EXPECT_EQ(condition.function, 4672);
}
TEST(CtdaModel, TwentyEightBytePayloadIsRefused) {
  auto bytes = make_ctda(0, 0, 576, 0x314F, 0x02000812, 0, 7, 0x01000800, -1).bytes;
  bytes.resize(28);
  EXPECT_THROW(fo4::parse_ctda_condition(bytes), std::out_of_range);
}
TEST(CtdaModel, TruncatedPayloadThrows) {
  auto bytes = make_ctda(0, 0, 1, 0, 0, 0, 0, 0, -1).bytes;
  EXPECT_THROW(fo4::parse_ctda_condition( std::span<const std::byte>(bytes.data(), bytes.size() - 1)), std::out_of_range);
}
TEST(CtdaModel, OverlongPayloadThrows) {
  auto bytes = make_ctda(0, 0, 1, 0, 0, 0, 0, 0, -1).bytes;
  bytes.push_back(std::byte{0});
  EXPECT_THROW(fo4::parse_ctda_condition(bytes), std::out_of_range);
}
TEST(CtdaModel, PaddingBytesSurviveAConditionEdit) {
  auto bytes = make_ctda(0x40, 0x3F800000u, 8, 0, 1, 0, 2, 0x00000800, -1).bytes;
  bytes[1] = std::byte{0xA1};
  bytes[2] = std::byte{0xB2};
  bytes[3] = std::byte{0xC3};
  auto condition = fo4::parse_ctda_condition(bytes);
  condition.comparison_raw = 0x40000000u;
  auto expected = make_ctda(0x40, 0x40000000u, 8, 0, 1, 0, 2, 0x00000800, -1).bytes;
  expected[1] = std::byte{0xA1};
  expected[2] = std::byte{0xB2};
  expected[3] = std::byte{0xC3};
  EXPECT_EQ(fo4::serialize_ctda_condition(condition), expected);
}
TEST(CtdaModel, ReadAttachesCisStringsToPrecedingCondition) {
  auto plugin = make_plugin_with_conditions();
  const auto* record = find_cond_record(plugin);
  ASSERT_NE(record, nullptr);
  const auto conditions = fo4::read_ctda_conditions(*record);
  ASSERT_EQ(conditions.size(), 2u);
  EXPECT_FALSE(conditions[0].parameter1_string.has_value());
  EXPECT_FALSE(conditions[0].parameter2_string.has_value());
  ASSERT_TRUE(conditions[1].parameter1_string.has_value());
  EXPECT_EQ(*conditions[1].parameter1_string, "SomeKeyword");
  ASSERT_TRUE(conditions[1].parameter2_string.has_value());
  EXPECT_EQ(*conditions[1].parameter2_string, "TargetName");
}
TEST(CtdaModel, WriteReplacesRunAndUpdatesCitcCount) {
  auto plugin = make_plugin_with_conditions();
  const auto* original = find_cond_record(plugin);
  ASSERT_NE(original, nullptr);
  EXPECT_EQ(fo4::read_ctda_conditions(*original).size(), 2u);
  fo4::CtdaCondition single;
  single.flags_byte = 0x40;  // LessThan, no flags
  single.comparison_raw = 0x40000000u;
  single.function = 8;
  single.param1 = 3;
  single.run_on = 0;
  single.reference = 0x02000800;
  single.unknown3 = -1;
  fo4::Plugin mutable_plugin = plugin;  // copy for mutation
  auto* record = find_record_mutable(mutable_plugin, "000800:Cond.esp");
  ASSERT_NE(record, nullptr);
  ASSERT_TRUE(fo4::write_ctda_conditions(*record, std::span<const fo4::CtdaCondition>{&single, 1}));
  const auto& subrecords = record->subrecords;
  ASSERT_GE(subrecords.size(), 2u);
  EXPECT_EQ(subrecords[1].signature.to_string(), "CITC");
  std::uint32_t count = 0;
  std::memcpy(&count, subrecords[1].data.data(), 4);
  EXPECT_EQ(count, 1u);
  EXPECT_EQ(subrecords[2].signature.to_string(), "CTDA");
  const auto reread = fo4::read_ctda_conditions(*record);
  ASSERT_EQ(reread.size(), 1u);
  EXPECT_EQ(reread[0].function, 8);
  EXPECT_EQ(reread[0].compare_operator(), 0x2u);
  EXPECT_FLOAT_EQ(reread[0].comparison_float(), 2.0f);
  EXPECT_EQ(reread[0].reference, 0x02000800);
  for (const auto& sub : subrecords) {
    EXPECT_NE(sub.signature.to_string(), "CIS1");
    EXPECT_NE(sub.signature.to_string(), "CIS2");
  }
}
TEST(CtdaModel, WriteRefusesRecordWithoutConditions) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x800, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  const auto record = fo4::test::begin_record(out, "MISC", 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"NoCond\0", 7});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  auto plugin = fo4::read_plugin(out.bytes, "NoCond.esp");
  auto* target = find_record_mutable(plugin, "000800:NoCond.esp");
  ASSERT_NE(target, nullptr);
  EXPECT_FALSE(fo4::write_ctda_conditions(*target, {}));
}
TEST(CtdaModel, SetRecordConditionsRoundTripsThroughWriter) {
  auto plugin = make_plugin_with_conditions();
  fo4::CtdaCondition condition;
  condition.flags_byte = 0;
  condition.comparison_raw = 0x3F800000u;
  condition.function = 277;
  condition.param1 = 0x02000812;
  condition.run_on = 1;
  condition.reference = 0x01000800;
  condition.unknown3 = -1;
  EXPECT_EQ(fo4::set_record_conditions( plugin, fo4::FormKey::parse("000800:Cond.esp"),
      std::span<const fo4::CtdaCondition>{&condition, 1}), fo4::ConditionMutationStatus::updated);
  const auto written = fo4::write_plugin(plugin);
  const auto reread = fo4::read_plugin(written, "Cond.esp");
  const auto* record = find_cond_record(reread);
  ASSERT_NE(record, nullptr);
  const auto conditions = fo4::read_ctda_conditions(*record);
  ASSERT_EQ(conditions.size(), 1u);
  EXPECT_EQ(conditions[0].function, 277);
  EXPECT_EQ(conditions[0].param1, 0x02000812);
  EXPECT_EQ(conditions[0].reference, 0x01000800);
  EXPECT_FLOAT_EQ(conditions[0].comparison_float(), 1.0f);
}
namespace {
fo4::Plugin make_plugin_with_layout(const std::vector<std::string_view>& layout, std::string_view record_type = "WEAP") {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x800, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, record_type, 0);
  const auto record = fo4::test::begin_record(out, record_type, 0, 0x00000800);
  std::uint16_t function = 1;
  for (const auto sig : layout) {
    if (sig == "CTDA") {
      fo4::test::write_subrecord(out, "CTDA", make_ctda(0, 0x3F800000u, function++, 0, 1, 0, 0, 0, -1).bytes);
    } else if (sig == "CITC") {
      fo4::test::ByteWriter citc;
      citc.u32(2);
      fo4::test::write_subrecord(out, "CITC", citc.bytes);
    } else {
      fo4::test::write_subrecord(out, sig, std::string_view{"Zed\0", 4});
    }
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Cond.esp");
}
fo4::CtdaCondition replacement_condition() {
  fo4::CtdaCondition c;
  c.comparison_raw = 0x3F800000u;
  c.function = 99;
  c.unknown3 = -1;
  return c;
}
std::vector<std::string> signatures_of(const fo4::Record& record) {
  std::vector<std::string> sigs;
  for (const auto& sub : record.subrecords) sigs.push_back(sub.signature.to_string());
  return sigs;
}
}
TEST(CtdaModel, SetRecordConditionsDistinguishesMissingRecordAndNoList) {
  auto plugin = make_plugin_with_layout({"EDID", "NAM0"});
  const auto before = fo4::write_plugin(plugin);
  const std::vector<fo4::CtdaCondition> conditions{replacement_condition()};
  EXPECT_EQ(fo4::set_record_conditions(plugin, fo4::FormKey::parse("000999:Cond.esp"), conditions), fo4::ConditionMutationStatus::record_missing);
  EXPECT_EQ(fo4::set_record_conditions(plugin, fo4::FormKey::parse("000800:Cond.esp"), conditions), fo4::ConditionMutationStatus::no_condition_list);
  EXPECT_EQ(fo4::set_record_conditions(plugin, fo4::FormKey::parse("000800:Cond.esp"), {}), fo4::ConditionMutationStatus::unchanged);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(CtdaModel, WriteRefusesRecordWithSeveralConditionLists) {
  auto plugin = make_plugin_with_layout({"EDID", "CTDA", "CTDA", "NAM0", "CTDA"});
  auto* record = find_record_mutable(plugin, "000800:Cond.esp");
  ASSERT_NE(record, nullptr);
  const auto before = record->subrecords;
  const auto condition = replacement_condition();
  const std::span<const fo4::CtdaCondition> span{&condition, 1};
  EXPECT_EQ(fo4::write_ctda_conditions_in(*record, 0, record->subrecords.size(), span, std::nullopt), fo4::CtdaScopeWrite::multiple_lists);
  EXPECT_FALSE(fo4::write_ctda_conditions(*record, span));
  EXPECT_EQ(fo4::set_record_conditions(plugin, fo4::FormKey::parse("000800:Cond.esp"), span), fo4::ConditionMutationStatus::multiple_lists);
  record = find_record_mutable(plugin, "000800:Cond.esp");
  ASSERT_NE(record, nullptr);
  ASSERT_EQ(record->subrecords.size(), before.size());
  for (std::size_t i = 0; i < before.size(); ++i) {
    EXPECT_EQ(record->subrecords[i].signature, before[i].signature);
    EXPECT_EQ(record->subrecords[i].data, before[i].data);
  }
}
TEST(CtdaModel, ReadRefusesSeveralConditionListsButAllowsBoundedRuns) {
  auto plugin = make_plugin_with_layout({"EDID", "CTDA", "CTDA", "NAM0", "CTDA"});
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000800:Cond.esp"));
  ASSERT_NE(record, nullptr);
  EXPECT_THROW(fo4::read_ctda_conditions(*record), std::runtime_error);
  EXPECT_THROW(fo4::read_ctda_conditions_in(*record, 1, 5), std::runtime_error);
  const auto first = fo4::read_ctda_conditions_in(*record, 1, 3);
  ASSERT_EQ(first.size(), 2u);
  EXPECT_EQ(first[0].function, 1);
  EXPECT_EQ(first[1].function, 2);
  const auto second = fo4::read_ctda_conditions_in(*record, 4, 5);
  ASSERT_EQ(second.size(), 1u);
  EXPECT_EQ(second[0].function, 3);
}
TEST(CtdaModel, ReadDoesNotAttachCisAfterTheRunEnds) {
  auto plugin = make_plugin_with_layout({"CTDA", "NAM0", "CIS1", "CIS2"});
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000800:Cond.esp"));
  ASSERT_NE(record, nullptr);
  const auto conditions = fo4::read_ctda_conditions(*record);
  ASSERT_EQ(conditions.size(), 1u);
  EXPECT_FALSE(conditions[0].parameter1_string.has_value());
  EXPECT_FALSE(conditions[0].parameter2_string.has_value());
}
TEST(CtdaModel, ReadRefusesPayloadOrStringsThatCannotRoundTrip) {
  fo4::CtdaCondition condition;
  condition.function = 8;
  condition.parameter1_string = "first";
  fo4::Record record;
  record.subrecords = fo4::serialize_ctda_run(std::span(&condition, 1));
  record.subrecords[0].data.push_back(std::byte{0x55});
  EXPECT_THROW(fo4::read_ctda_conditions(record), std::runtime_error);
  record.subrecords = fo4::serialize_ctda_run(std::span(&condition, 1));
  record.subrecords[1].data.push_back(std::byte{0x55});
  EXPECT_THROW(fo4::read_ctda_conditions(record), std::runtime_error);
  record.subrecords = fo4::serialize_ctda_run(std::span(&condition, 1));
  record.subrecords[0].data.resize(4);
  EXPECT_THROW(fo4::read_ctda_conditions(record), fo4::CtdaNotLosslessError);
}
TEST(CtdaModel, EmptyCisPayloadReachesZstringLossyThenFailsLossless) {
  fo4::CtdaCondition condition;
  condition.function = 8;
  condition.parameter1_string = "";
  fo4::Record record;
  record.subrecords = fo4::serialize_ctda_run(std::span(&condition, 1));
  ASSERT_EQ(record.subrecords.size(), 2u);
  ASSERT_EQ(record.subrecords[1].signature.to_string(), "CIS1");
  record.subrecords[1].data.clear();
  ASSERT_TRUE(record.subrecords[1].data.empty());
  EXPECT_THROW(fo4::read_ctda_conditions(record), fo4::CtdaNotLosslessError);
}
TEST(CtdaModel, WriteKeepsSubrecordsAroundSingleRun) {
  auto plugin = make_plugin_with_layout({"EDID", "CTDA", "CTDA", "NAM0", "DESC"});
  auto* record = find_record_mutable(plugin, "000800:Cond.esp");
  ASSERT_NE(record, nullptr);
  const auto condition = replacement_condition();
  ASSERT_TRUE(fo4::write_ctda_conditions(*record, std::span<const fo4::CtdaCondition>{&condition, 1}));
  const std::vector<std::string> expected{"EDID", "CTDA", "NAM0", "DESC"};
  EXPECT_EQ(signatures_of(*record), expected);
  ASSERT_EQ(fo4::read_ctda_conditions(*record).size(), 1u);
  EXPECT_EQ(fo4::read_ctda_conditions(*record)[0].function, 99);
}
TEST(CtdaModel, WriteReplacesRunWithCisAfterLeadingCitc) {
  auto plugin = make_plugin_with_layout( {"EDID", "CITC", "CTDA", "CIS1", "CIS2", "CTDA", "CIS2", "NAM0"});
  auto* record = find_record_mutable(plugin, "000800:Cond.esp");
  ASSERT_NE(record, nullptr);
  const auto condition = replacement_condition();
  ASSERT_TRUE(fo4::write_ctda_conditions(*record, std::span<const fo4::CtdaCondition>{&condition, 1}));
  const std::vector<std::string> expected{"EDID", "CITC", "CTDA", "NAM0"};
  EXPECT_EQ(signatures_of(*record), expected);
  std::uint32_t count = 0;
  std::memcpy(&count, record->subrecords[1].data.data(), 4);
  EXPECT_EQ(count, 1u);
}
TEST(CtdaModel, ScopedWriteLeavesOtherListUntouched) {
  auto plugin = make_plugin_with_layout({"EDID", "CTDA", "CTDA", "NAM0", "CTDA"});
  auto* record = find_record_mutable(plugin, "000800:Cond.esp");
  ASSERT_NE(record, nullptr);
  const auto condition = replacement_condition();
  EXPECT_EQ(fo4::write_ctda_conditions_in(*record, 1, 3, std::span<const fo4::CtdaCondition>{&condition, 1}, std::nullopt), fo4::CtdaScopeWrite::replaced);
  const std::vector<std::string> expected{"EDID", "CTDA", "NAM0", "CTDA"};
  EXPECT_EQ(signatures_of(*record), expected);
  const auto first = fo4::read_ctda_conditions_in(*record, 1, 2);
  ASSERT_EQ(first.size(), 1u);
  EXPECT_EQ(first[0].function, 99);
  const auto second = fo4::read_ctda_conditions_in(*record, 3, 4);
  ASSERT_EQ(second.size(), 1u);
  EXPECT_EQ(second[0].function, 3);
}
TEST(CtdaModel, WriteIgnoresLeadingCisBeforeFirstCtda) {
  auto plugin = make_plugin_with_layout({"EDID", "CIS1", "CTDA"});
  auto* record = find_record_mutable(plugin, "000800:Cond.esp");
  ASSERT_NE(record, nullptr);
  const auto condition = replacement_condition();
  ASSERT_TRUE(fo4::write_ctda_conditions(*record, std::span<const fo4::CtdaCondition>{&condition, 1}));
  const std::vector<std::string> expected{"EDID", "CIS1", "CTDA"};
  EXPECT_EQ(signatures_of(*record), expected);
  EXPECT_EQ(fo4::read_ctda_conditions(*record)[0].function, 99);
}
TEST(CtdaModel, InsertSetsCountOnExistingRequiredCitc) {
  auto plugin = make_plugin_with_layout({"EDID", "CITC", "DNAM"}, "SMBN");
  auto* record = find_record_mutable(plugin, "000800:Cond.esp");
  ASSERT_NE(record, nullptr);
  std::memset(record->subrecords[1].data.data(), 0, 4);
  const auto condition = replacement_condition();
  EXPECT_EQ(fo4::write_ctda_conditions_in(*record, 0, record->subrecords.size(), std::span<const fo4::CtdaCondition>{&condition, 1}, std::size_t{2}),
            fo4::CtdaScopeWrite::inserted);
  const std::vector<std::string> expected{"EDID", "CITC", "CTDA", "DNAM"};
  EXPECT_EQ(signatures_of(*record), expected);
  std::uint32_t count = 0;
  std::memcpy(&count, record->subrecords[1].data.data(), 4);
  EXPECT_EQ(count, 1u);
}
TEST(CtdaModel, InsertAddsCitcToRequiredTypeWithoutOne) {
  auto plugin = make_plugin_with_layout({"EDID", "SNAM", "DNAM"}, "SMQN");
  auto* record = find_record_mutable(plugin, "000800:Cond.esp");
  ASSERT_NE(record, nullptr);
  const auto condition = replacement_condition();
  EXPECT_EQ(fo4::write_ctda_conditions_in(*record, 0, record->subrecords.size(), std::span<const fo4::CtdaCondition>{&condition, 1}, std::size_t{2}),
            fo4::CtdaScopeWrite::inserted);
  const std::vector<std::string> expected{"EDID", "SNAM", "CITC", "CTDA", "DNAM"};
  EXPECT_EQ(signatures_of(*record), expected);
  std::uint32_t count = 0;
  std::memcpy(&count, record->subrecords[2].data.data(), 4);
  EXPECT_EQ(count, 1u);
}
TEST(CtdaModel, InsertAddsCitcToOptionalTypeWithoutOne) {
  auto plugin = make_plugin_with_layout({"EDID", "FNAM", "NVNM"}, "ACTI");
  auto* record = find_record_mutable(plugin, "000800:Cond.esp");
  ASSERT_NE(record, nullptr);
  const auto condition = replacement_condition();
  EXPECT_EQ(fo4::write_ctda_conditions_in(*record, 0, record->subrecords.size(), std::span<const fo4::CtdaCondition>{&condition, 1}, std::size_t{2}),
            fo4::CtdaScopeWrite::inserted);
  const std::vector<std::string> expected{"EDID", "FNAM", "CITC", "CTDA", "NVNM"};
  EXPECT_EQ(signatures_of(*record), expected);
}
TEST(CtdaModel, InsertAddsCitcOnlyToOwnedNestedList) {
  auto branch = make_plugin_with_layout({"EDID", "ANAM", "PRCB"}, "PACK");
  auto* branch_record = find_record_mutable(branch, "000800:Cond.esp");
  ASSERT_NE(branch_record, nullptr);
  const auto condition = replacement_condition();
  EXPECT_EQ(fo4::write_ctda_conditions_in(*branch_record, 0, branch_record->subrecords.size(), std::span<const fo4::CtdaCondition>{&condition, 1},
                                          std::size_t{2}), fo4::CtdaScopeWrite::inserted);
  const std::vector<std::string> branch_expected{"EDID", "ANAM", "CITC", "CTDA", "PRCB"};
  EXPECT_EQ(signatures_of(*branch_record), branch_expected);
  auto record_level = make_plugin_with_layout({"EDID", "PSDT", "NAM0"}, "PACK");
  auto* package = find_record_mutable(record_level, "000800:Cond.esp");
  ASSERT_NE(package, nullptr);
  EXPECT_EQ(fo4::write_ctda_conditions_in(*package, 0, package->subrecords.size(), std::span<const fo4::CtdaCondition>{&condition, 1}, std::size_t{2}),
            fo4::CtdaScopeWrite::inserted);
  const std::vector<std::string> package_expected{"EDID", "PSDT", "CTDA", "NAM0"};
  EXPECT_EQ(signatures_of(*package), package_expected);
}
TEST(CtdaModel, RemovingAllConditionsKeepsCitcAtZero) {
  auto plugin = make_plugin_with_layout({"EDID", "CITC", "CTDA", "CTDA", "NAM0"});
  auto* record = find_record_mutable(plugin, "000800:Cond.esp");
  ASSERT_NE(record, nullptr);
  EXPECT_TRUE(fo4::write_ctda_conditions(*record, {}));
  const std::vector<std::string> expected{"EDID", "CITC", "NAM0"};
  EXPECT_EQ(signatures_of(*record), expected);
  std::uint32_t count = 1;
  std::memcpy(&count, record->subrecords[1].data.data(), 4);
  EXPECT_EQ(count, 0u);
}
TEST(CtdaModel, WriteRefusesTwoCitcLists) {
  auto plugin = make_plugin_with_layout({"CITC", "CTDA", "CITC", "CTDA"});
  auto* record = find_record_mutable(plugin, "000800:Cond.esp");
  ASSERT_NE(record, nullptr);
  const auto before = record->subrecords;
  const auto condition = replacement_condition();
  EXPECT_EQ(fo4::write_ctda_conditions_in(*record, 0, record->subrecords.size(), std::span<const fo4::CtdaCondition>{&condition, 1}, std::nullopt),
            fo4::CtdaScopeWrite::multiple_lists);
  ASSERT_EQ(record->subrecords.size(), before.size());
  for (std::size_t i = 0; i < before.size(); ++i) {
    EXPECT_EQ(record->subrecords[i].signature, before[i].signature);
    EXPECT_EQ(record->subrecords[i].data, before[i].data);
  }
}
}  // namespace sec_test_ctda_model

namespace sec_test_root_condition_lists {
using fo4::test::esm::zeros; using fo4::test::esm::u32_bytes;
namespace {
using Body = std::vector<std::pair<std::string, std::vector<std::byte>>>;
std::vector<std::byte> string_bytes(std::string_view text) {
  fo4::test::ByteWriter writer;
  writer.raw(text);
  return writer.bytes;
}
std::vector<std::byte> ctda_bytes(std::uint16_t function) {
  fo4::test::ByteWriter ctda;
  ctda.u32(0);
  ctda.u32(0);
  ctda.u16(function);
  ctda.u16(0);
  ctda.i32(0);
  ctda.i32(0);
  ctda.u32(0);
  ctda.u32(0);
  ctda.i32(-1);
  return ctda.bytes;
}
fo4::CtdaCondition function_condition(std::uint16_t function) {
  fo4::CtdaCondition condition;
  condition.function = function;
  return condition;
}
fo4::Plugin make_plugin(std::string_view signature, const Body& body) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x800, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"CondRecord\0", 12});
  for (const auto& [sig, data] : body) {
    fo4::test::write_subrecord(out, sig, std::span<const std::byte>{data});
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Cond.esp");
}
const fo4::Record* cond_record(const fo4::Plugin& plugin) { return fo4::find_record(plugin, fo4::FormKey::parse("000800:Cond.esp")); }
struct Snapshot {
  std::vector<std::string> signatures;
  std::vector<std::uint32_t> citc;
  std::vector<std::uint16_t> functions;
};
Snapshot snapshot(const fo4::Plugin& plugin) {
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  Snapshot out;
  const auto* record = cond_record(reread);
  if (record == nullptr) return out;
  for (const auto& sub : record->subrecords) out.signatures.push_back(sub.signature.to_string());
  for (const auto& sub : record->subrecords) {
    if (sub.signature != fo4::Signature::from_string("CITC")) continue;
    std::uint32_t value = 0;
    std::memcpy(&value, sub.data.data(), sizeof(value));
    out.citc.push_back(value);
  }
  const auto read = fo4::schema::read_root_conditions(*record);
  if (read.ok) { for (const auto& condition : read.conditions) out.functions.push_back(condition.function); }
  return out;
}
fo4::ConditionMutationStatus set_root(fo4::Plugin& plugin, const std::vector<fo4::CtdaCondition>& conditions) {
  return fo4::set_record_conditions(plugin, fo4::FormKey::parse("000800:Cond.esp"), conditions);
}
struct TempRoot {
  std::filesystem::path path;
  ~TempRoot() {
    std::error_code error;
    std::filesystem::remove_all(path, error);
  }
};
}  // namespace
TEST(RootConditionLists, CobjCreatesListBeforeCnamThenReplacesAndClears) {
  auto plugin = make_plugin("COBJ", {{"DESC", zeros(4)}, {"CNAM", zeros(4)}, {"BNAM", zeros(4)}});
  EXPECT_EQ(set_root(plugin, {function_condition(9)}), fo4::ConditionMutationStatus::updated);
  auto after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "DESC", "CTDA", "CNAM", "BNAM"}));
  EXPECT_EQ(after.functions, (std::vector<std::uint16_t>{9}));
  EXPECT_EQ(set_root(plugin, {function_condition(9), function_condition(10)}), fo4::ConditionMutationStatus::updated);
  after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "DESC", "CTDA", "CTDA", "CNAM", "BNAM"}));
  EXPECT_EQ(after.functions, (std::vector<std::uint16_t>{9, 10}));
  EXPECT_EQ(set_root(plugin, std::vector<fo4::CtdaCondition>{}), fo4::ConditionMutationStatus::updated);
  after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "DESC", "CNAM", "BNAM"}));
  EXPECT_TRUE(after.functions.empty());
}
TEST(RootConditionLists, ActiCreatesCitcBeforeNvnmAndDropsItWhenCleared) {
  auto plugin = make_plugin("ACTI", {{"KNAM", u32_bytes(0)}, {"NVNM", zeros(4)}});
  EXPECT_EQ(set_root(plugin, {function_condition(9)}), fo4::ConditionMutationStatus::updated);
  auto after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "KNAM", "CITC", "CTDA", "NVNM"}));
  EXPECT_EQ(after.citc, (std::vector<std::uint32_t>{1}));
  EXPECT_EQ(set_root(plugin, {function_condition(9), function_condition(10)}), fo4::ConditionMutationStatus::updated);
  after = snapshot(plugin);
  EXPECT_EQ(after.citc, (std::vector<std::uint32_t>{2}));
  EXPECT_EQ(after.functions, (std::vector<std::uint16_t>{9, 10}));
  EXPECT_EQ(set_root(plugin, std::vector<fo4::CtdaCondition>{}), fo4::ConditionMutationStatus::updated);
  after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "KNAM", "NVNM"}));
  EXPECT_TRUE(after.citc.empty());
}
TEST(RootConditionLists, FurnCreatesCitcBeforeMnamAndDropsItWhenCleared) {
  auto plugin = make_plugin("FURN", {{"FNAM", zeros(2)}, {"MNAM", u32_bytes(0)}, {"ENAM", zeros(4)}, {"XMRK", string_bytes(std::string_view{"m.nif\0", 6})}});
  EXPECT_EQ(set_root(plugin, {function_condition(9)}), fo4::ConditionMutationStatus::updated);
  auto after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "FNAM", "CITC", "CTDA", "MNAM", "ENAM", "XMRK"}));
  EXPECT_EQ(after.citc, (std::vector<std::uint32_t>{1}));
  EXPECT_EQ(after.functions, (std::vector<std::uint16_t>{9}));
  EXPECT_EQ(set_root(plugin, {function_condition(9), function_condition(10)}), fo4::ConditionMutationStatus::updated);
  after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "FNAM", "CITC", "CTDA", "CTDA", "MNAM", "ENAM", "XMRK"}));
  EXPECT_EQ(after.citc, (std::vector<std::uint32_t>{2}));
  EXPECT_EQ(after.functions, (std::vector<std::uint16_t>{9, 10}));
  EXPECT_EQ(set_root(plugin, std::vector<fo4::CtdaCondition>{}), fo4::ConditionMutationStatus::updated);
  after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "FNAM", "MNAM", "ENAM", "XMRK"}));
  EXPECT_TRUE(after.citc.empty());
  EXPECT_TRUE(after.functions.empty());
}
TEST(RootConditionLists, CamsListLandsBeforeDataWithoutCitc) {
  auto plugin = make_plugin("CAMS", {{"DATA", zeros(4)}, {"MNAM", zeros(4)}});
  EXPECT_EQ(set_root(plugin, {function_condition(9)}), fo4::ConditionMutationStatus::updated);
  auto after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "CTDA", "DATA", "MNAM"}));
  EXPECT_TRUE(after.citc.empty());
  EXPECT_EQ(set_root(plugin, std::vector<fo4::CtdaCondition>{}), fo4::ConditionMutationStatus::updated);
  after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "DATA", "MNAM"}));
}
TEST(RootConditionLists, LscrListLandsBeforeNnam) {
  auto plugin = make_plugin("LSCR", {{"DESC", zeros(4)}, {"NNAM", zeros(4)}});
  EXPECT_EQ(set_root(plugin, {function_condition(9)}), fo4::ConditionMutationStatus::updated);
  const auto after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "DESC", "CTDA", "NNAM"}));
  EXPECT_EQ(after.functions, (std::vector<std::uint16_t>{9}));
}
TEST(RootConditionLists, SmqnCountsIntoRequiredCitcAndKeepsItAtZero) {
  auto plugin = make_plugin("SMQN", {{"PNAM", u32_bytes(0)}, {"SNAM", u32_bytes(0)}, {"CITC", u32_bytes(0)}, {"DNAM", zeros(4)}, {"XNAM", zeros(4)}});
  EXPECT_EQ(set_root(plugin, {function_condition(9), function_condition(10)}), fo4::ConditionMutationStatus::updated);
  auto after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "PNAM", "SNAM", "CITC", "CTDA", "CTDA", "DNAM", "XNAM"}));
  EXPECT_EQ(after.citc, (std::vector<std::uint32_t>{2}));
  EXPECT_EQ(set_root(plugin, std::vector<fo4::CtdaCondition>{}), fo4::ConditionMutationStatus::updated);
  after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "PNAM", "SNAM", "CITC", "DNAM", "XNAM"}));
  EXPECT_EQ(after.citc, (std::vector<std::uint32_t>{0}));
}
TEST(RootConditionLists, MgefListAppendsAtEndWhenNothingFollows) {
  auto plugin = make_plugin("MGEF", {{"DATA", zeros(4)}, {"DNAM", zeros(4)}});
  EXPECT_EQ(set_root(plugin, {function_condition(9)}), fo4::ConditionMutationStatus::updated);
  const auto after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "DATA", "DNAM", "CTDA"}));
  EXPECT_EQ(after.functions, (std::vector<std::uint16_t>{9}));
}
TEST(RootConditionLists, FactListAppendsAtEndAndDropsItsCitcWhenCleared) {
  auto plugin = make_plugin("FACT", {{"PLVD", zeros(4)}, {"CITC", u32_bytes(0)}});
  EXPECT_EQ(set_root(plugin, {function_condition(9)}), fo4::ConditionMutationStatus::updated);
  auto after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "PLVD", "CITC", "CTDA"}));
  EXPECT_EQ(after.citc, (std::vector<std::uint32_t>{1}));
  EXPECT_EQ(after.functions, (std::vector<std::uint16_t>{9}));
  EXPECT_EQ(set_root(plugin, std::vector<fo4::CtdaCondition>{}), fo4::ConditionMutationStatus::updated);
  after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "PLVD"}));
  EXPECT_TRUE(after.citc.empty());
}
TEST(RootConditionLists, IdleListLandsAfterEdidBeforeDnamWithoutCitc) {
  auto plugin = make_plugin("IDLE", {{"DNAM", zeros(4)}, {"ENAM", zeros(4)}});
  EXPECT_EQ(set_root(plugin, {function_condition(9)}), fo4::ConditionMutationStatus::updated);
  const auto after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "CTDA", "DNAM", "ENAM"}));
  EXPECT_TRUE(after.citc.empty());
  EXPECT_EQ(after.functions, (std::vector<std::uint16_t>{9}));
}
TEST(RootConditionLists, MustListLandsBeforeSnamAndCountsIntoItsCitc) {
  auto plugin = make_plugin("MUST", {{"FNAM", zeros(4)}, {"CITC", u32_bytes(0)}, {"SNAM", u32_bytes(0)}});
  EXPECT_EQ(set_root(plugin, {function_condition(9)}), fo4::ConditionMutationStatus::updated);
  auto after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "FNAM", "CITC", "CTDA", "SNAM"}));
  EXPECT_EQ(after.citc, (std::vector<std::uint32_t>{1}));
  EXPECT_EQ(after.functions, (std::vector<std::uint16_t>{9}));
  EXPECT_EQ(set_root(plugin, std::vector<fo4::CtdaCondition>{}), fo4::ConditionMutationStatus::updated);
  after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "FNAM", "SNAM"}));
  EXPECT_TRUE(after.citc.empty());
}
TEST(RootConditionLists, ScenRootListIgnoresNestedListAndLandsBeforeTnam) {
  auto plugin = make_plugin("SCEN", {{"ANAM", u32_bytes(0)}, {"CTDA", ctda_bytes(1)}, {"PNAM", zeros(4)}, {"INAM", u32_bytes(0)}, {"TNAM", zeros(4)}});
  const auto before = snapshot(plugin);
  EXPECT_TRUE(before.functions.empty());
  EXPECT_EQ(set_root(plugin, {function_condition(9)}), fo4::ConditionMutationStatus::updated);
  auto after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "ANAM", "CTDA", "PNAM", "INAM", "CTDA", "TNAM"}));
  EXPECT_EQ(after.functions, (std::vector<std::uint16_t>{9}));
  EXPECT_EQ(set_root(plugin, std::vector<fo4::CtdaCondition>{}), fo4::ConditionMutationStatus::updated);
  after = snapshot(plugin);
  EXPECT_EQ(after.signatures, (std::vector<std::string>{"EDID", "ANAM", "CTDA", "PNAM", "INAM", "TNAM"}));
  EXPECT_TRUE(after.functions.empty());
}
TEST(RootConditionLists, ScenWithoutPnamRefusesRootListAndIsUnchanged) {
  auto plugin = make_plugin("SCEN", {{"ANAM", u32_bytes(0)}, {"CTDA", ctda_bytes(1)}, {"TNAM", zeros(4)}});
  const auto before = fo4::write_plugin(plugin);
  const auto read = fo4::schema::read_root_conditions(*cond_record(plugin));
  EXPECT_FALSE(read.ok);
  EXPECT_EQ(read.error, fo4::schema::ScopedConditionStatus::alias_structure_invalid);
  EXPECT_EQ(set_root(plugin, {function_condition(9)}), fo4::ConditionMutationStatus::alias_structure_invalid);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(RootConditionLists, CApiCreatesCobjListThroughRadicleExport) {
  TempRoot root{std::filesystem::temp_directory_path() / ("radicle_root_lists_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))};
  std::filesystem::create_directories(root.path / "out");
  const auto input = root.path / "Cond.esp";
  auto plugin = make_plugin("COBJ", {{"DESC", zeros(4)}, {"CNAM", zeros(4)}});
  const auto bytes = fo4::write_plugin(plugin);
  {
    std::ofstream stream(input, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  radicle_plugin* handle = nullptr;
  const auto input_text = input.string();
  ASSERT_EQ(radicle_plugin_read_file(input_text.c_str(), &handle), RADICLE_STATUS_OK);
  std::unique_ptr<radicle_plugin, decltype(&radicle_plugin_destroy)> owned(handle, radicle_plugin_destroy);
  const auto row = radicle_condition{0x00, 0u, 9, 0, 0, 0, 0, 0, -1, nullptr, nullptr};
  radicle_condition_write_status status{};
  ASSERT_EQ(radicle_plugin_set_conditions(owned.get(), radicle_form_key{"Cond.esp", 0x800}, nullptr, &row, 1, &status), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_CONDITION_UPDATED);
  const auto output = (root.path / "out" / "Cond.esp").string();
  ASSERT_EQ(radicle_plugin_write_file(owned.get(), output.c_str()), RADICLE_STATUS_OK);
  const char* paths[] = {output.c_str()};
  radicle_env* env_raw = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env_raw), RADICLE_STATUS_OK);
  std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)> env(env_raw, radicle_env_destroy);
  const radicle_record* record = nullptr;
  ASSERT_EQ(radicle_env_winner(env.get(), radicle_form_key{"Cond.esp", 0x800}, &record), RADICLE_STATUS_OK);
  const radicle_condition_list* list = nullptr;
  ASSERT_EQ(radicle_record_conditions(env.get(), record, nullptr, &list), RADICLE_STATUS_OK);
  std::unique_ptr<const radicle_condition_list, decltype(&radicle_condition_list_free)> owned_list( list, radicle_condition_list_free);
  ASSERT_EQ(owned_list->count, 1u);
  EXPECT_EQ(owned_list->rows[0].function, 9);
}
}  // namespace sec_test_root_condition_lists

namespace sec_test_ctda_strings {
namespace {
std::vector<std::byte> bytes_from_string(std::string_view text) {
  std::vector<std::byte> bytes;
  bytes.reserve(text.size());
  for (const char ch : text) {
    bytes.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  }
  return bytes;
}
std::vector<std::byte> make_ctda(std::uint16_t function, std::uint32_t param1) {
  fo4::test::ByteWriter ctda;
  ctda.u8(0);
  ctda.u8(0);
  ctda.u8(0);
  ctda.u8(0);
  ctda.u32(0);
  ctda.u16(function);
  ctda.u16(0);
  ctda.u32(param1);
  ctda.u32(0);
  ctda.u32(0);
  ctda.u32(0);
  ctda.u32(static_cast<std::uint32_t>(-1));
  return ctda.bytes;
}
const fo4::Subrecord* find_sub(const fo4::Record& record, std::string_view signature) {
  for (const auto& sub : record.subrecords) { if (sub.signature.to_string() == signature) return &sub; }
  return nullptr;
}
std::vector<std::byte> make_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"DropMe.esm\0", 11});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"KeepMe.esm\0", 11});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "COBJ", 0);
  const auto record = fo4::test::begin_record(out, "COBJ", 0, 0x03000800);
  constexpr std::uint16_t get_base_value = 277;
  fo4::test::write_subrecord(out, "CTDA", make_ctda(get_base_value, 0x02000812));
  fo4::test::write_subrecord(out, "CIS1", std::string_view{"KeepMe.esm|SomeString\0", 22});
  fo4::test::write_subrecord(out, "CIS2", std::string_view{"02000812 is text\0", 17});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
}
TEST(FormLink, CtdaCisStringsRemainOpaqueAcrossMasterRemap) {
  auto plugin = fo4::read_plugin(make_plugin(), "ConditionStrings.esp");
  plugin = fo4::remap_plugin_masters( std::move(plugin), {fo4::PluginKey::from_filename("Fallout4.esm"), fo4::PluginKey::from_filename("KeepMe.esm")});
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "ConditionStrings.esp");
  const auto* record = fo4::find_record( reread, fo4::FormKey::parse("000800:ConditionStrings.esp"));
  ASSERT_NE(record, nullptr);
  const auto* ctda = find_sub(*record, "CTDA");
  const auto* cis1 = find_sub(*record, "CIS1");
  const auto* cis2 = find_sub(*record, "CIS2");
  ASSERT_NE(ctda, nullptr);
  ASSERT_NE(cis1, nullptr);
  ASSERT_NE(cis2, nullptr);
  std::uint32_t remapped = 0;
  std::memcpy(&remapped, ctda->data.data() + 12, 4);
  EXPECT_EQ(remapped, 0x01000812u);
  EXPECT_EQ(cis1->data, bytes_from_string(std::string_view{"KeepMe.esm|SomeString\0", 22}));
  EXPECT_EQ(cis2->data, bytes_from_string(std::string_view{"02000812 is text\0", 17}));
}
}  // namespace sec_test_ctda_strings
