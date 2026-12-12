#include "../helpers/TempRoot.hpp"
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4/plugin_core/reader.hpp>
#include <fo4ide/plugin/IPluginBackend.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "plugin_bytes.hpp"

namespace {

using Bytes = std::vector<std::byte>;
using Pieces = std::vector<std::pair<std::string, Bytes>>;

constexpr std::string_view k_swapKey = "000800:Patch.esp";
constexpr std::string_view k_miscKey = "000801:Patch.esp";

struct Cleanup {
    std::filesystem::path root;
    ~Cleanup() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

Bytes zbytes(std::string_view text) {
    Bytes bytes;
    for (const auto ch : text) bytes.push_back(std::byte{static_cast<unsigned char>(ch)});
    bytes.push_back(std::byte{0});
    return bytes;
}

Bytes f32Bytes(float value) {
    fo4::test::ByteWriter out;
    out.f32(value);
    return out.bytes;
}

Bytes pluginBytes(const Pieces& swap) {
    fo4::test::ByteWriter out;
    const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0, 131);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(2);
    hedr.u32(0x802);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);
    const auto swapGroup = fo4::test::begin_group(out, "MSWP", 0);
    const auto swapRecord = fo4::test::begin_record(out, "MSWP", 0, 0x00000800, 131);
    for (const auto& [name, data] : swap) fo4::test::write_subrecord(out, name, data);
    fo4::test::end_record(out, swapRecord);
    fo4::test::end_group(out, swapGroup);
    const auto miscGroup = fo4::test::begin_group(out, "MISC", 0);
    const auto miscRecord = fo4::test::begin_record(out, "MISC", 0, 0x00000801, 131);
    fo4::test::end_record(out, miscRecord);
    fo4::test::end_group(out, miscGroup);
    return out.bytes;
}

std::filesystem::path writePlugin(const std::filesystem::path& root, const Pieces& swap) {
    const auto path = root / "Patch.esp";
    std::filesystem::create_directories(root);
    const auto bytes = pluginBytes(swap);
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    REQUIRE(stream.good());
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(stream.good());
    return path;
}

void load(fo4ide::plugin::RadiclePluginBackend& backend, const std::filesystem::path& path) {
    const auto result = backend.invoke(
        "environment.LoadMo2",
        nlohmann::json{{"plugins", nlohmann::json::array({{{"name", "Patch.esp"},
                                                            {"path", path.string()},
                                                            {"source", "MaterialSwapTest"},
                                                            {"resolved", true}}})}});
    REQUIRE(result.has_value());
}

std::vector<std::string> signaturesOf(const std::filesystem::path& path) {
    const auto plugin = fo4::read_plugin_file(path);
    const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(k_swapKey));
    REQUIRE(record != nullptr);
    std::vector<std::string> out;
    for (const auto& subrecord : record->subrecords) out.push_back(subrecord.signature.to_string());
    return out;
}

std::string errorType(const fo4ide::Result<nlohmann::json>& result) {
    REQUIRE_FALSE(result.has_value());
    return result.error().type;
}

Pieces oldSwap() {
    return {{"EDID", zbytes("TestSwap")}, {"FNAM", zbytes("Props")},
            {"BNAM", zbytes("Props\\Box.BGSM")}, {"SNAM", zbytes("Props\\BoxRust.BGSM")}, {"CNAM", f32Bytes(0.5f)},
            {"BNAM", zbytes("Props\\Lid.BGSM")}};
}

}  // namespace

// Detects: get_material_swap must group each substitution's members and set_material_swap must replace the list and reach disk only through save.
TEST_CASE("Native material swap reads substitutions and replaces them with a saved round trip") {
    const auto root = std::filesystem::temp_directory_path() / ("fo4ide_material_swap_" + fo4ide_test::uniqueTempName());
    Cleanup cleanup{root};
    const auto path = writePlugin(root, oldSwap());
    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);
    fo4ide::plugin::IPluginBackend& typed = backend;

    const auto read = typed.getMaterialSwap(nlohmann::json::array({"", std::string(k_swapKey)}));
    REQUIRE(read.has_value());
    CHECK((*read)["treeFolder"] == "Props");
    REQUIRE((*read)["substitutions"].size() == 2);
    CHECK((*read)["substitutions"][0]["replacement"] == "Props\\BoxRust.BGSM");
    CHECK((*read)["substitutions"][0]["colorRemappingIndex"] == 0.5);
    CHECK((*read)["substitutions"][1]["replacement"].is_null());
    CHECK((*read)["substitutions"][1]["colorRemappingIndex"].is_null());

    const nlohmann::json swap{{"treeFolder", nullptr},
                              {"substitutions", nlohmann::json::array({{{"original", "Props\\Crate.BGSM"},
                                                                         {"replacement", "Props\\CrateGreen.BGSM"},
                                                                         {"colorRemappingIndex", 2}}})}};
    const auto written = typed.setMaterialSwap(nlohmann::json::array({"Patch.esp", std::string(k_swapKey), swap.dump()}));
    REQUIRE(written.has_value());
    CHECK(signaturesOf(path) == std::vector<std::string>{"EDID", "FNAM", "BNAM", "SNAM", "CNAM", "BNAM"});
    REQUIRE(backend.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    CHECK(signaturesOf(path) == std::vector<std::string>{"EDID", "BNAM", "SNAM", "CNAM"});

    const auto reread = typed.getMaterialSwap(nlohmann::json::array({"Patch.esp", std::string(k_swapKey)}));
    REQUIRE(reread.has_value());
    CHECK((*reread)["treeFolder"].is_null());
    CHECK((*reread)["substitutions"][0]["original"] == "Props\\Crate.BGSM");
    CHECK((*reread)["substitutions"][0]["colorRemappingIndex"] == 2.0);
}

// Detects: duplicate originals, a missing original and other record types must be refused by name without a change.
TEST_CASE("Native material swap refuses bad input and other record types") {
    const auto root = std::filesystem::temp_directory_path() / ("fo4ide_material_swap_" + fo4ide_test::uniqueTempName());
    Cleanup cleanup{root};
    const auto path = writePlugin(root, oldSwap());
    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);
    fo4ide::plugin::IPluginBackend& typed = backend;
    const auto set = [&](std::string_view key, const nlohmann::json& swap) {
        return typed.setMaterialSwap(nlohmann::json::array({"Patch.esp", std::string(key), swap}));
    };
    const auto entry = [](const char* original) { return nlohmann::json{{"original", original}}; };

    CHECK(errorType(set(k_swapKey, {{"substitutions", nlohmann::json::array({entry("A.bgsm"), entry("a.BGSM")})}})) ==
          "MaterialSwapDuplicate");
    CHECK(errorType(set(k_swapKey, {{"substitutions", nlohmann::json::array({entry("")})}})) == "InvalidMaterialSwap");
    CHECK(errorType(set(k_swapKey, {{"substitutions", nlohmann::json::array({{{"original", "a"}, {"colorRemappingIndex", "x"}}})}})) ==
          "InvalidMaterialSwap");
    CHECK(errorType(set(k_swapKey, nlohmann::json::array())) == "InvalidMaterialSwap");
    CHECK(errorType(set(k_miscKey, {{"substitutions", nlohmann::json::array()}})) == "WrongRecordType");
    CHECK(errorType(typed.getMaterialSwap(nlohmann::json::array({"Patch.esp", std::string(k_miscKey)}))) == "WrongRecordType");
    CHECK(signaturesOf(path) == std::vector<std::string>{"EDID", "FNAM", "BNAM", "SNAM", "CNAM", "BNAM"});
}
