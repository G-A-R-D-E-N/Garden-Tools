#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/plugin/writer.hpp>

#include "../../src/app/DebugToolsInternal.hpp"
#include "../helpers/PluginFixtures.hpp"
#include "../helpers/TempRoot.hpp"

namespace {
namespace fs = std::filesystem;
namespace dt = fo4ide::app::debugtools;
using nlohmann::json;

TEST_CASE("DebugTools.PrevisScanRejectsMissingOrInvalidCounts", "[debug-tools]") {
    fo4ide_test::TempRoot root{"debug_scan_regression"};
    json reply;
    fo4ide::app::DebugToolsEnv env;
    env.settings = [&] { return json{{"DataFolder", root.path().string()}}; };
    env.call = [&](const std::string&, const std::string&, const json&) -> fo4ide::Result<json> { return reply; };
    std::atomic<bool> cancel{false};
    dt::Ctx ctx{env, json::object(), {}, cancel, [](std::size_t, std::size_t, const std::string&) {}};
    const auto* tool = dt::findTool("previs.scan");
    REQUIRE(tool != nullptr);
    for (const auto& bad : {json::object(), json{{"summary", {{"broken", 0}}}},
                            json{{"summary", {{"broken", "zero"}, {"outdated", 0}}}},
                            json{{"summary", {{"broken", -1}, {"outdated", 0}}}},
                            json{{"summary", {{"broken", 0}, {"outdated", 0}, {"problems", nullptr}}}, {"problems", 2}},
                            json{{"note", "the previs scan is not available"}}, json("previs scan finished")}) {
        reply = bad;
        std::vector<dt::Diag> results;
        tool->run(ctx, results);
        REQUIRE(results.size() == 1);
        CHECK(results[0].status == "error");
    }
    reply = {{"summary", {{"broken", 0}, {"outdated", 0}}}};
    std::vector<dt::Diag> incomplete;
    tool->run(ctx, incomplete);
    REQUIRE(incomplete.size() == 1);
    CHECK(incomplete[0].status == "unverified");
    reply = {{"summary", {{"broken", 0}, {"outdated", 0}, {"problems", 0}, {"skipped", 0}}}, {"truncated", false}, {"pendingPlugins", json::array()}};
    std::vector<dt::Diag> results;
    tool->run(ctx, results);
    REQUIRE(results.size() == 1);
    CHECK(results[0].status == "pass");
    reply = {{"broken", 0}, {"outdated", 0}, {"problems", 0}, {"skipped", 0}, {"truncated", false}, {"pendingPlugins", json::array()}};
    std::vector<dt::Diag> legacy;
    tool->run(ctx, legacy);
    REQUIRE(legacy.size() == 1);
    CHECK(legacy[0].status == "pass");
}

TEST_CASE("DebugTools.RoundtripPreservesOnamAndDetectsHedrRepair", "[debug-tools]") {
    fo4ide_test::TempRoot root{"debug_roundtrip_regression"};
    auto bytes = plugin_fixtures_test::minimalPlugin(1, "");
    bytes[4] = static_cast<char>(28);
    bytes += "ONAM";
    plugin_fixtures_test::appendLittleEndian(bytes, 4, 2);
    plugin_fixtures_test::appendLittleEndian(bytes, 0x1234, 4);
    bytes[34] = static_cast<char>(99);
    const auto source = root.path() / "Master.esm";
    std::ofstream(source, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    fo4ide::app::DebugToolsEnv env;
    std::atomic<bool> cancel{false};
    dt::Ctx ctx{env, {{"plugin", source.string()}}, root.path() / "scratch", cancel,
                [](std::size_t, std::size_t, const std::string&) {}};
    const auto* tool = dt::findTool("plugin.roundtrip");
    REQUIRE(tool != nullptr);
    std::vector<dt::Diag> results;
    tool->run(ctx, results);
    REQUIRE(results.size() == 1);
    CHECK(results[0].status == "pass");
    CHECK(results[0].detail.find("HEDR record count") != std::string::npos);
    const auto rebuilt = fo4::read_plugin_file(ctx.scratch / "Master.esm");
    CHECK(rebuilt.header.record_count == fo4::expected_hedr_record_count(rebuilt));
    REQUIRE(rebuilt.header.overrides.size() == 1);

    bytes[8] = 0;
    const auto changedSource = root.path() / "Changed.esm";
    std::ofstream(changedSource, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    dt::Ctx changed{env, {{"plugin", changedSource.string()}}, root.path() / "changed", cancel,
                    [](std::size_t, std::size_t, const std::string&) {}};
    std::vector<dt::Diag> changedResults;
    tool->run(changed, changedResults);
    REQUIRE(changedResults.size() == 1);
    CHECK(changedResults[0].status == "fail");
}

// Detects: the report must not drop a part when one host call fails, keeps info lines, or leaks a token (bare or after a Bearer scheme) from the log into a pasted bug report.
TEST_CASE("DebugTools.ReportKeepsEveryPartAndOnlyRedactedWarningLines", "[debug-tools]") {
    fo4ide_test::TempRoot root{"debug_report_regression"};
    const auto logFile = root.path() / "FO4IDE.log";
    std::ofstream(logFile) << "[2026-12-07 10:00:00.000] [app] [info] started\n"
                           << "[2026-12-07 10:00:01.000] [mcp] [warning] attach failed token=abc123secret Authorization: Bearer xyz789secret\n"
                           << "[2026-12-07 10:00:02.000] [app] [error] save refused\n";
    fo4ide::app::DebugToolsEnv env;
    env.call = [](const std::string& target, const std::string& method, const json&) -> fo4ide::Result<json> {
        if (target == "app" && method == "GetHealth") return json{{"ok", true}, {"mcpAttaches", 2}};
        return std::unexpected(fo4ide::Error{"EnvironmentUnavailable", target + "." + method + " failed"});
    };
    env.logFile = logFile;
    env.mcp = [] { return json{{"toolCount", 454}}; };
    env.fo4ideVersion = "0.1.0";
    const auto report = fo4ide::app::debugToolsReport(env);
    CHECK(report["versions"]["fo4ide"] == "0.1.0");
    CHECK(report["health"]["mcpAttaches"] == 2);
    CHECK(report["mo2"].contains("error"));
    CHECK(report["mcp"]["toolCount"] == 454);
    CHECK(report["process"]["uptimeSeconds"].is_number_integer());
    REQUIRE(report["log"]["lines"].size() == 2);
    CHECK(report["log"]["lines"][1].get<std::string>().find("save refused") != std::string::npos);
    CHECK(report.dump().find("abc123secret") == std::string::npos);
    CHECK(report.dump().find("xyz789secret") == std::string::npos);
}
}
