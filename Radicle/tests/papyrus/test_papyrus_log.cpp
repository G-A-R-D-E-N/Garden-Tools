#include <gtest/gtest.h>
#include "fo4/archive/ba2.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/papyrus/papyrus_log.hpp"
#include "fo4/papyrus/code_generator.hpp"
#include "fo4/plugin_core/reader.hpp"
#include <fo4/papyrus/parser.hpp>
#include "material_asset_test_support.hpp"
#include "env_node_fixture.hpp"
#include "temp_dir.hpp"
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test_papyrus_log {
namespace {

using namespace fo4::test::envnode;
namespace plog = fo4::papyrus::log;
namespace fs = std::filesystem;

const std::string k_log =
    "[12/07/2026 - 08:00:00PM] Papyrus log opened (PC)\n"
    "[12/07/2026 - 08:00:01PM] Update budget: 1.200000ms\n"
    "stray text before any event is ignored\n"
    "[12/07/2026 - 08:00:02PM] error: Cannot call GetValue() on a None object, aborting function call\n"
    "stack:\n"
    "\t[Widget (01000801)].WidgetScript.OnActivate() - \"WidgetScript.psc\" Line 12\n"
    "\t[Quest (01000800)].TestQuestScript.Run() - \"TestQuestScript.psc\" Line 30\n"
    "[12/07/2026 - 08:00:03PM] a trace line written by a mod\n"
    "[12/07/2026 - 08:00:04PM] error: Cannot call GetValue() on a None object, aborting function call\n"
    "stack:\n"
    "\t[Widget (01000802)].WidgetScript.OnActivate() - \"WidgetScript.psc\" Line 12\n"
    "\t[Quest (01000800)].TestQuestScript.Run() - \"TestQuestScript.psc\" Line 30\n"
    "[12/07/2026 - 08:00:05PM] error: Cannot call GetValue() on a None object, aborting function call\n"
    "stack:\n"
    "\t[Widget (01000802)].WidgetScript.OnActivate() - \"WidgetScript.psc\" Line 40\n"
    "[12/07/2026 - 08:00:06PM] warning: Property Gadget on script WidgetScript attached to [WidgetScript <ref "
    "(01000803)>] cannot be initialized because the script no longer contains that property\n"
    "[12/07/2026 - 08:00:07PM] error: Cannot open store for class \"GhostScript\", missing file?\n"
    "[12/07/2026 - 08:00:08PM] error: Unable to bind script OtherScript to SomeForm (01000804) because their base "
    "types do not match\n"
    "[12/07/2026 - 08:00:09PM] Suspended stack count is over our warning threshold, dumping stacks:\n"
    "[12/07/2026 - 08:00:10PM] Dumping stack 144234:\n"
    "\tFrame count: 2\n"
    "\t[Widget (01000801)].WidgetScript.OnUpdate() - \"WidgetScript.psc\" Line 7\n"
    "[12/07/2026 - 08:00:11PM] error: Something unexpected happened\n";

const plog::Group* find_group(const plog::ParsedLog& log, plog::Category category, std::string_view contains = {}) {
  for (const auto& group : log.groups) {
    if (group.category == category && group.message.find(contains) != std::string::npos) return &group;
  }
  return nullptr;
}

TEST(PapyrusLogParse, GroupsRepeatedErrorsAndKeepsTheFirstStack) {
  const auto log = plog::parse_papyrus_log(k_log);
  EXPECT_EQ(log.errors, 6u);
  EXPECT_EQ(log.warnings, 1u);
  EXPECT_EQ(log.info, 5u);

  const auto* repeated = find_group(log, plog::Category::none_call);
  ASSERT_NE(repeated, nullptr);
  ASSERT_EQ(log.groups.front().count, 2u);
  EXPECT_EQ(&log.groups.front(), repeated);
  EXPECT_EQ(repeated->level, plog::Level::error);
  EXPECT_EQ(repeated->first_line, 4u);
  EXPECT_EQ(repeated->last_line, 9u);
  EXPECT_EQ(repeated->first_time, "12/07/2026 - 08:00:02PM");
  EXPECT_EQ(repeated->last_time, "12/07/2026 - 08:00:04PM");
  ASSERT_EQ(repeated->stack.size(), 2u);
  EXPECT_EQ(repeated->stack[0].script, "WidgetScript");
  EXPECT_EQ(repeated->stack[0].function, "OnActivate");
  EXPECT_EQ(repeated->stack[0].source_file, "WidgetScript.psc");
  EXPECT_EQ(repeated->stack[0].line, 12u);
  EXPECT_EQ(repeated->stack[0].form_id, std::optional<std::uint32_t>{0x01000801u});
  EXPECT_EQ(repeated->form_ids, (std::vector<std::uint32_t>{0x01000801u, 0x01000800u, 0x01000802u}));

  const auto none_calls = std::count_if(log.groups.begin(), log.groups.end(),
                                        [](const plog::Group& g) { return g.category == plog::Category::none_call; });
  EXPECT_EQ(none_calls, 2);
}

TEST(PapyrusLogParse, RecognisesMissingScriptPropertyAndBindMessages) {
  const auto log = plog::parse_papyrus_log(k_log);

  const auto* property = find_group(log, plog::Category::missing_property);
  ASSERT_NE(property, nullptr);
  EXPECT_EQ(property->level, plog::Level::warning);
  EXPECT_EQ(property->scripts, std::vector<std::string>{"WidgetScript"});
  EXPECT_EQ(property->form_ids, std::vector<std::uint32_t>{0x01000803u});

  const auto* missing = find_group(log, plog::Category::missing_script);
  ASSERT_NE(missing, nullptr);
  EXPECT_EQ(missing->scripts, std::vector<std::string>{"GhostScript"});

  const auto* bind = find_group(log, plog::Category::bind_failed);
  ASSERT_NE(bind, nullptr);
  EXPECT_EQ(bind->scripts, std::vector<std::string>{"OtherScript"});
  EXPECT_EQ(bind->form_ids, std::vector<std::uint32_t>{0x01000804u});
}

TEST(PapyrusLogParse, KeepsVmAndStackDumpLinesAndAnythingElseAsOther) {
  const auto log = plog::parse_papyrus_log(k_log);
  const auto* suspended = find_group(log, plog::Category::vm_suspended);
  ASSERT_NE(suspended, nullptr);
  EXPECT_EQ(suspended->level, plog::Level::info);
  const auto* dump = find_group(log, plog::Category::stack_dump);
  ASSERT_NE(dump, nullptr);
  ASSERT_EQ(dump->stack.size(), 1u);
  EXPECT_EQ(dump->stack[0].function, "OnUpdate");

  const auto* other = find_group(log, plog::Category::other, "Something unexpected");
  ASSERT_NE(other, nullptr);
  EXPECT_EQ(other->message, "Something unexpected happened");
  EXPECT_EQ(other->level, plog::Level::error);

  EXPECT_EQ(log.groups.back().level, plog::Level::info);
  EXPECT_EQ(std::count_if(log.groups.begin(), log.groups.end(),
                          [](const plog::Group& g) { return g.level == plog::Level::info; }),
            2);
}

TEST(PapyrusLogParse, CrlfLogsParseTheSameAsLfLogs) {
  std::string crlf;
  for (const char ch : k_log) {
    if (ch == '\n') crlf += '\r';
    crlf += ch;
  }
  const auto lf = plog::parse_papyrus_log(k_log);
  const auto windows = plog::parse_papyrus_log(crlf);
  ASSERT_EQ(lf.groups.size(), windows.groups.size());
  for (std::size_t i = 0; i < lf.groups.size(); ++i) {
    EXPECT_EQ(lf.groups[i].message, windows.groups[i].message);
    EXPECT_EQ(lf.groups[i].stack.size(), windows.groups[i].stack.size());
    EXPECT_EQ(lf.groups[i].count, windows.groups[i].count);
  }
}

TEST(PapyrusLogParse, AFrameAfterATimestampedLineIsNotPartOfTheEarlierError) {
  const auto log = plog::parse_papyrus_log(
      "[12/07/2026 - 08:00:02PM] error: Cannot call Foo() on a None object, aborting function call\n"
      "stack:\n"
      "\t[Widget (01000801)].WidgetScript.OnActivate() - \"WidgetScript.psc\" Line 12\n"
      "[12/07/2026 - 08:00:03PM] a trace line\n"
      "\t[Widget (01000802)].WidgetScript.OnUpdate() - \"WidgetScript.psc\" Line 3\n");
  ASSERT_EQ(log.groups.size(), 1u);
  EXPECT_EQ(log.groups[0].stack.size(), 1u);
  EXPECT_EQ(log.groups[0].form_ids, std::vector<std::uint32_t>{0x01000801u});
}

TEST(PapyrusLogParse, ReadsALogWithoutTimestampsAndWithAWordSizedStaticFrame) {
  const auto log = plog::parse_papyrus_log(
      "error: Cannot call Foo() on a None object, aborting function call\n"
      "stack:\n"
      "\tWidgetScript.DoThing() - \"WidgetScript.psc\" Line 5\n"
      "\t[ScriptName <ref (01000805)>].Poke() - \"Poke.psc\" Line 9\n");
  ASSERT_EQ(log.groups.size(), 1u);
  ASSERT_EQ(log.groups[0].stack.size(), 2u);
  EXPECT_EQ(log.groups[0].stack[0].script, "WidgetScript");
  EXPECT_EQ(log.groups[0].stack[1].script, "ScriptName");
  EXPECT_EQ(log.groups[0].stack[1].function, "Poke");
  EXPECT_EQ(log.groups[0].stack[1].form_id, std::optional<std::uint32_t>{0x01000805u});
}

TEST(PapyrusLogParse, NonUtf8BytesBecomeValidTextSoTheJsonLayerCannotThrow) {
  const auto log = plog::parse_papyrus_log(
      std::string("[12/07/2026 - 08:00:02PM] error: Cannot open store for class \"Caf\xE9Script\", missing file?\n"));
  ASSERT_EQ(log.groups.size(), 1u);
  EXPECT_NE(log.groups[0].message.find("Caf\xC3\xA9"), std::string::npos);
}

TEST(PapyrusLogParse, CapsTheGroupCountAndCountsTheDroppedEvents) {
  std::string text;
  for (std::size_t i = 0; i < plog::k_max_groups + 5; ++i) {
    text += "[12/07/2026 - 08:00:02PM] error: unique failure number " + std::to_string(i) + "\n";
  }
  const auto log = plog::parse_papyrus_log(text);
  EXPECT_EQ(log.groups.size(), plog::k_max_groups);
  EXPECT_EQ(log.dropped_events, 5u);
  EXPECT_EQ(log.errors, plog::k_max_groups + 5);
}

TEST(PapyrusLogRead, KeepsTheTailOfAnOversizeLogOnAWholeLine) {
  fo4::test::TempDir root("papyrus_log_read");
  const auto path = root.path / "Papyrus.0.log";
  std::ofstream(path, std::ios::binary) << "line one\nline two\nline three\n";
  const auto whole = plog::read_papyrus_log_text(path);
  EXPECT_FALSE(whole.truncated);
  EXPECT_EQ(whole.text, "line one\nline two\nline three\n");
  const auto tail = plog::read_papyrus_log_text(path, 16);
  EXPECT_TRUE(tail.truncated);
  EXPECT_EQ(tail.text, "line three\n");
  EXPECT_THROW(plog::read_papyrus_log_text(root.path / "missing.log"), std::runtime_error);
}

fo4::env::Environment make_environment() {
  std::vector<fo4::Plugin> plugins;
  plugins.push_back(fo4::read_plugin(
      make_plugin({}, {top("MISC", {rec("MISC", 0x800, {{"EDID", zstring("BaseThing")}})})}), "Base.esm"));
  plugins.push_back(fo4::read_plugin(
      make_plugin({}, {top("MISC", {rec("MISC", 0x801, {{"EDID", zstring("TestWidget")}}),
                                    rec("MISC", 0x802, {{"EDID", zstring("Gone")}}, fo4::RecordFlags::deleted)})}),
      "Mod.esp"));
  plugins.push_back(fo4::read_plugin(
      make_plugin({"Mod.esp"}, {top("MISC", {rec("MISC", 0x801, {{"EDID", zstring("TestWidget")}})})}), "Patch.esp"));
  plugins.push_back(fo4::read_plugin(
      make_plugin({}, {top("MISC", {rec("MISC", 0x800, {{"EDID", zstring("LightThing")}})})}), "Light.esl"));
  return fo4::env::Environment::from_plugins(std::move(plugins));
}

const plog::ResolvedForm* find_form(const plog::LogAnalysis& analysis, std::uint32_t raw) {
  for (const auto& form : analysis.forms) {
    if (form.raw == raw) return &form;
  }
  return nullptr;
}

plog::ParsedLog log_with_forms(std::initializer_list<std::uint32_t> ids) {
  plog::ParsedLog log;
  plog::Group group;
  group.level = plog::Level::error;
  group.count = 1;
  for (const auto id : ids) group.form_ids.push_back(id);
  log.groups.push_back(std::move(group));
  return log;
}

TEST(PapyrusLogResolve, MapsRuntimeFormIdsThroughTheLoadOrderSlots) {
  const auto env = make_environment();
  const auto analysis = plog::analyze_papyrus_log(
      log_with_forms({0x01000801u, 0x01000802u, 0xFE000800u, 0xFF000010u, 0x07000001u, 0x01000999u, 0x00000800u}), env,
      nullptr);

  const auto* widget = find_form(analysis, 0x01000801u);
  ASSERT_NE(widget, nullptr);
  EXPECT_EQ(widget->status, plog::FormStatus::resolved);
  EXPECT_EQ(widget->editor_id, "TestWidget");
  EXPECT_EQ(widget->signature, "MISC");
  EXPECT_EQ(widget->winner_plugin, "Patch.esp");
  EXPECT_EQ(widget->override_count, 1u);

  const auto* deleted = find_form(analysis, 0x01000802u);
  ASSERT_NE(deleted, nullptr);
  EXPECT_TRUE(deleted->deleted);

  const auto* light = find_form(analysis, 0xFE000800u);
  ASSERT_NE(light, nullptr);
  EXPECT_EQ(light->status, plog::FormStatus::resolved);
  EXPECT_EQ(light->editor_id, "LightThing");

  EXPECT_EQ(find_form(analysis, 0xFF000010u)->status, plog::FormStatus::created);
  EXPECT_EQ(find_form(analysis, 0x07000001u)->status, plog::FormStatus::outside_load_order);
  EXPECT_EQ(find_form(analysis, 0x01000999u)->status, plog::FormStatus::record_missing);
  EXPECT_EQ(find_form(analysis, 0x00000800u)->editor_id, "BaseThing");
  ASSERT_EQ(analysis.warnings.size(), 1u);
  EXPECT_NE(analysis.warnings[0].find("load order"), std::string::npos);
}

// Invariant (regression guard): a load order the runtime cannot hold fails like the canonical builder instead of silently dropping plugins.
TEST(PapyrusLogResolve, RefusesALoadOrderWithMoreFullPluginsThanTheRuntimeHolds) {
  std::vector<fo4::Plugin> plugins;
  for (int i = 0; i < 255; ++i) {
    plugins.push_back(fo4::read_plugin(make_plugin({}, {top("MISC", {rec("MISC", 0x800, {{"EDID", zstring("Thing")}})})}),
                                       "Full" + std::to_string(i) + ".esp"));
  }
  const auto env = fo4::env::Environment::from_plugins(std::move(plugins));
  EXPECT_THROW(plog::analyze_papyrus_log(log_with_forms({0x01000800u}), env, nullptr), fo4::FormIdError);
}

void write_file(const fs::path& path, const std::string& bytes) {
  fs::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary) << bytes;
}

void write_archive(const fs::path& path, const std::vector<std::pair<std::string, std::string>>& files) {
  fo4::archive::Ba2GeneralArchive archive;
  archive.has_string_table = true;
  for (const auto& [name, payload] : files) archive.entries.push_back(ba2_fixture::general(name, payload));
  fo4::archive::write_ba2_general_file(archive, path);
}

TEST(PapyrusLogResolve, ResolvesScriptNamesToLooseFilesAndArchivesAndFlagsShadowing) {
  fo4::test::TempDir root("papyrus_log_scripts");
  write_file(root.path / "Scripts" / "LooseOnly.pex", "loose");
  write_file(root.path / "Scripts" / "Both.pex", "loose copy");
  write_archive(root.path / "Mod - Main.ba2",
                {{"scripts/both.pex", "archive copy"}, {"scripts/inarchive.pex", "a"}, {"scripts/ns/deep.pex", "b"}});

  const std::vector<std::string> plugins{"Mod.esp"};
  const auto opened = fo4::papyrus::open_script_assets(root.path, plugins);
  ASSERT_TRUE(opened.failures.empty());

  plog::ParsedLog log;
  plog::Group group;
  group.level = plog::Level::error;
  group.count = 1;
  group.scripts = {"LooseOnly", "both", "InArchive", "Ns:Deep", "Ghost", "..\\escape", "loose only"};
  log.groups.push_back(std::move(group));
  const auto analysis = plog::analyze_papyrus_log(std::move(log), make_environment(), &opened.resolver);

  ASSERT_TRUE(analysis.scripts_checked);
  ASSERT_EQ(analysis.scripts.size(), 7u);
  EXPECT_EQ(analysis.scripts[0].status, plog::ScriptStatus::loose);
  EXPECT_FALSE(analysis.scripts[0].shadows_archive);
  EXPECT_EQ(analysis.scripts[1].status, plog::ScriptStatus::loose);
  EXPECT_TRUE(analysis.scripts[1].shadows_archive);
  EXPECT_EQ(analysis.scripts[2].status, plog::ScriptStatus::archive);
  EXPECT_EQ(analysis.scripts[2].archive, "Mod - Main.ba2");
  EXPECT_EQ(analysis.scripts[3].status, plog::ScriptStatus::archive);
  EXPECT_EQ(analysis.scripts[4].status, plog::ScriptStatus::missing);
  EXPECT_EQ(analysis.scripts[5].status, plog::ScriptStatus::invalid);
  EXPECT_EQ(analysis.scripts[6].status, plog::ScriptStatus::missing);
}

TEST(PapyrusLogResolve, LeavesScriptsUncheckedWithoutAnAssetResolver) {
  plog::ParsedLog log;
  plog::Group group;
  group.scripts = {"WidgetScript"};
  log.groups.push_back(std::move(group));
  const auto analysis = plog::analyze_papyrus_log(std::move(log), make_environment(), nullptr);
  EXPECT_FALSE(analysis.scripts_checked);
  ASSERT_EQ(analysis.scripts.size(), 1u);
  EXPECT_EQ(analysis.scripts[0].status, plog::ScriptStatus::unchecked);
}

TEST(ScriptShadowing, ListsLooseScriptsThatOverrideALoadedArchiveWithTheirDifferences) {
  fo4::test::TempDir root("script_shadowing");
  write_file(root.path / "Scripts" / "Both.pex", "loose copy");
  write_file(root.path / "Scripts" / "Same.pex", "identical bytes");
  write_file(root.path / "Scripts" / "LooseOnly.pex", "only loose");
  write_file(root.path / "Scripts" / "Ns" / "Deep.pex", "loose deep");
  write_file(root.path / "Scripts" / "Source" / "Both.psc", "not a pex");
  write_archive(root.path / "First - Main.ba2",
                {{"scripts/both.pex", "first archive copy"}, {"scripts/same.pex", "identical bytes"},
                 {"scripts/archiveonly.pex", "x"}});
  write_archive(root.path / "Second - Main.ba2", {{"scripts/both.pex", "second archive copy"}, {"scripts/ns/deep.pex", "d"}});
  write_archive(root.path / "Second - Textures.ba2", {{"scripts/loose only.pex", "ignored kind"}});

  const std::vector<std::string> plugins{"First.esp", "Second.esp"};
  const auto report = fo4::papyrus::find_loose_script_shadows(root.path, plugins);

  ASSERT_TRUE(report.scripts_folder_found);
  EXPECT_EQ(report.loose_scripts, 4u);
  EXPECT_EQ(report.archives_checked, 2u);
  ASSERT_EQ(report.shadows.size(), 3u);

  EXPECT_EQ(report.shadows[0].script, "Both");
  EXPECT_EQ(report.shadows[0].loose_file, "Scripts/Both.pex");
  EXPECT_EQ(report.shadows[0].loose_size, 10u);
  ASSERT_EQ(report.shadows[0].archive_copies.size(), 2u);
  EXPECT_EQ(report.shadows[0].archive_copies[0].archive, "Second - Main.ba2");
  EXPECT_EQ(report.shadows[0].archive_copies[0].size, 19u);
  EXPECT_EQ(report.shadows[0].archive_copies[1].archive, "First - Main.ba2");
  EXPECT_GT(report.shadows[0].archive_copies[0].archive_modified_unix, 0);
  EXPECT_GT(report.shadows[0].loose_modified_unix, 0);
  EXPECT_EQ(report.shadows[0].identical, std::optional<bool>{false});

  EXPECT_EQ(report.shadows[1].script, "Ns:Deep");
  EXPECT_EQ(report.shadows[2].script, "Same");
  EXPECT_EQ(report.shadows[2].identical, std::optional<bool>{true});
}

TEST(ScriptShadowing, ReportsNothingWithoutAScriptsFolderAndFiltersArchiveKinds) {
  fo4::test::TempDir root("script_shadowing_empty");
  const std::vector<std::string> plugins{"Mod.esp"};
  const auto report = fo4::papyrus::find_loose_script_shadows(root.path, plugins);
  EXPECT_FALSE(report.scripts_folder_found);
  EXPECT_TRUE(report.shadows.empty());
  EXPECT_TRUE(report.scan_error.empty());

  EXPECT_TRUE(fo4::papyrus::holds_no_script_archive("Mod - Textures.ba2"));
  EXPECT_TRUE(fo4::papyrus::holds_no_script_archive("MOD - MESHES.ba2"));
  EXPECT_FALSE(fo4::papyrus::holds_no_script_archive("Mod - Main.ba2"));
}

// Invariant (regression guard): an unreadable Data folder reports a scan error instead of a clean "no shadows" result.
TEST(ScriptShadowing, ReportsAScanErrorWhenTheDataFolderCannotBeRead) {
  fo4::test::TempDir root("script_shadowing_missing");
  const std::vector<std::string> plugins{"Mod.esp"};
  const auto report = fo4::papyrus::find_loose_script_shadows(root.path / "NoSuchData", plugins);
  EXPECT_FALSE(report.scripts_folder_found);
  EXPECT_TRUE(report.shadows.empty());
  EXPECT_FALSE(report.scan_error.empty());
}

}  // namespace
} // namespace test_papyrus_log

namespace test_papyrus_quest_fragment_source {
namespace {

using fo4::papyrus::Parser;
using fo4::papyrus::QuestFragmentAction;
using fo4::papyrus::QuestFragmentActionKind;
using fo4::papyrus::isManagedQuestFragmentSource;
using fo4::papyrus::removeQuestFragmentSource;
using fo4::papyrus::updateQuestFragmentSource;

QuestFragmentAction act(QuestFragmentActionKind kind, std::uint16_t value) {
  QuestFragmentAction action;
  action.kind = kind;
  action.value = value;
  return action;
}

bool contains(const std::string& text, const char* needle) { return text.find(needle) != std::string::npos; }

}

TEST(PapyrusQuestFragmentSource, UpdatesOneStageWithoutDroppingOtherStages) {
  const std::vector<QuestFragmentAction> actions{act(QuestFragmentActionKind::Display, 0),
                                                 act(QuestFragmentActionKind::Complete, 1),
                                                 act(QuestFragmentActionKind::SetStage, 20)};
  const auto first = updateQuestFragmentSource({}, "QF_Test", 10, 0, actions);
  ASSERT_TRUE(first.has_value());
  EXPECT_FALSE(Parser::parse(*first).hasErrors());
  EXPECT_TRUE(contains(*first, "SetObjectiveDisplayed(0)"));
  EXPECT_TRUE(contains(*first, "SetObjectiveCompleted(1)"));
  EXPECT_TRUE(contains(*first, "SetStage(20)"));
  const auto second = updateQuestFragmentSource(*first, "QF_Test", 20, 0, actions);
  ASSERT_TRUE(second.has_value());
  const auto changed =
      updateQuestFragmentSource(*second, "QF_Test", 10, 0, {act(QuestFragmentActionKind::SetStage, 30)});
  ASSERT_TRUE(changed.has_value());
  EXPECT_TRUE(contains(*changed, "Fragment_Stage_0020_Item_00"));
  EXPECT_TRUE(contains(*changed, "SetStage(20)"));
  EXPECT_TRUE(contains(*changed, "SetStage(30)"));
}

TEST(PapyrusQuestFragmentSource, RefusesUnownedOrAmbiguousScripts) {
  const std::vector<QuestFragmentAction> actions{act(QuestFragmentActionKind::SetStage, 20)};
  EXPECT_FALSE(updateQuestFragmentSource("Scriptname QF_Test Extends Quest\n", "QF_Test", 10, 0, actions));
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test\nFunction Evil()", 10, 0, actions));
  EXPECT_FALSE(updateQuestFragmentSource({}, "Function", 10, 0, actions));
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0, {}));
  const auto source = updateQuestFragmentSource({}, "QF_Test", 10, 0, actions);
  ASSERT_TRUE(source.has_value());
  EXPECT_FALSE(updateQuestFragmentSource(*source, "QF_Other", 10, 0, actions));
  EXPECT_FALSE(updateQuestFragmentSource(*source + "Function Broken(\n", "QF_Test", 10, 0, actions));
  const auto typed = std::string("; GardenTools managed quest fragments\n") +
                     "Scriptname QF_Test Extends Quest Hidden Const\nInt Function Fragment_Stage_0010_Item_00()\n"
                     "Return 7\nEndFunction\n";
  EXPECT_FALSE(updateQuestFragmentSource(typed, "QF_Test", 10, 0, actions));
}

TEST(PapyrusQuestFragmentSource, AcceptsNamespacedScriptNamesOnly) {
  const std::vector<QuestFragmentAction> actions{act(QuestFragmentActionKind::SetStage, 20)};
  EXPECT_TRUE(updateQuestFragmentSource({}, "Fragments:Quests:QF_Test", 10, 0, actions).has_value());
  EXPECT_FALSE(updateQuestFragmentSource({}, ":QF_Test", 10, 0, actions).has_value());
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test:", 10, 0, actions).has_value());
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF Test", 10, 0, actions).has_value());
}

TEST(PapyrusQuestFragmentSource, EmitsObjectiveFlagsOnlyWhenGiven) {
  const auto plain = updateQuestFragmentSource(
      {}, "QF_Flags", 10, 0, {act(QuestFragmentActionKind::Display, 3), act(QuestFragmentActionKind::Complete, 4)});
  ASSERT_TRUE(plain.has_value());
  EXPECT_TRUE(contains(*plain, "SetObjectiveDisplayed(3)\n"));
  EXPECT_TRUE(contains(*plain, "SetObjectiveCompleted(4)\n"));
  auto hide = act(QuestFragmentActionKind::Display, 5);
  hide.visible = false;
  const auto hidden = updateQuestFragmentSource({}, "QF_Flags", 10, 0, {hide});
  ASSERT_TRUE(hidden.has_value());
  EXPECT_TRUE(contains(*hidden, "SetObjectiveDisplayed(5, false, false)\n"));
  auto force = act(QuestFragmentActionKind::Display, 6);
  force.force = true;
  const auto forced = updateQuestFragmentSource({}, "QF_Flags", 10, 0, {force});
  ASSERT_TRUE(forced.has_value());
  EXPECT_TRUE(contains(*forced, "SetObjectiveDisplayed(6, true, true)\n"));
  auto uncomplete = act(QuestFragmentActionKind::Complete, 7);
  uncomplete.completed = false;
  const auto reopened = updateQuestFragmentSource({}, "QF_Flags", 10, 0, {uncomplete});
  ASSERT_TRUE(reopened.has_value());
  EXPECT_TRUE(contains(*reopened, "SetObjectiveCompleted(7, false)\n"));
  auto done = act(QuestFragmentActionKind::Complete, 8);
  done.completed = true;
  const auto completed = updateQuestFragmentSource({}, "QF_Flags", 10, 0, {done});
  ASSERT_TRUE(completed.has_value());
  EXPECT_TRUE(contains(*completed, "SetObjectiveCompleted(8, true)\n"));
}

TEST(PapyrusQuestFragmentSource, RefusesObjectiveFlagsOnTheWrongActionKind) {
  auto displayCompleted = act(QuestFragmentActionKind::Display, 1);
  displayCompleted.completed = true;
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Flags", 10, 0, {displayCompleted}).has_value());
  auto completeVisible = act(QuestFragmentActionKind::Complete, 1);
  completeVisible.visible = true;
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Flags", 10, 0, {completeVisible}).has_value());
  auto completeForce = act(QuestFragmentActionKind::Complete, 1);
  completeForce.force = false;
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Flags", 10, 0, {completeForce}).has_value());
  auto stageFlag = act(QuestFragmentActionKind::SetStage, 20);
  stageFlag.completed = true;
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Flags", 10, 0, {stageFlag}).has_value());
}

TEST(PapyrusQuestFragmentSource, RemovesOneManagedFunctionAndRefusesUnmanagedSource) {
  const std::vector<QuestFragmentAction> actions{act(QuestFragmentActionKind::SetStage, 20)};
  const auto first = updateQuestFragmentSource({}, "QF_Test", 10, 0, actions);
  ASSERT_TRUE(first.has_value());
  const auto both = updateQuestFragmentSource(*first, "QF_Test", 20, 0, actions);
  ASSERT_TRUE(both.has_value());
  ASSERT_TRUE(isManagedQuestFragmentSource(*both));
  const auto removed = removeQuestFragmentSource(*both, "QF_Test", 10, 0);
  ASSERT_TRUE(removed.has_value());
  EXPECT_FALSE(contains(*removed, "Fragment_Stage_0010_Item_00"));
  EXPECT_TRUE(contains(*removed, "SetStage(20)"));
  EXPECT_FALSE(Parser::parse(*removed).hasErrors());
  EXPECT_FALSE(removeQuestFragmentSource(*removed, "QF_Test", 10, 0).has_value());
  EXPECT_FALSE(removeQuestFragmentSource("Scriptname QF_Test Extends Quest\n", "QF_Test", 10, 0).has_value());
  EXPECT_FALSE(isManagedQuestFragmentSource("Scriptname QF_Test Extends Quest\n"));
}

TEST(PapyrusQuestFragmentSource, WritesFreeFormCodeWithKmyQuest) {
  auto code = act(QuestFragmentActionKind::Code, 0);
  code.code = "kmyQuest.StartTimer(5.0)\r\nIf Game.GetPlayer().IsInCombat()\r\n  SetStage(30)\r\nEndIf\r\n\r\n";
  code.kmyQuest = "MyQuestScript";
  const auto source =
      updateQuestFragmentSource({}, "QF_Test", 10, 0, {act(QuestFragmentActionKind::SetStage, 20), code});
  ASSERT_TRUE(source.has_value()) << source.error();
  EXPECT_FALSE(Parser::parse(*source).hasErrors());
  EXPECT_TRUE(contains(*source, "    Quest __temp = self as Quest\n"
                                "    MyQuestScript kmyQuest = __temp as MyQuestScript\n"
                                "    SetStage(20)\n"
                                "    kmyQuest.StartTimer(5.0)\n"
                                "    If Game.GetPlayer().IsInCombat()\n"
                                "      SetStage(30)\n"
                                "    EndIf\n"
                                "EndFunction\n"));
  EXPECT_FALSE(contains(*source, "\r"));
}

// Detects: fragment code that closes the fragment and declares other members, does not parse, or carries fields of another action.
TEST(PapyrusQuestFragmentSource, RefusesCodeThatLeavesTheFragmentBody) {
  const auto codeAction = [](std::string text) {
    auto action = act(QuestFragmentActionKind::Code, 0);
    action.code = std::move(text);
    return action;
  };
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0, {codeAction("EndFunction\nFunction Evil()\n")}));
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0, {codeAction("EndFunction\nInt Property P Auto\nFunction G()\n")}));
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0, {codeAction("If true\n")}));
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0, {codeAction("  \n\t\n")}));
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0, {codeAction(std::string("A()\0B()", 7))}));
  auto withFlag = codeAction("SetStage(5)");
  withFlag.visible = true;
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0, {withFlag}));
  auto badType = codeAction("SetStage(5)");
  badType.kmyQuest = "My Quest";
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0, {badType}));
  auto first = codeAction("SetStage(5)");
  first.kmyQuest = "ScriptA";
  auto second = codeAction("SetStage(6)");
  second.kmyQuest = "ScriptB";
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0, {first, second}));
  auto stray = act(QuestFragmentActionKind::SetStage, 5);
  stray.code = "SetStage(6)";
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0, {stray}));
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0,
                                         {codeAction(std::string(fo4::papyrus::kMaxQuestFragmentCode + 1, 'A'))}));
}

TEST(PapyrusQuestFragmentSource, WritesTopicInfoBeginAndEndFragments) {
  using fo4::papyrus::isManagedTopicInfoFragmentSource;
  using fo4::papyrus::updateTopicInfoFragmentSource;
  const auto first = updateTopicInfoFragmentSource({}, "TIF_Test_00000800", true, "kmyQuest.SetStage(20)",
                                                   std::string("MyQuestScript"));
  ASSERT_TRUE(first.has_value()) << first.error();
  EXPECT_TRUE(isManagedTopicInfoFragmentSource(*first));
  EXPECT_FALSE(isManagedQuestFragmentSource(*first));
  const auto parsed = Parser::parse(*first);
  EXPECT_FALSE(parsed.hasErrors());
  ASSERT_TRUE(parsed.extends.has_value());
  EXPECT_EQ(*parsed.extends, "TopicInfo");
  EXPECT_TRUE(contains(*first, "Function Fragment_End(ObjectReference akSpeakerRef)\n"
                               "    Actor akSpeaker = akSpeakerRef as Actor\n"
                               "    MyQuestScript kmyQuest = GetOwningQuest() as MyQuestScript\n"
                               "    kmyQuest.SetStage(20)\n"
                               "EndFunction\n"));
  const auto both = updateTopicInfoFragmentSource(*first, "TIF_Test_00000800", false, "akSpeaker.EvaluatePackage()", {});
  ASSERT_TRUE(both.has_value()) << both.error();
  const auto replaced = updateTopicInfoFragmentSource(*both, "TIF_Test_00000800", true, "GetOwningQuest().SetStage(30)", {});
  ASSERT_TRUE(replaced.has_value()) << replaced.error();
  EXPECT_TRUE(contains(*replaced, "akSpeaker.EvaluatePackage()"));
  EXPECT_TRUE(contains(*replaced, "GetOwningQuest().SetStage(30)"));
  EXPECT_FALSE(contains(*replaced, "SetStage(20)"));
  EXPECT_FALSE(contains(*replaced, "kmyQuest"));
}

// Detects: a topic info fragment written into a quest fragment script, an unmanaged script, or around code that leaves the function body.
TEST(PapyrusQuestFragmentSource, RefusesTopicInfoFragmentsOutsideTheirOwnScript) {
  using fo4::papyrus::updateTopicInfoFragmentSource;
  const auto quest = updateQuestFragmentSource({}, "TIF_Test", 10, 0, {act(QuestFragmentActionKind::SetStage, 20)});
  ASSERT_TRUE(quest.has_value());
  EXPECT_FALSE(updateTopicInfoFragmentSource(*quest, "TIF_Test", true, "SetStage(5)", {}));
  EXPECT_FALSE(updateTopicInfoFragmentSource("Scriptname TIF_Test Extends TopicInfo Hidden Const\n", "TIF_Test", true,
                                             "SetStage(5)", {}));
  EXPECT_FALSE(updateTopicInfoFragmentSource({}, "TIF_Test", true, "EndFunction\nFunction Evil()", {}));
  EXPECT_FALSE(updateTopicInfoFragmentSource({}, "TIF_Test", true, "   ", {}));
  EXPECT_FALSE(updateTopicInfoFragmentSource({}, "TIF_Test", true, "SetStage(5)", std::string("Bad Type")));
  EXPECT_FALSE(updateTopicInfoFragmentSource({}, "TIF Test", true, "SetStage(5)", {}));
  const auto info = updateTopicInfoFragmentSource({}, "TIF_Test", true, "SetStage(5)", {});
  ASSERT_TRUE(info.has_value());
  EXPECT_FALSE(updateQuestFragmentSource(*info, "TIF_Test", 10, 0, {act(QuestFragmentActionKind::SetStage, 20)}));
}

TEST(PapyrusQuestFragmentSource, WritesSceneAndPackageFragmentsInTheirOwnShapes) {
  using fo4::papyrus::RecordFragmentKind;
  using fo4::papyrus::isManagedRecordFragmentSource;
  using fo4::papyrus::packageFragmentFunction;
  using fo4::papyrus::sceneFragmentFunction;
  using fo4::papyrus::updateRecordFragmentSource;
  EXPECT_EQ(sceneFragmentFunction(std::nullopt, false), "Fragment_Begin");
  EXPECT_EQ(sceneFragmentFunction(0u, true), "Fragment_Phase_01_End");
  EXPECT_EQ(sceneFragmentFunction(11u, false), "Fragment_Phase_12_Begin");
  EXPECT_EQ(packageFragmentFunction(2), "Fragment_Change");
  const auto scene = updateRecordFragmentSource(RecordFragmentKind::Scene, {}, "SF_Test_00000900",
                                                sceneFragmentFunction(1u, true), "kmyQuest.SetStage(40)",
                                                std::string("MyQuestScript"));
  ASSERT_TRUE(scene.has_value()) << scene.error();
  EXPECT_TRUE(isManagedRecordFragmentSource(RecordFragmentKind::Scene, *scene));
  EXPECT_FALSE(isManagedRecordFragmentSource(RecordFragmentKind::Package, *scene));
  EXPECT_TRUE(contains(*scene, "Scriptname SF_Test_00000900 Extends Scene Hidden Const\n"));
  EXPECT_TRUE(contains(*scene, "Function Fragment_Phase_02_End()\n"
                               "    MyQuestScript kmyQuest = GetOwningQuest() as MyQuestScript\n"
                               "    kmyQuest.SetStage(40)\n"
                               "EndFunction\n"));
  const auto both = updateRecordFragmentSource(RecordFragmentKind::Scene, *scene, "SF_Test_00000900",
                                               sceneFragmentFunction(std::nullopt, false), "GetOwningQuest().Stop()", {});
  ASSERT_TRUE(both.has_value()) << both.error();
  EXPECT_TRUE(contains(*both, "kmyQuest.SetStage(40)"));
  EXPECT_TRUE(contains(*both, "Function Fragment_Begin()\n    GetOwningQuest().Stop()\nEndFunction\n"));
  EXPECT_FALSE(Parser::parse(*both).hasErrors());

  const auto package = updateRecordFragmentSource(RecordFragmentKind::Package, {}, "PF_Test_00000A00",
                                                  packageFragmentFunction(1), "akActor.EvaluatePackage()", {});
  ASSERT_TRUE(package.has_value()) << package.error();
  EXPECT_TRUE(contains(*package, "Scriptname PF_Test_00000A00 Extends Package Hidden Const\n"));
  EXPECT_TRUE(contains(*package, "Function Fragment_End(Actor akActor)\n    akActor.EvaluatePackage()\nEndFunction\n"));
}

// Detects: a scene or package fragment written into another kind's managed script, under a bad function name, or into an unmanaged script.
TEST(PapyrusQuestFragmentSource, RefusesSceneAndPackageFragmentsOutsideTheirOwnScript) {
  using fo4::papyrus::RecordFragmentKind;
  using fo4::papyrus::updateRecordFragmentSource;
  const auto scene = updateRecordFragmentSource(RecordFragmentKind::Scene, {}, "SF_Test", "Fragment_End", "Stop()", {});
  ASSERT_TRUE(scene.has_value()) << scene.error();
  EXPECT_FALSE(updateRecordFragmentSource(RecordFragmentKind::Package, *scene, "SF_Test", "Fragment_End", "Stop()", {}));
  EXPECT_FALSE(updateRecordFragmentSource(RecordFragmentKind::Scene, "Scriptname SF_Test Extends Scene Hidden Const\n",
                                          "SF_Test", "Fragment_End", "Stop()", {}));
  EXPECT_FALSE(updateRecordFragmentSource(RecordFragmentKind::Scene, {}, "SF_Test", "Fragment End", "Stop()", {}));
  EXPECT_FALSE(updateRecordFragmentSource(RecordFragmentKind::Scene, {}, "SF_Test", "", "Stop()", {}));
  EXPECT_FALSE(updateRecordFragmentSource(RecordFragmentKind::Package, {}, "PF_Test", "Fragment_End",
                                          "EndFunction\nFunction Evil()", {}));
}

TEST(PapyrusQuestFragmentSource, WritesTerminalAndPerkFragmentsWithoutKmyQuest) {
  using fo4::papyrus::RecordFragmentKind;
  using fo4::papyrus::isManagedRecordFragmentSource;
  using fo4::papyrus::perkFragmentFunction;
  using fo4::papyrus::terminalFragmentFunction;
  using fo4::papyrus::updateRecordFragmentSource;
  EXPECT_EQ(terminalFragmentFunction(3), "Fragment_Terminal_03");
  EXPECT_EQ(terminalFragmentFunction(120), "Fragment_Terminal_120");
  EXPECT_EQ(perkFragmentFunction(0), "Fragment_Entry_00");
  const auto terminal = updateRecordFragmentSource(RecordFragmentKind::Terminal, {}, "TERM_Test_00000800",
                                                   terminalFragmentFunction(3), "akTerminalRef.Lock()", {});
  ASSERT_TRUE(terminal) << terminal.error();
  EXPECT_TRUE(isManagedRecordFragmentSource(RecordFragmentKind::Terminal, *terminal));
  EXPECT_FALSE(isManagedRecordFragmentSource(RecordFragmentKind::Perk, *terminal));
  EXPECT_TRUE(contains(*terminal, "Scriptname TERM_Test_00000800 Extends Terminal Hidden Const\n"));
  EXPECT_TRUE(contains(*terminal, "Function Fragment_Terminal_03(ObjectReference akTerminalRef)\n    akTerminalRef.Lock()\nEndFunction\n"));
  const auto perk = updateRecordFragmentSource(RecordFragmentKind::Perk, {}, "PRKF_Test_00000900",
                                               perkFragmentFunction(1), "akActor.AddItem(akTargetRef)", {});
  ASSERT_TRUE(perk) << perk.error();
  EXPECT_TRUE(contains(*perk, "Scriptname PRKF_Test_00000900 Extends Perk Hidden Const\n"));
  EXPECT_TRUE(contains(*perk, "Function Fragment_Entry_01(ObjectReference akTargetRef, Actor akActor)\n"));
  EXPECT_FALSE(updateRecordFragmentSource(RecordFragmentKind::Terminal, {}, "TERM_Test", "Fragment_Terminal_01",
                                          "akTerminalRef.Lock()", std::string("MyQuest")));
  EXPECT_FALSE(updateRecordFragmentSource(RecordFragmentKind::Perk, *terminal, "TERM_Test_00000800",
                                          "Fragment_Entry_00", "akActor.Kill()", {}));
}
} // namespace test_papyrus_quest_fragment_source
