#include "fo4/checks/check_errors.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr std::uint32_t k_optional = 0x2;
constexpr std::uint32_t k_forced_by_aliases = 0x800;

struct Sub {
  std::string_view signature;
  std::vector<std::byte> data;
};

struct Rec {
  std::string_view signature;
  std::uint32_t flags{0};
  std::uint32_t form_id{0};
  std::vector<Sub> subrecords;
};

Sub u32_sub(std::string_view signature, std::uint32_t value) {
  fo4::test::ByteWriter data;
  data.u32(value);
  return {signature, data.bytes};
}

Sub text_sub(std::string_view signature, std::string_view text) {
  std::vector<std::byte> data;
  for (const char c : text) data.push_back(static_cast<std::byte>(c));
  data.push_back(std::byte{0});
  return {signature, std::move(data)};
}

Sub empty_sub(std::string_view signature) { return {signature, {}}; }

std::vector<Sub> reference_alias(std::uint32_t flags, std::vector<Sub> fill) {
  std::vector<Sub> out{u32_sub("ALST", 0), text_sub("ALID", "Hero"), u32_sub("FNAM", flags)};
  for (auto& sub : fill) out.push_back(std::move(sub));
  out.push_back(empty_sub("ALED"));
  return out;
}

fo4::Plugin plugin_with(const std::vector<Rec>& records) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  for (const auto& rec : records) {
    const auto group = fo4::test::begin_group(out, rec.signature, 0);
    const auto record = fo4::test::begin_record(out, rec.signature, rec.flags, rec.form_id);
    for (const auto& sub : rec.subrecords) fo4::test::write_subrecord(out, sub.signature, sub.data);
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
  }
  return fo4::read_plugin(out.bytes, "Quest.esp");
}

std::vector<fo4::CheckFinding> of_code(const std::vector<Rec>& records, fo4::CheckCode code) {
  const auto plugin = plugin_with(records);
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = fo4::check_load_order(load_order);
  std::vector<fo4::CheckFinding> out;
  std::copy_if(findings.begin(), findings.end(), std::back_inserter(out),
               [&](const fo4::CheckFinding& finding) { return finding.code == code; });
  return out;
}

}  // namespace

TEST(CheckErrorsQuest, NonOptionalUnfilledAliasIsForcedToNone) {
  const auto findings = of_code({{"QUST", 0, 0x000800, reference_alias(0, {})}},
                                fo4::CheckCode::alias_forced_none);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::warning);
  EXPECT_EQ(findings[0].subrecord, fo4::Signature::from_string("ALST"));
  EXPECT_EQ(findings[0].message, "Alias Hero is non-optional and Forced to NONE");
}

TEST(CheckErrorsQuest, OptionalForcedOrFilledAliasesAreClean) {
  EXPECT_TRUE(of_code({{"QUST", 0, 0x000800, reference_alias(k_optional, {})}},
                      fo4::CheckCode::alias_forced_none)
                  .empty());
  EXPECT_TRUE(of_code({{"QUST", 0, 0x000800, reference_alias(k_forced_by_aliases, {})}},
                      fo4::CheckCode::alias_forced_none)
                  .empty());
  EXPECT_TRUE(of_code({{"QUST", 0, 0x000800, reference_alias(0, {u32_sub("ALUA", 0x000801)})}},
                      fo4::CheckCode::alias_forced_none)
                  .empty());
}

TEST(CheckErrorsQuest, LocationAliasNeedsLocationFillData) {
  std::vector<Sub> alias{u32_sub("ALLS", 0), text_sub("ALID", "Place"), u32_sub("FNAM", 0),
                         empty_sub("ALED")};
  EXPECT_EQ(of_code({{"QUST", 0, 0x000800, alias}}, fo4::CheckCode::alias_forced_none).size(), 1u);
  std::vector<Sub> filled{u32_sub("ALLS", 0), text_sub("ALID", "Place"), u32_sub("FNAM", 0),
                          u32_sub("ALFL", 0x000801), empty_sub("ALED")};
  EXPECT_TRUE(of_code({{"QUST", 0, 0x000800, filled}}, fo4::CheckCode::alias_forced_none).empty());
}

TEST(CheckErrorsQuest, AliasWithoutFlagsAndPartialFormsAreSkipped) {
  std::vector<Sub> no_flags{u32_sub("ALST", 0), text_sub("ALID", "Hero"), empty_sub("ALED")};
  EXPECT_TRUE(of_code({{"QUST", 0, 0x000800, no_flags}}, fo4::CheckCode::alias_forced_none).empty());
  EXPECT_TRUE(of_code({{"QUST", 0x4000, 0x000800, reference_alias(0, {})}},
                      fo4::CheckCode::alias_forced_none)
                  .empty());
}

TEST(CheckErrorsQuest, EventQuestMissingFromTheStoryManagerIsReported) {
  const std::vector<Rec> records{
      {"QUST", 0, 0x000800, {u32_sub("ENAM", 0)}},
      {"QUST", 0, 0x000801, {u32_sub("ENAM", 0)}},
      {"SMQN", 0, 0x000802, {u32_sub("QNAM", 1), u32_sub("NNAM", 0x000801)}}};
  const auto findings = of_code(records, fo4::CheckCode::quest_not_in_story_manager);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000800:Quest.esp"));
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::warning);
  EXPECT_EQ(findings[0].subrecord, fo4::Signature::from_string("ENAM"));
}

TEST(CheckErrorsQuest, QuestWithoutAnEventOrWithoutAnyStoryManagerIsClean) {
  EXPECT_TRUE(of_code({{"QUST", 0, 0x000800, {}},
                       {"SMQN", 0, 0x000802, {u32_sub("QNAM", 0)}}},
                      fo4::CheckCode::quest_not_in_story_manager)
                  .empty());
  EXPECT_TRUE(of_code({{"QUST", 0, 0x000800, {u32_sub("ENAM", 0)}}},
                      fo4::CheckCode::quest_not_in_story_manager)
                  .empty());
}
