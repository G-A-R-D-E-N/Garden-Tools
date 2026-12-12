#include "../helpers/TempRoot.hpp"

#include <filesystem>
#include <fstream>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include <fo4ide/app/PapyrusLogTarget.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

namespace {

using json = nlohmann::json;

const char* const kLog =
    "[12/07/2026 - 09:00:01AM] error: Cannot call Fire() on a None object, aborting function call\n"
    "stack:\n"
    "\t[Quest (00012345)].SampleQuestScript.OnInit() - \"SampleQuestScript.psc\" Line 12\n"
    "[12/07/2026 - 09:00:05AM] error: Cannot call Fire() on a None object, aborting function call\n"
    "stack:\n"
    "\t[Quest (00012345)].SampleQuestScript.OnInit() - \"SampleQuestScript.psc\" Line 12\n";

// Invariant (regression guard): AnalyzeLog dropping the text argument or the grouped counts, which would show an empty report for a pasted log.
TEST_CASE("PapyrusLogTarget analyzes pasted log text and groups repeated errors") {
    fo4ide::plugin::RadiclePluginBackend backend;
    fo4ide::app::PapyrusLogTarget target(backend);

    const auto reply = target.invoke("AnalyzeLog", json::array({"", kLog}));
    REQUIRE(reply.has_value());
    CHECK(reply->at("errors") == 2);
    REQUIRE(reply->at("groups").size() == 1);
    CHECK(reply->at("groups")[0].at("count") == 2);
    CHECK(reply->at("groups")[0].at("category") == "none_call");
    CHECK(reply->at("truncated") == false);
}

// Invariant (regression guard): a missing log reaching the parser as an empty string and reporting "no problems" instead of an error.
TEST_CASE("PapyrusLogTarget refuses a call with neither path nor text and an unreadable path") {
    fo4ide::plugin::RadiclePluginBackend backend;
    fo4ide::app::PapyrusLogTarget target(backend);

    const auto neither = target.invoke("AnalyzeLog", json::array({"", ""}));
    REQUIRE_FALSE(neither.has_value());
    CHECK(neither.error().type == "PapyrusLogMissing");

    const auto missing = std::filesystem::temp_directory_path() / ("fo4ide_plog_" + fo4ide_test::uniqueTempName() + ".log");
    const auto unreadable = target.invoke("AnalyzeLog", json::array({missing.string(), ""}));
    REQUIRE_FALSE(unreadable.has_value());
    CHECK(unreadable.error().type == "PapyrusLogUnreadable");
}

// Invariant (regression guard): log_path being ignored, so an MCP caller who passes a file gets no report.
TEST_CASE("PapyrusLogTarget reads a log file by path") {
    const auto path = std::filesystem::temp_directory_path() / ("fo4ide_plog_" + fo4ide_test::uniqueTempName() + ".log");
    {
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        REQUIRE(stream.good());
        stream << kLog;
    }
    fo4ide::plugin::RadiclePluginBackend backend;
    fo4ide::app::PapyrusLogTarget target(backend);

    const auto reply = target.invoke("AnalyzeLog", json::array({path.string(), ""}));
    std::error_code ec;
    std::filesystem::remove(path, ec);
    REQUIRE(reply.has_value());
    CHECK(reply->at("errors") == 2);
}

// Invariant (regression guard): the shadow report succeeding without a Data folder and implying "no shadows" when nothing was checked.
TEST_CASE("PapyrusLogTarget reports an error for script shadows without a Data folder") {
    fo4ide::plugin::RadiclePluginBackend backend;
    fo4ide::app::PapyrusLogTarget target(backend);

    const auto reply = target.invoke("ScriptShadows", json::array());
    REQUIRE_FALSE(reply.has_value());
    CHECK(reply.error().type == "ScriptShadowsFailed");
}

}
