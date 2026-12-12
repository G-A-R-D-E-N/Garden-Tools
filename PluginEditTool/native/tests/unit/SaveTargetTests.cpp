#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <fo4/save/papyrus_section.hpp>
#include <fo4/save/save_file.hpp>
#include <fo4ide/app/SaveTarget.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

class FakePlatformServices final : public fo4ide::platform::Services {
public:
    fs::path nextPickedFile;

    fo4ide::Result<fs::path> pickFile(const fo4ide::platform::FileDialogOptions&) override {
        if (nextPickedFile.empty()) {
            return std::unexpected(fo4ide::Error{"Cancelled", "User cancelled file dialog"});
        }
        return nextPickedFile;
    }

    fo4ide::Result<fs::path> pickFolder(const fo4ide::platform::FileDialogOptions&) override {
        return std::unexpected(fo4ide::Error{"NotImplemented", "pickFolder unused"});
    }

    fo4ide::Result<fs::path> pickSavePath(const fo4ide::platform::FileDialogOptions&) override {
        return std::unexpected(fo4ide::Error{"NotImplemented", "pickSavePath unused"});
    }

    fo4ide::Result<void> openExternal(std::string_view) override { return {}; }
    fo4ide::Result<void> openFolder(const fs::path&) override { return {}; }
};

class TempDir {
public:
    explicit TempDir(const std::string& suffix) {
        path_ = fs::temp_directory_path() / ("fo4ide_save_target_test_" + suffix);
        std::error_code ec;
        fs::remove_all(path_, ec);
        fs::create_directories(path_, ec);
    }

    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path_, ec);
    }

    const fs::path& path() const noexcept { return path_; }

private:
    fs::path path_;
};

void putU8(std::vector<std::byte>& out, std::uint32_t value) {
    out.push_back(static_cast<std::byte>(value & 0xFFU));
}

void putU16(std::vector<std::byte>& out, std::uint32_t value) {
    putU8(out, value & 0xFFU);
    putU8(out, (value >> 8) & 0xFFU);
}

void putU32(std::vector<std::byte>& out, std::uint32_t value) {
    putU16(out, value & 0xFFFFU);
    putU16(out, value >> 16);
}

void putU64(std::vector<std::byte>& out, std::uint64_t value) {
    putU32(out, static_cast<std::uint32_t>(value & 0xFFFFFFFFULL));
    putU32(out, static_cast<std::uint32_t>(value >> 32));
}

void putF32(std::vector<std::byte>& out, float value) {
    std::uint32_t bits = 0U;
    std::memcpy(&bits, &value, sizeof(bits));
    putU32(out, bits);
}

void putWString(std::vector<std::byte>& out, const std::string& text) {
    putU16(out, static_cast<std::uint32_t>(text.size()));
    for (const char ch : text) {
        putU8(out, static_cast<unsigned char>(ch));
    }
}

void patchU32(std::vector<std::byte>& out, std::size_t offset, std::uint32_t value) {
    out[offset] = static_cast<std::byte>(value & 0xFFU);
    out[offset + 1U] = static_cast<std::byte>((value >> 8) & 0xFFU);
    out[offset + 2U] = static_cast<std::byte>((value >> 16) & 0xFFU);
    out[offset + 3U] = static_cast<std::byte>((value >> 24) & 0xFFU);
}

std::vector<std::byte> buildPapyrusSection() {
    std::vector<std::byte> sec;
    putU16(sec, 2U);

    const std::vector<std::string> strings = {
        "QuestScript", "Quest", "iStage", "Int",
        "MissingModScript", "<undefined>", "OnUpdate", "ActiveState",
    };
    putU32(sec, static_cast<std::uint32_t>(strings.size()));
    for (const auto& s : strings) {
        putWString(sec, s);
    }

    putU32(sec, 2U);
    putU32(sec, 0U);
    putU32(sec, 1U);
    putU32(sec, 1U);
    putU32(sec, 2U);
    putU32(sec, 3U);
    putU32(sec, 5U);
    putU32(sec, 1U);
    putU32(sec, 0U);

    putU32(sec, 3U);
    putU32(sec, 1001U);
    putU32(sec, 0U);
    putU16(sec, 1U);
    putU16(sec, 0U);
    putU8(sec, 0x40U);
    putU8(sec, 0x01U);
    putU8(sec, 0x23U);
    putU8(sec, 1U);

    putU32(sec, 1002U);
    putU32(sec, 0U);
    putU16(sec, 1U);
    putU16(sec, 0U);
    putU8(sec, 0x00U);
    putU8(sec, 0x00U);
    putU8(sec, 0x00U);
    putU8(sec, 0U);

    putU32(sec, 1003U);
    putU32(sec, 4U);
    putU16(sec, 1U);
    putU16(sec, 0U);
    putU8(sec, 0x40U);
    putU8(sec, 0x02U);
    putU8(sec, 0x00U);
    putU8(sec, 1U);

    putU32(sec, 2U);
    putU32(sec, 2001U);
    putU32(sec, 0U);
    putU16(sec, 0U);
    putU16(sec, 0U);
    putU8(sec, 0x40U);
    putU8(sec, 0x00U);
    putU8(sec, 0x10U);
    putU8(sec, 1U);

    putU32(sec, 2002U);
    putU32(sec, 4U);
    putU16(sec, 0U);
    putU16(sec, 0U);
    putU8(sec, 0x40U);
    putU8(sec, 0x00U);
    putU8(sec, 0x11U);
    putU8(sec, 1U);

    putU32(sec, 2U);
    putU32(sec, 3001U);
    putU8(sec, 3U);
    putU32(sec, 4U);

    putU32(sec, 3002U);
    putU8(sec, 1U);
    putU32(sec, 4U);
    putU32(sec, 2U);

    putU32(sec, 9000U);

    putU32(sec, 2U);
    putU32(sec, 77U);
    putU8(sec, 1U);
    putU8(sec, 0x01U);
    putU32(sec, 1U);
    putU32(sec, 2U);
    putU8(sec, 0U);
    putU8(sec, 0U);
    putU32(sec, 0U);
    putU32(sec, 6U);
    putU32(sec, 7U);
    putU32(sec, 12U);
    putU32(sec, 1001U);

    putU32(sec, 88U);
    putU8(sec, 1U);
    putU8(sec, 0x02U);
    putU32(sec, 1U);
    putU32(sec, 0U);
    putU8(sec, 0U);
    putU8(sec, 0U);
    putU32(sec, 4U);
    putU32(sec, 6U);
    putU32(sec, 7U);
    putU32(sec, 99U);
    putU32(sec, 1003U);

    putU32(sec, 0U);
    return sec;
}

std::vector<std::byte> buildDirtySyntheticFos() {
    std::vector<std::byte> header;
    putU32(header, fo4::save::k_save_version);
    putU32(header, 42U);
    putWString(header, "SoleSurvivor");
    putU32(header, 25U);
    putWString(header, "Sanctuary Hills");
    putWString(header, "0d.5h.12m");
    putWString(header, "HumanRace");
    putU16(header, 0U);
    putF32(header, 850.0F);
    putF32(header, 2000.0F);
    putU64(header, 1ULL);
    putU32(header, 1U);
    putU32(header, 1U);

    std::vector<std::byte> plugins;
    putU8(plugins, 2U);
    putWString(plugins, "Fallout4.esm");
    putWString(plugins, "RemovedMod.esp");
    putU16(plugins, 1U);
    putWString(plugins, "RemovedLight.esl");

    std::vector<std::byte> file;
    for (const char ch : std::string("FO4_SAVEGAME")) {
        putU8(file, static_cast<unsigned char>(ch));
    }
    putU32(file, static_cast<std::uint32_t>(header.size()));
    file.insert(file.end(), header.begin(), header.end());
    putU32(file, 1U);
    putU8(file, 68U);
    putWString(file, "1.0.0");
    putU32(file, static_cast<std::uint32_t>(plugins.size()));
    file.insert(file.end(), plugins.begin(), plugins.end());

    const std::size_t locOffset = file.size();
    for (std::size_t i = 0; i < 25U; ++i) {
        putU32(file, 0U);
    }

    const auto gd1Offset = static_cast<std::uint32_t>(file.size());
    std::vector<std::byte> globalsPayload;
    putU32(globalsPayload, 2U);
    putU8(globalsPayload, 0x40U);
    putU8(globalsPayload, 0x00U);
    putU8(globalsPayload, 59U);
    putF32(globalsPayload, 12.0F);
    putU8(globalsPayload, 0x00U);
    putU8(globalsPayload, 0x00U);
    putU8(globalsPayload, 0x01U);
    putF32(globalsPayload, 5.0F);

    putU32(file, fo4::save::k_global_data_type_globals);
    putU32(file, static_cast<std::uint32_t>(globalsPayload.size()));
    file.insert(file.end(), globalsPayload.begin(), globalsPayload.end());

    const auto gd2Offset = static_cast<std::uint32_t>(file.size());
    putU32(file, 100U);
    putU32(file, 2U);
    putU16(file, 1U);

    const auto cfOffset = static_cast<std::uint32_t>(file.size());
    auto appendCf = [&](std::uint8_t b0, std::uint8_t b1, std::uint8_t b2, std::uint8_t payloadByte) {
        putU8(file, b0);
        putU8(file, b1);
        putU8(file, b2);
        putU32(file, 1U);
        putU8(file, static_cast<std::uint8_t>((0U << 6) | 15U));
        putU8(file, 68U);
        putU8(file, 2U);
        putU8(file, 0U);
        putU8(file, payloadByte);
        putU8(file, payloadByte);
    };
    appendCf(0x40U, 0x00U, 20U, 0xAAU);
    appendCf(0x00U, 0x00U, 0x01U, 0xBBU);
    appendCf(0x00U, 0x00U, 0x02U, 0xCCU);

    const auto gd3Offset = static_cast<std::uint32_t>(file.size());
    const auto papyrus = buildPapyrusSection();
    putU32(file, fo4::save::k_global_data_type_papyrus);
    putU32(file, static_cast<std::uint32_t>(papyrus.size()));
    file.insert(file.end(), papyrus.begin(), papyrus.end());

    const auto formIdOffset = static_cast<std::uint32_t>(file.size());
    putU32(file, 2U);
    putU32(file, (1U << 24) | 2048U);
    putU32(file, (254U << 24) | 2049U);

    const auto unk3Offset = static_cast<std::uint32_t>(file.size());
    putU32(file, 0U);

    patchU32(file, locOffset + 0U, formIdOffset);
    patchU32(file, locOffset + 4U, unk3Offset);
    patchU32(file, locOffset + 8U, gd1Offset);
    patchU32(file, locOffset + 12U, gd2Offset);
    patchU32(file, locOffset + 16U, cfOffset);
    patchU32(file, locOffset + 20U, gd3Offset);
    patchU32(file, locOffset + 24U, 1U);
    patchU32(file, locOffset + 28U, 1U);
    patchU32(file, locOffset + 32U, 1U);
    patchU32(file, locOffset + 36U, 3U);
    return file;
}

void writeBytes(const fs::path& path, const std::vector<std::byte>& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    REQUIRE(out.is_open());
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(out.good());
}

}  // namespace

TEST_CASE("SaveTarget BrowseForSave returns selected file path") {
    FakePlatformServices platform;
    platform.nextPickedFile = fs::path("C:/Saves/Save1.fos");
    fo4ide::app::SaveTarget target(platform, [] { return std::vector<std::string>{}; });

    auto res = target.invoke("BrowseForSave", nlohmann::json::array());
    REQUIRE(res.has_value());
    CHECK(res->get<std::string>() == platform.nextPickedFile.string());
}

TEST_CASE("SaveTarget AnalyzeSave returns health, missing plugins, scripts, threads, globals, and change forms") {
    TempDir dir("analyze");
    const auto fosPath = dir.path() / "Save42.fos";
    writeBytes(fosPath, buildDirtySyntheticFos());

    FakePlatformServices platform;
    fo4ide::app::SaveTarget target(platform, [] {
        return std::vector<std::string>{"Fallout4.esm"};
    });

    auto res = target.invoke("AnalyzeSave", nlohmann::json::array({fosPath.string()}));
    REQUIRE(res.has_value());
    const auto& data = *res;

    CHECK(data.at("header").at("playerName").get<std::string>() == "SoleSurvivor");
    CHECK(data.at("header").at("location").get<std::string>() == "Sanctuary Hills");
    CHECK(data.at("header").at("playerLevel").get<std::uint32_t>() == 25U);

    const auto& health = data.at("health");
    CHECK(health.at("stringTableCount").get<std::uint32_t>() == 8U);
    CHECK(health.at("stringTableCap").get<std::uint32_t>() == 65535U);
    CHECK(health.at("stringTableBloated").get<bool>() == false);
    CHECK(health.at("unattachedInstanceCount").get<std::uint32_t>() == 1U);
    CHECK(health.at("undefinedElementCount").get<std::uint32_t>() >= 1U);
    CHECK(health.at("activeThreadCount").get<std::uint32_t>() == 2U);
    CHECK(health.at("orphanChangeFormCount").get<std::uint32_t>() == 2U);
    CHECK(health.at("missingPlugins") == nlohmann::json::array({"RemovedMod.esp"}));
    CHECK(health.at("missingLightPlugins") == nlohmann::json::array({"RemovedLight.esl"}));

    CHECK(data.at("f4se").at("status").get<std::string>() == "missing");
    CHECK(data.at("plugins").size() == 3U);
    CHECK(data.at("scripts").size() >= 2U);
    CHECK(data.at("activeThreads").size() == 2U);
    CHECK(data.at("globals").size() == 2U);
    CHECK(data.at("changeForms").size() == 3U);
}

TEST_CASE("SaveTarget PreviewClean reports dry-run counts without modifying disk") {
    TempDir dir("preview");
    const auto fosPath = dir.path() / "SavePreview.fos";
    const auto originalBytes = buildDirtySyntheticFos();
    writeBytes(fosPath, originalBytes);

    FakePlatformServices platform;
    fo4ide::app::SaveTarget target(platform, [] {
        return std::vector<std::string>{"Fallout4.esm"};
    });

    const nlohmann::json options{
        {"purgeUnattachedInstances", true},
        {"purgeUndefinedElements", true},
        {"purgeOrphanChangeForms", true},
        {"terminateThreadIds", nlohmann::json::array({77})}
    };
    auto res = target.invoke("PreviewClean", nlohmann::json::array({fosPath.string(), options}));
    REQUIRE(res.has_value());

    CHECK(res->at("dryRun").get<bool>() == true);
    CHECK(res->at("removedUnattachedInstances").get<std::uint32_t>() == 1U);
    CHECK(res->at("removedUndefinedElements").get<std::uint32_t>() >= 1U);
    CHECK(res->at("removedOrphanChangeForms").get<std::uint32_t>() == 2U);
    CHECK(res->at("terminatedThreads").get<std::uint32_t>() == 1U);
    CHECK(res->at("backupCreated").get<bool>() == false);
    CHECK(fs::file_size(fosPath) == originalBytes.size());
    CHECK_FALSE(fs::exists(fs::path(fosPath.string() + ".bak")));
}

TEST_CASE("SaveTarget ApplyClean cleans save, edits global, terminates thread, and creates backup") {
    TempDir dir("apply");
    const auto fosPath = dir.path() / "SaveApply.fos";
    writeBytes(fosPath, buildDirtySyntheticFos());

    FakePlatformServices platform;
    fo4ide::app::SaveTarget target(platform, [] {
        return std::vector<std::string>{"Fallout4.esm"};
    }, [] { return std::vector<std::string>{"notepad.exe"}; });

    const nlohmann::json options{
        {"purgeUnattachedInstances", true},
        {"purgeUndefinedElements", true},
        {"purgeOrphanChangeForms", true},
        {"terminateThreadIds", nlohmann::json::array({77})},
        {"globalEdits", nlohmann::json::array({{{"formId", 59U}, {"value", 99.5}}})},
        {"createBackup", true}
    };
    auto cleaned = target.invoke("ApplyClean", nlohmann::json::array({fosPath.string(), options}));
    REQUIRE(cleaned.has_value());
    CHECK(cleaned->at("dryRun").get<bool>() == false);
    CHECK(cleaned->at("backupCreated").get<bool>() == true);
    CHECK(cleaned->at("removedUnattachedInstances").get<std::uint32_t>() == 1U);
    CHECK(cleaned->at("removedOrphanChangeForms").get<std::uint32_t>() == 2U);
    CHECK(cleaned->at("terminatedThreads").get<std::uint32_t>() == 1U);
    CHECK(cleaned->at("editedGlobals").get<std::uint32_t>() == 1U);
    CHECK(fs::exists(fs::path(fosPath.string() + ".bak")));

    auto after = target.invoke("AnalyzeSave", nlohmann::json::array({fosPath.string()}));
    REQUIRE(after.has_value());
    CHECK(after->at("health").at("unattachedInstanceCount").get<std::uint32_t>() == 0U);
    CHECK(after->at("health").at("undefinedElementCount").get<std::uint32_t>() == 0U);
    CHECK(after->at("health").at("orphanChangeFormCount").get<std::uint32_t>() == 0U);
    CHECK(after->at("health").at("activeThreadCount").get<std::uint32_t>() == 1U);

    bool foundEditedGlobal = false;
    for (const auto& g : after->at("globals")) {
        if (g.at("formId").get<std::uint32_t>() == 59U) {
            CHECK(g.at("value").get<float>() == Catch::Approx(99.5F));
            foundEditedGlobal = true;
        }
    }
    CHECK(foundEditedGlobal);
}

// Detects: ApplyClean must refuse while Fallout4.exe is running because the game holds and rewrites its own saves.
TEST_CASE("SaveTarget ApplyClean refuses while Fallout4.exe runs and leaves the save and backups alone") {
    TempDir dir("apply_game_running");
    const auto fosPath = dir.path() / "SaveRunning.fos";
    const auto originalBytes = buildDirtySyntheticFos();
    writeBytes(fosPath, originalBytes);

    FakePlatformServices platform;
    fo4ide::app::SaveTarget target(platform, [] { return std::vector<std::string>{"Fallout4.esm"}; },
                                   [] { return std::vector<std::string>{"notepad.exe", "FALLOUT4.EXE"}; });

    auto refused = target.invoke("ApplyClean", nlohmann::json::array({fosPath.string(), nlohmann::json::object()}));
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().type == "GameRunning");
    CHECK(fs::file_size(fosPath) == originalBytes.size());
    CHECK_FALSE(fs::exists(fs::path(fosPath.string() + ".bak")));
}

// Detects: outputPath must be a .fos file (any case) so a clean cannot be pointed at an arbitrary file, and a third (MCP output_path) argument must win over options.outputPath.
TEST_CASE("SaveTarget ApplyClean only writes .fos outputs") {
    TempDir dir("apply_extension");
    const auto fosPath = dir.path() / "SaveExt.fos";
    const auto originalBytes = buildDirtySyntheticFos();
    writeBytes(fosPath, originalBytes);

    FakePlatformServices platform;
    fo4ide::app::SaveTarget target(platform, [] { return std::vector<std::string>{"Fallout4.esm"}; },
                                   [] { return std::vector<std::string>{}; });

    const auto badOutput = dir.path() / "Save.esp";
    auto refused = target.invoke("ApplyClean", nlohmann::json::array(
        {fosPath.string(), nlohmann::json{{"outputPath", badOutput.string()}}}));
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().type == "InvalidArgument");
    CHECK_FALSE(fs::exists(badOutput));
    CHECK(fs::file_size(fosPath) == originalBytes.size());

    const auto goodOutput = dir.path() / "Cleaned.FOS";
    auto accepted = target.invoke("ApplyClean", nlohmann::json::array(
        {fosPath.string(), nlohmann::json{{"outputPath", goodOutput.string()}}}));
    REQUIRE(accepted.has_value());
    CHECK(fs::exists(goodOutput));
    CHECK(fs::file_size(fosPath) == originalBytes.size());

    const auto thirdOutput = dir.path() / "Third.fos";
    auto positional = target.invoke("ApplyClean", nlohmann::json::array(
        {fosPath.string(), nlohmann::json{{"outputPath", badOutput.string()}}, thirdOutput.string()}));
    REQUIRE(positional.has_value());
    CHECK(fs::exists(thirdOutput));
    CHECK_FALSE(fs::exists(badOutput));
    CHECK(fs::file_size(fosPath) == originalBytes.size());
}

TEST_CASE("SaveTarget rejects missing file and unknown method") {
    FakePlatformServices platform;
    fo4ide::app::SaveTarget target(platform, [] { return std::vector<std::string>{}; });

    auto missing = target.invoke("AnalyzeSave", nlohmann::json::array({"C:/nonexistent/path/missing.fos"}));
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().type == "FileNotFound");

    auto emptyPath = target.invoke("PreviewClean", nlohmann::json::array({""}));
    REQUIRE_FALSE(emptyPath.has_value());
    CHECK(emptyPath.error().type == "InvalidArgument");

    auto unknown = target.invoke("UnknownSaveOp", nlohmann::json::array());
    REQUIRE_FALSE(unknown.has_value());
    CHECK(unknown.error().type == "UnknownMethod");
}
