#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include <fo4ide/app/DoctorService.hpp>
#include <fo4ide/app/ServiceTargets.hpp>

#include "../helpers/PluginFixtures.hpp"
#include "../helpers/ServiceTargetFakes.hpp"

namespace {

struct TempDir {
    std::filesystem::path path;

    TempDir() {
        path = std::filesystem::temp_directory_path() / ("fo4ide-doctor-test-" + fo4ide_test::uniqueTempName());
        std::filesystem::create_directories(path);
    }

    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

void writeTextFile(const std::filesystem::path& path, const std::string& content) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << content;
}

const fo4ide::app::DoctorCheckItem* findCheck(const fo4ide::app::DoctorReport& report,
                                              const std::string& name) {
    for (const auto& item : report.checks) {
        if (item.name == name) return &item;
    }
    return nullptr;
}

}  // namespace

TEST_CASE("GameData write guard blocks writes into Data while Fallout4 or CreationKit runs") {
    TempDir temp;
    const auto gameData = temp.path / "Fallout 4" / "Data";
    const auto staging = temp.path / "Staging";
    std::filesystem::create_directories(gameData);
    std::filesystem::create_directories(staging);

    fo4ide::app::WriteGuardOptions options;
    options.gameDataDirectory = gameData;
    options.runningProcesses = [] {
        return std::vector<std::string>{"notepad.exe", "Fallout4.exe"};
    };

    const auto outside = fo4ide::app::evaluateGameDataWriteGuard(staging / "MyMod.esp", options);
    CHECK(outside.allowed);
    CHECK_FALSE(outside.targetsGameData);
    CHECK(outside.blockingProcesses.empty());

    const auto blocked = fo4ide::app::evaluateGameDataWriteGuard(gameData / "MyMod.esp", options);
    CHECK_FALSE(blocked.allowed);
    CHECK_FALSE(blocked.overridden);
    CHECK(blocked.targetsGameData);
    CHECK(blocked.code == "GameOrCkRunning");
    REQUIRE(blocked.blockingProcesses.size() == 1u);
    CHECK(blocked.blockingProcesses[0] == "Fallout4.exe");

    options.allowOverride = true;
    const auto overridden = fo4ide::app::evaluateGameDataWriteGuard(gameData / "MyMod.esp", options);
    CHECK(overridden.allowed);
    CHECK(overridden.overridden);
    CHECK(overridden.code == "GameOrCkRunningOverridden");

    options.allowOverride = false;
    options.runningProcesses = [] {
        return std::vector<std::string>{"creationkit.exe"};
    };
    const auto ckBlocked = fo4ide::app::evaluateGameDataWriteGuard(
        gameData / "Scripts" / "MyMod.pex", options);
    CHECK_FALSE(ckBlocked.allowed);
    REQUIRE(ckBlocked.blockingProcesses.size() == 1u);
    CHECK(ckBlocked.blockingProcesses[0] == "CreationKit.exe");

    options.runningProcesses = [] {
        return std::vector<std::string>{"explorer.exe"};
    };
    const auto clean = fo4ide::app::evaluateGameDataWriteGuard(gameData / "MyMod.esp", options);
    CHECK(clean.allowed);
    CHECK(clean.targetsGameData);
    CHECK(clean.blockingProcesses.empty());
}

TEST_CASE("GameData write guard strips extended Windows path prefixes before containment checks") {
    TempDir temp;
    const auto gameData = temp.path / "Fallout 4" / "Data";
    std::filesystem::create_directories(gameData);
    const auto target = gameData / "MyMod.esp";
    const auto targetU8 = target.u8string();
    const std::string targetStr(reinterpret_cast<const char*>(targetU8.data()), targetU8.size());

    fo4ide::app::WriteGuardOptions options;
    options.gameDataDirectory = gameData;
    options.runningProcesses = [] {
        return std::vector<std::string>{"Fallout4.exe"};
    };

    const auto extendedBackslash = std::filesystem::path("\\\\?\\" + targetStr);
    const auto extendedSlash = std::filesystem::path("//?/" + targetStr);
    CHECK(fo4ide::app::isPathInsideDirectory(extendedBackslash, gameData));
    CHECK(fo4ide::app::isPathInsideDirectory(extendedSlash, gameData));
    CHECK_FALSE(fo4ide::app::evaluateGameDataWriteGuard(extendedBackslash, options).allowed);
    CHECK_FALSE(fo4ide::app::evaluateGameDataWriteGuard(extendedSlash, options).allowed);
#if defined(_WIN32)
    CHECK(fo4ide::app::isPathInsideDirectory(
        std::filesystem::path("\\\\?\\UNC\\server\\share\\Data\\MyMod.esp"),
        std::filesystem::path("\\\\server\\share\\Data")));
#endif
}

TEST_CASE("Doctor health check verifies Fallout4 install, MO2 profile, Radicle ABI, and write permissions") {
    TempDir temp;
    const auto fo4Root = temp.path / "Fallout 4";
    const auto dataDir = fo4Root / "Data";
    const auto outputDir = temp.path / "Output";
    const auto mo2Root = temp.path / "MO2";
    std::filesystem::create_directories(dataDir);
    std::filesystem::create_directories(outputDir);
    std::filesystem::create_directories(mo2Root / "mods");
    std::filesystem::create_directories(mo2Root / "overwrite");
    writeTextFile(dataDir / "Fallout4.esm", plugin_fixtures_test::minimalPlugin(0x1, "base"));
    writeTextFile(mo2Root / "ModOrganizer.ini",
                  "[General]\n"
                  "gamePath=" + fo4Root.string() + "\n"
                  "selected_profile=Default\n");
    writeTextFile(mo2Root / "profiles" / "Default" / "plugins.txt", "");
    writeTextFile(mo2Root / "profiles" / "Default" / "modlist.txt", "");

    fo4ide::app::DoctorOptions options;
    options.settings.fallout4Path = fo4Root;
    options.settings.dataFolder = dataDir;
    options.settings.outputFolder = outputDir;
    options.settings.mo2InstancePath = mo2Root;
    options.runningProcesses = [] { return std::vector<std::string>{}; };

    const auto report = fo4ide::app::runDoctorChecks(options);
    CHECK(report.healthy);
    CHECK(report.errors == 0u);
    CHECK(report.warnings == 0u);

    const auto* install = findCheck(report, "fallout4_install");
    REQUIRE(install != nullptr);
    CHECK(install->status == "ok");

    const auto* mo2 = findCheck(report, "mo2_profile");
    REQUIRE(mo2 != nullptr);
    CHECK(mo2->status == "ok");

    const auto* abi = findCheck(report, "radicle_abi");
    REQUIRE(abi != nullptr);
    CHECK(abi->status == "ok");

    const auto* perms = findCheck(report, "write_permissions");
    REQUIRE(perms != nullptr);
    CHECK(perms->status == "ok");

    const auto* procs = findCheck(report, "running_processes");
    REQUIRE(procs != nullptr);
    CHECK(procs->status == "ok");

    const auto json = report.toJson();
    CHECK(json.at("healthy").get<bool>());
    CHECK(json.at("checks").is_array());
    CHECK_FALSE(report.formatText().empty());
}

TEST_CASE("Doctor health check reports missing Fallout4 install and active CreationKit warning") {
    TempDir temp;
    fo4ide::app::DoctorOptions options;
    options.settings.fallout4Path = temp.path / "DoesNotExist";
    options.settings.dataFolder = temp.path / "DoesNotExist" / "Data";
    options.settings.outputFolder = temp.path / "AlsoMissing";
    options.runningProcesses = [] {
        return std::vector<std::string>{"CreationKit.exe"};
    };

    const auto report = fo4ide::app::runDoctorChecks(options);
    CHECK_FALSE(report.healthy);
    CHECK(report.errors >= 2u);
    CHECK(report.warnings >= 1u);

    const auto* install = findCheck(report, "fallout4_install");
    REQUIRE(install != nullptr);
    CHECK(install->status == "error");

    const auto* perms = findCheck(report, "write_permissions");
    REQUIRE(perms != nullptr);
    CHECK(perms->status == "error");

    const auto* procs = findCheck(report, "running_processes");
    REQUIRE(procs != nullptr);
    CHECK(procs->status == "warning");
}

TEST_CASE("SettingsTarget CheckWriteGuard reports Data/ targeting and accepts the override flag") {
    TempDir temp;
    fo4ide::settings::Store store(temp.path / "settings.json");
    fo4ide::settings::Settings settings;
    settings.dataFolder = temp.path / "Fallout 4" / "Data";
    fo4ide::app::test::FakeRunner runner;
    fo4ide::app::test::FakePlatform platform;
    fo4ide::settings::SharedSettings shared(settings);
    fo4ide::app::SettingsTarget target(store, shared, platform, runner);

    const auto verdict = [&](const std::filesystem::path& path, bool withOverride) {
        auto args = nlohmann::json::array({path.string()});
        if (withOverride) args.push_back(true);
        const auto result = target.invoke("CheckWriteGuard", args);
        REQUIRE(result.has_value());
        REQUIRE(result->is_string());
        return nlohmann::json::parse(result->get<std::string>());
    };

    const auto outside = verdict(temp.path / "Staging" / "MyMod.esp", false);
    CHECK(outside.at("allowed") == true);
    CHECK(outside.at("targetsGameData") == false);

    const auto targetPath = temp.path / "Fallout 4" / "Data" / "MyMod.esp";
    CHECK(verdict(targetPath, false).at("targetsGameData") == true);
    const auto forced = verdict(targetPath, true);
    CHECK(forced.at("targetsGameData") == true);
    CHECK(forced.at("allowed") == true);
}
