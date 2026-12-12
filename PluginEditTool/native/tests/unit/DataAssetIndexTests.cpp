#include <catch2/catch_test_macros.hpp>
#include "../helpers/TempRoot.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fo4/archive/assets.hpp>
#include <fo4/archive/ba2.hpp>
#include <fo4ide/assets/DataAssetIndex.hpp>

namespace {

using fo4ide::assets::DataAssetIndex;
using fo4ide::assets::DataAssetQuery;
using fo4ide::assets::DataAssetSnapshot;

struct Cleanup {
    std::filesystem::path root;
    ~Cleanup() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

void writeText(const std::filesystem::path& path, std::string_view text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
}

std::string readText(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
}

void writeArchive(const std::filesystem::path& path, const std::vector<std::pair<std::string, std::string>>& files) {
    fo4::archive::Ba2GeneralArchive archive;
    for (const auto& [innerPath, payload] : files) {
        std::vector<std::byte> bytes;
        for (const unsigned char ch : payload) bytes.push_back(static_cast<std::byte>(ch));
        fo4::archive::Ba2GeneralEntry entry;
        entry.path = innerPath;
        entry.chunks.push_back(fo4::archive::make_stored_ba2_chunk(bytes));
        archive.entries.push_back(std::move(entry));
    }
    std::filesystem::create_directories(path.parent_path());
    fo4::archive::write_ba2_general_file(archive, path);
}

// Mirrors an MO2 profile: ModHigh outranks ModLow, both outrank the game's Data folder.
struct Mo2Fixture {
    std::filesystem::path base = std::filesystem::temp_directory_path() / ("fo4ide_data_index_" + fo4ide_test::uniqueTempName());
    Cleanup cleanup{base};
    std::filesystem::path modHigh = base / "mods" / "ModHigh";
    std::filesystem::path modLow = base / "mods" / "ModLow";
    std::filesystem::path data = base / "Data";

    Mo2Fixture() {
        writeText(data / "meshes" / "armor" / "vest.nif", "vanilla loose vest");
        writeText(data / "interface" / "hudmenu.swf", "vanilla hud");
        writeArchive(data / "Fallout4 - Meshes.ba2", {{"meshes/armor/vest.nif", "vanilla packed vest"},
                                                      {"meshes/armor/helmet.nif", "vanilla helmet"},
                                                      {"meshes/weapons/pistol.nif", "vanilla pistol"}});
        writeText(modLow / "meshes" / "armor" / "vest.nif", "low mod vest");
        writeText(modLow / "materials" / "armor" / "vest.bgsm", "low mod material");
        writeArchive(modHigh / "ModHigh - Main.ba2", {{"meshes/armor/helmet.nif", "high mod helmet"},
                                                     {"meshes/armor/cape.nif", "high mod cape"}});
    }

    std::shared_ptr<const fo4::archive::AssetResolver> resolver() const {
        const std::vector<std::filesystem::path> roots{modHigh, modLow, data};
        const std::vector<std::filesystem::path> archives{data / "Fallout4 - Meshes.ba2", modHigh / "ModHigh - Main.ba2"};
        return std::make_shared<fo4::archive::AssetResolver>(fo4::archive::AssetResolver::open_roots(roots, archives));
    }
};

std::string providerOf(const DataAssetSnapshot& snapshot, std::string_view path) {
    const auto* entry = snapshot.find(path);
    REQUIRE(entry != nullptr);
    return snapshot.providers.at(entry->provider);
}

std::vector<std::string> paths(const fo4ide::assets::DataAssetPage& page) {
    std::vector<std::string> out;
    for (const auto* entry : page.items) out.push_back(entry->path);
    return out;
}

}  // namespace

// Regression: the browser listed a NIF once per copy or showed the copy the game would not load, or named the wrong mod for it.
TEST_CASE("data asset index keeps one winner per path in MO2 priority and names the mod that supplies it",
          "[fo4ide][assets][data-index]") {
    const Mo2Fixture fixture;
    const auto snapshot = DataAssetIndex::build(fixture.resolver(), 7);

    REQUIRE(snapshot->generation == 7);
    REQUIRE(snapshot->entries.size() == 6);
    for (std::size_t index = 1; index < snapshot->entries.size(); ++index) {
        REQUIRE(snapshot->entries[index - 1].path < snapshot->entries[index].path);
    }

    const auto* vest = snapshot->find("meshes/armor/vest.nif");
    REQUIRE(vest != nullptr);
    CHECK_FALSE(vest->archived);
    CHECK(providerOf(*snapshot, "meshes/armor/vest.nif") == "ModLow");

    const auto* helmet = snapshot->find("meshes/armor/helmet.nif");
    REQUIRE(helmet != nullptr);
    CHECK(helmet->archived);
    CHECK(providerOf(*snapshot, "meshes/armor/helmet.nif") == "ModHigh");
    CHECK(snapshot->archiveNames.at(helmet->archive) == "ModHigh - Main.ba2");

    CHECK(providerOf(*snapshot, "meshes/weapons/pistol.nif") == "Data");
    CHECK(providerOf(*snapshot, "interface/hudmenu.swf") == "Data");
    CHECK(snapshot->find("meshes/armor/missing.nif") == nullptr);
}

// Regression: the category list counted files from other types or folders, or search and paging dropped matches.
TEST_CASE("data asset query filters by type, folder, words and mod with folder counts and paging",
          "[fo4ide][assets][data-index]") {
    const Mo2Fixture fixture;
    const auto snapshot = DataAssetIndex::build(fixture.resolver(), 1);

    DataAssetQuery nifs;
    nifs.extensions = fo4ide::assets::parseExtensionList("NIF");
    auto page = fo4ide::assets::queryDataAssets(*snapshot, nifs);
    CHECK(page.total == 4);
    CHECK(page.matched == 4);
    CHECK(page.directFiles == 0);
    REQUIRE(page.folders.size() == 1);
    CHECK(page.folders[0].path == "meshes");
    CHECK(page.folders[0].count == 4);

    nifs.folder = "Data\\Meshes\\";
    page = fo4ide::assets::queryDataAssets(*snapshot, nifs);
    REQUIRE(page.folders.size() == 2);
    CHECK(page.folders[0].path == "meshes/armor");
    CHECK(page.folders[0].count == 3);
    CHECK(page.folders[1].path == "meshes/weapons");
    CHECK(page.folders[1].count == 1);

    nifs.text = "ARMOR  helm";
    page = fo4ide::assets::queryDataAssets(*snapshot, nifs);
    CHECK(paths(page) == std::vector<std::string>{"meshes/armor/helmet.nif"});
    CHECK(page.total == 4);

    nifs.text.clear();
    nifs.provider = "ModHigh";
    page = fo4ide::assets::queryDataAssets(*snapshot, nifs);
    CHECK(paths(page) == std::vector<std::string>{"meshes/armor/cape.nif", "meshes/armor/helmet.nif"});
    REQUIRE(page.providers.size() == 3);
    CHECK(page.providers[0].name == "ModHigh");
    CHECK(page.providers[0].count == 2);

    nifs.provider.clear();
    nifs.offset = 1;
    nifs.limit = 2;
    page = fo4ide::assets::queryDataAssets(*snapshot, nifs);
    CHECK(page.matched == 4);
    CHECK(paths(page) == std::vector<std::string>{"meshes/armor/helmet.nif", "meshes/armor/vest.nif"});

    DataAssetQuery several;
    several.extensions = fo4ide::assets::parseExtensionList("*.bgsm; .BGEM,swf");
    CHECK(several.extensions == std::vector<std::string>{".bgem", ".bgsm", ".swf"});
    page = fo4ide::assets::queryDataAssets(*snapshot, several);
    CHECK(paths(page) == std::vector<std::string>{"interface/hudmenu.swf", "materials/armor/vest.bgsm"});
}

// Regression: opening a packed asset re-extracted it on every click, or opening a loose one copied it instead of using the mod's own file.
TEST_CASE("materializing a data asset answers loose files in place and extracts archived ones once",
          "[fo4ide][assets][data-index]") {
    const Mo2Fixture fixture;
    const auto snapshot = DataAssetIndex::build(fixture.resolver(), 1);
    const auto cacheDir = fixture.base / "cache";

    const auto loose = fo4ide::assets::materializeDataAsset(*snapshot, "Data\\Meshes\\Armor\\Vest.nif", cacheDir);
    CHECK_FALSE(loose.archived);
    CHECK(loose.path == "meshes/armor/vest.nif");
    CHECK(loose.provider == "ModLow");
    CHECK(readText(loose.diskPath) == "low mod vest");

    const auto packed = fo4ide::assets::materializeDataAsset(*snapshot, "meshes/armor/helmet.nif", cacheDir);
    CHECK(packed.archived);
    CHECK(packed.archive == "ModHigh - Main.ba2");
    CHECK(packed.diskPath.filename() == "helmet.nif");
    CHECK(readText(packed.diskPath) == "high mod helmet");
    const auto firstWrite = std::filesystem::last_write_time(packed.diskPath);

    const auto again = fo4ide::assets::materializeDataAsset(*snapshot, "meshes/armor/helmet.nif", cacheDir);
    CHECK(again.diskPath == packed.diskPath);
    CHECK(std::filesystem::last_write_time(again.diskPath) == firstWrite);

    REQUIRE_THROWS_AS(fo4ide::assets::materializeDataAsset(*snapshot, "meshes/armor/missing.nif", cacheDir),
                      std::runtime_error);
}

// Regression: every viewer query rescanned the whole load order, or a new Data folder kept serving the old list.
TEST_CASE("data asset index rebuilds only when the roots change or a refresh is asked for",
          "[fo4ide][assets][data-index]") {
    const Mo2Fixture fixture;
    std::uint64_t generation = 1;
    int builds = 0;
    DataAssetIndex index(
        [&] {
            ++builds;
            return fixture.resolver();
        },
        [&] { return generation; });

    REQUIRE(index.current() == nullptr);
    const auto first = index.snapshot();
    CHECK(builds == 1);
    CHECK(index.snapshot() == first);
    CHECK(builds == 1);

    generation = 2;
    const auto second = index.snapshot();
    CHECK(builds == 2);
    CHECK(second != first);
    CHECK(second->generation == 2);

    writeText(fixture.modLow / "meshes" / "armor" / "boots.nif", "new boots");
    CHECK(index.snapshot()->find("meshes/armor/boots.nif") == nullptr);
    const auto refreshed = index.snapshot(true);
    CHECK(builds == 3);
    CHECK(refreshed->find("meshes/armor/boots.nif") != nullptr);
    CHECK(index.current() == refreshed);
}
