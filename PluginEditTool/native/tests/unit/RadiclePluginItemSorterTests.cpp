#include <chrono>
#include "../helpers/TempRoot.hpp"
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4/core/flags.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "plugin_bytes.hpp"

namespace {

std::filesystem::path tempRoot() {
    return std::filesystem::temp_directory_path() / ("fo4ide_item_sorter_" + fo4ide_test::uniqueTempName());
}

struct Cleanup {
    std::filesystem::path root;
    ~Cleanup() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

void writeBytes(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    REQUIRE(stream.good());
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(stream.good());
}

void header(fo4::test::ByteWriter& out, std::uint32_t flags) {
    const auto tes4 = fo4::test::begin_record(out, "TES4", flags, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(0);
    hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);
}

void writeText(fo4::test::ByteWriter& out, const char* signature, std::string_view text) {
    std::vector<std::byte> data;
    for (const char ch : text) data.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    data.push_back(std::byte{0});
    fo4::test::write_subrecord(out, signature, std::span<const std::byte>(data));
}

std::vector<std::byte> miscMaster() {
    fo4::test::ByteWriter out;
    header(out, fo4::RecordFlags::master);
    const auto group = fo4::test::begin_group(out, "MISC", 0);
    const auto record = fo4::test::begin_record(out, "MISC", 0, 0x00000800);
    writeText(out, "EDID", "Widget");
    writeText(out, "FULL", "Widget");
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
    return out.bytes;
}

std::vector<std::byte> emptyPlugin() {
    fo4::test::ByteWriter out;
    header(out, 0);
    return out.bytes;
}

nlohmann::json pluginEntry(std::string name, const std::filesystem::path& path, std::string source) {
    return {{"name", std::move(name)}, {"path", path.string()}, {"source", std::move(source)}, {"resolved", true}};
}

std::string readFull(const fo4::Record& record) {
    for (const auto& sub : record.subrecords) {
        if (sub.signature.to_string() != "FULL" || sub.data.empty()) continue;
        std::string out;
        for (const auto byte : sub.data) {
            const auto ch = static_cast<char>(std::to_integer<std::uint8_t>(byte));
            if (ch == '\0') break;
            out.push_back(ch);
        }
        return out;
    }
    return {};
}

struct SorterFixture {
    std::filesystem::path root{tempRoot()};
    Cleanup cleanup{root};
    std::filesystem::path patchPath{root / "mods" / "Sorted" / "Sorted.esp"};
    fo4ide::plugin::RadiclePluginBackend backend;

    SorterFixture() {
        const auto basePath = root / "mods" / "Base" / "Base.esm";
        writeBytes(basePath, miscMaster());
        writeBytes(patchPath, emptyPlugin());
        REQUIRE(backend.invoke(
            "environment.LoadMo2",
            nlohmann::json{{"plugins", nlohmann::json::array({
                pluginEntry("Base.esm", basePath, "Base"),
                pluginEntry("Sorted.esp", patchPath, "Sorted")
            })}}).has_value());
    }
};

}  // namespace

TEST_CASE("BuildSorterPatch dry run lists the planned rename and stages nothing") {
    SorterFixture fixture;
    const auto result = fixture.backend.buildSorterPatch(
        nlohmann::json::array({"Sorted.esp", "bracket", "", "", "", "", true}));
    REQUIRE(result.has_value());
    REQUIRE(result->is_string());
    const auto report = nlohmann::json::parse(result->get<std::string>());
    REQUIRE(report.at("rows").size() == 1);
    CHECK(report.at("rows")[0].at("oldName") == "Widget");
    CHECK(report.at("rows")[0].at("newName").get<std::string>().ends_with("Widget"));
    CHECK(report.at("rows")[0].at("newName") != "Widget");

    const auto applied = fixture.backend.buildSorterPatch(
        nlohmann::json::array({"Sorted.esp", "bracket", "", "", "", "", false}));
    REQUIRE(applied.has_value());
    CHECK(applied->get<std::string>().starts_with("Sorter patch Sorted.esp: tagged 1 item(s)"));
}

TEST_CASE("BuildSorterPatch writes the tagged name into the patch and a rerun does not tag it twice") {
    SorterFixture fixture;
    const auto built = fixture.backend.buildSorterPatch(
        nlohmann::json::array({"Sorted.esp", "bracket", "", "", "", "", false}));
    REQUIRE(built.has_value());
    CHECK(built->get<std::string>().starts_with("Sorter patch Sorted.esp: tagged 1 item(s), ESL-flagged"));

    REQUIRE(fixture.backend.invoke("backend.SavePlugin", nlohmann::json::array({"Sorted.esp"})).has_value());
    const auto disk = fo4::read_plugin_file(fixture.patchPath);
    const auto* record = fo4::find_record(disk, fo4::FormKey::parse("000800:Base.esm"));
    REQUIRE(record != nullptr);
    const auto name = readFull(*record);
    CHECK(name.starts_with("["));
    CHECK(name.ends_with("Widget"));

    const auto again = fixture.backend.buildSorterPatch(
        nlohmann::json::array({"Sorted.esp", "bracket", "", "", "", "", false}));
    REQUIRE(again.has_value());
    const auto text = again->get<std::string>();
    CHECK(text.starts_with("Nothing to tag"));

    const auto report = fixture.backend.buildSorterPatch(
        nlohmann::json::array({"Sorted.esp", "bracket", "", "", "", "", true}));
    REQUIRE(report.has_value());
    const auto rerun = nlohmann::json::parse(report->get<std::string>());
    CHECK(rerun.at("rows").empty());
    CHECK(rerun.at("counts").at("already_tagged") == 1);
}

TEST_CASE("BuildSorterPatch refuses an unknown style before touching anything") {
    SorterFixture fixture;
    const auto result = fixture.backend.buildSorterPatch(
        nlohmann::json::array({"Sorted.esp", "sparkles", "", "", "", "", true}));
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().type == "InvalidSorterStyle");
}

TEST_CASE("BuildSorterPatch reports bad arguments, unusable rules and an unloaded target with their error types") {
    SorterFixture fixture;
    const auto refusedType = [&](const nlohmann::json& arguments) {
        const auto result = fixture.backend.buildSorterPatch(arguments);
        REQUIRE_FALSE(result.has_value());
        return result.error().type;
    };

    CHECK(refusedType(nlohmann::json::array({"", "bracket", "", "", "", "", true})) == "PatchPluginMissing");
    CHECK(refusedType(nlohmann::json::array({"Sorted.esp", "bracket", "", "", "", "", "yes"})) ==
          "InvalidDryRunFlag");
    CHECK(refusedType(nlohmann::json::array({"Sorted.esp", "bracket", "", "",
                                             (fixture.root / "missing-rules.json").string(), "", true})) ==
          "SorterRulesUnreadable");

    const auto badRules = fixture.root / "bad-rules.json";
    std::ofstream(badRules, std::ios::binary) << "{";
    CHECK(refusedType(nlohmann::json::array({"Sorted.esp", "bracket", "", "", badRules.string(), "", true})) ==
          "SorterRulesInvalid");

    CHECK(refusedType(nlohmann::json::array({"Missing.esp", "bracket", "", "", "", "", false})) ==
          "TargetPluginNotLoaded");
}
