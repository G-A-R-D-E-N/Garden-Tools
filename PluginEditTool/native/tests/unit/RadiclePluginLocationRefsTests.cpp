#include "../helpers/TempRoot.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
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

struct Cleanup {
    std::filesystem::path root;
    ~Cleanup() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

std::string labelOf(std::uint32_t value) {
    std::string out;
    for (std::size_t shift = 0; shift < 32; shift += 8) out.push_back(static_cast<char>((value >> shift) & 0xFFu));
    return out;
}

Bytes words(std::initializer_list<std::uint32_t> values) {
    fo4::test::ByteWriter out;
    for (const auto value : values) out.u32(value);
    return out.bytes;
}

Bytes text(std::string_view value) {
    fo4::test::ByteWriter out;
    out.raw(value);
    out.u8(0);
    return out.bytes;
}

void record(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t flags, std::uint32_t id,
            const std::vector<std::pair<std::string_view, Bytes>>& subs) {
    const auto at = fo4::test::begin_record(out, signature, flags, id, 131);
    for (const auto& [name, data] : subs) fo4::test::write_subrecord(out, name, data);
    fo4::test::end_record(out, at);
}

Bytes locationPlugin() {
    fo4::test::ByteWriter out;
    const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0, 131);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(4);
    hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);

    const auto stat = fo4::test::begin_group(out, "STAT", 0);
    record(out, "STAT", 0, 0x801, {{"EDID", text("Rock")}});
    fo4::test::end_group(out, stat);
    const auto lctn = fo4::test::begin_group(out, "LCTN", 0);
    record(out, "LCTN", 0, 0x800, {{"EDID", text("Home")}, {"FULL", text("Home")}});
    fo4::test::end_group(out, lctn);

    const auto cells = fo4::test::begin_group(out, "CELL", 0);
    const auto block = fo4::test::begin_group(out, labelOf(0), 2);
    const auto sub = fo4::test::begin_group(out, labelOf(0), 3);
    record(out, "CELL", 0, 0x810, {{"EDID", text("Cell")}, {"XLCN", words({0x800})}});
    const auto children = fo4::test::begin_group(out, labelOf(0x810), 6);
    const auto persistent = fo4::test::begin_group(out, labelOf(0x810), 8);
    record(out, "REFR", 0x400, 0x820, {{"NAME", words({0x801})}, {"DATA", Bytes(24)}});
    fo4::test::end_group(out, persistent);
    fo4::test::end_group(out, children);
    fo4::test::end_group(out, sub);
    fo4::test::end_group(out, block);
    fo4::test::end_group(out, cells);
    return out.bytes;
}

}  // namespace

// Detects: the backend method must rebuild ACPR from the plugin's own persistent refs and stage it for save.
TEST_CASE("Native RebuildLocationRefs lists a persistent ref in its cell's location and saves it") {
    const auto root = std::filesystem::temp_directory_path() / ("fo4ide_location_" + fo4ide_test::uniqueTempName());
    std::filesystem::create_directories(root);
    Cleanup cleanup{root};
    const auto path = root / "Patch.esp";
    const auto bytes = locationPlugin();
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2",
        nlohmann::json{{"plugins", nlohmann::json::array({{{"name", "Patch.esp"}, {"path", path.string()},
            {"source", "LocationTest"}, {"resolved", true}}})}}).has_value());
    fo4ide::plugin::IPluginBackend& plugin = backend;

    const auto rebuilt = plugin.rebuildLocationRefs(nlohmann::json::array({"Patch.esp"}));
    REQUIRE(rebuilt.has_value());
    CHECK((*rebuilt)["locations"] == nlohmann::json::array({"000800:Patch.esp"}));
    CHECK((*rebuilt)["persistent"] == 1);
    CHECK((*rebuilt)["overridesCreated"] == 0);

    const auto again = plugin.rebuildLocationRefs(nlohmann::json::array({"Patch.esp"}));
    REQUIRE(again.has_value());
    CHECK((*again)["locations"].empty());

    REQUIRE(backend.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto saved = fo4::read_plugin_file(path);
    const auto* home = fo4::find_record(saved, fo4::FormKey::parse("000800:Patch.esp"));
    REQUIRE(home != nullptr);
    std::vector<std::string> order;
    Bytes acpr;
    for (const auto& subrecord : home->subrecords) {
        order.push_back(subrecord.signature.to_string());
        if (subrecord.signature.to_string() == "ACPR") acpr = subrecord.data;
    }
    CHECK(order == std::vector<std::string>{"EDID", "ACPR", "FULL"});
    REQUIRE(acpr.size() == 12);
    std::uint32_t ref = 0;
    std::uint32_t cell = 0;
    std::memcpy(&ref, acpr.data(), 4);
    std::memcpy(&cell, acpr.data() + 4, 4);
    CHECK(ref == 0x820u);
    CHECK(cell == 0x810u);

    const auto missing = plugin.rebuildLocationRefs(nlohmann::json::array({"Other.esp"}));
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().type == "PluginNotLoaded");
}
