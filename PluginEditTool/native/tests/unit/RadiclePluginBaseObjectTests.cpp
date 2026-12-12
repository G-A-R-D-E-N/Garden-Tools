#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4ide/app/PluginBackendTarget.hpp>
#include <fo4ide/mcp/McpServer.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>
#include <fo4ide/rpc/RpcDispatcher.hpp>
#include <fo4ide/settings/Settings.hpp>

#include "../../apps/fo4ide/McpCatalog.hpp"

#include "RadiclePluginCellFixture.hpp"

using namespace cell_fixture;

namespace {

std::vector<std::byte> placeablePlugin() {
    fo4::test::ByteWriter out;
    writeHeader(out, {});

    const auto statTop = fo4::test::begin_group(out, "STAT", 0);
    const auto partA = fo4::test::begin_record(out, "STAT", 0, 0x00000810u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"PartA\0", 6});
    fo4::test::write_subrecord(out, "MODL", std::string_view{"Meshes\\PartA.nif\0", 17});
    fo4::test::end_record(out, partA);
    const auto deadA = fo4::test::begin_record(out, "STAT", 0x20, 0x00000850u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"DeadA\0", 6});
    fo4::test::end_record(out, deadA);
    fo4::test::end_group(out, statTop);

    const auto weaponTop = fo4::test::begin_group(out, "WEAP", 0);
    const auto gun = fo4::test::begin_record(out, "WEAP", 0, 0x00000840u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"GunA\0", 5});
    fo4::test::write_subrecord(out, "MODL", std::string_view{"Weapons\\GunA.nif\0", 17});
    fo4::test::end_record(out, gun);
    fo4::test::end_group(out, weaponTop);

    const auto npcTop = fo4::test::begin_group(out, "NPC_", 0);
    const auto actor = fo4::test::begin_record(out, "NPC_", 0, 0x00000830u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"ActorA\0", 7});
    fo4::test::end_record(out, actor);
    fo4::test::end_group(out, npcTop);

    const auto componentTop = fo4::test::begin_group(out, "CMPO", 0);
    const auto component = fo4::test::begin_record(out, "CMPO", 0, 0x00000820u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"CompA\0", 6});
    fo4::test::end_record(out, component);
    fo4::test::end_group(out, componentTop);

    writeInteriorCell(out, 0x00000800u, 0x00000801u, 0x00000810u);
    return out.bytes;
}

// The patch must list Base.esm as a master so placed references may name Base.esm bases.
std::vector<std::byte> patchOverBase() {
    fo4::test::ByteWriter out;
    writeHeader(out, {"Base.esm"});
    return out.bytes;
}

std::vector<std::byte> propsPlugin() {
    fo4::test::ByteWriter out;
    writeHeader(out, {});
    const auto top = fo4::test::begin_group(out, "STAT", 0);
    const auto prop = fo4::test::begin_record(out, "STAT", 0, 0x00000810u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"PropA\0", 6});
    fo4::test::end_record(out, prop);
    fo4::test::end_group(out, top);
    return out.bytes;
}

nlohmann::json transformAt(double x) {
    return {{"x", x}, {"y", 0.0}, {"z", 0.0}, {"rx", 0.0}, {"ry", 0.0}, {"rz", 0.0}};
}

nlohmann::json batchOf(std::size_t count, const std::string& base) {
    nlohmann::json items = nlohmann::json::array();
    for (std::size_t index = 0; index < count; ++index) {
        items.push_back({{"baseFormKey", base}, {"transform", transformAt(10.0 * static_cast<double>(index + 1))}});
    }
    return items;
}

struct Setup {
    std::filesystem::path root;
    Cleanup cleanup;
    fo4ide::plugin::RadiclePluginBackend backend;

    Setup() : root(tempRoot()), cleanup{root} {
        writeBytes(root / "Base.esm", placeablePlugin());
        writeBytes(root / "Patch.esp", patchOverBase());
        REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());
    }
};

const nlohmann::json kCell = nlohmann::json::array({"000800:Base.esm"});
const nlohmann::json kPatch = nlohmann::json::array({"Patch.esp"});

}  // namespace

TEST_CASE("ListBaseObjects lists placeable winners and leaves out non-placeable types") {
    Setup setup;
    const auto listed = parseStringResult(setup.backend.listBaseObjects(nlohmann::json::array({nlohmann::json::object()})));
    CHECK(listed.at("total") == 3);
    CHECK(listed.at("typeCounts") == nlohmann::json({{"NPC_", 1}, {"STAT", 1}, {"WEAP", 1}}));
    CHECK_FALSE(listed.at("typeCounts").contains("CMPO"));
    CHECK(listed.at("items").at(0).at("hexId") == "00000830");
}

TEST_CASE("ListBaseObjects filters by type, text scope and match mode") {
    Setup setup;
    const auto byType = parseStringResult(setup.backend.listBaseObjects(nlohmann::json::array({
        {{"type", "STAT"}}})));
    REQUIRE(byType.at("items").size() == 1);
    CHECK(byType.at("items").at(0).at("editorId") == "PartA");
    CHECK(byType.at("items").at(0).at("hexId") == "00000810");

    const auto byEditorId = parseStringResult(setup.backend.listBaseObjects(nlohmann::json::array({
        {{"query", "gun"}}})));
    REQUIRE(byEditorId.at("total") == 1);
    CHECK(byEditorId.at("items").at(0).at("editorId") == "GunA");

    const auto byModel = parseStringResult(setup.backend.listBaseObjects(nlohmann::json::array({
        {{"query", "gunA.nif"}, {"scopes", nlohmann::json::array({"modelPath"})}}})));
    CHECK(byModel.at("total") == 1);

    const auto byHexId = parseStringResult(setup.backend.listBaseObjects(nlohmann::json::array({
        {{"query", "00000840"}, {"scopes", nlohmann::json::array({"hexId"})}}})));
    REQUIRE(byHexId.at("total") == 1);
    CHECK(byHexId.at("items").at(0).at("editorId") == "GunA");

    const auto exact = parseStringResult(setup.backend.listBaseObjects(nlohmann::json::array({
        {{"query", "gunA"}, {"match", "exact"}}})));
    CHECK(exact.at("total") == 1);

    const auto startsWith = parseStringResult(setup.backend.listBaseObjects(nlohmann::json::array({
        {{"query", "ACT"}, {"match", "startsWith"}}})));
    CHECK(startsWith.at("total") == 1);
}

TEST_CASE("ListBaseObjects sorts and pages server-side and caps the limit at 200") {
    Setup setup;
    const auto descending = parseStringResult(setup.backend.listBaseObjects(nlohmann::json::array({
        {{"sortBy", "editorId"}, {"sortDir", "desc"}}})));
    CHECK(descending.at("items").at(0).at("editorId") == "PartA");
    CHECK(descending.at("items").at(2).at("editorId") == "ActorA");

    const auto byHexId = parseStringResult(setup.backend.listBaseObjects(nlohmann::json::array({
        {{"sortBy", "hexId"}, {"sortDir", "desc"}}})));
    CHECK(byHexId.at("items").at(0).at("hexId") == "00000840");

    const auto page = parseStringResult(setup.backend.listBaseObjects(nlohmann::json::array({
        {{"sortBy", "editorId"}, {"limit", 1}, {"offset", 1}}})));
    CHECK(page.at("total") == 3);
    REQUIRE(page.at("items").size() == 1);
    CHECK(page.at("items").at(0).at("editorId") == "GunA");

    const auto capped = parseStringResult(setup.backend.listBaseObjects(nlohmann::json::array({
        {{"limit", 500}}})));
    CHECK(capped.at("limit") == 200);
}

TEST_CASE("ListBaseObjects refuses bad queries with a typed error") {
    Setup setup;
    const auto refusesType = setup.backend.listBaseObjects(nlohmann::json::array({{{"type", "CMPO"}}}));
    REQUIRE_FALSE(refusesType.has_value());
    CHECK(refusesType.error().type == "BaseObjectQueryInvalid");

    const auto refusesRegex = setup.backend.listBaseObjects(nlohmann::json::array({
        {{"match", "regex"}, {"query", "("}}}));
    REQUIRE_FALSE(refusesRegex.has_value());
    CHECK(refusesRegex.error().type == "BaseObjectQueryInvalid");

    const auto refusesSort = setup.backend.listBaseObjects(nlohmann::json::array({{{"sortBy", "bogus"}}}));
    CHECK_FALSE(refusesSort.has_value());
}

TEST_CASE("ListBaseObjects caps a regex pattern at 256 characters") {
    Setup setup;
    const auto refused = setup.backend.listBaseObjects(nlohmann::json::array({
        {{"match", "regex"}, {"query", std::string(257, 'a')}}}));
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().type == "BaseObjectQueryInvalid");

    const auto accepted = setup.backend.listBaseObjects(nlohmann::json::array({
        {{"match", "regex"}, {"query", std::string(256, 'a')}}}));
    CHECK(accepted.has_value());
}

TEST_CASE("PlaceReference adds one reference with its base and transform and undo removes it") {
    Setup setup;
    const auto placed = parseStringResult(setup.backend.placeReference(nlohmann::json::array({
        "Patch.esp", "000800:Base.esm", "000810:Base.esm", transformAt(5.0), nlohmann::json::object()})));
    REQUIRE(placed.at("created").size() == 1);
    REQUIRE(placed.at("references").size() == 1);
    CHECK(placed.at("references").at(0).at("recordType") == "PlacedObject");
    CHECK(placed.at("references").at(0).at("baseFormKey") == "000810:Base.esm");
    CHECK(placed.at("references").at(0).at("position").at("x") == 5.0);
    CHECK(parseStringResult(setup.backend.getPlacedReferences(kCell)).at("references").size() == 2);
    CHECK(parseStringResult(setup.backend.getCellEditHistory(kPatch)).at("undoCount") == 1);

    REQUIRE(setup.backend.undoCellEdit(kPatch).has_value());
    CHECK(parseStringResult(setup.backend.getPlacedReferences(kCell)).at("references").size() == 1);
    REQUIRE(setup.backend.redoCellEdit(kPatch).has_value());
    CHECK(parseStringResult(setup.backend.getPlacedReferences(kCell)).at("references").size() == 2);
}

TEST_CASE("PlaceReferences places a batch as one undo step") {
    Setup setup;
    const auto placed = parseStringResult(setup.backend.placeReferences(nlohmann::json::array({
        "Patch.esp", "000800:Base.esm", batchOf(3, "000810:Base.esm").dump(), nlohmann::json::object()})));
    CHECK(placed.at("created").size() == 3);
    CHECK(placed.at("references").size() == 3);
    CHECK(parseStringResult(setup.backend.getCellEditHistory(kPatch)).at("undoCount") == 1);

    REQUIRE(setup.backend.undoCellEdit(kPatch).has_value());
    CHECK(parseStringResult(setup.backend.getPlacedReferences(kCell)).at("references").size() == 1);
    REQUIRE(setup.backend.redoCellEdit(kPatch).has_value());
    CHECK(parseStringResult(setup.backend.getPlacedReferences(kCell)).at("references").size() == 4);
}

TEST_CASE("PlaceReference creates an ACHR for an NPC base") {
    Setup setup;
    const auto placed = parseStringResult(setup.backend.placeReference(nlohmann::json::array({
        "Patch.esp", "000800:Base.esm", "000830:Base.esm", transformAt(1.0), nlohmann::json::object()})));
    REQUIRE(placed.at("references").size() == 1);
    CHECK(placed.at("references").at(0).at("recordType") == "PlacedNpc");
}

TEST_CASE("PlaceReference refuses unknown bases, non-placeable bases and unknown cells without an undo step") {
    Setup setup;
    const auto missing = setup.backend.placeReference(nlohmann::json::array({
        "Patch.esp", "000800:Base.esm", "000899:Base.esm", transformAt(1.0), nlohmann::json::object()}));
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().type == "PlacedBaseMissing");

    const auto component = setup.backend.placeReference(nlohmann::json::array({
        "Patch.esp", "000800:Base.esm", "000820:Base.esm", transformAt(1.0), nlohmann::json::object()}));
    REQUIRE_FALSE(component.has_value());
    CHECK(component.error().type == "PlacedBaseNotPlaceable");

    const auto noCell = setup.backend.placeReference(nlohmann::json::array({
        "Patch.esp", "000899:Base.esm", "000810:Base.esm", transformAt(1.0), nlohmann::json::object()}));
    REQUIRE_FALSE(noCell.has_value());
    CHECK(noCell.error().type == "PlacedCellNotFound");

    CHECK(parseStringResult(setup.backend.getCellEditHistory(kPatch)).at("undoCount") == 0);
}

TEST_CASE("PlaceReference refuses a deleted base without an undo step") {
    Setup setup;
    const auto deleted = setup.backend.placeReference(nlohmann::json::array({
        "Patch.esp", "000800:Base.esm", "000850:Base.esm", transformAt(1.0), nlohmann::json::object()}));
    REQUIRE_FALSE(deleted.has_value());
    CHECK(deleted.error().type == "PlacedBaseDeleted");
    CHECK(parseStringResult(setup.backend.getCellEditHistory(kPatch)).at("undoCount") == 0);
}

TEST_CASE("PlaceReferences adds a base owner master that the patch lacks") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", placeablePlugin());
    writeBytes(root / "Props.esm", propsPlugin());
    fo4::test::ByteWriter loose;
    writeHeader(loose, {});
    writeBytes(root / "Loose.esp", loose.bytes);

    fo4ide::plugin::RadiclePluginBackend backend;
    const auto environment = nlohmann::json{{"plugins", nlohmann::json::array({
        pluginEntry("Base.esm", root / "Base.esm"),
        pluginEntry("Props.esm", root / "Props.esm"),
        pluginEntry("Loose.esp", root / "Loose.esp")})}};
    REQUIRE(backend.invoke("environment.LoadMo2", environment).has_value());

    const auto placed = parseStringResult(backend.placeReferences(nlohmann::json::array({
        "Loose.esp", "000800:Base.esm", batchOf(1, "000810:Props.esm").dump(), nlohmann::json::object()})));
    REQUIRE(placed.at("created").size() == 1);
    REQUIRE(placed.at("references").size() == 1);
    CHECK(placed.at("references").at(0).at("baseFormKey") == "000810:Props.esm");
}

TEST_CASE("Cell edits and their undo keep the base-object index without a rebuild") {
    Setup setup;
    parseStringResult(setup.backend.listBaseObjects(nlohmann::json::array({nlohmann::json::object()})));
    const auto built = setup.backend.testBaseIndexBuilds();

    REQUIRE(setup.backend.placeReference(nlohmann::json::array({
        "Patch.esp", "000800:Base.esm", "000810:Base.esm", transformAt(5.0), nlohmann::json::object()})).has_value());
    const auto afterPlace = parseStringResult(setup.backend.listBaseObjects(nlohmann::json::array({
        {{"query", "gun"}, {"changedBy", "Base.esm"}}})));
    CHECK(afterPlace.at("total") == 1);
    CHECK(setup.backend.testBaseIndexBuilds() == built);

    REQUIRE(setup.backend.undoCellEdit(kPatch).has_value());
    const auto afterUndo = parseStringResult(setup.backend.listBaseObjects(nlohmann::json::array({
        {{"activePlugin", "Base.esm"}, {"sortBy", "plugin"}}})));
    CHECK(afterUndo.at("total") == 3);
    const auto details = parseStringResult(setup.backend.assetOperation(
        "GetAssetDetails", nlohmann::json::array({"", "PartA"})));
    CHECK(details.at("editorId") == "PartA");
    CHECK(setup.backend.testBaseIndexBuilds() == built);

    REQUIRE(setup.backend.redoCellEdit(kPatch).has_value());
    REQUIRE(setup.backend.undoCellEdit(kPatch).has_value());
    CHECK(setup.backend.testBaseIndexBuilds() == built);
}

TEST_CASE("Creating a base record rebuilds the base-object index and the record is listed") {
    Setup setup;
    parseStringResult(setup.backend.listBaseObjects(nlohmann::json::array({nlohmann::json::object()})));
    const auto built = setup.backend.testBaseIndexBuilds();

    const nlohmann::json payload{{"editorId", "GardenArmor"}, {"maleWorldModel", "Meshes\\Armor\\Male.nif"}};
    REQUIRE(setup.backend.invokeBackend("CreateRecord", nlohmann::json::array({"Patch.esp", "ARMO", payload})).has_value());

    const auto listed = parseStringResult(setup.backend.listBaseObjects(nlohmann::json::array({
        {{"type", "ARMO"}}})));
    REQUIRE(listed.at("total") == 1);
    CHECK(listed.at("items").at(0).at("editorId") == "GardenArmor");
    CHECK(setup.backend.testBaseIndexBuilds() == built + 1);
}

namespace {

const std::string kPlayerName = "ZedPlayerName";

nlohmann::json blueprintItem(const std::string& plugin, const std::string& formId, double x, double rotZ = 0.0,
                             double scale = 1.0) {
    return {{"name", "Thing"}, {"plugin_name", plugin}, {"FormID", formId}, {"posX", x}, {"posY", 2.0}, {"posZ", 3.0},
            {"rotX", 0.0}, {"rotY", 0.0}, {"rotZ", rotZ}, {"Scale", scale}, {"ConnectedObjects", ""}, {"ExtraData", ""}};
}

std::filesystem::path writeBlueprint(const std::filesystem::path& root, nlohmann::json items,
                                     const std::string& cellId = "000800") {
    const nlohmann::json document{{"header", {{"cell_id", cellId}, {"cell_plugin", "Base.esm"}, {"isInterior", 1},
                                              {"player_name", kPlayerName}, {"settlement_name", "Test Camp"}}},
                                  {"items", std::move(items)}};
    const auto path = root / "camp.json";
    std::ofstream out(path, std::ios::binary);
    out << document.dump();
    return path;
}

nlohmann::json campItems() {
    return nlohmann::json::array({
        blueprintItem("Base.esm", "000810", 100.0, 180.0, 1.5),
        blueprintItem("Base.esm", "000840", 200.0),
        blueprintItem("Base.esm", "000820", 300.0),
        blueprintItem("Base.esm", "000899", 400.0),
        blueprintItem("Missing.esp", "000810", 500.0),
    });
}

nlohmann::json importArgs(const std::filesystem::path& blueprint, const nlohmann::json& cellId = "",
                          const nlohmann::json& dryRun = nlohmann::json()) {
    return nlohmann::json::array({blueprint.string(), "Patch.esp", cellId, dryRun});
}

std::size_t undoCount(Setup& setup) {
    return parseStringResult(setup.backend.getCellEditHistory(kPatch)).at("undoCount").get<std::size_t>();
}

}  // namespace

// Must catch: a blueprint import that places on the first call (the dry run must be the default), and a dry run that stages an undo step.
TEST_CASE("ImportSettlementBlueprint defaults to a dry run that lists placements and skips and stages nothing") {
    Setup setup;
    const auto path = writeBlueprint(setup.root, campItems());
    const auto result = setup.backend.importSettlementBlueprint(importArgs(path));
    REQUIRE(result.has_value());
    const auto report = parseStringResult(result);
    CHECK(report.at("dryRun") == true);
    CHECK(report.at("settlementName") == "Test Camp");
    CHECK(report.at("cellFormKey") == "000800:Base.esm");
    CHECK(report.at("itemCount") == 5);
    CHECK(report.at("placeCount") == 2);
    CHECK(report.at("skippedCount") == 3);
    CHECK(report.at("skippedByReason") == nlohmann::json({{"not_placeable", 1}, {"plugin_missing", 1}, {"record_missing", 1}}));
    CHECK(report.at("placements").size() == 2);
    CHECK(report.at("skipped").size() == 3);
    CHECK(report.at("connectedObjectsSkipped") == 0);
    CHECK(result->get<std::string>().find(kPlayerName) == std::string::npos);
    CHECK(undoCount(setup) == 0);
    CHECK(parseStringResult(setup.backend.getPlacedReferences(kCell)).at("references").size() == 1);
}

// Must catch: degrees stored as-is, items placed one undo step each, or a placement path that bypasses undo and redo.
TEST_CASE("ImportSettlementBlueprint places the mapped items as one undo step with radian rotations") {
    Setup setup;
    const auto path = writeBlueprint(setup.root, campItems());
    const auto result = setup.backend.importSettlementBlueprint(importArgs(path, "", false));
    REQUIRE(result.has_value());
    const auto report = parseStringResult(result);
    CHECK(report.at("dryRun") == false);
    CHECK(report.at("created") == 2);
    CHECK(result->get<std::string>().find(kPlayerName) == std::string::npos);
    CHECK(undoCount(setup) == 1);

    const auto listed = parseStringResult(setup.backend.getPlacedReferences(kCell)).at("references");
    REQUIRE(listed.size() == 3);
    std::size_t found = 0;
    for (const auto& reference : listed) {
        if (reference.at("baseFormKey") != "000810:Base.esm" || reference.at("formKey") == "000801:Base.esm") continue;
        ++found;
        CHECK(reference.at("position").at("x") == 100.0);
        CHECK(std::abs(reference.at("rotation").at("z").get<double>() - std::numbers::pi) < 1e-5);
        CHECK(std::abs(reference.at("scale").get<double>() - 1.5) < 1e-5);
    }
    CHECK(found == 1);

    REQUIRE(setup.backend.undoCellEdit(kPatch).has_value());
    CHECK(parseStringResult(setup.backend.getPlacedReferences(kCell)).at("references").size() == 1);
    REQUIRE(setup.backend.redoCellEdit(kPatch).has_value());
    CHECK(parseStringResult(setup.backend.getPlacedReferences(kCell)).at("references").size() == 3);
}

// Must catch: an unloaded header cell, an unloaded patch on a real placement, an unreadable file or an all-skipped blueprint ending in a silent success or a partial write.
TEST_CASE("ImportSettlementBlueprint refuses a missing cell, patch or file and a blueprint with nothing to place") {
    Setup setup;
    const auto lost = writeBlueprint(setup.root, campItems(), "000999");
    const auto noCell = setup.backend.importSettlementBlueprint(importArgs(lost));
    REQUIRE_FALSE(noCell.has_value());
    CHECK(noCell.error().type == "BlueprintCellNotFound");
    const auto chosen = setup.backend.importSettlementBlueprint(importArgs(lost, "000800:Base.esm"));
    REQUIRE(chosen.has_value());
    CHECK(parseStringResult(chosen).at("placeCount") == 2);

    const auto badPatch = setup.backend.importSettlementBlueprint(
        nlohmann::json::array({lost.string(), "Nope.esp", "000800:Base.esm", false}));
    REQUIRE_FALSE(badPatch.has_value());
    CHECK(badPatch.error().type == "TargetPluginNotLoaded");

    const auto noFile = setup.backend.importSettlementBlueprint(importArgs(setup.root / "absent.json"));
    REQUIRE_FALSE(noFile.has_value());
    CHECK(noFile.error().type == "BlueprintInvalid");

    const auto none = writeBlueprint(setup.root, nlohmann::json::array({blueprintItem("Base.esm", "000820", 1.0)}));
    const auto empty = setup.backend.importSettlementBlueprint(importArgs(none, "", false));
    REQUIRE_FALSE(empty.has_value());
    CHECK(empty.error().type == "BlueprintNothingToPlace");
    CHECK(undoCount(setup) == 0);
}

// Must catch: a tool or RPC route that is not wired, a catalog default that places without a dry run, and the player name appearing in a tool reply.
TEST_CASE("import_settlement_blueprint is reachable through the cell target and the MCP catalog with a default dry run") {
    Setup setup;
    fo4ide::settings::SharedSettings settings([&] {
        fo4ide::settings::Settings value;
        value.mo2InstancePath = setup.root;
        return value;
    }());
    fo4ide::rpc::Dispatcher rpc;
    fo4ide::mcp::Registry registry;
    REQUIRE(rpc.registerTarget("cell", std::make_shared<fo4ide::app::PluginBackendTarget>(setup.backend, "cell")).has_value());
    REQUIRE(fo4ide::app::registerCatalogTools(registry, rpc, {}, settings,
                                              [] { return std::vector<std::filesystem::path>{}; }));
    const auto path = writeBlueprint(setup.root, campItems());

    const auto dry = registry.call("import_settlement_blueprint", {{"blueprint_path", path.string()}, {"patch_plugin", "Patch.esp"}});
    CHECK_FALSE(dry.isError);
    CHECK(dry.text.find("\"dryRun\":true") != std::string::npos);
    CHECK(dry.text.find(kPlayerName) == std::string::npos);
    CHECK(undoCount(setup) == 0);

    const auto placed = registry.call("import_settlement_blueprint",
                                      {{"blueprint_path", path.string()}, {"patch_plugin", "Patch.esp"}, {"dry_run", false}});
    CHECK_FALSE(placed.isError);
    CHECK(placed.text.find("\"created\":2") != std::string::npos);
    CHECK(placed.text.find(kPlayerName) == std::string::npos);
    CHECK(undoCount(setup) == 1);
}

// Must catch: the shared placement path losing its per-item cell, which would send an exterior settlement into one cell and fail the whole batch.
TEST_CASE("PlaceReferences honours a per-item cell and still caps a public batch at 200") {
    Setup setup;
    auto items = batchOf(2, "000810:Base.esm");
    items[1]["cell"] = "000800:Base.esm";
    const auto placed = parseStringResult(setup.backend.placeReferences(nlohmann::json::array({
        "Patch.esp", "000800:Base.esm", items, nlohmann::json::object()})));
    CHECK(placed.at("created").size() == 2);

    items[1]["cell"] = "000999:Base.esm";
    const auto refused = setup.backend.placeReferences(nlohmann::json::array({
        "Patch.esp", "000800:Base.esm", items, nlohmann::json::object()}));
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().type == "PlacedCellNotFound");

    const auto tooMany = setup.backend.placeReferences(nlohmann::json::array({
        "Patch.esp", "000800:Base.esm", batchOf(201, "000810:Base.esm"), nlohmann::json::object()}));
    REQUIRE_FALSE(tooMany.has_value());
    CHECK(tooMany.error().type == "PlacedObjectArgumentsMissing");
}

// Must catch: an exterior settlement sent whole to one cell (the placement path refuses a reference outside its cell grid), and an item with no cell vanishing without a report.
TEST_CASE("ImportSettlementBlueprint places exterior items in the cell at their grid position and reports the rest") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", exteriorCellPlugin());
    writeBytes(root / "Patch.esp", patchOverBase());
    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());

    const auto path = writeBlueprint(root,
                                     nlohmann::json::array({blueprintItem("Base.esm", "000810", 100.0),
                                                            blueprintItem("Base.esm", "000810", 9000.0)}),
                                     "000901");
    const auto result = backend.importSettlementBlueprint(importArgs(path, "", false));
    REQUIRE(result.has_value());
    const auto report = parseStringResult(result);
    CHECK(report.at("interior") == false);
    CHECK(report.at("created") == 1);
    CHECK(report.at("skippedByReason") == nlohmann::json({{"no_cell", 1}}));
    CHECK(parseStringResult(backend.getPlacedReferences(nlohmann::json::array({"000901:Base.esm"}))).at("references").size() == 2);
}
