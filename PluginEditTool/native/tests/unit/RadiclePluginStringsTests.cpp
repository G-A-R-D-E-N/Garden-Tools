#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4/archive/ba2.hpp>
#include <fo4/localization/strings.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "plugin_bytes.hpp"
#include "../helpers/TempRoot.hpp"

namespace {

using fo4::localization::StringTableKind;

// Requires: a per-process unique folder so parallel ctest cases never share one temp root.
std::filesystem::path tempRoot() {
    return std::filesystem::temp_directory_path() /
           ("fo4ide_plugin_strings_" + fo4ide_test::uniqueTempName());
}

struct Cleanup {
    std::filesystem::path root;
    ~Cleanup() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

std::vector<std::byte> rawBytes(std::string_view text) {
    std::vector<std::byte> bytes;
    bytes.reserve(text.size());
    for (const char ch : text) bytes.push_back(static_cast<std::byte>(ch));
    return bytes;
}

void writeStrings(const std::filesystem::path& root) {
    std::filesystem::create_directories(root / "Strings");
    fo4::localization::write_string_table_file(
        {StringTableKind::strings,
         {{10, rawBytes("Apple pie")},
          {20, rawBytes("Banana")},
          {30, rawBytes("Cherry APPLE")},
          {40, rawBytes("Date")},
          {50, rawBytes("Elder")}}},
        root / "Strings" / "Patch_en.STRINGS");
    fo4::localization::write_string_table_file(
        {StringTableKind::dlstrings,
         {{1000, rawBytes("Long description")}}},
        root / "Strings" / "Patch_en.DLSTRINGS");
    fo4::localization::write_string_table_file(
        {StringTableKind::strings,
         {{10, rawBytes("Apfel")}}},
        root / "Strings" / "Patch_de.STRINGS");
}

void writeArchive(const std::filesystem::path& path,
                  std::string_view innerPath,
                  const std::vector<std::byte>& bytes) {
    fo4::archive::Ba2GeneralArchive archive;
    fo4::archive::Ba2GeneralEntry entry;
    entry.path = std::string(innerPath);
    entry.chunks.push_back(fo4::archive::make_stored_ba2_chunk(bytes));
    archive.entries.push_back(std::move(entry));
    std::filesystem::create_directories(path.parent_path());
    fo4::archive::write_ba2_general_file(archive, path);
}

void loadPluginBytes(fo4ide::plugin::RadiclePluginBackend& backend,
                     const std::filesystem::path& root,
                     const std::vector<std::byte>& bytes,
                     const std::string& name = "Patch.esp") {
    const auto path = root / name;
    std::filesystem::create_directories(root);
    {
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        stream.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
    }
    REQUIRE(backend.invoke(
        "environment.LoadMo2",
        nlohmann::json{{"plugins", nlohmann::json::array({{
            {"name", name},
            {"path", path.string()},
            {"source", "PluginStrings"},
            {"resolved", true}
        }})}}).has_value());
}

void loadPlugin(fo4ide::plugin::RadiclePluginBackend& backend,
                const std::filesystem::path& root,
                const std::string& name = "Patch.esp") {
    loadPluginBytes(backend, root, fo4::test::make_tes4_plugin(0x80, 1.0f, {}), name);
}

std::string nulTerminated(std::string_view text) {
    std::string out(text);
    out.push_back('\0');
    return out;
}

std::vector<std::byte> racePlugin(std::uint32_t tes4Flags,
                                  std::string_view full,
                                  std::string_view desc) {
    fo4::test::ByteWriter out;
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(1);
    hedr.u32(0x801);
    const auto tes4 = fo4::test::begin_record(out, "TES4", tes4Flags, 0);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);

    const auto races = fo4::test::begin_group(out, "RACE", 0);
    const auto race = fo4::test::begin_record(out, "RACE", 0, 0x800);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"RadicleRace\0", 12});
    fo4::test::write_subrecord(out, "FULL", full);
    fo4::test::write_subrecord(out, "DESC", desc);
    fo4::test::end_record(out, race);
    fo4::test::end_group(out, races);
    return out.bytes;
}

nlohmann::json rowsOf(fo4ide::plugin::RadiclePluginBackend& backend,
                      const std::string& method,
                      nlohmann::json args) {
    const auto value = backend.invoke("strings." + method, args);
    REQUIRE(value.has_value());
    return nlohmann::json::parse(value->get<std::string>());
}

nlohmann::json tablesOf(fo4ide::plugin::RadiclePluginBackend& backend, nlohmann::json args) {
    return rowsOf(backend, "ListStringTables", std::move(args))["tables"];
}

#ifdef FO4IDE_TEST_HOOKS
fo4ide::plugin::RadiclePluginBackend* stringEditBackend = nullptr;
bool stringEditStagedInHook = false;

void stageStringEditInHook() {
    if (stringEditBackend == nullptr) return;
    stringEditStagedInHook = stringEditBackend->invoke(
        "strings.SetString", nlohmann::json::array({"Patch.esp", "", "STRINGS", 10, "Late edit"})).has_value();
    stringEditBackend = nullptr;
}
#endif

}

TEST_CASE("ListStringTables reports the tables present for the plugin language") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeStrings(root);
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlugin(backend, root);

    const auto english = tablesOf(backend, nlohmann::json::array({"Patch.esp", ""}));
    REQUIRE(english.size() == 2);
    CHECK(english[0]["kind"] == "STRINGS");
    CHECK(english[0]["count"] == 5);
    CHECK(english[0]["path"].get<std::string>().ends_with("Patch_en.STRINGS"));
    CHECK(english[1]["kind"] == "DLSTRINGS");
    CHECK(english[1]["count"] == 1);

    const auto german = tablesOf(backend, nlohmann::json::array({"Patch.esp", "de"}));
    REQUIRE(german.size() == 1);
    CHECK(german[0]["count"] == 1);

    const auto none = tablesOf(backend, nlohmann::json::array({"Patch.esp", "fr"}));
    CHECK(none.empty());

    CHECK_FALSE(backend.invoke("strings.ListStringTables",
                               nlohmann::json::array({"Patch.esp", "e n"})).has_value());
    CHECK_FALSE(backend.invoke("strings.ListStringTables",
                               nlohmann::json::array({"Missing.esp", ""})).has_value());
}

TEST_CASE("SearchRecords finds localized names in the requested language") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeStrings(root);
    fo4ide::plugin::RadiclePluginBackend backend;
    const std::string id{static_cast<char>(10), '\0', '\0', '\0'};
    loadPluginBytes(backend, root, racePlugin(0x80, id, id));
    const auto found = backend.invoke("backend.SearchRecords",
        nlohmann::json::array({"Apfel", "", "", "", "", "", "", "", 500, "de"}));
    REQUIRE(found.has_value());
    const auto rows = nlohmann::json::parse(found->get<std::string>());
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].at("FormKey") == "000800:Patch.esp");
    CHECK_FALSE(backend.invoke("backend.SearchRecords",
        nlohmann::json::array({"Apfel", "", "", "", "", "", "", "", 500, "../de"})).has_value());
}

TEST_CASE("CheckForErrors reports localized string IDs missing from the string tables") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto rowsWithCode = [](fo4ide::plugin::RadiclePluginBackend& backend, const char* code) {
        const auto result = backend.checkForErrors(nlohmann::json::array({"Patch.esp"}));
        REQUIRE(result.has_value());
        nlohmann::json rows = nlohmann::json::array();
        for (const auto& row : nlohmann::json::parse(result->get<std::string>())) {
            if (row.at("Code") == code) rows.push_back(row);
        }
        return rows;
    };
    const auto unresolved = [&](fo4ide::plugin::RadiclePluginBackend& backend) {
        return rowsWithCode(backend, "unresolved_string_id");
    };
    const auto unavailable = [&](fo4ide::plugin::RadiclePluginBackend& backend) {
        return rowsWithCode(backend, "string_tables_unavailable");
    };
    const auto idBytes = [](std::uint32_t id) {
        return std::string{static_cast<char>(id & 0xFF), static_cast<char>((id >> 8) & 0xFF), '\0', '\0'};
    };
    const std::string none(4, '\0');
    writeStrings(root / "With");
    fo4ide::plugin::RadiclePluginBackend present;
    loadPluginBytes(present, root / "With", racePlugin(0x80, idBytes(10), none));
    CHECK(unresolved(present).empty());
    CHECK(unavailable(present).empty());
    fo4ide::plugin::RadiclePluginBackend missing;
    loadPluginBytes(missing, root / "With", racePlugin(0x80, idBytes(99), none));
    const auto rows = unresolved(missing);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].at("Subrecord") == "FULL");
    CHECK(rows[0].at("FormKey") == "000800:Patch.esp");
    CHECK(unavailable(missing).empty());
    fo4ide::plugin::RadiclePluginBackend noTables;
    loadPluginBytes(noTables, root / "Without", racePlugin(0x80, idBytes(99), none));
    CHECK(unresolved(noTables).empty());
    const auto skipped = unavailable(noTables);
    REQUIRE(skipped.size() == 1);
    CHECK(skipped[0].at("Severity") == "warning");
    CHECK(skipped[0].at("Plugin") == "Patch.esp");
}

TEST_CASE("SearchRecords refreshes names after an archive replacement") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto archive = root / "Patch - Main.ba2";
    const auto writeName = [&](std::string_view name) {
        writeArchive(archive, "Strings\\Patch_en.STRINGS",
                     fo4::localization::write_string_table({StringTableKind::strings, {{10, rawBytes(name)}}}));
    };
    writeName("FirstName");
    fo4ide::plugin::RadiclePluginBackend backend;
    const std::string id{static_cast<char>(10), '\0', '\0', '\0'};
    loadPluginBytes(backend, root, racePlugin(0x80, id, id));
    const auto search = [&](const char* name) {
        return backend.invoke("backend.SearchRecords", nlohmann::json::array({name, "", "", "", "", "", "", "", 500, "en"}));
    };
    auto first = search("FirstName");
    REQUIRE(first.has_value());
    CHECK_FALSE(nlohmann::json::parse(first->get<std::string>()).empty());
    writeName("ReplacementName");
    auto second = search("ReplacementName");
    REQUIRE(second.has_value());
    CHECK_FALSE(nlohmann::json::parse(second->get<std::string>()).empty());
}

TEST_CASE("GetStrings filters by text or id, pages, and caps the limit") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeStrings(root);
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlugin(backend, root);

    const auto byText = rowsOf(backend, "GetStrings", nlohmann::json::array(
        {"Patch.esp", "", "STRINGS", "apple", 0, 200}));
    CHECK(byText["total"] == 2);
    REQUIRE(byText["rows"].size() == 2);
    CHECK(byText["rows"][0]["id"] == 10);
    CHECK(byText["rows"][0]["text"] == "Apple pie");
    CHECK(byText["rows"][1]["id"] == 30);

    const auto byId = rowsOf(backend, "GetStrings", nlohmann::json::array(
        {"Patch.esp", "", "STRINGS", "40", 0, 200}));
    CHECK(byId["total"] == 1);
    REQUIRE(byId["rows"].size() == 1);
    CHECK(byId["rows"][0]["text"] == "Date");

    const auto paged = rowsOf(backend, "GetStrings", nlohmann::json::array(
        {"Patch.esp", "", "STRINGS", "", 1, 2}));
    CHECK(paged["total"] == 5);
    CHECK(paged["offset"] == 1);
    REQUIRE(paged["rows"].size() == 2);
    CHECK(paged["rows"][0]["id"] == 20);
    CHECK(paged["rows"][1]["id"] == 30);

    const auto capped = rowsOf(backend, "GetStrings", nlohmann::json::array(
        {"Patch.esp", "", "STRINGS", "", 0, 100000}));
    CHECK(capped["limit"] == 1000);

    const auto dl = rowsOf(backend, "GetStrings", nlohmann::json::array(
        {"Patch.esp", "", "DLSTRINGS", "", 0, 200}));
    REQUIRE(dl["rows"].size() == 1);
    CHECK(dl["rows"][0]["text"] == "Long description");

    CHECK_FALSE(backend.invoke("strings.GetStrings", nlohmann::json::array(
        {"Patch.esp", "", "ILSTRINGS", "", 0, 200})).has_value());
}

TEST_CASE("LookupString returns the text for an id in each table that has it") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeStrings(root);
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlugin(backend, root);

    const auto found = rowsOf(backend, "LookupString", nlohmann::json::array({"Patch.esp", "", 20}));
    REQUIRE(found.size() == 1);
    CHECK(found[0]["kind"] == "STRINGS");
    CHECK(found[0]["text"] == "Banana");

    const auto german = rowsOf(backend, "LookupString", nlohmann::json::array({"Patch.esp", "de", 10}));
    REQUIRE(german.size() == 1);
    CHECK(german[0]["text"] == "Apfel");

    const auto missing = rowsOf(backend, "LookupString", nlohmann::json::array({"Patch.esp", "", 999}));
    CHECK(missing.empty());

    CHECK_FALSE(backend.invoke("strings.LookupString",
                               nlohmann::json::array({"Patch.esp", "", "x"})).has_value());
}

TEST_CASE("ListStringTables matches loose table names case-insensitively") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    std::filesystem::create_directories(root / "Strings");
    fo4::localization::write_string_table_file(
        {StringTableKind::strings, {{7, rawBytes("Folded")}}},
        root / "Strings" / "mod_EN.strings");
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlugin(backend, root, "mod.esp");

    const auto rows = tablesOf(backend, nlohmann::json::array({"mod.esp", "EN"}));
    REQUIRE(rows.size() == 1);
    CHECK(rows[0]["kind"] == "STRINGS");
    CHECK(rows[0]["source"] == "loose");
    CHECK(rows[0]["path"].get<std::string>().ends_with("mod_EN.strings"));

    const auto text = rowsOf(backend, "LookupString", nlohmann::json::array({"mod.esp", "EN", 7}));
    REQUIRE(text.size() == 1);
    CHECK(text[0]["text"] == "Folded");
}

TEST_CASE("ListStringTables and GetStrings read tables packed in the data directory's archives") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto data = root / "Data";
    writeArchive(data / "Patch - Main.ba2", "Strings\\Patch_es.STRINGS",
                 fo4::localization::write_string_table(
                     {StringTableKind::strings, {{10, rawBytes("Manzana")}}}));
    fo4ide::plugin::RadiclePluginBackend backend;
    backend.setDataDirectory(data);
    loadPlugin(backend, root);

    const auto tables = tablesOf(backend, nlohmann::json::array({"Patch.esp", "es"}));
    REQUIRE(tables.size() == 1);
    CHECK(tables[0]["kind"] == "STRINGS");
    CHECK(tables[0]["source"] == "Patch - Main.ba2");
    CHECK(tables[0]["count"] == 1);

    const auto page = rowsOf(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "es", "STRINGS", "", 0, 200}));
    REQUIRE(page["rows"].size() == 1);
    CHECK(page["rows"][0]["text"] == "Manzana");

    const auto english = tablesOf(backend, nlohmann::json::array({"Patch.esp", ""}));
    CHECK(english.empty());
}

TEST_CASE("ListStringTables and GetStrings read archives that sit beside the plugin") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeArchive(root / "Patch - Main.ba2", "Strings\\Patch_es.STRINGS",
                 fo4::localization::write_string_table(
                     {StringTableKind::strings, {{10, rawBytes("Manzana")}}}));
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlugin(backend, root);

    const auto tables = tablesOf(backend, nlohmann::json::array({"Patch.esp", "es"}));
    REQUIRE(tables.size() == 1);
    CHECK(tables[0]["source"] == "Patch - Main.ba2");

    const auto page = rowsOf(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "es", "STRINGS", "", 0, 200}));
    REQUIRE(page["rows"].size() == 1);
    CHECK(page["rows"][0]["text"] == "Manzana");
}

TEST_CASE("A plugin folder archive shadows the data directory copy of the same name") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto data = root / "Data";
    writeArchive(data / "Patch - Main.ba2", "Strings\\Patch_es.STRINGS",
                 fo4::localization::write_string_table(
                     {StringTableKind::strings, {{10, rawBytes("Data copy")}}}));
    writeArchive(root / "Patch - Main.ba2", "Strings\\Patch_es.STRINGS",
                 fo4::localization::write_string_table(
                     {StringTableKind::strings, {{10, rawBytes("Manzana")}}}));
    fo4ide::plugin::RadiclePluginBackend backend;
    backend.setDataDirectory(data);
    loadPlugin(backend, root);

    const auto tables = tablesOf(backend, nlohmann::json::array({"Patch.esp", "es"}));
    REQUIRE(tables.size() == 1);
    CHECK(tables[0]["source"] == "Patch - Main.ba2");

    const auto page = rowsOf(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "es", "STRINGS", "", 0, 200}));
    REQUIRE(page["rows"].size() == 1);
    CHECK(page["rows"][0]["text"] == "Manzana");
}

TEST_CASE("A plugin folder archive shadows a data directory copy whose name differs only in case") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto data = root / "Data";
    writeArchive(data / "Patch - Main.ba2", "Strings\\Patch_es.STRINGS",
                 fo4::localization::write_string_table(
                     {StringTableKind::strings, {{10, rawBytes("Data copy")}}}));
    writeArchive(root / "PATCH - MAIN.ba2", "Strings\\Patch_es.STRINGS",
                 fo4::localization::write_string_table(
                     {StringTableKind::strings, {{10, rawBytes("Manzana")}}}));
    fo4ide::plugin::RadiclePluginBackend backend;
    backend.setDataDirectory(data);
    loadPlugin(backend, root);

    const auto tables = tablesOf(backend, nlohmann::json::array({"Patch.esp", "es"}));
    REQUIRE(tables.size() == 1);
    CHECK(tables[0]["source"] == "PATCH - MAIN.ba2");

    const auto page = rowsOf(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "es", "STRINGS", "", 0, 200}));
    REQUIRE(page["rows"].size() == 1);
    CHECK(page["rows"][0]["text"] == "Manzana");
}

TEST_CASE("ListStringTables still lists loose tables when a data directory archive is unreadable") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeStrings(root);
    const auto data = root / "Data";
    std::filesystem::create_directories(data);
    {
        std::ofstream junk(data / "Patch - Junk.ba2", std::ios::binary);
        junk << "not an archive";
    }
    fo4ide::plugin::RadiclePluginBackend backend;
    backend.setDataDirectory(data);
    loadPlugin(backend, root);

    const auto tables = tablesOf(backend, nlohmann::json::array({"Patch.esp", ""}));
    REQUIRE(tables.size() == 2);
    CHECK(tables[0]["source"] == "loose");
    CHECK(tables[1]["source"] == "loose");

    const auto skipped = rowsOf(backend, "ListStringTables", nlohmann::json::array({"Patch.esp", ""}))["skippedArchives"];
    REQUIRE(skipped.size() == 1);
    CHECK(skipped[0]["path"].get<std::string>().ends_with("Patch - Junk.ba2"));
    CHECK_FALSE(skipped[0]["reason"].get<std::string>().empty());
}

TEST_CASE("String RPC arguments are validated with distinct error types") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeStrings(root);
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlugin(backend, root);

    for (const std::string language : {"e n", "../x", "en-US"}) {
        const auto refused = backend.invoke("strings.ListStringTables",
                                            nlohmann::json::array({"Patch.esp", language}));
        REQUIRE_FALSE(refused.has_value());
        CHECK(refused.error().type == "InvalidStringLanguage");
    }

    const auto noName = backend.invoke("strings.ListStringTables", nlohmann::json::array({"", "en"}));
    REQUIRE_FALSE(noName.has_value());
    CHECK(noName.error().type == "PluginMissing");

    const auto notLoaded = backend.invoke("strings.ListStringTables", nlohmann::json::array({"Missing.esp", ""}));
    REQUIRE_FALSE(notLoaded.has_value());
    CHECK(notLoaded.error().type == "PluginNotLoaded");

    const auto absent = backend.invoke("strings.GetStrings", nlohmann::json::array(
        {"Patch.esp", "", "ILSTRINGS", "", 0, 200}));
    REQUIRE_FALSE(absent.has_value());
    CHECK(absent.error().type == "StringTableUnavailable");
    CHECK(absent.error().message.find("No ILSTRINGS table for Patch.esp in language en") != std::string::npos);

    const auto badIds = nlohmann::json::array({"x", -1, 4294967296, 1.5, nullptr});
    for (const auto& id : badIds) {
        const auto refused = backend.invoke("strings.LookupString",
                                            nlohmann::json::array({"Patch.esp", "", id}));
        REQUIRE_FALSE(refused.has_value());
        CHECK(refused.error().type == "InvalidStringId");
    }

    const auto badLanguage = backend.invoke("strings.LookupString",
                                            nlohmann::json::array({"Patch.esp", "a b", 7}));
    REQUIRE_FALSE(badLanguage.has_value());
    CHECK(badLanguage.error().type == "InvalidStringLanguage");
}

TEST_CASE("GetStrings clamps offset and limit and falls back on non-integer paging values") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeStrings(root);
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlugin(backend, root);

    const auto low = rowsOf(backend, "GetStrings", nlohmann::json::array(
        {"Patch.esp", "", "STRINGS", "", -5, 0}));
    CHECK(low["offset"] == 0);
    CHECK(low["limit"] == 1);
    CHECK(low["total"] == 5);
    REQUIRE(low["rows"].size() == 1);

    const auto high = rowsOf(backend, "GetStrings", nlohmann::json::array(
        {"Patch.esp", "", "STRINGS", "", 2000000, -7}));
    CHECK(high["offset"] == 1000000);
    CHECK(high["limit"] == 1);
    CHECK(high["total"] == 5);
    CHECK(high["rows"].empty());

    const auto fallback = rowsOf(backend, "GetStrings", nlohmann::json::array(
        {"Patch.esp", "", "STRINGS", "", 1.5, "9"}));
    CHECK(fallback["offset"] == 0);
    CHECK(fallback["limit"] == 200);
    CHECK(fallback["rows"].size() == 5);
}

TEST_CASE("String archive cache follows the archive when it changes or disappears") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto data = root / "Data";
    const auto archive = data / "Patch - Main.ba2";
    writeArchive(archive, "Strings\\Patch_es.STRINGS",
                 fo4::localization::write_string_table(
                     {StringTableKind::strings, {{10, rawBytes("Manzana")}}}));
    fo4ide::plugin::RadiclePluginBackend backend;
    backend.setDataDirectory(data);
    loadPlugin(backend, root);

    const auto first = rowsOf(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "es", "STRINGS", "", 0, 200}));
    REQUIRE(first["rows"].size() == 1);
    CHECK(first["rows"][0]["text"] == "Manzana");

    const auto original = std::filesystem::last_write_time(archive);
    writeArchive(archive, "Strings\\Patch_es.STRINGS",
                 fo4::localization::write_string_table(
                     {StringTableKind::strings, {{10, rawBytes("Pera de agua")}}}));
    std::filesystem::last_write_time(archive, original + std::chrono::seconds(2));
    const auto changed = rowsOf(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "es", "STRINGS", "", 0, 200}));
    REQUIRE(changed["rows"].size() == 1);
    CHECK(changed["rows"][0]["text"] == "Pera de agua");

    std::filesystem::remove(archive);
    const auto gone = tablesOf(backend, nlohmann::json::array({"Patch.esp", "es"}));
    CHECK(gone.empty());
}

TEST_CASE("A corrupt loose string table is reported as StringTableInvalid") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    std::filesystem::create_directories(root / "Strings");
    {
        std::ofstream stream(root / "Strings" / "Patch_en.STRINGS", std::ios::binary);
        stream.write("\xE8\x03\x00\x00\x00\x00\x00\x00", 8);
    }
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlugin(backend, root);

    const auto refused = backend.invoke("strings.ListStringTables", nlohmann::json::array({"Patch.esp", ""}));
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().type == "StringTableInvalid");
    CHECK(refused.error().message.starts_with("could not read string tables: "));
    CHECK(refused.error().message.find("Patch_en.STRINGS") != std::string::npos);
}

TEST_CASE("Staged string edits save as loose files and keep untouched ids byte-identical") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeStrings(root);
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlugin(backend, root);
    backend.testSetJournalRoot(root / "journal");
    const auto path = root / "Strings" / "Patch_en.STRINGS";
    const auto original = fo4::localization::read_string_table_file(path, StringTableKind::strings);

    REQUIRE(backend.invoke("strings.SetString", nlohmann::json::array({"Patch.esp", "", "STRINGS", 10, "Apple tart"})).has_value());
    const auto added = rowsOf(backend, "AddString", nlohmann::json::array({"Patch.esp", "", "STRINGS", "Fig"}));
    CHECK(added["id"] == 1001);
    REQUIRE(backend.invoke("strings.RemoveString", nlohmann::json::array({"Patch.esp", "", "STRINGS", 50})).has_value());

    const auto staged = tablesOf(backend, nlohmann::json::array({"Patch.esp", ""}));
    REQUIRE(staged.size() == 2);
    CHECK(staged[0]["pending"] == true);
    CHECK_FALSE(staged[1].contains("pending"));
    const auto page = rowsOf(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "", "STRINGS", "", 0, 200}));
    CHECK(page["pending"] == true);
    REQUIRE(page["rows"].size() == 5);
    CHECK(page["rows"][0]["text"] == "Apple tart");
    CHECK(page["rows"][4]["id"] == 1001);

    REQUIRE(backend.invoke("strings.SaveStringTables", nlohmann::json::array({"Patch.esp", ""})).has_value());
    const auto saved = fo4::localization::read_string_table_file(path, StringTableKind::strings);
    REQUIRE(saved.entries.size() == 5);
    CHECK(fo4::localization::find_string(saved, 50) == nullptr);
    REQUIRE(fo4::localization::find_string(saved, 10) != nullptr);
    CHECK(fo4::localization::find_string(saved, 10)->text == rawBytes("Apple tart"));
    CHECK(fo4::localization::find_string(saved, 1001)->text == rawBytes("Fig"));
    for (const std::uint32_t id : {20u, 30u, 40u}) {
        REQUIRE(fo4::localization::find_string(original, id) != nullptr);
        REQUIRE(fo4::localization::find_string(saved, id) != nullptr);
        CHECK(fo4::localization::find_string(saved, id)->text == fo4::localization::find_string(original, id)->text);
    }
    const auto after = tablesOf(backend, nlohmann::json::array({"Patch.esp", ""}));
    CHECK_FALSE(after[0].contains("pending"));
}

TEST_CASE("Discard drops staged string edits so reads show the saved table again") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeStrings(root);
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlugin(backend, root);

    REQUIRE(backend.invoke("strings.SetString", nlohmann::json::array({"Patch.esp", "", "STRINGS", 10, "Edited"})).has_value());
    REQUIRE(backend.invoke("strings.DiscardStringEdits", nlohmann::json::array({"Patch.esp", ""})).has_value());

    const auto page = rowsOf(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "", "STRINGS", "", 0, 200}));
    CHECK(page["rows"][0]["text"] == "Apple pie");
    CHECK_FALSE(page.contains("pending"));
    const auto tables = tablesOf(backend, nlohmann::json::array({"Patch.esp", ""}));
    CHECK_FALSE(tables[0].contains("pending"));
}

// Detects: discarding an independent AddString edit must preserve pending edits in other languages.
TEST_CASE("Discard independent string allocation preserves other languages") {
    const auto root = tempRoot(); Cleanup cleanup{root}; writeStrings(root);
    fo4ide::plugin::RadiclePluginBackend backend; loadPlugin(backend, root);
    REQUIRE(backend.invoke("strings.AddString", nlohmann::json::array({"Patch.esp", "en", "STRINGS", "Added"})).has_value());
    REQUIRE(backend.invoke("strings.SetString", nlohmann::json::array({"Patch.esp", "de", "STRINGS", 10, "Geaendert"})).has_value());
    REQUIRE(backend.invoke("strings.DiscardStringEdits", nlohmann::json::array({"Patch.esp", "en"})).has_value());
    const auto english = rowsOf(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "en", "STRINGS", "", 0, 200}));
    const auto german = rowsOf(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "de", "STRINGS", "", 0, 200}));
    CHECK_FALSE(english.contains("pending"));
    CHECK(german["pending"] == true);
    CHECK(german["rows"][0]["text"] == "Geaendert");
    REQUIRE(backend.invoke("strings.DiscardStringEdits", nlohmann::json::array({"Patch.esp", "de"})).has_value());
}

// Detects: a plugin-dependent localized edit must prevent discarding its table without blocking an unrelated language.
TEST_CASE("Discard respects plugin-dependent localized languages") {
    const auto root = tempRoot(); Cleanup cleanup{root}; writeStrings(root);
    fo4ide::plugin::RadiclePluginBackend backend; loadPlugin(backend, root);
    REQUIRE(backend.invokeBackend("CreateRecord", nlohmann::json::array({"Patch.esp", "QUST",
        nlohmann::json{{"editorId", "Localized"}, {"name", "New title"}}})).has_value());
    REQUIRE(backend.invoke("strings.SetString", nlohmann::json::array({"Patch.esp", "de", "STRINGS", 10, "Geaendert"})).has_value());
    REQUIRE(backend.invoke("strings.DiscardStringEdits", nlohmann::json::array({"Patch.esp", "de"})).has_value());
    const auto rejected = backend.invoke("strings.DiscardStringEdits", nlohmann::json::array({"Patch.esp", "en"}));
    REQUIRE_FALSE(rejected.has_value());
    CHECK(rejected.error().type == "LocalizedPendingPluginEdit");
    const auto english = rowsOf(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "en", "STRINGS", "", 0, 200}));
    CHECK(english["pending"] == true);
}

// Detects: removing or replacing a newly referenced string ID must be refused while nonconflicting edits remain available.
TEST_CASE("String removals and imports preserve newly staged plugin references") {
    const auto root = tempRoot(); Cleanup cleanup{root}; writeStrings(root);
    fo4ide::plugin::RadiclePluginBackend backend; loadPlugin(backend, root);
    REQUIRE(backend.invokeBackend("CreateRecord", nlohmann::json::array({"Patch.esp", "QUST",
        nlohmann::json{{"editorId", "Localized"}, {"name", "New title"}}})).has_value());
    const auto removed = backend.invoke("strings.RemoveString", nlohmann::json::array({"Patch.esp", "en", "STRINGS", 1001}));
    REQUIRE_FALSE(removed.has_value());
    CHECK(removed.error().type == "LocalizedStringInUse");
    REQUIRE(backend.invoke("strings.ImportStrings", nlohmann::json::array({"Patch.esp", "en", "STRINGS", R"({"rows":[{"id":20,"text":"Changed"}]})", "merge"})).has_value());
    REQUIRE(backend.invoke("strings.RemoveString", nlohmann::json::array({"Patch.esp", "en", "STRINGS", 10})).has_value());
    const auto unsafe = backend.invoke("strings.ImportStrings", nlohmann::json::array({"Patch.esp", "en", "STRINGS", R"({"rows":[]})", "replace"}));
    REQUIRE_FALSE(unsafe.has_value());
    CHECK(unsafe.error().type == "LocalizedStringInUse");
    REQUIRE(backend.invoke("strings.ImportStrings", nlohmann::json::array({"Patch.esp", "en", "STRINGS",
        R"({"rows":[{"id":1001,"text":"New title"}]})", "replace"})).has_value());
}

TEST_CASE("Staged string edits block a LoadMo2 or OpenPlugin reload without discardPending instead of dropping them (regression: silent loss of staged strings on reload)") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeStrings(root);
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlugin(backend, root);
    REQUIRE(backend.invoke("strings.SetString", nlohmann::json::array({"Patch.esp", "", "STRINGS", 10, "Edited"})).has_value());

    const auto path = root / "Patch.esp";
    auto environment = nlohmann::json{{"plugins", nlohmann::json::array({{
        {"name", "Patch.esp"},
        {"path", path.string()},
        {"source", "PluginStrings"},
        {"resolved", true}
    }})}};
    const auto reloaded = backend.invoke("environment.LoadMo2", environment);
    REQUIRE_FALSE(reloaded.has_value());
    CHECK(reloaded.error().type == "PluginHasPendingChanges");
    const auto reopened = backend.invoke("backend.OpenPlugin", nlohmann::json::array({path.string()}));
    REQUIRE_FALSE(reopened.has_value());
    CHECK(reopened.error().type == "PluginHasPendingChanges");
    const auto kept = rowsOf(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "", "STRINGS", "", 0, 200}));
    CHECK(kept["rows"][0]["text"] == "Edited");
    CHECK(kept["pending"] == true);
    const auto listed = backend.invoke("appInterop.GetPlugins", nlohmann::json::array());
    REQUIRE(listed.has_value());
    CHECK(nlohmann::json::parse(listed->get<std::string>())[0]["Pending"] == true);

    environment["discardPending"] = true;
    REQUIRE(backend.invoke("environment.LoadMo2", environment).has_value());
    const auto discarded = tablesOf(backend, nlohmann::json::array({"Patch.esp", ""}));
    CHECK_FALSE(discarded[0].contains("pending"));
}

TEST_CASE("ClosePlugin refuses a plugin with staged string edits unless discard is set (regression: closing dropped staged strings silently)") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeStrings(root);
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlugin(backend, root);
    REQUIRE(backend.invoke("strings.SetString", nlohmann::json::array({"Patch.esp", "", "STRINGS", 10, "Edited"})).has_value());

    const auto refused = backend.invoke("backend.ClosePlugin", nlohmann::json::array({"Patch.esp"}));
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().type == "PluginHasPendingChanges");
    const auto kept = rowsOf(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "", "STRINGS", "", 0, 200}));
    CHECK(kept["rows"][0]["text"] == "Edited");

    REQUIRE(backend.invoke("backend.ClosePlugin", nlohmann::json::array({"Patch.esp", true})).has_value());
    const auto gone = backend.invoke("backend.ClosePlugin", nlohmann::json::array({"Patch.esp"}));
    REQUIRE_FALSE(gone.has_value());
    CHECK(gone.error().type == "PluginNotLoaded");
}

TEST_CASE("LoadMo2 discardPending refuses a string edit staged after consent instead of dropping it (regression: staged string edit made after consent was silently discarded)") {
#ifdef FO4IDE_TEST_HOOKS
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeStrings(root);
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlugin(backend, root);

    auto environment = nlohmann::json{{"plugins", nlohmann::json::array({{
        {"name", "Patch.esp"},
        {"path", (root / "Patch.esp").string()},
        {"source", "PluginStrings"},
        {"resolved", true}
    }})}};
    environment["discardPending"] = true;

    stringEditBackend = &backend;
    fo4ide::plugin::setLoadMo2AfterPendingCheckHook(&stageStringEditInHook);
    const auto reloaded = backend.invoke("environment.LoadMo2", environment);
    fo4ide::plugin::setLoadMo2AfterPendingCheckHook(nullptr);

    CHECK(stringEditStagedInHook);
    REQUIRE_FALSE(reloaded.has_value());
    CHECK(reloaded.error().type == "PluginHasPendingChanges");
    const auto kept = rowsOf(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "", "STRINGS", "", 0, 200}));
    CHECK(kept["pending"] == true);
    CHECK(kept["rows"][0]["text"] == "Late edit");
#else
    SUCCEED("FO4IDE_TEST_HOOKS is required for the LoadMo2 string edit consent race");
#endif
}

TEST_CASE("DiscardPlugin on a clean plugin drops its staged string edits (regression: discardPlugin returned early and left the string edit pending)") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeStrings(root);
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlugin(backend, root);
    REQUIRE(backend.invoke("strings.SetString", nlohmann::json::array({"Patch.esp", "", "STRINGS", 10, "Edited"})).has_value());

    const auto discarded = backend.invoke("backend.DiscardPlugin", nlohmann::json::array({"Patch.esp"}));
    REQUIRE(discarded.has_value());

    const auto listed = backend.invoke("appInterop.GetPlugins", nlohmann::json::array());
    REQUIRE(listed.has_value());
    CHECK(nlohmann::json::parse(listed->get<std::string>())[0]["Pending"] == false);
    const auto page = rowsOf(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "", "STRINGS", "", 0, 200}));
    CHECK(page["rows"][0]["text"] == "Apple pie");
    CHECK_FALSE(page.contains("pending"));
}

TEST_CASE("Editing and saving string tables in the backend Data folder is refused and leaves the file unchanged") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto data = root / "Data";
    writeStrings(data);
    fo4ide::plugin::RadiclePluginBackend backend;
    backend.setDataDirectory(data);
    loadPlugin(backend, data);

    const auto edit = backend.invoke("strings.SetString", nlohmann::json::array({"Patch.esp", "", "STRINGS", 10, "Edited"}));
    REQUIRE_FALSE(edit.has_value());
    CHECK(edit.error().type == "StringSavePathNotAllowed");

    const auto refused = backend.invoke("strings.SaveStringTables", nlohmann::json::array({"Patch.esp", ""}));
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().type == "StringSaveProtected");
    const auto onDisk = fo4::localization::read_string_table_file(data / "Strings" / "Patch_en.STRINGS", StringTableKind::strings);
    REQUIRE(fo4::localization::find_string(onDisk, 10) != nullptr);
    CHECK(fo4::localization::find_string(onDisk, 10)->text == rawBytes("Apple pie"));
}

// Detects: Korean or emoji text in an English string table refused or saved as anything but UTF-8, and Windows-1252 text losing its one-byte form.
TEST_CASE("English string text outside Windows-1252 is saved as UTF-8, and Windows-1252 text is saved as one byte") {
    const std::string korean = "\xEA\xB0\x81\xEB\xAA\xA9 \xED\x95\x9C\xEA\xB8\x80 \xED\x85\x8C\xEC\x8A\xA4\xED\x8A\xB8 \xE2\x82\xAC \xE2\x80\x94 \xF0\x9F\x98\x80";
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeStrings(root);
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlugin(backend, root);
    backend.testSetJournalRoot(root / "journal");

    REQUIRE(backend.invoke("strings.SetString", nlohmann::json::array({"Patch.esp", "", "STRINGS", 10, korean})).has_value());
    REQUIRE(backend.invoke("strings.SaveStringTables", nlohmann::json::array({"Patch.esp", ""})).has_value());
    const auto utf8 = fo4::localization::read_string_table_file(root / "Strings" / "Patch_en.STRINGS", StringTableKind::strings);
    REQUIRE(fo4::localization::find_string(utf8, 10) != nullptr);
    CHECK(fo4::localization::find_string(utf8, 10)->text == rawBytes(korean));
    const auto shown = rowsOf(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "", "STRINGS", "", 0, 200}));
    CHECK(shown["rows"][0]["text"] == korean);

    REQUIRE(backend.invoke("strings.SetString", nlohmann::json::array({"Patch.esp", "", "STRINGS", 10, "Caf\xC3\xA9"})).has_value());
    REQUIRE(backend.invoke("strings.SaveStringTables", nlohmann::json::array({"Patch.esp", ""})).has_value());
    const auto saved = fo4::localization::read_string_table_file(root / "Strings" / "Patch_en.STRINGS", StringTableKind::strings);
    REQUIRE(fo4::localization::find_string(saved, 10) != nullptr);
    auto expected = rawBytes("Caf");
    expected.push_back(std::byte{0xE9});
    CHECK(fo4::localization::find_string(saved, 10)->text == expected);
}

void writeLocalizedQuestPlugin(const std::filesystem::path& path) {
    fo4::test::ByteWriter out;
    const auto tes4 = fo4::test::begin_record(out, "TES4", 0x80, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(0);
    hedr.u32(0x800);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);
    const auto grup = fo4::test::begin_group(out, "QUST", 0);
    const auto record = fo4::test::begin_record(out, "QUST", 0, 0x01000800);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"Title\0", 6});
    fo4::test::ByteWriter full;
    full.u32(10);
    fo4::test::write_subrecord(out, "FULL", full.bytes);
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, grup);
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
}

TEST_CASE("Removing a string used by a loaded record is refused") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeStrings(root);
    const auto plugin = root / "Patch.esp";
    writeLocalizedQuestPlugin(plugin);
    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", nlohmann::json{{"plugins", nlohmann::json::array({{
        {"name", "Patch.esp"}, {"path", plugin.string()}, {"source", "PluginStrings"}, {"resolved", true}
    }})}}).has_value());

    const auto refused = backend.invoke("strings.RemoveString",
        nlohmann::json::array({"Patch.esp", "en", "STRINGS", 10}));
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().type == "LocalizedStringInUse");
    const auto page = rowsOf(backend, "GetStrings", nlohmann::json::array(
        {"Patch.esp", "en", "STRINGS", "", 0, 200}));
    CHECK(page["total"] == 5);
}

TEST_CASE("Import replace with a duplicate id is rejected and stages nothing") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeStrings(root);
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlugin(backend, root);

    const std::string listing = R"({"rows":[{"id":10,"text":"A"},{"id":10,"text":"B"}]})";
    const auto refused = backend.invoke("strings.ImportStrings", nlohmann::json::array({"Patch.esp", "", "STRINGS", listing, "replace"}));
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().type == "ImportDuplicateId");

    const auto page = rowsOf(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "", "STRINGS", "", 0, 200}));
    CHECK(page["total"] == 5);
    CHECK(page["rows"][0]["text"] == "Apple pie");
    CHECK_FALSE(page.contains("pending"));
}

TEST_CASE("Import merge keeps explicit ids below the next free id and exports rows in id order") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeStrings(root);
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlugin(backend, root);
    backend.testSetJournalRoot(root / "journal");

    const std::string listing = R"({"rows":[{"id":7,"text":"Seven"},{"id":10,"text":"Apple tart"}]})";
    REQUIRE(backend.invoke("strings.ImportStrings", nlohmann::json::array({"Patch.esp", "", "STRINGS", listing, "merge"})).has_value());

    const auto exported = rowsOf(backend, "ExportStrings", nlohmann::json::array({"Patch.esp", "", "STRINGS"}));
    CHECK(exported["kind"] == "STRINGS");
    REQUIRE(exported["rows"].size() == 6);
    CHECK(exported["rows"][0]["id"] == 7);
    CHECK(exported["rows"][0]["text"] == "Seven");
    CHECK(exported["rows"][1]["text"] == "Apple tart");
    CHECK(exported["rows"][2]["text"] == "Banana");

    REQUIRE(backend.invoke("strings.SaveStringTables", nlohmann::json::array({"Patch.esp", ""})).has_value());
    const auto saved = fo4::localization::read_string_table_file(root / "Strings" / "Patch_en.STRINGS", StringTableKind::strings);
    REQUIRE(fo4::localization::find_string(saved, 7) != nullptr);
    CHECK(fo4::localization::find_string(saved, 7)->text == rawBytes("Seven"));
    REQUIRE(fo4::localization::find_string(saved, 10) != nullptr);
    CHECK(fo4::localization::find_string(saved, 10)->text == rawBytes("Apple tart"));
}

TEST_CASE("LocalizePlugin stages the converted string tables and refuses a second localize") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPluginBytes(backend, root, racePlugin(0, nulTerminated("Race name"), nulTerminated("Race description")));

    const auto localized = backend.invoke("strings.LocalizePlugin", nlohmann::json::array({"Patch.esp", ""}));
    REQUIRE(localized.has_value());
    const auto payload = nlohmann::json::parse(localized->get<std::string>());
    CHECK(payload["converted"] == 2);
    CHECK(payload["emptyText"] == 0);
    CHECK(payload["pending"] == true);

    const auto names = rowsOf(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "", "STRINGS", "", 0, 200}));
    CHECK(names["total"] == 1);
    CHECK(names["rows"][0]["text"] == "Race name");
    const auto descriptions = rowsOf(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "", "DLSTRINGS", "", 0, 200}));
    CHECK(descriptions["total"] == 1);
    CHECK(descriptions["rows"][0]["text"] == "Race description");

    const auto again = backend.invoke("strings.LocalizePlugin", nlohmann::json::array({"Patch.esp", ""}));
    REQUIRE_FALSE(again.has_value());
    CHECK(again.error().type == "PluginAlreadyLocalized");
}

TEST_CASE("DelocalizePlugin resolves the staged string IDs back to inline text") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPluginBytes(backend, root, racePlugin(0, nulTerminated("Race name"), nulTerminated("Race description")));
    REQUIRE(backend.invoke("strings.LocalizePlugin", nlohmann::json::array({"Patch.esp", ""})).has_value());

    const auto restored = backend.invoke("strings.DelocalizePlugin", nlohmann::json::array({"Patch.esp", ""}));
    REQUIRE(restored.has_value());
    const auto payload = nlohmann::json::parse(restored->get<std::string>());
    CHECK(payload["converted"] == 2);

    const auto refused = backend.invoke("strings.DelocalizePlugin", nlohmann::json::array({"Patch.esp", ""}));
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().type == "PluginNotLocalized");

    // Detects: a delocalize that only cleared the flag, or wrote the wrong text back, left
    // records whose names were lost.
    const auto matrix = backend.invoke("backend.GetConflictMatrix", nlohmann::json::array({"000800:Patch.esp"}));
    REQUIRE(matrix.has_value());
    std::string full;
    std::string description;
    const auto parsed = nlohmann::json::parse(matrix->get<std::string>());
    for (const auto& row : parsed.at("Rows")) {
        const auto field = row.value("Field", std::string{});
        if (field == "Subrecords\\FULL[0]") full = row.at("Values").at(0).get<std::string>();
        if (field == "Subrecords\\DESC[0]") description = row.at("Values").at(0).get<std::string>();
    }
    CHECK(full == "10 B: 52 61 63 65 20 6E 61 6D 65 00");
    CHECK(description == "17 B: 52 61 63 65 20 64 65 73 63 72 69 70 74 69 6F 6E 00");
}

// Detects: discarding after a localize must be refused, or its staged tables are lost.
TEST_CASE("LocalizePlugin registers its language so the staged tables cannot be discarded") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPluginBytes(backend, root, racePlugin(0, nulTerminated("Race name"), nulTerminated("Race description")));
    REQUIRE(backend.invoke("strings.LocalizePlugin", nlohmann::json::array({"Patch.esp", ""})).has_value());

    const auto discarded = backend.invoke("strings.DiscardStringEdits", nlohmann::json::array({"Patch.esp", ""}));
    REQUIRE_FALSE(discarded.has_value());
    CHECK(discarded.error().type == "LocalizedPendingPluginEdit");

    const auto names = rowsOf(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "", "STRINGS", "", 0, 200}));
    CHECK(names["total"] == 1);
    CHECK(names["rows"][0]["text"] == "Race name");
    CHECK(names["pending"] == true);
}

TEST_CASE("DelocalizePlugin refuses a string ID that the tables do not hold") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPluginBytes(backend, root,
                    racePlugin(0x80, std::string_view{"\x01\x00\x00\x00", 4}, std::string_view{"\x00\x00\x00\x00", 4}));

    const auto refused = backend.invoke("strings.DelocalizePlugin", nlohmann::json::array({"Patch.esp", ""}));
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().type == "StringIdMissing");
}

TEST_CASE("LocalizePlugin refuses a field payload that is not a string and leaves the plugin plain") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPluginBytes(backend, root,
                    racePlugin(0, std::string_view{"\x01\x02\x03\x04", 4}, nulTerminated("Race description")));

    const auto refused = backend.invoke("strings.LocalizePlugin", nlohmann::json::array({"Patch.esp", ""}));
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().type == "LocalizedFieldUnconvertible");

    const auto notLocalized = backend.invoke("strings.DelocalizePlugin", nlohmann::json::array({"Patch.esp", ""}));
    REQUIRE_FALSE(notLocalized.has_value());
    CHECK(notLocalized.error().type == "PluginNotLocalized");
}
