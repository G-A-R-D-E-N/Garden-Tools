#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include <fo4ide/app/DiagnosticsTarget.hpp>
#include <fo4ide/assets/TextureResolver.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "../helpers/TempRoot.hpp"

using nlohmann::json;

namespace {

class CapturingBackend final : public fo4ide::plugin::IPluginBackend {
public:
    mutable std::string lastText;

    fo4ide::plugin::Capabilities capabilities() const noexcept override { return {.available = true}; }

    fo4ide::Result<json> invoke(std::string_view, const json&) override {
        return std::unexpected(fo4ide::Error{"Unused", "not used by crash log tests"});
    }

    fo4ide::Result<json> analyzeCrashLog(const std::string& text,
                                         std::shared_ptr<const fo4::archive::AssetResolver>) const override {
        lastText = text;
        return json{{"seen", text}};
    }
};

constexpr std::string_view kLog =
    "Fallout 4 v1.10.163\n"
    "Buffout 4 v1.26.2\n"
    "Unhandled exception \"EXCEPTION_ACCESS_VIOLATION\" at 0x7FF600D35930 Fallout4.exe+0D35930\n"
    "PLUGINS:\n"
    "\t[00]     Fallout4.esm\n"
    "\t[01]     Mod.esp\n";

}

TEST_CASE("AnalyzeCrashLog sends pasted text to the backend and prefers it over a path") {
    CapturingBackend backend;
    fo4ide::assets::TextureResolver textures;
    fo4ide::app::DiagnosticsTarget target(backend, textures);

    const auto result = target.invoke("AnalyzeCrashLog", json::array({"C:/missing/crash.log", "pasted log"}));
    REQUIRE(result.has_value());
    CHECK(backend.lastText == "pasted log");
    CHECK((*result)["seen"] == "pasted log");
}

TEST_CASE("AnalyzeCrashLog reads the file when only a path is given") {
    const auto root = std::filesystem::temp_directory_path() / ("fo4ide_crashlog_" + fo4ide_test::uniqueTempName());
    std::filesystem::create_directories(root);
    const auto file = root / "crash.log";
    std::ofstream(file, std::ios::binary) << kLog;

    CapturingBackend backend;
    fo4ide::assets::TextureResolver textures;
    fo4ide::app::DiagnosticsTarget target(backend, textures);
    const auto result = target.invoke("AnalyzeCrashLog", json::array({file.string(), ""}));
    std::error_code ec;
    std::filesystem::remove_all(root, ec);

    REQUIRE(result.has_value());
    CHECK(backend.lastText == kLog);
}

TEST_CASE("AnalyzeCrashLog refuses a call with neither a path nor text, and an unreadable path") {
    CapturingBackend backend;
    fo4ide::assets::TextureResolver textures;
    fo4ide::app::DiagnosticsTarget target(backend, textures);

    const auto none = target.invoke("AnalyzeCrashLog", json::array({"", ""}));
    REQUIRE_FALSE(none.has_value());
    CHECK(none.error().type == "CrashLogMissing");

    const auto unreadable = target.invoke("AnalyzeCrashLog", json::array({"Z:/no/such/dir/crash.log", ""}));
    REQUIRE_FALSE(unreadable.has_value());
    CHECK(unreadable.error().type == "CrashLogUnreadable");
}

TEST_CASE("The Radicle backend parses a log against an empty load order") {
    fo4ide::plugin::RadiclePluginBackend backend;
    const auto result = backend.analyzeCrashLog(std::string(kLog), nullptr);
    REQUIRE(result.has_value());
    CHECK((*result)["recognized"] == true);
    CHECK((*result)["crashModule"] == "Fallout4.exe");
    CHECK((*result)["logPlugins"].size() == 2);
    CHECK((*result)["loadOrderLoaded"] == false);
    CHECK((*result)["pluginDiff"]["missingNow"].empty());
    CHECK((*result)["findings"].empty());
    REQUIRE((*result)["warnings"].size() == 1);
    CHECK((*result)["warnings"][0] == "load a load order to resolve plugins and FormIDs");
    CHECK((*result)["assetsChecked"] == false);
}

TEST_CASE("The Radicle backend returns valid JSON for a Windows-1252 plugin name with object details") {
    const std::string log =
        "Fallout 4 v1.10.163\n"
        "Buffout 4 v1.26.2\n"
        "Unhandled exception \"EXCEPTION_STACK_OVERFLOW\" at 0x7FF600D35930 Fallout4.exe+0D35930\n"
        "SYSTEM SPECS:\n"
        "\tOS: Test OS\n"
        "\tGPU #1: Test GPU\n"
        "REGISTERS:\n"
        "\tRCX 0x1ECDBF9E6D0 (TESObjectREFR*)\n"
        "\t\tFlags: 0x00000020\n"
        "\t\tFormID: 0x01000801\n"
        "\t\tFormType: Reference (61)\n"
        "\t\tFile: \"Caf\xE9.esp\"\n"
        "\t\tModified by: Caf\xE9.esp -> Patch.esp\n"
        "\t\tScript: \"SampleScript\"\n"
        "MODULES:\n"
        "\tFallout4.exe 0x7FF600000000\n"
        "PLUGINS:\n"
        "\t[00]     Fallout4.esm\n"
        "\t[01]     Caf\xE9.esp\n";
    fo4ide::plugin::RadiclePluginBackend backend;
    const auto result = backend.analyzeCrashLog(log, nullptr);
    REQUIRE(result.has_value());
    std::string dumped;
    REQUIRE_NOTHROW(dumped = result->dump());
    CHECK(json::parse(dumped)["logPlugins"][1]["name"] == "Caf\xC3\xA9.esp");
    REQUIRE((*result)["formIds"].size() == 1);
    const auto& object = (*result)["formIds"][0]["objects"][0];
    CHECK(object["file"] == "Caf\xC3\xA9.esp");
    CHECK(object["flags"] == "0x00000020");
    CHECK(object["scripts"] == json::array({"SampleScript"}));
    CHECK(object["modifiedBy"] == json::array({"Caf\xC3\xA9.esp", "Patch.esp"}));
    CHECK((*result)["system"]["os"] == "Test OS");
    CHECK((*result)["system"]["gpus"] == json::array({"Test GPU"}));
    CHECK((*result)["logModules"][0]["name"] == "Fallout4.exe");
    REQUIRE((*result)["signatures"].size() == 1);
    CHECK((*result)["signatures"][0]["heuristic"] == "stack_overflow");
}
