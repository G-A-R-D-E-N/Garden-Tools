#include "c_api_test_common.hpp"
#include "fo4/c_api_dds.h"
#include "fo4/c_api_localization.h"
#include "fo4/c_api_pet_write.h"
#include "plugin_bytes.hpp"
#include "temp_data_dir.hpp"
#include <nlohmann/json.hpp>

namespace part_test_c_api_string_edit {
namespace {

constexpr const char* kPlugin = "Edit.esp";
constexpr const char* kFullKey = "000800:Edit.esp|RACE|FULL|0";

using PluginPtr = std::unique_ptr<radicle_plugin, decltype(&radicle_plugin_destroy)>;
using TablesPtr = std::unique_ptr<radicle_localization_tables, decltype(&radicle_localization_tables_destroy)>;
using DictionaryPtr =
    std::unique_ptr<radicle_translation_dictionary, decltype(&radicle_translation_dictionary_destroy)>;

std::vector<std::byte> zstr(std::string_view value) {
  std::vector<std::byte> out(value.size() + 1);
  for (std::size_t i = 0; i < value.size(); ++i) out[i] = std::byte{static_cast<std::uint8_t>(value[i])};
  return out;
}

std::vector<std::byte> words(std::uint32_t value) {
  std::vector<std::byte> out(4);
  std::memcpy(out.data(), &value, 4);
  return out;
}

PluginPtr open_race(fo4::test::TempDataDir& dir, std::uint32_t tes4_flags, const std::vector<std::byte>& full,
                    const std::vector<std::byte>& desc) {
  fo4::test::ByteWriter out;
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x800);
  const auto tes4 = fo4::test::begin_record(out, "TES4", tes4_flags, 0);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto races = fo4::test::begin_group(out, "RACE", 0);
  const auto race = fo4::test::begin_record(out, "RACE", 0, 0x800);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleRace"));
  fo4::test::write_subrecord(out, "FULL", full);
  fo4::test::write_subrecord(out, "DESC", desc);
  fo4::test::end_record(out, race);
  fo4::test::end_group(out, races);
  dir.write(kPlugin, out.bytes, 0);
  radicle_plugin* plugin = nullptr;
  const auto path = (dir.path() / kPlugin).string();
  EXPECT_EQ(radicle_plugin_read_file(path.c_str(), &plugin), RADICLE_STATUS_OK) << radicle_last_error();
  return PluginPtr(plugin, radicle_plugin_destroy);
}

TablesPtr new_tables() {
  radicle_localization_tables* tables = nullptr;
  EXPECT_EQ(radicle_localization_tables_create(&tables), RADICLE_STATUS_OK);
  return TablesPtr(tables, radicle_localization_tables_destroy);
}

radicle_status import_json(radicle_localization_tables* tables, const char* json, int replace,
                           const radicle_plugin* plugin) {
  std::size_t rows = 0;
  const radicle_plugin* plugins[] = {plugin};
  return radicle_localization_tables_import(tables, RADICLE_STRING_SOURCE_NORMAL, "en", json, replace, plugins,
                                            plugin == nullptr ? 0 : 1, &rows);
}

nlohmann::json take_json(char* text) {
  const auto parsed = text == nullptr ? nlohmann::json::object() : nlohmann::json::parse(text);
  radicle_free_text(text);
  return parsed;
}

nlohmann::json entries(fo4::test::TempDataDir& dir, const radicle_localization_tables* tables,
                       const std::string& language) {
  const auto root = dir.path().string();
  EXPECT_EQ(radicle_localization_tables_write(tables, root.c_str(), kPlugin, language.c_str()), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto file = (dir.path() / "Strings" / ("Edit_" + language + ".STRINGS")).string();
  char* json = nullptr;
  EXPECT_EQ(radicle_string_table_entries_json(file.c_str(), RADICLE_STRING_SOURCE_NORMAL, nullptr, 0, 0, &json),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  return take_json(json)["entries"];
}

TEST(CApiStringEdit, AddTakesAnIdAboveTablesOtherLanguagesAndPluginFields) {
  fo4::test::TempDataDir dir;
  auto plugin = open_race(dir, 0x80, words(5), words(7));
  auto tables = new_tables();
  auto other = new_tables();
  ASSERT_EQ(import_json(other.get(), R"({"rows":[{"id":20,"text":"Autre"}]})", 0, nullptr), RADICLE_STATUS_OK);
  const radicle_plugin* plugins[] = {plugin.get()};
  const radicle_localization_tables* others[] = {other.get()};
  std::uint32_t id = 0;

  ASSERT_EQ(radicle_localization_tables_add_string(tables.get(), RADICLE_STRING_SOURCE_NORMAL, "en", "One", plugins,
                                                   1, nullptr, 0, &id),
            RADICLE_STATUS_OK);
  EXPECT_EQ(id, 8u);
  ASSERT_EQ(radicle_localization_tables_add_string(tables.get(), RADICLE_STRING_SOURCE_NORMAL, "en", "Two", plugins,
                                                   1, others, 1, &id),
            RADICLE_STATUS_OK);
  EXPECT_EQ(id, 21u);
  EXPECT_EQ(radicle_localization_tables_add_string(tables.get(), RADICLE_STRING_SOURCE_NORMAL, "en", "", plugins, 1,
                                                   nullptr, 0, &id),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiStringEdit, ReservedIdsKeepARecordWriteClearOfOtherLanguages) {
  fo4::test::TempDataDir dir;
  auto plugin = open_race(dir, 0x80, words(5), words(7));
  auto tables = new_tables();
  auto other = new_tables();
  ASSERT_EQ(import_json(other.get(), R"({"rows":[{"id":20,"text":"Autre"}]})", 0, nullptr), RADICLE_STATUS_OK);
  const radicle_localization_tables* others[] = {other.get()};
  ASSERT_EQ(radicle_localization_tables_reserve_ids(tables.get(), others, 1), RADICLE_STATUS_OK);
  radicle_localized_value_status status{};
  ASSERT_EQ(radicle_plugin_set_localized_string(plugin.get(), radicle_form_key{kPlugin, 0x800}, "FULL", 0, "One",
                                                tables.get(), &status),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(entries(dir, tables.get(), "en")[0]["id"], 21u);
}

TEST(CApiStringEdit, ReferencedIdsSurviveRemoveAndReplaceImport) {
  fo4::test::TempDataDir dir;
  auto plugin = open_race(dir, 0x80, words(5), words(0));
  auto tables = new_tables();
  ASSERT_EQ(import_json(tables.get(), R"({"rows":[{"id":5,"text":"Name"},{"id":6,"text":"Free"}]})", 0, nullptr),
            RADICLE_STATUS_OK);
  const radicle_plugin* plugins[] = {plugin.get()};

  EXPECT_EQ(radicle_localization_tables_remove_string(tables.get(), RADICLE_STRING_SOURCE_NORMAL, 5, plugins, 1),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(import_json(tables.get(), R"({"rows":[{"id":6,"text":"Changed"}]})", 1, plugin.get()),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_localization_tables_set_string(tables.get(), RADICLE_STRING_SOURCE_NORMAL, 99, "en", "x"),
            RADICLE_STATUS_NOT_FOUND);
  auto kept = entries(dir, tables.get(), "en");
  ASSERT_EQ(kept.size(), 2u);
  EXPECT_EQ(kept[1]["text"], "Free");

  EXPECT_EQ(radicle_localization_tables_remove_string(tables.get(), RADICLE_STRING_SOURCE_NORMAL, 6, plugins, 1),
            RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_localization_tables_set_string(tables.get(), RADICLE_STRING_SOURCE_NORMAL, 5, "en", "Renamed"),
            RADICLE_STATUS_OK);
  kept = entries(dir, tables.get(), "en");
  ASSERT_EQ(kept.size(), 1u);
  EXPECT_EQ(kept[0]["text"], "Renamed");
}

TEST(CApiStringEdit, ImportRejectsDuplicateIdsWithoutChangingTheTable) {
  fo4::test::TempDataDir dir;
  auto tables = new_tables();
  ASSERT_EQ(import_json(tables.get(), R"({"entries":[{"id":1,"text":"Kept"}]})", 0, nullptr), RADICLE_STATUS_OK);
  EXPECT_EQ(import_json(tables.get(), R"({"rows":[{"id":1,"text":"a"},{"id":1,"text":"b"}]})", 0, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(entries(dir, tables.get(), "en")[0]["text"], "Kept");
}

TEST(CApiStringEdit, InlineApplyHonoursDryRun) {
  fo4::test::TempDataDir dir;
  auto plugin = open_race(dir, 0, zstr("Human"), zstr(""));
  const auto rows = nlohmann::json::array({{{"key", kFullKey}, {"source", "Human"}, {"target", "Humain"}}}).dump();
  char* json = nullptr;

  ASSERT_EQ(radicle_plugin_translation_apply(plugin.get(), rows.c_str(), nullptr, nullptr, "fr", 1, 1, &json),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(take_json(json)["applied"], 1);
  ASSERT_EQ(radicle_plugin_translation_apply(plugin.get(), rows.c_str(), nullptr, nullptr, "fr", 1, 0, &json),
            RADICLE_STATUS_OK);
  const auto report = take_json(json);
  EXPECT_EQ(report["mode"], "inline");
  EXPECT_EQ(report["applied"], 1);
}

TEST(CApiStringEdit, TableApplyWritesTheTargetAndFeedsADictionary) {
  fo4::test::TempDataDir dir;
  auto plugin = open_race(dir, 0x80, words(1), words(0));
  auto source = new_tables();
  auto target = new_tables();
  ASSERT_EQ(import_json(source.get(), R"({"rows":[{"id":1,"text":"Human"}]})", 0, nullptr), RADICLE_STATUS_OK);
  const auto rows = nlohmann::json::array({{{"key", kFullKey}, {"source", "Human"}, {"target", "Humain"}}}).dump();
  char* json = nullptr;
  ASSERT_EQ(radicle_plugin_translation_apply(plugin.get(), rows.c_str(), source.get(), target.get(), "fr", 1, 0, &json),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(take_json(json)["tables"], nlohmann::json::array({".STRINGS"}));
  EXPECT_EQ(entries(dir, source.get(), "en")[0]["text"], "Human");
  EXPECT_EQ(entries(dir, target.get(), "fr")[0]["text"], "Humain");

  auto french = open_race(dir, 0x80, words(1), words(0));
  const auto strings = (dir.path() / "Strings").string();
  ASSERT_EQ(radicle_plugin_strings_load(plugin.get(), strings.c_str(), "en"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_strings_load(french.get(), strings.c_str(), "fr"), RADICLE_STATUS_OK);
  radicle_translation_dictionary* raw = nullptr;
  ASSERT_EQ(radicle_translation_dictionary_create(&raw), RADICLE_STATUS_OK);
  const DictionaryPtr dictionary(raw, radicle_translation_dictionary_destroy);
  ASSERT_EQ(radicle_translation_dictionary_add(dictionary.get(), plugin.get(), french.get(), 0, 10, &json),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(take_json(json)["total"], 1);

  fo4::test::TempDataDir inline_dir;
  auto untranslated = open_race(inline_dir, 0, zstr("Human"), zstr(""));
  ASSERT_EQ(radicle_plugin_translation_page_suggested(untranslated.get(), nullptr, "en", "fr", "", "all", 0, 10, "",
                                                      dictionary.get(), &json),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(take_json(json)["rows"][0]["suggestion"], "Humain");
}

TEST(CApiStringEdit, TextureScanReportsBadHeadersAndRefusesMissingRoots) {
  fo4::test::TempDataDir dir;
  dir.write("broken.dds", zstr("nope"), 0);
  const auto root = dir.path().string();
  const auto missing = (dir.path() / "absent").string();
  const char* roots[] = {root.c_str()};
  char* json = nullptr;

  ASSERT_EQ(radicle_scan_textures_json(roots, 1, nullptr, 10, 4096, &json), RADICLE_STATUS_OK) << radicle_last_error();
  const auto report = take_json(json);
  EXPECT_EQ(report["texturesScanned"], 1);
  EXPECT_EQ(report["findings"][0]["severity"], "error");

  roots[0] = missing.c_str();
  EXPECT_EQ(radicle_scan_textures_json(roots, 1, nullptr, 10, 4096, &json), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_scan_textures_json(nullptr, 0, "", 10, 4096, &json), RADICLE_STATUS_INVALID_ARGUMENT);
}

}
}
