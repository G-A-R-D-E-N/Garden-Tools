#include <chrono>
#include "../helpers/TempRoot.hpp"
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4/core/flags.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "plugin_bytes.hpp"

namespace {

std::filesystem::path tempRoot() {
    const auto id = fo4ide_test::uniqueTempName();
    return std::filesystem::temp_directory_path() / ("fo4ide_plugin_merge_" + id);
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
    stream.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    REQUIRE(stream.good());
}

void header(fo4::test::ByteWriter& out, std::uint32_t flags) {
    const auto tes4 = fo4::test::begin_record(out, "TES4", flags, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(0);
    hedr.u32(0x800);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);
}

void writeEdid(fo4::test::ByteWriter& out, std::string_view text) {
    std::vector<std::byte> data;
    for (const char ch : text) data.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    data.push_back(std::byte{0});
    fo4::test::write_subrecord(out, "EDID", std::span<const std::byte>(data));
}

std::vector<std::byte> miscPlugin(std::string_view editorId) {
    fo4::test::ByteWriter out;
    header(out, 0);
    const auto group = fo4::test::begin_group(out, "MISC", 0);
    const auto record = fo4::test::begin_record(out, "MISC", 0, 0x00000800);
    writeEdid(out, editorId);
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
    return out.bytes;
}

std::vector<std::byte> modAOverridePlugin(std::string_view editorId) {
    fo4::test::ByteWriter out;
    const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(1);
    hedr.u32(0x800);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::write_subrecord(out, "MAST", std::string_view{"ModA.esp\0", 9});
    fo4::test::ByteWriter masterData;
    masterData.u32(0);
    masterData.u32(0);
    fo4::test::write_subrecord(out, "DATA", masterData.bytes);
    fo4::test::end_record(out, tes4);
    const auto group = fo4::test::begin_group(out, "MISC", 0);
    const auto record = fo4::test::begin_record(out, "MISC", 0, 0x00000800);
    writeEdid(out, editorId);
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
    return out.bytes;
}

std::vector<std::byte> emptyPlugin() {
    fo4::test::ByteWriter out;
    header(out, 0);
    return out.bytes;
}

std::vector<std::byte> cellWithReferencePlugin() {
    fo4::test::ByteWriter out;
    header(out, 0);
    const auto nested = [&](std::int32_t type, std::uint32_t label) {
        const auto group = fo4::test::begin_group(out, std::string_view{"\0\0\0\0", 4}, type);
        out.patch_u32(group + 8, label);
        return group;
    };
    const auto top = fo4::test::begin_group(out, "CELL", 0);
    const auto block = nested(2, 8);
    const auto subblock = nested(3, 4);
    const auto cell = fo4::test::begin_record(out, "CELL", 0, 0x00000800);
    writeEdid(out, "MergedCell");
    fo4::test::write_subrecord(out, "DATA", std::vector<std::byte>{std::byte{1}, std::byte{0}});
    fo4::test::end_record(out, cell);
    const auto children = nested(6, 0x800);
    const auto temporary = nested(9, 0x800);
    const auto refr = fo4::test::begin_record(out, "REFR", 0, 0x00000801);
    writeEdid(out, "MergedRef");
    fo4::test::end_record(out, refr);
    for (const auto group : {temporary, children, subblock, block, top}) fo4::test::end_group(out, group);
    return out.bytes;
}

std::vector<std::byte> orphanChildGroupPlugin(std::string_view editorId) {
    fo4::test::ByteWriter out;
    header(out, 0);
    const auto top = fo4::test::begin_group(out, "CELL", 0);
    const auto children = fo4::test::begin_group(out, "CELL", 6);
    const auto temporary = fo4::test::begin_group(out, "CELL", 9);
    const auto refr = fo4::test::begin_record(out, "REFR", 0, 0x00000800);
    writeEdid(out, editorId);
    fo4::test::end_record(out, refr);
    fo4::test::end_group(out, temporary);
    fo4::test::end_group(out, children);
    fo4::test::end_group(out, top);
    return out.bytes;
}

nlohmann::json pluginEntry(std::string name, const std::filesystem::path& path, std::string source) {
    return {{"name", std::move(name)}, {"path", path.string()}, {"source", std::move(source)}, {"resolved", true}};
}

std::string readEdid(const fo4::Record& record) {
    for (const auto& sub : record.subrecords) {
        if (sub.signature != fo4::sig_edid || sub.data.empty()) continue;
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

std::vector<std::string> miscEditorIds(const fo4::Plugin& plugin) {
    std::vector<std::string> ids;
    for (const auto& group : plugin.groups) {
        for (const auto& child : group.children) {
            if (const auto* record = std::get_if<fo4::Record>(&child)) ids.push_back(readEdid(*record));
        }
    }
    return ids;
}

struct MergeFixture {
    std::filesystem::path root{tempRoot()};
    Cleanup cleanup{root};
    std::filesystem::path modAPath{root / "mods" / "ModA" / "ModA.esp"};
    std::filesystem::path modBPath{root / "mods" / "ModB" / "ModB.esp"};
    std::filesystem::path nestedPath{root / "mods" / "Nested" / "Nested.esp"};
    std::filesystem::path cellsPath{root / "mods" / "Cells" / "Cells.esp"};
    std::filesystem::path targetPath{root / "mods" / "Target" / "Target.esp"};
    std::filesystem::path patchOnePath{root / "mods" / "PatchOne" / "PatchOne.esp"};
    std::filesystem::path patchTwoPath{root / "mods" / "PatchTwo" / "PatchTwo.esp"};
    fo4ide::plugin::RadiclePluginBackend backend;

    MergeFixture() {
        writeBytes(modAPath, miscPlugin("AlphaItem"));
        writeBytes(modBPath, miscPlugin("BetaItem"));
        writeBytes(nestedPath, orphanChildGroupPlugin("NestedRef"));
        writeBytes(cellsPath, cellWithReferencePlugin());
        writeBytes(targetPath, emptyPlugin());
        writeBytes(patchOnePath, modAOverridePlugin("PatchOneEdit"));
        writeBytes(patchTwoPath, modAOverridePlugin("PatchTwoEdit"));
        REQUIRE(backend.invoke(
            "environment.LoadMo2",
            nlohmann::json{{"plugins", nlohmann::json::array({
                pluginEntry("ModA.esp", modAPath, "ModA"),
                pluginEntry("Cells.esp", cellsPath, "Cells"),
                pluginEntry("ModB.esp", modBPath, "ModB"),
                pluginEntry("Nested.esp", nestedPath, "Nested"),
                pluginEntry("Target.esp", targetPath, "Target"),
                pluginEntry("PatchOne.esp", patchOnePath, "PatchOne"),
                pluginEntry("PatchTwo.esp", patchTwoPath, "PatchTwo")
            })}}).has_value());
    }
};

}  // namespace

TEST_CASE("MergePlugins dry-run reports the renumbering and stages nothing") {
    MergeFixture fixture;
    const auto result = fixture.backend.mergePlugins(
        nlohmann::json::array({"ModA.esp,ModB.esp", "Target.esp", false}));
    REQUIRE(result.has_value());
    REQUIRE(result->is_string());
    const auto text = result->get<std::string>();
    CHECK(text.starts_with("DRY RUN: would merge 2 plugin(s) into Target.esp."));
    CHECK(text.find("2 new record(s) copied") != std::string::npos);
    CHECK(text.find("1 renumbered") != std::string::npos);
    CHECK(text.find("renumbered MISC 000800:ModB.esp -> 000801:Target.esp") != std::string::npos);

    const auto again = fixture.backend.mergePlugins(
        nlohmann::json::array({"ModA.esp,ModB.esp", "Target.esp", false}));
    REQUIRE(again.has_value());
    CHECK(again->get<std::string>() == text);
}

TEST_CASE("MergePlugins dry-run previews a target that is not loaded yet") {
    MergeFixture fixture;
    const auto result = fixture.backend.mergePlugins(
        nlohmann::json::array({"ModA.esp,ModB.esp", "NotYetCreated", false}));
    REQUIRE(result.has_value());
    CHECK(result->get<std::string>().starts_with("DRY RUN: would merge 2 plugin(s) into NotYetCreated.esp."));
}

TEST_CASE("MergePlugins apply stages the merge and SavePlugin writes renumbered records") {
    MergeFixture fixture;
    const auto result = fixture.backend.mergePlugins(
        nlohmann::json::array({"ModA.esp,ModB.esp", "Target.esp", true}));
    REQUIRE(result.has_value());
    const auto text = result->get<std::string>();
    CHECK(text.starts_with("Merged plugins into Target.esp: "));
    CHECK(text.find("SavePlugin to persist") != std::string::npos);

    CHECK(miscEditorIds(fo4::read_plugin_file(fixture.targetPath)).empty());

    REQUIRE(fixture.backend.invoke("backend.SavePlugin", nlohmann::json::array({"Target.esp"})).has_value());
    const auto disk = fo4::read_plugin_file(fixture.targetPath);
    const auto* alpha = fo4::find_record(disk, fo4::FormKey::parse("000800:Target.esp"));
    const auto* beta = fo4::find_record(disk, fo4::FormKey::parse("000801:Target.esp"));
    REQUIRE(alpha != nullptr);
    REQUIRE(beta != nullptr);
    CHECK(readEdid(*alpha) == "AlphaItem");
    CHECK(readEdid(*beta) == "BetaItem");

    const auto sourceB = fo4::read_plugin_file(fixture.modBPath);
    const auto* original = fo4::find_record(sourceB, fo4::FormKey::parse("000800:ModB.esp"));
    REQUIRE(original != nullptr);
    CHECK(readEdid(*original) == "BetaItem");
}

TEST_CASE("MergePlugins merges a cell and its reference and writes the FormID map only on apply") {
    MergeFixture fixture;
    const auto mapPath = fixture.targetPath.parent_path() / "Target.formid-map.txt";

    const auto preview = fixture.backend.mergePlugins(
        nlohmann::json::array({"ModA.esp,Cells.esp", "Target.esp", false}));
    REQUIRE(preview.has_value());
    CHECK(preview->get<std::string>().starts_with("DRY RUN: would merge 2 plugin(s) into Target.esp."));
    CHECK_FALSE(std::filesystem::exists(mapPath));

    const auto applied = fixture.backend.mergePlugins(
        nlohmann::json::array({"ModA.esp,Cells.esp", "Target.esp", true}));
    REQUIRE(applied.has_value());
    CHECK(applied->get<std::string>().find("Target.formid-map.txt") != std::string::npos);

    std::ifstream stream(mapPath, std::ios::binary);
    REQUIRE(stream.good());
    const std::string mapText((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    CHECK(mapText ==
          "000800:ModA.esp -> 000800:Target.esp MISC\n"
          "000800:Cells.esp -> 000802:Target.esp CELL\n"
          "000801:Cells.esp -> 000801:Target.esp REFR\n");

    REQUIRE(fixture.backend.invoke("backend.SavePlugin", nlohmann::json::array({"Target.esp"})).has_value());
    const auto disk = fo4::read_plugin_file(fixture.targetPath);
    const auto* cell = fo4::find_record(disk, fo4::FormKey::parse("000802:Target.esp"));
    const auto* refr = fo4::find_record(disk, fo4::FormKey::parse("000801:Target.esp"));
    REQUIRE(cell != nullptr);
    REQUIRE(refr != nullptr);
    CHECK(readEdid(*cell) == "MergedCell");
    CHECK(readEdid(*refr) == "MergedRef");
}

TEST_CASE("MergePlugins refuses a child GRUP without an owner record and leaves the target untouched") {
    MergeFixture fixture;
    const auto preview = fixture.backend.mergePlugins(
        nlohmann::json::array({"ModA.esp,Nested.esp", "Target.esp", false}));
    REQUIRE(preview.has_value());
    const auto previewText = preview->get<std::string>();
    CHECK(previewText.starts_with("DRY RUN: REFUSED."));
    CHECK(previewText.find("Nested.esp") != std::string::npos);
    CHECK(previewText.find("child GRUP") != std::string::npos);

    const auto applied = fixture.backend.mergePlugins(
        nlohmann::json::array({"ModA.esp,Nested.esp", "Target.esp", true}));
    REQUIRE_FALSE(applied.has_value());
    CHECK(applied.error().type == "MergePluginsRefused");

    const auto after = fixture.backend.mergePlugins(
        nlohmann::json::array({"ModA.esp,ModB.esp", "Target.esp", false}));
    REQUIRE(after.has_value());
    CHECK(after->get<std::string>().find("1 renumbered") != std::string::npos);
}

TEST_CASE("MergePlugins rejects a target that is also a source") {
    MergeFixture fixture;
    const auto result = fixture.backend.mergePlugins(
        nlohmann::json::array({"ModA.esp,Target.esp", "Target.esp", true}));
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().type == "MergeTargetIsSource");
}

TEST_CASE("MergePlugins reports a source that is not loaded") {
    MergeFixture fixture;
    const auto result = fixture.backend.mergePlugins(
        nlohmann::json::array({"ModA.esp,Missing.esp", "Target.esp", false}));
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().type == "SourcePluginNotLoaded");
}

TEST_CASE("MergePlugins needs sources and a target name") {
    MergeFixture fixture;
    const auto noSources = fixture.backend.mergePlugins(nlohmann::json::array({" , ", "Target.esp", false}));
    REQUIRE_FALSE(noSources.has_value());
    CHECK(noSources.error().type == "MergeNeedsSources");

    const auto noTarget = fixture.backend.mergePlugins(nlohmann::json::array({"ModA.esp", "  ", false}));
    REQUIRE_FALSE(noTarget.has_value());
    CHECK(noTarget.error().type == "TargetPluginMissing");
}

TEST_CASE("MergePlugins refuses to preview into a protected game plugin name") {
    MergeFixture fixture;
    const auto result = fixture.backend.mergePlugins(
        nlohmann::json::array({"ModA.esp", "Fallout4.esm", false}));
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().type == "PluginProtected");
}

TEST_CASE("MergePlugins sorts the sources by load order whatever order the caller lists them in") {
    MergeFixture fixture;
    const auto result = fixture.backend.mergePlugins(
        nlohmann::json::array({"ModB.esp,ModA.esp", "Target.esp", false}));
    REQUIRE(result.has_value());
    CHECK(result->get<std::string>().find("renumbered MISC 000800:ModB.esp -> 000801:Target.esp") !=
          std::string::npos);
}

TEST_CASE("MergePlugins dry-run names the records it would replace in the target") {
    MergeFixture fixture;
    const auto preview = fixture.backend.mergePlugins(
        nlohmann::json::array({"PatchOne.esp", "PatchTwo.esp", false}));
    REQUIRE(preview.has_value());
    CHECK(preview->get<std::string>().find(
              "would replace 1 record(s) already in PatchTwo.esp: 000800:ModA.esp") != std::string::npos);
}
