#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4ide/app/MaterialTarget.hpp>
#include <fo4ide/app/PatcherIniTarget.hpp>
#include <fo4ide/material/MaterialService.hpp>
#include <fo4ide/settings/Settings.hpp>
#include <fo4ide/tools/ToolLocator.hpp>

#include "../helpers/ServiceTargetFakes.hpp"
#include "../helpers/TempRoot.hpp"

using namespace fo4ide::app::test;

namespace {

struct MaterialFixture {
    fo4ide_test::TempRoot root{"fo4ide_material_target"};
    std::filesystem::path gameData = root.path() / "Fallout 4" / "Data";
    fo4ide::settings::SharedSettings shared{makeSettings(root.path())};
    fo4ide::tools::Locator locator{shared, root.path() / "fo4ide.exe"};
    fo4ide::material::MaterialService service;
    FakePlatform platform;
    fo4ide::app::MaterialTarget target{service, platform, locator};

    static fo4ide::settings::Settings makeSettings(const std::filesystem::path& root) {
        fo4ide::settings::Settings settings;
        settings.fallout4Path = root / "Fallout 4";
        return settings;
    }

    MaterialFixture() {
        std::filesystem::create_directories(gameData);
        target.setRunningProcessProbe([] { return std::vector<std::string>{"Fallout4.exe"}; });
    }
};

}

TEST_CASE("MaterialTarget refuses a dropped payload that decodes past the 16 MiB cap") {
    MaterialFixture fx;

    const std::string payload(22369623, 'A');
    const auto result = fx.target.invoke("StageDroppedFile", nlohmann::json::array({"mesh.bgsm", payload}));
    REQUIRE(result.has_value());
    REQUIRE(result->is_string());
    CHECK(result->get<std::string>().starts_with("ERR:"));
}

TEST_CASE("MaterialTarget ConvertFolder defaults to a dry run and returns failures as RPC errors") {
    MaterialFixture fx;
    const auto folder = fx.root.string();

    const auto bad = fx.target.invoke("ConvertFolder", nlohmann::json::array({folder, "sideways"}));
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error().type == "MaterialDirectionInvalid");

    const auto missing = fx.target.invoke("ConvertFolder",
        nlohmann::json::array({(fx.root.path() / "absent").string(), "toJson", nullptr, nullptr}));
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().type == "MaterialFolderMissing");

    const auto dry = fx.target.invoke("ConvertFolder", nlohmann::json::array({folder, "toJson", nullptr, nullptr}));
    REQUIRE(dry.has_value());
    CHECK(nlohmann::json::parse(dry->get<std::string>()).at("dryRun") == true);
}

TEST_CASE("MaterialTarget refuses Data/ writes while Fallout4 runs") {
    MaterialFixture fx;
    const auto output = (fx.gameData / "out.bgsm.json").string();

    const auto toJson = fx.target.invoke("ToJson", nlohmann::json::array({"in.bgsm", output}));
    REQUIRE(toJson.has_value());
    CHECK(toJson->get<std::string>().starts_with("Error: Refusing to write into Fallout 4 Data/"));

    const auto fromJson = fx.target.invoke("FromJson",
        nlohmann::json::array({"in.bgsm.json", (fx.gameData / "out.bgsm").string()}));
    REQUIRE(fromJson.has_value());
    CHECK(fromJson->get<std::string>().starts_with("Error: Refusing to write into Fallout 4 Data/"));

    const auto real = fx.target.invoke("ConvertFolder",
        nlohmann::json::array({fx.gameData.string(), "toJson", false, false}));
    REQUIRE_FALSE(real.has_value());
    CHECK(real.error().type == "GameOrCkRunning");

    for (const auto& ancestor : {fx.gameData.parent_path(), fx.root.path()}) {
        const auto wide = fx.target.invoke("ConvertFolder",
            nlohmann::json::array({ancestor.string(), "toJson", false, false}));
        REQUIRE_FALSE(wide.has_value());
        CHECK(wide.error().type == "GameOrCkRunning");
    }

    const auto dry = fx.target.invoke("ConvertFolder",
        nlohmann::json::array({fx.gameData.string(), "toJson", true, false}));
    REQUIRE(dry.has_value());

    fx.target.setRunningProcessProbe([] { return std::vector<std::string>{}; });
    const auto idle = fx.target.invoke("ConvertFolder",
        nlohmann::json::array({fx.gameData.string(), "toJson", false, false}));
    CHECK(idle.has_value());
}

namespace {

std::string slurp(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

struct IniFixture {
    std::filesystem::path root = tempRoot();
    Cleanup cleanup{root};
    FakePlatform platform;
    fo4ide::app::PatcherIniTarget target{platform, [this] { return root / "Game" / "Data"; }};

    IniFixture() { std::filesystem::create_directories(root / "Game" / "Data"); }
};

}  // namespace

// Detects: Write must refuse any path inside the game Data folder, including ones that reach it through a ".." segment or a different letter case, because tools never write game Data.
TEST_CASE("PatcherIniTarget refuses to write inside the game Data folder") {
    IniFixture fixture;
    const auto direct = (fixture.root / "Game" / "Data" / "Mod_SWAP.ini").string();
    const auto viaParent = (fixture.root / "Mods" / ".." / "Game" / "Data" / "Mod_DISTR.ini").string();
    std::vector<std::string> paths{direct, viaParent};
#if defined(_WIN32)
    paths.push_back((fixture.root / "Game" / "DATA" / "Other_SWAP.ini").string());
#endif

    for (const auto& path : paths) {
        const auto result = fixture.target.invoke("Write", nlohmann::json::array({path, "[Forms]\n"}));
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error().type == "PatcherIniGameData");
    }
    CHECK_FALSE(std::filesystem::exists(fixture.root / "Game" / "Data" / "Mod_SWAP.ini"));
}

// Detects: Write must only create .ini files so a stray path cannot overwrite a plugin or archive, and a sibling folder named like Data must still be allowed.
TEST_CASE("PatcherIniTarget writes .ini files outside Data and refuses other extensions") {
    IniFixture fixture;
    const auto mod = fixture.root / "Mods" / "MyMod";
    std::filesystem::create_directories(mod);
    const auto path = mod / "MyMod_SWAP.ini";

    const auto written = fixture.target.invoke("Write", nlohmann::json::array({path.string(), "[Forms]\r\nA|B\r\n"}));
    REQUIRE(written.has_value());
    CHECK(slurp(path) == "[Forms]\r\nA|B\r\n");

    const auto sibling = fixture.root / "Game" / "DataBackup";
    std::filesystem::create_directories(sibling);
    CHECK(fixture.target.invoke("Write", nlohmann::json::array({(sibling / "X_SWAP.ini").string(), "x"})).has_value());

    const auto plugin = fixture.target.invoke("Write", nlohmann::json::array({(mod / "MyMod.esp").string(), "x"}));
    REQUIRE_FALSE(plugin.has_value());
    CHECK(plugin.error().type == "PatcherIniBadExtension");
    const auto none = fixture.target.invoke("Write", nlohmann::json::array({"", "x"}));
    REQUIRE_FALSE(none.has_value());
    CHECK(none.error().type == "PatcherIniPathMissing");
}

// Detects: Read must return the file bytes unchanged (CRLF and BOM included), the format taken from the file name, and a typed error for a file that is not UTF-8.
TEST_CASE("PatcherIniTarget reads a file and reports its format") {
    IniFixture fixture;
    const auto path = fixture.root / "Mod_DISTR.ini";
    touch(path, "\xEF\xBB\xBFSpell = X\r\n");

    const auto result = fixture.target.invoke("Read", nlohmann::json::array({path.string()}));
    REQUIRE(result.has_value());
    const auto row = nlohmann::json::parse(result->get<std::string>());
    CHECK(row.at("Text") == "\xEF\xBB\xBFSpell = X\r\n");
    CHECK(row.at("Format") == "spid");

    const auto missing = fixture.target.invoke("Read", nlohmann::json::array({(fixture.root / "No_SWAP.ini").string()}));
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().type == "PatcherIniReadFailed");

    const auto latin1 = fixture.root / "Latin_SWAP.ini";
    touch(latin1, "[Forms]\nCaf\xE9|X\n");
    const auto refused = fixture.target.invoke("Read", nlohmann::json::array({latin1.string()}));
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().type == "PatcherIniNotUtf8");
}

// Detects: the browse methods must hand back the picked path, and an empty string when the dialog is cancelled, never an error.
TEST_CASE("PatcherIniTarget browse methods return the picked path") {
    IniFixture fixture;
    fixture.platform.fileSelection = fixture.root / "Pick_SWAP.ini";
    const auto opened = fixture.target.invoke("BrowseForOpen", nlohmann::json::array());
    REQUIRE(opened.has_value());
    CHECK(opened->get<std::string>() == (fixture.root / "Pick_SWAP.ini").generic_string());
    fixture.platform.saveSelection.clear();
    const auto saved = fixture.target.invoke("BrowseForSave", nlohmann::json::array({"New_SWAP.ini"}));
    REQUIRE(saved.has_value());
    CHECK(saved->get<std::string>().empty());
}

// Detects: Write must refuse extended-prefix Data paths and refuse when no Data folder is known.
TEST_CASE("PatcherIniTarget guard handles extended prefixes and an unknown Data folder") {
    IniFixture fixture;
    const auto inside = (fixture.root / "Game" / "Data" / "Mod_SWAP.ini").string();
    for (const auto& path : {"\\\\?\\" + inside, "//?/" + inside}) {
        const auto result = fixture.target.invoke("Write", nlohmann::json::array({path, "[Forms]\n"}));
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error().type == "PatcherIniGameData");
    }

    fo4ide::app::PatcherIniTarget unknown{fixture.platform, [] { return std::filesystem::path{}; }};
    const auto outside = (fixture.root / "Mods" / "X_SWAP.ini").string();
    const auto refused = unknown.invoke("Write", nlohmann::json::array({outside, "x"}));
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().type == "PatcherIniGameRootUnknown");
}
