#include <bit>
#include "../helpers/TempRoot.hpp"
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4ide/material/MaterialService.hpp>

namespace {

void u8(std::vector<std::uint8_t>& bytes, std::uint8_t value) { bytes.push_back(value); }
void boolean(std::vector<std::uint8_t>& bytes, bool value) { u8(bytes, value ? 1U : 0U); }
void u32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
}
void f32(std::vector<std::uint8_t>& bytes, float value) { u32(bytes, std::bit_cast<std::uint32_t>(value)); }
void string(std::vector<std::uint8_t>& bytes, std::string value) {
    if (value.empty() || value.back() != '\0') value.push_back('\0');
    u32(bytes, static_cast<std::uint32_t>(value.size()));
    bytes.insert(bytes.end(), value.begin(), value.end());
}
void color(std::vector<std::uint8_t>& bytes, float r, float g, float b) {
    f32(bytes, r); f32(bytes, g); f32(bytes, b);
}

std::vector<std::uint8_t> minimalBgem(bool trailing = false, std::uint32_t tileFlags = 3U, std::uint8_t effectLighting = 1U, float alpha = 1.0F) {
    std::vector<std::uint8_t> bytes;
    u32(bytes, 0x4D454742U); // BGEM
    u32(bytes, 0); // version
    u32(bytes, tileFlags); // tile flags
    f32(bytes, 0.0F); f32(bytes, 0.0F); f32(bytes, 1.0F); f32(bytes, 1.0F);
    f32(bytes, alpha);
    u8(bytes, 0); u32(bytes, 0); u32(bytes, 0); u8(bytes, 0);
    boolean(bytes, false); // alpha test
    boolean(bytes, true);  // z write
    boolean(bytes, true);  // z test
    boolean(bytes, false); // ssr
    boolean(bytes, false); // wet ssr
    boolean(bytes, false); // decal
    boolean(bytes, false); // two sided
    boolean(bytes, false); // decal no fade
    boolean(bytes, false); // non occluder
    boolean(bytes, false); // refraction
    boolean(bytes, false); // refraction falloff
    f32(bytes, 0.0F);      // refraction power
    boolean(bytes, false); // pre-v10 env mapping
    f32(bytes, 0.0F);      // env map mask scale
    boolean(bytes, false); // grayscale palette

    string(bytes, "textures/base.dds");
    string(bytes, "");
    string(bytes, "");
    string(bytes, "textures/normal.dds");
    string(bytes, "");

    boolean(bytes, false); // blood
    u8(bytes, effectLighting); // effect lighting
    boolean(bytes, false); // falloff
    boolean(bytes, false); // falloff color
    boolean(bytes, false); // grayscale alpha
    boolean(bytes, false); // soft
    color(bytes, 1.0F, 0.5F, 0.25F);
    f32(bytes, 1.0F); // base color scale
    f32(bytes, 0.0F); // falloff start angle
    f32(bytes, 1.0F); // falloff stop angle
    f32(bytes, 1.0F); // falloff start opacity
    f32(bytes, 0.0F); // falloff stop opacity
    f32(bytes, 1.0F); // lighting influence
    u8(bytes, 0);     // env LOD
    f32(bytes, 0.0F); // soft depth

    if (trailing) {
        bytes.push_back(0xAA);
        bytes.push_back(0xBB);
        bytes.push_back(0xCC);
    }
    return bytes;
}

std::filesystem::path tempFile(std::string_view suffix) {
    const auto id = fo4ide_test::uniqueTempName();
    return std::filesystem::temp_directory_path() /
        ("fo4ide_material_" + id + std::string(suffix));
}

void writeFile(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

std::vector<std::uint8_t> readFile(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

struct Cleanup {
    std::vector<std::filesystem::path> paths;
    ~Cleanup() {
        std::error_code ec;
        for (const auto& path : paths) std::filesystem::remove(path, ec);
    }
};

const nlohmann::json* field(const nlohmann::json& document, std::string_view name) {
    for (const auto& row : document.at("fields")) {
        if (row.at("name").get_ref<const std::string&>() == name) return &row;
    }
    return nullptr;
}

}

TEST_CASE("Native material service inspects BGEM fields") {
    const auto path = tempFile(".bgem");
    Cleanup cleanup{{path}};
    writeFile(path, minimalBgem());

    fo4ide::material::MaterialService service;
    const auto inspected = service.inspect(path);
    REQUIRE(inspected.has_value());
    CHECK(inspected->at("format") == "BGEM");
    CHECK(inspected->at("version") == 0);
    REQUIRE(field(*inspected, "BaseTexture") != nullptr);
    CHECK(field(*inspected, "BaseTexture")->at("value") == "textures/base.dds");
    CHECK(field(*inspected, "TileU")->at("value") == "true");
    CHECK(field(*inspected, "BaseColor")->at("value") == "1, 0.5, 0.25");
}

TEST_CASE("Native material service edits and reloads fields") {
    const auto source = tempFile(".bgem");
    const auto output = tempFile("_edited.bgem");
    Cleanup cleanup{{source, output}};
    writeFile(source, minimalBgem());

    fo4ide::material::MaterialService service;
    const std::map<std::string, std::string, std::less<>> changes{
        {"SoftEnabled", "true"},
        {"BaseColorScale", "2.5"},
        {"BaseTexture", "textures/changed.dds"},
        {"TileV", "false"}
    };
    const auto changed = service.setFields(source, changes, output);
    REQUIRE(changed.has_value());

    const auto inspected = service.inspect(output);
    REQUIRE(inspected.has_value());
    CHECK(field(*inspected, "SoftEnabled")->at("value") == "true");
    CHECK(field(*inspected, "BaseColorScale")->at("value") == "2.5");
    CHECK(field(*inspected, "BaseTexture")->at("value") == "textures/changed.dds");
    CHECK(field(*inspected, "TileV")->at("value") == "false");
}

TEST_CASE("Native material service refuses incomplete numeric text and non-finite floats") {
    const auto source = tempFile(".bgem");
    Cleanup cleanup{{source}};
    const auto original = minimalBgem();
    writeFile(source, original);

    fo4ide::material::MaterialService service;
    const std::vector<std::pair<std::string, std::string>> attempts{
        {"Alpha", "1junk"},
        {"Alpha", "nan"},
        {"Alpha", "inf"},
        {"BaseColor", "1, 0.5, nan"}
    };
    for (const auto& [name, value] : attempts) {
        INFO(name << " = " << value);
        const std::map<std::string, std::string, std::less<>> changes{{name, value}};
        const auto changed = service.setFields(source, changes);
        REQUIRE_FALSE(changed.has_value());
        CHECK(changed.error().type == "MaterialFieldParseFailed");
        CHECK(readFile(source) == original);
    }
}

TEST_CASE("Native material service reports exact float values for editing") {
    const auto source = tempFile(".bgem");
    const auto output = tempFile("_exact.bgem");
    Cleanup cleanup{{source, output}};
    writeFile(source, minimalBgem(false, 3U, 1U, 0.0004F));

    fo4ide::material::MaterialService service;
    const auto inspected = service.inspect(source);
    REQUIRE(inspected.has_value());
    REQUIRE(field(*inspected, "Alpha") != nullptr);
    const auto displayed = field(*inspected, "Alpha")->at("value").get<std::string>();
    CHECK(displayed != "0");
    CHECK(std::bit_cast<std::uint32_t>(std::stof(displayed)) ==
          std::bit_cast<std::uint32_t>(0.0004F));

    const std::map<std::string, std::string, std::less<>> changes{{"Alpha", "0"}};
    REQUIRE(service.setFields(source, changes, output).has_value());
    const auto edited = service.inspect(output);
    REQUIRE(edited.has_value());
    CHECK(field(*edited, "Alpha")->at("value") == "0");
}

TEST_CASE("Native material writer preserves unknown trailing bytes") {
    const auto source = tempFile(".bgem");
    const auto output = tempFile("_edited.bgem");
    Cleanup cleanup{{source, output}};
    writeFile(source, minimalBgem(true));

    fo4ide::material::MaterialService service;
    const std::map<std::string, std::string, std::less<>> changes{{"SoftDepth", "3.25"}};
    REQUIRE(service.setFields(source, changes, output).has_value());

    const auto bytes = readFile(output);
    REQUIRE(bytes.size() >= 3);
    CHECK(bytes[bytes.size() - 3] == 0xAA);
    CHECK(bytes[bytes.size() - 2] == 0xBB);
    CHECK(bytes[bytes.size() - 1] == 0xCC);

    const auto inspected = service.inspect(output);
    REQUIRE(inspected.has_value());
    CHECK(inspected->at("trailingBytes") == 3);
}

TEST_CASE("Native material service refuses layout-changing version edits") {
    const auto source = tempFile(".bgem");
    Cleanup cleanup{{source}};
    writeFile(source, minimalBgem());

    fo4ide::material::MaterialService service;
    const std::map<std::string, std::string, std::less<>> changes{{"Version", "22"}};
    const auto changed = service.setFields(source, changes);
    REQUIRE_FALSE(changed.has_value());
    CHECK(changed.error().type == "MaterialFieldParseFailed");
}

TEST_CASE("Native material edit keeps raw bool and tile flag bytes on unrelated fields") {
    const auto source = tempFile(".bgem");
    const auto output = tempFile("_edited.bgem");
    Cleanup cleanup{{source, output}};
    const auto original = minimalBgem(false, 0xF3U, 2);
    writeFile(source, original);

    fo4ide::material::MaterialService service;
    const std::map<std::string, std::string, std::less<>> changes{{"SoftDepth", "3.25"}};
    REQUIRE(service.setFields(source, changes, output).has_value());

    auto expected = original;
    expected.resize(expected.size() - 4);
    f32(expected, 3.25F);
    CHECK(readFile(output) == expected);
}

TEST_CASE("Native material service refuses an embedded NUL in a string field without writing") {
    const auto source = tempFile(".bgem");
    Cleanup cleanup{{source}};
    const auto original = minimalBgem();
    writeFile(source, original);

    fo4ide::material::MaterialService service;
    const std::map<std::string, std::string, std::less<>> changes{{"BaseTexture", std::string("a\0b", 3)}};
    const auto changed = service.setFields(source, changes);
    REQUIRE_FALSE(changed.has_value());
    CHECK(changed.error().type == "MaterialFieldParseFailed");
    CHECK(readFile(source) == original);
}

TEST_CASE("Native material service refuses an oversized file before allocating it") {
    const auto path = tempFile(".bgsm");
    Cleanup cleanup{{path}};
    {
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        stream.seekp(16 * 1024 * 1024);
        stream.put('\0');
    }

    fo4ide::material::MaterialService service;
    const auto inspected = service.inspect(path);
    REQUIRE_FALSE(inspected.has_value());
    CHECK(inspected.error().type == "MaterialFileTooLarge");
}

TEST_CASE("Native material service rejects a non-material before reading its payload") {
    const auto path = tempFile(".bgsm");
    Cleanup cleanup{{path}};
    writeFile(path, {'n', 'o', 'p', 'e'});

    fo4ide::material::MaterialService service;
    const auto inspected = service.inspect(path);
    REQUIRE_FALSE(inspected.has_value());
    CHECK(inspected.error().type == "MaterialParseFailed");
}

TEST_CASE("Native material save keeps an existing destination when the rename fails") {
    const auto source = tempFile(".bgem");
    const auto output = tempFile("_blocked.bgem");
    Cleanup cleanup{{source, output}};
    writeFile(source, minimalBgem());
    std::filesystem::create_directories(output);

    fo4ide::material::MaterialService service;
    const std::map<std::string, std::string, std::less<>> changes{{"SoftDepth", "3.25"}};
    const auto changed = service.setFields(source, changes, output);
    REQUIRE_FALSE(changed.has_value());
    CHECK(changed.error().type == "MaterialWriteFailed");
    CHECK(std::filesystem::is_directory(output));
    const auto stagePrefix = output.filename().string() + ".radicle-tmp";
    for (const auto& entry : std::filesystem::directory_iterator(output.parent_path())) {
        CHECK_FALSE(entry.path().filename().string().starts_with(stagePrefix));
    }
}

namespace {

std::vector<std::uint8_t> minimalBgsm(bool emitEnabled = false) {
    std::vector<std::uint8_t> bytes;
    u32(bytes, 0x4D534742U); // BGSM
    u32(bytes, 2);           // version 2
    u32(bytes, 3U);          // tile flags
    f32(bytes, 0.0F); f32(bytes, 0.0F); f32(bytes, 1.0F); f32(bytes, 1.0F);
    f32(bytes, 1.0F);        // alpha
    u8(bytes, 0); u32(bytes, 0); u32(bytes, 0); u8(bytes, 0);
    boolean(bytes, false);   // alpha test
    boolean(bytes, true);    // z write
    boolean(bytes, true);    // z test
    boolean(bytes, false);   // ssr
    boolean(bytes, false);   // wet ssr
    boolean(bytes, false);   // decal
    boolean(bytes, false);   // two sided
    boolean(bytes, false);   // decal no fade
    boolean(bytes, false);   // non occluder
    boolean(bytes, false);   // refraction
    boolean(bytes, false);   // refraction falloff
    f32(bytes, 0.0F);        // refraction power
    boolean(bytes, false);   // env mapping
    f32(bytes, 0.0F);        // env map mask scale
    boolean(bytes, false);   // grayscale palette

    string(bytes, "textures/diffuse.dds");
    for (int i = 0; i < 8; ++i) string(bytes, "");

    boolean(bytes, false);   // EnableEditorAlphaRef
    boolean(bytes, false);   // RimLighting
    f32(bytes, 0.0F);        // RimPower
    f32(bytes, 0.0F);        // BackLightPower
    boolean(bytes, false);   // SubsurfaceLighting
    f32(bytes, 0.0F);        // SubsurfaceLightingRolloff
    boolean(bytes, false);   // SpecularEnabled
    color(bytes, 1.0F, 1.0F, 1.0F);
    f32(bytes, 1.0F);        // SpecularMult
    f32(bytes, 1.0F);        // Smoothness
    f32(bytes, 5.0F);        // FresnelPower
    f32(bytes, -1.0F);       // WetnessControlSpecScale
    f32(bytes, -1.0F);       // WetnessControlSpecPowerScale
    f32(bytes, -1.0F);       // WetnessControlSpecMinvar
    f32(bytes, -1.0F);       // WetnessControlEnvMapScale
    f32(bytes, -1.0F);       // WetnessControlFresnelPower
    f32(bytes, -1.0F);       // WetnessControlMetalness
    string(bytes, "");       // RootMaterialPath
    boolean(bytes, false);   // AnisoLighting
    boolean(bytes, emitEnabled);
    if (emitEnabled) color(bytes, 0.0F, 0.0F, 0.0F);
    f32(bytes, 1.0F);        // EmittanceMult
    boolean(bytes, false);   // ModelSpaceNormals
    boolean(bytes, false);   // ExternalEmittance
    boolean(bytes, false);   // BackLighting
    boolean(bytes, true);    // ReceiveShadows
    boolean(bytes, false);   // HideSecret
    boolean(bytes, true);    // CastShadows
    boolean(bytes, false);   // DissolveFade
    boolean(bytes, false);   // AssumeShadowmask
    boolean(bytes, false);   // Glowmap
    boolean(bytes, false);   // EnvironmentMappingWindow
    boolean(bytes, false);   // EnvironmentMappingEye
    boolean(bytes, false);   // Hair
    color(bytes, 0.5F, 0.5F, 0.5F);
    boolean(bytes, false);   // Tree
    boolean(bytes, false);   // Facegen
    boolean(bytes, false);   // SkinTint
    boolean(bytes, false);   // Tessellate
    f32(bytes, 0.0F); f32(bytes, 0.0F); f32(bytes, 0.0F); f32(bytes, 0.0F); f32(bytes, 0.0F);
    f32(bytes, 1.0F);        // GrayscaleToPaletteScale
    boolean(bytes, false);   // SkewSpecularAlpha
    return bytes;
}

}  // namespace

TEST_CASE("Native material service enables EmitEnabled and sets EmittanceColor and EmittanceMult in one call") {
    const auto source = tempFile(".bgsm");
    const auto output = tempFile("_emit.bgsm");
    Cleanup cleanup{{source, output}};
    writeFile(source, minimalBgsm(false));

    fo4ide::material::MaterialService service;
    const std::map<std::string, std::string, std::less<>> changes{
        {"EmitEnabled", "true"},
        {"EmittanceColor", "1.0, 0.5, 0.25"},
        {"EmittanceMult", "2.5"}
    };
    const auto changed = service.setFields(source, changes, output);
    REQUIRE(changed.has_value());

    const auto inspected = service.inspect(output);
    REQUIRE(inspected.has_value());
    REQUIRE(field(*inspected, "EmitEnabled") != nullptr);
    CHECK(field(*inspected, "EmitEnabled")->at("value") == "true");
    REQUIRE(field(*inspected, "EmittanceColor") != nullptr);
    CHECK(field(*inspected, "EmittanceColor")->at("value") == "1, 0.5, 0.25");
    REQUIRE(field(*inspected, "EmittanceMult") != nullptr);
    CHECK(field(*inspected, "EmittanceMult")->at("value") == "2.5");
}

TEST_CASE("Native material service still rejects EmittanceColor when EmitEnabled remains false") {
    const auto source = tempFile(".bgsm");
    const auto output = tempFile("_noemit.bgsm");
    Cleanup cleanup{{source, output}};
    writeFile(source, minimalBgsm(false));

    fo4ide::material::MaterialService service;
    const std::map<std::string, std::string, std::less<>> changes{
        {"EmitEnabled", "false"},
        {"EmittanceColor", "1.0, 0.5, 0.25"}
    };
    const auto changed = service.setFields(source, changes, output);
    REQUIRE_FALSE(changed.has_value());
    CHECK(changed.error().type == "MaterialUnknownField");
    CHECK_FALSE(std::filesystem::exists(output));
}

// Detects: JSON export and import must rebuild the exact material bytes, including trailing bytes.
TEST_CASE("Native material service round-trips a material through JSON byte-identically") {
    const auto source = tempFile(".bgem");
    const auto json = tempFile(".bgem.json");
    const auto rebuilt = tempFile("_rebuilt.bgem");
    Cleanup cleanup{{source, json, rebuilt}};
    const auto original = minimalBgem(true);
    writeFile(source, original);

    fo4ide::material::MaterialService service;
    const auto text = service.toJson(source);
    REQUIRE(text.has_value());
    CHECK(text->find("\"format\": \"bgem\"") != std::string::npos);

    REQUIRE(service.toJson(source, json).has_value());
    REQUIRE(service.fromJson(json, rebuilt).has_value());
    CHECK(readFile(rebuilt) == original);
}

// Detects: an export must not replace an existing file or the material itself, and a mismatched extension must be refused.
TEST_CASE("Native material service writes JSON only to new files and checks the output extension") {
    const auto source = tempFile(".bgem");
    const auto json = tempFile(".bgem.json");
    const auto wrongExtension = tempFile("_out.bgsm");
    Cleanup cleanup{{source, json, wrongExtension}};
    writeFile(source, minimalBgem());

    fo4ide::material::MaterialService service;
    CHECK_FALSE(service.toJson(source, source, true).has_value());
    REQUIRE(service.toJson(source, json).has_value());
    const auto again = service.toJson(source, json);
    REQUIRE_FALSE(again.has_value());
    CHECK(again.error().type == "MaterialOutputExists");
    CHECK(service.toJson(source, json, true).has_value());
    const auto wrong = service.fromJson(json, wrongExtension);
    REQUIRE_FALSE(wrong.has_value());
    CHECK(wrong.error().type == "MaterialOutputExtension");
}

// Detects: the batch must count without writing in a dry run, write beside each file on a real run and skip existing outputs.
TEST_CASE("Native material service converts a folder with a dry run first") {
    fo4ide_test::TempRoot root("fo4ide_material_folder");
    std::filesystem::create_directories(root.path() / "sub");
    const auto first = root.path() / "a.bgem";
    const auto second = root.path() / "sub" / "b.bgem";
    writeFile(first, minimalBgem());
    writeFile(second, minimalBgem(true));
    writeFile(root.path() / "notes.txt", {1, 2, 3});

    fo4ide::material::MaterialService service;
    const auto dry = service.convertFolder(root.path(), true, true);
    REQUIRE(dry.has_value());
    CHECK(dry->at("found") == 2);
    CHECK(dry->at("wouldConvert") == 2);
    CHECK_FALSE(std::filesystem::exists(root.path() / "a.bgem.json"));

    const auto real = service.convertFolder(root.path(), true, false);
    REQUIRE(real.has_value());
    CHECK(real->at("converted") == 2);
    CHECK(std::filesystem::exists(root.path() / "sub" / "b.bgem.json"));

    const auto repeat = service.convertFolder(root.path(), true, false);
    REQUIRE(repeat.has_value());
    CHECK(repeat->at("converted") == 0);
    CHECK(repeat->at("skippedExisting") == 2);

    const auto before = readFile(second);
    std::filesystem::remove(second);
    const auto back = service.convertFolder(root.path(), false, false);
    REQUIRE(back.has_value());
    CHECK(back->at("converted") == 1);
    CHECK(readFile(second) == before);
}
