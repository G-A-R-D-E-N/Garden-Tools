#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4/nif/nif.hpp>
#include <fo4/texture/dds.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "../helpers/TempRoot.hpp"
#include "nif_fixture.hpp"
#include "plugin_bytes.hpp"

namespace {

struct Cleanup {
    std::filesystem::path root;
    ~Cleanup() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

std::vector<std::byte> makePluginWithNpc() {
    fo4::test::ByteWriter out;
    const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(2);
    hedr.u32(0x802);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);

    const auto miscGroup = fo4::test::begin_group(out, "MISC", 0);
    const auto misc = fo4::test::begin_record(out, "MISC", 0, 0x00000800);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"NotAnNpc\0", 9});
    fo4::test::end_record(out, misc);
    fo4::test::end_group(out, miscGroup);

    const auto npcGroup = fo4::test::begin_group(out, "NPC_", 0);
    const auto npc = fo4::test::begin_record(out, "NPC_", 0, 0x00000801);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"BareNpc\0", 8});
    fo4::test::end_record(out, npc);
    fo4::test::end_group(out, npcGroup);
    return out.bytes;
}

constexpr std::uint32_t kTxst = 0x810;
constexpr std::uint32_t kHeadPart = 0x811;
constexpr std::uint32_t kNpc = 0x812;
constexpr const char* kMeshPath = "Meshes/Actors/Character/FaceGenData/FaceGeom/Target.esp/00000812.nif";
constexpr const char* kTextureStem = "Textures/Actors/Character/FaceCustomization/Target.esp/00000812";

std::vector<std::byte> word(std::uint32_t value) {
    fo4::test::ByteWriter out;
    out.u32(value);
    return out.bytes;
}

std::string zstr(std::string_view text) {
    std::string out(text);
    out.push_back('\0');
    return out;
}

std::vector<std::byte> makePluginWithFaceGenNpc() {
    fo4::test::ByteWriter out;
    const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(3);
    hedr.u32(0x813);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);

    const auto txstGroup = fo4::test::begin_group(out, "TXST", 0);
    const auto txst = fo4::test::begin_record(out, "TXST", 0, kTxst);
    fo4::test::write_subrecord(out, "EDID", zstr("FaceSet"));
    fo4::test::write_subrecord(out, "TX00", zstr("Actors\\Set_d.dds"));
    fo4::test::write_subrecord(out, "TX01", zstr("Actors\\Set_n.dds"));
    fo4::test::write_subrecord(out, "TX07", zstr("Actors\\Set_s.dds"));
    fo4::test::end_record(out, txst);
    fo4::test::end_group(out, txstGroup);

    const auto hdptGroup = fo4::test::begin_group(out, "HDPT", 0);
    const auto hdpt = fo4::test::begin_record(out, "HDPT", 0, kHeadPart);
    fo4::test::write_subrecord(out, "EDID", zstr("FaceHead"));
    fo4::test::write_subrecord(out, "MODL", zstr("Head.nif"));
    fo4::test::write_subrecord(out, "PNAM", word(1));
    fo4::test::write_subrecord(out, "TNAM", word(kTxst));
    fo4::test::end_record(out, hdpt);
    fo4::test::end_group(out, hdptGroup);

    const auto npcGroup = fo4::test::begin_group(out, "NPC_", 0);
    const auto npc = fo4::test::begin_record(out, "NPC_", 0, kNpc);
    fo4::test::write_subrecord(out, "EDID", zstr("FaceNpc"));
    fo4::test::write_subrecord(out, "ACBS", std::vector<std::byte>(20));
    fo4::test::write_subrecord(out, "PNAM", word(kHeadPart));
    fo4::test::end_record(out, npc);
    fo4::test::end_group(out, npcGroup);
    return out.bytes;
}

std::vector<std::byte> headNif() {
    const std::vector<nif_fixture::Block> blocks{
        nif_fixture::node_block("NiNode", 0, fo4::nif::Transform{}, {1}),
        nif_fixture::shape_block("BSTriShape", 1, fo4::nif::Transform{}, 1U, 8, -1, 2, -1,
                                 [] {
                                     nif_fixture::Writer w;
                                     const std::array<std::array<std::uint16_t, 3>, 3> positions{
                                         {{0, 0, 0}, {0x3C00, 0, 0}, {0, 0x4000, 0}}};
                                     for (const auto& p : positions) {
                                         for (const auto value : p) w.u16(value);
                                         w.u16(0x1234);
                                     }
                                     return w.bytes();
                                 }(),
                                 {0, 1, 2}),
        nif_fixture::lighting_shader_block(1, 2, 3, 0x80400201U, 0x21U),
        nif_fixture::texture_set_block({"textures\\head_d.dds", "textures\\n.dds"}),
    };
    return nif_fixture::build_nif({"Root", "HeadShape", "materials\\a.bgsm", "textures\\a_d.dds"}, blocks, {0});
}

std::vector<std::byte> ddsFile(std::uint8_t dxgi, const std::vector<std::uint8_t>& blocks) {
    fo4::texture::DdsInfo info;
    info.width = 8;
    info.height = 8;
    info.array_size = 1;
    info.depth = 1;
    info.mip_count = 1;
    info.format = *fo4::texture::lookup_format(dxgi);
    auto bytes = fo4::texture::build_dds_header(info);
    bytes.insert(bytes.end(), blocks.begin(), blocks.end());
    const auto* raw = reinterpret_cast<const std::byte*>(bytes.data());
    return std::vector<std::byte>(raw, raw + bytes.size());
}

std::vector<std::uint8_t> flatRgba(std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    std::vector<std::uint8_t> rgba(8 * 8 * 4);
    for (std::size_t i = 0; i < rgba.size(); i += 4) {
        rgba[i] = r;
        rgba[i + 1] = g;
        rgba[i + 2] = b;
        rgba[i + 3] = 255;
    }
    return rgba;
}

void writeLoose(const std::filesystem::path& root, const std::string& relative, const std::vector<std::byte>& bytes) {
    const auto path = root / relative;
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

std::vector<std::byte> readBytes(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    const std::vector<char> raw((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    const auto* data = reinterpret_cast<const std::byte*>(raw.data());
    return std::vector<std::byte>(data, data + raw.size());
}

fo4::texture::DdsInfo readDdsInfo(const std::filesystem::path& path) {
    const auto bytes = readBytes(path);
    const std::span<const std::uint8_t> view(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size());
    return fo4::texture::read_dds(view);
}

struct Loaded {
    std::filesystem::path root;
    Cleanup cleanup;
    fo4ide::plugin::RadiclePluginBackend backend;

    explicit Loaded(const std::vector<std::byte>& bytes = makePluginWithNpc()) : root(std::filesystem::temp_directory_path() / ("fo4ide_facegen_" + fo4ide_test::uniqueTempName())), cleanup{root} {
        std::filesystem::create_directories(root);
        const auto path = root / "Target.esp";
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        stream.close();
        backend.setDataDirectory(root);
        const nlohmann::json environment{
            {"plugins", nlohmann::json::array({nlohmann::json{
                {"name", "Target.esp"}, {"path", path.string()}, {"source", "test"}, {"resolved", true}}})}};
        REQUIRE(backend.invoke("environment.LoadMo2", environment).has_value());
    }
};

nlohmann::json parsed(const fo4ide::Result<nlohmann::json>& result) {
    REQUIRE(result.has_value());
    return nlohmann::json::parse(result->get<std::string>());
}

}  // namespace

TEST_CASE("FaceGen export refuses an output folder outside the Data directory") {
    Loaded loaded;
    const auto outside = (loaded.root.parent_path() / "fo4ide_facegen_outside").string();
    const auto result = loaded.backend.exportFaceGen(nlohmann::json::array({"Target.esp", "", outside}));
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().type == "FaceGenOutputNotAllowed");

    const auto dotted = loaded.backend.exportFaceGen(nlohmann::json::array({"Target.esp", "", "../escape"}));
    REQUIRE_FALSE(dotted.has_value());
    CHECK(dotted.error().type == "FaceGenOutputNotAllowed");
}

TEST_CASE("FaceGen status reports a record that is not an NPC and an NPC that cannot export as error rows") {
    Loaded loaded;
    const auto miscKey = fo4::FormKey{fo4::PluginKey::from_filename("Target.esp"), fo4::LocalFormId{0x800}}.to_string();
    const auto result = parsed(loaded.backend.faceGenStatus(
        nlohmann::json::array({"Target.esp", nlohmann::json::array({miscKey}).dump()})));
    REQUIRE(result.at("npcs").size() == 1);
    CHECK(result.at("npcs")[0].at("state") == "error");
    CHECK(result.at("npcs")[0].at("error") == "not an NPC_ record");

    const auto all = parsed(loaded.backend.faceGenStatus(nlohmann::json::array({"Target.esp"})));
    REQUIRE(all.at("npcs").size() == 1);
    CHECK(all.at("npcs")[0].at("state") == "error");
    CHECK(all.at("filesWritten") == 0);
}

TEST_CASE("FaceGen export writes the mesh and three textures, reports their paths and replaces an existing mesh") {
    Loaded loaded(makePluginWithFaceGenNpc());
    writeLoose(loaded.root, "meshes/head.nif", headNif());
    writeLoose(loaded.root, "textures/actors/set_d.dds", ddsFile(71, fo4::texture::encode_bc1(flatRgba(200, 100, 50), 8, 8)));
    writeLoose(loaded.root, "textures/actors/set_n.dds", ddsFile(83, fo4::texture::encode_bc5(flatRgba(120, 140, 0), 8, 8)));
    writeLoose(loaded.root, "textures/actors/set_s.dds", ddsFile(83, fo4::texture::encode_bc5(flatRgba(20, 60, 0), 8, 8)));
    const std::vector<std::byte> sentinel{std::byte{'o'}, std::byte{'l'}, std::byte{'d'}};
    writeLoose(loaded.root, kMeshPath, sentinel);

    const auto npcKey = fo4::FormKey{fo4::PluginKey::from_filename("Target.esp"), fo4::LocalFormId{kNpc}}.to_string();
    const std::vector<std::string> expected{kMeshPath, std::string(kTextureStem) + "_d.dds",
                                            std::string(kTextureStem) + "_msn.dds", std::string(kTextureStem) + "_s.dds"};

    const auto before = parsed(loaded.backend.faceGenStatus(nlohmann::json::array({"Target.esp"})));
    REQUIRE(before.at("npcs").size() == 1);
    CHECK(before.at("npcs")[0].at("state") == "stale");

    const auto first = parsed(loaded.backend.exportFaceGen(nlohmann::json::array({"Target.esp"})));
    CHECK(first.at("filesWritten") == 4);
    CHECK(std::filesystem::equivalent(std::filesystem::path(first.at("outputDir").get<std::string>()), loaded.root));
    REQUIRE(first.at("npcs").size() == 1);
    const auto& row = first.at("npcs")[0];
    CHECK(row.at("formKey") == npcKey);
    CHECK(row.at("editorId") == "FaceNpc");
    CHECK(row.at("state") == "stale");
    CHECK_FALSE(row.contains("error"));
    CHECK(row.at("notes").is_array());
    REQUIRE(row.at("written").size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        CHECK(row.at("written")[i] == expected[i]);
        CHECK(std::filesystem::is_regular_file(loaded.root / expected[i]));
    }

    const auto mesh = readBytes(loaded.root / kMeshPath);
    CHECK(mesh != sentinel);
    const auto shapes = fo4::nif::read_shapes(fo4::nif::read_nif(mesh));
    REQUIRE_FALSE(shapes.empty());
    CHECK(shapes.front().name == "HeadShape");
    const auto diffuse = readDdsInfo(loaded.root / expected[1]);
    CHECK(diffuse.dxgi_format() == 71);
    CHECK(diffuse.width == 1024);
    CHECK(diffuse.mip_count == 11);
    CHECK(readDdsInfo(loaded.root / expected[2]).dxgi_format() == 71);
    const auto specular = readDdsInfo(loaded.root / expected[3]);
    CHECK(specular.dxgi_format() == 83);
    CHECK(specular.width == 512);
    CHECK(specular.mip_count == 10);

    const auto after = parsed(loaded.backend.faceGenStatus(nlohmann::json::array({"Target.esp"})));
    CHECK(after.at("npcs")[0].at("state") == "current");
    CHECK(after.at("filesWritten") == 0);
    CHECK(after.at("outputDir") == "");

    const auto second = parsed(loaded.backend.exportFaceGen(nlohmann::json::array({"Target.esp"})));
    CHECK(second.at("filesWritten") == 4);
    CHECK(second.at("npcs")[0].at("state") == "current");
    CHECK(readBytes(loaded.root / kMeshPath) == mesh);
}

TEST_CASE("FaceGen export writes under a requested folder inside the Data directory and leaves the Data root alone") {
    Loaded loaded(makePluginWithFaceGenNpc());
    writeLoose(loaded.root, "meshes/head.nif", headNif());
    writeLoose(loaded.root, "textures/actors/set_d.dds", ddsFile(71, fo4::texture::encode_bc1(flatRgba(200, 100, 50), 8, 8)));
    writeLoose(loaded.root, "textures/actors/set_n.dds", ddsFile(83, fo4::texture::encode_bc5(flatRgba(120, 140, 0), 8, 8)));
    writeLoose(loaded.root, "textures/actors/set_s.dds", ddsFile(83, fo4::texture::encode_bc5(flatRgba(20, 60, 0), 8, 8)));

    const auto npcKey = fo4::FormKey{fo4::PluginKey::from_filename("Target.esp"), fo4::LocalFormId{kNpc}}.to_string();
    const auto result = parsed(loaded.backend.exportFaceGen(
        nlohmann::json::array({"Target.esp", nlohmann::json::array({npcKey}).dump(), "Staging"})));
    CHECK(result.at("filesWritten") == 4);
    CHECK(std::filesystem::equivalent(std::filesystem::path(result.at("outputDir").get<std::string>()), loaded.root / "Staging"));
    REQUIRE(result.at("npcs").size() == 1);
    CHECK(result.at("npcs")[0].at("state") == "missing");
    CHECK(result.at("npcs")[0].at("written").size() == 4);
    CHECK(std::filesystem::is_regular_file(loaded.root / "Staging" / kMeshPath));
    CHECK(std::filesystem::is_regular_file(loaded.root / "Staging" / (std::string(kTextureStem) + "_d.dds")));
    CHECK_FALSE(std::filesystem::exists(loaded.root / kMeshPath));
}
