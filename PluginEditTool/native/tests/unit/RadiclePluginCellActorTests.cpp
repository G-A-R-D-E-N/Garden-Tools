#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "plugin_bytes.hpp"
#include "RadiclePluginCellFixture.hpp"

namespace {

using namespace cell_fixture;
using Bytes = std::vector<std::byte>;

constexpr std::uint32_t k_race = 0x810;
constexpr std::uint32_t k_addon = 0x811;
constexpr std::uint32_t k_skin = 0x812;
constexpr std::uint32_t k_npc = 0x813;
constexpr std::uint32_t k_leveled = 0x814;
constexpr std::uint32_t k_bare_race = 0x815;
constexpr std::uint32_t k_bare_npc = 0x816;
constexpr std::uint32_t k_empty_leveled = 0x817;
constexpr std::uint32_t k_race_leveled = 0x818;
constexpr std::uint32_t k_broken_npc = 0x819;

Bytes text(std::string_view value) {
    Bytes out;
    for (const auto ch : value) out.push_back(std::byte{static_cast<unsigned char>(ch)});
    out.push_back(std::byte{0});
    return out;
}

Bytes u32s(std::initializer_list<std::uint32_t> values) {
    fo4::test::ByteWriter out;
    for (const auto value : values) out.u32(value);
    return out.bytes;
}

void record(fo4::test::ByteWriter& out,
            std::string_view signature,
            std::uint32_t formId,
            const std::vector<std::pair<std::string_view, Bytes>>& fields) {
    const auto group = fo4::test::begin_group(out, signature, 0);
    const auto header = fo4::test::begin_record(out, signature, 0, formId);
    for (const auto& [name, data] : fields) fo4::test::write_subrecord(out, name, data);
    fo4::test::end_record(out, header);
    fo4::test::end_group(out, group);
}

void placed(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t formId, std::uint32_t base) {
    const auto header = fo4::test::begin_record(out, signature, 0, formId);
    fo4::test::write_subrecord(out, "NAME", u32s({base}));
    fo4::test::write_subrecord(out, "DATA", Bytes(24, std::byte{0}));
    fo4::test::end_record(out, header);
}

Bytes actorCellPlugin() {
    fo4::test::ByteWriter out;
    writeHeader(out, {});
    Bytes raceData(36, std::byte{0});
    raceData[32] = std::byte{0x2};
    record(out, "RACE", k_race, {{"EDID", text("HumanRace")}, {"DATA", raceData}, {"WNAM", u32s({k_skin})},
                                 {"MNAM", Bytes{}}, {"ANAM", text("Actors\\Character\\CharacterAssets\\skeleton.nif")}});
    record(out, "RACE", k_bare_race, {{"EDID", text("BareRace")}, {"DATA", raceData}});
    record(out, "ARMA", k_addon, {{"BOD2", u32s({0x8, 0})}, {"RNAM", u32s({k_race})},
                                  {"MOD2", text("Actors\\Test\\BodyM.nif")}});
    record(out, "ARMO", k_skin, {{"BOD2", u32s({0x8, 0})}, {"RNAM", u32s({k_race})},
                                 {"INDX", Bytes(2, std::byte{0})}, {"MODL", u32s({k_addon})}});
    record(out, "NPC_", k_npc, {{"EDID", text("TestSettler")}, {"ACBS", Bytes(20, std::byte{0})},
                                {"RNAM", u32s({k_race})}});
    record(out, "LVLN", k_leveled, {{"LLCT", Bytes(1, std::byte{1})}, {"LVLO", u32s({5, k_npc, 1})}});
    record(out, "NPC_", k_bare_npc, {{"EDID", text("BareSettler")}, {"ACBS", Bytes(20, std::byte{0})},
                                     {"RNAM", u32s({k_bare_race})}});
    record(out, "LVLN", k_empty_leveled, {{"LLCT", Bytes(1, std::byte{0})}});
    record(out, "LVLN", k_race_leveled, {{"LLCT", Bytes(1, std::byte{1})}, {"LVLO", u32s({1, k_bare_race, 1})}});
    record(out, "NPC_", k_broken_npc, {{"EDID", text("BrokenSettler")}, {"ACBS", Bytes(8, std::byte{0})},
                                       {"RNAM", u32s({k_race})}});

    const auto top = fo4::test::begin_group(out, "CELL", 0);
    const auto block = beginGroupRaw(out, 0, fo4::GroupType::interior_cell_block);
    const auto subblock = beginGroupRaw(out, 0, fo4::GroupType::interior_cell_subblock);
    const auto cell = fo4::test::begin_record(out, "CELL", 0, 0x800);
    fo4::test::write_subrecord(out, "DATA", Bytes{std::byte{1}, std::byte{0}});
    fo4::test::end_record(out, cell);
    const auto children = beginGroupRaw(out, 0x800, fo4::GroupType::cell_children);
    const auto temporary = beginGroupRaw(out, 0x800, fo4::GroupType::cell_temporary_children);
    placed(out, "ACHR", 0x820, k_npc);
    placed(out, "ACHR", 0x821, k_leveled);
    placed(out, "ACHR", 0x822, k_bare_npc);
    placed(out, "ACHR", 0x823, k_empty_leveled);
    placed(out, "REFR", 0x824, k_bare_race);
    placed(out, "ACHR", 0x825, k_race_leveled);
    placed(out, "ACHR", 0x826, k_broken_npc);
    endGroupRaw(out, temporary);
    endGroupRaw(out, children);
    endGroupRaw(out, subblock);
    endGroupRaw(out, block);
    fo4::test::end_group(out, top);
    return out.bytes;
}

}  // namespace

// Detects: placed actors must keep their body parts and idle pose source, a static, an empty leveled list or one that picks no NPC must get no actor fields, and an NPC that fails to decode must say why.
TEST_CASE("Native cell lists the parts and idle pose of placed and leveled actors") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "Actors.esp";
    writeBytes(path, actorCellPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2",
                           nlohmann::json{{"plugins", nlohmann::json::array({pluginEntry("Actors.esp", path)})}})
                .has_value());

    const auto view = parseStringResult(backend.getPlacedReferences(nlohmann::json::array({"000800:Actors.esp"})));
    const auto& refs = view.at("references");
    REQUIRE(refs.size() == 7);
    const auto find = [&](std::string_view local) -> const nlohmann::json& {
        for (const auto& ref : refs) {
            if (ref.at("formKey").get<std::string>().starts_with(local)) return ref;
        }
        FAIL("reference not listed: " << local);
        return refs.at(0);
    };
    const nlohmann::json expected = nlohmann::json::array({
        "meshes/actors/character/facegendata/facegeom/actors.esp/00000813.nif",
        "meshes/actors/test/bodym.nif"});
    const nlohmann::json humanPose = {
        {"skeleton", "meshes/actors/character/characterassets/skeleton.hkx"},
        {"idle", "meshes/actors/character/animations/h2h/idle.hkx"},
        {"reason", ""}};
    for (const auto* local : {"000820", "000821"}) {
        const auto& ref = find(local);
        INFO(ref.dump());
        CHECK(ref.at("actorParts") == expected);
        CHECK(ref.at("actorPose") == humanPose);
    }

    const auto& bare = find("000822");
    INFO(bare.dump());
    CHECK(bare.at("actorParts") == nlohmann::json::array({
        "meshes/actors/character/facegendata/facegeom/actors.esp/00000816.nif"}));
    CHECK(bare.at("actorPose").at("skeleton").is_null());
    CHECK(bare.at("actorPose").at("idle").is_null());
    CHECK(bare.at("actorPose").at("reason") == "race BareRace has no male skeleton model");

    for (const auto* local : {"000823", "000824", "000825"}) {
        const auto& ref = find(local);
        INFO(ref.dump());
        CHECK(ref.at("actorParts").is_null());
        CHECK(ref.at("actorPose").is_null());
    }

    const auto& broken = find("000826");
    INFO(broken.dump());
    CHECK(broken.at("actorParts").is_null());
    CHECK(broken.at("actorPose").at("skeleton").is_null());
    CHECK(broken.at("actorPose").at("idle").is_null());
    CHECK(broken.at("actorPose").at("reason").get<std::string>().starts_with("NPC visual decode failed: "));
}
