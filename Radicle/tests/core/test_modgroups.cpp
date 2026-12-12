#include "fo4/checks/conflict_kind.hpp"
#include "fo4/checks/modgroups.hpp"
#include "fo4/plugin/plugin_delta.hpp"
#include "fo4/plugin/reference_remap_list.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "plugin_bytes.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using fo4::ModGroupModule;
using fo4::PluginKey;

ModGroupModule module(std::string_view name, std::size_t order, std::uint32_t crc = 0) {
  return ModGroupModule{PluginKey::from_filename(name), order, crc};
}

fo4::ModGroup group_of(std::string_view text) {
  const auto groups = fo4::parse_mod_groups(text);
  EXPECT_EQ(groups.size(), 1u);
  return groups.empty() ? fo4::ModGroup{} : groups.front();
}

std::vector<std::byte> make_override(std::string_view value) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Master.esm\0", 11});
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  const auto record = fo4::test::begin_record(out, "MISC", 0, 0x800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Thing\0", 6});
  fo4::test::write_subrecord(out, "DATA", value);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}

fo4::Plugin make_base() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  const auto record = fo4::test::begin_record(out, "MISC", 0, 0x800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Thing\0", 6});
  fo4::test::write_subrecord(out, "DATA", std::string_view{"\x01\0\0\0", 4});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Master.esm");
}

}  // namespace

TEST(ModGroups, ParsesFlagsAndCrcLists) {
  const auto group = group_of(
      "\xEF\xBB\xBF; note\r\n[Group One]\r\n}+@A.esp:0A0B0C0D,$00000010\r\n!B.esp\r\n-C.esp:zz\r\n#D.esp\r\n");
  EXPECT_EQ(group.name, "Group One");
  ASSERT_EQ(group.items.size(), 4u);
  const auto& a = group.items[0];
  EXPECT_EQ(a.filename, "A.esp");
  EXPECT_TRUE(a.ignore_order);
  EXPECT_TRUE(a.optional);
  EXPECT_TRUE(a.target);
  EXPECT_FALSE(a.source);
  ASSERT_EQ(a.crc32s.size(), 2u);
  EXPECT_EQ(a.crc32s[0], 0x0A0B0C0Du);
  EXPECT_EQ(a.crc32s[1], 0x10u);
  EXPECT_TRUE(group.items[1].forbidden);
  EXPECT_FALSE(group.items[1].target);
  EXPECT_FALSE(group.items[1].source);
  EXPECT_EQ(group.items[2].crc32s, std::vector<std::uint32_t>{0xFFFFFFFFu});
  EXPECT_FALSE(group.items[2].target);
  EXPECT_TRUE(group.items[3].source);
  EXPECT_FALSE(group.items[3].target);
}

TEST(ModGroups, RejectsItemsWithTwoColons) {
  const auto group = group_of("[G]\nA.esp:1:2\nB.esp\n");
  ASSERT_EQ(group.items.size(), 1u);
  EXPECT_EQ(group.items[0].filename, "B.esp");
}

TEST(ModGroups, FormatRoundTrips) {
  const std::string text = "[G]\n}+@A.esp:0000000A,0000000B\n!B.esp\n#C.esp\n";
  const auto groups = fo4::parse_mod_groups(text);
  EXPECT_EQ(fo4::format_mod_groups(groups), text);
}

TEST(ModGroups, ValidGroupNeedsASourceWithATargetAbove) {
  const auto group = group_of("[G]\nA.esp\nB.esp\n");
  const std::array modules{module("a.esp", 1), module("b.esp", 2)};
  const auto status = fo4::check_mod_group(group, modules);
  EXPECT_TRUE(status.valid);
  EXPECT_EQ(status.present, 2u);

  const std::array only_a{module("a.esp", 1)};
  EXPECT_FALSE(fo4::check_mod_group(group, only_a).valid);
}

TEST(ModGroups, WrongLoadOrderIsInvalidUnlessIgnored) {
  const std::array modules{module("A.esp", 5), module("B.esp", 2)};
  EXPECT_FALSE(fo4::check_mod_group(group_of("[G]\nA.esp\nB.esp\n"), modules).valid);
  EXPECT_TRUE(fo4::check_mod_group(group_of("[G]\nA.esp\n}B.esp\n"), modules).valid);
}

TEST(ModGroups, CrcMismatchTreatsTheFileAsAbsent) {
  const auto group = group_of("[G]\nA.esp:00000001\nB.esp\n");
  const std::array modules{module("A.esp", 1, 2), module("B.esp", 2, 0)};
  EXPECT_FALSE(fo4::check_mod_group(group, modules).valid);
  const std::array matching{module("A.esp", 1, 1), module("B.esp", 2, 0)};
  EXPECT_TRUE(fo4::check_mod_group(group, matching).valid);
}

TEST(ModGroups, ForbiddenPresentItemInvalidatesAbsentOneDoesNot) {
  const auto group = group_of("[G]\nA.esp\nB.esp\n!X.esp\n");
  const std::array without{module("A.esp", 1), module("B.esp", 2)};
  EXPECT_TRUE(fo4::check_mod_group(group, without).valid);
  const std::array with{module("A.esp", 1), module("B.esp", 2), module("X.esp", 3)};
  EXPECT_FALSE(fo4::check_mod_group(group, with).valid);
}

TEST(ModGroups, ActiveHidesPairEarlierTargetsWithLaterSources) {
  auto group = group_of("[G]\nA.esp\nB.esp\n@C.esp\n");
  const std::array modules{module("A.esp", 1), module("B.esp", 2), module("C.esp", 3)};
  const auto hides = fo4::active_mod_group_hides(std::array{group}, modules);
  ASSERT_EQ(hides.size(), 1u);
  EXPECT_EQ(hides[0].source.filename(), "B.esp");
  EXPECT_EQ(hides[0].target.filename(), "A.esp");

  group.enabled = false;
  EXPECT_TRUE(fo4::active_mod_group_hides(std::array{group}, modules).empty());
}

TEST(ModGroups, UpdateCrcsAddsMissingAndAppendsChanged) {
  auto group = group_of("[G]\nA.esp\nB.esp:00000001\n!X.esp\n");
  const std::array modules{module("A.esp", 1, 7), module("B.esp", 2, 9), module("X.esp", 3, 5)};
  EXPECT_TRUE(fo4::update_mod_group_crcs(group, modules, true, true));
  EXPECT_EQ(group.items[0].crc32s, std::vector<std::uint32_t>{7u});
  EXPECT_EQ(group.items[1].crc32s, (std::vector<std::uint32_t>{1u, 9u}));
  EXPECT_TRUE(group.items[2].crc32s.empty());
  EXPECT_FALSE(fo4::update_mod_group_crcs(group, modules, true, true));
}

TEST(ModGroups, Crc32MatchesTheStandardCheckValue) {
  const std::string_view text = "123456789";
  const auto bytes = std::as_bytes(std::span<const char>(text.data(), text.size()));
  EXPECT_EQ(fo4::crc32_of(bytes), 0xCBF43926u);
}

TEST(ModGroups, ClassifierMarksHiddenMiddleVersions) {
  const auto base = make_base();
  const auto a = fo4::read_plugin(make_override("\x02\0\0\0"), "A.esp");
  const auto b = fo4::read_plugin(make_override("\x03\0\0\0"), "B.esp");
  const auto c = fo4::read_plugin(make_override("\x04\0\0\0"), "C.esp");
  const std::vector<const fo4::Plugin*> order{&base, &a, &b, &c};
  const auto graph = fo4::ConflictGraph::build(order);
  const auto key = fo4::FormKey::parse("000800:Master.esm");

  const std::vector<fo4::ModGroupHide> hides{
      {PluginKey::from_filename("B.esp"), PluginKey::from_filename("A.esp")}};
  const auto hidden = fo4::classify_record_conflict(
      graph, fo4::ConflictQuery{order, key, fo4::ConflictPriority::normal, {}, hides});
  ASSERT_EQ(hidden.roles.size(), 4u);
  EXPECT_EQ(hidden.roles[1], fo4::ConflictRole::hidden_by_modgroup);
  EXPECT_NE(hidden.roles[0], fo4::ConflictRole::hidden_by_modgroup);
  EXPECT_NE(hidden.roles[2], fo4::ConflictRole::hidden_by_modgroup);
  for (const auto& sub : hidden.subrecords) EXPECT_EQ(sub.roles.size(), 4u);

  const auto plain = fo4::classify_record_conflict(
      graph, fo4::ConflictQuery{order, key, fo4::ConflictPriority::normal});
  EXPECT_NE(plain.roles[1], fo4::ConflictRole::hidden_by_modgroup);

  const std::vector<fo4::ModGroupHide> edge{
      {PluginKey::from_filename("C.esp"), PluginKey::from_filename("A.esp")},
      {PluginKey::from_filename("B.esp"), PluginKey::from_filename("Master.esm")}};
  const auto kept = fo4::classify_record_conflict(
      graph, fo4::ConflictQuery{order, key, fo4::ConflictPriority::normal, {}, edge});
  EXPECT_EQ(kept.roles[1], fo4::ConflictRole::hidden_by_modgroup);
  EXPECT_NE(kept.roles[0], fo4::ConflictRole::hidden_by_modgroup);
  EXPECT_NE(kept.roles[3], fo4::ConflictRole::hidden_by_modgroup);
}

namespace delta_patch_tests {

namespace {

struct Rec {
  std::uint32_t form_id;
  std::string_view value;
};

fo4::Plugin make(std::string_view name, const std::vector<Rec>& records, bool with_master = false) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(records.size()));
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  if (with_master) {
    fo4::test::write_subrecord(out, "MAST", std::string_view{"Master.esm\0", 11});
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  for (const auto& rec : records) {
    const auto record = fo4::test::begin_record(out, "MISC", 0, rec.form_id);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"Thing\0", 6});
    fo4::test::write_subrecord(out, "DATA", rec.value);
    fo4::test::end_record(out, record);
  }
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, name);
}

std::vector<const fo4::Record*> records_of(const fo4::Plugin& plugin) {
  std::vector<const fo4::Record*> out;
  for (const auto& group : plugin.groups) {
    fo4::visit_group_records(group, [&](const fo4::Record& record) { out.push_back(&record); });
  }
  return out;
}

}  // namespace

TEST(PluginDelta, KeepsChangedAndNewRecordsAndDeletesRemovedOnes) {
  const auto older = make("Mod.esp", {{0x800, "aaaa"}, {0x801, "bbbb"}, {0x803, "dddd"}});
  const auto newer = make("Mod.esp", {{0x800, "aaaa"}, {0x801, "BBBB"}, {0x802, "cccc"}});

  const auto result = fo4::create_plugin_delta(older, newer);
  EXPECT_EQ(result.removed_identical, 1u);
  EXPECT_EQ(result.deleted_added, 1u);
  EXPECT_EQ(result.skipped_nested_deleted, 0u);
  EXPECT_EQ(result.kept, 3u);

  const auto records = records_of(result.plugin);
  ASSERT_EQ(records.size(), 3u);
  EXPECT_EQ(records[0]->header.form_id.value(), 0x801u);
  EXPECT_EQ(records[1]->header.form_id.value(), 0x802u);
  EXPECT_EQ(records[2]->header.form_id.value(), 0x803u);
  EXPECT_FALSE(records[0]->header.flags.is_deleted());
  EXPECT_TRUE(records[2]->header.flags.is_deleted());
  EXPECT_TRUE(records[2]->subrecords.empty());

  const auto reread = fo4::read_plugin(fo4::write_plugin(result.plugin), "Patch.esp");
  EXPECT_EQ(records_of(reread).size(), 3u);
}

TEST(PluginDelta, IdenticalVersionsLeaveAnEmptyPatch) {
  const auto older = make("Mod.esp", {{0x800, "aaaa"}});
  const auto newer = make("Mod.esp", {{0x800, "aaaa"}});
  const auto result = fo4::create_plugin_delta(older, newer);
  EXPECT_EQ(result.removed_identical, 1u);
  EXPECT_EQ(result.kept, 0u);
  EXPECT_TRUE(records_of(result.plugin).empty());
}

TEST(PluginDelta, RenamedVersionsStillMatchLocalRecords) {
  const auto older = make("Mod_v1.esp", {{0x800, "aaaa"}, {0x801, "bbbb"}});
  const auto newer = make("Mod_v2.esp", {{0x800, "aaaa"}, {0x801, "BBBB"}});
  const auto result = fo4::create_plugin_delta(older, newer);
  EXPECT_EQ(result.removed_identical, 1u);
  EXPECT_EQ(result.deleted_added, 0u);
  ASSERT_EQ(records_of(result.plugin).size(), 1u);
}

TEST(PluginDelta, DifferentMastersAreRefused) {
  const auto older = make("Mod.esp", {{0x800, "aaaa"}}, false);
  const auto newer = make("Mod.esp", {{0x800, "aaaa"}}, true);
  EXPECT_THROW(fo4::create_plugin_delta(older, newer), std::invalid_argument);
}

TEST(ReferenceRemapList, ReadsTheXeditCsvAndSkipsBadLines) {
  const std::string text =
      "Signature,OldMaster,OldFormID,OldEditorID,NewEditorID,NewMaster,NewFormID\r\n"
      "MISC,Old.esm,2048,OldThing,NewThing,New.esp,$801\r\n"
      "MISC,Old.esm,99999999,A,B,New.esp,1\r\n"
      "MISC,Old.esm,1\r\n"
      "MISC,Same.esp,1,A,A,same.esp,$1\r\n";
  const auto list = fo4::parse_reference_remap_list(text);
  ASSERT_EQ(list.entries.size(), 1u);
  EXPECT_EQ(list.entries[0].line, 2u);
  EXPECT_EQ(list.entries[0].from, "000800:Old.esm");
  EXPECT_EQ(list.entries[0].to, "000801:New.esp");
  EXPECT_EQ(list.entries[0].signature, "MISC");
  EXPECT_EQ(list.entries[0].new_editor_id, "NewThing");
  ASSERT_EQ(list.messages.size(), 3u);
  EXPECT_NE(list.messages[0].find("line 3"), std::string::npos);
  EXPECT_NE(list.messages[1].find("line 4"), std::string::npos);
  EXPECT_NE(list.messages[2].find("identical"), std::string::npos);
}

TEST(ReferenceRemapList, ReadsPlainPairLists) {
  const auto list = fo4::parse_reference_remap_list(
      "from,to\n# note\n000800:A.esp, 000801:B.esp\nOldEdid,NewEdid\nlonely\n");
  ASSERT_EQ(list.entries.size(), 2u);
  EXPECT_EQ(list.entries[0].from, "000800:A.esp");
  EXPECT_EQ(list.entries[0].to, "000801:B.esp");
  EXPECT_EQ(list.entries[1].from, "OldEdid");
  EXPECT_EQ(list.messages.size(), 1u);
}

}  // namespace delta_patch_tests

TEST(ModGroups, LoadsGroupsFromAModgroupsFileBesideALoadedPlugin) {
  const auto dir = std::filesystem::temp_directory_path() / "fo4_modgroups_beside";
  std::filesystem::create_directories(dir);
  std::ofstream(dir / "A.modgroups") << "[Pack]\nA.esp\nB.esp\n";
  std::ofstream(dir / "B.modgroups") << "[pack]\nC.esp\n[Other]\nC.esp\nD.esp\n";
  const std::vector<std::filesystem::path> paths{dir / "A.esp", dir / "A.esl", dir / "B.esp", dir / "None.esp"};
  const auto groups = fo4::load_mod_groups_beside(paths);
  std::filesystem::remove_all(dir);
  ASSERT_EQ(groups.size(), 2u);
  EXPECT_EQ(groups[0].name, "Pack");
  EXPECT_EQ(groups[0].items.size(), 2u);
  EXPECT_EQ(groups[1].name, "Other");
}
