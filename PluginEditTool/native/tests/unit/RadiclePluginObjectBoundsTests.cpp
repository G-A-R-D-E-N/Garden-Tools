#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4/plugin_core/reader.hpp>
#include <fo4ide/app/ServiceTargets.hpp>
#include <fo4ide/assets/NifService.hpp>
#include <fo4ide/assets/TextureResolver.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "../helpers/NifFixture.hpp"
#include "../helpers/ServiceTargetFakes.hpp"
#include "plugin_bytes.hpp"

namespace {

using Bytes = std::vector<std::byte>;
using Pieces = std::vector<std::pair<std::string, Bytes>>;
using fo4ide::app::test::Cleanup;
using fo4ide::app::test::FakePlatform;

struct TestRecord {
    std::string signature;
    std::uint32_t id;
    Pieces pieces;
};

Bytes zbytes(std::string_view text) {
    Bytes bytes;
    for (const auto ch : text) bytes.push_back(std::byte{static_cast<unsigned char>(ch)});
    bytes.push_back(std::byte{0});
    return bytes;
}

Bytes boundsBytes(std::array<std::int16_t, 6> values) {
    fo4::test::ByteWriter out;
    for (const auto value : values) out.u16(static_cast<std::uint16_t>(value));
    return out.bytes;
}

Bytes pluginBytes(const std::vector<TestRecord>& records) {
    fo4::test::ByteWriter out;
    const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0, 131);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(static_cast<std::uint32_t>(records.size()));
    hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);
    for (std::size_t at = 0; at < records.size();) {
        const auto group = fo4::test::begin_group(out, records[at].signature, 0);
        const auto signature = records[at].signature;
        for (; at < records.size() && records[at].signature == signature; ++at) {
            const auto record = fo4::test::begin_record(out, signature, 0, records[at].id, 131);
            for (const auto& [name, data] : records[at].pieces) fo4::test::write_subrecord(out, name, data);
            fo4::test::end_record(out, record);
        }
        fo4::test::end_group(out, group);
    }
    return out.bytes;
}

void load(fo4ide::plugin::RadiclePluginBackend& backend, const std::filesystem::path& path) {
    const auto result = backend.invoke(
        "environment.LoadMo2",
        nlohmann::json{{"plugins", nlohmann::json::array({{{"name", "Patch.esp"},
                                                            {"path", path.string()},
                                                            {"source", "BoundsTest"},
                                                            {"resolved", true}}})}});
    REQUIRE(result.has_value());
}

const fo4::Record& recordIn(const fo4::Plugin& plugin, std::string_view key) {
    const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
    REQUIRE(record != nullptr);
    return *record;
}

std::vector<std::string> signaturesOf(const fo4::Record& record) {
    std::vector<std::string> out;
    for (const auto& subrecord : record.subrecords) out.push_back(subrecord.signature.to_string());
    return out;
}

Bytes payloadOf(const fo4::Record& record, std::string_view signature) {
    for (const auto& subrecord : record.subrecords) {
        if (subrecord.signature.to_string() == signature) return subrecord.data;
    }
    return {};
}

}  // namespace

// Invariant: this test must fail when bounds are not measured from the model, when an unchanged or unresolvable record is written, or when a missing OBND is not inserted after EDID.
TEST_CASE("RecalculateObjectBounds previews, applies and saves model bounds") {
    const auto root = fo4ide::app::test::tempRoot();
    Cleanup cleanup{root};
    const auto pluginPath = root / "Patch.esp";
    fo4ide::test::writeBytes(root / "meshes" / "test" / "tri.nif",
                             fo4ide::test::nifFile({{"BSTriShape", fo4ide::test::triangleShapeBlock(0xFFFFFFFFU)}}, {"Tri"}));
    const std::array<std::int16_t, 6> expected{0, 0, 0, 1, 1, 0};
    fo4ide::test::writeBytes(pluginPath, pluginBytes({
        {"MISC", 0x901, {{"EDID", zbytes("Thing")}, {"MODL", zbytes("test\\tri.nif")}}},
        {"MISC", 0x903, {{"EDID", zbytes("Same")}, {"OBND", boundsBytes(expected)}, {"MODL", zbytes("Test\\Tri.nif")}}},
        {"STAT", 0x900, {{"EDID", zbytes("Rock")}, {"OBND", boundsBytes({0, 0, 0, 0, 0, 0})}, {"MODL", zbytes("test\\tri.nif")}}},
        {"STAT", 0x902, {{"EDID", zbytes("Gone")}, {"OBND", boundsBytes({0, 0, 0, 0, 0, 0})}, {"MODL", zbytes("test\\missing.nif")}}},
        {"GLOB", 0x904, {{"EDID", zbytes("Global")}, {"FNAM", Bytes{std::byte{'f'}}}}},
    }));

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, pluginPath);
    FakePlatform platform;
    fo4ide::assets::NifService service;
    fo4ide::assets::TextureResolver textures(root / "cache");
    fo4ide::app::NifTarget target(service, textures, platform, backend);

    const auto preview = target.invoke("RecalculateObjectBounds", nlohmann::json::array({"Patch.esp", ""}));
    REQUIRE(preview.has_value());
    CHECK(preview->at("applied") == false);
    CHECK(preview->at("changedCount") == 2);
    CHECK(preview->at("unchanged") == 1);
    CHECK(preview->at("skippedCount") == 1);
    REQUIRE(preview->at("changed").size() == 2);
    CHECK(preview->at("changed")[0].at("after") == nlohmann::json::array({0, 0, 0, 1, 1, 0}));
    CHECK(preview->at("skipped")[0].at("formKey") == "000902:Patch.esp");
    CHECK(preview->at("skipped")[0].at("reason").get<std::string>().find("not found") != std::string::npos);

    const auto applied = target.invoke("RecalculateObjectBounds", nlohmann::json::array({"Patch.esp", "", true}));
    REQUIRE(applied.has_value());
    CHECK(applied->at("applied") == true);
    CHECK(applied->at("written") == 2);
    REQUIRE(backend.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());

    const auto saved = fo4::read_plugin_file(pluginPath);
    CHECK(payloadOf(recordIn(saved, "000900:Patch.esp"), "OBND") == boundsBytes(expected));
    CHECK(signaturesOf(recordIn(saved, "000901:Patch.esp")) == std::vector<std::string>{"EDID", "OBND", "MODL"});
    CHECK(payloadOf(recordIn(saved, "000901:Patch.esp"), "OBND") == boundsBytes(expected));
    CHECK(payloadOf(recordIn(saved, "000902:Patch.esp"), "OBND") == boundsBytes({0, 0, 0, 0, 0, 0}));
}

TEST_CASE("Object bounds ops name skipped records and refuse bad bounds") {
    const auto root = fo4ide::app::test::tempRoot();
    Cleanup cleanup{root};
    const auto pluginPath = root / "Patch.esp";
    fo4ide::test::writeBytes(pluginPath, pluginBytes({
        {"MISC", 0x900, {{"EDID", zbytes("NoModel")}}},
        {"GLOB", 0x901, {{"EDID", zbytes("Global")}, {"FNAM", Bytes{std::byte{'f'}}}}},
    }));
    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, pluginPath);

    const auto targets = backend.invoke("backend.GetObjectBoundsTargets",
        nlohmann::json::array({"Patch.esp", R"(["000900:Patch.esp","000901:Patch.esp","000902:Patch.esp"])"}));
    REQUIRE(targets.has_value());
    CHECK(targets->at("targets").empty());
    REQUIRE(targets->at("skipped").size() == 3);
    CHECK(targets->at("skipped")[0].at("reason") == "The record names no model");
    CHECK(targets->at("skipped")[1].at("reason") == "GLOB records have no object bounds");
    CHECK(targets->at("skipped")[2].at("reason") == "The record is not in this plugin");

    const auto inverted = backend.invoke("backend.SetObjectBounds",
        nlohmann::json::array({"Patch.esp", nlohmann::json::array({{{"formKey", "000900:Patch.esp"}, {"bounds", {1, 0, 0, 0, 0, 0}}}})}));
    REQUIRE_FALSE(inverted.has_value());
    CHECK(inverted.error().type == "InvalidObjectBounds");
    const auto wrongType = backend.invoke("backend.SetObjectBounds",
        nlohmann::json::array({"Patch.esp", nlohmann::json::array({{{"formKey", "000901:Patch.esp"}, {"bounds", {0, 0, 0, 1, 1, 1}}}})}));
    REQUIRE_FALSE(wrongType.has_value());
    CHECK(wrongType.error().type == "WrongRecordType");
    const auto written = backend.invoke("backend.SetObjectBounds",
        nlohmann::json::array({"Patch.esp", nlohmann::json::array({{{"formKey", "000900:Patch.esp"}, {"bounds", {-1, -2, -3, 1, 2, 3}}}})}));
    REQUIRE(written.has_value());
    CHECK(written->at("written") == 1);
}
