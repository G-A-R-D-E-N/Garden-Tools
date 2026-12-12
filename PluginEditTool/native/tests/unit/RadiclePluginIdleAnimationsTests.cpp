#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "RadiclePluginCellFixture.hpp"

using namespace cell_fixture;

namespace {

constexpr const char* k_action = "000800:Base.esm";
constexpr const char* k_idleA = "000801:Base.esm";
constexpr const char* k_idleB = "000802:Base.esm";
constexpr const char* k_idleC = "000803:Base.esm";

std::vector<std::byte> zbytes(const std::string& text) {
    std::vector<std::byte> bytes;
    for (const char ch : text) bytes.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    bytes.push_back(std::byte{0});
    return bytes;
}

void writeIdle(fo4::test::ByteWriter& out, std::uint32_t id, const std::string& editorId, std::uint32_t previous,
               std::uint32_t parent = 0x800, bool shortLinks = false) {
    const auto record = fo4::test::begin_record(out, "IDLE", 0, id);
    fo4::test::write_subrecord(out, "EDID", zbytes(editorId));
    fo4::test::write_subrecord(out, "ENAM", zbytes(editorId + "Event"));
    fo4::test::ByteWriter anam;
    anam.u32(parent);
    if (!shortLinks) anam.u32(previous);
    fo4::test::write_subrecord(out, "ANAM", anam.bytes);
    fo4::test::write_subrecord(out, "DATA", std::vector<std::byte>{std::byte{1}, std::byte{3}, std::byte{0}, std::byte{0},
                                                                    std::byte{0}, std::byte{0}});
    fo4::test::end_record(out, record);
}

std::vector<std::byte> idleBase() {
    fo4::test::ByteWriter out;
    writeHeader(out, {});
    const auto actions = fo4::test::begin_group(out, "AACT", 0);
    const auto action = fo4::test::begin_record(out, "AACT", 0, 0x800);
    fo4::test::write_subrecord(out, "EDID", zbytes("ActionIdle"));
    fo4::test::end_record(out, action);
    fo4::test::end_group(out, actions);
    const auto idles = fo4::test::begin_group(out, "IDLE", 0);
    writeIdle(out, 0x801, "IdleA", 0);
    writeIdle(out, 0x802, "IdleB", 0x801);
    writeIdle(out, 0x803, "IdleC", 0x802);
    fo4::test::end_group(out, idles);
    return out.bytes;
}

std::vector<std::byte> latePlugin() {
    fo4::test::ByteWriter out;
    writeHeader(out, {"Base.esm"});
    const auto idles = fo4::test::begin_group(out, "IDLE", 0);
    writeIdle(out, 0x801, "IdleA", 0);
    writeIdle(out, 0x01000804, "IdleBroken", 0, 0, true);
    writeIdle(out, 0x01000805, "LoopFirst", 0, 0x01000806);
    writeIdle(out, 0x01000806, "LoopSecond", 0, 0x01000805);
    fo4::test::end_group(out, idles);
    return out.bytes;
}

nlohmann::json nodeOf(const nlohmann::json& tree, const std::string& key) {
    for (const auto& node : tree.at("nodes")) {
        if (node.at("formKey") == key) return node;
    }
    FAIL("missing node " << key);
    return {};
}

}  // namespace

TEST_CASE("Native idle tree lists idles under their action in sibling order and a move relinks the neighbours in the patch") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", idleBase());
    writeBytes(root / "Patch.esp", patchPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());

    const auto tree = parseStringResult(backend.getIdleTree(nlohmann::json::array()));
    CHECK(tree.at("nodes").size() == 4u);
    CHECK(tree.at("roots") == nlohmann::json::array({k_action}));
    CHECK(nodeOf(tree, k_action).at("type") == "AACT");
    CHECK(nodeOf(tree, k_action).at("children") == nlohmann::json::array({k_idleA, k_idleB, k_idleC}));
    const auto first = nodeOf(tree, k_idleA);
    CHECK(first.at("editorId") == "IdleA");
    CHECK(first.at("animationEvent") == "IdleAEvent");
    CHECK(first.at("loopMax") == 3);
    CHECK(first.at("previous").is_null());
    CHECK(first.at("plugin") == "Base.esm");

    const auto moved = parseStringResult(backend.moveIdle(nlohmann::json::array({"Patch.esp", k_idleC, k_action, ""})));
    CHECK(moved.at("changed").size() == 2u);
    CHECK(moved.at("overridesCreated") == nlohmann::json::array({k_idleC, k_idleA}));

    const auto after = parseStringResult(backend.getIdleTree(nlohmann::json::array()));
    CHECK(nodeOf(after, k_action).at("children") == nlohmann::json::array({k_idleC, k_idleA, k_idleB}));
    CHECK(nodeOf(after, k_idleC).at("plugin") == "Patch.esp");
    CHECK(nodeOf(after, k_idleA).at("previous") == k_idleC);
    CHECK(nodeOf(after, k_idleB).at("plugin") == "Base.esm");

    const auto same = parseStringResult(backend.moveIdle(nlohmann::json::array({"Patch.esp", k_idleA, k_action, k_idleC})));
    CHECK(same.at("changed").empty());

    const auto errorType = [&](const nlohmann::json& args) {
        const auto result = backend.moveIdle(args);
        REQUIRE_FALSE(result.has_value());
        return result.error().type;
    };
    CHECK(errorType(nlohmann::json::array({"Patch.esp", k_idleA, k_idleA, ""})) == "IdleMoveCycle");
    CHECK(errorType(nlohmann::json::array({"Patch.esp", k_idleA, k_action, k_idleA})) == "IdlePreviousNotSibling");
    CHECK(errorType(nlohmann::json::array({"Patch.esp", k_action, "", ""})) == "IdleNotFound");
    CHECK(errorType(nlohmann::json::array({"Patch.esp", k_idleA, "000999:Base.esm", ""})) == "IdleParentNotFound");
    CHECK(errorType(nlohmann::json::array({"Missing.esp", k_idleA, "", ""})) == "PluginNotLoaded");
}

TEST_CASE("Native idle tree shows idles caught in a parent loop, and a move refuses an idle a later plugin overrides, one whose links cannot be read, or a link into a later plugin") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", idleBase());
    writeBytes(root / "Patch.esp", patchPlugin());
    writeBytes(root / "Late.esp", latePlugin());
    const auto plugins = nlohmann::json::array({pluginEntry("Base.esm", root / "Base.esm"), pluginEntry("Patch.esp", root / "Patch.esp"),
                                                pluginEntry("Late.esp", root / "Late.esp")});

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", nlohmann::json{{"plugins", plugins}}).has_value());

    const auto tree = parseStringResult(backend.getIdleTree(nlohmann::json::array()));
    const auto& roots = tree.at("roots");
    CHECK(std::find(roots.begin(), roots.end(), "000805:Late.esp") != roots.end());
    CHECK(std::find(roots.begin(), roots.end(), "000806:Late.esp") == roots.end());
    CHECK(nodeOf(tree, "000805:Late.esp").at("children") == nlohmann::json::array({"000806:Late.esp"}));
    CHECK(nodeOf(tree, "000804:Late.esp").at("malformed") == true);

    const auto errorType = [&](const nlohmann::json& args) {
        const auto result = backend.moveIdle(args);
        REQUIRE_FALSE(result.has_value());
        return result.error().type;
    };
    CHECK(errorType(nlohmann::json::array({"Patch.esp", k_idleC, k_action, ""})) == "IdleOverrideLoses");
    CHECK(errorType(nlohmann::json::array({"Late.esp", "000804:Late.esp", k_action, ""})) == "IdleMalformed");
    // Detects: a move in Patch.esp adding Late.esp as a master even though Late.esp loads after it.
    CHECK(errorType(nlohmann::json::array({"Patch.esp", k_idleC, "000805:Late.esp", "000806:Late.esp"})) == "IdleLinkLoadsLater");
}

TEST_CASE("Native race skeletons give each race's male and female skeleton as an hkx path and skip races with neither") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    fo4::test::ByteWriter out;
    writeHeader(out, {});
    const auto races = fo4::test::begin_group(out, "RACE", 0);
    const auto human = fo4::test::begin_record(out, "RACE", 0, 0x900);
    fo4::test::write_subrecord(out, "EDID", zbytes("HumanRace"));
    fo4::test::write_subrecord(out, "ANAM", zbytes("Actors\\Unrelated\\NotTheSkeleton.nif"));
    fo4::test::write_subrecord(out, "MNAM", std::vector<std::byte>{});
    fo4::test::write_subrecord(out, "ANAM", zbytes("Actors\\Character\\CharacterAssets\\skeleton.nif"));
    fo4::test::write_subrecord(out, "FNAM", std::vector<std::byte>{});
    fo4::test::write_subrecord(out, "ANAM", zbytes("Actors\\Character\\CharacterAssets\\SkeletonFemale.nif"));
    fo4::test::end_record(out, human);
    const auto mutant = fo4::test::begin_record(out, "RACE", 0, 0x901);
    fo4::test::write_subrecord(out, "EDID", zbytes("AMutantRace"));
    fo4::test::write_subrecord(out, "MNAM", std::vector<std::byte>{});
    fo4::test::write_subrecord(out, "ANAM", zbytes("Actors\\Supermutant\\CharacterAssets\\skeleton.nif"));
    fo4::test::end_record(out, mutant);
    const auto bare = fo4::test::begin_record(out, "RACE", 0, 0x902);
    fo4::test::write_subrecord(out, "EDID", zbytes("BareRace"));
    fo4::test::end_record(out, bare);
    fo4::test::end_group(out, races);
    writeBytes(root / "Base.esm", out.bytes);

    fo4ide::plugin::RadiclePluginBackend backend;
    const auto plugins = nlohmann::json::array({pluginEntry("Base.esm", root / "Base.esm")});
    REQUIRE(backend.invoke("environment.LoadMo2", nlohmann::json{{"plugins", plugins}}).has_value());

    const auto result = parseStringResult(backend.getRaceSkeletons(nlohmann::json::array()));
    const auto& list = result.at("races");
    REQUIRE(list.size() == 2u);
    CHECK(list[0].at("editorId") == "AMutantRace");
    CHECK(list[0].at("male") == "meshes/actors/supermutant/characterassets/skeleton.hkx");
    CHECK(list[0].at("female").is_null());
    CHECK(list[1].at("formKey") == "000900:Base.esm");
    CHECK(list[1].at("male") == "meshes/actors/character/characterassets/skeleton.hkx");
    CHECK(list[1].at("female") == "meshes/actors/character/characterassets/skeletonfemale.hkx");
}
