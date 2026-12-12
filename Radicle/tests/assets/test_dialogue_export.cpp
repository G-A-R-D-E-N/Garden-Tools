#include "dialogue_writer_fixture.hpp"
#include "fo4/audio/dialogue_export.hpp"
#include "fo4/plugin_core/record_edit.hpp"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

using namespace fo4::test::dialogue;
using fo4::forms::DialogueExportOptions;
using fo4::forms::DialogueExportRow;

fo4::Plugin plugin_with_voice() {
  auto plugin = read(build());
  auto location = fo4::detail::find_mutable_location(plugin, key(k_npc));
  EXPECT_TRUE(location.has_value());
  location->record().subrecords.push_back(fo4::Subrecord{sig("VTCK"), words({k_misc}), false});
  fo4::detail::mark_record_modified(plugin, location->record());
  return plugin;
}

std::vector<DialogueExportRow> export_rows(const SavedEnvironment& saved, DialogueExportOptions options = {}) {
  return fo4::forms::collect_dialogue_export(saved.env(), 0, std::nullopt, options);
}

std::string text_of_record(const fo4::Plugin& plugin, std::uint32_t id, const char* name, std::size_t index) {
  const auto data = payloads(plugin, id, name);
  if (index >= data.size()) return "<none>";
  std::string out(reinterpret_cast<const char*>(data[index].data()), data[index].size());
  if (!out.empty() && out.back() == '\0') out.pop_back();
  return out;
}

}  // namespace

TEST(DialogueExport, CollectsOneRowPerResponseInTheCkLayout) {
  SavedEnvironment saved(read(build()));
  const auto rows = export_rows(saved);
  ASSERT_EQ(rows.size(), 2u);
  const auto& first = rows[0];
  EXPECT_EQ(first.quest, "Quest");
  EXPECT_EQ(first.branch, "DLBR");
  EXPECT_EQ(first.topic, "Topic");
  EXPECT_EQ(first.topic_text, "Hello");
  EXPECT_EQ(first.category, "Scene");
  EXPECT_EQ(first.type, "Scene");
  EXPECT_EQ(first.subtype, "SCEN");
  EXPECT_EQ(first.topic_info, "FormID 00000802");
  EXPECT_EQ(first.response_index, "1");
  EXPECT_EQ(first.filename, "00000802_1");
  EXPECT_EQ(first.response_text, "Line one");
  EXPECT_EQ(first.prompt, "Prompt");
  EXPECT_EQ(first.emotion, "KYWD");
  EXPECT_EQ(first.speaker, "NPC_");
  EXPECT_EQ(first.file_found, "Voice type unknown");
  EXPECT_EQ(rows[1].response_text, "Line two");
  EXPECT_EQ(rows[1].script_notes, "note");
  EXPECT_EQ(rows[1].emotion, "");
}

TEST(DialogueExport, ReportsVoiceFilesFoundAndMissing) {
  SavedEnvironment saved(plugin_with_voice());
  DialogueExportOptions options;
  options.file_exists = [](std::string_view path) { return path == "Sound\\Voice\\Dlg.esp\\MISC\\00000802_1.fuz"; };
  const auto rows = export_rows(saved, options);
  ASSERT_EQ(rows.size(), 2u);
  EXPECT_EQ(rows[0].voice_type, "MISC");
  EXPECT_EQ(rows[0].fuz_path, "Sound\\Voice\\Dlg.esp\\MISC\\00000802_1.fuz");
  EXPECT_EQ(rows[0].full_path, "Data\\Sound\\Voice\\Dlg.esp\\MISC\\00000802_1.fuz");
  EXPECT_TRUE(rows[0].fuz_found);
  EXPECT_EQ(rows[0].file_found, "File Found");
  EXPECT_FALSE(rows[1].fuz_found);
  EXPECT_EQ(rows[1].file_found, "File Not Found");
  EXPECT_EQ(rows[1].wav_path, "Sound\\Voice\\Dlg.esp\\MISC\\00000802_2.wav");
}

TEST(DialogueExport, QuestFilterSelectsOnlyThatQuest) {
  SavedEnvironment saved(read(build()));
  EXPECT_EQ(fo4::forms::collect_dialogue_export(saved.env(), 0, key(k_quest), {}).size(), 2u);
  EXPECT_TRUE(fo4::forms::collect_dialogue_export(saved.env(), 0, key(k_topic), {}).empty());
}

TEST(DialogueExport, TsvHasTheCkHeaderAndQuotesAwkwardCells) {
  DialogueExportRow row;
  row.response_text = "a\tb \"quoted\"\nline";
  const auto text = fo4::forms::format_dialogue_export(std::vector<DialogueExportRow>{row});
  EXPECT_EQ(text.rfind("LINE ID\tSPEAKER\tNPCID\tGetIsID\tRACE\tVOICE TYPE\tQUEST\tBRANCH\tCATEGORY\tTYPE\tSUBTYPE\tTOPIC\t"
                       "TOPICINFO\tRESPONSE INDEX\tFILENAME\tFULL PATH\tFILE FOUND\tMODIFIED SINCE FILE CREATION\t"
                       "TOPIC TEXT\tPROMPT\tRESPONSE TEXT\tEMOTION\tPOSTPROCESS\tSCRIPT NOTES\n", 0), 0u);
  EXPECT_NE(text.find("\"a\tb \"\"quoted\"\"\nline\""), std::string::npos);
}

TEST(DialogueExport, ParseReadsBackWhatFormatWrote) {
  DialogueExportRow row;
  row.topic_info = "FormID 00000802";
  row.response_index = "2";
  row.response_text = "multi\nline, \"quoted\"\ttabbed";
  row.prompt = "Prompt";
  row.script_notes = "note";
  const auto table = fo4::forms::parse_dialogue_export(fo4::forms::format_dialogue_export(std::vector<DialogueExportRow>{row}));
  EXPECT_TRUE(table.errors.empty());
  ASSERT_EQ(table.rows.size(), 1u);
  EXPECT_EQ(table.rows[0].topic_info, "FormID 00000802");
  EXPECT_EQ(table.rows[0].response_index, "2");
  EXPECT_EQ(table.rows[0].response_text, row.response_text);
  EXPECT_EQ(table.rows[0].prompt, "Prompt");
  EXPECT_EQ(table.rows[0].script_notes, "note");
}

TEST(DialogueExport, ParseNeedsTheKeyColumnsAndAcceptsCrlfAndReorderedColumns) {
  EXPECT_FALSE(fo4::forms::parse_dialogue_export("TOPIC\tPROMPT\r\nx\ty\r\n").errors.empty());
  EXPECT_FALSE(fo4::forms::parse_dialogue_export("").errors.empty());
  const auto table = fo4::forms::parse_dialogue_export("response text\tresponse index\ttopicinfo\r\nHi\t1\tFormID 00000802\r\n\r\n");
  EXPECT_TRUE(table.errors.empty());
  ASSERT_EQ(table.rows.size(), 1u);
  EXPECT_EQ(table.rows[0].response_text, "Hi");
  EXPECT_EQ(table.rows[0].line, 2u);
  EXPECT_FALSE(table.rows[0].prompt.has_value());
}

TEST(DialogueImport, RewritesOnlyTextNotesAndPrompt) {
  auto plugin = read(build());
  const auto before_trda = payloads(plugin, k_info, "TRDA");
  const auto before_hash = payloads(plugin, k_info, "NAM9");
  const auto table = fo4::forms::parse_dialogue_export(
      "TOPICINFO\tRESPONSE INDEX\tPROMPT\tRESPONSE TEXT\tSCRIPT NOTES\n"
      "FormID 00000802\t1\tNew prompt\tNew line one\tfresh\n"
      "FormID 00000802\t2\tNew prompt\tLine two\tnote\n");
  const auto preview = fo4::forms::apply_dialogue_import(plugin, table, false);
  EXPECT_EQ(preview.applied, 1u);
  EXPECT_EQ(preview.unchanged, 1u);
  EXPECT_EQ(text_of_record(plugin, k_info, "NAM1", 0), "Line one");

  const auto report = fo4::forms::apply_dialogue_import(plugin, table, true);
  EXPECT_TRUE(report.issues.empty());
  EXPECT_EQ(report.applied, 1u);
  EXPECT_EQ(text_of_record(plugin, k_info, "NAM1", 0), "New line one");
  EXPECT_EQ(text_of_record(plugin, k_info, "NAM2", 0), "fresh");
  EXPECT_EQ(text_of_record(plugin, k_info, "NAM1", 1), "Line two");
  EXPECT_EQ(text_of_record(plugin, k_info, "RNAM", 0), "New prompt");
  EXPECT_EQ(payloads(plugin, k_info, "TRDA"), before_trda);
  EXPECT_EQ(payloads(plugin, k_info, "NAM9"), before_hash);
  const auto reloaded = reload(plugin);
  EXPECT_EQ(text_of_record(reloaded, k_info, "NAM1", 0), "New line one");
}

TEST(DialogueImport, APromptEditIsKeptWhenASiblingRowCarriesTheOldPrompt) {
  auto plugin = read(build());
  const auto report = fo4::forms::apply_dialogue_import(plugin, fo4::forms::parse_dialogue_export(
      "TOPICINFO\tRESPONSE INDEX\tPROMPT\n"
      "FormID 00000802\t1\tNew prompt\n"
      "FormID 00000802\t2\tPrompt\n"), true);
  EXPECT_TRUE(report.issues.empty());
  EXPECT_EQ(text_of_record(plugin, k_info, "RNAM", 0), "New prompt");

  auto conflicted = read(build());
  const auto clash = fo4::forms::apply_dialogue_import(conflicted, fo4::forms::parse_dialogue_export(
      "TOPICINFO\tRESPONSE INDEX\tPROMPT\n"
      "FormID 00000802\t1\tNew prompt\n"
      "FormID 00000802\t2\tOther prompt\n"), true);
  ASSERT_EQ(clash.issues.size(), 1u);
  EXPECT_EQ(clash.issues[0].line, 3u);
  EXPECT_EQ(text_of_record(conflicted, k_info, "RNAM", 0), "New prompt");
}

TEST(DialogueImport, ExportThenImportOfAnUntouchedFileChangesNothing) {
  SavedEnvironment saved(read(build()));
  const auto text = fo4::forms::format_dialogue_export(export_rows(saved));
  auto plugin = read(build());
  const auto before = fo4::write_plugin(plugin);
  const auto report = fo4::forms::apply_dialogue_import(plugin, fo4::forms::parse_dialogue_export(text), true);
  EXPECT_TRUE(report.issues.empty());
  EXPECT_EQ(report.applied, 0u);
  EXPECT_EQ(report.unchanged, 2u);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}

TEST(DialogueImport, SkipsAndReportsRowsItCannotApply) {
  auto plugin = read(build());
  const auto table = fo4::forms::parse_dialogue_export(
      "TOPICINFO\tRESPONSE INDEX\tRESPONSE TEXT\n"
      "FormID 00000802\t9\tx\n"
      "FormID 00000999\t1\tx\n"
      "FormID 00000802\t1\tsmile \xE2\x98\xBA\n"
      "nonsense\t1\tx\n");
  const auto report = fo4::forms::apply_dialogue_import(plugin, table, true);
  EXPECT_EQ(report.applied, 0u);
  ASSERT_EQ(report.issues.size(), 4u);
  EXPECT_EQ(report.issues[0].line, 2u);
  EXPECT_EQ(text_of_record(plugin, k_info, "NAM1", 0), "Line one");
}

TEST(DialogueImport, RefusesEveryRowOfALocalizedPlugin) {
  auto plugin = read(build(true));
  const auto table = fo4::forms::parse_dialogue_export("TOPICINFO\tRESPONSE INDEX\tRESPONSE TEXT\nFormID 00000802\t1\tx\n");
  const auto report = fo4::forms::apply_dialogue_import(plugin, table, true);
  EXPECT_EQ(report.applied, 0u);
  ASSERT_EQ(report.issues.size(), 1u);
}
