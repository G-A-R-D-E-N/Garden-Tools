#include "fo4/anim/anim_text_data.hpp"
#include "fo4/c_api_behavior.h"
#include "fo4/c_api_hkx.h"
#include "fo4/c_api_nif.h"
#include "fo4/core/error.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/hkx/packfile.hpp"
#include "fo4/hkx/animation.hpp"
#include "hkx_animation_fixture.hpp"
#include "hknp_test_support.hpp"
#include "hkx_test_fixture.hpp"
#include "plugin_bytes.hpp"
#include "fo4/weapon/weapon_clips.hpp"
#include "esm_env_weather_water_fixture.hpp"
#include "temp_data_dir.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace test_anim_text_data_suite {

using fo4::anim::AnimEventInfo;
using fo4::anim::AnimEventRecord;
using fo4::anim::AnimFileDirList;
using fo4::anim::AnimFileList;
using fo4::anim::AnimIdleData;
using fo4::anim::parse_anim_event_info;
using fo4::anim::parse_anim_file_dirlist;
using fo4::anim::parse_anim_file_list;
using fo4::anim::parse_anim_idle_data;
using fo4::anim::write_anim_event_info;
using fo4::anim::write_anim_file_dirlist;
using fo4::anim::write_anim_file_list;
using fo4::anim::write_anim_idle_data;

namespace {

std::string numeric_list() {
  return "3\n1\n10067747564108604006\n2\n"
         "Actors\\Character\\Behaviors\\WeaponBehavior.hkx\n"
         "Actors\\Character\\Animations\\Weapon\\GripHeavy\\WPNChargeUp.hkx\n";
}

std::string named_list() {
  return "3\r\n0\r\nAnglerProject\r\n2\r\n"
         "Behaviors\\AnglerRootBehavior.hkx\r\n"
         "Animations\\Angler_GetUpFaceDown.hkx\r\n"
         "0\r\n";
}

}  // namespace

// Detects: a parser that must read a shipped numeric list, which is a four-line envelope plus one line per asset, but drops the count or the trailing newline on the way back out.
TEST(AnimTextData, RoundTripsAMeasuredNumericList) {
  const auto list = parse_anim_file_list(numeric_list());
  EXPECT_EQ(list.flavour, 1U);
  EXPECT_EQ(list.name, "10067747564108604006");
  ASSERT_EQ(list.files.size(), 2U);
  EXPECT_EQ(list.files[1], "Actors\\Character\\Animations\\Weapon\\GripHeavy\\WPNChargeUp.hkx");
  EXPECT_FALSE(list.crlf);
  EXPECT_EQ(write_anim_file_list(list), numeric_list());
}

// Detects: a parser that must recognise the second flavour, whose name is readable, whose lines are CRLF and whose list is followed by the measured zero line.
TEST(AnimTextData, RoundTripsAMeasuredNamedList) {
  const auto list = parse_anim_file_list(named_list());
  EXPECT_EQ(list.flavour, 0U);
  EXPECT_EQ(list.name, "AnglerProject");
  ASSERT_EQ(list.files.size(), 2U);
  EXPECT_TRUE(list.crlf);
  EXPECT_EQ(write_anim_file_list(list), named_list());
}

// Detects: a list with no entries, which 39 shipped files are, refused because the reader must accept a zero count without a body.
TEST(AnimTextData, RoundTripsAnEmptyNumericList) {
  const std::string text = "3\n1\n10008498266921984614\n0\n";
  const auto list = parse_anim_file_list(text);
  EXPECT_TRUE(list.files.empty());
  EXPECT_EQ(write_anim_file_list(list), text);
}

// Detects: a reader that must trust the count line, so a list whose body holds fewer lines than the count claims is refused instead of silently shortened.
TEST(AnimTextData, RefusesAListWhoseCountDisagreesWithItsLines) {
  const std::string text = "3\n1\n10067747564108604006\n3\nActors\\Character\\Behaviors\\WeaponBehavior.hkx\n";
  EXPECT_THROW(parse_anim_file_list(text), fo4::parse_error);
}

// Detects: a named list that must carry the measured trailing zero line, refused when that line is missing or not zero.
TEST(AnimTextData, RefusesANamedListWithoutItsZeroLine) {
  std::string missing = named_list();
  missing.resize(missing.size() - 3);
  EXPECT_THROW(parse_anim_file_list(missing), fo4::parse_error);
  std::string nonzero = named_list();
  nonzero.replace(nonzero.size() - 3, 1, "1");
  EXPECT_THROW(parse_anim_file_list(nonzero), fo4::parse_error);
}

// Detects: a flavour 1 list whose name must be a decimal id, refused when the top line says digits but the third line carries a readable name.
TEST(AnimTextData, RefusesAFlavourOneNameThatIsNotADecimalId) {
  const std::string text = "3\n1\nAnglerProject\n0\n";
  EXPECT_THROW(parse_anim_file_list(text), fo4::parse_error);
}

// Detects: a list that names the same file twice, which must be refused because no shipped list does and a rebuilt one would load one clip twice.
TEST(AnimTextData, RefusesARepeatedEntry) {
  const std::string text =
      "3\n1\n10067747564108604006\n2\nActors\\Character\\Behaviors\\WeaponBehavior.hkx\n"
      "Actors\\Character\\Behaviors\\WeaponBehavior.hkx\n";
  EXPECT_THROW(parse_anim_file_list(text), fo4::parse_error);
}

// Detects: a file whose last line is not terminated, or whose lines mix CRLF with LF, refused because the split then reads the next line at the wrong offset.
TEST(AnimTextData, RefusesAMissingOrMixedLineEnding) {
  std::string unterminated = numeric_list();
  unterminated.pop_back();
  EXPECT_THROW(parse_anim_file_list(unterminated), fo4::parse_error);
  const std::string mixed = "3\r\n1\n10067747564108604006\n0\n";
  EXPECT_THROW(parse_anim_file_list(mixed), fo4::parse_error);
}

// Detects: a version line other than the measured 3, which must be refused rather than read as the current layout.
TEST(AnimTextData, RefusesAnUnknownVersionLine) {
  const std::string text = "4\n1\n10067747564108604006\n0\n";
  EXPECT_THROW(parse_anim_file_list(text), fo4::parse_error);
}

// Detects: a writer that must refuse a list a reader could not load back, such as one without a name or with a repeated entry, instead of writing it.
TEST(AnimTextData, RefusesToWriteAListItCouldNotReadBack) {
  AnimFileList nameless;
  nameless.name.clear();
  EXPECT_THROW(write_anim_file_list(nameless), std::invalid_argument);
  AnimFileList repeated;
  repeated.name = "10067747564108604006";
  repeated.files = {"Actors\\Character\\Behaviors\\WeaponBehavior.hkx",
                    "Actors\\Character\\Behaviors\\WeaponBehavior.hkx"};
  EXPECT_THROW(write_anim_file_list(repeated), std::invalid_argument);
}

// Detects: a directory index that must round-trip its CRLF lines and final ending, and must refuse an entry that is not a shipped .txt name.
TEST(AnimTextData, RoundTripsTheMeasuredDirList) {
  const std::string text = "10008498266921984614.txt\r\nYaoGuai.txt\r\n_SharedProject.txt\r\n";
  const auto list = parse_anim_file_dirlist(text);
  ASSERT_EQ(list.names.size(), 3U);
  EXPECT_EQ(write_anim_file_dirlist(list), text);
  EXPECT_THROW(parse_anim_file_dirlist("YaoGuai.hkx\r\n"), fo4::parse_error);
  EXPECT_THROW(parse_anim_file_dirlist("YaoGuai.txt\r\nYaoGuai.txt\r\n"), fo4::parse_error);
  AnimFileDirList empty;
  EXPECT_THROW(write_anim_file_dirlist(empty), std::invalid_argument);
}

// Detects: a reader that must keep the version line and every pose of a shipped idle list, whose poses are extensionless paths.
TEST(AnimTextData, RoundTripsAMeasuredIdleList) {
  const std::string text =
      "Version 1\n"
      "Actors\\DLC03\\Character\\Animations\\Furniture\\KidSittingCatatonic\\PoseA_IdleFlavor1\n";
  const auto data = parse_anim_idle_data(text);
  ASSERT_EQ(data.poses.size(), 1U);
  EXPECT_EQ(data.poses[0], "Actors\\DLC03\\Character\\Animations\\Furniture\\KidSittingCatatonic\\PoseA_IdleFlavor1");
  EXPECT_FALSE(data.crlf);
  EXPECT_EQ(write_anim_idle_data(data), text);
}

// Detects: an idle list with no poses, which 548 shipped files are, which must round-trip as the version line alone rather than as an empty file.
TEST(AnimTextData, RoundTripsAnEmptyIdleList) {
  const std::string text = "Version 1\n";
  const auto data = parse_anim_idle_data(text);
  EXPECT_TRUE(data.poses.empty());
  EXPECT_EQ(write_anim_idle_data(data), text);
}

// Detects: an idle list that must be refused when its version line is unknown, a pose repeats or the last line is unterminated, and a writer that must refuse what a reader could not load back.
TEST(AnimTextData, RefusesAnIdleListItCouldNotLoadBack) {
  EXPECT_THROW(parse_anim_idle_data("Version 2\n"), fo4::parse_error);
  EXPECT_THROW(parse_anim_idle_data("Version 1\nA\\b\nA\\b\n"), fo4::parse_error);
  EXPECT_THROW(parse_anim_idle_data("Version 1\nA\\b"), fo4::parse_error);
  AnimIdleData repeated;
  repeated.poses = {"A\\b", "A\\b"};
  EXPECT_THROW(write_anim_idle_data(repeated), std::invalid_argument);
  AnimIdleData empty_pose;
  empty_pose.poses = {""};
  EXPECT_THROW(write_anim_idle_data(empty_pose), std::invalid_argument);
}

// Detects: a reader that must keep an event record's event name, flag and every clip, which the shipped files write as three lines plus one line per clip.
TEST(AnimTextData, RoundTripsAMeasuredEventInfo) {
  const std::string text =
      "V2\n"
      "Actors\\DLC03\\Hermit\\Behaviors\\HermitCoreBehavior.hkx\n"
      "\n"
      "2\n"
      "DynamicAnim\n0\n1\nDynamicAnimA\n"
      "meleeStart_1\n0\n2\nAttack1\nAttack2\n";
  const auto info = parse_anim_event_info(text);
  ASSERT_EQ(info.records.size(), 2U);
  EXPECT_TRUE(info.parent_behavior.empty());
  EXPECT_EQ(info.records[0].event, "DynamicAnim");
  EXPECT_EQ(info.records[0].flag, 0U);
  ASSERT_EQ(info.records[0].clips.size(), 1U);
  EXPECT_EQ(info.records[1].clips[1], "Attack2");
  EXPECT_EQ(write_anim_event_info(info), text);
}

// Detects: the second header variant, which must keep the parent behavior path on line three rather than the blank line the other 84 shipped files carry.
TEST(AnimTextData, RoundTripsAnEventInfoWithAParentBehavior) {
  const std::string text =
      "V2\n"
      "Actors\\DLC01\\HandyCreateABot\\Behaviors\\HandyLocomotionInjuredWrappingBehavior.hkx\n"
      "Actors\\DLC01\\HandyCreateABot\\Behaviors\\HandyBehavior.hkx\n"
      "1\n"
      "meleeStart_1\n0\n1\nAttack_1\n";
  const auto info = parse_anim_event_info(text);
  EXPECT_EQ(info.parent_behavior, "Actors\\DLC01\\HandyCreateABot\\Behaviors\\HandyBehavior.hkx");
  ASSERT_EQ(info.records.size(), 1U);
  EXPECT_EQ(write_anim_event_info(info), text);
}

// Detects: an event info that must be refused when its declared record count disagrees, a clip count runs past the body, or a flag is not 0 or 1.
TEST(AnimTextData, RefusesAnEventInfoItCouldNotLoadBack) {
  const std::string wrong_count =
      "V2\nA\\b.hkx\n\n2\nDynamicAnim\n0\n1\nDynamicAnimA\n";
  EXPECT_THROW(parse_anim_event_info(wrong_count), fo4::parse_error);
  const std::string past_body =
      "V2\nA\\b.hkx\n\n1\nDynamicAnim\n0\n3\nDynamicAnimA\n";
  EXPECT_THROW(parse_anim_event_info(past_body), fo4::parse_error);
  const std::string bad_flag =
      "V2\nA\\b.hkx\n\n1\nDynamicAnim\n2\n1\nDynamicAnimA\n";
  EXPECT_THROW(parse_anim_event_info(bad_flag), fo4::parse_error);
  AnimEventInfo no_behavior;
  no_behavior.behavior.clear();
  EXPECT_THROW(write_anim_event_info(no_behavior), std::invalid_argument);
  AnimEventInfo no_clips;
  no_clips.behavior = "A\\b.hkx";
  no_clips.records = {{"DynamicAnim", 0, {}}};
  EXPECT_THROW(write_anim_event_info(no_clips), std::invalid_argument);
  AnimEventInfo bad_flag_write;
  bad_flag_write.behavior = "A\\b.hkx";
  bad_flag_write.records = {{"DynamicAnim", 2, {"DynamicAnimA"}}};
  EXPECT_THROW(write_anim_event_info(bad_flag_write), std::invalid_argument);
}

// Detects: a dirlist longer than a list can hold, which must be refused before its lines are kept in memory.
TEST(AnimTextData, CapsTheDirListAtTheListLimit) {
  std::string at_limit;
  for (int i = 0; i < 100000; ++i) at_limit += "n" + std::to_string(i) + ".txt\n";
  EXPECT_EQ(parse_anim_file_dirlist(at_limit).names.size(), 100000U);
  EXPECT_THROW(parse_anim_file_dirlist(at_limit + "over.txt\n"), fo4::parse_error);
}

// Detects: an idle list longer than a list can hold, which must be refused before its poses are kept in memory.
TEST(AnimTextData, CapsTheIdleListAtTheListLimit) {
  std::string at_limit = "Version 1\n";
  for (int i = 0; i < 100000; ++i) at_limit += "pose" + std::to_string(i) + "\n";
  EXPECT_EQ(parse_anim_idle_data(at_limit).poses.size(), 100000U);
  EXPECT_THROW(parse_anim_idle_data(at_limit + "over\n"), fo4::parse_error);
}

// Detects: a named list whose count includes a blank entry, which the shipped ThrowingBottle01 list carries and must round-trip.
TEST(AnimTextData, RoundTripsANamedListWithABlankEntry) {
  const std::string text =
      "3\r\n0\r\nThrowingBottle01\r\n3\r\nBehaviors\\Behavior.hkx\r\nCharacters\\Character.hkx\r\n\r\n0\r\n";
  const auto list = parse_anim_file_list(text);
  ASSERT_EQ(list.files.size(), 3U);
  EXPECT_EQ(list.files[2], "");
  EXPECT_EQ(write_anim_file_list(list), text);
}

}  // namespace test_anim_text_data_suite

namespace test_race_subgraph_suite {

namespace {

using Sub = std::pair<std::string, std::vector<std::byte>>;
struct Rec { std::string signature; std::uint32_t id; std::vector<Sub> subs; };

std::vector<std::byte> words(std::initializer_list<std::uint32_t> values) {
  fo4::test::ByteWriter b;
  for (const auto value : values) b.u32(value);
  return b.bytes;
}
std::vector<std::byte> text(const char* value) {
  fo4::test::ByteWriter b;
  b.raw(value);
  b.u8(0);
  return b.bytes;
}
std::vector<std::byte> bare(const char* value) {
  fo4::test::ByteWriter b;
  b.raw(value);
  return b.bytes;
}
std::vector<std::byte> flags(std::uint16_t role, std::uint16_t perspective) {
  fo4::test::ByteWriter b;
  b.u16(role);
  b.u16(perspective);
  return b.bytes;
}

class RaceSubgraphRead : public testing::Test {
protected:
  void SetUp() override {
    root = std::filesystem::temp_directory_path() /
        ("radicle_race_subgraph_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    path = root / "Furn.esm";
  }
  void TearDown() override { std::error_code error; std::filesystem::remove_all(root, error); }
  void write(const std::vector<Rec>& records) {
    fo4::test::ByteWriter out;
    const auto h = fo4::test::begin_record(out, "TES4", 1, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1);
    hedr.u32(static_cast<std::uint32_t>(records.size()));
    hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, h);
    for (const auto& rec : records) {
      const auto group = fo4::test::begin_group(out, rec.signature, 0);
      const auto at = fo4::test::begin_record(out, rec.signature, 0, rec.id, 131);
      for (const auto& [tag, bytes] : rec.subs) fo4::test::write_subrecord(out, tag, bytes);
      fo4::test::end_record(out, at);
      fo4::test::end_group(out, group);
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
  }
  fo4::env::Environment load() {
    const std::filesystem::path paths[] = {path};
    return fo4::env::Environment::load(paths);
  }
  const fo4::env::RecordRef& record(const fo4::env::Environment& env, std::uint32_t id) {
    return *env.winner(fo4::FormKey{fo4::PluginKey::from_filename("Furn.esm"), fo4::LocalFormId{id}});
  }
  std::filesystem::path root, path;
};

TEST_F(RaceSubgraphRead, BlocksCloseAtSrafAndKeepKeywordsGraphPrefixesAndFurnitureRole) {
  write({{"RACE", 0x800,
          {{"SAKD", words({0x810})}, {"SAKD", words({0x811})}, {"STKD", words({0x812})},
           {"SGNM", text("Actors/Character/Behaviors/FurnitureBehavior.hkx")},
           {"SAPT", text("Actors/Character/Animations/Furniture/Chair/Neutral")},
           {"SAPT", text("Actors/Character/Animations/Furniture/Chair")}, {"SRAF", flags(2, 0)},
           {"SAPT", text("Actors/Character/Animations")}, {"SRAF", flags(0, 1)}}}});
  const auto env = load();
  const auto rows = fo4::env::decode_race_subgraphs(env, record(env, 0x800));
  ASSERT_EQ(rows.size(), 2u);
  EXPECT_EQ(rows[0].role, fo4::env::k_subgraph_role_furniture);
  EXPECT_EQ(rows[0].perspective, 0u);
  ASSERT_EQ(rows[0].actor_keywords.size(), 2u);
  EXPECT_EQ(rows[0].actor_keywords[1].local().value(), 0x811u);
  ASSERT_EQ(rows[0].target_keywords.size(), 1u);
  EXPECT_EQ(rows[0].target_keywords[0].local().value(), 0x812u);
  ASSERT_TRUE(rows[0].behavior_graph.has_value());
  EXPECT_EQ(*rows[0].behavior_graph, "Actors/Character/Behaviors/FurnitureBehavior.hkx");
  ASSERT_EQ(rows[0].path_prefixes.size(), 2u);
  EXPECT_EQ(rows[0].path_prefixes[0], "Actors/Character/Animations/Furniture/Chair/Neutral");
  EXPECT_EQ(rows[1].role, 0u);
  EXPECT_EQ(rows[1].perspective, 1u);
  EXPECT_FALSE(rows[1].behavior_graph.has_value());
  EXPECT_TRUE(rows[1].actor_keywords.empty());
  EXPECT_TRUE(rows[1].target_keywords.empty());
}

TEST_F(RaceSubgraphRead, MalformedBlocksFailClosed) {
  write({{"RACE", 0x800, {{"SGNM", text("a.hkx")}}}, {"RACE", 0x801, {{"STKD", words({1, 2})}, {"SRAF", flags(2, 0)}}},
         {"RACE", 0x802, {{"SGNM", text("a.hkx")}, {"SGNM", text("b.hkx")}, {"SRAF", flags(2, 0)}}},
         {"RACE", 0x803, {{"SRAF", std::vector<std::byte>(2)}}}, {"RACE", 0x804, {}},
         {"RACE", 0x805, {{"SGNM", bare("a.hkx")}, {"SRAF", flags(2, 0)}}}, {"RACE", 0x806, {{"SAKD", std::vector<std::byte>(8)}, {"SRAF", flags(2, 0)}}},
         {"RACE", 0x807, {{"SAKD", words({1})}}}, {"RACE", 0x808, {{"SAPT", bare("a/b")}, {"SRAF", flags(2, 0)}}}});
  const auto env = load();
  EXPECT_THROW(fo4::env::decode_race_subgraphs(env, record(env, 0x800)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_race_subgraphs(env, record(env, 0x801)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_race_subgraphs(env, record(env, 0x802)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_race_subgraphs(env, record(env, 0x803)), fo4::env::WorldDecodeError);
  EXPECT_TRUE(fo4::env::decode_race_subgraphs(env, record(env, 0x804)).empty());
  EXPECT_THROW(fo4::env::decode_race_subgraphs(env, record(env, 0x805)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_race_subgraphs(env, record(env, 0x806)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_race_subgraphs(env, record(env, 0x807)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_race_subgraphs(env, record(env, 0x808)), fo4::env::WorldDecodeError);
}

TEST_F(RaceSubgraphRead, FurnitureKeywordsKeepStoredOrderAndAgreeWithKsiz) {
  write({{"FURN", 0x800, {{"KSIZ", words({2})}, {"KWDA", words({0x820, 0x821})}}}, {"FURN", 0x801, {}},
         {"FURN", 0x802, {{"KSIZ", words({3})}, {"KWDA", words({0x820})}}}, {"FURN", 0x803, {{"KSIZ", words({1})}}},
         {"RACE", 0x804, {}}, {"FURN", 0x805, {{"KWDA", bare("abcdef")}}}, {"FURN", 0x806, {{"KSIZ", words({1})}, {"KWDA", words({0x820, 0x821})}}},
         {"FURN", 0x807, {{"KSIZ", words({0})}}}});
  const auto env = load();
  const auto keywords = fo4::env::decode_furniture_keywords(env, record(env, 0x800));
  ASSERT_EQ(keywords.size(), 2u);
  EXPECT_EQ(keywords[0].local().value(), 0x820u);
  EXPECT_EQ(keywords[1].local().value(), 0x821u);
  EXPECT_TRUE(fo4::env::decode_furniture_keywords(env, record(env, 0x801)).empty());
  EXPECT_THROW(fo4::env::decode_furniture_keywords(env, record(env, 0x802)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_furniture_keywords(env, record(env, 0x803)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_furniture_keywords(env, record(env, 0x804)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_furniture_keywords(env, record(env, 0x805)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_furniture_keywords(env, record(env, 0x806)), fo4::env::WorldDecodeError);
  EXPECT_TRUE(fo4::env::decode_furniture_keywords(env, record(env, 0x807)).empty());
}

// Regression: a root graph read picks up a body model MODL, swaps the sexes or runs past the NAM3 section.
TEST_F(RaceSubgraphRead, RootBehaviorGraphsComeFromTheMarkedModelsAfterNam3) {
  write({{"RACE", 0x800,
          {{"NAM1", {}}, {"MNAM", {}}, {"MODL", text("body.nif")}, {"NAM3", {}}, {"MNAM", {}},
           {"MODL", text("male.hkx")}, {"MODT", words({0})}, {"FNAM", {}}, {"MODL", text("female.hkx")},
           {"NAM4", words({0})}, {"MNAM", {}}, {"MODL", text("later.nif")}}},
         {"RACE", 0x801, {{"NAM3", {}}, {"FNAM", {}}, {"MODL", text("female.hkx")}}}, {"RACE", 0x802, {}},
         {"RACE", 0x803, {{"NAM3", {}}, {"MODL", text("unmarked.hkx")}}}});
  const auto env = load();
  const auto both = fo4::env::decode_race_behavior_graphs(env, record(env, 0x800));
  EXPECT_EQ(both.male, "male.hkx");
  EXPECT_EQ(both.female, "female.hkx");
  const auto female_only = fo4::env::decode_race_behavior_graphs(env, record(env, 0x801));
  EXPECT_FALSE(female_only.male.has_value());
  EXPECT_EQ(female_only.female, "female.hkx");
  EXPECT_FALSE(fo4::env::decode_race_behavior_graphs(env, record(env, 0x802)).male.has_value());
  EXPECT_THROW(fo4::env::decode_race_behavior_graphs(env, record(env, 0x803)), fo4::env::WorldDecodeError);

  const auto raw_path = path.string();
  const char* paths[]{raw_path.c_str()};
  radicle_env* raw_env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &raw_env), RADICLE_STATUS_OK);
  const std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)> owned_env(raw_env, radicle_env_destroy);
  const radicle_record* race = nullptr;
  ASSERT_EQ(radicle_env_winner(raw_env, radicle_form_key{"Furn.esm", 0x801}, &race), RADICLE_STATUS_OK);
  radicle_race_behavior_graphs graphs{};
  ASSERT_EQ(radicle_race_behavior_graphs_get(raw_env, race, &graphs), RADICLE_STATUS_OK);
  EXPECT_EQ(graphs.male, nullptr);
  EXPECT_STREQ(graphs.female, "female.hkx");
}

TEST_F(RaceSubgraphRead, CApiReturnsTheSameRowsAndRejectsTheWrongSignature) {
  write({{"RACE", 0x800, {{"STKD", words({0x812})}, {"SGNM", text("graph.hkx")}, {"SAPT", text("a/b")}, {"SRAF", flags(2, 0)},
                         {"SRAF", flags(0, 1)}}},
         {"FURN", 0x801, {{"KSIZ", words({1})}, {"KWDA", words({0x812})}}}});
  const auto raw_path = path.string();
  const char* paths[]{raw_path.c_str()};
  radicle_env* raw_env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &raw_env), RADICLE_STATUS_OK);
  const std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)> env(raw_env, radicle_env_destroy);
  const radicle_record* race = nullptr;
  const radicle_record* furn = nullptr;
  ASSERT_EQ(radicle_env_winner(raw_env, radicle_form_key{"Furn.esm", 0x800}, &race), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_env_winner(raw_env, radicle_form_key{"Furn.esm", 0x801}, &furn), RADICLE_STATUS_OK);
  const radicle_race_subgraphs* rows = nullptr;
  ASSERT_EQ(radicle_race_subgraphs_decode(raw_env, race, &rows), RADICLE_STATUS_OK);
  const std::unique_ptr<const radicle_race_subgraphs, decltype(&radicle_race_subgraphs_free)> owned_rows(rows, radicle_race_subgraphs_free);
  ASSERT_EQ(rows->count, 2u);
  EXPECT_EQ(rows->rows[1].behavior_graph, nullptr);
  EXPECT_EQ(rows->rows[0].role, 2u);
  EXPECT_STREQ(rows->rows[0].behavior_graph, "graph.hkx");
  ASSERT_EQ(rows->rows[0].path_prefix_count, 1u);
  EXPECT_STREQ(rows->rows[0].path_prefixes[0], "a/b");
  ASSERT_EQ(rows->rows[0].target_keyword_count, 1u);
  EXPECT_EQ(rows->rows[0].target_keywords[0].local_id, 0x812u);
  EXPECT_EQ(rows->rows[0].actor_keyword_count, 0u);
  const radicle_furniture_keywords* keywords = nullptr;
  ASSERT_EQ(radicle_furniture_keywords_decode(raw_env, furn, &keywords), RADICLE_STATUS_OK);
  const std::unique_ptr<const radicle_furniture_keywords, decltype(&radicle_furniture_keywords_free)> owned_keywords(keywords, radicle_furniture_keywords_free);
  ASSERT_EQ(keywords->count, 1u);
  EXPECT_EQ(keywords->keywords[0].local_id, rows->rows[0].target_keywords[0].local_id);
  const radicle_race_subgraphs* wrong = nullptr;
  EXPECT_NE(radicle_race_subgraphs_decode(raw_env, furn, &wrong), RADICLE_STATUS_OK);
  EXPECT_EQ(wrong, nullptr);
  const radicle_furniture_keywords* wrong_keywords = nullptr;
  EXPECT_NE(radicle_furniture_keywords_decode(raw_env, race, &wrong_keywords), RADICLE_STATUS_OK);
  EXPECT_EQ(wrong_keywords, nullptr);
}

}  // namespace

}  // namespace test_race_subgraph_suite

namespace test_hkx_behavior_graph_notify_suite {

using namespace fo4::test::hkx;

// Regression: a state's enter and exit notify events carry sound names as string payloads, so the payload text must survive the read.
TEST(HkxBehaviorGraphModel, ReadsStateNotifyEventsWithTheirStringPayloads) {
  BehaviorFixtureOptions options;
  options.notify_events = true;
  const HkxGraphModel model = decode_ok(options);
  ASSERT_EQ(model.notifies.size(), 3U);
  EXPECT_EQ(model.notifies[0].state, 0U);
  EXPECT_FALSE(model.notifies[0].exit);
  EXPECT_EQ(model.notifies[0].event_id, 2);
  EXPECT_EQ(model.notifies[0].payload, "LoopSound");
  EXPECT_EQ(model.notifies[1].state, 0U);
  EXPECT_EQ(model.notifies[1].event_id, 1);
  EXPECT_TRUE(model.notifies[1].payload.empty());
  EXPECT_EQ(model.notifies[2].state, 1U);
  EXPECT_TRUE(model.notifies[2].exit);
  EXPECT_EQ(model.notifies[2].event_id, 0);
  EXPECT_TRUE(model.notifies[2].payload.empty());
  EXPECT_TRUE(model.pointer_faults.empty());
  EXPECT_TRUE(decode_ok().notifies.empty());
}

// Regression: a notify list pointer that lands on another class must be reported, not silently drop the state's sounds.
TEST(HkxBehaviorGraphModel, WrongClassNotifyListIsAPointerFault) {
  BehaviorFixtureOptions options;
  options.wrong_class_notify = true;
  const HkxGraphModel model = decode_ok(options);
  EXPECT_TRUE(model.notifies.empty());
  ASSERT_EQ(model.pointer_faults.size(), 1U);
  EXPECT_TRUE(model.pointer_faults[0].wrong_class);
}

}  // namespace test_hkx_behavior_graph_notify_suite

namespace test_hkx_summary_suite {

using namespace fo4::test::hkx;

namespace {

using fo4::hkx::HkxAnimationKind;
using fo4::hkx::HkxStatus;
using fo4::hkx::HkxSummary;
using fo4::hkx::HkxSummaryClip;
using fo4::hkx::read_packfile;
using fo4::hkx::read_summary;
using fo4::hkx::render_summary;

HkxSummary sample_summary() {
  HkxSummary summary;
  summary.object_count = 7;
  summary.has_skeleton = true;
  summary.skeleton_name = "HumanSkeleton";
  summary.bone_names = {"Root", "Spine"};
  summary.parent_indices = {-1, 0};
  HkxSummaryClip clip;
  clip.kind = HkxAnimationKind::Spline;
  clip.class_name = "hkaSplineCompressedAnimation";
  clip.duration = 1.25f;
  clip.frame_count = 30;
  clip.track_count = 2;
  clip.annotation_count = 1;
  summary.clips.push_back(clip);
  summary.binding_skeletons = {"HumanSkeleton"};
  return summary;
}

}  // namespace

// Constraint: the renderer is the editor's only view, so every section must stay one entry per line.
TEST(HkxSummary, RendersEverySectionOnePerLine) {
  EXPECT_EQ(render_summary(sample_summary()),
            "objects 7\n"
            "skeleton HumanSkeleton bones 2\n"
            "bone 0 Root parent -1\n"
            "bone 1 Spine parent 0\n"
            "clips 1\n"
            "clip hkaSplineCompressedAnimation kind spline duration 1.2500 frames 30 tracks 2 annotations 1\n"
            "undecoded 0\n"
            "bindings 1\n"
            "binding HumanSkeleton\n");
}

// Constraint: a stored name is a raw cstring, so a newline in it must not add a line to the summary.
TEST(HkxSummary, EscapesControlBytesSoANameCannotForgeALine) {
  auto summary = sample_summary();
  summary.bone_names[1] = "Spine\nbone 9 Fake parent -1";
  const auto text = render_summary(summary);
  EXPECT_EQ(text.find("\nbone 9 Fake"), std::string::npos);
  EXPECT_NE(text.find("bone 1 Spine?bone 9 Fake parent -1 parent 0"), std::string::npos);
  EXPECT_EQ(std::count(text.begin(), text.end(), '\n'), 9);
}

// Constraint: an empty stored name renders a placeholder, so the line shapes never depend on the name.
TEST(HkxSummary, RendersAPlaceholderForEmptyNames) {
  HkxSummary summary;
  summary.has_skeleton = true;
  HkxSummaryClip clip;
  clip.kind = HkxAnimationKind::Interleaved;
  summary.clips.push_back(clip);
  summary.binding_skeletons = {""};
  EXPECT_EQ(render_summary(summary),
            "objects 0\n"
            "skeleton (unnamed) bones 0\n"
            "clips 1\n"
            "clip (unnamed) kind interleaved duration 0.0000 frames 0 tracks 0 annotations 0\n"
            "undecoded 0\n"
            "bindings 1\n"
            "binding (unnamed)\n");
}

// Constraint: an empty packfile must summarise to empty sections instead of inventing a skeleton or a clip.
TEST(HkxSummary, AnEmptyPackfileSummarisesToNothing) {
  const fo4::hkx::HkxPackfile packfile;
  const auto summary = read_summary(packfile);
  EXPECT_FALSE(summary.has_skeleton);
  EXPECT_TRUE(summary.bone_names.empty());
  EXPECT_TRUE(summary.clips.empty());
  EXPECT_TRUE(summary.undecoded.empty());
  EXPECT_TRUE(summary.binding_skeletons.empty());
  EXPECT_EQ(summary.object_count, 0U);
}

// Constraint: the one kind spelling must cover every enumerator, so a lossless clip cannot report as a view.
TEST(HkxSummary, NamesEveryAnimationKind) {
  EXPECT_STREQ(fo4::hkx::hkx_animation_kind_name(HkxAnimationKind::Interleaved), "interleaved");
  EXPECT_STREQ(fo4::hkx::hkx_animation_kind_name(HkxAnimationKind::Spline), "spline");
  EXPECT_STREQ(fo4::hkx::hkx_animation_kind_name(HkxAnimationKind::Lossless), "lossless");
  EXPECT_STREQ(fo4::hkx::hkx_animation_kind_name(HkxAnimationKind::Predictive), "predictive");
  EXPECT_STREQ(fo4::hkx::hkx_animation_kind_name(HkxAnimationKind::Quantized), "quantized");
  EXPECT_STREQ(fo4::hkx::hkx_animation_kind_name(HkxAnimationKind::View), "view");
}

// Constraint: two animation objects make read_animation report UnsupportedLayout, so the summary must name them.
TEST(HkxSummary, ReportsTwoAnimationObjectsAsUndecodedInsteadOfNoClips) {
  std::vector<std::byte> names;
  const auto name_at = add_class_name(names, signature_of("hkaInterleavedUncompressedAnimation"),
                                      "hkaInterleavedUncompressedAnimation");
  const std::size_t size = fo4::hkx::find_layout("hkaInterleavedUncompressedAnimation")->size;
  const auto second_at = static_cast<std::uint32_t>(size);
  const auto bytes = build_packfile({
      TestSection{"__classnames__", names, {}, {}, {}},
      TestSection{"__types__", {}, {}, {}, {}},
      TestSection{"__data__", filled(2 * size, std::byte{0}), {}, {}, {0, 0, name_at, second_at, 0, name_at}},
  });
  fo4::hkx::HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  const auto summary = read_summary(packfile);
  EXPECT_TRUE(summary.clips.empty());
  ASSERT_EQ(summary.undecoded.size(), 1U);
  EXPECT_EQ(summary.undecoded[0].class_name, "hkaInterleavedUncompressedAnimation");
  EXPECT_EQ(summary.undecoded[0].reason, "more than one animation object: 2");
  EXPECT_NE(render_summary(summary).find("undecoded hkaInterleavedUncompressedAnimation more than one animation object: 2"),
            std::string::npos);
}

// Constraint: a supported clip whose channel runs past its array is BadSection, which the summary must report.
TEST(HkxSummary, ReportsAMalformedClipWithItsStatusInsteadOfNoClips) {
  const std::uint64_t dynamic_offset_two = std::uint64_t{2} | (std::uint64_t{2} << 2);
  const auto bytes = lossless_shape_packfile(3, 1, 3, 1, 0, 0, dynamic_offset_two);
  fo4::hkx::HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  const auto summary = read_summary(packfile);
  EXPECT_TRUE(summary.clips.empty());
  ASSERT_EQ(summary.undecoded.size(), 1U);
  EXPECT_EQ(summary.undecoded[0].class_name, "hkaLosslessCompressedAnimation");
  EXPECT_EQ(summary.undecoded[0].reason, "bad-section");
}

// Constraint: a refused predictive layout must reach the summary with the case it declined, not only as unsupported-layout.
// Constraint: detects a refusal list that names the class but not which unresolved layout to close, so the decode backlog cannot be ordered.
TEST(HkxSummary, NamesTheRefusedCaseOfAPredictiveClip) {
  const char* const predictive = "hkaPredictiveCompressedAnimation";
  std::vector<std::byte> names;
  const auto name_at = add_class_name(names, signature_of(predictive), predictive);
  std::vector<std::byte> data = filled(fo4::hkx::find_layout(predictive)->size, std::byte{0});
  set_int_member(data, predictive, "numFrames", 1);
  set_int_member(data, predictive, "numFloatSlots", 1);
  set_int_member(data, "hkaAnimation", "numberOfFloatTracks", 1);
  const auto bytes = build_packfile({
      TestSection{"__classnames__", names, {}, {}, {}},
      TestSection{"__types__", {}, {}, {}, {}},
      TestSection{"__data__", std::move(data), {}, {}, {0, 0, name_at}},
  });
  fo4::hkx::HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  const auto summary = read_summary(packfile);
  EXPECT_TRUE(summary.clips.empty());
  ASSERT_EQ(summary.undecoded.size(), 1U);
  EXPECT_EQ(summary.undecoded[0].class_name, predictive);
  EXPECT_EQ(summary.undecoded[0].reason, "unsupported-layout");
  EXPECT_EQ(summary.undecoded[0].detail, "float-track and float/bone boundary sampling");
  EXPECT_NE(render_summary(summary).find(
                "undecoded hkaPredictiveCompressedAnimation unsupported-layout float-track and float/bone boundary sampling\n"),
            std::string::npos);
}

// Constraint: a float-only lossless clip must summarise its declared frames and kind, not read as an empty file.
TEST(HkxSummary, SummarisesAFloatOnlyLosslessClipWithItsFrames) {
  const auto bytes = lossless_shape_packfile(4, 0, 0, 0, 2, 8);
  fo4::hkx::HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  const auto summary = read_summary(packfile);
  ASSERT_EQ(summary.clips.size(), 1U);
  EXPECT_EQ(summary.clips[0].kind, HkxAnimationKind::Lossless);
  EXPECT_EQ(summary.clips[0].frame_count, 4U);
  EXPECT_TRUE(summary.undecoded.empty());
  EXPECT_NE(render_summary(summary).find("kind lossless duration 2.0000 frames 4 tracks 0"), std::string::npos);
}

// Constraint: bytes that are not a packfile must fail the header read, which is the guard every caller runs first.
TEST(HkxSummary, GarbageBytesDoNotDecodeAsAPackfile) {
  const std::vector<std::byte> garbage(64, std::byte{0xAB});
  fo4::hkx::HkxPackfile packfile;
  EXPECT_NE(read_packfile(garbage, packfile), HkxStatus::Ok);
}

}  // namespace test_hkx_summary_suite

namespace test_hkx_tagfile_suite {

namespace {

struct Writer {
  std::vector<std::byte> bytes;

  void raw(unsigned value) { bytes.push_back(static_cast<std::byte>(value)); }

  void num(long long value) {
    auto magnitude = static_cast<unsigned long long>(value < 0 ? -value : value);
    unsigned first = static_cast<unsigned>((magnitude & 0x3F) << 1) | (value < 0 ? 1u : 0u);
    magnitude >>= 6;
    raw(first | (magnitude ? 0x80u : 0u));
    while (magnitude) {
      const auto next = static_cast<unsigned>(magnitude & 0x7F);
      magnitude >>= 7;
      raw(next | (magnitude ? 0x80u : 0u));
    }
  }

  void text(std::string_view value) {
    num(static_cast<long long>(value.size()));
    for (const char c : value) raw(static_cast<unsigned char>(c));
  }

  void real(float value) {
    std::byte raw_bytes[sizeof value];
    std::memcpy(raw_bytes, &value, sizeof value);
    bytes.insert(bytes.end(), raw_bytes, raw_bytes + sizeof value);
  }

  void declare(std::string_view name, int members) {
    num(2);
    text(name);
    num(0);
    num(0);
    num(members);
  }

  void member(std::string_view name, int kind) {
    text(name);
    num(kind);
  }
};

std::vector<std::byte> terrain_file(bool with_scale, int version = 5) {
  Writer w;
  for (const unsigned b : {0x1Eu, 0x0Du, 0xB0u, 0xCAu, 0xCEu, 0xFAu, 0x11u, 0xD0u}) w.raw(b);
  w.num(1);
  w.num(version);
  w.text("hk_2014.1.0-r1");
  for (const unsigned b : {0x15u, 0u, 0u, 0u}) w.raw(b);

  w.declare("hknpBSMaterial", 1);
  w.member("uiMaterialCRC", 2);
  w.declare("hknpCompressedHeightFieldShape", 6);
  w.member("intSizeX", 2);
  w.member("intSizeZ", 2);
  w.member("storage", 0x12);
  w.member("shapeTags", 0x12);
  w.member("offset", 3);
  w.member("scale", 3);
  w.declare("hknpBSMaterialProperties", 1);
  w.member("MaterialA", 0x19);
  w.text("hknpBSMaterial");

  w.num(4);
  w.num(2);
  w.raw(with_scale ? 0x3Fu : 0x1Fu);
  w.num(32);
  w.num(32);
  for (const bool tags : {false, true}) {
    w.num(33 * 33);
    w.num(4);
    for (int i = 0; i < 33 * 33; ++i) w.num(tags ? (i == 0 ? 1 : 0xFFFF) : i);
  }
  w.real(100.0f);
  if (with_scale) w.real(0.5f);

  w.num(4);
  w.num(3);
  w.raw(1);
  w.num(2);
  w.raw(1);
  w.num(4);
  w.num(7);
  w.num(-553455049);
  w.num(7);
  return w.bytes;
}

TEST(HkxTerrainCollisionSynthetic, ReadsHeightsAndMaterialsSouthRowFirst) {
  const auto terrain = fo4::hkx::read_terrain_collision(terrain_file(true));
  ASSERT_EQ(terrain.heights.size(), 33u * 33u);
  ASSERT_EQ(terrain.materials.size(), 33u * 33u);
  EXPECT_FLOAT_EQ(terrain.heights[0], 100.0f + 32 * 33 * 0.5f);
  EXPECT_FLOAT_EQ(terrain.heights[32 * 33], 100.0f);
  EXPECT_FLOAT_EQ(terrain.heights[32 * 33 + 1], 100.5f);
  EXPECT_EQ(terrain.materials[32 * 33], static_cast<std::uint32_t>(-553455049));
  EXPECT_EQ(terrain.materials[0], 0u);
}

TEST(HkxTerrainCollisionSynthetic, AbsentScaleIsFlat) {
  const auto terrain = fo4::hkx::read_terrain_collision(terrain_file(false));
  for (const float height : terrain.heights) EXPECT_FLOAT_EQ(height, 100.0f);
}

TEST(HkxTerrainCollisionSynthetic, RefusesTruncatedAndUnknownData) {
  const auto whole = terrain_file(true);
  for (std::size_t size = 0; size < whole.size(); size += 7) {
    EXPECT_THROW(fo4::hkx::read_terrain_collision(std::span(whole).first(size)), fo4::parse_error) << size;
  }
  EXPECT_THROW(fo4::hkx::read_terrain_collision(terrain_file(true, 3)), fo4::parse_error);
  auto longer = whole;
  longer.push_back(std::byte{0});
  EXPECT_THROW(fo4::hkx::read_terrain_collision(longer), fo4::parse_error);
}

TEST(HkxTerrainCollisionSynthetic, CApiCopiesOutAndLeavesNothingOnRefusal) {
  const auto file = terrain_file(true);
  const auto* data = reinterpret_cast<const std::uint8_t*>(file.data());
  float* heights = nullptr;
  std::uint32_t* materials = nullptr;
  std::size_t height_count = 0;
  std::size_t material_count = 0;
  ASSERT_EQ(radicle_hkx_terrain_collision_read(data, file.size(), &heights, &height_count, &materials, &material_count),
            RADICLE_STATUS_OK);
  EXPECT_EQ(height_count, 33u * 33u);
  EXPECT_EQ(material_count, 33u * 33u);
  radicle_free_floats(heights);
  radicle_free_node_refs(materials);

  EXPECT_EQ(radicle_hkx_terrain_collision_read(data, 20, &heights, &height_count, &materials, &material_count),
            RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(heights, nullptr);
  EXPECT_EQ(materials, nullptr);
  EXPECT_EQ(height_count, 0u);
  EXPECT_EQ(material_count, 0u);
  EXPECT_EQ(radicle_hkx_terrain_collision_read(data, file.size(), nullptr, &height_count, &materials, &material_count),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

}  // namespace

}  // namespace test_hkx_tagfile_suite

namespace test_nif_weapon_clips_suite {

namespace {

namespace sky = fo4::test::sky;
using Bytes = std::vector<std::byte>;

void write_file(const std::filesystem::path& file, const Bytes& bytes) {
  std::filesystem::create_directories(file.parent_path());
  std::ofstream out(file, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

TEST(NifWeaponClips, ListsTheClipsOfTheBlocksTheWeaponsKeywordsSelect) {
  const fo4::test::TempDataDir dir;
  const auto block = [](std::uint32_t keyword, const char* folder) {
    return std::vector<sky::Sub>{{"STKD", sky::words({keyword})},
                                 {"SGNM", sky::zstr("Actors\\Character\\Behaviors\\WeaponBehavior.hkx")},
                                 {"SAPT", sky::zstr(folder)},
                                 {"SRAF", sky::words({0})}};
  };
  std::vector<sky::Sub> race{{"EDID", sky::zstr("TestRace")}};
  for (const auto& sub : block(0x900, "Actors\\Character\\Animations\\Weapon\\Rifle")) race.push_back(sub);
  for (const auto& sub : block(0x902, "Actors\\Character\\Animations\\Weapon\\Pistol")) race.push_back(sub);
  write_file(dir.path() / "Fallout4.esm",
             sky::build({{"KYWD", 0x900, {{"EDID", sky::zstr("AnimsRifle")}}, 131},
                         {"WEAP", 0x901, {{"EDID", sky::zstr("TestRifle")}, {"KWDA", sky::words({0x900})}}, 131},
                         {"RACE", 0x800, race, 131}},
                        false));
  const Bytes clip{std::byte{1}, std::byte{2}, std::byte{3}};
  const auto weapons = dir.path() / "meshes" / "actors" / "character" / "animations" / "weapon";
  write_file(weapons / "rifle" / "wpnreload.hkx", clip);
  write_file(weapons / "pistol" / "wpnfire.hkx", clip);
  const fo4::hkx::AnimationSourceRequest sources{.data_dir = dir.path()};

  const auto reply = nlohmann::json::parse(fo4::weapon::weapon_clips_json(sources, "Fallout4.esm", "testrifle"));

  EXPECT_EQ(reply.at("keywords").at(0).get<std::string>(), "AnimsRifle");
  ASSERT_EQ(reply.at("sets").size(), 1U);
  ASSERT_EQ(reply.at("sets").at(0).at("clips").size(), 1U);
  const auto path = reply.at("sets").at(0).at("clips").at(0).at("path").get<std::string>();
  EXPECT_EQ(reply.at("sets").at(0).at("clips").at(0).at("name").get<std::string>(), "wpnreload");
  EXPECT_EQ(fo4::weapon::read_weapon_clip(sources, path), clip);
  EXPECT_THROW(fo4::weapon::weapon_clips_json(sources, "Fallout4.esm", "Nope"), std::invalid_argument);
}

TEST(NifWeaponClips, SuggestsTheSightedIdleOfTheSharedFirstPersonRaceAndABaseForEachClip) {
  const fo4::test::TempDataDir dir;
  const auto race = [](const char* name, const char* folder, std::uint32_t shares) {
    std::vector<sky::Sub> subs{{"EDID", sky::zstr(name)}};
    if (shares != 0) subs.push_back({"SRAC", sky::words({shares})});
    if (folder != nullptr) {
      subs.push_back({"STKD", sky::words({0x900})});
      subs.push_back({"SGNM", sky::zstr("Actors\\Character\\_1stPerson\\Behaviors\\GunBehavior.hkx")});
      subs.push_back({"SAPT", sky::zstr(folder)});
      subs.push_back({"SRAF", sky::words({0})});
    }
    return subs;
  };
  write_file(dir.path() / "Fallout4.esm",
             sky::build({{"KYWD", 0x900, {{"EDID", sky::zstr("AnimsRifle")}}, 131},
                         {"WEAP", 0x901, {{"EDID", sky::zstr("TestRifle")}, {"KWDA", sky::words({0x900})}}, 131},
                         {"RACE", 0x800, race("ArmourRace", "Actors\\Armour\\Rifle", 0), 131},
                         {"RACE", 0x801, race("SharedData", "Actors\\Shared\\Rifle", 0), 131},
                         {"RACE", 0x802, race("Player", nullptr, 0x801), 131}},
                        false));
  const Bytes clip{std::byte{1}};
  const auto actors = dir.path() / "meshes" / "actors";
  for (const char* file : {"wpnidlesighted.hkx", "wpnidleready.hkx", "wpnpitchupsightedadd.hkx"}) {
    write_file(actors / "armour" / "rifle" / file, clip);
    write_file(actors / "shared" / "rifle" / file, clip);
  }
  const fo4::hkx::AnimationSourceRequest sources{.data_dir = dir.path()};

  const auto reply = nlohmann::json::parse(fo4::weapon::weapon_clips_json(sources, "Fallout4.esm", "TestRifle"));

  EXPECT_EQ(reply.at("aim").get<std::string>(), "meshes/actors/shared/rifle/wpnidlesighted.hkx");
  EXPECT_EQ(reply.at("ready").get<std::string>(), "meshes/actors/shared/rifle/wpnidleready.hkx");
  ASSERT_EQ(reply.at("sets").at(0).at("race").get<std::string>(), "SharedData");
  for (const auto& entry : reply.at("sets").at(0).at("clips")) {
    const auto name = entry.at("name").get<std::string>();
    const auto base = entry.at("base").get<std::string>();
    if (name == "wpnpitchupsightedadd") {
      EXPECT_EQ(base, "meshes/actors/shared/rifle/wpnidlesighted.hkx");
    }
    if (name == "wpnidlesighted") {
      EXPECT_EQ(base, "");
    }
  }
}

}  // namespace

}  // namespace test_nif_weapon_clips_suite
