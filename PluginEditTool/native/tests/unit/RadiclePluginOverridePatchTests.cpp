#include <chrono>
#include "../helpers/TempRoot.hpp"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4/core/flags.hpp>
#include <fo4/forms/leveled_list.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "plugin_bytes.hpp"

namespace {

std::filesystem::path tempRoot() {
    const auto id = fo4ide_test::uniqueTempName();
    return std::filesystem::temp_directory_path() / ("fo4ide_override_patch_" + id);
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

void headerWithMasters(fo4::test::ByteWriter& out, std::uint32_t flags,
                      std::initializer_list<std::string_view> masters) {
    const auto tes4 = fo4::test::begin_record(out, "TES4", flags, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(0);
    hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    for (const auto master : masters) {
        std::vector<std::byte> name;
        for (const char ch : master) name.push_back(std::byte{static_cast<std::uint8_t>(ch)});
        name.push_back(std::byte{0});
        fo4::test::write_subrecord(out, "MAST", name);
        fo4::test::ByteWriter data;
        data.u32(0);
        data.u32(0);
        fo4::test::write_subrecord(out, "DATA", data.bytes);
    }
    fo4::test::end_record(out, tes4);
}

void header(fo4::test::ByteWriter& out, std::uint32_t flags, std::string_view master = {}) {
    if (master.empty()) {
        headerWithMasters(out, flags, {});
    } else {
        headerWithMasters(out, flags, {master});
    }
}

void writeEdid(fo4::test::ByteWriter& out, std::string_view text) {
    std::vector<std::byte> data;
    for (const char ch : text) data.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    data.push_back(std::byte{0});
    fo4::test::write_subrecord(out, "EDID", std::span<const std::byte>(data));
}

// A plugin owning MISC 000800 in its own name (used as the origin master).
std::vector<std::byte> miscMaster(std::string_view editorId) {
    fo4::test::ByteWriter out;
    header(out, fo4::RecordFlags::master);
    const auto group = fo4::test::begin_group(out, "MISC", 0);
    const auto record = fo4::test::begin_record(out, "MISC", 0, 0x00000800);
    writeEdid(out, editorId);
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
    return out.bytes;
}

// A plugin overriding Base.esm's MISC 000800.
std::vector<std::byte> miscOverride(std::string_view editorId) {
    fo4::test::ByteWriter out;
    header(out, 0, "Base.esm");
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

void writeFvpaSteel(fo4::test::ByteWriter& out) {
    fo4::test::ByteWriter fvpa;
    fvpa.u32(0x00000F00);
    fvpa.u32(1);
    fo4::test::write_subrecord(out, "FVPA", fvpa.bytes);
}

// Base.esm master: CMPO 000F00 "SteelComp", CMPO 000F01 "OtherComp", and COBJ
// 000800 whose FVPA uses only 000F00.
std::vector<std::byte> cobjMaster() {
    fo4::test::ByteWriter out;
    header(out, fo4::RecordFlags::master);
    const auto cmpoGroup = fo4::test::begin_group(out, "CMPO", 0);
    const auto steel = fo4::test::begin_record(out, "CMPO", 0, 0x00000F00);
    writeEdid(out, "SteelComp");
    fo4::test::end_record(out, steel);
    const auto other = fo4::test::begin_record(out, "CMPO", 0, 0x00000F01);
    writeEdid(out, "OtherComp");
    fo4::test::end_record(out, other);
    fo4::test::end_group(out, cmpoGroup);

    const auto cobjGroup = fo4::test::begin_group(out, "COBJ", 0);
    const auto cobj = fo4::test::begin_record(out, "COBJ", 0, 0x00000800);
    writeEdid(out, "RecipeBase");
    writeFvpaSteel(out);
    fo4::test::end_record(out, cobj);
    fo4::test::end_group(out, cobjGroup);
    return out.bytes;
}

// A plugin overriding Base.esm's COBJ 000800, keeping the 000F00 FVPA component.
std::vector<std::byte> cobjOverride(std::string_view editorId) {
    fo4::test::ByteWriter out;
    header(out, 0, "Base.esm");
    const auto group = fo4::test::begin_group(out, "COBJ", 0);
    const auto cobj = fo4::test::begin_record(out, "COBJ", 0, 0x00000800);
    writeEdid(out, editorId);
    writeFvpaSteel(out);
    fo4::test::end_record(out, cobj);
    fo4::test::end_group(out, group);
    return out.bytes;
}

std::vector<std::byte> nestedRefrPlugin(std::uint32_t flags, std::string_view master,
                                        std::string_view editorId) {
    fo4::test::ByteWriter out;
    header(out, flags, master);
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

// Loads Base.esm (origin) + ModA/ModB (overrides) + an empty editable Patch.
struct OverrideFixture {
    std::filesystem::path root{tempRoot()};
    Cleanup cleanup{root};
    std::filesystem::path patchPath{root / "mods" / "Patch" / "Patch.esp"};
    fo4ide::plugin::RadiclePluginBackend backend;

    OverrideFixture() {
        const auto basePath = root / "mods" / "Base" / "Base.esm";
        const auto modAPath = root / "mods" / "ModA" / "ModA.esp";
        const auto modBPath = root / "mods" / "ModB" / "ModB.esp";
        writeBytes(basePath, miscMaster("WidgetBase"));
        writeBytes(modAPath, miscOverride("WidgetA"));
        writeBytes(modBPath, miscOverride("WidgetB"));
        writeBytes(patchPath, emptyPlugin());
        REQUIRE(backend.invoke(
            "environment.LoadMo2",
            nlohmann::json{{"plugins", nlohmann::json::array({
                pluginEntry("Base.esm", basePath, "Base"),
                pluginEntry("ModA.esp", modAPath, "ModA"),
                pluginEntry("ModB.esp", modBPath, "ModB"),
                pluginEntry("Patch.esp", patchPath, "Patch")
            })}}).has_value());
    }
};

std::vector<std::byte> keywordMisc(std::uint32_t flags, std::string_view master,
                                   std::initializer_list<std::uint32_t> keywords) {
    fo4::test::ByteWriter out;
    header(out, flags, master);
    const auto group = fo4::test::begin_group(out, "MISC", 0);
    const auto record = fo4::test::begin_record(out, "MISC", 0, 0x00000800);
    writeEdid(out, "Widget");
    fo4::test::ByteWriter size;
    size.u32(static_cast<std::uint32_t>(keywords.size()));
    fo4::test::write_subrecord(out, "KSIZ", size.bytes);
    fo4::test::ByteWriter list;
    for (const auto keyword : keywords) list.u32(keyword);
    fo4::test::write_subrecord(out, "KWDA", list.bytes);
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
    return out.bytes;
}

std::vector<std::byte> patchWithUnusedMaster(bool withUndecodableRecord) {
    fo4::test::ByteWriter out;
    if (!withUndecodableRecord) {
        headerWithMasters(out, 0, {"ModC.esp"});
    } else {
        headerWithMasters(out, 0, {"Base.esm", "ModC.esp"});
        const auto group = fo4::test::begin_group(out, "MISC", 0);
        const auto record =
            fo4::test::begin_record(out, "MISC", fo4::RecordFlags::compressed, 0x02000900);
        out.u32(8);
        out.u32(0xDEADBEEF);
        fo4::test::end_record(out, record);
        fo4::test::end_group(out, group);
    }
    return out.bytes;
}

std::vector<std::uint32_t> keywordsOf(const fo4::Record& record) {
    std::vector<std::uint32_t> out;
    for (const auto& sub : record.subrecords) {
        if (sub.signature.to_string() != "KWDA") continue;
        for (std::size_t offset = 0; offset + 4 <= sub.data.size(); offset += 4) {
            std::uint32_t raw = 0;
            std::memcpy(&raw, sub.data.data() + offset, sizeof(raw));
            out.push_back(raw);
        }
    }
    return out;
}

struct FullMergeFixture {
    std::filesystem::path root{tempRoot()};
    Cleanup cleanup{root};
    std::filesystem::path patchPath{root / "mods" / "Patch" / "Patch.esp"};
    fo4ide::plugin::RadiclePluginBackend backend;

    explicit FullMergeFixture(std::vector<std::byte> patchBytes = emptyPlugin(), bool withModC = false) {
        const auto basePath = root / "mods" / "Base" / "Base.esm";
        const auto modAPath = root / "mods" / "ModA" / "ModA.esp";
        const auto modBPath = root / "mods" / "ModB" / "ModB.esp";
        const auto modCPath = root / "mods" / "ModC" / "ModC.esp";
        writeBytes(basePath, keywordMisc(fo4::RecordFlags::master, {}, {0x801, 0x802}));
        writeBytes(modAPath, keywordMisc(0, "Base.esm", {0x801, 0x802, 0x803}));
        writeBytes(modBPath, keywordMisc(0, "Base.esm", {0x802}));
        writeBytes(patchPath, patchBytes);
        auto plugins = nlohmann::json::array({
            pluginEntry("Base.esm", basePath, "Base"),
            pluginEntry("ModA.esp", modAPath, "ModA"),
            pluginEntry("ModB.esp", modBPath, "ModB")
        });
        if (withModC) {
            writeBytes(modCPath, emptyPlugin());
            plugins.push_back(pluginEntry("ModC.esp", modCPath, "ModC"));
        }
        plugins.push_back(pluginEntry("Patch.esp", patchPath, "Patch"));
        REQUIRE(backend.invoke(
            "environment.LoadMo2", nlohmann::json{{"plugins", std::move(plugins)}}).has_value());
    }
};

// Base.esm COBJ 000800 (FVPA uses CMPO 000F00), overridden by ModA then ModB.
struct ComponentOverrideFixture {
    std::filesystem::path root{tempRoot()};
    Cleanup cleanup{root};
    std::filesystem::path patchPath{root / "mods" / "Patch" / "Patch.esp"};
    fo4ide::plugin::RadiclePluginBackend backend;

    ComponentOverrideFixture() {
        const auto basePath = root / "mods" / "Base" / "Base.esm";
        const auto modAPath = root / "mods" / "ModA" / "ModA.esp";
        const auto modBPath = root / "mods" / "ModB" / "ModB.esp";
        writeBytes(basePath, cobjMaster());
        writeBytes(modAPath, cobjOverride("RecipeA"));
        writeBytes(modBPath, cobjOverride("RecipeB"));
        writeBytes(patchPath, emptyPlugin());
        REQUIRE(backend.invoke(
            "environment.LoadMo2",
            nlohmann::json{{"plugins", nlohmann::json::array({
                pluginEntry("Base.esm", basePath, "Base"),
                pluginEntry("ModA.esp", modAPath, "ModA"),
                pluginEntry("ModB.esp", modBPath, "ModB"),
                pluginEntry("Patch.esp", patchPath, "Patch")
            })}}).has_value());
    }
};

struct LeveledEntry {
    std::uint16_t level;
    std::uint32_t item;
    std::uint16_t count{1};
    std::uint32_t owner{0};
    std::uint32_t global{0};
};

// Invariant: one LVLI 000800, owned by Base.esm when isMaster, else an override of it.
std::vector<std::byte> leveledListPlugin(bool isMaster, const std::vector<LeveledEntry>& entries) {
    fo4::test::ByteWriter out;
    if (isMaster) header(out, fo4::RecordFlags::master);
    else header(out, 0, "Base.esm");
    const auto group = fo4::test::begin_group(out, "LVLI", 0);
    const auto record = fo4::test::begin_record(out, "LVLI", 0, 0x00000800);
    writeEdid(out, "LootList");
    fo4::test::write_subrecord(out, "LVLD", std::string_view{"\0", 1});
    for (const auto& entry : entries) {
        fo4::test::ByteWriter body;
        body.u16(entry.level);
        body.u16(0);
        body.u32(entry.item);
        body.u16(entry.count);
        body.u8(0);
        body.u8(0);
        fo4::test::write_subrecord(out, "LVLO", body.bytes);
        if (entry.owner == 0) continue;
        fo4::test::ByteWriter extra;
        extra.u32(entry.owner);
        extra.u32(entry.global);
        extra.f32(1.0F);
        fo4::test::write_subrecord(out, "COED", extra.bytes);
    }
    fo4::test::ByteWriter count;
    count.u8(static_cast<std::uint8_t>(entries.size()));
    fo4::test::write_subrecord(out, "LLCT", count.bytes);
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
    return out.bytes;
}

// Invariant: Base.esm LVLI {1:900}; ModA adds {2:901}; ModB (the winner) adds {3:902}; empty editable Patch.
// Invariant: with conflicting set, ModA gives the count of {1:900} as 5 and ModB gives it as 7.
struct ListMergeFixture {
    std::filesystem::path root{tempRoot()};
    Cleanup cleanup{root};
    std::filesystem::path patchPath{root / "mods" / "Patch" / "Patch.esp"};
    fo4ide::plugin::RadiclePluginBackend backend;

    std::filesystem::path basePath{root / "mods" / "Base" / "Base.esm"};
    std::filesystem::path modAPath{root / "mods" / "ModA" / "ModA.esp"};
    std::filesystem::path modBPath{root / "mods" / "ModB" / "ModB.esp"};

    explicit ListMergeFixture(bool conflicting = false) {
        writeBytes(basePath, leveledListPlugin(true, {{1, 0x900}}));
        const std::uint16_t countA = conflicting ? 5 : 1;
        const std::uint16_t countB = conflicting ? 7 : 1;
        writeBytes(modAPath, leveledListPlugin(false, {{1, 0x900, countA}, {2, 0x901}}));
        writeBytes(modBPath, leveledListPlugin(false, {{1, 0x900, countB}, {3, 0x902}}));
        writeBytes(patchPath, emptyPlugin());
        load();
    }

    void load() {
        REQUIRE(backend.invoke(
            "environment.LoadMo2",
            nlohmann::json{{"plugins", nlohmann::json::array({
                pluginEntry("Base.esm", basePath, "Base"),
                pluginEntry("ModA.esp", modAPath, "ModA"),
                pluginEntry("ModB.esp", modBPath, "ModB"),
                pluginEntry("Patch.esp", patchPath, "Patch")
            })}}).has_value());
    }
};

}  // namespace

TEST_CASE("CreateMergedPatch dry-run lists the contested winners") {
    OverrideFixture fixture;
    const auto result = fixture.backend.createMergedPatch(
        nlohmann::json::array({"ModA.esp,ModB.esp", "Patch.esp", false}));
    REQUIRE(result.has_value());
    REQUIRE(result->is_string());
    const auto text = result->get<std::string>();
    CHECK(text.find("DRY RUN") != std::string::npos);
    CHECK(text.find("ModB.esp: 1 record(s) win") != std::string::npos);
}

TEST_CASE("CreateMergedPatch forwards the winning version into the patch") {
    OverrideFixture fixture;
    const auto result = fixture.backend.createMergedPatch(
        nlohmann::json::array({"ModA.esp,ModB.esp", "Patch.esp", true}));
    REQUIRE(result.has_value());
    REQUIRE(result->is_string());
    CHECK(result->get<std::string>().starts_with("Merged patch Patch.esp: forwarded 1 of 1"));
    CHECK(result->get<std::string>().find("SavePlugin to persist") != std::string::npos);
    CHECK(result->get<std::string>().find("Written to disk") == std::string::npos);

    const auto beforeSave = fo4::read_plugin_file(fixture.patchPath);
    CHECK(fo4::find_record(
        beforeSave, fo4::FormKey::parse("000800:Base.esm")) == nullptr);

    REQUIRE(fixture.backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto disk = fo4::read_plugin_file(fixture.patchPath);
    const auto* record = fo4::find_record(disk, fo4::FormKey::parse("000800:Base.esm"));
    REQUIRE(record != nullptr);
    CHECK(readEdid(*record) == "WidgetB");
}

TEST_CASE("CreateMergedPatch refuses to overwrite an existing patch override") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto basePath = root / "mods" / "Base" / "Base.esm";
    const auto modAPath = root / "mods" / "ModA" / "ModA.esp";
    const auto modBPath = root / "mods" / "ModB" / "ModB.esp";
    const auto patchPath = root / "mods" / "Patch" / "Patch.esp";
    writeBytes(basePath, miscMaster("WidgetBase"));
    writeBytes(modAPath, miscOverride("WidgetA"));
    writeBytes(modBPath, miscOverride("WidgetB"));
    writeBytes(patchPath, miscOverride("WidgetPatch"));

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke(
        "environment.LoadMo2",
        nlohmann::json{{"plugins", nlohmann::json::array({
            pluginEntry("Base.esm", basePath, "Base"),
            pluginEntry("ModA.esp", modAPath, "ModA"),
            pluginEntry("ModB.esp", modBPath, "ModB"),
            pluginEntry("Patch.esp", patchPath, "Patch")
        })}}).has_value());

    const auto result = backend.createMergedPatch(
        nlohmann::json::array({"ModA.esp,ModB.esp", "Patch.esp", true}));
    REQUIRE(result.has_value());
    const auto text = result->get<std::string>();
    CHECK(text.find("forwarded 0 of 1") != std::string::npos);
    CHECK(text.find("already present in the patch") != std::string::npos);

    const auto disk = fo4::read_plugin_file(patchPath);
    const auto* record = fo4::find_record(disk, fo4::FormKey::parse("000800:Base.esm"));
    REQUIRE(record != nullptr);
    CHECK(readEdid(*record) == "WidgetPatch");  // preserved, not clobbered with WidgetB
}

TEST_CASE("CreateMergedPatch requires at least two source plugins") {
    OverrideFixture fixture;
    const auto result = fixture.backend.createMergedPatch(
        nlohmann::json::array({"ModA.esp", "Patch.esp", true}));
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().type == "MergedPatchNeedsSources");
}

TEST_CASE("CreateFullMergedPatch dry-run reports the merged records without staging them") {
    FullMergeFixture fixture;
    const auto result = fixture.backend.createFullMergedPatch(
        nlohmann::json::array({"ModA.esp,ModB.esp", "Patch.esp", false}));
    REQUIRE(result.has_value());
    const auto text = result->get<std::string>();
    CHECK(text.find("DRY RUN") != std::string::npos);
    CHECK(text.find("1 record(s) merged: MISC 1") != std::string::npos);

    const auto disk = fo4::read_plugin_file(fixture.patchPath);
    CHECK(fo4::find_record(disk, fo4::FormKey::parse("000800:Base.esm")) == nullptr);
}

TEST_CASE("CreateFullMergedPatch keeps one override's addition and the other's removal") {
    FullMergeFixture fixture;
    const auto result = fixture.backend.createFullMergedPatch(
        nlohmann::json::array({"ModA.esp,ModB.esp", "Patch.esp", true}));
    REQUIRE(result.has_value());
    const auto text = result->get<std::string>();
    CHECK(text.starts_with("Merged patch Patch.esp: 1 record(s) merged"));
    CHECK(text.find("SavePlugin to persist") != std::string::npos);
    CHECK(text.find("unused master") == std::string::npos);

    REQUIRE(fixture.backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto disk = fo4::read_plugin_file(fixture.patchPath);
    const auto* record = fo4::find_record(disk, fo4::FormKey::parse("000800:Base.esm"));
    REQUIRE(record != nullptr);
    CHECK(keywordsOf(*record) == std::vector<std::uint32_t>{0x802, 0x803});
    REQUIRE(disk.header.masters.size() == 1);
    CHECK(std::string(disk.header.masters[0].key.filename()) == "Base.esm");
}

TEST_CASE("CreateFullMergedPatch removes a master the patch carried and nothing uses") {
    FullMergeFixture fixture(patchWithUnusedMaster(false), true);
    const auto result = fixture.backend.createFullMergedPatch(
        nlohmann::json::array({"ModA.esp,ModB.esp", "Patch.esp", true}));
    REQUIRE(result.has_value());
    CHECK(result->get<std::string>().find("Removed 1 unused master(s).") != std::string::npos);

    REQUIRE(fixture.backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto disk = fo4::read_plugin_file(fixture.patchPath);
    REQUIRE(disk.header.masters.size() == 1);
    CHECK(std::string(disk.header.masters[0].key.filename()) == "Base.esm");
}

TEST_CASE("CreateFullMergedPatch keeps every master when the patch cannot be fully scanned") {
    FullMergeFixture fixture(patchWithUnusedMaster(true), true);
    const auto result = fixture.backend.createFullMergedPatch(
        nlohmann::json::array({"ModA.esp,ModB.esp", "Patch.esp", true}));
    REQUIRE(result.has_value());
    const auto text = result->get<std::string>();
    CHECK(text.starts_with("Merged patch Patch.esp: 1 record(s) merged"));
    CHECK(text.find("unused master") == std::string::npos);
}

TEST_CASE("CreateFullMergedPatch dry run never removes masters") {
    FullMergeFixture fixture(patchWithUnusedMaster(false), true);
    const auto result = fixture.backend.createFullMergedPatch(
        nlohmann::json::array({"ModA.esp,ModB.esp", "Patch.esp", false}));
    REQUIRE(result.has_value());
    const auto text = result->get<std::string>();
    CHECK(text.find("DRY RUN") != std::string::npos);
    CHECK(text.find("unused master") == std::string::npos);

    const auto disk = fo4::read_plugin_file(fixture.patchPath);
    REQUIRE(disk.header.masters.size() == 1);
    CHECK(std::string(disk.header.masters[0].key.filename()) == "ModC.esp");
}

// Detects: an applied merge with nothing to merge staging the patch, which left an empty auto-created patch behind.
TEST_CASE("CreateFullMergedPatch reports nothing to merge and stages nothing when no list differs") {
    OverrideFixture fixture;
    const auto result = fixture.backend.createFullMergedPatch(
        nlohmann::json::array({"ModA.esp,ModB.esp", "Patch.esp", true}));
    REQUIRE(result.has_value());
    const auto text = result->get<std::string>();
    CHECK(text.starts_with("No list needs merging into Patch.esp (0 record(s) merged"));
    CHECK(text.find("nothing to merge") != std::string::npos);
    CHECK_FALSE(text.starts_with("Merged patch"));

    REQUIRE(fixture.backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto disk = fo4::read_plugin_file(fixture.patchPath);
    CHECK(fo4::find_record(disk, fo4::FormKey::parse("000800:Base.esm")) == nullptr);
}

TEST_CASE("CreateFullMergedPatch is not capped at 5000 records", "[slow]") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto basePath = root / "mods" / "Base" / "Base.esm";
    const auto modAPath = root / "mods" / "ModA" / "ModA.esp";
    const auto modBPath = root / "mods" / "ModB" / "ModB.esp";
    const auto patchPath = root / "mods" / "Patch" / "Patch.esp";
    constexpr std::uint32_t count = 5100;
    const auto manyMiscs = [&](std::uint32_t flags, std::string_view master,
                               std::initializer_list<std::uint32_t> keywords) {
        fo4::test::ByteWriter out;
        header(out, flags, master);
        const auto group = fo4::test::begin_group(out, "MISC", 0);
        for (std::uint32_t index = 0; index < count; ++index) {
            const auto record = fo4::test::begin_record(out, "MISC", 0, 0x00001000 + index);
            writeEdid(out, "Widget");
            fo4::test::ByteWriter size;
            size.u32(static_cast<std::uint32_t>(keywords.size()));
            fo4::test::write_subrecord(out, "KSIZ", size.bytes);
            fo4::test::ByteWriter list;
            for (const auto keyword : keywords) list.u32(keyword);
            fo4::test::write_subrecord(out, "KWDA", list.bytes);
            fo4::test::end_record(out, record);
        }
        fo4::test::end_group(out, group);
        return out.bytes;
    };
    writeBytes(basePath, manyMiscs(fo4::RecordFlags::master, {}, {0x801}));
    writeBytes(modAPath, manyMiscs(0, "Base.esm", {0x801, 0x803}));
    writeBytes(modBPath, manyMiscs(0, "Base.esm", {0x801, 0x802}));
    writeBytes(patchPath, emptyPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke(
        "environment.LoadMo2",
        nlohmann::json{{"plugins", nlohmann::json::array({
            pluginEntry("Base.esm", basePath, "Base"),
            pluginEntry("ModA.esp", modAPath, "ModA"),
            pluginEntry("ModB.esp", modBPath, "ModB"),
            pluginEntry("Patch.esp", patchPath, "Patch")
        })}}).has_value());

    const auto result = backend.createFullMergedPatch(
        nlohmann::json::array({"ModA.esp,ModB.esp", "Patch.esp", true}));
    REQUIRE(result.has_value());
    CHECK(result->get<std::string>().starts_with("Merged patch Patch.esp: 5100 record(s) merged"));
}

TEST_CASE("CreateMergedPatch forwards every contested record without a cap") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto basePath = root / "mods" / "Base" / "Base.esm";
    const auto modAPath = root / "mods" / "ModA" / "ModA.esp";
    const auto modBPath = root / "mods" / "ModB" / "ModB.esp";
    const auto patchPath = root / "mods" / "Patch" / "Patch.esp";
    constexpr std::uint32_t count = 5100;
    const auto manyMiscs = [&](std::uint32_t flags, std::string_view master) {
        fo4::test::ByteWriter out;
        header(out, flags, master);
        const auto group = fo4::test::begin_group(out, "MISC", 0);
        for (std::uint32_t index = 0; index < count; ++index) {
            const auto record = fo4::test::begin_record(out, "MISC", 0, 0x00001000 + index);
            writeEdid(out, "Widget");
            fo4::test::end_record(out, record);
        }
        fo4::test::end_group(out, group);
        return out.bytes;
    };
    writeBytes(basePath, manyMiscs(fo4::RecordFlags::master, {}));
    writeBytes(modAPath, manyMiscs(0, "Base.esm"));
    writeBytes(modBPath, manyMiscs(0, "Base.esm"));
    writeBytes(patchPath, emptyPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke(
        "environment.LoadMo2",
        nlohmann::json{{"plugins", nlohmann::json::array({
            pluginEntry("Base.esm", basePath, "Base"),
            pluginEntry("ModA.esp", modAPath, "ModA"),
            pluginEntry("ModB.esp", modBPath, "ModB"),
            pluginEntry("Patch.esp", patchPath, "Patch")
        })}}).has_value());

    const auto dry = backend.createMergedPatch(
        nlohmann::json::array({"ModA.esp,ModB.esp", "Patch.esp", false}));
    REQUIRE(dry.has_value());
    CHECK(dry->get<std::string>().find("5100 conflicting record(s)") != std::string::npos);
    CHECK(dry->get<std::string>().find("capped") == std::string::npos);

    const auto applied = backend.createMergedPatch(
        nlohmann::json::array({"ModA.esp,ModB.esp", "Patch.esp", true}));
    REQUIRE(applied.has_value());
    CHECK(applied->get<std::string>().starts_with("Merged patch Patch.esp: forwarded 5100 of 5100"));
}

TEST_CASE("CreateFullMergedPatch requires at least two source plugins") {
    FullMergeFixture fixture;
    const auto result = fixture.backend.createFullMergedPatch(
        nlohmann::json::array({"ModA.esp", "Patch.esp", true}));
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().type == "MergedPatchNeedsSources");
}

TEST_CASE("RevertOverrides dry-run reports the winner and its prior version") {
    OverrideFixture fixture;
    const auto result = fixture.backend.revertOverrides(
        nlohmann::json::array({"ModB.esp", "Patch.esp", "", "", false, 50}));
    REQUIRE(result.has_value());
    const auto text = result->get<std::string>();
    CHECK(text.find("DRY RUN -- 1 record(s) where ModB.esp is the winner") != std::string::npos);
    CHECK(text.find("restore ModA.esp's version") != std::string::npos);
}

TEST_CASE("RevertOverrides restores the prior version into the patch") {
    OverrideFixture fixture;
    const auto result = fixture.backend.revertOverrides(
        nlohmann::json::array({"ModB.esp", "Patch.esp", "", "", true, 50}));
    REQUIRE(result.has_value());
    CHECK(result->get<std::string>().starts_with(
        "Reverted 1 record(s) that ModB.esp was overriding, into Patch.esp."));
    CHECK(result->get<std::string>().find("SavePlugin to persist") != std::string::npos);
    CHECK(result->get<std::string>().find("Saved Patch.esp") == std::string::npos);

    const auto beforeSave = fo4::read_plugin_file(fixture.patchPath);
    CHECK(fo4::find_record(
        beforeSave, fo4::FormKey::parse("000800:Base.esm")) == nullptr);

    REQUIRE(fixture.backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto disk = fo4::read_plugin_file(fixture.patchPath);
    const auto* record = fo4::find_record(disk, fo4::FormKey::parse("000800:Base.esm"));
    REQUIRE(record != nullptr);
    CHECK(readEdid(*record) == "WidgetA");
}

TEST_CASE("RevertOverrides preserves an existing patch override instead of replacing it") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto basePath = root / "mods" / "Base" / "Base.esm";
    const auto modAPath = root / "mods" / "ModA" / "ModA.esp";
    const auto modBPath = root / "mods" / "ModB" / "ModB.esp";
    const auto patchPath = root / "mods" / "Patch" / "Patch.esp";
    writeBytes(basePath, miscMaster("WidgetBase"));
    writeBytes(modAPath, miscOverride("WidgetA"));
    writeBytes(modBPath, miscOverride("WidgetB"));
    writeBytes(patchPath, miscOverride("WidgetPatch"));

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke(
        "environment.LoadMo2",
        nlohmann::json{{"plugins", nlohmann::json::array({
            pluginEntry("Base.esm", basePath, "Base"),
            pluginEntry("Patch.esp", patchPath, "Patch"),
            pluginEntry("ModA.esp", modAPath, "ModA"),
            pluginEntry("ModB.esp", modBPath, "ModB")
        })}}).has_value());

    const auto result = backend.revertOverrides(
        nlohmann::json::array({"ModB.esp", "Patch.esp", "", "", true, 50}));
    REQUIRE(result.has_value());
    CHECK(result->get<std::string>().starts_with("Reverted 1 record(s)"));

    const auto disk = fo4::read_plugin_file(patchPath);
    const auto* record = fo4::find_record(disk, fo4::FormKey::parse("000800:Base.esm"));
    REQUIRE(record != nullptr);
    CHECK(readEdid(*record) == "WidgetPatch");  // existing override kept, not clobbered with WidgetA
}

TEST_CASE("RevertOverrides counts an un-copyable revert as skipped, not lost") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto basePath = root / "mods" / "Base" / "Base.esm";
    const auto modAPath = root / "mods" / "ModA" / "ModA.esp";
    const auto modBPath = root / "mods" / "ModB" / "ModB.esp";
    const auto patchPath = root / "mods" / "Patch" / "Patch.esp";
    writeBytes(basePath, nestedRefrPlugin(fo4::RecordFlags::master, {}, "NestedBase"));
    writeBytes(modAPath, nestedRefrPlugin(0, "Base.esm", "NestedA"));
    writeBytes(modBPath, nestedRefrPlugin(0, "Base.esm", "NestedB"));
    writeBytes(patchPath, emptyPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke(
        "environment.LoadMo2",
        nlohmann::json{{"plugins", nlohmann::json::array({
            pluginEntry("Base.esm", basePath, "Base"),
            pluginEntry("ModA.esp", modAPath, "ModA"),
            pluginEntry("ModB.esp", modBPath, "ModB"),
            pluginEntry("Patch.esp", patchPath, "Patch")
        })}}).has_value());

    const auto result = backend.revertOverrides(
        nlohmann::json::array({"ModB.esp", "Patch.esp", "", "", true, 50}));
    REQUIRE(result.has_value());
    const auto text = result->get<std::string>();
    CHECK(text.starts_with("Reverted 0 record(s)"));
    CHECK(text.find("1 skipped") != std::string::npos);
}

TEST_CASE("RevertOverrides reports nothing to do for a non-overriding plugin") {
    OverrideFixture fixture;
    const auto result = fixture.backend.revertOverrides(
        nlohmann::json::array({"Base.esm", "Patch.esp", "", "", false, 50}));
    REQUIRE(result.has_value());
    CHECK(result->get<std::string>().find("carries no override records") != std::string::npos);
}

TEST_CASE("RevertOverrides component filter keeps a record that uses the component") {
    ComponentOverrideFixture fixture;
    const auto result = fixture.backend.revertOverrides(
        nlohmann::json::array({"ModB.esp", "Patch.esp", "", "000F00:Base.esm", false, 50}));
    REQUIRE(result.has_value());
    const auto text = result->get<std::string>();
    CHECK(text.find("DRY RUN -- 1 record(s)") != std::string::npos);
    CHECK(text.find("filtered to ones using 000F00:Base.esm") != std::string::npos);
}

TEST_CASE("RevertOverrides component filter skips a record that lacks the component") {
    ComponentOverrideFixture fixture;
    const auto result = fixture.backend.revertOverrides(
        nlohmann::json::array({"ModB.esp", "Patch.esp", "", "OtherComp", false, 50}));
    REQUIRE(result.has_value());
    CHECK(result->get<std::string>().find("DRY RUN -- 0 record(s)") != std::string::npos);
}

TEST_CASE("RevertOverrides component filter rejects an unresolvable component") {
    ComponentOverrideFixture fixture;
    const auto result = fixture.backend.revertOverrides(
        nlohmann::json::array({"ModB.esp", "Patch.esp", "", "NoSuchThing", false, 50}));
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().type == "ComponentNotResolved");
}

// Constraint, detects a dry run that stages edits or miscounts the lists that would be merged.
TEST_CASE("CreateListMergePatch dry-run counts the lists a later plugin would drop entries from") {
    ListMergeFixture fixture;
    const auto result = fixture.backend.createListMergePatch(
        nlohmann::json::array({"", "Patch.esp", false}));
    REQUIRE(result.has_value());
    const auto text = result->get<std::string>();
    CHECK(text.starts_with("DRY RUN: 1 list(s) would be merged into Patch.esp"));
    CHECK(text.find("LVLI: 1 list(s) merged") != std::string::npos);
}

// Constraint, detects a list merge that only forwards the winner (CreateMergedPatch behaviour) and loses ModA's entry.
TEST_CASE("CreateListMergePatch keeps the entry an earlier plugin added") {
    ListMergeFixture fixture;
    const auto result = fixture.backend.createListMergePatch(
        nlohmann::json::array({"", "Patch.esp", true}));
    REQUIRE(result.has_value());
    CHECK(result->get<std::string>().starts_with("List merge patch Patch.esp: forwarded 1 of 1"));
    CHECK(result->get<std::string>().find("SavePlugin to persist") != std::string::npos);

    REQUIRE(fixture.backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto disk = fo4::read_plugin_file(fixture.patchPath);
    const auto list = fo4::forms::decode_leveled_list(disk, fo4::FormKey::parse("000800:Base.esm"));
    REQUIRE(list.entries.size() == 3);
    CHECK(list.entries[0].level == 1);
    CHECK(list.entries[1].level == 2);
    CHECK(list.entries[1].item == fo4::FormKey::parse("000901:Base.esm"));
    CHECK(list.entries[2].level == 3);
    CHECK(list.entries[2].item == fo4::FormKey::parse("000902:Base.esm"));
}

// Constraint, detects a rerun that reports the same lists again after the patch already holds the merge.
TEST_CASE("CreateListMergePatch reports nothing to merge once the patch holds the merged list") {
    ListMergeFixture fixture;
    REQUIRE(fixture.backend.createListMergePatch(
        nlohmann::json::array({"", "Patch.esp", true})).has_value());
    const auto again = fixture.backend.createListMergePatch(
        nlohmann::json::array({"", "Patch.esp", true}));
    REQUIRE(again.has_value());
    CHECK(again->get<std::string>().find("nothing to merge") != std::string::npos);
}

// Constraint, detects named sources dropping the sources' masters from the environment and losing the winner's entries.
TEST_CASE("CreateListMergePatch with named sources keeps the winner's entries") {
    ListMergeFixture fixture;
    const auto result = fixture.backend.createListMergePatch(
        nlohmann::json::array({"ModA.esp,ModB.esp", "Patch.esp", true}));
    REQUIRE(result.has_value());
    CHECK(result->get<std::string>().starts_with("List merge patch Patch.esp: forwarded 1 of 1"));
    REQUIRE(fixture.backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto disk = fo4::read_plugin_file(fixture.patchPath);
    const auto list = fo4::forms::decode_leveled_list(disk, fo4::FormKey::parse("000800:Base.esm"));
    REQUIRE(list.entries.size() == 3);
    CHECK(list.entries[2].item == fo4::FormKey::parse("000902:Base.esm"));
}

// Constraint, detects a rerun with named sources failing on the patch record the first run wrote.
TEST_CASE("CreateListMergePatch with named sources can be rerun into the same patch") {
    ListMergeFixture fixture;
    const auto args = nlohmann::json::array({"ModA.esp,ModB.esp", "Patch.esp", true});
    REQUIRE(fixture.backend.createListMergePatch(args).has_value());
    const auto again = fixture.backend.createListMergePatch(args);
    REQUIRE(again.has_value());
    const auto text = again->get<std::string>();
    CHECK(text.find("1 already merged in Patch.esp); nothing to merge") != std::string::npos);
    CHECK(text.find("failed") == std::string::npos);
    REQUIRE(fixture.backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto disk = fo4::read_plugin_file(fixture.patchPath);
    const auto list = fo4::forms::decode_leveled_list(disk, fo4::FormKey::parse("000800:Base.esm"));
    REQUIRE(list.entries.size() == 3);
    CHECK(list.entries[2].item == fo4::FormKey::parse("000902:Base.esm"));
}

// Constraint, detects the patch taking part in its own rerun and keeping an entry a source has since removed.
TEST_CASE("CreateListMergePatch rerun drops an entry a source has since removed") {
    ListMergeFixture fixture;
    REQUIRE(fixture.backend.createListMergePatch(
        nlohmann::json::array({"", "Patch.esp", true})).has_value());
    REQUIRE(fixture.backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    writeBytes(fixture.modBPath, leveledListPlugin(false, {{1, 0x900}}));
    fixture.load();

    const auto again = fixture.backend.createListMergePatch(
        nlohmann::json::array({"", "Patch.esp", true}));
    REQUIRE(again.has_value());
    CHECK(again->get<std::string>().starts_with("List merge patch Patch.esp: forwarded 1 of 1"));
    REQUIRE(fixture.backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto disk = fo4::read_plugin_file(fixture.patchPath);
    const auto list = fo4::forms::decode_leveled_list(disk, fo4::FormKey::parse("000800:Base.esm"));
    REQUIRE(list.entries.size() == 2);
    CHECK(list.entries[0].item == fo4::FormKey::parse("000900:Base.esm"));
    CHECK(list.entries[1].item == fo4::FormKey::parse("000901:Base.esm"));
}

// Detects: a list the merge had to skip vanishing from the report instead of being named.
TEST_CASE("CreateListMergePatch names the lists it could not merge") {
    ListMergeFixture fixture;
    writeBytes(fixture.modBPath, leveledListPlugin(false, {{1, 0x900}, {3, 0x902, 1, 0x903, 0x904}}));
    fixture.load();
    const auto result = fixture.backend.createListMergePatch(
        nlohmann::json::array({"", "Patch.esp", false}));
    REQUIRE(result.has_value());
    const auto text = result->get<std::string>();
    CHECK(text.find("1 list(s) could not be merged and keep their winner: 000800:Base.esm") !=
          std::string::npos);
}

// Constraint, detects named sources being accepted with fewer than two plugins.
TEST_CASE("CreateListMergePatch requires at least two source plugins when sources are named") {
    ListMergeFixture fixture;
    const auto result = fixture.backend.createListMergePatch(
        nlohmann::json::array({"ModA.esp", "Patch.esp", true}));
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().type == "ListMergeNeedsSources");
}

// Constraint, detects an empty patch name reaching the target lookup.
TEST_CASE("CreateListMergePatch needs a patch plugin name") {
    ListMergeFixture fixture;
    const auto result = fixture.backend.createListMergePatch(
        nlohmann::json::array({"", "  ", true}));
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().type == "PatchPluginMissing");
}

namespace {

std::uint16_t savedCountOfFirstEntry(ListMergeFixture& fixture) {
    REQUIRE(fixture.backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto disk = fo4::read_plugin_file(fixture.patchPath);
    const auto list = fo4::forms::decode_leveled_list(disk, fo4::FormKey::parse("000800:Base.esm"));
    for (const auto& entry : list.entries) {
        if (entry.item == fo4::FormKey::parse("000900:Base.esm")) return entry.count;
    }
    FAIL("entry 000900 missing from the merged list");
    return 0;
}

}  // namespace

// Constraint, detects the order argument being ignored so the last plugin in load order always wins the conflicting entry.
TEST_CASE("CreateListMergePatch lets the chosen order decide which plugin overwrites which") {
    {
        ListMergeFixture fixture(true);
        REQUIRE(fixture.backend.createListMergePatch(
            nlohmann::json::array({"", "Patch.esp", true, "ModA.esp,ModB.esp"})).has_value());
        CHECK(savedCountOfFirstEntry(fixture) == 7);
    }
    {
        ListMergeFixture fixture(true);
        REQUIRE(fixture.backend.createListMergePatch(
            nlohmann::json::array({"", "Patch.esp", true, "ModB.esp,ModA.esp"})).has_value());
        CHECK(savedCountOfFirstEntry(fixture) == 5);
    }
}

// Constraint, detects the JSON-array form of order being read as one plugin name.
TEST_CASE("CreateListMergePatch accepts the order as a JSON array and says which order the dry run used") {
    ListMergeFixture fixture(true);
    const auto result = fixture.backend.createListMergePatch(
        nlohmann::json::array({"", "Patch.esp", false, nlohmann::json::array({"ModB.esp", "ModA.esp"})}));
    REQUIRE(result.has_value());
    CHECK(result->get<std::string>().find("Merge order: first loses, last wins: ModB.esp ModA.esp") !=
          std::string::npos);

    const auto text = fixture.backend.createListMergePatch(
        nlohmann::json::array({"", "Patch.esp", false, "[\"ModB.esp\",\"ModA.esp\"]"}));
    REQUIRE(text.has_value());
    CHECK(text->get<std::string>().find("ModB.esp ModA.esp") != std::string::npos);
}

// Constraint, detects the default staying anything other than load order when order is empty.
TEST_CASE("CreateListMergePatch without an order reports load order") {
    ListMergeFixture fixture(true);
    const auto result = fixture.backend.createListMergePatch(
        nlohmann::json::array({"", "Patch.esp", false, ""}));
    REQUIRE(result.has_value());
    CHECK(result->get<std::string>().find("Merge order: load order.") != std::string::npos);
}

// Constraint, detects a plugin placed before its own master being accepted, which loses the version it overrides.
TEST_CASE("CreateListMergePatch refuses a plugin placed before its master") {
    ListMergeFixture fixture(true);
    const auto result = fixture.backend.createListMergePatch(
        nlohmann::json::array({"", "Patch.esp", true, "ModA.esp,Base.esm"}));
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().type == "ListMergeOrderBeforeMaster");
}

// Constraint, detects an order naming a plugin that is not loaded being skipped silently.
TEST_CASE("CreateListMergePatch refuses an order naming a plugin that is not loaded") {
    ListMergeFixture fixture(true);
    const auto result = fixture.backend.createListMergePatch(
        nlohmann::json::array({"", "Patch.esp", true, "ModA.esp,Ghost.esp"}));
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().type == "ListMergeOrderUnknownPlugin");
}
