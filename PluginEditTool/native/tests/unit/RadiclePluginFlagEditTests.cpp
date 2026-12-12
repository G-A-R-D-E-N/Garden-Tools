#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4/core/flags.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "../../src/plugin/backend/reads/RadiclePluginVwdMesh.hpp"
#include "RadiclePluginCellFixture.hpp"

using namespace cell_fixture;

namespace {

void writeReference(fo4::test::ByteWriter& out, std::uint32_t id, std::uint32_t base, std::uint16_t flags = 0) {
    const auto reference = fo4::test::begin_record(out, "REFR", flags, id);
    fo4::test::ByteWriter name;
    name.u32(base);
    fo4::test::write_subrecord(out, "NAME", name.bytes);
    fo4::test::ByteWriter transform;
    for (int index = 0; index < 6; ++index) transform.f32(1.0f + static_cast<float>(index));
    fo4::test::write_subrecord(out, "DATA", transform.bytes);
    fo4::test::end_record(out, reference);
}

void writeStatic(fo4::test::ByteWriter& out, std::uint32_t id, std::string_view editorId, std::string_view model) {
    const auto record = fo4::test::begin_record(out, "STAT", 0, id);
    fo4::test::write_subrecord(out, "EDID", std::string(editorId) + '\0');
    fo4::test::write_subrecord(out, "MODL", std::string(model) + '\0');
    fo4::test::end_record(out, record);
}

std::vector<std::byte> vwdPlugin() {
    fo4::test::ByteWriter out;
    writeHeader(out, {});

    const auto statTop = fo4::test::begin_group(out, "STAT", 0);
    writeStatic(out, 0x00000800u, "WithFar", "Shared.nif");
    writeStatic(out, 0x00000805u, "WithoutFar", "Other.nif");
    fo4::test::end_group(out, statTop);

    const auto wrld = fo4::test::begin_group(out, "WRLD", 0);
    const auto worldspace = fo4::test::begin_record(out, "WRLD", 0, 0x00000801u);
    fo4::test::end_record(out, worldspace);
    const auto worldChildren = beginGroupRaw(out, 0x00000801u, fo4::GroupType::world_children);
    const auto block = beginGroupRaw(out, 0u, fo4::GroupType::exterior_cell_block);
    const auto subblock = beginGroupRaw(out, 0u, fo4::GroupType::exterior_cell_subblock);
    writeExteriorCell(out, 0x00000802u, 0, 0);
    const auto children = beginGroupRaw(out, 0x00000802u, fo4::GroupType::cell_children);
    const auto temporary = beginGroupRaw(out, 0x00000802u, fo4::GroupType::cell_temporary_children);
    writeReference(out, 0x00000803u, 0x00000800u);
    writeReference(out, 0x00000804u, 0x00000805u);
    writeReference(out, 0x00000806u, 0x00000800u, 0x8000);
    endGroupRaw(out, temporary);
    endGroupRaw(out, children);
    endGroupRaw(out, subblock);
    endGroupRaw(out, block);
    endGroupRaw(out, worldChildren);
    fo4::test::end_group(out, wrld);

    writeInteriorCell(out, 0x00000807u, 0x00000808u, 0x00000800u);
    return out.bytes;
}

struct VwdFixture {
    std::filesystem::path root = tempRoot();
    Cleanup cleanup{root};
    fo4ide::plugin::RadiclePluginBackend backend;

    VwdFixture() {
        writeBytes(root / "Work.esp", vwdPlugin());
        writeBytes(root / "data" / "meshes" / "Shared_far.nif", {std::byte{0}});
        backend.setDataDirectory(root / "data");
        const auto loaded = backend.invoke("environment.LoadMo2", nlohmann::json{
            {"plugins", nlohmann::json::array({pluginEntry("Work.esp", root / "Work.esp")})}});
        REQUIRE(loaded.has_value());
    }

    nlohmann::json flags(const std::string& key) {
        return parseStringResult(backend.invoke("records.GetRecordFlags", nlohmann::json::array({"Work.esp", key})));
    }

    bool rowSet(const std::string& key, std::uint32_t bit) {
        const auto result = flags(key);
        for (const auto& row : result.at("rows")) {
            if (row.at("bit") == bit) return row.at("set").get<bool>();
        }
        FAIL("flag row missing: " << bit);
        return false;
    }
};

}

TEST_CASE("VWD mesh candidates follow the xEdit rule with Fallout 4 LOD meshes added") {
    using fo4ide::plugin::vwd_mesh::candidatePaths;
    const std::vector<std::string> none;
    const auto plain = candidatePaths("STAT", "Architecture/Wall.nif", none);
    REQUIRE(plain.size() == 1);
    CHECK(plain.front() == "meshes\\Architecture\\Wall_far.nif");

    const auto prefixed = candidatePaths("MSTT", "Meshes\\Wall.NIF", none);
    REQUIRE(prefixed.size() == 1);
    CHECK(prefixed.front() == "meshes\\Wall_far.nif");

    const auto tree = candidatePaths("TREE", "Trees\\Oak.nif", none);
    REQUIRE(tree.size() == 2);
    CHECK(tree.front() == "textures\\trees\\billboardsTrees\\Oak.dds");

    const std::vector<std::string> levels{"LOD\\Wall_lod.nif", "", "Meshes\\LOD\\Wall_lod2.nif"};
    const auto withLevels = candidatePaths("STAT", "", levels);
    REQUIRE(withLevels.size() == 2);
    CHECK(withLevels[0] == "meshes\\LOD\\Wall_lod.nif");
    CHECK(withLevels[1] == "meshes\\LOD\\Wall_lod2.nif");

    CHECK(candidatePaths("STAT", "", none).empty());
    CHECK(candidatePaths("STAT", "  ", none).empty());
}

TEST_CASE("VWD mesh predicate is true only when a candidate resolves") {
    using fo4ide::plugin::vwd_mesh::baseHasVwdMesh;
    const std::vector<std::string> levels{"LOD\\Wall_lod.nif"};
    CHECK(baseHasVwdMesh("STAT", "Wall.nif", {}, [](std::string_view path) { return path == "meshes\\Wall_far.nif"; }));
    CHECK(baseHasVwdMesh("STAT", "Wall.nif", levels, [](std::string_view path) { return path == "meshes\\LOD\\Wall_lod.nif"; }));
    CHECK_FALSE(baseHasVwdMesh("STAT", "Wall.nif", levels, [](std::string_view) { return false; }));
}

TEST_CASE("GetRecordFlags names the bits of a placed reference by its base and of a base record") {
    VwdFixture fixture;
    const auto reference = fixture.flags("000803:Work.esp");
    CHECK(reference.at("signature") == "REFR");
    const auto& rows = reference.at("rows");
    const auto find = [&](std::uint32_t bit) {
        return std::find_if(rows.begin(), rows.end(), [bit](const auto& row) { return row.at("bit") == bit; });
    };
    REQUIRE(find(15) != rows.end());
    CHECK(find(15)->at("name") == "Visible when distant");
    CHECK(find(15)->at("editable") == true);
    REQUIRE(find(10) != rows.end());
    CHECK(find(10)->at("editable") == false);

    const auto base = fixture.flags("000800:Work.esp");
    CHECK(base.at("signature") == "STAT");
    const auto& baseRows = base.at("rows");
    const auto baseFind = [&](std::uint32_t bit) {
        return std::find_if(baseRows.begin(), baseRows.end(), [bit](const auto& row) { return row.at("bit") == bit; });
    };
    REQUIRE(baseFind(15) != baseRows.end());
    CHECK(baseFind(15)->at("name") == "Has Distant LOD");
    REQUIRE(baseFind(5) != baseRows.end());
    CHECK(baseFind(5)->at("editable") == false);

    const auto world = fixture.flags("000801:Work.esp");
    CHECK(world.at("signature") == "WRLD");
    const auto& worldRows = world.at("rows");
    const auto partial = std::find_if(worldRows.begin(), worldRows.end(), [](const auto& row) { return row.at("bit") == 14; });
    REQUIRE(partial != worldRows.end());
    CHECK(partial->at("name") == "Partial Form");
    CHECK(partial->at("editable") == false);

    const auto missing = fixture.backend.invoke("records.GetRecordFlags", nlohmann::json::array({"Work.esp", "000999:Work.esp"}));
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().type == "RecordMissing");
}

TEST_CASE("SetRecordFlagBits sets and clears a named bit across several records and refuses Deleted and Persistent") {
    VwdFixture fixture;
    const auto set = parseStringResult(fixture.backend.invoke("records.SetRecordFlagBits", nlohmann::json::array({
        "Work.esp", nlohmann::json::array({"000803:Work.esp", "000804:Work.esp", "000806:Work.esp", "000999:Work.esp"}), 15, true})));
    CHECK(set.at("changed") == 2);
    CHECK(set.at("unchanged") == 1);
    CHECK(set.at("skipped").size() == 1);
    CHECK(fixture.rowSet("000803:Work.esp", 15));
    CHECK(fixture.rowSet("000804:Work.esp", 15));

    const auto cleared = parseStringResult(fixture.backend.invoke("records.SetRecordFlagBits", nlohmann::json::array({
        "Work.esp", "000803:Work.esp", 15, false})));
    CHECK(cleared.at("changed") == 1);
    CHECK_FALSE(fixture.rowSet("000803:Work.esp", 15));

    const auto unnamed = parseStringResult(fixture.backend.invoke("records.SetRecordFlagBits", nlohmann::json::array({
        "Work.esp", "000803:Work.esp", 3, true})));
    CHECK(unnamed.at("changed") == 0);
    CHECK(unnamed.at("skipped").size() == 1);

    const auto deleted = fixture.backend.invoke("records.SetRecordFlagBits", nlohmann::json::array({
        "Work.esp", "000803:Work.esp", 5, true}));
    REQUIRE_FALSE(deleted.has_value());
    CHECK(deleted.error().type == "RecordFlagsDeletedBit");

    const auto persistent = fixture.backend.invoke("records.SetRecordFlagBits", nlohmann::json::array({
        "Work.esp", "000803:Work.esp", 10, true}));
    REQUIRE_FALSE(persistent.has_value());
    CHECK(persistent.error().type == "RecordFlagsPersistentBit");

    const auto storage = fixture.backend.invoke("records.SetRecordFlagBits", nlohmann::json::array({
        "Work.esp", "000801:Work.esp", 14, true}));
    REQUIRE_FALSE(storage.has_value());
    CHECK(storage.error().type == "RecordFlagsStorageBit");

    const auto badBit = fixture.backend.invoke("records.SetRecordFlagBits", nlohmann::json::array({
        "Work.esp", "000803:Work.esp", 40, true}));
    REQUIRE_FALSE(badBit.has_value());
    CHECK(badBit.error().type == "InvalidRecordFlag");
}

TEST_CASE("SetVwdFromMeshes previews first and then flags only exterior references whose base has a far mesh") {
    VwdFixture fixture;
    const auto preview = parseStringResult(fixture.backend.invoke("records.SetVwdFromMeshes", nlohmann::json::array({"Work.esp"})));
    CHECK(preview.at("applied") == false);
    CHECK(preview.at("candidates") == 1);
    CHECK(preview.at("formKeys").front() == "000803:Work.esp");
    CHECK(preview.at("alreadyVisibleWhenDistant") == 1);
    CHECK(preview.at("baseHasNoDistantMesh") == 1);
    CHECK(preview.at("inInteriorCells") == 1);
    CHECK(preview.at("unreadableArchives").empty());
    CHECK_FALSE(fixture.rowSet("000803:Work.esp", 15));

    const auto applied = parseStringResult(fixture.backend.invoke("records.SetVwdFromMeshes", nlohmann::json::array({"Work.esp", true})));
    CHECK(applied.at("changed") == 1);
    CHECK(fixture.rowSet("000803:Work.esp", 15));
    CHECK_FALSE(fixture.rowSet("000804:Work.esp", 15));

    const auto again = parseStringResult(fixture.backend.invoke("records.SetVwdFromMeshes", nlohmann::json::array({"Work.esp", true})));
    CHECK(again.at("changed") == 0);
    CHECK(again.at("alreadyVisibleWhenDistant") == 2);
}

TEST_CASE("SetVwdFromMeshes reports an unreadable archive instead of silently counting its bases as meshless") {
    // Constraint: detects a scan that hides an unreadable BA2 behind baseHasNoDistantMesh.
    VwdFixture fixture;
    writeBytes(fixture.root / "data" / "Work - Main.ba2", {std::byte{1}, std::byte{2}, std::byte{3}});
    const auto preview = parseStringResult(fixture.backend.invoke("records.SetVwdFromMeshes", nlohmann::json::array({"Work.esp"})));
    REQUIRE(preview.at("unreadableArchives").size() == 1);
    CHECK(preview.at("unreadableArchives").front().at("path").get<std::string>().find("Work - Main.ba2") != std::string::npos);
    CHECK(preview.at("message").get<std::string>().find("could not be read") != std::string::npos);
}

TEST_CASE("SetVwdFromMeshes honours a FormKey selection") {
    VwdFixture fixture;
    const auto none = parseStringResult(fixture.backend.invoke("records.SetVwdFromMeshes", nlohmann::json::array({
        "Work.esp", true, nlohmann::json::array({"000804:Work.esp"})})));
    CHECK(none.at("changed") == 0);
    CHECK(none.at("baseHasNoDistantMesh") == 1);
    CHECK_FALSE(fixture.rowSet("000803:Work.esp", 15));
}

TEST_CASE("SetMaster toggles the ESM flag and masters.List reports master and localized") {
    VwdFixture fixture;
    const auto before = parseStringResult(fixture.backend.invoke("masters.List", nlohmann::json::array({"Work.esp"})));
    CHECK(before.at("master") == false);
    CHECK(before.at("localized") == false);

    const auto set = fixture.backend.invoke("masters.SetMaster", nlohmann::json::array({"Work.esp", true}));
    REQUIRE(set.has_value());
    CHECK(set->get<std::string>().find("Set the ESM flag") != std::string::npos);
    const auto again = fixture.backend.invoke("masters.SetMaster", nlohmann::json::array({"Work.esp", true}));
    REQUIRE(again.has_value());
    CHECK(again->get<std::string>().find("already has") != std::string::npos);
    CHECK(parseStringResult(fixture.backend.invoke("masters.List", nlohmann::json::array({"Work.esp"}))).at("master") == true);

    REQUIRE(fixture.backend.invoke("masters.SetMaster", nlohmann::json::array({"Work.esp", false})).has_value());
    CHECK(parseStringResult(fixture.backend.invoke("masters.List", nlohmann::json::array({"Work.esp"}))).at("master") == false);

    const auto invalid = fixture.backend.invoke("masters.SetMaster", nlohmann::json::array({"Work.esp", "yes"}));
    REQUIRE_FALSE(invalid.has_value());
    CHECK(invalid.error().type == "InvalidMasterFlag");
}
