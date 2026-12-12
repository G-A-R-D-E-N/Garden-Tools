#include <algorithm>
#include <string_view>
#include <iterator>
#include <fstream>
#include <cstring>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4ide/app/ServiceTargets.hpp>
#include <fo4ide/assets/NifService.hpp>
#include <fo4ide/assets/TextureResolver.hpp>
#include <fo4ide/plugin/IPluginBackend.hpp>

#include "../helpers/NifFixture.hpp"
#include "../helpers/ServiceTargetFakes.hpp"
#include "nif_fixture.hpp"

using namespace fo4ide::app::test;

namespace {

void writeLoose(const std::filesystem::path& path, std::string_view text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream << text;
}

nlohmann::json skinToolReply(fo4ide::app::NifTarget& target, const std::filesystem::path& nif, const char* op,
                             const nlohmann::json& body, std::string_view expectedSource = {}) {
    auto answered = target.invoke("SkinToolOp", nlohmann::json::array(
        {nif.string(), std::string(), op, body.dump(), false, std::string(expectedSource)}));
    REQUIRE(answered.has_value());
    return nlohmann::json::parse(answered->get<std::string>());
}

bool near(double value, double wanted, double tolerance) {
    return std::fabs(value - wanted) <= tolerance;
}

std::vector<std::byte> bytesOf(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    std::vector<std::byte> bytes(text.size());
    std::memcpy(bytes.data(), text.data(), text.size());
    return bytes;
}

}  // namespace


namespace {

using OsdOffsets = std::vector<std::pair<std::uint16_t, std::array<float, 3>>>;

std::string osdBytes(const std::vector<std::pair<std::string, OsdOffsets>>& sets, std::uint32_t version = 1) {
    std::string out("\0DSO", 4);
    const auto put = [&out](const auto& value) { out.append(reinterpret_cast<const char*>(&value), sizeof(value)); };
    put(version);
    put(static_cast<std::uint32_t>(sets.size()));
    for (const auto& [name, offsets] : sets) {
        put(static_cast<std::uint8_t>(name.size()));
        out += name;
        put(static_cast<std::uint16_t>(offsets.size()));
        for (const auto& [vertex, delta] : offsets) {
            put(vertex);
            for (const float component : delta) put(component);
        }
    }
    return out;
}

// Invariant: the vertices are (0,0,0) (1,0,0) (0,1,0) (1,1,0), so a moved vertex index is read off its position.
std::vector<std::byte> osdShapeNif() {
    nif_fixture::Writer writer;
    for (const auto& point : {std::array<float, 3>{0.0f, 0.0f, 0.0f}, std::array<float, 3>{1.0f, 0.0f, 0.0f},
                              std::array<float, 3>{0.0f, 1.0f, 0.0f}, std::array<float, 3>{1.0f, 1.0f, 0.0f}}) {
        for (const float value : point) writer.f32(value);
        writer.f32(0.0f);
    }
    const std::vector<nif_fixture::Block> blocks{
        nif_fixture::node_block("NiNode", 0, fo4::nif::Transform{}, {1}),
        nif_fixture::shape_block("BSTriShape", 1, fo4::nif::Transform{}, nif_fixture::k_full, 16, -1, -1, -1,
                                 writer.bytes(), {0, 1, 2, 2, 1, 3})};
    return nif_fixture::build_nif({"root", "body"}, blocks, {0});
}

std::vector<float> osdShapeVerts(const std::filesystem::path& nif) {
    return fo4::nif::read_shape(fo4::nif::read_nif(bytesOf(nif)), 1).verts;
}

const OsdOffsets kBreastOffsets{{std::uint16_t{3}, {0.5f, 0.0f, 0.25f}}};
const OsdOffsets kOtherOffsets{{std::uint16_t{0}, {9.0f, 9.0f, 9.0f}}};

constexpr std::string_view kSampleOsp =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
    "<SliderSetInfo version=\"1\"><SliderSet name=\"Body\"><DataFolder>F</DataFolder><SourceFile>Body.nif</SourceFile>"
    "<OutputPath>meshes\\armor</OutputPath><OutputFile>Body</OutputFile>"
    "<Shape target=\"Cuirass\">body</Shape><Shape target=\"Other\">other</Shape>"
    "<Slider name=\"Breasts\" small=\"0\" big=\"100\">"
    "<Data name=\"OtherB\" target=\"Other\" local=\"true\">Body.osd\\Other</Data>"
    "<Data name=\"Breasts\" target=\"Cuirass\" local=\"true\">Body.osd\\Breasts</Data></Slider>"
    "<Slider name=\"OtherOnly\"><Data name=\"OtherB\" target=\"Other\" local=\"true\">Body.osd\\Other</Data></Slider>"
    "<Slider name=\"Flipped\" invert=\"true\"><Data name=\"Flip\" target=\"Cuirass\" local=\"true\">Body.osd\\Breasts</Data></Slider>"
    "</SliderSet></SliderSetInfo>";

}  // namespace

TEST_CASE("NifTarget SkinToolOp osd_apply moves the listed vertex by delta times weight and saves the shape") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto nif = root / "body.nif";
    const auto osd = root / "Body.osd";
    fo4ide::test::writeBytes(nif, osdShapeNif());
    writeLoose(osd, osdBytes({{"Breasts", kBreastOffsets}, {"Other", kOtherOffsets}}));
    FakePlatform platform;
    fo4ide::assets::NifService service;
    fo4ide::assets::TextureResolver textures;
    fo4ide::plugin::NullPluginBackend plugins;
    fo4ide::app::NifTarget target(service, textures, platform, plugins);

    const auto reply = skinToolReply(target, nif, "osd_apply",
        {{"block", 1}, {"osd_path", osd.string()}, {"data_set", "Breasts"}, {"weight", 0.5}});
    REQUIRE_FALSE(reply.contains("error"));
    // Must catch a save that does not reach the file the editor sent, or a moved count that is not the changed vertices.
    CHECK(reply.at("saved").get<std::string>() == nif.string());
    CHECK(reply.at("moved").get<int>() == 1);
    CHECK(reply.at("data_set").get<std::string>() == "Breasts");
    const auto verts = osdShapeVerts(nif);
    REQUIRE(verts.size() == 12);
    // Must catch an offset written without the weight (1.5 instead of 1.25) or onto the wrong vertex.
    CHECK(near(verts[9], 1.25, 1e-5));
    CHECK(near(verts[10], 1.0, 1e-5));
    CHECK(near(verts[11], 0.125, 1e-5));
    // Must catch a data set other than the named one being applied (the Other set would move vertex 0 by 4.5).
    CHECK(near(verts[0], 0.0, 1e-5));
    CHECK(near(verts[3], 1.0, 1e-5));
    CHECK(near(verts[7], 1.0, 1e-5));
}

TEST_CASE("NifTarget SkinToolOp osd_apply writes nothing for weight 0 and refuses bad input") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto nif = root / "body.nif";
    const auto osd = root / "Body.osd";
    fo4ide::test::writeBytes(nif, osdShapeNif());
    writeLoose(osd, osdBytes({{"Breasts", kBreastOffsets}, {"Past", {{std::uint16_t{9}, {1.0f, 0.0f, 0.0f}}}}}));
    const auto before = bytesOf(nif);
    FakePlatform platform;
    fo4ide::assets::NifService service;
    fo4ide::assets::TextureResolver textures;
    fo4ide::plugin::NullPluginBackend plugins;
    fo4ide::app::NifTarget target(service, textures, platform, plugins);

    const nlohmann::json good = {{"block", 1}, {"osd_path", osd.string()}, {"data_set", "Breasts"}, {"weight", 1.0}};
    auto zero = good;
    zero["weight"] = 0.0;
    const auto idle = skinToolReply(target, nif, "osd_apply", zero);
    REQUIRE_FALSE(idle.contains("error"));
    // Must catch a weight 0 apply that still rewrites the NIF or answers a saved path.
    CHECK(idle.at("moved").get<int>() == 0);
    CHECK(idle.at("saved").get<std::string>().empty());
    CHECK(bytesOf(nif) == before);

    const auto refused = [&](const char* label, const nlohmann::json& body, std::string_view expectedSource = {}) {
        const auto answer = skinToolReply(target, nif, "osd_apply", body, expectedSource);
        INFO(label);
        CHECK(answer.contains("error"));
        CHECK(bytesOf(nif) == before);
        return answer;
    };
    auto negative = good;
    negative["weight"] = -0.1;
    // Must catch a weight below 0 reaching the library, which would push vertices the other way.
    refused("negative weight", negative);
    auto high = good;
    high["weight"] = 1.5;
    // Must catch a weight above 1 over-driving a slider.
    refused("weight above one", high);
    auto text = good;
    text["weight"] = "0.5";
    // Must catch a string weight being coerced to a number.
    refused("string weight", text);
    auto missing = good;
    missing.erase("weight");
    // Must catch a missing weight defaulting to a full-strength apply.
    refused("missing weight", missing);
    auto past = good;
    past["data_set"] = "Past";
    // Must catch an offset past the last vertex being written or half applied.
    refused("vertex past the shape", past);
    auto unknown = good;
    unknown["data_set"] = "Nope";
    const auto unknownAnswer = refused("unknown data set", unknown);
    // Must catch an unknown data set falling back to another set instead of naming the missing one.
    CHECK(unknownAnswer.at("error").get<std::string>().find("Nope") != std::string::npos);
    auto both = good;
    both["slider"] = "Breasts";
    // Must catch both selectors being accepted with one silently winning.
    refused("data_set and slider", both);
    auto neither = good;
    neither.erase("data_set");
    // Must catch no selector at all applying something.
    refused("no selector", neither);
    auto gone = good;
    gone["osd_path"] = (root / "missing.osd").string();
    // Must catch an unreadable .osd being treated as an empty one.
    refused("missing osd file", gone);
    auto wrongBlock = good;
    wrongBlock["block"] = 0;
    // Must catch a non-shape block (the root node) being accepted.
    refused("node block", wrongBlock);
    auto noShape = good;
    noShape["block"] = 99;
    // Must catch a block index past the file being accepted.
    refused("block past the file", noShape);
    const auto stale = refused("stale source", good, "0000");
    // Must catch a stale expectedSource no longer stopping a slider save.
    CHECK(stale.at("error").get<std::string>().find("changed on disk") != std::string::npos);

    const auto whole = osdBytes({{"Breasts", kBreastOffsets}});
    writeLoose(osd, std::string_view(whole).substr(0, whole.size() - 3));
    // Must catch a truncated .osd being applied as far as it parses.
    refused("truncated osd", good);
}

TEST_CASE("NifTarget SkinToolOp osp_read and osd_read list sliders and data sets and osd_apply resolves a slider through the shape name") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto nif = root / "body.nif";
    const auto osd = root / "Body.osd";
    const auto osp = root / "Body.osp";
    fo4ide::test::writeBytes(nif, osdShapeNif());
    writeLoose(osd, osdBytes({{"Breasts", kBreastOffsets}, {"Other", kOtherOffsets}}));
    writeLoose(osp, kSampleOsp);
    FakePlatform platform;
    fo4ide::assets::NifService service;
    fo4ide::assets::TextureResolver textures;
    fo4ide::plugin::NullPluginBackend plugins;
    fo4ide::app::NifTarget target(service, textures, platform, plugins);

    const auto listing = skinToolReply(target, std::filesystem::path(), "osp_read", nlohmann::json::object({{"path", osp.string()}}));
    REQUIRE_FALSE(listing.contains("error"));
    const auto& set = listing.at("sets").at(0);
    // Must catch the listing losing the set, its shapes, the sliders, their flags or their data entries.
    CHECK(set.at("name").get<std::string>() == "Body");
    CHECK(set.at("shapes").size() == 2);
    REQUIRE(set.at("sliders").size() == 3);
    CHECK(set.at("sliders").at(0).at("name").get<std::string>() == "Breasts");
    CHECK(set.at("sliders").at(0).at("data").size() == 2);
    CHECK(set.at("sliders").at(0).at("data").at(1).at("name_in_file").get<std::string>() == "Breasts");
    CHECK(set.at("sliders").at(0).at("data").at(1).at("file").get<std::string>() == "Body.osd");
    CHECK(set.at("sliders").at(2).at("invert").get<bool>());
    CHECK_FALSE(set.at("sliders").at(0).at("invert").get<bool>());

    const auto sets = skinToolReply(target, std::filesystem::path(), "osd_read", nlohmann::json::object({{"path", osd.string()}}));
    REQUIRE_FALSE(sets.contains("error"));
    // Must catch the data set names or offset counts being dropped from the .osd listing.
    REQUIRE(sets.at("sets").size() == 2);
    CHECK(sets.at("sets").at(0).at("name").get<std::string>() == "Breasts");
    CHECK(sets.at("sets").at(0).at("offsets").get<int>() == 1);
    // Must catch a listing that parses the wrong format or an unreadable file and answers success instead of an error.
    CHECK(skinToolReply(target, std::filesystem::path(), "osp_read", nlohmann::json::object({{"path", osd.string()}})).contains("error"));
    CHECK(skinToolReply(target, std::filesystem::path(), "osd_read", nlohmann::json::object({{"path", osp.string()}})).contains("error"));
    CHECK(skinToolReply(target, std::filesystem::path(), "osd_read", nlohmann::json::object({{"path", (root / "no.osd").string()}})).contains("error"));

    const auto applied = skinToolReply(target, nif, "osd_apply",
        {{"block", 1}, {"osd_path", osd.string()}, {"osp_path", osp.string()}, {"slider", "Breasts"}, {"weight", 1.0}});
    REQUIRE_FALSE(applied.contains("error"));
    const auto verts = osdShapeVerts(nif);
    // Must catch the first data entry being taken without matching the shape target (vertex 0 would move by 9).
    CHECK(near(verts[0], 0.0, 1e-5));
    CHECK(applied.at("data_set").get<std::string>() == "Breasts");
    CHECK(near(verts[9], 1.5, 1e-5));
    CHECK(near(verts[11], 0.25, 1e-5));

    fo4ide::test::writeBytes(nif, osdShapeNif());
    const auto restored = bytesOf(nif);
    const auto refusedSlider = [&](const char* slider) {
        const auto answer = skinToolReply(target, nif, "osd_apply",
            {{"block", 1}, {"osd_path", osd.string()}, {"osp_path", osp.string()}, {"slider", slider}, {"weight", 1.0}});
        INFO(slider);
        CHECK(answer.contains("error"));
        CHECK(bytesOf(nif) == restored);
        return answer;
    };
    const auto flipped = refusedSlider("Flipped");
    // Must catch an invert slider being added as a plain position offset.
    CHECK(flipped.at("error").get<std::string>().find("invert") != std::string::npos);
    const auto otherOnly = refusedSlider("OtherOnly");
    // Must catch a slider with no data for this shape applying another shape data.
    const auto otherErr = otherOnly.at("error").get<std::string>();
    CHECK(otherErr.find("body") != std::string::npos);
    // Must catch an unknown slider name applying anything.
    refusedSlider("Nope");
}

namespace {

nlohmann::json sliderReply(fo4ide::app::NifTarget& target, const char* method, const nlohmann::json& args) {
    auto answered = target.invoke(method, args);
    REQUIRE(answered.has_value());
    return nlohmann::json::parse(answered->get<std::string>());
}

nlohmann::json sliderApplyArgs(const std::filesystem::path& nif, const std::filesystem::path& out,
                               const std::filesystem::path& osp, const std::filesystem::path& osd,
                               const nlohmann::json& sliders, bool dryRun = false, bool overwrite = false,
                               const std::string& expectedSource = {}) {
    return nlohmann::json::array({nif.string(), out.string(), osp.string(), osd.string(), "", "", sliders, dryRun,
                                  overwrite, expectedSource});
}

// Invariant: a flat plane through (-10,-10,0) (10,-10,0) (0,10,0) named "body", so the shape name matches kSampleOsp.
std::vector<std::byte> sliderPlaneNif() {
    nif_fixture::Writer writer;
    for (const auto& point : {std::array<float, 3>{-10.0f, -10.0f, 0.0f}, std::array<float, 3>{10.0f, -10.0f, 0.0f},
                              std::array<float, 3>{0.0f, 10.0f, 0.0f}}) {
        for (const float value : point) writer.f32(value);
        writer.f32(0.0f);
    }
    const std::vector<nif_fixture::Block> blocks{
        nif_fixture::node_block("NiNode", 0, fo4::nif::Transform{}, {1}),
        nif_fixture::shape_block("BSTriShape", 1, fo4::nif::Transform{}, nif_fixture::k_full, 16, -1, -1, -1,
                                 writer.bytes(), {0, 1, 2})};
    return nif_fixture::build_nif({"root", "body"}, blocks, {0});
}

}  // namespace

TEST_CASE("NifTarget SliderList names the shapes and each slider with the reason one cannot be applied") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto nif = root / "body.nif";
    const auto osd = root / "Body.osd";
    const auto osp = root / "Body.osp";
    fo4ide::test::writeBytes(nif, osdShapeNif());
    writeLoose(osd, osdBytes({{"Breasts", kBreastOffsets}, {"Other", kOtherOffsets}}));
    writeLoose(osp, kSampleOsp);
    FakePlatform platform;
    fo4ide::assets::NifService service;
    fo4ide::assets::TextureResolver textures;
    fo4ide::plugin::NullPluginBackend plugins;
    fo4ide::app::NifTarget target(service, textures, platform, plugins);

    const auto reply = sliderReply(target, "SliderList",
                                   nlohmann::json::array({nif.string(), osp.string(), osd.string(), "", ""}));
    REQUIRE_FALSE(reply.contains("error"));
    // Must catch the shape list losing the block id or name the panel needs to pick shapes.
    REQUIRE(reply.at("shapes").size() == 1);
    CHECK(reply.at("shapes")[0].at("block").get<int>() == 1);
    CHECK(reply.at("shapes")[0].at("name").get<std::string>() == "body");
    CHECK(reply.at("shapes")[0].at("vertices").get<int>() == 4);
    CHECK(reply.at("set").get<std::string>() == "Body");
    std::map<std::string, nlohmann::json> byName;
    for (const auto& slider : reply.at("sliders")) byName[slider.at("name").get<std::string>()] = slider;
    REQUIRE(byName.size() == 3);
    // Must catch a usable slider being listed without the shape it moves.
    CHECK(byName.at("Breasts").at("usable").get<bool>());
    CHECK(byName.at("Breasts").at("shapes") == nlohmann::json::array({"body"}));
    // Must catch a slider with data only for another shape being offered as usable, or an invert slider being refused.
    CHECK_FALSE(byName.at("OtherOnly").at("usable").get<bool>());
    CHECK(byName.at("Flipped").at("usable").get<bool>());
    CHECK(byName.at("Flipped").at("invert").get<bool>());
    CHECK(byName.at("Flipped").at("kind").get<std::string>() == "morph");
    CHECK_FALSE(byName.at("Breasts").at("invert").get<bool>());

    const auto shapesOnly = sliderReply(target, "SliderList", nlohmann::json::array({nif.string(), "", "", "", ""}));
    // Must catch the shape list needing an .osp, which the outfit NIF does not have.
    CHECK(shapesOnly.at("shapes").size() == 1);
    CHECK(shapesOnly.at("sliders").empty());

    const auto multi = root / "Multi.osp";
    writeLoose(multi, "<SliderSetInfo version=\"1\"><SliderSet name=\"A\"><Slider name=\"S1\"/></SliderSet>"
                      "<SliderSet name=\"B\"><Slider name=\"S2\"/></SliderSet></SliderSetInfo>");
    const auto multiReply = sliderReply(target, "SliderList", nlohmann::json::array({nif.string(), multi.string(), "", "", ""}));
    // Must catch the listing failing on a multi-set .osp, leaving the panel no way to pick a set.
    REQUIRE_FALSE(multiReply.contains("error"));
    CHECK(multiReply.at("sets") == nlohmann::json::array({"A", "B"}));
    CHECK(multiReply.at("set").get<std::string>() == "A");
}

TEST_CASE("NifTarget SliderApply writes a new NIF, previews with dry_run and never saves over its source") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto nif = root / "body.nif";
    const auto out = root / "slid.nif";
    const auto osd = root / "Body.osd";
    const auto osp = root / "Body.osp";
    fo4ide::test::writeBytes(nif, osdShapeNif());
    writeLoose(osd, osdBytes({{"Breasts", kBreastOffsets}, {"Other", kOtherOffsets}}));
    writeLoose(osp, kSampleOsp);
    FakePlatform platform;
    fo4ide::assets::NifService service;
    fo4ide::assets::TextureResolver textures;
    fo4ide::plugin::NullPluginBackend plugins;
    fo4ide::app::NifTarget target(service, textures, platform, plugins);
    const auto before = bytesOf(nif);
    const auto sliders = nlohmann::json::array({{{"name", "Breasts"}, {"weight", 0.5}}});

    const auto preview = sliderReply(target, "SliderApply", sliderApplyArgs(nif, std::filesystem::path(), osp, osd, sliders, true));
    REQUIRE_FALSE(preview.contains("error"));
    // Must catch a dry run writing a file, or the preview losing the moved count and the largest move.
    CHECK(preview.at("saved").get<std::string>().empty());
    CHECK_FALSE(std::filesystem::exists(out));
    CHECK(preview.at("moved").get<int>() == 1);
    REQUIRE(preview.at("shapes").size() == 1);
    CHECK(near(preview.at("shapes")[0].at("max_move").get<double>(), std::sqrt(0.25 * 0.25 + 0.125 * 0.125), 1e-5));

    const auto saved = sliderReply(target, "SliderApply", sliderApplyArgs(nif, out, osp, osd, sliders));
    REQUIRE_FALSE(saved.contains("error"));
    // Must catch the slid shape being written over the source, or onto the wrong vertex or without the weight.
    CHECK(saved.at("saved").get<std::string>() == out.string());
    CHECK(bytesOf(nif) == before);
    const auto verts = fo4::nif::read_shape(fo4::nif::read_nif(bytesOf(out)), 1).verts;
    REQUIRE(verts.size() == 12);
    CHECK(near(verts[9], 1.25, 1e-5));
    CHECK(near(verts[11], 0.125, 1e-5));
    CHECK(near(verts[0], 0.0, 1e-5));

    const auto refused = [&](const char* why, const nlohmann::json& args) {
        const auto answer = sliderReply(target, "SliderApply", args);
        INFO(why);
        CHECK(answer.contains("error"));
        CHECK(bytesOf(nif) == before);
        return answer;
    };
    // Must catch an empty out_nif falling back to an in-place save, the way the older skin tools do.
    refused("empty out_nif", sliderApplyArgs(nif, std::filesystem::path(), osp, osd, sliders));
    // Must catch overwrite=true letting the output be the source file.
    const auto self = refused("out is the source", sliderApplyArgs(nif, nif, osp, osd, sliders, false, true));
    CHECK(self.at("type").get<std::string>() == "OutputIsSource");
    // Must catch an existing file being replaced without overwrite.
    refused("existing out", sliderApplyArgs(nif, out, osp, osd, sliders));
    // Must catch a weight outside 0 to 1 and an unknown slider being applied.
    refused("weight", sliderApplyArgs(nif, root / "w.nif", osp, osd, nlohmann::json::array({{{"name", "Breasts"}, {"weight", 2}}})));
    refused("unknown", sliderApplyArgs(nif, root / "u.nif", osp, osd, nlohmann::json::array({{{"name", "Nope"}, {"weight", 1}}})));
    // Must catch a stale expected_source not stopping the save.
    refused("stale source", sliderApplyArgs(nif, root / "s.nif", osp, osd, sliders, false, false, "0000"));
    CHECK_FALSE(std::filesystem::exists(root / "w.nif"));
    CHECK_FALSE(std::filesystem::exists(root / "s.nif"));

    const auto inverted = sliderReply(target, "SliderApply", sliderApplyArgs(nif, root / "i.nif", osp, osd,
        nlohmann::json::array({{{"name", "Flipped"}, {"weight", 0.25}}})));
    REQUIRE_FALSE(inverted.contains("error"));
    const auto flipped = fo4::nif::read_shape(fo4::nif::read_nif(bytesOf(root / "i.nif")), 1).verts;
    // Must catch an invert slider being refused or moving by its weight (0.25) instead of 1 - weight (0.75).
    CHECK(near(flipped[9], 1.375, 1e-5));
    CHECK(near(flipped[11], 0.1875, 1e-5));
}

TEST_CASE("NifTarget slider presets save, list and become weights, and a batch build writes each set under the data folder") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto shapeData = root / "ShapeData";
    const auto nif = shapeData / "F" / "Body.nif";
    const auto osd = shapeData / "F" / "Body.osd";
    const auto osp = root / "SliderSets" / "Body.osp";
    const auto presets = root / "SliderPresets" / "Mine.xml";
    std::filesystem::create_directories(nif.parent_path());
    fo4ide::test::writeBytes(nif, osdShapeNif());
    writeLoose(osd, osdBytes({{"Breasts", kBreastOffsets}, {"Other", kOtherOffsets}}));
    writeLoose(osp, kSampleOsp);
    FakePlatform platform;
    fo4ide::assets::NifService service;
    fo4ide::assets::TextureResolver textures;
    fo4ide::plugin::NullPluginBackend plugins;
    fo4ide::app::NifTarget target(service, textures, platform, plugins);
    const auto savePreset = [&](const char* name, const nlohmann::json& sliders, bool overwrite = false) {
        return sliderReply(target, "SliderSavePreset", nlohmann::json::array({presets.string(), name, "big", "Body", sliders, overwrite}));
    };

    const auto half = savePreset("Half", nlohmann::json::array({{{"name", "Breasts"}, {"weight", 0.5}}, {{"name", "Flipped"}, {"weight", 1}}}));
    REQUIRE_FALSE(half.contains("error"));
    CHECK(half.at("saved").get<std::string>() == presets.string());
    // Must catch a second save with the same name silently replacing the first.
    CHECK(savePreset("Half", nlohmann::json::array()).at("type").get<std::string>() == "PresetExists");
    REQUIRE_FALSE(savePreset("Odd", nlohmann::json::array({{{"name", "Nope"}, {"weight", 0.3}}, {{"name", "OtherOnly"}, {"weight", 0.2}}})).contains("error"));
    const auto listed = sliderReply(target, "SliderPresets", nlohmann::json::array({presets.string()}));
    // Must catch a save that drops the presets already in the file or stores weights instead of percent.
    REQUIRE(listed.at("presets").size() == 2);
    CHECK(listed.at("presets")[0].at("name").get<std::string>() == "Half");
    CHECK(listed.at("presets")[0].at("set").get<std::string>() == "Body");
    CHECK(near(listed.at("presets")[0].at("sliders")[0].at("big").get<double>(), 50.0, 1e-4));

    const auto weightsOf = [&](const char* name) {
        return sliderReply(target, "SliderPresetWeights",
                           nlohmann::json::array({nif.string(), presets.string(), name, "big", osp.string(), osd.string(), "", ""}));
    };
    const auto halfWeights = weightsOf("Half");
    REQUIRE_FALSE(halfWeights.contains("error"));
    std::map<std::string, double> weightByName;
    for (const auto& weight : halfWeights.at("weights")) weightByName[weight.at("name").get<std::string>()] = weight.at("weight").get<double>();
    // Must catch preset percent not becoming 0 to 1 weights for every usable slider.
    CHECK(near(weightByName.at("Breasts"), 0.5, 1e-5));
    CHECK(near(weightByName.at("Flipped"), 1.0, 1e-5));
    const auto odd = weightsOf("Odd");
    // Must catch a preset slider the sources do not know, or one that moves no shape, vanishing without a word.
    CHECK(odd.at("unknown") == nlohmann::json::array({"Nope"}));
    CHECK(odd.at("skipped") == nlohmann::json::array({"OtherOnly"}));
    // Must catch a file with several presets quietly using the first when no name is given.
    CHECK(weightsOf("").contains("error"));

    // Must catch a two-size save losing the low (small) values, or a replaced preset losing its groups.
    REQUIRE_FALSE(sliderReply(target, "SliderSavePreset", nlohmann::json::array({presets.string(), "Two", "big", "Body",
        nlohmann::json::array({{{"name", "Breasts"}, {"weight", 0.8}}}), false,
        nlohmann::json::array({{{"name", "Breasts"}, {"weight", 0.2}}}), nlohmann::json::array({"CBBE", "Mine"})})).contains("error"));
    REQUIRE_FALSE(sliderReply(target, "SliderSavePreset", nlohmann::json::array({presets.string(), "Two", "big", "Body",
        nlohmann::json::array({{{"name", "Breasts"}, {"weight", 0.9}}}), true,
        nlohmann::json::array({{{"name", "Breasts"}, {"weight", 0.3}}})})).contains("error"));
    const auto two = sliderReply(target, "SliderPresets", nlohmann::json::array({presets.string()})).at("presets")[2];
    CHECK(two.at("name").get<std::string>() == "Two");
    CHECK(two.at("groups") == nlohmann::json::array({"CBBE", "Mine"}));
    CHECK(near(two.at("sliders")[0].at("big").get<double>(), 90.0, 1e-4));
    CHECK(near(two.at("sliders")[0].at("small").get<double>(), 30.0, 1e-4));

    const auto categoryDir = root / "SliderCategories";
    writeLoose(categoryDir / "B.xml", "<SliderCategories><Category name=\"Breasts\"><Slider name=\"Push\"/></Category></SliderCategories>");
    writeLoose(categoryDir / "A.xml", "<SliderCategories><Category name=\"Breasts\"><Slider name=\"Breasts\" displayname=\"Size\"/>"
                                      "</Category><Category name=\"Zaps\" defaultHidden=\"true\"/></SliderCategories>");
    writeLoose(categoryDir / "Broken.xml", "<SliderPresets/>");
    const auto categories = sliderReply(target, "SliderCategories", nlohmann::json::array({categoryDir.string()}));
    // Must catch files read out of name order, one bad file failing the folder, or a hidden flag being dropped.
    REQUIRE_FALSE(categories.contains("error"));
    REQUIRE(categories.at("categories").size() == 2);
    CHECK(categories.at("categories")[0].at("sliders")[0].at("display").get<std::string>() == "Size");
    CHECK(categories.at("categories")[0].at("sliders")[1].at("name").get<std::string>() == "Push");
    CHECK(categories.at("categories")[1].at("hidden").get<bool>());
    CHECK(categories.at("failed").size() == 1);
    CHECK(sliderReply(target, "SliderCategories", nlohmann::json::array({(categoryDir / "Broken.xml").string()})).contains("error"));

    const auto data = root / "Data";
    const auto built = data / "meshes" / "armor" / "Body.nif";
    const auto batch = [&](const nlohmann::json& sets, const std::string& preset, bool dryRun) {
        return sliderReply(target, "SliderBatchBuild", nlohmann::json::array({nlohmann::json::array({osp.string()}), sets,
            shapeData.string(), dryRun ? std::string() : data.string(), preset.empty() ? "" : presets.string(), preset, "big", dryRun, false}));
    };
    const auto preview = batch(nlohmann::json::array({"Body", "Missing"}), "", true);
    REQUIRE_FALSE(preview.contains("error"));
    // Must catch a dry run writing, a named set the .osp lacks going unreported, or the .osp defaults not being applied.
    CHECK_FALSE(std::filesystem::exists(built));
    CHECK(preview.at("missing_sets") == nlohmann::json::array({"Missing"}));
    CHECK(preview.at("built").get<int>() == 1);
    CHECK(preview.at("sets")[0].at("moved").get<int>() == 1);

    const auto first = batch(nlohmann::json::array(), "Half", false);
    REQUIRE_FALSE(first.contains("error"));
    CHECK(first.at("built").get<int>() == 1);
    REQUIRE(std::filesystem::exists(built));
    const auto verts = fo4::nif::read_shape(fo4::nif::read_nif(bytesOf(built)), 1).verts;
    // Must catch the preset not reaching the build: Breasts at half and the inverted Flipped at full preset (so no move).
    CHECK(near(verts[9], 1.25, 1e-5));
    CHECK(near(verts[11], 0.125, 1e-5));
    const auto again = batch(nlohmann::json::array(), "Half", false);
    // Must catch a batch replacing a built NIF without overwrite, or a failed set failing the whole call.
    REQUIRE_FALSE(again.contains("error"));
    CHECK(again.at("failed").get<int>() == 1);
    CHECK_FALSE(again.at("sets")[0].at("ok").get<bool>());
}

TEST_CASE("NifTarget SliderConform fits the outfit to the slid body and saves a new NIF") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto body = root / "body.nif";
    const auto outfit = root / "outfit.nif";
    const auto out = root / "fitted.nif";
    const auto osd = root / "Body.osd";
    const auto osp = root / "Body.osp";
    fo4ide::test::writeBytes(body, sliderPlaneNif());
    fo4ide::test::writeBytes(outfit, osdShapeNif());
    writeLoose(osd, osdBytes({{"Breasts", OsdOffsets{{0, {0.0f, 0.0f, 1.0f}}, {1, {0.0f, 0.0f, 1.0f}}, {2, {0.0f, 0.0f, 1.0f}}}}}));
    writeLoose(osp, kSampleOsp);
    FakePlatform platform;
    fo4ide::assets::NifService service;
    fo4ide::assets::TextureResolver textures;
    fo4ide::plugin::NullPluginBackend plugins;
    fo4ide::app::NifTarget target(service, textures, platform, plugins);
    const auto outfitBefore = bytesOf(outfit);
    const auto bodyBefore = bytesOf(body);
    const auto conformArgs = [&](const std::filesystem::path& dest, const nlohmann::json& sliders, bool dryRun = false) {
        return nlohmann::json::array({outfit.string(), dest.string(), body.string(), 1, nlohmann::json(), "push_out", 0.1, 0,
                                      sliders.empty() ? "" : osp.string(), sliders.empty() ? "" : osd.string(), "", "",
                                      sliders, dryRun, false, ""});
    };

    const auto flat = sliderReply(target, "SliderConform", conformArgs(root / "flat.nif", nlohmann::json::array()));
    REQUIRE_FALSE(flat.contains("error"));
    const auto flatVerts = fo4::nif::read_shape(fo4::nif::read_nif(bytesOf(root / "flat.nif")), 1).verts;
    REQUIRE(flatVerts.size() == 12);
    // Must catch the outfit not being pushed out to the body surface plus the offset (z 0.1 above the flat plane).
    CHECK(near(flatVerts[2], 0.1, 1e-4));
    CHECK(near(flatVerts[9], 1.0, 1e-5));

    const auto slidPreview = sliderReply(target, "SliderConform",
                                         conformArgs(std::filesystem::path(), nlohmann::json::array({{{"name", "Breasts"}, {"weight", 0.5}}}), true));
    REQUIRE_FALSE(slidPreview.contains("error"));
    // Must catch a dry run writing, or the preview missing the outfit shape's moved count.
    CHECK(slidPreview.at("saved").get<std::string>().empty());
    CHECK(slidPreview.at("shapes")[0].at("moved").get<int>() == 4);

    const auto fitted = sliderReply(target, "SliderConform",
                                    conformArgs(out, nlohmann::json::array({{{"name", "Breasts"}, {"weight", 0.5}}})));
    REQUIRE_FALSE(fitted.contains("error"));
    const auto verts = fo4::nif::read_shape(fo4::nif::read_nif(bytesOf(out)), 1).verts;
    REQUIRE(verts.size() == 12);
    // Must catch the outfit being conformed to the unslid body (z 0.1) instead of the body slid by half (z 0.6).
    CHECK(near(verts[2], 0.6, 1e-4));
    CHECK(near(verts[11], 0.6, 1e-4));
    // Must catch either source being rewritten.
    CHECK(bytesOf(outfit) == outfitBefore);
    CHECK(bytesOf(body) == bodyBefore);
    // Must catch overwrite=true allowing the body or outfit to be the output.
    auto overBody = conformArgs(body, nlohmann::json::array());
    overBody[14] = true;
    CHECK(sliderReply(target, "SliderConform", overBody).at("type").get<std::string>() == "OutputIsSource");
    auto overOutfit = conformArgs(outfit, nlohmann::json::array());
    overOutfit[14] = true;
    CHECK(sliderReply(target, "SliderConform", overOutfit).at("type").get<std::string>() == "OutputIsSource");
    CHECK(bytesOf(outfit) == outfitBefore);
    CHECK(bytesOf(body) == bodyBefore);
}

TEST_CASE("NifTarget slider dry runs return the previewed geometry only when asked and still write nothing") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto body = root / "body.nif";
    const auto plane = root / "plane.nif";
    const auto outfit = root / "outfit.nif";
    const auto out = root / "slid.nif";
    const auto fitted = root / "fitted.nif";
    const auto osd = root / "Body.osd";
    const auto planeOsd = root / "plane" / "Body.osd";
    const auto osp = root / "Body.osp";
    fo4ide::test::writeBytes(body, osdShapeNif());
    fo4ide::test::writeBytes(plane, sliderPlaneNif());
    fo4ide::test::writeBytes(outfit, osdShapeNif());
    writeLoose(osd, osdBytes({{"Breasts", kBreastOffsets}}));
    writeLoose(planeOsd, osdBytes({{"Breasts", OsdOffsets{{0, {0.0f, 0.0f, 1.0f}}, {1, {0.0f, 0.0f, 1.0f}}, {2, {0.0f, 0.0f, 1.0f}}}}}));
    writeLoose(osp, kSampleOsp);
    FakePlatform platform;
    fo4ide::assets::NifService service;
    fo4ide::assets::TextureResolver textures;
    fo4ide::plugin::NullPluginBackend plugins;
    fo4ide::app::NifTarget target(service, textures, platform, plugins);
    const auto sliders = nlohmann::json::array({{{"name", "Breasts"}, {"weight", 0.5}}});
    const auto shapeVerts = [](const nlohmann::json& geometry) { return geometry.at("shapes").at(0).at("verts"); };

    auto args = sliderApplyArgs(body, std::filesystem::path(), osp, osd, sliders, true);
    // Must catch the geometry being sent on every dry run, which would bloat the MCP reply.
    CHECK_FALSE(sliderReply(target, "SliderApply", args).contains("geometry"));
    args.push_back(true);
    const auto preview = sliderReply(target, "SliderApply", args);
    REQUIRE_FALSE(preview.contains("error"));
    REQUIRE(preview.contains("geometry"));
    // Must catch a preview that writes a file to hand the viewer its geometry.
    CHECK(preview.at("saved").get<std::string>().empty());
    CHECK_FALSE(std::filesystem::exists(out));
    const auto saved = sliderReply(target, "SliderApply", sliderApplyArgs(body, out, osp, osd, sliders));
    REQUIRE_FALSE(saved.contains("error"));
    // Must catch the previewed shape differing from what a save writes, or its block id not matching the report.
    CHECK(shapeVerts(preview.at("geometry")) == shapeVerts(sliderReply(target, "Geo", nlohmann::json::array({out.string()}))));
    CHECK(preview.at("geometry").at("shapes").at(0).at("block") == preview.at("shapes").at(0).at("block"));

    const auto conformArgs = [&](const nlohmann::json& dest, bool geometry) {
        return nlohmann::json::array({outfit.string(), dest, plane.string(), 1, nlohmann::json(), "push_out", 0.1, 0,
                                      osp.string(), planeOsd.string(), "", "", sliders, true, false, "", geometry});
    };
    CHECK_FALSE(sliderReply(target, "SliderConform", conformArgs("", false)).contains("geometry"));
    const auto fit = sliderReply(target, "SliderConform", conformArgs("", true));
    REQUIRE_FALSE(fit.contains("error"));
    REQUIRE(fit.contains("geometry"));
    // Must catch the conform preview drawing the outfit unconformed or the slid body, or writing a file.
    auto saveArgs = conformArgs(fitted.string(), false);
    saveArgs[13] = false;
    REQUIRE_FALSE(sliderReply(target, "SliderConform", saveArgs).contains("error"));
    CHECK(shapeVerts(fit.at("geometry")) == shapeVerts(sliderReply(target, "Geo", nlohmann::json::array({fitted.string()}))));
    CHECK(fit.at("saved").get<std::string>().empty());
}
