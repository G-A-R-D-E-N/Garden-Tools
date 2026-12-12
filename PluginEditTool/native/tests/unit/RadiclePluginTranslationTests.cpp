#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4/localization/strings.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "plugin_bytes.hpp"
#include "../helpers/TempRoot.hpp"

namespace {

using fo4::localization::StringTableKind;

std::filesystem::path tempRoot() {
    return std::filesystem::temp_directory_path() / ("fo4ide_translation_" + fo4ide_test::uniqueTempName());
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
    for (const char ch : text) bytes.push_back(static_cast<std::byte>(ch));
    return bytes;
}

std::string nulTerminated(std::string_view text) {
    std::string out(text);
    out.push_back('\0');
    return out;
}

std::vector<std::byte> racePlugin(std::uint32_t tes4Flags, std::string_view full, std::string_view desc) {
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

void loadPluginBytes(fo4ide::plugin::RadiclePluginBackend& backend, const std::filesystem::path& root,
                     const std::vector<std::byte>& bytes) {
    const auto path = root / "Patch.esp";
    std::filesystem::create_directories(root);
    {
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    REQUIRE(backend.invoke(
        "environment.LoadMo2",
        nlohmann::json{{"plugins", nlohmann::json::array({{
            {"name", "Patch.esp"},
            {"path", path.string()},
            {"source", "PluginTranslation"},
            {"resolved", true}
        }})}}).has_value());
}

void loadPlainPlugin(fo4ide::plugin::RadiclePluginBackend& backend, const std::filesystem::path& root) {
    loadPluginBytes(backend, root, racePlugin(0, nulTerminated("Race name"), nulTerminated("Race description")));
}

void loadLocalizedPlugin(fo4ide::plugin::RadiclePluginBackend& backend, const std::filesystem::path& root) {
    std::filesystem::create_directories(root / "Strings");
    fo4::localization::write_string_table_file(
        {StringTableKind::strings, {{1, rawBytes("Race name")}}}, root / "Strings" / "Patch_en.STRINGS");
    fo4::localization::write_string_table_file(
        {StringTableKind::dlstrings, {{1, rawBytes("Race description")}}}, root / "Strings" / "Patch_en.DLSTRINGS");
    const std::string_view id{"\x01\x00\x00\x00", 4};
    loadPluginBytes(backend, root, racePlugin(0x80, id, id));
}

nlohmann::json call(fo4ide::plugin::RadiclePluginBackend& backend, const std::string& method, nlohmann::json args) {
    const auto value = backend.invoke("strings." + method, args);
    REQUIRE(value.has_value());
    return nlohmann::json::parse(value->get<std::string>());
}

}

// Detects: collect reporting the wrong key, dropping a field, or counting a blank row as translated; that must not happen.
TEST_CASE("TranslationCollect lists each translatable field with a stable key and its counts") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlainPlugin(backend, root);

    const auto all = call(backend, "TranslationCollect", nlohmann::json::array({"Patch.esp"}));

    CHECK(all["localized"] == false);
    CHECK(all["total"] == 2);
    CHECK(all["counts"]["untranslated"] == 2);
    CHECK(all["rows"][0]["key"] == "000800:Patch.esp|RACE|FULL|0");
    CHECK(all["rows"][0]["source"] == "Race name");
    CHECK(all["rows"][1]["key"] == "000800:Patch.esp|RACE|DESC|0");

    const auto filtered = call(backend, "TranslationCollect",
                               nlohmann::json::array({"Patch.esp", "", "", "descr", "untranslated"}));
    CHECK(filtered["total"] == 1);
    CHECK(filtered["rows"][0]["subrecord"] == "DESC");

    const auto exported = call(backend, "TranslationCollect",
                               nlohmann::json::array({"Patch.esp", "", "", "", "", 0, 200, "", "csv"}));
    CHECK(exported["export"]["text"].get<std::string>().starts_with("key,source,target,status"));
}

// Detects: a dry run that stages an edit, or an apply that skips a stale row or edits an unknown key; that must not happen.
TEST_CASE("TranslationApply stages inline edits only when it is not a dry run and skips stale rows") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlainPlugin(backend, root);
    const nlohmann::json rows = nlohmann::json::array({
        {{"key", "000800:Patch.esp|RACE|FULL|0"}, {"source", "Race name"}, {"target", "Nom de la race"}},
        {{"key", "000800:Patch.esp|RACE|DESC|0"}, {"source", "Old text"}, {"target", "Description"}},
        {{"key", "000999:Patch.esp|RACE|FULL|0"}, {"source", ""}, {"target", "x"}},
    });

    const auto dry = call(backend, "TranslationApply", nlohmann::json::array({"Patch.esp", rows, "en", "fr", true, true}));
    CHECK(dry["dryRun"] == true);
    CHECK(dry["counts"]["applied"] == 1);
    CHECK(dry["counts"]["stale"] == 1);
    CHECK(dry["counts"]["unknown_key"] == 1);
    CHECK_FALSE(dry.contains("pending"));
    CHECK(call(backend, "TranslationCollect", nlohmann::json::array({"Patch.esp"}))["rows"][0]["source"] == "Race name");

    const auto applied = call(backend, "TranslationApply", nlohmann::json::array({"Patch.esp", rows, "en", "fr"}));
    CHECK(applied["mode"] == "inline");
    CHECK(applied["applied"] == 1);
    CHECK(applied["pending"] == true);
    const auto after = call(backend, "TranslationCollect", nlohmann::json::array({"Patch.esp"}));
    CHECK(after["rows"][0]["source"] == "Nom de la race");
    CHECK(after["rows"][1]["source"] == "Race description");
}

// Detects: a localized apply that edits the source tables, drops a referenced ID, or allocates a new one; that must not happen.
TEST_CASE("TranslationApply on a localized plugin stages target tables with the same IDs") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    fo4ide::plugin::RadiclePluginBackend backend;
    loadLocalizedPlugin(backend, root);
    const nlohmann::json rows = nlohmann::json::array({
        {{"key", "000800:Patch.esp|RACE|FULL|0"}, {"source", "Race name"}, {"target", "Nom de la race"}},
    });

    const auto applied = call(backend, "TranslationApply", nlohmann::json::array({"Patch.esp", rows, "en", "fr"}));

    CHECK(applied["mode"] == "tables");
    CHECK(applied["applied"] == 1);
    CHECK(applied["filled"] == 1);
    CHECK(applied["pending"] == true);
    const auto french = call(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "fr", "STRINGS", "", 0, 200}));
    CHECK(french["total"] == 1);
    CHECK(french["rows"][0]["id"] == 1);
    CHECK(french["rows"][0]["text"] == "Nom de la race");
    const auto frenchDescription = call(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "fr", "DLSTRINGS", "", 0, 200}));
    CHECK(frenchDescription["rows"][0]["text"] == "Race description");
    const auto english = call(backend, "GetStrings", nlohmann::json::array({"Patch.esp", "en", "STRINGS", "", 0, 200}));
    CHECK(english["rows"][0]["text"] == "Race name");

    const auto collected = call(backend, "TranslationCollect", nlohmann::json::array({"Patch.esp", "en", "fr"}));
    CHECK(collected["counts"]["translated"] == 1);
    CHECK(collected["rows"][0]["target"] == "Nom de la race");
}

// Detects: applying a localized plugin into its own source language, or without a target language; that must not happen.
TEST_CASE("TranslationApply refuses a localized plugin without a different target language") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    fo4ide::plugin::RadiclePluginBackend backend;
    loadLocalizedPlugin(backend, root);
    const nlohmann::json rows = nlohmann::json::array({
        {{"key", "000800:Patch.esp|RACE|FULL|0"}, {"source", ""}, {"target", "x"}},
    });

    const auto same = backend.invoke("strings.TranslationApply", nlohmann::json::array({"Patch.esp", rows, "en", "en"}));
    REQUIRE_FALSE(same.has_value());
    CHECK(same.error().type == "TranslationSameLanguage");
    const auto missing = backend.invoke("strings.TranslationApply", nlohmann::json::array({"Patch.esp", rows}));
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().type == "TargetLanguageMissing");
}

// Detects: a dictionary built from two languages that gives no suggestion for a blank row; that must not happen.
TEST_CASE("TranslationDictionaryBuild feeds suggestions into TranslationCollect") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    fo4ide::plugin::RadiclePluginBackend backend;
    loadLocalizedPlugin(backend, root);
    fo4::localization::write_string_table_file(
        {StringTableKind::strings, {{1, rawBytes("Nom de race")}}}, root / "Strings" / "Patch_fr.STRINGS");

    const auto built = call(backend, "TranslationDictionaryBuild", nlohmann::json::array({"Patch.esp", "en", "fr"}));

    CHECK(built["name"] == "en>fr");
    CHECK(built["total"] == 1);
    CHECK(built["rows"][0]["source"] == "Race name");
    CHECK(built["rows"][0]["target"] == "Nom de race");
    const auto suggested = call(backend, "TranslationCollect",
                                nlohmann::json::array({"Patch.esp", "en", "", "", "", 0, 200, "en>fr"}));
    CHECK(suggested["rows"][0]["suggestion"] == "Nom de race");
    const auto missing = backend.invoke("strings.TranslationCollect",
                                        nlohmann::json::array({"Patch.esp", "en", "", "", "", 0, 200, "none"}));
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().type == "TranslationDictionaryMissing");
}

// Detects: rebuilding the same dictionary re-adds its pairs, inflating counts; that must not happen.
TEST_CASE("TranslationDictionaryBuild twice does not inflate counts") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    fo4ide::plugin::RadiclePluginBackend backend;
    loadLocalizedPlugin(backend, root);
    fo4::localization::write_string_table_file(
        {StringTableKind::strings, {{1, rawBytes("Nom de race")}}}, root / "Strings" / "Patch_fr.STRINGS");

    const auto args = nlohmann::json::array({"Patch.esp", "en", "fr"});
    call(backend, "TranslationDictionaryBuild", args);
    const auto again = call(backend, "TranslationDictionaryBuild", args);

    CHECK(again["total"] == 1);
    CHECK(again["rows"][0]["count"] == 1);
}

// Detects: an MCM helper that needs a loaded plugin, drops a row status, or rewrites keys it must not touch; that must not happen.
TEST_CASE("McmTranslation collects display text and applies rows to the config text") {
    fo4ide::plugin::RadiclePluginBackend backend;
    const std::string config =
        R"({"modName":"Mod","content":[{"text":"Enable","type":"switcher","id":"bEnable"},{"text":"$Key"}]})";

    const auto collected = call(backend, "McmTranslationCollect", nlohmann::json::array({config}));
    CHECK(collected["total"] == 2);
    CHECK(collected["rows"][0]["key"] == "/modName");
    CHECK(collected["rows"][1]["key"] == "/content/0/text");

    const nlohmann::json rows = nlohmann::json::array({
        {{"key", "/content/0/text"}, {"source", "Enable"}, {"target", "Activer"}},
        {{"key", "/content/0/id"}, {"source", ""}, {"target", "x"}},
        {{"key", "/modName"}, {"source", "Old"}, {"target", "Ancien"}},
    });
    const auto applied = call(backend, "McmTranslationApply", nlohmann::json::array({config, rows}));
    CHECK(applied["applied"] == 1);
    CHECK(applied["counts"]["unknown_key"] == 1);
    CHECK(applied["counts"]["stale"] == 1);
    const auto rewritten = nlohmann::json::parse(applied["json"].get<std::string>());
    CHECK(rewritten["content"][0]["text"] == "Activer");
    CHECK(rewritten["content"][0]["id"] == "bEnable");
    CHECK(rewritten["modName"] == "Mod");

    const auto broken = backend.invoke("strings.McmTranslationCollect", nlohmann::json::array({"{broken"}));
    REQUIRE_FALSE(broken.has_value());
    CHECK(broken.error().type == "McmConfigInvalid");
    const auto empty = backend.invoke("strings.McmTranslationApply", nlohmann::json::array({config, nlohmann::json::array()}));
    REQUIRE_FALSE(empty.has_value());
    CHECK(empty.error().type == "TranslationRowsEmpty");
}
