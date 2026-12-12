#include "fo4/localization/translation.hpp"

#include "fo4/localization/strings.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"
#include "temp_data_dir.hpp"
#include "byte_helpers.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace tr = fo4::translation;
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
