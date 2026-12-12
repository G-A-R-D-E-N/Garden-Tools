#include "../helpers/TempRoot.hpp"
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4ide/app/PluginBackendTarget.hpp>
#include <fo4ide/mcp/McpServer.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>
#include <fo4ide/settings/Settings.hpp>

#include "../../apps/fo4ide/McpCatalog.hpp"

#include "plugin_bytes.hpp"

namespace {

struct Cleanup {
    std::filesystem::path root;
    ~Cleanup() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

std::vector<std::byte> baseMaster() {
    fo4::test::ByteWriter out;
    const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(0);
    hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);
    const auto group = fo4::test::begin_group(out, "WEAP", 0);
    const auto weapon = fo4::test::begin_record(out, "WEAP", 0, 0x00000800u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"BaseWeapon\0", 11});
    fo4::test::write_subrecord(out, "FULL", std::string_view{"Plain Sword\0", 12});
    fo4::test::end_record(out, weapon);
    fo4::test::end_group(out, group);
    return out.bytes;
}

struct Fixture {
    std::filesystem::path root = std::filesystem::temp_directory_path() / ("fo4ide_patcher_ini_" + fo4ide_test::uniqueTempName());
    Cleanup cleanup{root};
    fo4ide::plugin::RadiclePluginBackend backend;

    void load() {
        std::filesystem::create_directories(root);
        const auto bytes = baseMaster();
        std::ofstream stream(root / "Base.esm", std::ios::binary | std::ios::trunc);
        stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        stream.close();
        const nlohmann::json environment{{"plugins", nlohmann::json::array({nlohmann::json{
            {"name", "Base.esm"}, {"path", (root / "Base.esm").string()}, {"source", "PatcherIni"}, {"resolved", true}}})}};
        REQUIRE(backend.invoke("environment.LoadMo2", environment).has_value());
    }
};

nlohmann::json parse(const fo4ide::Result<nlohmann::json>& result) {
    if (!result.has_value()) INFO(result.error().type + ": " + result.error().message);
    REQUIRE(result.has_value());
    return nlohmann::json::parse(result->get<std::string>());
}

bool hasFinding(const nlohmann::json& result, std::size_t line, std::string_view code) {
    for (const auto& row : result.at("Diagnostics")) {
        if (row.at("Line").get<std::size_t>() == line && row.at("Code").get<std::string>() == code) return true;
    }
    return false;
}

}  // namespace

// Detects: patcher_ini_validate must run Radicle's load-order checks against the loaded plugins and report counts, not only syntax.
TEST_CASE("PatcherIniValidate reports load-order findings for the loaded plugins") {
    Fixture fixture;
    fixture.load();
    const auto result = parse(fixture.backend.invoke(
        "backend.PatcherIniValidate",
        nlohmann::json::array({"spid", "Spell = BaseWeapon\nItem = BaseWeapon\nItem = NoSuchThing\nBogus line\n", nullptr})));
    CHECK(result.at("Format") == "spid");
    CHECK(result.at("EnvironmentLoaded") == true);
    CHECK(hasFinding(result, 1, "wrong_record_type"));
    CHECK_FALSE(hasFinding(result, 2, "wrong_record_type"));
    CHECK(hasFinding(result, 3, "unresolved_form"));
    CHECK(hasFinding(result, 4, "malformed_line"));
    CHECK(result.at("Errors").get<int>() == 3);
}

// Detects: a path argument must be read from disk and its format taken from the _DISTR.ini or _SWAP.ini name when none is given.
TEST_CASE("PatcherIniValidate reads a file and infers the format from its name") {
    Fixture fixture;
    fixture.load();
    const auto path = fixture.root / "Mod_SWAP.ini";
    {
        std::ofstream stream(path, std::ios::binary);
        stream << "[Forms]\r\nBaseWeapon|NoSuchThing\r\n";
    }
    const auto result = parse(fixture.backend.invoke(
        "backend.PatcherIniValidate", nlohmann::json::array({"", nullptr, path.string()})));
    CHECK(result.at("Format") == "bos");
    CHECK(hasFinding(result, 2, "unresolved_form"));

    const auto missing = fixture.backend.invoke(
        "backend.PatcherIniValidate", nlohmann::json::array({"", nullptr, (fixture.root / "Nope_SWAP.ini").string()}));
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().type == "PatcherIniReadFailed");

    const auto noFormat = fixture.backend.invoke("backend.PatcherIniValidate", nlohmann::json::array({"", "x=1", nullptr}));
    REQUIRE_FALSE(noFormat.has_value());
    CHECK(noFormat.error().type == "PatcherIniFormatMissing");
}

// Detects: with no plugin loaded validation must still return the syntax findings, and the preview must refuse rather than report empty targets.
TEST_CASE("PatcherIni operations without a load order") {
    Fixture fixture;
    const auto validated = parse(fixture.backend.invoke(
        "backend.PatcherIniValidate", nlohmann::json::array({"robco", "spellsToAdd=Base.esm|000800\nbogus\n", nullptr})));
    CHECK(validated.at("EnvironmentLoaded") == false);
    CHECK(hasFinding(validated, 2, "malformed_segment"));
    CHECK_FALSE(hasFinding(validated, 1, "plugin_not_loaded"));

    const auto preview = fixture.backend.invoke(
        "backend.PatcherIniPreview", nlohmann::json::array({"robco", "spellsToAdd=Base.esm|000800\n", nullptr}));
    REQUIRE_FALSE(preview.has_value());
    CHECK(preview.error().type == "NoPluginsLoaded");
}

// Detects: the preview must list the winning record of each named form with its plugin, EditorID, name and type.
TEST_CASE("PatcherIniPreview lists the targeted records") {
    Fixture fixture;
    fixture.load();
    const auto result = parse(fixture.backend.invoke(
        "backend.PatcherIniPreview",
        nlohmann::json::array({"spid", "; note\nItem = 0x800~Base.esm|NONE|NONE|NONE|NONE|NONE|40\n", nullptr})));
    REQUIRE(result.at("Entries").size() == 1);
    const auto& entry = result.at("Entries")[0];
    CHECK(entry.at("Line") == 2);
    REQUIRE(entry.at("Targets").size() == 1);
    const auto& target = entry.at("Targets")[0];
    CHECK(target.at("FormKey") == "000800:Base.esm");
    CHECK(target.at("Plugin") == "Base.esm");
    CHECK(target.at("EditorID") == "BaseWeapon");
    CHECK(target.at("Name") == "Plain Sword");
    CHECK(target.at("Type") == "WEAP");
}

// Detects: the add-entry operation must return the whole new text with the entry under its section, and refuse a bad field set with a typed error.
TEST_CASE("PatcherIniAddEntry formats the line through Radicle") {
    Fixture fixture;
    const auto result = parse(fixture.backend.invoke(
        "backend.PatcherIniAddEntry",
        nlohmann::json::array({"bos", "[Forms]\nA|B\n", nlohmann::json::array({
            nlohmann::json::array({"section", "Forms"}), nlohmann::json::array({"original", "X"}),
            nlohmann::json::array({"swaps", "Y"})})})));
    CHECK(result.at("Text") == "[Forms]\nA|B\nX|Y\n");
    CHECK(result.at("Line") == "X|Y");
    CHECK(result.at("LineNumber") == 3);

    const auto dup = parse(fixture.backend.invoke(
        "backend.PatcherIniAddEntry",
        nlohmann::json::array({"bos", "[Forms]\nA|B\n[Other]\nX|Y\n", nlohmann::json::array({
            nlohmann::json::array({"section", "Forms"}), nlohmann::json::array({"original", "X"}),
            nlohmann::json::array({"swaps", "Y"})})})));
    CHECK(dup.at("LineNumber") == 3);

    const auto bad = fixture.backend.invoke(
        "backend.PatcherIniAddEntry",
        nlohmann::json::array({"bos", "", nlohmann::json::array({nlohmann::json::array({"section", "Forms"})})}));
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error().type == "PatcherIniEntryInvalid");

    const auto notPairs = fixture.backend.invoke("backend.PatcherIniAddEntry", nlohmann::json::array({"bos", "", "x"}));
    REQUIRE_FALSE(notPairs.has_value());
    CHECK(notPairs.error().type == "PatcherIniFieldsInvalid");
}

// Detects: patcher_ini_validate must be reachable through the real catalog and backend target, not only as a backend operation.
TEST_CASE("MCP patcher_ini_validate runs through the real catalog") {
    Fixture fixture;
    fixture.load();
    fo4ide::settings::Settings settings;
    fo4ide::settings::SharedSettings shared(settings);
    fo4ide::rpc::Dispatcher rpc;
    REQUIRE(rpc.registerTarget("backend", std::make_shared<fo4ide::app::PluginBackendTarget>(fixture.backend, "backend")).has_value());
    fo4ide::mcp::Registry registry;
    REQUIRE(fo4ide::app::registerCatalogTools(registry, rpc, {}, shared, [] { return std::vector<std::filesystem::path>{}; }));

    const auto validated = registry.call("patcher_ini_validate", {{"format", "robco"}, {"text", "spellsToAdd=Base.esm|000FFF\n"}});
    REQUIRE_FALSE(validated.isError);
    CHECK(hasFinding(nlohmann::json::parse(validated.text), 1, "unresolved_form"));

    const auto previewed = registry.call("patcher_ini_preview", {{"format", "spid"}, {"text", "Item = BaseWeapon\n"}});
    REQUIRE_FALSE(previewed.isError);
    CHECK(nlohmann::json::parse(previewed.text).at("Entries").size() == 1);
}
