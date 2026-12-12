#include <algorithm>
#include "../helpers/TempRoot.hpp"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <fo4ide/tools/ToolLocator.hpp>

namespace {

std::filesystem::path tempRoot() {
    const auto id = fo4ide_test::uniqueTempName();
    return std::filesystem::temp_directory_path() / ("fo4ide_tools_test_" + id);
}

struct Cleanup {
    std::filesystem::path root;
    ~Cleanup() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

void touch(const std::filesystem::path& path) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    stream << "tool";
}

}

TEST_CASE("Tool locator prefers explicit tool setting") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto configured = root / "configured" / "xWMAEncode.exe";
    touch(configured);

    fo4ide::settings::Settings settings;
    settings.xwmaEncodePath = configured;
    fo4ide::settings::SharedSettings shared(settings);
    fo4ide::tools::Locator locator(shared, root / "FO4IDE-native");

    CHECK(locator.resolve(fo4ide::tools::Tool::XwmaEncode) == configured);
}

TEST_CASE("Tool locator discovers application-local tools") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto xwma = root / "tools" / "audio" / "xWMAEncode.exe";
    touch(xwma);

    fo4ide::settings::Settings settings;
    fo4ide::settings::SharedSettings shared(settings);
    fo4ide::tools::Locator locator(shared, root / "FO4IDE-native");
    CHECK(locator.resolve(fo4ide::tools::Tool::XwmaEncode) == xwma);
}

TEST_CASE("Tool locator uses configured Fallout 4 root") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto fallout = root / "Fallout 4";
    std::filesystem::create_directories(fallout / "Data");

    fo4ide::settings::Settings settings;
    settings.fallout4Path = fallout;
    fo4ide::settings::SharedSettings shared(settings);
    fo4ide::tools::Locator locator(shared, root / "FO4IDE-native");

    CHECK(locator.fallout4Root() == fallout);
}

TEST_CASE("Tool locator collects bundled and game Papyrus imports without duplicates") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto fallout = root / "Fallout 4";
    const auto bundledBase = root / "tools" / "papyrus" / "Base";
    const auto bundledF4se = root / "tools" / "papyrus" / "F4SE";
    const auto gameBase = fallout / "Data" / "Scripts" / "Source" / "Base";
    const auto gameUser = fallout / "Data" / "Scripts" / "Source" / "User";
    std::filesystem::create_directories(bundledBase);
    std::filesystem::create_directories(bundledF4se);
    std::filesystem::create_directories(gameBase);
    std::filesystem::create_directories(gameUser);

    fo4ide::settings::Settings settings;
    settings.fallout4Path = fallout;
    settings.papyrusBaseImports = bundledBase;
    fo4ide::settings::SharedSettings shared(settings);
    fo4ide::tools::Locator locator(shared, root / "FO4IDE-native");

    const auto imports = locator.papyrusBaseImports();
    CHECK(std::find(imports.begin(), imports.end(), bundledBase) != imports.end());
    CHECK(std::find(imports.begin(), imports.end(), bundledF4se) != imports.end());
    CHECK(std::find(imports.begin(), imports.end(), gameBase) != imports.end());
    CHECK(std::find(imports.begin(), imports.end(), gameUser) != imports.end());
    CHECK(std::count(imports.begin(), imports.end(), bundledBase) == 1);
}

#if !defined(_WIN32)
TEST_CASE("Steam probe skips a library whose Fallout 4 folder has no Fallout4.exe (leftover folder picked as the game)") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto steam = root / ".local" / "share" / "Steam";
    std::filesystem::create_directories(steam / "steamapps" / "common" / "Fallout 4" / "Data");
    const auto library = root / "Library";
    touch(library / "steamapps" / "common" / "Fallout 4" / "Fallout4.exe");
    std::ofstream(steam / "steamapps" / "libraryfolders.vdf")
        << R"("libraryfolders" { "0" { "path" ")" << library.string() << R"(" } })";

    const char* oldHome = std::getenv("HOME");
    const std::string savedHome = oldHome ? oldHome : "";
    const char* oldPath = std::getenv("FALLOUT4_PATH");
    const std::string savedPath = oldPath ? oldPath : "";
    ::setenv("HOME", root.c_str(), 1);
    ::unsetenv("FALLOUT4_PATH");
    fo4ide::settings::Settings settings;
    fo4ide::settings::SharedSettings shared(settings);
    const auto found = fo4ide::tools::Locator(shared, root / "FO4IDE-native").fallout4Root();
    if (oldHome) ::setenv("HOME", savedHome.c_str(), 1); else ::unsetenv("HOME");
    if (oldPath) ::setenv("FALLOUT4_PATH", savedPath.c_str(), 1);

    CHECK(found == library / "steamapps" / "common" / "Fallout 4");
}
#endif

TEST_CASE("Steam libraryfolders.vdf parser lists every library with unescaped backslashes (game not found on Steam installs outside the default drive)") {
    const std::string vdf = R"("libraryfolders"
{
	"0"
	{
		"path"		"C:\\Program Files (x86)\\Steam"
		"label"		""
		"apps"
		{
			"377160"		"30000000000"
		}
	}
	"1"
	{
		"path"		"D:\\Games\\Steam Library"
		"apps"
		{
			"228980"		"1"
		}
	}
	"2"
	{
		"path"		"/mnt/games/SteamLibrary"
	}
}
)";
    const auto libraries = fo4ide::tools::parseSteamLibraryFolders(vdf);
    REQUIRE(libraries.size() == 3);
    CHECK(libraries[0].string() == "C:\\Program Files (x86)\\Steam");
    CHECK(libraries[1].string() == "D:\\Games\\Steam Library");
    CHECK(libraries[2].string() == "/mnt/games/SteamLibrary");
    CHECK(libraries[0].string().find("\\\\") == std::string::npos);
}

TEST_CASE("Steam libraryfolders.vdf parser accepts the legacy numeric format and ignores garbage") {
    const auto legacy = fo4ide::tools::parseSteamLibraryFolders(
        "\"LibraryFolders\"\n{\n\t\"TimeNextStatsReport\"\t\"1\"\n\t\"1\"\t\"E:\\\\SteamLibrary\"\n}\n");
    REQUIRE(legacy.size() == 1);
    CHECK(legacy[0].string() == "E:\\SteamLibrary");
    CHECK(fo4ide::tools::parseSteamLibraryFolders("").empty());
    CHECK(fo4ide::tools::parseSteamLibraryFolders("\"libraryfolders\" { \"0\" { \"path\" \"unterminated").size() == 1);
}

namespace {

std::string epicManifest(const std::string& name, const std::filesystem::path& location, bool incomplete) {
    nlohmann::json doc = {{"DisplayName", name}, {"InstallLocation", location.string()},
                          {"AppName", "Fallout4"}, {"bIsIncompleteInstall", incomplete}};
    return doc.dump();
}

}

TEST_CASE("Epic manifest parser returns the Fallout 4 install and rejects VR, incomplete, exe-less and malformed manifests (wrong game or half-installed game picked from Epic)") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto game = root / "Fallout4";
    touch(game / "Fallout4.exe");
    const auto bare = root / "NoExe";
    std::filesystem::create_directories(bare);

    CHECK(fo4ide::tools::parseEpicManifest(epicManifest("Fallout 4", game, false)) == game);
    CHECK(fo4ide::tools::parseEpicManifest(epicManifest("FALLOUT 4: Game of the Year Edition", game, false)) == game);
    CHECK(fo4ide::tools::parseEpicManifest(epicManifest("Fallout 4 VR", game, false)).empty());
    CHECK(fo4ide::tools::parseEpicManifest(epicManifest("Fallout 3", game, false)).empty());
    CHECK(fo4ide::tools::parseEpicManifest(epicManifest("Fallout 4", game, true)).empty());
    CHECK(fo4ide::tools::parseEpicManifest(epicManifest("Fallout 4", bare, false)).empty());
    CHECK(fo4ide::tools::parseEpicManifest("{\"DisplayName\": \"Fallout 4\", \"InstallLocation\": ").empty());
    CHECK(fo4ide::tools::parseEpicManifest("").empty());
    CHECK(fo4ide::tools::parseEpicManifest("[1,2]").empty());
    CHECK(fo4ide::tools::parseEpicManifest("{\"DisplayName\": 4, \"InstallLocation\": 7}").empty());
}

TEST_CASE("Game version classifier separates Old-Gen 1.10.163 from Next-Gen 1.10.980 and later and leaves other builds unknown (wrong edition shown to the user)") {
    using fo4ide::tools::GameEdition;
    using fo4ide::tools::classifyGameVersion;
    CHECK(classifyGameVersion({1, 10, 163, 0}) == GameEdition::OldGen);
    CHECK(classifyGameVersion({1, 10, 162, 0}) == GameEdition::OldGen);
    CHECK(classifyGameVersion({1, 10, 980, 0}) == GameEdition::NextGen);
    CHECK(classifyGameVersion({1, 10, 984, 0}) == GameEdition::NextGen);
    CHECK(classifyGameVersion({1, 11, 137, 0}) == GameEdition::NextGen);
    CHECK(classifyGameVersion({1, 10, 500, 0}) == GameEdition::Unknown);
    CHECK(classifyGameVersion({1, 10, 979, 0}) == GameEdition::Unknown);
    CHECK(classifyGameVersion({0, 0, 0, 0}) == GameEdition::Unknown);
}

TEST_CASE("Game edition description never throws on a missing executable") {
    CHECK(fo4ide::tools::describeGameEdition({}).find("unknown") != std::string::npos);
    CHECK(fo4ide::tools::describeGameEdition(std::filesystem::path("does-not-exist-fo4ide")).find("unknown") !=
          std::string::npos);
}
