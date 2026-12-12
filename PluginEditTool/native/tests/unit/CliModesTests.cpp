#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <nlohmann/json.hpp>

#include <fo4/nif/nif_import.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/previs/cdx.hpp>
#include <fo4/previs/psg.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "../helpers/TempRoot.hpp"
#include "../../apps/fo4ide/CliModes.hpp"
#include "plugin_bytes.hpp"
#include "../../apps/fo4ide/CkCli.hpp"
#include "env_node_fixture.hpp"

namespace cli_modes_tests {

namespace {

using fo4ide::app::CliArgs;

struct Cleanup {
    std::filesystem::path root;
    Cleanup() : root(std::filesystem::temp_directory_path() / ("fo4ide_cli_modes_" + fo4ide_test::uniqueTempName())) {
        std::filesystem::create_directories(root / "Data");
        std::filesystem::create_directories(root / "mods");
    }
    ~Cleanup() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

void writeBytes(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    REQUIRE(stream.good());
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(stream.good());
}

void writeText(const std::filesystem::path& path, const std::string& text) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream << text;
    REQUIRE(stream.good());
}

std::string readAll(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

void writeHeader(fo4::test::ByteWriter& out, std::uint32_t nextFormId,
                 std::initializer_list<std::string_view> masters = {}) {
    const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0, 131);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(0);
    hedr.u32(nextFormId);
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

std::vector<std::byte> staticPlugin(std::uint32_t nextFormId, std::initializer_list<std::string_view> masters) {
    fo4::test::ByteWriter out;
    writeHeader(out, nextFormId, masters);
    const auto group = fo4::test::begin_group(out, "STAT", 0);
    const auto record = fo4::test::begin_record(out, "STAT", 0, 0x00000800u, 131);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"SharedStatic\0", 13});
    fo4::test::write_subrecord(out, "MODL", std::string_view{"Meshes\\Shared.nif\0", 18});
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
    return out.bytes;
}

std::vector<std::byte> baseBytes() { return staticPlugin(0x801, {}); }
std::vector<std::byte> itmBytes() { return staticPlugin(0x800, {"Base.esm"}); }

CliArgs cleanArgs(const Cleanup& temp, const std::filesystem::path& target) {
    CliArgs args;
    args.hasQuickAutoClean = true;
    args.quickAutoClean = target.string();
    args.env.data = (temp.root / "Data").string();
    args.env.plugins = (temp.root / "plugins.txt").string();
    return args;
}

struct Run {
    int exitCode{-1};
    std::string out;
    std::string err;
};

Run runClean(const CliArgs& args) {
    std::ostringstream out;
    std::ostringstream err;
    Run run;
    run.exitCode = fo4ide::app::runQuickAutoClean(args, fo4ide::settings::Settings{}, {}, out, err);
    run.out = out.str();
    run.err = err.str();
    return run;
}

bool hasMasterRecord(const std::filesystem::path& plugin) {
    return fo4::find_record(fo4::read_plugin_file(plugin), fo4::FormKey::parse("000800:Base.esm")) != nullptr;
}

bool parse(std::vector<std::string> words, CliArgs& args) {
    std::vector<char*> argv;
    argv.push_back(const_cast<char*>("FO4RecordEditor"));
    for (auto& word : words) argv.push_back(word.data());
    return fo4ide::app::parseCliArgs(static_cast<int>(argv.size()), argv.data(), args);
}

}

TEST_CASE("CLI arguments carry the data folder, the plugin list and the clean target", "[cli-modes]") {
    CliArgs args;
    REQUIRE(parse({"--data", "D:/Data", "--plugins", "p.txt", "--quick-auto-clean", "My.esp", "--dry-run",
                   "--allow-direct-saves"}, args));
    CHECK(args.env.data == "D:/Data");
    CHECK(args.env.plugins == "p.txt");
    CHECK(args.env.allowDirectSaves);
    CHECK(args.hasQuickAutoClean);
    CHECK(args.quickAutoClean == "My.esp");
    CHECK(args.dryRun);
    CHECK(args.env.requested());
}

TEST_CASE("CLI arguments reject a flag with no value", "[cli-modes]") {
    CliArgs missing;
    CHECK_FALSE(parse({"--data"}, missing));
    CHECK(missing.error == "--data needs a value");
    CliArgs swallowed;
    CHECK_FALSE(parse({"--quick-auto-clean", "--dry-run"}, swallowed));
    CliArgs empty;
    CHECK_FALSE(parse({"--plugins", ""}, empty));
}

TEST_CASE("The CLI mode dispatcher leaves other modes alone and rejects conflicts", "[cli-modes]") {
    const auto run = [](std::vector<std::string> words) {
        std::vector<char*> argv;
        argv.push_back(const_cast<char*>("FO4RecordEditor"));
        for (auto& word : words) argv.push_back(word.data());
        int exitCode = -1;
        const bool handled = fo4ide::app::runCliModeIfRequested(
            static_cast<int>(argv.size()), argv.data(), fo4ide::settings::Settings{}, exitCode);
        return std::pair{handled, exitCode};
    };
    CHECK(run({"--doctor", "--data", "D:/Data"}) == std::pair{false, -1});
    CHECK(run({"--check", "x.esp", "--help"}) == std::pair{false, -1});
    CHECK(run({"--help"}) == std::pair{true, 0});
    CHECK(run({"--data"}) == std::pair{true, 2});
    CHECK(run({"--check", "x.esp", "--quick-auto-clean", "y.esp"}) == std::pair{true, 2});
}

TEST_CASE("Quick auto clean removes ITM records, saves and keeps a .bak", "[cli-modes]") {
    Cleanup temp;
    writeBytes(temp.root / "Data" / "Base.esm", baseBytes());
    writeText(temp.root / "plugins.txt", "*Base.esm\n");
    const auto patch = temp.root / "mods" / "Patch.esp";
    writeBytes(patch, itmBytes());
    const auto original = readAll(patch);

    const auto run = runClean(cleanArgs(temp, patch));
    INFO("out: " << run.out << " err: " << run.err);
    CHECK(run.exitCode == 0);
    CHECK(run.out.find("Pass 1 ITM: Removed 1 identical-to-master record") != std::string::npos);
    CHECK(run.out.find("Pass 2") != std::string::npos);
    CHECK(run.out.find("Saved Patch.esp") != std::string::npos);
    CHECK_FALSE(hasMasterRecord(patch));
    REQUIRE(std::filesystem::exists(temp.root / "mods" / "Patch.esp.bak"));
    CHECK(readAll(temp.root / "mods" / "Patch.esp.bak") == original);
}

TEST_CASE("Quick auto clean with --dry-run previews and writes nothing", "[cli-modes]") {
    Cleanup temp;
    writeBytes(temp.root / "Data" / "Base.esm", baseBytes());
    writeText(temp.root / "plugins.txt", "*Base.esm\n");
    const auto patch = temp.root / "mods" / "Patch.esp";
    writeBytes(patch, itmBytes());
    const auto original = readAll(patch);

    auto args = cleanArgs(temp, patch);
    args.dryRun = true;
    const auto run = runClean(args);
    INFO("out: " << run.out << " err: " << run.err);
    CHECK(run.exitCode == 0);
    CHECK(run.out.starts_with("ITM: DRY RUN: 1 identical-to-master record"));
    CHECK(readAll(patch) == original);
    CHECK_FALSE(std::filesystem::exists(temp.root / "mods" / "Patch.esp.bak"));
}

TEST_CASE("Quick auto clean does not write or back up a plugin that needs no cleaning", "[cli-modes]") {
    Cleanup temp;
    writeText(temp.root / "plugins.txt", "");
    const auto clean = temp.root / "mods" / "Clean.esp";
    writeBytes(clean, baseBytes());
    const auto original = readAll(clean);

    const auto run = runClean(cleanArgs(temp, clean));
    INFO("out: " << run.out << " err: " << run.err);
    CHECK(run.exitCode == 0);
    CHECK(run.out.find("nothing to clean") != std::string::npos);
    CHECK(readAll(clean) == original);
    CHECK_FALSE(std::filesystem::exists(temp.root / "mods" / "Clean.esp.bak"));
}

TEST_CASE("Quick auto clean exits 2 and leaves the file alone when a master is missing", "[cli-modes]") {
    Cleanup temp;
    writeText(temp.root / "plugins.txt", "");
    const auto patch = temp.root / "mods" / "Patch.esp";
    writeBytes(patch, itmBytes());
    const auto original = readAll(patch);

    const auto run = runClean(cleanArgs(temp, patch));
    INFO("out: " << run.out << " err: " << run.err);
    CHECK(run.exitCode == 2);
    CHECK(run.err.find("LoadOrderInvalid") != std::string::npos);
    CHECK(readAll(patch) == original);
}

TEST_CASE("Quick auto clean exits 2 for a missing plugin, data folder or plugin list", "[cli-modes]") {
    Cleanup temp;
    writeText(temp.root / "plugins.txt", "");
    auto missingPlugin = cleanArgs(temp, temp.root / "mods" / "Absent.esp");
    const auto plugin = runClean(missingPlugin);
    CHECK(plugin.exitCode == 2);
    CHECK(plugin.err.find("PluginsNotFound") != std::string::npos);

    const auto present = temp.root / "mods" / "Clean.esp";
    writeBytes(present, baseBytes());
    auto missingData = cleanArgs(temp, present);
    missingData.env.data = (temp.root / "NoData").string();
    const auto data = runClean(missingData);
    CHECK(data.exitCode == 2);
    CHECK(data.err.find("DataNotFound") != std::string::npos);

    auto missingList = cleanArgs(temp, present);
    missingList.env.plugins = (temp.root / "none.txt").string();
    const auto list = runClean(missingList);
    CHECK(list.exitCode == 2);
    CHECK(list.err.find("PluginsFileNotFound") != std::string::npos);
}

TEST_CASE("Quick auto clean refuses a plugin inside the data folder unless direct saves are allowed", "[cli-modes]") {
    Cleanup temp;
    writeBytes(temp.root / "Data" / "Base.esm", baseBytes());
    writeText(temp.root / "plugins.txt", "*Base.esm\n*Patch.esp\n");
    const auto patch = temp.root / "Data" / "Patch.esp";
    writeBytes(patch, itmBytes());
    const auto original = readAll(patch);

    auto args = cleanArgs(temp, "Patch.esp");
    const auto refused = runClean(args);
    INFO("out: " << refused.out << " err: " << refused.err);
    CHECK(refused.exitCode == 2);
    CHECK(refused.err.find("PluginReadOnly") != std::string::npos);
    CHECK(refused.err.find("--allow-direct-saves") != std::string::npos);
    CHECK(readAll(patch) == original);

    args.env.allowDirectSaves = true;
    const auto allowed = runClean(args);
    INFO("out: " << allowed.out << " err: " << allowed.err);
    CHECK(allowed.exitCode == 0);
    CHECK_FALSE(hasMasterRecord(patch));
    CHECK(readAll(temp.root / "Data" / "Patch.esp.bak") == original);
}

}  // namespace cli_modes_tests

namespace ck_cli_tests {

namespace {

using fo4ide::app::CkArgs;
using fo4ide::app::CkMode;
namespace en = fo4::test::envnode;

bool parseCk(std::vector<std::string> words, CkArgs& args) {
    std::vector<char*> argv;
    argv.push_back(const_cast<char*>("FO4RecordEditor"));
    for (auto& word : words) argv.push_back(word.data());
    return fo4ide::app::parseCkArgs(static_cast<int>(argv.size()), argv.data(), args);
}

void writeText(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream << text;
    REQUIRE(stream.good());
}

std::vector<std::byte> readBytes(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    REQUIRE(stream.good());
    stream.seekg(0, std::ios::end);
    const auto size = stream.tellg();
    stream.seekg(0, std::ios::beg);
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    stream.read(reinterpret_cast<char*>(bytes.data()), size);
    return bytes;
}

std::vector<std::byte> writePsg(std::uint32_t vertices) {
    constexpr std::size_t stride = 24;
    const std::uint32_t indices = 6;
    const std::uint32_t fields[5] = {0u, 0x05430206u, 0x0003B000u, vertices, indices};
    fo4::previs::PsgFile psg;
    std::memcpy(psg.rows.emplace_back().bytes.data(), fields, sizeof fields);
    psg.stream.resize(vertices * stride + indices * 2u);
    for (std::size_t i = 0; i < psg.stream.size(); ++i) psg.stream[i] = static_cast<std::byte>((i * 7u + (i >> 9u)) & 0xFFu);
    return fo4::previs::write_psg(psg);
}

en::Sub interiorData() { return {.signature = "DATA", .data = {std::byte{1}}}; }

struct CdxFixture {
    fo4ide_test::TempRoot root{"fo4ide_ck_cli_cdx"};
    std::filesystem::path dataDir = root.path() / "data";
    std::filesystem::path pluginDir = root.path() / "plugins";
    fo4ide::plugin::RadiclePluginBackend backend;

    CdxFixture() {
        const auto basePath = pluginDir / "Base.esm";
        const auto patchPath = pluginDir / "Patch.esp";
        en::capi_lod::write_bytes(basePath, en::make_plugin({}, {en::top("CELL", {en::rec("CELL", 0x801u, {interiorData()})})}));
        en::capi_lod::write_bytes(patchPath, en::make_plugin({"Base.esm"},
                                                   {en::top("CELL", {en::rec("CELL", 0x801u,
                                                                              {interiorData(),
                                                                               {.signature = "XCRI",
                                                                                .data = en::bytes_of({0u, 0u})}})})}));
        const auto entry = [](std::string name, const std::filesystem::path& path) {
            return nlohmann::json{{"name", std::move(name)}, {"path", path.string()}, {"source", "test"}, {"resolved", true}};
        };
        const auto loaded = backend.invoke(
            "environment.LoadMo2",
            nlohmann::json{{"plugins", nlohmann::json::array({entry("Base.esm", basePath), entry("Patch.esp", patchPath)})}});
        REQUIRE(loaded.has_value());
        backend.setDataDirectory(dataDir);
    }

    void writeBaseCdx() const {
        fo4::previs::CdxFile file;
        file.rows.push_back({0x80u, 0x00000801u, 7u, 9u});
        const auto bytes = fo4::previs::write_cdx(file);
        en::capi_lod::write_bytes(dataDir / "Base.cdx", bytes);
    }

    CkArgs args(bool dryRun = false) const {
        CkArgs ck;
        ck.mode = CkMode::BuildCdx;
        ck.subject = "Patch.esp";
        ck.dryRun = dryRun;
        return ck;
    }
};

std::vector<std::byte> emptyPatchBytes() {
    fo4::test::ByteWriter out;
    const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(0);
    hedr.u32(0x801);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);
    const auto group = fo4::test::begin_group(out, "CELL", 0);
    fo4::test::end_group(out, group);
    return out.bytes;
}

en::Node rockStat() {
    return en::top("STAT", {en::rec("STAT", 0x810u, {{.signature = "MODL", .data = en::zstring("Meshes/Rock.nif")}})});
}

en::Node rockReference() {
    return en::rec("REFR", 0x820u,
                   {{.signature = "NAME", .data = en::bytes_of({0x810u})},
                    {.signature = "DATA", .data = en::floats({0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f})}});
}

std::vector<std::byte> interiorRockSource() {
    const auto cellChildren = static_cast<std::int32_t>(fo4::GroupType::cell_children);
    const auto cellTemporary = static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children);
    return en::make_plugin(
        {}, {rockStat(), en::top("CELL", {en::rec("CELL", 0x801u, {interiorData()}),
                                          en::grp(0x801u, cellChildren, {en::grp(0x801u, cellTemporary, {rockReference()})})})});
}

std::vector<std::byte> wildernessRockSource(std::uint32_t emptyCells) {
    const auto worldChildren = static_cast<std::int32_t>(fo4::GroupType::world_children);
    const auto block = static_cast<std::int32_t>(fo4::GroupType::exterior_cell_block);
    const auto subblock = static_cast<std::int32_t>(fo4::GroupType::exterior_cell_subblock);
    const auto cellChildren = static_cast<std::int32_t>(fo4::GroupType::cell_children);
    const auto cellTemporary = static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children);
    std::vector<en::Node> cells;
    cells.push_back(en::rec("CELL", 0x801u,
                            {{.signature = "DATA", .data = {std::byte{0}}},
                             {.signature = "XCLC", .data = en::bytes_of({0u, 0u, 0u})}}));
    cells.push_back(en::grp(0x801u, cellChildren, {en::grp(0x801u, cellTemporary, {rockReference()})}));
    for (std::uint32_t i = 0; i < emptyCells; ++i) {
        cells.push_back(en::rec("CELL", 0x1000u + i,
                                {{.signature = "DATA", .data = {std::byte{0}}},
                                 {.signature = "XCLC", .data = en::bytes_of({i + 1u, 0u, 0u})}}));
    }
    return en::make_plugin(
        {}, {rockStat(), en::top("WRLD", {en::rec("WRLD", 0x800u, {{.signature = "EDID", .data = en::zstring("Wilderness")}}),
                                          en::grp(0x800u, worldChildren,
                                                  {en::grp(0u, block, {en::grp(0u, subblock, std::move(cells))})})})});
}

struct PrevisFixture {
    fo4ide_test::TempRoot root{"fo4ide_ck_cli_previs"};
    std::filesystem::path dataDir = root.path() / "data";
    std::filesystem::path pluginDir = root.path() / "plugins";
    std::filesystem::path patchPath = pluginDir / "Patch.esp";
    fo4ide::plugin::RadiclePluginBackend backend;

    explicit PrevisFixture(const std::vector<std::byte>& source) {
        en::capi_lod::write_bytes(pluginDir / "Source.esp", source);
        en::capi_lod::write_bytes(patchPath, emptyPatchBytes());
        fo4::previs::CdxFile winnerCdx;
        winnerCdx.rows.push_back({0x80u, 0x00000801u, 3u, 4u});
        en::capi_lod::write_bytes(dataDir / "Source.cdx", fo4::previs::write_cdx(winnerCdx));

        constexpr std::string_view obj = "o tri\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
        const fo4::nif::ImportOptions options{.material = "PIPEMETAL:Materials\\metal\\PipeMetal.bgsm",
                                              .tex_diffuse = {},
                                              .tex_normal = {},
                                              .box_collision = false,
                                              .hull_collision = false,
                                              .mesh_collision = false,
                                              .body_mass = 0.0f,
                                              .from_blender = false,
                                              .skeleton = {}};
        en::capi_lod::write_bytes(dataDir / "Meshes" / "Rock.nif", fo4::nif::import_obj(obj, options));

        const std::filesystem::path shell{FO4IDE_PREVIS_FIXTURES_DIR "/00000FEC_0A82376A_OC.NIF"};
        REQUIRE(std::filesystem::exists(shell));
        const auto shellDir = dataDir / "Meshes" / "PreCombined" / "Source.esp";
        std::filesystem::create_directories(shellDir);
        std::filesystem::copy_file(shell, shellDir / "00000801_00000001_OC.NIF");

        const auto entry = [](std::string name, const std::filesystem::path& path) {
            return nlohmann::json{{"name", std::move(name)}, {"path", path.string()}, {"source", "test"}, {"resolved", true}};
        };
        const auto loaded = backend.invoke(
            "environment.LoadMo2",
            nlohmann::json{{"plugins", nlohmann::json::array({entry("Source.esp", pluginDir / "Source.esp"),
                                                              entry("Patch.esp", patchPath)})}});
        REQUIRE(loaded.has_value());
        backend.setDataDirectory(dataDir);
    }

    CkArgs args(bool dryRun) const {
        CkArgs ck;
        ck.mode = CkMode::Previs;
        ck.subject = "Patch.esp";
        ck.cells = {"000801:Source.esp"};
        ck.dryRun = dryRun;
        return ck;
    }
};

}

TEST_CASE("CK CLI arguments carry the mode, cells, worldspace and switches", "[ck-cli]") {
    CkArgs args;
    REQUIRE(parseCk({"--generate-precombined", "Patch.esp", "--cell", "000801:Base.esm", "--cell", "000802:Base.esm",
                     "--worldspace", "Commonwealth", "--source", "Mod.esp", "--dry-run", "--json"}, args));
    CHECK(args.mode == CkMode::Previs);
    CHECK(args.subject == "Patch.esp");
    CHECK(args.cells == std::vector<std::string>{"000801:Base.esm", "000802:Base.esm"});
    CHECK(args.worldspace == "Commonwealth");
    CHECK(args.source == "Mod.esp");
    CHECK(args.dryRun);
    CHECK(args.json);

    CkArgs both;
    REQUIRE(parseCk({"--generate-previs", "P.esp", "--generate-precombined", "P.esp"}, both));
    CHECK(both.mode == CkMode::Previs);

    CkArgs papyrus;
    REQUIRE(parseCk({"--compile-papyrus", "S.psc", "--imports", "A;B", "--output", "out", "--flags", "f.flg",
                     "--release", "--no-debug-info"}, papyrus));
    CHECK(papyrus.mode == CkMode::CompilePapyrus);
    CHECK(papyrus.imports == "A;B");
    CHECK(papyrus.output == "out");
    CHECK(papyrus.flags == "f.flg");
    CHECK(papyrus.release);
    CHECK(papyrus.noDebugInfo);

    CkArgs psg;
    REQUIRE(parseCk({"--compress-psg", "Patch.esp", "--output", "out", "--dry-run"}, psg));
    CHECK(psg.mode == CkMode::CompressPsg);
    CHECK(psg.subject == "Patch.esp");
    CHECK(psg.output == "out");
    CHECK(psg.dryRun);

    CkArgs noPsg;
    CHECK_FALSE(parseCk({"--compress-psg"}, noPsg));
    CHECK(noPsg.error == "--compress-psg needs a value");

    CkArgs facegen;
    REQUIRE(parseCk({"--export-facegen", "Npcs.esp", "--npc", "000801:Npcs.esp", "--npc", "000802:Npcs.esp",
                     "--output", "FaceOut", "--dry-run"}, facegen));
    CHECK(facegen.mode == CkMode::ExportFacegen);
    CHECK(facegen.subject == "Npcs.esp");
    CHECK(facegen.npcs == std::vector<std::string>{"000801:Npcs.esp", "000802:Npcs.esp"});
    CHECK(facegen.output == "FaceOut");
    CHECK(facegen.dryRun);

    CkArgs noNpc;
    CHECK_FALSE(parseCk({"--export-facegen", "Npcs.esp", "--npc"}, noNpc));
    CHECK(noNpc.error == "--npc needs a FormKey");
}

TEST_CASE("CK CLI arguments reject two modes and a flag with no value", "[ck-cli]") {
    CkArgs two;
    CHECK_FALSE(parseCk({"--generate-previs", "P.esp", "--build-cdx", "P.esp"}, two));
    CHECK_FALSE(two.error.empty());
    CkArgs noSubject;
    CHECK_FALSE(parseCk({"--build-cdx", "--json"}, noSubject));
    CHECK(noSubject.error == "--build-cdx needs a value");
    CkArgs noCell;
    CHECK_FALSE(parseCk({"--cell"}, noCell));
    CHECK(noCell.error == "--cell needs a FormKey");
    CkArgs noWorld;
    CHECK_FALSE(parseCk({"--worldspace"}, noWorld));
}

TEST_CASE("CK CLI arguments carry the record filter and the list-records mode", "[ck-cli]") {
    CkArgs list;
    REQUIRE(parseCk({"--list-records", "--filter", "signature=NPC_;plugin=A.esp", "--json"}, list));
    CHECK(list.mode == CkMode::ListRecords);
    CHECK(list.filter == "signature=NPC_;plugin=A.esp");
    CHECK(list.subject.empty());
    CHECK(list.json);

    CkArgs window;
    REQUIRE(parseCk({"--filter", "preset=conflicts"}, window));
    CHECK(window.mode == CkMode::None);
    CHECK(window.filter == "preset=conflicts");

    CkArgs quick;
    REQUIRE(parseCk({"--filter", "sig=NPC_", "--quickshowconflicts", "--qsc", "--filter", "plugin=A.esp"}, quick));
    CHECK(quick.filter == "sig=NPC_;preset=conflicts;preset=conflicts;plugin=A.esp");
    fo4ide::app::RecordFilterSpec quickSpec;
    REQUIRE(fo4ide::app::parseRecordFilterSpec(quick.filter, quickSpec).empty());
    CHECK(quickSpec.roles == "identical_to_master_wins,wins,loses");

    CkArgs missing;
    CHECK_FALSE(parseCk({"--filter"}, missing));
    CHECK(missing.error == "--filter needs a value");
    CkArgs swallowed;
    CHECK_FALSE(parseCk({"--filter", "--json"}, swallowed));
}

TEST_CASE("The record filter spec parses every criterion and rejects bad input", "[ck-cli]") {
    using fo4ide::app::RecordFilterSpec;
    using fo4ide::app::parseRecordFilterSpec;
    RecordFilterSpec spec;
    REQUIRE(parseRecordFilterSpec("signature=npc_, weap; text= Raider ;plugin=A.esp;category=Conflict,critical;"
                                  "role=wins;deleted;itm=false", spec).empty());
    CHECK(spec.signatures == "NPC_,WEAP");
    CHECK(spec.text == "Raider");
    CHECK(spec.plugin == "A.esp");
    CHECK(spec.categories == "conflict,critical");
    CHECK(spec.roles == "wins");
    CHECK(spec.deleted);
    CHECK_FALSE(spec.itm);

    REQUIRE(parseRecordFilterSpec("signature=NPC_; ;", spec).empty());
    CHECK(spec.signatures == "NPC_");
    REQUIRE(parseRecordFilterSpec("preset=conflicts", spec).empty());
    CHECK(spec.roles == "identical_to_master_wins,wins,loses");
    REQUIRE(parseRecordFilterSpec("preset=cleaning", spec).empty());
    CHECK(spec.deleted);
    CHECK(spec.itm);
    REQUIRE(parseRecordFilterSpec("sig=CELL;sig=REFR;role=loses;role=wins", spec).empty());
    CHECK(spec.signatures == "CELL,REFR");
    CHECK(spec.roles == "loses,wins");
    REQUIRE(parseRecordFilterSpec("base=stat,door;flag=Persistent,injected;flag=visible_when_distant", spec).empty());
    CHECK(spec.baseSignatures == "STAT,DOOR");
    CHECK(spec.signatures.empty());
    CHECK(spec.flags == "persistent,injected,visible_when_distant");

    for (const char* bad : {"", " ; ", "signature=NPC", "color=red", "category=nope", "role=winner", "preset=all",
                            "deleted=maybe", "NPC_", "flag=glowing",
                            "base=STA"}) {
        INFO("spec: " << bad);
        CHECK(parseRecordFilterSpec(bad, spec).find("InvalidFilter") == 0);
    }
}

TEST_CASE("The filter is percent-encoded for the page address", "[ck-cli]") {
    CHECK(fo4ide::app::percentEncode("signature=NPC_,WEAP;text=a b") == "signature%3DNPC_%2CWEAP%3Btext%3Da%20b");
    CHECK(fo4ide::app::percentEncode("A-b_c.d~") == "A-b_c.d~");
}

TEST_CASE("The CK CLI dispatcher handles its switches and refuses a bare FaceGen or PSG with exit 2", "[ck-cli]") {
    const auto run = [](std::vector<std::string> words) {
        std::vector<char*> argv;
        argv.push_back(const_cast<char*>("FO4RecordEditor"));
        for (auto& word : words) argv.push_back(word.data());
        int exitCode = -1;
        const bool handled = fo4ide::app::runCliModeIfRequested(
            static_cast<int>(argv.size()), argv.data(), fo4ide::settings::Settings{}, exitCode);
        return std::pair{handled, exitCode};
    };
    CHECK(run({"--compress-psg", "--json"}) == std::pair{true, 2});
    CHECK(run({"--export-facegen"}) == std::pair{true, 2});
    CHECK(run({"--list-records"}) == std::pair{true, 2});
    CHECK(run({"--list-records", "--filter", "color=red"}) == std::pair{true, 2});
    CHECK(run({"--filter", "signature=NPC_"}) == std::pair{false, -1});
    CHECK(run({"--generate-previs"}) == std::pair{true, 2});
    CHECK(run({"--generate-previs", "P.esp", "--build-cdx", "P.esp"}) == std::pair{true, 2});
    CHECK(run({"--quick-auto-clean", "P.esp", "--build-cdx", "P.esp"}) == std::pair{true, 2});
    CHECK(run({"--check", "P.esp", "--build-cdx", "P.esp"}) == std::pair{true, 2});

    CkArgs psg;
    psg.mode = CkMode::CompressPsg;
    const auto noSubject = fo4ide::app::runCkMode(psg, fo4ide::app::CliArgs{}, fo4ide::settings::Settings{}, {});
    CHECK(noSubject.exitCode == 2);
    CHECK(noSubject.error.find("--compress-psg needs") != std::string::npos);

    CkArgs facegen;
    facegen.mode = CkMode::ExportFacegen;
    const auto refused = fo4ide::app::runCkMode(facegen, fo4ide::app::CliArgs{}, fo4ide::settings::Settings{}, {});
    CHECK(refused.exitCode == 2);
    CHECK(refused.error == "--export-facegen needs a plugin");
}

TEST_CASE("The CK CLI prints one JSON document on stdout when --json is given, errors included", "[ck-cli]") {
    CkArgs args;
    args.json = true;
    fo4ide::app::CkOutcome outcome;
    outcome.exitCode = 2;
    outcome.error = "NoCells: nothing to do";
    outcome.text = "ignored in json mode\n";
    std::ostringstream out;
    std::ostringstream err;
    fo4ide::app::printCkOutcome(args, outcome, out, err);
    CHECK(err.str().empty());
    const auto document = nlohmann::json::parse(out.str());
    CHECK(document["ok"] == false);
    CHECK(document["exit"] == 2);
    CHECK(document["error"] == "NoCells: nothing to do");

    args.json = false;
    std::ostringstream plainOut;
    std::ostringstream plainErr;
    fo4ide::app::printCkOutcome(args, outcome, plainOut, plainErr);
    CHECK(plainOut.str() == "ignored in json mode\n");
    CHECK(plainErr.str() == "NoCells: nothing to do\n");
}

TEST_CASE("Generate previs needs a cell or worldspace and exits 2 for an unknown worldspace", "[ck-cli]") {
    CdxFixture fixture;
    CkArgs args;
    args.mode = CkMode::Previs;
    args.subject = "Patch.esp";
    const auto none = fo4ide::app::runPrevisGenerate(fixture.backend, args);
    CHECK(none.exitCode == 2);
    CHECK(none.error.find("NoCells") != std::string::npos);

    args.worldspace = "NoSuchWorld";
    const auto unknown = fo4ide::app::runPrevisGenerate(fixture.backend, args);
    CHECK(unknown.exitCode == 2);
    CHECK_FALSE(unknown.error.empty());
}

TEST_CASE("Generate previs reports a cell outside the load order as failed with exit 1 and saves nothing", "[ck-cli]") {
    CdxFixture fixture;
    CkArgs args;
    args.mode = CkMode::Previs;
    args.subject = "Patch.esp";
    args.cells = {"000999:Base.esm"};
    const auto outcome = fo4ide::app::runPrevisGenerate(fixture.backend, args);
    CHECK(outcome.exitCode == 1);
    CHECK(outcome.data["generated"] == 0);
    CHECK(outcome.data["failed"] == 1);
    CHECK(outcome.data["saved"] == false);
    CHECK(outcome.data["cells"][0]["ok"] == false);
    CHECK_FALSE(std::filesystem::exists(fixture.pluginDir / "Patch.cdx"));
}

TEST_CASE("Generate previs bakes the cell, saves the patch beside a .bak and exits 0", "[ck-cli]") {
    PrevisFixture fixture(interiorRockSource());
    const auto before = readBytes(fixture.patchPath);
    const auto outcome = fo4ide::app::runPrevisGenerate(fixture.backend, fixture.args(false));
    INFO("error: " << outcome.error << " text: " << outcome.text);
    CHECK(outcome.exitCode == 0);
    CHECK(outcome.data["generated"] == 1);
    CHECK(outcome.data["failed"] == 0);
    CHECK(outcome.data["saved"] == true);
    CHECK(outcome.data["cells"][0]["ok"] == true);
    CHECK(std::filesystem::exists(fixture.dataDir / "Meshes" / "PreCombined" / "Patch.esp" / "00000801_00000001_OC.NIF"));
    CHECK(std::filesystem::exists(fixture.pluginDir / "Patch.esp.bak"));
    CHECK(readBytes(fixture.patchPath) != before);
}

TEST_CASE("Generate previs exits 2 when the patch cannot be saved after the previs files were written", "[ck-cli]") {
    PrevisFixture fixture(interiorRockSource());
    const auto before = readBytes(fixture.patchPath);
    writeText(fixture.pluginDir / "Patch.esp.bak.1", "older");
    std::filesystem::create_directories(fixture.pluginDir / "Patch.esp.bak.2" / "blocker");

    const auto outcome = fo4ide::app::runPrevisGenerate(fixture.backend, fixture.args(false));
    INFO("error: " << outcome.error << " text: " << outcome.text);
    CHECK(outcome.exitCode == 2);
    CHECK(outcome.error.find("could not be saved") != std::string::npos);
    CHECK(outcome.data["generated"] == 1);
    CHECK(outcome.data["saved"] == false);
    CHECK(std::filesystem::exists(fixture.dataDir / "Meshes" / "PreCombined" / "Patch.esp" / "00000801_00000001_OC.NIF"));
    CHECK(readBytes(fixture.patchPath) == before);
}

TEST_CASE("Generate previs --dry-run plans a cell without writing or saving", "[ck-cli]") {
    PrevisFixture fixture(interiorRockSource());
    const auto before = readBytes(fixture.patchPath);
    const auto outcome = fo4ide::app::runPrevisGenerate(fixture.backend, fixture.args(true));
    INFO("error: " << outcome.error << " text: " << outcome.text);
    CHECK(outcome.exitCode == 0);
    CHECK(outcome.data["generated"] == 1);
    CHECK(outcome.data["saved"] == false);
    CHECK_FALSE(std::filesystem::exists(fixture.dataDir / "Meshes" / "PreCombined" / "Patch.esp"));
    CHECK(readBytes(fixture.patchPath) == before);
}

TEST_CASE("Generate previs --worldspace walks every page of exterior cells", "[ck-cli]") {
    constexpr std::uint32_t emptyCells = 1100;
    PrevisFixture fixture(wildernessRockSource(emptyCells));
    CkArgs args = fixture.args(true);
    args.cells.clear();
    args.worldspace = "Wilderness";
    const auto outcome = fo4ide::app::runPrevisGenerate(fixture.backend, args);
    INFO("error: " << outcome.error);
    CHECK(outcome.exitCode == 1);
    CHECK(outcome.data["cells"].size() == emptyCells + 1u);
    CHECK(outcome.data["generated"] == 1);
    CHECK(outcome.data["failed"] == emptyCells);
}

TEST_CASE("Build CDX copies the index row into the patch's CDX", "[ck-cli]") {
    CdxFixture fixture;
    fixture.writeBaseCdx();
    const auto outcome = fo4ide::app::runBuildCdx(fixture.backend, fixture.args());
    INFO("error: " << outcome.error << " text: " << outcome.text);
    CHECK(outcome.exitCode == 0);
    CHECK(outcome.data["written"] == 1);
    CHECK(outcome.data["missing"] == 0);
    CHECK(outcome.data["cdx"]["rows"] == 1);

    const auto bytes = readBytes(fixture.pluginDir / "Patch.cdx");
    CHECK(fo4::previs::validate_cdx(bytes).empty());
    const auto parsed = fo4::previs::parse_cdx(bytes);
    REQUIRE(parsed.rows.size() == 1u);
    CHECK(parsed.rows[0].key == 0x80u);
    CHECK(parsed.rows[0].form == 0x00000801u);
    CHECK(parsed.rows[0].value == 7u);
    CHECK(parsed.rows[0].extra == 9u);
}

TEST_CASE("Build CDX --dry-run writes nothing and a cell with no index row exits 1", "[ck-cli]") {
    CdxFixture fixture;
    fixture.writeBaseCdx();
    const auto dry = fo4ide::app::runBuildCdx(fixture.backend, fixture.args(true));
    CHECK(dry.exitCode == 0);
    CHECK(dry.data["written"] == 1);
    CHECK_FALSE(std::filesystem::exists(fixture.pluginDir / "Patch.cdx"));

    CdxFixture bare;
    const auto missing = fo4ide::app::runBuildCdx(bare.backend, bare.args());
    CHECK(missing.exitCode == 1);
    CHECK(missing.data["missing"] == 1);
    CHECK(missing.data["cells"][0]["status"] == "missing");
    CHECK_FALSE(std::filesystem::exists(bare.pluginDir / "Patch.cdx"));
}

TEST_CASE("List records prints the records the filter matches and the JSON document carries the same rows", "[ck-cli]") {
    CdxFixture fixture;
    using fo4ide::app::RecordFilterSpec;
    RecordFilterSpec all;
    REQUIRE(fo4ide::app::parseRecordFilterSpec("signature=CELL", all).empty());
    const auto both = fo4ide::app::runListRecords(fixture.backend, all);
    INFO("error: " << both.error << " text: " << both.text);
    CHECK(both.exitCode == 0);
    CHECK(both.data["count"] == 2);
    CHECK(both.data["truncated"] == false);
    CHECK(both.note.empty());

    RecordFilterSpec patch;
    REQUIRE(fo4ide::app::parseRecordFilterSpec("signature=CELL;plugin=Patch.esp", patch).empty());
    const auto one = fo4ide::app::runListRecords(fixture.backend, patch);
    CHECK(one.exitCode == 0);
    REQUIRE(one.data["records"].size() == 1u);
    CHECK(one.data["records"][0]["Plugin"] == "Patch.esp");
    CHECK(one.text == one.data["records"][0]["FormKey"].get<std::string>() + "\t\tCELL\tPatch.esp\n");

    RecordFilterSpec none;
    REQUIRE(fo4ide::app::parseRecordFilterSpec("signature=NPC_", none).empty());
    const auto empty = fo4ide::app::runListRecords(fixture.backend, none);
    CHECK(empty.exitCode == 0);
    CHECK(empty.text.empty());
    CHECK(empty.data["count"] == 0);
}

TEST_CASE("Compress PSG turns a plugin's .psg into its .csg and --dry-run writes nothing", "[ck-cli]") {
    fo4ide_test::TempRoot root{"fo4ide_ck_cli_psg"};
    fo4ide::plugin::RadiclePluginBackend backend;
    backend.setDataDirectory(root.path());
    const auto psgPath = root.path() / "Patch - Geometry.psg";
    const auto csgPath = root.path() / "Patch - Geometry.csg";
    const auto psgBytes = writePsg(3000);
    en::capi_lod::write_bytes(psgPath, psgBytes);

    CkArgs args;
    args.mode = CkMode::CompressPsg;
    args.subject = "Patch.esp";
    args.dryRun = true;
    const auto dry = fo4ide::app::runCompressPsg(backend, args);
    INFO("error: " << dry.error << " text: " << dry.text);
    CHECK(dry.exitCode == 0);
    CHECK(dry.data["applied"] == false);
    CHECK(dry.data["rows"] == 1);
    CHECK(dry.data["chunks"] == 2);
    CHECK_FALSE(std::filesystem::exists(csgPath));

    args.dryRun = false;
    const auto done = fo4ide::app::runCompressPsg(backend, args);
    INFO("error: " << done.error << " text: " << done.text);
    CHECK(done.exitCode == 0);
    CHECK(done.data["mode"] == "compress-psg");
    CHECK(done.data["applied"] == true);
    const auto bytes = readBytes(csgPath);
    CHECK(fo4::previs::validate_csg(bytes).empty());
    const auto parsed = fo4::previs::parse_csg(bytes);
    CHECK(parsed.rows.size() == 1u);
    CHECK(fo4::previs::inflate_csg_stream(parsed) == fo4::previs::parse_psg(psgBytes).stream);

    args.subject = psgPath.string();
    args.output = (root.path() / "out").string();
    const auto direct = fo4ide::app::runCompressPsg(backend, args);
    CHECK(direct.exitCode == 0);
    CHECK(readBytes(root.path() / "out" / "Patch - Geometry.csg") == bytes);
}

TEST_CASE("Compress PSG exits 2 for a missing or an inconsistent .psg and writes no .csg", "[ck-cli]") {
    fo4ide_test::TempRoot root{"fo4ide_ck_cli_psg_bad"};
    fo4ide::plugin::RadiclePluginBackend backend;
    backend.setDataDirectory(root.path());

    CkArgs args;
    args.mode = CkMode::CompressPsg;
    args.subject = "Patch.esp";
    const auto absent = fo4ide::app::runCompressPsg(backend, args);
    CHECK(absent.exitCode == 2);
    CHECK(absent.error.find("PsgNotFound") != std::string::npos);

    auto broken = fo4::previs::parse_psg(writePsg(100));
    broken.stream.resize(broken.stream.size() - 1);
    en::capi_lod::write_bytes(root.path() / "Patch - Geometry.psg", fo4::previs::write_psg(broken));
    const auto invalid = fo4ide::app::runCompressPsg(backend, args);
    CHECK(invalid.exitCode == 2);
    CHECK(invalid.error.find("PrevisPsgInvalid") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(root.path() / "Patch - Geometry.csg"));
}

TEST_CASE("Compress PSG refuses an output outside the Data folder, a .. output and an unknown Data folder", "[ck-cli]") {
    fo4ide_test::TempRoot root{"fo4ide_ck_cli_psg_confine"};
    const auto data = root.path() / "Data";
    const auto elsewhere = root.path() / "elsewhere";
    en::capi_lod::write_bytes(data / "Patch - Geometry.psg", writePsg(100));
    fo4ide::plugin::RadiclePluginBackend backend;
    backend.setDataDirectory(data);

    CkArgs args;
    args.mode = CkMode::CompressPsg;
    args.subject = "Patch.esp";
    for (const auto& output : {(elsewhere / "Stolen.csg").string(), elsewhere.string(),
                               (data / ".." / "elsewhere" / "Stolen.csg").string(), std::string("../Stolen.csg")}) {
        args.output = output;
        const auto refused = fo4ide::app::runCompressPsg(backend, args);
        INFO("output: " << output << " error: " << refused.error);
        CHECK(refused.exitCode == 2);
        CHECK(refused.error.find("PrevisPsgOutput") != std::string::npos);
    }
    CHECK_FALSE(std::filesystem::exists(elsewhere));
    CHECK_FALSE(std::filesystem::exists(root.path() / "Stolen.csg"));

    args.output = "Packed.csg";
    const auto relative = fo4ide::app::runCompressPsg(backend, args);
    INFO("error: " << relative.error);
    CHECK(relative.exitCode == 0);
    CHECK(std::filesystem::exists(data / "Packed.csg"));

    fo4ide::plugin::RadiclePluginBackend noData;
    CkArgs direct;
    direct.mode = CkMode::CompressPsg;
    direct.subject = (data / "Patch - Geometry.psg").string();
    direct.output = (elsewhere / "Stolen.csg").string();
    const auto unknown = fo4ide::app::runCompressPsg(noData, direct);
    CHECK(unknown.exitCode == 2);
    CHECK(unknown.error.find("PrevisPsgOutput") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(elsewhere));

    en::capi_lod::write_bytes(elsewhere / "Outside.psg", writePsg(100));
    CkArgs outside;
    outside.mode = CkMode::CompressPsg;
    outside.subject = (elsewhere / "Outside.psg").string();
    const auto beside = fo4ide::app::runCompressPsg(backend, outside);
    CHECK(beside.exitCode == 2);
    CHECK(beside.error.find("PrevisPsgOutput") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(elsewhere / "Outside.csg"));

    for (const auto& output : {(data / "Smuggled").string(), std::string("Smuggled.csg")}) {
        outside.output = output;
        const auto smuggled = fo4ide::app::runCompressPsg(backend, outside);
        INFO("output: " << output << " error: " << smuggled.error);
        CHECK(smuggled.exitCode == 2);
        CHECK(smuggled.error.find("PrevisPsgSource") != std::string::npos);
    }
    CHECK_FALSE(std::filesystem::exists(data / "Smuggled"));
    CHECK_FALSE(std::filesystem::exists(data / "Smuggled.csg"));
}

TEST_CASE("Compile Papyrus maps the compiler summary to exit 0, 1 and 2", "[ck-cli]") {
    fo4ide_test::TempRoot root{"fo4ide_ck_cli_papyrus"};
    const auto good = root.path() / "src" / "Greeter.psc";
    writeText(good, "Scriptname Greeter\nFunction Ping()\nEndFunction\n");
    CkArgs args;
    args.mode = CkMode::CompilePapyrus;
    args.subject = good.string();
    args.output = (root.path() / "out").string();
    const auto ok = fo4ide::app::runCompilePapyrus(args, fo4ide::settings::Settings{}, {});
    INFO("report: " << ok.text << ok.error);
    CHECK(ok.exitCode == 0);
    CHECK(ok.data["succeeded"] == 1);
    CHECK(std::filesystem::exists(root.path() / "out" / "Greeter.pex"));

    const auto bad = root.path() / "broken" / "Bad.psc";
    writeText(bad, "Scriptname Bad\nFunction Broken(\nEndFunction\n");
    args.subject = bad.string();
    const auto broken = fo4ide::app::runCompilePapyrus(args, fo4ide::settings::Settings{}, {});
    CHECK(broken.exitCode == 1);
    CHECK(broken.data["failed"] == 1);

    args.subject = (root.path() / "absent.psc").string();
    const auto absent = fo4ide::app::runCompilePapyrus(args, fo4ide::settings::Settings{}, {});
    CHECK(absent.exitCode == 2);
    CHECK(absent.error.find("ScriptNotFound") != std::string::npos);
}

}  // namespace ck_cli_tests
