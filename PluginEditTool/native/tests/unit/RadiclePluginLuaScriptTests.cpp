#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4/plugin_core/reader.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>
#include <fo4ide/script/ScriptRunner.hpp>

#include "../../apps/fo4ide/ScriptCli.hpp"
#include "../helpers/TempRoot.hpp"

using fo4ide::script::RunHooks;
using fo4ide::script::RunOptions;
using fo4ide::script::RunStatus;

TEST_CASE("Lua runs end to end against the real Radicle backend") {
    const auto root = std::filesystem::temp_directory_path() / ("fo4ide_lua_" + fo4ide_test::uniqueTempName());
    struct Cleanup {
        std::filesystem::path root;
        ~Cleanup() {
            std::error_code ec;
            std::filesystem::remove_all(root, ec);
        }
    } cleanup{root};

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.setTrustedNewPluginRoot(root).has_value());
    REQUIRE(backend.createPlugin(nlohmann::json::array({"LuaSource"})).has_value());
    for (const char* edid : {"LuaEyesA", "LuaEyesB"}) {
        REQUIRE(backend.invokeBackend("CreateRecord", nlohmann::json::array({
            "LuaSource.esp", "EYES",
            nlohmann::json{{"editorId", edid}, {"fullText", edid}, {"icon", "Textures\\Interface\\Eyes.dds"},
                           {"dataFlags", 0}, {"recordFlags", 0}}})).has_value());
    }

    RunOptions options;
    options.source = R"(
        function Process(rec)
          Log("saw " .. rec:EditorID())
          rec:CopyAsOverride(TargetFile())
        end
    )";
    options.sourcePlugin = "LuaSource.esp";
    options.targetPlugin = "LuaOut.esp";
    options.dryRun = true;

    std::vector<std::string> lines;
    RunHooks hooks;
    hooks.log = [&](std::string_view line) { lines.emplace_back(line); };
    const auto dry = fo4ide::script::runScript(backend, options, hooks);
    REQUIRE(dry.status == RunStatus::completed);
    CHECK(dry.processed == 2);
    CHECK(dry.writes == 0);
    CHECK_FALSE(std::filesystem::exists(root / "LuaOut.esp"));
    CHECK(std::find(lines.begin(), lines.end(), "saw LuaEyesA") != lines.end());

    options.dryRun = false;
    options.save = true;
    const auto real = fo4ide::script::runScript(backend, options, hooks);
    REQUIRE(real.status == RunStatus::completed);
    CHECK(real.writes >= 2);
    REQUIRE(std::filesystem::exists(root / "LuaOut.esp"));
    const auto disk = fo4::read_plugin_file(root / "LuaOut.esp");
    CHECK(fo4::find_record(disk, fo4::FormKey::parse("000800:LuaSource.esp")) != nullptr);
}

namespace {

int runCli(std::vector<std::string> args) {
    args.insert(args.begin(), "FO4RecordEditor");
    std::vector<char*> argv;
    for (auto& arg : args) argv.push_back(arg.data());
    int exitCode = -1;
    REQUIRE(fo4ide::app::runScriptCliIfRequested(static_cast<int>(argv.size()), argv.data(), exitCode));
    return exitCode;
}

std::string bytesOf(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void writeText(const std::filesystem::path& path, const std::string& text) {
    std::ofstream(path, std::ios::binary) << text;
}

}

TEST_CASE("Lua CLI saves by default, honours dry run and no save, and maps outcomes to exit codes") {
    const auto root = std::filesystem::temp_directory_path() / ("fo4ide_lua_cli_" + fo4ide_test::uniqueTempName());
    struct Cleanup {
        std::filesystem::path root;
        ~Cleanup() {
            std::error_code ec;
            std::filesystem::remove_all(root, ec);
        }
    } cleanup{root};
    {
        fo4ide::plugin::RadiclePluginBackend seed;
        REQUIRE(seed.setTrustedNewPluginRoot(root).has_value());
        REQUIRE(seed.createPlugin(nlohmann::json::array({"LuaCli"})).has_value());
        REQUIRE(seed.invokeBackend("CreateRecord", nlohmann::json::array({
            "LuaCli.esp", "EYES",
            nlohmann::json{{"editorId", "CliEyes"}, {"fullText", "CliEyes"}, {"icon", "Textures\\Interface\\Eyes.dds"},
                           {"dataFlags", 0}, {"recordFlags", 0}}})).has_value());
        REQUIRE(seed.invokeBackend("SavePlugin", nlohmann::json::array({"LuaCli.esp"})).has_value());
    }
    const auto plugin = (root / "LuaCli.esp").string();
    REQUIRE(std::filesystem::exists(plugin));
    const auto rename = (root / "rename.lua").string();
    const auto broken = (root / "broken.lua").string();
    writeText(rename, "function Process(rec) rec:SetEditorID(rec:EditorID() .. 'Renamed') end");
    writeText(broken, "function Process(rec) error('boom') end");
    const auto original = bytesOf(plugin);

    CHECK(runCli({"--script", rename, "--plugin", plugin, "--dry-run"}) == 0);
    CHECK(runCli({"--script", rename, "--plugin", plugin, "--no-save"}) == 0);
    CHECK(runCli({"--script", broken, "--plugin", plugin}) == 1);
    CHECK(bytesOf(plugin) == original);

    CHECK(runCli({"--script", rename, "--plugin", plugin}) == 0);
    CHECK(bytesOf(plugin).find("CliEyesRenamed") != std::string::npos);

    CHECK(runCli({"--script", rename, "--help"}) == 0);
    CHECK(runCli({"--script", rename, "--bogus"}) == 2);
    CHECK(runCli({"--script", (root / "missing.lua").string(), "--plugin", plugin}) == 2);
    CHECK(runCli({"--script", rename, "--plugin", (root / "Absent.esp").string()}) == 2);

    std::string program = "FO4RecordEditor";
    char* noScript[] = {program.data()};
    int untouched = 7;
    CHECK_FALSE(fo4ide::app::runScriptCliIfRequested(1, noScript, untouched));
    CHECK(untouched == 7);
}
