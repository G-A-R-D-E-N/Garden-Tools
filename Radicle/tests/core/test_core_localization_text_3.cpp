#include "core_test_common.hpp"
#include "fo4/localization/translation.hpp"
#include "fo4/localization/strings.hpp"
#include "temp_data_dir.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_quest.h"
#include "quest_structure_fixture.hpp"
#include <system_error>
namespace sec_test_translation {
namespace {
namespace tr = fo4::translation;

TEST(TranslationPage, CountsFiltersPagesAndExports) {
  std::vector<tr::TextEntry> source(3);
  std::vector<tr::TextEntry> target(3);
  const char* texts[] = {"Sword", "Axe", "Bow"};
  for (std::size_t i = 0; i < source.size(); ++i) {
    source[i].key = "k" + std::to_string(i);
    source[i].text = texts[i];
    target[i] = source[i];
  }
  target[0].text = "Epee";
  const tr::PageQuery query{"A.esp", "en", "fr", "", "untranslated", "csv", 1, 1};
  const auto page = tr::page_to_json(source, target, true, query);
  EXPECT_NE(page.find(R"("counts":{"all":3,"translated":1,"untranslated":2})"), std::string::npos);
  EXPECT_NE(page.find(R"("total":2)"), std::string::npos);
  EXPECT_NE(page.find(R"("key":"k2")"), std::string::npos);
  EXPECT_EQ(page.find(R"("key":"k1")"), std::string::npos);
  EXPECT_NE(page.find(R"("export":)"), std::string::npos);
  EXPECT_THROW(tr::page_to_json(source, target, true, {"A.esp", "en", "fr", "", "bad", "", 0, 200}), std::invalid_argument);
}
using fo4::localization::LocalizationTables;
using fo4::localization::LocalizedStringTable;
using fo4::localization::StringTableKind;
using fo4::test::zstr;
constexpr auto k_race_full = "000800:Patch.esp|RACE|FULL|0";
constexpr auto k_race_desc = "000800:Patch.esp|RACE|DESC|0";
constexpr auto k_quest_log_0 = "000801:Patch.esp|QUST|CNAM|0";
constexpr auto k_quest_log_1 = "000801:Patch.esp|QUST|CNAM|1";
constexpr auto k_info_nam1_0 = "000803:Patch.esp|INFO|NAM1|0";
constexpr auto k_info_nam1_1 = "000803:Patch.esp|INFO|NAM1|1";
constexpr auto k_info_rnam = "000803:Patch.esp|INFO|RNAM|0";
std::vector<std::byte> words(std::uint32_t value) {
  std::vector<std::byte> out(4);
  std::memcpy(out.data(), &value, 4);
  return out;
}
std::size_t child_group(fo4::test::ByteWriter& out, std::uint32_t parent, std::int32_t type) {
  const auto at = fo4::test::begin_group(out, "QUST", type);
  out.patch_u32(at + 8, parent);
  return at;
}
std::vector<std::byte> field(bool localized, std::string_view text, std::uint32_t id) {
  return localized ? words(id) : zstr(text);
}
std::vector<std::byte> build(bool localized, std::uint32_t second_response_id = 2, bool extra_subrecord = false) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", localized ? 0x80u : 0u, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto races = fo4::test::begin_group(out, "RACE", 0);
  const auto race = fo4::test::begin_record(out, "RACE", 0, 0x800);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleRace"));
  if (extra_subrecord) fo4::test::write_subrecord(out, "ZZZZ", zstr("unrelated"));
  fo4::test::write_subrecord(out, "FULL", field(localized, "Race name", 1));
  fo4::test::write_subrecord(out, "DESC", field(localized, "Race description", 1));
  fo4::test::end_record(out, race);
  fo4::test::end_group(out, races);
  const auto quests = fo4::test::begin_group(out, "QUST", 0);
  const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x801);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleQuest"));
  fo4::test::write_subrecord(out, "CNAM", field(localized, "Log one", 2));
  fo4::test::write_subrecord(out, "CNAM", field(localized, "Log two", 3));
  fo4::test::end_record(out, quest);
  const auto topics = child_group(out, 0x801, 10);
  const auto topic = fo4::test::begin_record(out, "DIAL", 0, 0x802);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleTopic"));
  fo4::test::end_record(out, topic);
  const auto infos = child_group(out, 0x802, 7);
  const auto info = fo4::test::begin_record(out, "INFO", 0, 0x803);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleInfo"));
  fo4::test::write_subrecord(out, "NAM1", field(localized, "Hello there", 1));
  fo4::test::write_subrecord(out, "NAM1", field(localized, "Goodbye", second_response_id));
  fo4::test::write_subrecord(out, "RNAM", field(localized, "Prompt", 2));
  fo4::test::end_record(out, info);
  fo4::test::end_group(out, infos);
  fo4::test::end_group(out, topics);
  fo4::test::end_group(out, quests);
  return out.bytes;
}
fo4::Plugin read(bool localized, std::uint32_t second_response_id = 2, bool extra_subrecord = false) {
  return fo4::read_plugin(build(localized, second_response_id, extra_subrecord), "Patch.esp");
}
void put(LocalizedStringTable& table, std::uint32_t id, std::string_view text) {
  fo4::localization::insert_string(table, id, text);
}
LocalizationTables english() {
  LocalizationTables tables;
  put(tables.strings, 1, "Race name");
  put(tables.strings, 2, "Prompt");
  put(tables.dlstrings, 1, "Race description");
  put(tables.dlstrings, 2, "Log one");
  put(tables.dlstrings, 3, "Log two");
  put(tables.ilstrings, 1, "Hello there");
  put(tables.ilstrings, 2, "Goodbye");
  return tables;
}
LocalizationTables french() {
  LocalizationTables tables;
  put(tables.strings, 1, "Nom de race");
  put(tables.strings, 2, "Invite");
  put(tables.dlstrings, 1, "Description de la race");
  put(tables.ilstrings, 1, "Bonjour");
  return tables;
}
std::string text_of(const LocalizedStringTable& table, std::uint32_t id) {
  const auto* entry = fo4::localization::find_string(table, id);
  if (entry == nullptr) return "<missing>";
  std::string out;
  for (const auto byte : entry->text) out.push_back(static_cast<char>(std::to_integer<std::uint8_t>(byte)));
  return out;
}
const tr::TextEntry* find(const std::vector<tr::TextEntry>& entries, std::string_view key) {
  for (const auto& entry : entries) {
    if (entry.key == key) return &entry;
  }
  return nullptr;
}
tr::TranslationRow row(std::string_view key, std::string_view source, std::string_view target) {
  return tr::TranslationRow{std::string(key), std::string(source), std::string(target), {}};
}
std::vector<std::string> keys_of(const std::vector<tr::TextEntry>& entries) {
  std::vector<std::string> out;
  for (const auto& entry : entries) out.push_back(entry.key);
  return out;
}
}  // namespace
// Detects: a collector that drops repeated same-signature subrecords (INFO responses, QUST log entries) or keys them by position in the record, so a key changes when an unrelated subrecord is inserted.; that must not happen.
TEST(Translation, CollectKeysCountSameSignatureSubrecordsAndSurviveUnrelatedEdits) {
  const auto entries = tr::collect_translatable(read(false));
  ASSERT_EQ(entries.size(), 7u);
  for (const auto key : {k_race_full, k_race_desc, k_quest_log_0, k_quest_log_1, k_info_nam1_0, k_info_nam1_1,
                         k_info_rnam}) {
    EXPECT_NE(find(entries, key), nullptr) << key;
  }
  EXPECT_EQ(find(entries, k_info_nam1_1)->text, "Goodbye");
  EXPECT_EQ(find(entries, k_info_nam1_1)->index, 1u);
  EXPECT_EQ(find(entries, k_race_full)->editor_id, "RadicleRace");
  EXPECT_FALSE(find(entries, k_race_full)->string_id.has_value());
  EXPECT_EQ(keys_of(tr::collect_translatable(read(false, 2, true))), keys_of(entries));
}
// Detects: classifying a field by payload size instead of the TES4 flag, an unresolved ID or ID 0 failing the whole collect, or the collector opening a sidecar to guess a language.; that must not happen.
TEST(Translation, CollectLocalizedResolvesThroughSuppliedTablesAndReportsRowStates) {
  const auto plugin = read(true);
  const auto tables = english();
  const auto resolved = tr::collect_translatable(plugin, &tables);
  ASSERT_EQ(resolved.size(), 7u);
  EXPECT_EQ(find(resolved, k_race_full)->text, "Race name");
  EXPECT_EQ(find(resolved, k_race_full)->string_id.value(), 1u);
  EXPECT_EQ(find(resolved, k_race_full)->kind, StringTableKind::strings);
  EXPECT_EQ(find(resolved, k_race_desc)->kind, StringTableKind::dlstrings);
  EXPECT_EQ(find(resolved, k_info_nam1_0)->kind, StringTableKind::ilstrings);
  EXPECT_EQ(find(resolved, k_info_rnam)->kind, StringTableKind::strings);
  EXPECT_EQ(find(resolved, k_info_nam1_1)->text, "Goodbye");
  for (const auto& entry : tr::collect_translatable(plugin, nullptr)) {
    EXPECT_EQ(entry.state, tr::TextState::unresolved_id) << entry.key;
  }
  LocalizationTables partial = english();
  fo4::localization::remove_string(partial.ilstrings, 2);
  EXPECT_EQ(find(tr::collect_translatable(plugin, &partial), k_info_nam1_1)->state, tr::TextState::unresolved_id);
  EXPECT_EQ(find(tr::collect_translatable(plugin, &partial), k_info_nam1_0)->state, tr::TextState::ok);
}
// Detects: apply writing a stale row over newer text, a conflict or blank row leaking into the plugin, a changed record not being re-serialised (the edit lost on write), or untouched records changing.; that must not happen.
TEST(Translation, ApplyInlineRoundTripsThroughWriteAndRead) {
  auto plugin = read(false);
  const std::vector<tr::TranslationRow> rows{
      row(k_race_full, "Race name", "Nom de race \xC3\xA9"),
      row(k_info_nam1_0, "Hello there", "Bonjour"),
      row(k_info_nam1_1, "Something else", "Au revoir"),
      row("000999:Patch.esp|RACE|FULL|0", "", "x"),
      row(k_info_rnam, "Prompt", ""),
      row(k_race_desc, "Race description", "Race description"),
  };
  const auto result = tr::apply_inline(plugin, rows, "en");
  ASSERT_EQ(result.outcomes.size(), rows.size());
  EXPECT_EQ(result.outcomes[0], tr::RowStatus::applied);
  EXPECT_EQ(result.outcomes[1], tr::RowStatus::applied);
  EXPECT_EQ(result.outcomes[2], tr::RowStatus::stale);
  EXPECT_EQ(result.outcomes[3], tr::RowStatus::unknown_key);
  EXPECT_EQ(result.outcomes[4], tr::RowStatus::empty_target);
  EXPECT_EQ(result.outcomes[5], tr::RowStatus::unchanged);
  EXPECT_EQ(result.applied, 2u);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto entries = tr::collect_translatable(reread);
  EXPECT_EQ(find(entries, k_race_full)->text, "Nom de race \xC3\xA9");
  EXPECT_EQ(find(entries, k_info_nam1_0)->text, "Bonjour");
  EXPECT_EQ(find(entries, k_info_nam1_1)->text, "Goodbye");
  EXPECT_EQ(find(entries, k_info_rnam)->text, "Prompt");
  EXPECT_EQ(find(entries, k_race_desc)->text, "Race description");
  EXPECT_EQ(find(entries, k_quest_log_0)->text, "Log one");
}
// Detects: a batch with the same key listed twice and different targets silently keeping the last one.; that must not happen.
TEST(Translation, ApplyInlineReportsTheSameKeyWithTwoTargetsAsConflict) {
  auto plugin = read(false);
  const std::vector<tr::TranslationRow> rows{
      row(k_race_full, "", "Un"),
      row(k_race_full, "", "Deux"),
      row(k_info_rnam, "", "Invite"),
      row(k_info_rnam, "", "Invite"),
  };
  const auto result = tr::apply_inline(plugin, rows, "en");
  EXPECT_EQ(result.outcomes[0], tr::RowStatus::conflict);
  EXPECT_EQ(result.outcomes[1], tr::RowStatus::conflict);
  EXPECT_EQ(result.outcomes[2], tr::RowStatus::applied);
  EXPECT_EQ(result.outcomes[3], tr::RowStatus::unchanged);
  EXPECT_EQ(find(tr::collect_translatable(plugin), k_race_full)->text, "Race name");
  EXPECT_EQ(find(tr::collect_translatable(plugin), k_info_rnam)->text, "Invite");
}
// Detects: a text that cannot be stored (NUL byte, invalid UTF-8) being written, and apply_inline running on a localized plugin, where a four-byte payload is a string ID and not text.; that must not happen.
TEST(Translation, ApplyInlineRefusesUnstorableTextAndLocalizedPlugins) {
  auto plugin = read(false);
  const std::vector<tr::TranslationRow> rows{row(k_race_full, "", std::string("a\0b", 3)), row(k_info_rnam, "", "\xFF\xFE")};
  const auto result = tr::apply_inline(plugin, rows, "en");
  EXPECT_EQ(result.outcomes[0], tr::RowStatus::not_encodable);
  EXPECT_EQ(result.outcomes[1], tr::RowStatus::not_encodable);
  EXPECT_EQ(result.applied, 0u);
  auto localized = read(true);
  EXPECT_THROW(tr::apply_inline(localized, rows, "en"), std::invalid_argument);
}
// Detects: translated tables that drop an ID the plugin still references (a blank string in game), a translation allocating new IDs, the source tables being modified, or the written files not reading back.; that must not happen.
TEST(Translation, ApplyToTablesKeepsEveryReferencedIdAndRoundTripsThroughFiles) {
  const auto plugin = read(true);
  const auto source = english();
  const auto before = fo4::localization::write_string_table(source.strings);
  const std::vector<tr::TranslationRow> rows{
      row(k_race_full, "Race name", "Nom de la race"),
      row(k_info_nam1_1, "Goodbye", "Au revoir"),
      row(k_quest_log_0, "Wrong source", "Journal un"),
  };
  const auto result = tr::apply_to_tables(plugin, source, french(), rows, "fr", true);
  EXPECT_EQ(result.outcomes[0], tr::RowStatus::applied);
  EXPECT_EQ(result.outcomes[1], tr::RowStatus::applied);
  EXPECT_EQ(result.outcomes[2], tr::RowStatus::stale);
  EXPECT_EQ(result.applied, 2u);
  EXPECT_EQ(text_of(result.tables.strings, 1), "Nom de la race");
  EXPECT_EQ(text_of(result.tables.strings, 2), "Invite");
  EXPECT_EQ(text_of(result.tables.ilstrings, 1), "Bonjour");
  EXPECT_EQ(text_of(result.tables.ilstrings, 2), "Au revoir");
  EXPECT_EQ(text_of(result.tables.dlstrings, 1), "Description de la race");
  EXPECT_EQ(text_of(result.tables.dlstrings, 2), "Log one");
  EXPECT_EQ(text_of(result.tables.dlstrings, 3), "Log two");
  EXPECT_EQ(result.filled, 2u);
  EXPECT_EQ(result.tables.strings.entries.size(), 2u);
  EXPECT_EQ(fo4::localization::write_string_table(source.strings), before);
  const fo4::test::TempDataDir dir;
  fo4::localization::write_localization_tables(result.tables, "Patch.esp", "fr", dir.path());
  const auto reread = fo4::localization::read_string_table_file(dir.path() / "Strings" / "Patch_fr.ILSTRINGS",
                                                                StringTableKind::ilstrings);
  EXPECT_EQ(text_of(reread, 2), "Au revoir");
  const auto entries = tr::collect_translatable(plugin, &result.tables);
  EXPECT_EQ(find(entries, k_info_nam1_1)->text, "Au revoir");
}
// Detects: untranslated IDs being copied when the caller asked not to fill, and an unchanged table reporting a change.; that must not happen.
TEST(Translation, ApplyToTablesWithoutFillLeavesUntranslatedIdsOut) {
  const auto plugin = read(true);
  const auto source = english();
  const std::vector<tr::TranslationRow> rows{row(k_race_full, "", "Nom de race")};
  const auto result = tr::apply_to_tables(plugin, source, LocalizationTables{}, rows, "fr", false);
  EXPECT_EQ(result.filled, 0u);
  EXPECT_EQ(result.tables.strings.entries.size(), 1u);
  EXPECT_TRUE(result.tables.dlstrings.entries.empty());
  EXPECT_TRUE(result.changed[static_cast<std::size_t>(StringTableKind::strings)]);
  EXPECT_FALSE(result.changed[static_cast<std::size_t>(StringTableKind::dlstrings)]);
  const auto again = tr::apply_to_tables(plugin, source, result.tables, rows, "fr", false);
  EXPECT_EQ(again.outcomes[0], tr::RowStatus::unchanged);
  EXPECT_FALSE(again.changed[static_cast<std::size_t>(StringTableKind::strings)]);
}
// Detects: two records that share one string ID but carry different translations silently overwriting each other.; that must not happen.
TEST(Translation, ApplyToTablesReportsSharedIdWithDifferentTargetsAsConflict) {
  const auto plugin = read(true, 1);
  const auto source = english();
  const std::vector<tr::TranslationRow> rows{
      row(k_info_nam1_0, "", "Bonjour"),
      row(k_info_nam1_1, "", "Salut"),
      row(k_race_full, "", "Nom de race"),
  };
  const auto result = tr::apply_to_tables(plugin, source, LocalizationTables{}, rows, "fr", false);
  EXPECT_EQ(result.outcomes[0], tr::RowStatus::conflict);
  EXPECT_EQ(result.outcomes[1], tr::RowStatus::conflict);
  EXPECT_EQ(result.outcomes[2], tr::RowStatus::applied);
  EXPECT_EQ(text_of(result.tables.ilstrings, 1), "<missing>");
  const std::vector<tr::TranslationRow> agreeing{row(k_info_nam1_0, "", "Bonjour"), row(k_info_nam1_1, "", "Bonjour")};
  const auto agreed = tr::apply_to_tables(plugin, source, LocalizationTables{}, agreeing, "fr", false);
  EXPECT_EQ(text_of(agreed.tables.ilstrings, 1), "Bonjour");
  EXPECT_EQ(agreed.applied, 1u);
}
TEST(Translation, ApplyToTablesRefusesAPluginThatIsNotLocalized) {
  const auto plugin = read(false);
  EXPECT_THROW(tr::apply_to_tables(plugin, english(), LocalizationTables{}, {}, "fr", true), std::invalid_argument);
}
// Detects: a dictionary that records untranslated (identical) pairs, picks the target of a repeated source by map order instead of frequency, or does not find a source that differs only by case.; that must not happen.
TEST(Translation, DictionaryJoinsOnKeyPicksTheMostFrequentTargetAndFindsFoldedText) {
  const auto plugin = read(true, 1);
  const auto en = english();
  LocalizationTables fr = french();
  put(fr.dlstrings, 2, "Log one");
  auto source_entries = tr::collect_translatable(plugin, &en);
  auto target_entries = tr::collect_translatable(plugin, &fr);
  const auto dictionary = tr::build_dictionary(source_entries, target_entries);
  ASSERT_NE(dictionary.find("Race name"), nullptr);
  EXPECT_EQ(dictionary.find("Race name")->target, "Nom de race");
  EXPECT_EQ(dictionary.find("race NAME")->target, "Nom de race");
  EXPECT_EQ(dictionary.find("Hello there")->target, "Bonjour");
  EXPECT_EQ(dictionary.find("Hello there")->count, 2u);
  ASSERT_NE(dictionary.find("Race description"), nullptr);
  EXPECT_EQ(dictionary.find("Race description")->target, "Description de la race");
  EXPECT_EQ(dictionary.find("Log one"), nullptr);
  EXPECT_EQ(dictionary.find("Log two"), nullptr);
  EXPECT_EQ(dictionary.find("Not in the table"), nullptr);
  std::vector<tr::TextEntry> two_sources(2), two_targets(2);
  for (std::size_t i = 0; i < 2; ++i) {
    two_sources[i].key = two_targets[i].key = "k" + std::to_string(i);
    two_sources[i].text = "Door";
  }
  two_targets[0].text = "Porte";
  two_targets[1].text = "Huis";
  const auto tie = tr::build_dictionary(two_sources, two_targets);
  EXPECT_EQ(tie.find("Door")->target, "Huis");
  EXPECT_EQ(tie.find("Door")->variants, 2u);
}
// Detects: CSV that loses a multi-line or quoted value (book and terminal text), and a reader that accepts a file whose quote never closes.; that must not happen.
TEST(Translation, CsvRoundTripsCommasQuotesAndNewlines) {
  const std::vector<tr::TranslationRow> rows{
      {k_race_full, "Line one,\nline \"two\"\r\nline three", "Ligne un,\nligne \"deux\"", "translated"},
      {k_race_desc, "Plain", "", "untranslated"},
  };
  const auto csv = tr::rows_to_csv(rows);
  const auto back = tr::rows_from_csv(csv);
  ASSERT_EQ(back.size(), 2u);
  EXPECT_EQ(back[0].key, rows[0].key);
  EXPECT_EQ(back[0].source, rows[0].source);
  EXPECT_EQ(back[0].target, rows[0].target);
  EXPECT_EQ(back[0].status, "translated");
  EXPECT_EQ(back[1].target, "");
  const auto bom = tr::rows_from_csv(std::string("\xEF\xBB\xBF") + "target,key\n\"x\",k\n");
  ASSERT_EQ(bom.size(), 1u);
  EXPECT_EQ(bom[0].key, "k");
  EXPECT_EQ(bom[0].target, "x");
  EXPECT_THROW(tr::rows_from_csv("key,source,target,status\r\nk,\"open,x,\r\n"), std::invalid_argument);
  EXPECT_THROW(tr::rows_from_csv("key,source\r\nk,x\r\n"), std::invalid_argument);
}
TEST(Translation, JsonDocumentRoundTripsAndRejectsMalformedInput) {
  tr::Document document;
  document.plugin = "Patch.esp";
  document.source_language = "en";
  document.target_language = "fr";
  document.rows = {{k_race_full, "Two\nlines", "Deux\nlignes", "translated"}, {k_race_desc, "A", "", "untranslated"}};
  const auto back = tr::document_from_json(tr::document_to_json(document));
  EXPECT_EQ(back.plugin, "Patch.esp");
  EXPECT_EQ(back.source_language, "en");
  EXPECT_EQ(back.target_language, "fr");
  ASSERT_EQ(back.rows.size(), 2u);
  EXPECT_EQ(back.rows[0].source, "Two\nlines");
  EXPECT_EQ(back.rows[0].target, "Deux\nlignes");
  EXPECT_EQ(back.rows[1].status, "untranslated");
  EXPECT_THROW(tr::document_from_json("not json"), std::invalid_argument);
  EXPECT_THROW(tr::document_from_json("{\"rows\":[{\"target\":\"x\"}]}"), std::invalid_argument);
  EXPECT_THROW(tr::document_from_json("{\"format\":\"other\",\"rows\":[]}"), std::invalid_argument);
}
constexpr std::string_view k_mcm =
    "{\"modName\":\"Test Mod\",\"displayName\":\"Test\",\"content\":[{\"text\":\"Enable\",\"type\":\"switcher\","
    "\"id\":\"bEnable\",\"help\":\"Turns it on\"},{\"text\":\"$Keyed\",\"type\":\"text\",\"valueOptions\":{\"value\":\"Default\"}},"
    "{\"text\":\"Mode\",\"type\":\"dropdown\",\"valueOptions\":{\"options\":[\"Low\",\"High\"],"
    "\"shortNames\":[\"L\",\"H\"],\"min\":0}},"
    "{\"text\":\"Speed\",\"type\":\"slider\",\"valueOptions\":{\"min\":0,\"formatString\":\"{1} units\"}}],"
    "\"pages\":[{\"pageDisplayName\":\"Page\",\"content\":[{\"text\":\"Slash/Tilde~\",\"type\":\"text\"}]}]}";
// Detects: MCM translation touching ids, types or `$` translation keys, or losing key order on write-back.; that must not happen.
TEST(Translation, McmCollectsDisplayTextOnlyAndApplyKeepsKeyOrder) {
  const auto texts = tr::collect_mcm_texts(k_mcm);
  std::vector<std::string> pointers;
  for (const auto& text : texts) pointers.push_back(text.pointer);
  const std::vector<std::string> expected{"/modName", "/displayName", "/content/0/text", "/content/0/help",
                                          "/content/2/text", "/content/2/valueOptions/options/0",
                                          "/content/2/valueOptions/options/1", "/content/2/valueOptions/shortNames/0",
                                          "/content/2/valueOptions/shortNames/1", "/content/3/text",
                                          "/content/3/valueOptions/formatString", "/pages/0/pageDisplayName",
                                          "/pages/0/content/0/text"};
  EXPECT_EQ(pointers, expected);
  const std::vector<tr::TranslationRow> rows{
      row("/content/0/text", "Enable", "Activer"),
      row("/content/2/valueOptions/options/1", "High", "Haut"),
      row("/content/0/id", "", "pwned"),
      row("/content/1/text", "$Keyed", "x"),
      row("/pages/0/pageDisplayName", "Old", "Ancien"),
  };
  const auto result = tr::apply_mcm_translations(k_mcm, rows);
  EXPECT_EQ(result.outcomes[0], tr::RowStatus::applied);
  EXPECT_EQ(result.outcomes[1], tr::RowStatus::applied);
  EXPECT_EQ(result.outcomes[2], tr::RowStatus::unknown_key);
  EXPECT_EQ(result.outcomes[3], tr::RowStatus::unknown_key);
  EXPECT_EQ(result.outcomes[4], tr::RowStatus::stale);
  EXPECT_EQ(result.applied, 2u);
  EXPECT_NE(result.json.find("\"Activer\""), std::string::npos);
  EXPECT_NE(result.json.find("\"Haut\""), std::string::npos);
  EXPECT_NE(result.json.find("\"bEnable\""), std::string::npos);
  EXPECT_LT(result.json.find("\"modName\""), result.json.find("\"displayName\""));
  EXPECT_LT(result.json.find("\"displayName\""), result.json.find("\"content\""));
  EXPECT_LT(result.json.find("\"text\""), result.json.find("\"type\""));
  EXPECT_THROW(tr::collect_mcm_texts("{broken"), std::invalid_argument);
}
// Detects: a merged dictionary that counts the same pair twice as two variants, or a lost occurrence count; that must not happen.
TEST(Translation, DictionaryMergesRepeatedPairsFromSeveralBuilds) {
  std::vector<tr::DictionaryEntry> pairs{{"Door", "Porte", 2, 1}, {"Door", "Huis", 3, 1}, {"Door", "Porte", 2, 1}};
  const tr::Dictionary dictionary(pairs);
  ASSERT_EQ(dictionary.entries().size(), 1u);
  EXPECT_EQ(dictionary.find("Door")->target, "Porte");
  EXPECT_EQ(dictionary.find("Door")->count, 4u);
  EXPECT_EQ(dictionary.find("Door")->variants, 2u);
}
// Detects: an import that only accepts the full document shape, so a bare row array or a CSV export is refused; that must not happen.
TEST(Translation, RowsFromTextAcceptsDocumentArrayAndCsv) {
  EXPECT_EQ(tr::rows_from_text("{\"rows\":[{\"key\":\"a\",\"target\":\"x\"}]}").at(0).target, "x");
  EXPECT_EQ(tr::rows_from_text("  [{\"key\":\"a\",\"target\":\"y\"}]").at(0).target, "y");
  EXPECT_EQ(tr::rows_from_text("key,target\r\na,z\r\n").at(0).target, "z");
  EXPECT_THROW(tr::rows_from_text("[{\"target\":\"y\"}]"), std::invalid_argument);
}
}  // namespace sec_test_translation
namespace sec_test_localized_fields {
namespace {
constexpr auto k_race = fo4::Signature::from_string("RACE");
constexpr auto k_npc = fo4::Signature::from_string("NPC_");
constexpr auto k_desc = fo4::Signature::from_string("DESC");
constexpr auto k_full = fo4::Signature::from_string("FULL");
constexpr auto k_cnam = fo4::Signature::from_string("CNAM");
constexpr auto k_edid = fo4::Signature::from_string("EDID");
fo4::Subrecord make(fo4::Signature signature, std::vector<std::byte> data) {
  fo4::Subrecord sub;
  sub.signature = signature;
  sub.data = std::move(data);
  return sub;
}
std::vector<std::byte> text(std::string_view value) {
  std::vector<std::byte> out(value.size() + 1);
  for (std::size_t i = 0; i < value.size(); ++i) {
    out[i] = std::byte{static_cast<std::uint8_t>(value[i])};
  }
  return out;
}
std::vector<std::byte> id(std::uint32_t value) {
  std::vector<std::byte> out(4);
  std::memcpy(out.data(), &value, 4);
  return out;
}
fo4::Plugin plugin_with_flags(std::uint32_t tes4_flags) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", tes4_flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  return fo4::read_plugin(out.bytes, "Test.esp");
}
std::vector<std::byte> bytes_of(std::string_view value) {
  std::vector<std::byte> out(value.size());
  for (std::size_t i = 0; i < value.size(); ++i) {
    out[i] = std::byte{static_cast<std::uint8_t>(value[i])};
  }
  return out;
}
using Member = std::pair<std::string_view, std::vector<std::byte>>;
std::vector<std::byte> localized_plugin(std::string_view record_type,
                                        const std::vector<Member>& members) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0x80, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, record_type, 0);
  const auto record = fo4::test::begin_record(out, record_type, 0, 0x800);
  for (const auto& [signature, data] : members) {
    fo4::test::write_subrecord(out, signature, data);
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
void expect_raw_without_id(const fo4::schema::LocalizedString& value,
                           const std::vector<std::byte>& payload) {
  EXPECT_FALSE(value.localized());
  EXPECT_FALSE(value.id.has_value());
  EXPECT_FALSE(value.text.has_value());
  EXPECT_EQ(value.inline_text(), "");
  ASSERT_TRUE(value.raw_id.has_value());
  EXPECT_EQ(*value.raw_id, payload);
  EXPECT_EQ(fo4::schema::write_localized_string(value), payload);
}
}  // namespace
TEST(LocalizedFields, MembershipIsPerRecordAndSubrecord) {
  EXPECT_TRUE(fo4::schema::is_localized_field(k_race, k_desc));
  EXPECT_TRUE(fo4::schema::is_localized_field(k_race, k_full));
  EXPECT_FALSE(fo4::schema::is_localized_field(k_race, k_edid));
  EXPECT_FALSE(fo4::schema::is_localized_field(k_npc, k_cnam));
}
TEST(LocalizedFields, LocalizedPluginYieldsStringIds) {
  auto plugin = plugin_with_flags(0x80);
  const auto value =
      fo4::schema::read_localized_string(plugin, k_race, k_desc, make(k_desc, id(0x1234)));
  ASSERT_TRUE(value.localized());
  EXPECT_EQ(*value.id, 0x1234u);
  EXPECT_FALSE(value.text.has_value());
  EXPECT_EQ(fo4::schema::write_localized_string(value), id(0x1234));
}
TEST(LocalizedFields, NonLocalizedPluginYieldsInlineText) {
  auto plugin = plugin_with_flags(0);
  const auto value =
      fo4::schema::read_localized_string(plugin, k_race, k_desc, make(k_desc, text("hello")));
  EXPECT_FALSE(value.localized());
  EXPECT_EQ(value.inline_text(), "hello");
  EXPECT_EQ(fo4::schema::write_localized_string(value), text("hello"));
}
TEST(LocalizedFields, BitSevenSelectsRepresentationForTheSameFourBytes) {
  const auto payload = make(k_full, text("abc"));
  const auto inline_plugin = plugin_with_flags(0);
  const auto external_plugin = plugin_with_flags(0x80);
  const auto inline_value =
      fo4::schema::read_localized_string(inline_plugin, k_race, k_full, payload);
  const auto external_value =
      fo4::schema::read_localized_string(external_plugin, k_race, k_full, payload);
  EXPECT_EQ(inline_value.inline_text(), "abc");
  EXPECT_FALSE(inline_value.localized());
  ASSERT_TRUE(external_value.localized());
  EXPECT_EQ(*external_value.id, 0x00636261u);
  EXPECT_FALSE(external_value.text.has_value());
  EXPECT_EQ(fo4::schema::write_localized_string(inline_value), payload.data);
  EXPECT_EQ(fo4::schema::write_localized_string(external_value), payload.data);
  EXPECT_EQ(inline_plugin.header.tes4_flags.value(), 0u);
  EXPECT_EQ(external_plugin.header.tes4_flags.value(), 0x80u);
}
TEST(LocalizedFields, ZeroExternalIdIsPreservedWithoutTextLookup) {
  auto plugin = plugin_with_flags(0x80);
  const auto value =
      fo4::schema::read_localized_string(plugin, k_race, k_desc, make(k_desc, id(0)));
  ASSERT_TRUE(value.localized());
  EXPECT_EQ(*value.id, 0u);
  EXPECT_FALSE(value.text.has_value());
  EXPECT_EQ(fo4::schema::write_localized_string(value), id(0));
}
TEST(LocalizedFields, NonLocalizedFieldStaysInlineInALocalizedPlugin) {
  auto plugin = plugin_with_flags(0x80);
  const auto value =
      fo4::schema::read_localized_string(plugin, k_race, k_edid, make(k_edid, text("EdId")));
  EXPECT_FALSE(value.localized());
  EXPECT_EQ(value.inline_text(), "EdId");
}
TEST(LocalizedFields, NonFourByteLocalizedPayloadHasNoIdAndRoundTrips) {
  auto plugin = plugin_with_flags(0x80);
  const std::vector<std::vector<std::byte>> payloads{
      {std::byte{0x34}, std::byte{0x12}},
      {std::byte{'n'}, std::byte{'o'}, std::byte{'p'}, std::byte{'e'}, std::byte{0}},
  };
  for (const auto& payload : payloads) {
    const auto value =
        fo4::schema::read_localized_string(plugin, k_race, k_desc, make(k_desc, payload));
    EXPECT_FALSE(value.localized());
    EXPECT_FALSE(value.id.has_value());
    EXPECT_FALSE(value.text.has_value());
    EXPECT_EQ(fo4::schema::write_localized_string(value), payload);
  }
}
TEST(LocalizedFields, InlineTextMustBeSingleNulTerminated) {
  auto plugin = plugin_with_flags(0);
  EXPECT_THROW(
      static_cast<void>(fo4::schema::read_localized_string(
          plugin, k_race, k_desc, make(k_desc, std::vector<std::byte>{std::byte{'a'}}))),
      std::exception);
}
// Detects: an ARMO whose localized FULL or DESC is not a four-byte string ID making the generic name and string readers throw instead of reporting it opaque or raw; the generic readers must keep the raw bytes without an ID.
TEST(LocalizedFields, ArmorCallerKeepsNonFourBytePayloadWithoutId) {
  fo4::test::ByteWriter data;
  data.u32(5);
  data.f32(1.0f);
  data.u32(100);
  const auto full = bytes_of("abc");
  const auto desc = text("nope");
  const auto bytes = localized_plugin(
      "ARMO", {{"FULL", full}, {"DESC", desc}, {"DATA", data.bytes}});
  auto plugin = fo4::read_plugin(bytes, "Test.esp");
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000800:Test.esp"));
  ASSERT_NE(record, nullptr);
  fo4::RecordFullName name;
  EXPECT_NO_THROW(name = fo4::record_full_name(plugin, *record));
  EXPECT_EQ(name.state, fo4::RecordNameState::opaque);
  const fo4::Subrecord* desc_sub = nullptr;
  for (const auto& sub : record->subrecords) {
    if (sub.signature == k_desc) desc_sub = &sub;
  }
  ASSERT_NE(desc_sub, nullptr);
  fo4::schema::LocalizedString description;
  EXPECT_NO_THROW(description = fo4::schema::read_localized_string(
                      plugin, fo4::Signature::from_string("ARMO"), k_desc, *desc_sub));
  expect_raw_without_id(description, desc);
  EXPECT_EQ(fo4::write_plugin(plugin), bytes);
}
TEST(LocalizedFields, QuestStructureCallerReportsNonFourByteObjectiveTextAsMalformed) {
  auto plugin = fo4::test::quest_structure_plugin(true);
  std::vector<std::byte> truncated;
  fo4::test::change_quest(plugin, [&truncated](fo4::Record& record) {
    for (auto& subrecord : record.subrecords) {
      if (subrecord.signature == fo4::Signature::from_string("NNAM") && subrecord.data.size() == 4) {
        subrecord.data.resize(3);
        truncated = subrecord.data;
        return;
      }
    }
  });
  const auto bytes = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::write_plugin(fo4::read_plugin(bytes, "Quests.esp")), bytes);
  const auto root = std::filesystem::temp_directory_path() /
                    ("localized_callers_" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::create_directories(root);
  const auto path = root / "Quests.esp";
  fo4::write_plugin_file(plugin, path);
  radicle_plugin* raw = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &raw), RADICLE_STATUS_OK)
      << radicle_last_error();
  radicle_quest_structure* structure = nullptr;
  const auto status = radicle_quest_structure_read(raw, "000800:Quests.esp", &structure);
  radicle_plugin_destroy(raw);
  ASSERT_EQ(status, RADICLE_STATUS_OK) << radicle_last_error();
  radicle_quest_structure_view view{};
  EXPECT_EQ(radicle_quest_structure_get_view(structure, &view), RADICLE_STATUS_OK);
  const bool has_one_objective = view.objective_count == 1u;
  const auto objective_text = has_one_objective ? view.objectives[0].text : radicle_quest_text{};
  const auto* text_bytes = reinterpret_cast<const std::byte*>(objective_text.bytes);
  const std::vector<std::byte> objective_bytes(text_bytes, text_bytes + objective_text.size);
  radicle_quest_structure_destroy(structure);
  std::error_code error;
  std::filesystem::remove_all(root, error);
  ASSERT_TRUE(has_one_objective);
  EXPECT_EQ(objective_text.kind, RADICLE_NAME_MALFORMED);
  EXPECT_EQ(objective_text.string_id, 0u);
  EXPECT_EQ(objective_text.size, 3u);
  EXPECT_EQ(objective_bytes, truncated);
}
TEST(LocalizedFields, Wp10LocalizedPairsAreMembers) {
  const std::pair<const char*, const char*> pairs[] = {
      {"QUST", "FULL"}, {"PERK", "FULL"}, {"PERK", "DESC"}, {"PERK", "EPF2"},
      {"SCOL", "FULL"}, {"WRLD", "FULL"}, {"REGN", "RDMP"}, {"TERM", "BTXT"},
      {"TERM", "ITXT"}, {"TERM", "RNAM"}, {"TERM", "UNAM"}, {"RACE", "TTGP"},
      {"RACE", "MPPN"}, {"RACE", "FMRN"}, {"NPC_", "FULL"}, {"NPC_", "SHRT"},
      {"NPC_", "ATTX"}, {"MISC", "FULL"}, {"OMOD", "FULL"}, {"OMOD", "DESC"},
      {"INNR", "WNAM"}, {"BPTD", "BPTN"}, {"CELL", "FULL"}, {"COBJ", "DESC"},
      {"FLST", "FULL"}};
  for (const auto& [record, subrecord] : pairs) {
    EXPECT_TRUE(fo4::schema::is_localized_field(fo4::Signature::from_string(record),
                                                fo4::Signature::from_string(subrecord)))
        << record << " " << subrecord;
  }
  EXPECT_FALSE(fo4::schema::is_localized_field(fo4::Signature::from_string("TERM"),
                                               fo4::Signature::from_string("SNAM")));
  EXPECT_FALSE(fo4::schema::is_localized_field(k_race, fo4::Signature::from_string("DATA")));
}
TEST(LocalizedFields, Wp10NewPairRoundTripsAStringId) {
  auto plugin = plugin_with_flags(0x80);
  const auto shrt = fo4::Signature::from_string("SHRT");
  const auto value = fo4::schema::read_localized_string(plugin, k_npc, shrt, make(shrt, id(0x4321)));
  ASSERT_TRUE(value.localized());
  EXPECT_EQ(*value.id, 0x4321u);
  EXPECT_FALSE(value.text.has_value());
  EXPECT_EQ(fo4::schema::write_localized_string(value), id(0x4321));
}
}  // namespace sec_test_localized_fields
namespace sec_test_localization_tables {
namespace {
using fo4::localization::StringTableKind;
StringTableKind kind_of(std::string_view record, std::string_view subrecord) {
  return fo4::localization::string_table_kind(fo4::Signature::from_string(record),
                                              fo4::Signature::from_string(subrecord));
}
}  // namespace
TEST(LocalizationTables, DescIsADlStringEverywhereExceptLscr) {
  EXPECT_EQ(kind_of("ARMO", "DESC"), StringTableKind::dlstrings);
  EXPECT_EQ(kind_of("MESG", "DESC"), StringTableKind::dlstrings);
  EXPECT_EQ(kind_of("WEAP", "DESC"), StringTableKind::dlstrings);
  EXPECT_EQ(kind_of("LSCR", "DESC"), StringTableKind::strings);
}
TEST(LocalizationTables, QuestAndBookCnamAreDlStrings) {
  EXPECT_EQ(kind_of("QUST", "CNAM"), StringTableKind::dlstrings);
  EXPECT_EQ(kind_of("BOOK", "CNAM"), StringTableKind::dlstrings);
  EXPECT_EQ(kind_of("QUST", "FULL"), StringTableKind::strings);
  EXPECT_EQ(kind_of("QUST", "NNAM"), StringTableKind::strings);
  EXPECT_EQ(kind_of("BOOK", "FULL"), StringTableKind::strings);
  EXPECT_EQ(kind_of("BOOK", "DESC"), StringTableKind::dlstrings);
}
TEST(LocalizationTables, InfoRnamIsAStringAndEveryOtherInfoSubrecordIsAnIlString) {
  EXPECT_EQ(kind_of("INFO", "RNAM"), StringTableKind::strings);
  EXPECT_EQ(kind_of("INFO", "NAM1"), StringTableKind::ilstrings);
  EXPECT_EQ(kind_of("DIAL", "FULL"), StringTableKind::strings);
}
TEST(LocalizationTables, EverythingElseIsAString) {
  EXPECT_EQ(kind_of("ARMO", "FULL"), StringTableKind::strings);
  EXPECT_EQ(kind_of("NPC_", "SHRT"), StringTableKind::strings);
  EXPECT_EQ(kind_of("REFR", "XATO"), StringTableKind::strings);
}
TEST(LocalizationTables, EveryDeclaredFieldGetsTheKindXEditWouldPick) {
  const auto book = fo4::Signature::from_string("BOOK");
  const auto cnam = fo4::Signature::from_string("CNAM");
  const auto desc = fo4::Signature::from_string("DESC");
  const auto lscr = fo4::Signature::from_string("LSCR");
  const auto rnam = fo4::Signature::from_string("RNAM");
  std::size_t dlstrings = 0;
  std::size_t ilstrings = 0;
  for (const auto& entry : fo4::schema::generated_localized_fields()) {
    auto expected = StringTableKind::strings;
    if ((entry.subrecord == desc && entry.record != lscr) ||
        (entry.subrecord == cnam && (entry.record == fo4::sig_qust || entry.record == book))) {
      expected = StringTableKind::dlstrings;
      ++dlstrings;
    } else if (entry.record == fo4::sig_info && entry.subrecord != rnam) {
      expected = StringTableKind::ilstrings;
      ++ilstrings;
    }
    EXPECT_EQ(fo4::localization::string_table_kind(entry.record, entry.subrecord), expected)
        << entry.record.to_string() << ' ' << entry.subrecord.to_string();
  }
  EXPECT_GT(dlstrings, 0u);
  EXPECT_GT(ilstrings, 0u);
}
TEST(LocalizationTables, ExtensionsAreTheUpperCaseXEditOnes) {
  EXPECT_EQ(fo4::localization::string_table_extension(StringTableKind::strings), ".STRINGS");
  EXPECT_EQ(fo4::localization::string_table_extension(StringTableKind::dlstrings), ".DLSTRINGS");
  EXPECT_EQ(fo4::localization::string_table_extension(StringTableKind::ilstrings), ".ILSTRINGS");
}
TEST(LocalizationTables, PathIsDataRelativeStringsFolderWithLanguageAndKind) {
  const auto base = std::filesystem::path("Strings");
  EXPECT_EQ(fo4::localization::string_table_path("Patch.esp", StringTableKind::strings, "English"),
            base / "Patch_English.STRINGS");
  EXPECT_EQ(fo4::localization::string_table_path("Patch.ESL", StringTableKind::ilstrings, "German"),
            base / "Patch_German.ILSTRINGS");
  EXPECT_EQ(
      fo4::localization::string_table_path("Patch.v2.esp", StringTableKind::dlstrings, "English"),
      base / "Patch.v2_English.DLSTRINGS");
  EXPECT_EQ(fo4::localization::string_table_path("NoExtension", StringTableKind::strings, "French"),
            base / "NoExtension_French.STRINGS");
}
}  // namespace sec_test_localization_tables
