#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4/localization/strings.hpp>
#include <fo4/plugin/writer.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "RadiclePluginCellFixture.hpp"

using namespace cell_fixture;

namespace {

std::vector<std::byte> lockBasePlugin() {
    fo4::test::ByteWriter out;
    writeHeader(out, {});
    const auto statTop = fo4::test::begin_group(out, "STAT", 0);
    const auto stat = fo4::test::begin_record(out, "STAT", 0, 0x00000810u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"PartA\0", 6});
    fo4::test::write_subrecord(out, "MODL", std::string_view{"Meshes\\PartA.nif\0", 17});
    fo4::test::end_record(out, stat);
    fo4::test::end_group(out, statTop);
    const auto keyTop = fo4::test::begin_group(out, "KEYM", 0);
    const auto key = fo4::test::begin_record(out, "KEYM", 0, 0x00000820u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"TestKey\0", 8});
    fo4::test::end_record(out, key);
    fo4::test::end_group(out, keyTop);
    const auto npcTop = fo4::test::begin_group(out, "NPC_", 0);
    const auto npc = fo4::test::begin_record(out, "NPC_", 0, 0x00000830u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"TestNpc\0", 8});
    fo4::test::end_record(out, npc);
    fo4::test::end_group(out, npcTop);
    const auto factTop = fo4::test::begin_group(out, "FACT", 0);
    const auto fact = fo4::test::begin_record(out, "FACT", 0, 0x00000840u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"TestFaction\0", 12});
    fo4::test::end_record(out, fact);
    fo4::test::end_group(out, factTop);
    const auto keywordTop = fo4::test::begin_group(out, "KYWD", 0);
    const auto keyword = fo4::test::begin_record(out, "KYWD", 0, 0x00000850u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"TestKeyword\0", 12});
    fo4::test::end_record(out, keyword);
    fo4::test::end_group(out, keywordTop);
    const auto doorTop = fo4::test::begin_group(out, "DOOR", 0);
    const auto door = fo4::test::begin_record(out, "DOOR", 0, 0x00000860u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"TestDoor\0", 9});
    fo4::test::end_record(out, door);
    fo4::test::end_group(out, doorTop);
    const auto layerTop = fo4::test::begin_group(out, "LAYR", 0);
    const auto layer = fo4::test::begin_record(out, "LAYR", 0, 0x00000880u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"TestLayer\0", 10});
    fo4::test::end_record(out, layer);
    fo4::test::end_group(out, layerTop);
    writeInteriorCell(out, 0x00000870u, 0x00000871u, 0x00000860u);
    return out.bytes;
}

std::vector<std::byte> flagSourcePlugin() {
    fo4::test::ByteWriter out;
    writeHeader(out, {"Base.esm"});
    writeInteriorCell(out, 0x00000800u, 0x00000801u, 0x00000810u);
    return out.bytes;
}

std::vector<std::byte> localizedSourcePlugin() {
    auto bytes = flagSourcePlugin();
    constexpr std::size_t k_flags_offset = 8;
    bytes[k_flags_offset] = std::byte{0x80};
    return bytes;
}

void writeFixture(const std::filesystem::path& root) {
    writeBytes(root / "Base.esm", lockBasePlugin());
    writeBytes(root / "Source.esp", flagSourcePlugin());
    writeBytes(root / "Patch.esp", patchPlugin());
}

nlohmann::json referenceDetails(fo4ide::plugin::RadiclePluginBackend& backend, const char* key = "000801:Base.esm") {
    return parseStringResult(backend.getReferenceDetails(nlohmann::json::array({key})));
}

std::string editRefusalType(fo4ide::plugin::RadiclePluginBackend& backend, const nlohmann::json& changes) {
    const auto result = backend.editPlacedReference(nlohmann::json::array({"000801:Base.esm", "Patch.esp", changes}));
    return result.has_value() ? std::string{} : result.error().type;
}

nlohmann::json optionFor(const nlohmann::json& details, std::uint32_t bit) {
    for (const auto& option : details.at("flags").at("options")) {
        if (option.at("bit") == bit) return option;
    }
    return nullptr;
}

}  // namespace

TEST_CASE("Native placed reference flags set and clear Initially Disabled and undo restores them") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto patchView = nlohmann::json::array({"Patch.esp"});
    REQUIRE(backend.editPlacedReference(nlohmann::json::array({
        "000801:Base.esm", "Patch.esp", nlohmann::json{{"flags", 0x800}}
    })).has_value());
    CHECK(referenceDetails(backend).at("flags").at("raw") == 0x800);
    CHECK(referenceDetails(backend).at("flags").at("initiallyDisabled") == true);
    CHECK(optionFor(referenceDetails(backend), 11).at("editable") == true);
    CHECK(optionFor(referenceDetails(backend), 10).at("editable") == false);

    REQUIRE(backend.editPlacedReference(nlohmann::json::array({
        "000801:Base.esm", "Patch.esp", nlohmann::json{{"flags", 0}}
    })).has_value());
    CHECK(referenceDetails(backend).at("flags").at("raw") == 0);
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 2);

    REQUIRE(backend.undoCellEdit(patchView).has_value());
    CHECK(referenceDetails(backend).at("flags").at("raw") == 0x800);
}

TEST_CASE("Native placed reference flags refuse unknown, persistent, deleted and compressed bits without staging") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto patchView = nlohmann::json::array({"Patch.esp"});
    CHECK(editRefusalType(backend, {{"flags", 0x4}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"flags", 0x400}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"flags", 0x20}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"flags", 0x40000}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"flags", 0xFFFFFFFFu}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"flags", 4294967296.0}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"flags", -1}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"flags", 1.5}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"flags", "800"}}) == "PlacedEditArgumentsMissing");

    CHECK(referenceDetails(backend).at("flags").at("raw") == 0);
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 0);
}

TEST_CASE("Native placed reference lock set and clear write and remove the XLOC and undo restores it") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto patchView = nlohmann::json::array({"Patch.esp"});
    CHECK(referenceDetails(backend).at("lock").is_null());

    REQUIRE(backend.editPlacedReference(nlohmann::json::array({
        "000801:Base.esm", "Patch.esp", nlohmann::json{{"lock", {{"level", 75}, {"key", "000820:Base.esm"}, {"flags", 4}}}}
    })).has_value());
    const auto locked = referenceDetails(backend).at("lock");
    CHECK(locked.at("level") == 75);
    CHECK(locked.at("levelName") == "Expert");
    CHECK(locked.at("key").at("formKey") == "000820:Base.esm");
    CHECK(locked.at("flags") == 4);

    REQUIRE(backend.editPlacedReference(nlohmann::json::array({
        "000801:Base.esm", "Patch.esp", nlohmann::json{{"lock", nullptr}}
    })).has_value());
    CHECK(referenceDetails(backend).at("lock").is_null());
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 2);

    REQUIRE(backend.undoCellEdit(patchView).has_value());
    CHECK(referenceDetails(backend).at("lock").at("level") == 75);
}

TEST_CASE("Native placed reference lock refuses unnamed levels and non-KEYM keys without staging") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto patchView = nlohmann::json::array({"Patch.esp"});
    CHECK(editRefusalType(backend, {{"lock", {{"level", 2}}}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"lock", {{"level", 75}, {"key", "000810:Base.esm"}}}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"lock", {{"level", 75}, {"key", "000899:Base.esm"}}}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"lock", {{"level", 256}}}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"lock", {{"key", "000820:Base.esm"}}}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"lock", {{"level", 75}, {"key", 820}}}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"lock", "Expert"}}) == "PlacedEditArgumentsMissing");

    CHECK(referenceDetails(backend).at("lock").is_null());
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 0);
}

TEST_CASE("Native placed reference flags and lock apply as one undo step on an overridden master reference") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto patchView = nlohmann::json::array({"Patch.esp"});
    const auto edited = parseStringResult(backend.editPlacedReference(nlohmann::json::array({
        "000801:Base.esm", "Patch.esp",
        nlohmann::json{{"flags", 0x800}, {"lock", {{"level", 50}, {"key", "000820:Base.esm"}, {"flags", 0}}}}
    })));
    CHECK_FALSE(edited.at("copiedFrom").get<std::string>().empty());

    const auto details = referenceDetails(backend);
    CHECK(details.at("winningPlugin") == "Patch.esp");
    CHECK(details.at("flags").at("raw") == 0x800);
    CHECK(details.at("lock").at("levelName") == "Advanced");
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 1);

    REQUIRE(backend.undoCellEdit(patchView).has_value());
    const auto reverted = referenceDetails(backend);
    CHECK(reverted.at("flags").at("raw") == 0);
    CHECK(reverted.at("lock").is_null());
}

TEST_CASE("Native placed reference ownership sets an NPC owner, clears it and undo restores it") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto patchView = nlohmann::json::array({"Patch.esp"});
    CHECK(referenceDetails(backend).at("ownership").is_null());

    REQUIRE(backend.editPlacedReference(nlohmann::json::array({
        "000801:Base.esm", "Patch.esp", nlohmann::json{{"ownership", {{"owner", "000830:Base.esm"}, {"noCrime", true}}}}
    })).has_value());
    const auto owned = referenceDetails(backend);
    CHECK(owned.at("ownership").at("owner").at("formKey") == "000830:Base.esm");
    CHECK(owned.at("ownership").at("noCrime") == true);
    CHECK(owned.at("factionRank").is_null());

    REQUIRE(backend.editPlacedReference(nlohmann::json::array({
        "000801:Base.esm", "Patch.esp", nlohmann::json{{"ownership", nullptr}}
    })).has_value());
    CHECK(referenceDetails(backend).at("ownership").is_null());
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 2);

    REQUIRE(backend.undoCellEdit(patchView).has_value());
    CHECK(referenceDetails(backend).at("ownership").at("owner").at("formKey") == "000830:Base.esm");
}

TEST_CASE("Native placed reference ownership sets a faction owner with rank and refuses rank on other owners") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto patchView = nlohmann::json::array({"Patch.esp"});
    REQUIRE(backend.editPlacedReference(nlohmann::json::array({
        "000801:Base.esm", "Patch.esp", nlohmann::json{{"ownership", {{"owner", "000840:Base.esm"}, {"rank", 2}}}}
    })).has_value());
    const auto details = referenceDetails(backend);
    CHECK(details.at("ownership").at("owner").at("formKey") == "000840:Base.esm");
    CHECK(details.at("factionRank") == 2);
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 1);

    CHECK(editRefusalType(backend, {{"ownership", {{"owner", "000830:Base.esm"}, {"rank", 1}}}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"ownership", {{"owner", "000810:Base.esm"}}}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"ownership", {{"owner", "000820:Base.esm"}}}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"ownership", {{"owner", "000899:Base.esm"}}}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"ownership", {{"rank", 1}}}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"ownership", {{"owner", "000840:Base.esm"}, {"rank", 1.5}}}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"ownership", {{"owner", "000840:Base.esm"}, {"noCrime", "yes"}}}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"ownership", "000840:Base.esm"}}) == "PlacedEditArgumentsMissing");

    CHECK(referenceDetails(backend).at("factionRank") == 2);
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 1);
}
TEST_CASE("Native placed reference primitive bounds and colour edit in place and refuse the shape type") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", primitiveCellPlugin());
    writeBytes(root / "Patch.esp", patchPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());

    const auto patchView = nlohmann::json::array({"Patch.esp"});
    CHECK(referenceDetails(backend).at("primitive").at("bounds").at("x") == 512.0);

    REQUIRE(backend.editPlacedReference(nlohmann::json::array({
        "000801:Base.esm", "Patch.esp",
        nlohmann::json{{"primitive", {{"bounds", {{"x", 10.0}, {"y", 20.0}, {"z", 30.0}}}, {"color", {1.0, 0.0, 0.0, 1.0}}}}}
    })).has_value());
    const auto edited = referenceDetails(backend).at("primitive");
    CHECK(edited.at("bounds").at("x") == 10.0);
    CHECK(edited.at("bounds").at("y") == 20.0);
    CHECK(edited.at("bounds").at("z") == 30.0);
    CHECK(edited.at("color")[0] == 1.0);
    CHECK(edited.at("color")[1] == 0.0);
    CHECK(edited.at("color")[3] == 1.0);
    CHECK(edited.at("type") == 1);
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 1);

    CHECK(editRefusalType(backend, {{"primitive", {{"type", 2}}}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"primitive", {{"bounds", {{"x", -1.0}, {"y", 1.0}, {"z", 1.0}}}}}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"primitive", {{"color", {1.0, 0.0, 0.0}}}}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"primitive", {{"bounds", {{"x", 1.0}}}}}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"primitive", nlohmann::json::object()}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"primitive", nullptr}}) == "PlacedEditArgumentsMissing");

    const auto absent = backend.editPlacedReference(nlohmann::json::array({
        "000802:Base.esm", "Patch.esp", nlohmann::json{{"primitive", {{"color", {1.0, 0.0, 0.0, 1.0}}}}}
    }));
    REQUIRE_FALSE(absent.has_value());
    CHECK(absent.error().type == "PlacedReferenceFieldAbsent");
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 1);

    REQUIRE(backend.undoCellEdit(patchView).has_value());
    CHECK(referenceDetails(backend).at("primitive").at("bounds").at("x") == 512.0);
}
TEST_CASE("Native placed reference open by default and ignored by sandbox toggle their markers with undo") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto patchView = nlohmann::json::array({"Patch.esp"});
    CHECK(referenceDetails(backend).at("openByDefault") == false);
    CHECK(referenceDetails(backend).at("ignoredBySandbox") == false);

    REQUIRE(backend.editPlacedReference(nlohmann::json::array({
        "000801:Base.esm", "Patch.esp", nlohmann::json{{"openByDefault", true}, {"ignoredBySandbox", true}}
    })).has_value());
    CHECK(referenceDetails(backend).at("openByDefault") == true);
    CHECK(referenceDetails(backend).at("ignoredBySandbox") == true);

    REQUIRE(backend.editPlacedReference(nlohmann::json::array({
        "000801:Base.esm", "Patch.esp", nlohmann::json{{"openByDefault", false}}
    })).has_value());
    CHECK(referenceDetails(backend).at("openByDefault") == false);
    CHECK(referenceDetails(backend).at("ignoredBySandbox") == true);
    CHECK(editRefusalType(backend, {{"openByDefault", "yes"}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"ignoredBySandbox", 1}}) == "PlacedEditArgumentsMissing");
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 2);

    REQUIRE(backend.undoCellEdit(patchView).has_value());
    CHECK(referenceDetails(backend).at("openByDefault") == true);
    CHECK(referenceDetails(backend).at("ignoredBySandbox") == true);
}
TEST_CASE("Native placed reference linked references replace the XLKR list and refuse wrong targets") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto patchView = nlohmann::json::array({"Patch.esp"});
    REQUIRE(backend.editPlacedReference(nlohmann::json::array({
        "000801:Base.esm", "Patch.esp",
        nlohmann::json{{"linkedReferences", nlohmann::json::array({
            {{"keyword", "000850:Base.esm"}, {"reference", "000801:Base.esm"}},
            {{"keyword", nullptr}, {"reference", "000801:Base.esm"}},
        })}}
    })).has_value());
    const auto linked = referenceDetails(backend).at("linkedReferences");
    REQUIRE(linked.size() == 2);
    CHECK(linked[0].at("keyword").at("formKey") == "000850:Base.esm");
    CHECK(linked[0].at("reference").at("formKey") == "000801:Base.esm");
    CHECK(linked[1].at("keyword").is_null());

    const auto refused = [&](nlohmann::json entry) {
        return editRefusalType(backend, {{"linkedReferences", nlohmann::json::array({entry})}});
    };
    CHECK(refused({{"keyword", "000820:Base.esm"}, {"reference", "000801:Base.esm"}}) == "PlacedEditInvalid");
    CHECK(refused({{"keyword", "000899:Base.esm"}, {"reference", "000801:Base.esm"}}) == "PlacedEditInvalid");
    CHECK(refused({{"keyword", nullptr}, {"reference", "000810:Base.esm"}}) == "PlacedEditInvalid");
    CHECK(refused({{"keyword", nullptr}, {"reference", "000899:Base.esm"}}) == "PlacedEditInvalid");
    CHECK(refused({{"keyword", nullptr}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"linkedReferences", "000801:Base.esm"}}) == "PlacedEditArgumentsMissing");

    REQUIRE(backend.editPlacedReference(nlohmann::json::array({
        "000801:Base.esm", "Patch.esp", nlohmann::json{{"linkedReferences", nlohmann::json::array()}}
    })).has_value());
    CHECK(referenceDetails(backend).at("linkedReferences").empty());
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 2);

    REQUIRE(backend.undoCellEdit(patchView).has_value());
    CHECK(referenceDetails(backend).at("linkedReferences").size() == 2);
}
TEST_CASE("Native placed reference comments set and clear the MNAM and undo restores it") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto patchView = nlohmann::json::array({"Patch.esp"});
    CHECK(referenceDetails(backend).at("comments").is_null());
    REQUIRE(backend.editPlacedReference(nlohmann::json::array({
        "000801:Base.esm", "Patch.esp", nlohmann::json{{"comments", "Checked"}}
    })).has_value());
    CHECK(referenceDetails(backend).at("comments") == "Checked");

    REQUIRE(backend.editPlacedReference(nlohmann::json::array({
        "000801:Base.esm", "Patch.esp", nlohmann::json{{"comments", nullptr}}
    })).has_value());
    CHECK(referenceDetails(backend).at("comments").is_null());
    CHECK(editRefusalType(backend, {{"comments", 5}}) == "PlacedEditArgumentsMissing");
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 2);

    REQUIRE(backend.undoCellEdit(patchView).has_value());
    CHECK(referenceDetails(backend).at("comments") == "Checked");
}

TEST_CASE("Native placed reference teleport refuses non-door targets and a reference that is not a door") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto patchView = nlohmann::json::array({"Patch.esp"});
    const nlohmann::json destination{{"x", 1.0}, {"y", 2.0}, {"z", 3.0}};
    const nlohmann::json rotation{{"x", 0.0}, {"y", 0.0}, {"z", 90.0}};
    const auto teleport = [&](const std::string& door) {
        return nlohmann::json{{"teleport", {{"door", door}, {"position", destination}, {"rotation", rotation}}}};
    };
    CHECK(editRefusalType(backend, teleport("000810:Base.esm")) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, teleport("000820:Base.esm")) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, teleport("000899:Base.esm")) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, teleport("000860:Base.esm")) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, teleport("000801:Base.esm")) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, teleport("000871:Base.esm")) == "PlacedEditInvalid");
    auto withFlags = teleport("000801:Base.esm");
    withFlags["teleport"]["flags"] = -1;
    CHECK(editRefusalType(backend, withFlags) == "PlacedEditArgumentsMissing");
    auto withInterior = teleport("000871:Base.esm");
    withInterior["teleport"]["transitionInterior"] = "000810:Base.esm";
    CHECK(editRefusalType(backend, withInterior) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"teleport", {{"door", "000860:Base.esm"}, {"position", destination}}}}) == "PlacedEditArgumentsMissing");
    // Detects: a number too large for a float being written to the record as infinity instead of refused.
    CHECK(editRefusalType(backend, {{"teleport", {{"door", "000860:Base.esm"}, {"position", {{"x", 1e300}, {"y", 2.0}, {"z", 3.0}}}, {"rotation", rotation}}}}) == "PlacedEditArgumentsMissing");
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 0);
}

TEST_CASE("Native placed reference teleport is added to a door without XTEL, removed with null and undone") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto patchView = nlohmann::json::array({"Patch.esp"});
    const auto editDoor = [&](const nlohmann::json& changes) {
        const auto result = backend.editPlacedReference(nlohmann::json::array({"000871:Base.esm", "Patch.esp", changes}));
        return result.has_value() ? std::string{} : result.error().type;
    };
    REQUIRE(referenceDetails(backend, "000871:Base.esm").at("teleport").is_null());
    CHECK(editDoor({{"teleport", nullptr}}) == "PlacedReferenceFieldAbsent");

    const nlohmann::json added{{"teleport", {
        {"door", "000871:Base.esm"},
        {"position", {{"x", 10.0}, {"y", 20.0}, {"z", 30.0}}},
        {"rotation", {{"x", 0.0}, {"y", 0.0}, {"z", 180.0}}},
        {"flags", 2},
    }}};
    REQUIRE(editDoor(added).empty());
    const auto teleport = referenceDetails(backend, "000871:Base.esm").at("teleport");
    REQUIRE(teleport.is_object());
    CHECK(teleport.at("door").at("formKey") == "000871:Base.esm");
    CHECK(teleport.at("position").at("y") == 20.0);
    CHECK(teleport.at("rotation").at("z") == 180.0);
    CHECK(teleport.at("flags") == 2);
    CHECK(teleport.at("transitionInterior").is_null());

    CHECK(editDoor({{"teleport", nullptr}}).empty());
    CHECK(referenceDetails(backend, "000871:Base.esm").at("teleport").is_null());
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 2);

    REQUIRE(backend.undoCellEdit(patchView).has_value());
    CHECK(referenceDetails(backend, "000871:Base.esm").at("teleport").at("flags") == 2);
    REQUIRE(backend.undoCellEdit(patchView).has_value());
    CHECK(referenceDetails(backend, "000871:Base.esm").at("teleport").is_null());
}

TEST_CASE("Native placed reference paired edits apply as one undo step or not at all") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto patchView = nlohmann::json::array({"Patch.esp"});
    const auto undoCount = [&] { return parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount"); };
    const nlohmann::json badPair{{"formKey", "000871:Base.esm"}, {"changes", {{"enableParent", {{"parent", "000810:Base.esm"}, {"flags", 0}}}}}};
    CHECK(editRefusalType(backend, {{"comments", "Main"}, {"paired", {badPair}}}) == "PlacedEditInvalid");
    CHECK(undoCount() == 0);
    CHECK(referenceDetails(backend).at("comments").is_null());
    CHECK(editRefusalType(backend, {{"comments", "Main"}, {"paired", "000871:Base.esm"}}) == "PlacedEditArgumentsMissing");
    const nlohmann::json nested{{"formKey", "000871:Base.esm"}, {"changes", {{"comments", "x"}, {"paired", nlohmann::json::array()}}}};
    CHECK(editRefusalType(backend, {{"comments", "Main"}, {"paired", {nested}}}) == "PlacedEditArgumentsMissing");

    const nlohmann::json pair{{"formKey", "000871:Base.esm"}, {"changes", {{"comments", "Paired"}}}};
    CHECK(editRefusalType(backend, {{"comments", "Main"}, {"paired", {pair}}}).empty());
    CHECK(referenceDetails(backend).at("comments") == "Main");
    CHECK(referenceDetails(backend, "000871:Base.esm").at("comments") == "Paired");
    CHECK(undoCount() == 1);

    REQUIRE(backend.undoCellEdit(patchView).has_value());
    CHECK(referenceDetails(backend).at("comments").is_null());
    CHECK(referenceDetails(backend, "000871:Base.esm").at("comments").is_null());
}

TEST_CASE("Native placed reference enable parent accepts a placed reference and refuses other records") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto patchView = nlohmann::json::array({"Patch.esp"});
    CHECK(editRefusalType(backend, {{"enableParent", {{"parent", "000810:Base.esm"}, {"flags", 0}}}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"enableParent", {{"parent", "000899:Base.esm"}, {"flags", 0}}}}) == "PlacedEditInvalid");
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 0);

    CHECK(editRefusalType(backend, {{"enableParent", {{"parent", "000801:Base.esm"}, {"flags", 3}}}}).empty());
    const auto parent = referenceDetails(backend).at("enableParent");
    CHECK(parent.at("flags") == 3);
    CHECK(parent.at("setOppositeToParent") == true);
    CHECK(parent.at("popIn") == true);
    CHECK(editRefusalType(backend, {{"enableParent", nullptr}}).empty());
    CHECK(referenceDetails(backend).at("enableParent").is_null());
}

TEST_CASE("Native placed reference field groups write count and level modifier and refuse bad groups") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto patchView = nlohmann::json::array({"Patch.esp"});
    const auto list = [](const char* signature, nlohmann::json value) {
        return nlohmann::json::array({nlohmann::json::array({signature, std::move(value)})});
    };
    CHECK(!editRefusalType(backend, {{"fields", {{"nonsense", nlohmann::json::array()}}}}).empty());
    CHECK(!editRefusalType(backend, {{"fields", {{"count", list("XHLT", 7)}}}}).empty());
    CHECK(!editRefusalType(backend, {{"fields", {{"count", list("XCNT", 1.5)}}}}).empty());
    CHECK(!editRefusalType(backend, {{"fields", nlohmann::json::object()}}).empty());
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 0);

    CHECK(editRefusalType(backend, {{"fields", {{"count", list("XCNT", 7)}, {"levelModifier", list("XLCM", 2)}}}}).empty());
    const auto details = referenceDetails(backend);
    CHECK(details.at("count") == 7);
    CHECK(details.at("levelModifier") == 2);
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 1);
    CHECK(editRefusalType(backend, {{"fields", {{"count", nullptr}}}}).empty());
    CHECK(referenceDetails(backend).at("count").is_null());

    const auto splineOf = [&]() {
        const auto listed = parseStringResult(backend.getPlacedReferences(nlohmann::json::array({"000870:Base.esm"})));
        for (const auto& ref : listed.at("references")) {
            if (ref.at("formKey") == "000871:Base.esm") return ref.at("spline");
        }
        return nlohmann::json(nullptr);
    };
    CHECK(splineOf().is_null());
    REQUIRE(backend.editPlacedReference(nlohmann::json::array({"000871:Base.esm", "Patch.esp", nlohmann::json{
        {"fields", {{"spline", nlohmann::json::array({nlohmann::json::array({"XBSD", 0.5, 3, 64, 0, -8, 1})})}}}
    }})).has_value());
    const auto spline = splineOf();
    CHECK(spline.at("slack") == 0.5);
    CHECK(spline.at("thickness") == 3.0);
    CHECK(spline.at("halfExtents").at("x") == 64.0);
    CHECK(spline.at("halfExtents").at("z") == -8.0);
    CHECK(spline.at("windDetachedEnd") == true);
}

TEST_CASE("Native placed reference script values refuse bad arguments and a reference without scripts") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto patchView = nlohmann::json::array({"Patch.esp"});
    const auto value = [](nlohmann::json entry) { return nlohmann::json::array({std::move(entry)}); };
    CHECK(!editRefusalType(backend, {{"scriptValues", nlohmann::json::array()}}).empty());
    CHECK(!editRefusalType(backend, {{"scriptValues", value({{"script", 0}, {"property", 0}, {"kind", "int"}, {"value", "x"}})}}).empty());
    CHECK(!editRefusalType(backend, {{"scriptValues", value({{"script", 0}, {"property", 0}, {"kind", "blob"}, {"value", 1}})}}).empty());
    CHECK(editRefusalType(backend, {{"scriptValues", value({{"script", 0}, {"property", 0}, {"kind", "int"}, {"value", 1}})}}) == "PlacedEditInvalid");
    CHECK(!editRefusalType(backend, {{"scriptValues", value({{"script", 0}, {"property", 0}, {"path", nlohmann::json::array()}, {"kind", "int"}, {"value", 1}})}}).empty());
    CHECK(!editRefusalType(backend, {{"scriptValues", value({{"script", 0}, {"property", 0}, {"path", {0}}, {"element", 1}, {"kind", "int"}, {"value", 1}})}}).empty());
    CHECK(editRefusalType(backend, {{"scriptValues", value({{"script", 0}, {"property", 0}, {"element", 0}, {"kind", "int"}, {"value", 1}})}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"scriptValues", value({{"script", 0}, {"property", 0}, {"element", "x"}, {"kind", "int"}, {"value", 1}})}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"scriptValues", value({{"script", 0}, {"property", 0}, {"element", -1}, {"kind", "int"}, {"value", 1}})}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"scriptValues", value({{"script", 1.5}, {"property", 0}, {"kind", "int"}, {"value", 1}})}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"scriptValues", value({{"script", 0}, {"kind", "int"}, {"value", 1}})}}) == "PlacedEditArgumentsMissing");
    CHECK(!editRefusalType(backend, {{"scriptValues", value({{"script", 0}, {"property", 0}, {"path", {-1}}, {"kind", "int"}, {"value", 1}})}}).empty());
    CHECK(editRefusalType(backend, {{"scriptValues", value({{"script", 0}, {"property", 0}, {"path", {0}}, {"kind", "int"}, {"value", 1}})}}) == "PlacedEditInvalid");
    CHECK(!editRefusalType(backend, {{"scriptArrays", nlohmann::json::array()}}).empty());
    CHECK(!editRefusalType(backend, {{"scriptArrays", value({{"script", 0}, {"property", 0}, {"op", "insert"}})}}).empty());
    CHECK(!editRefusalType(backend, {{"scriptArrays", value({{"script", 0}, {"property", 0}, {"op", "remove"}})}}).empty());
    CHECK(editRefusalType(backend, {{"scriptArrays", value({{"script", 0}, {"property", 0}, {"op", "remove"}, {"index", "x"}})}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"scriptArrays", value({{"script", 0}, {"property", 0}, {"op", "remove"}, {"index", -1}})}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"scriptArrays", value({{"property", 0}, {"op", "remove"}, {"index", 0}})}}) == "PlacedEditArgumentsMissing");
    CHECK(!editRefusalType(backend, {{"scriptArrays", value({{"script", 0}, {"property", 0}, {"op", "append"}, {"value", 1}})}}).empty());
    CHECK(!editRefusalType(backend, {{"scriptArrays", value({{"script", 0}, {"property", 0}, {"op", "append"}, {"index", 1}})}}).empty());
    CHECK(editRefusalType(backend, {{"scriptArrays", value({{"script", 0}, {"property", 0}, {"op", "remove"}, {"index", 0}})}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"scriptArrays", value({{"script", 0}, {"property", 0}, {"path", {0}}, {"op", "append"}, {"kind", "int"}, {"value", 1}})}}) == "PlacedEditInvalid");
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 0);
}

TEST_CASE("Native placed reference script structure attaches a script, stores blank properties and grows an empty struct array") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto patchView = nlohmann::json::array({"Patch.esp"});
    const auto one = [](nlohmann::json entry) { return nlohmann::json::array({std::move(entry)}); };
    const auto scripts = [&] { return referenceDetails(backend).at("scripts"); };
    REQUIRE(scripts().is_null());

    CHECK(editRefusalType(backend, {{"scriptStructure", one({{"op", "addScript"}})}}) == "PlacedEditArgumentsMissing");
    CHECK(editRefusalType(backend, {{"scriptStructure", one({{"op", "removeScript"}, {"script", 0}})}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"scriptStructure", one({{"op", "addProperty"}, {"script", 0}, {"name", "Bad"}, {"type", "Var"}})}}) == "InvalidPropertyValue");

    REQUIRE(editRefusalType(backend, {{"scriptStructure", one({{"op", "addScript"}, {"name", "TestScript"}})}}).empty());
    REQUIRE(scripts().at("scripts").size() == 1);
    CHECK(scripts().at("scripts").at(0).at("name") == "TestScript");

    const nlohmann::json properties = nlohmann::json::array({
        {{"op", "addProperty"}, {"script", 0}, {"name", "Count"}, {"type", "Int"}},
        {{"op", "addProperty"}, {"script", 0}, {"name", "Target"}, {"type", "ObjectReference"}},
        {{"op", "addProperty"}, {"script", 0}, {"name", "Points"}, {"type", "TestScript#Point[]"}},
    });
    REQUIRE(editRefusalType(backend, {{"scriptStructure", properties}}).empty());
    const auto stored = scripts().at("scripts").at(0).at("properties");
    REQUIRE(stored.size() == 3);
    CHECK(stored.at(0).at("type") == 3);
    CHECK(stored.at(0).at("value") == 0);
    CHECK(stored.at(1).at("type") == 1);
    CHECK(stored.at(2).at("type") == 17);
    CHECK(stored.at(2).at("elementCount") == 0);

    const nlohmann::json members = nlohmann::json::array({{{"name", "X"}, {"type", "Float"}}, {{"name", "Tag"}, {"type", "String"}}});
    CHECK(editRefusalType(backend, {{"scriptArrays", one({{"script", 0}, {"property", 2}, {"op", "append"}})}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"scriptArrays", one({{"script", 0}, {"property", 2}, {"op", "append"}, {"members", {{{"name", "V"}, {"type", "Var"}}}}})}}) == "InvalidPropertyValue");
    REQUIRE(editRefusalType(backend, {{"scriptArrays", one({{"script", 0}, {"property", 2}, {"op", "append"}, {"members", members}})}}).empty());
    const auto points = scripts().at("scripts").at(0).at("properties").at(2);
    CHECK(points.at("elementCount") == 1);
    REQUIRE(points.at("tree").is_object());
    const auto element = points.at("tree").at("children").at(0);
    REQUIRE(element.at("children").size() == 2);
    CHECK(element.at("children").at(0).at("name") == "X");
    CHECK(element.at("children").at(1).at("name") == "Tag");

    REQUIRE(editRefusalType(backend, {{"scriptStructure", one({{"op", "removeProperty"}, {"script", 0}, {"property", 0}})}}).empty());
    CHECK(scripts().at("scripts").at(0).at("properties").size() == 2);
    REQUIRE(editRefusalType(backend, {{"scriptStructure", one({{"op", "removeScript"}, {"script", 0}})}}).empty());
    CHECK(scripts().at("scripts").empty());
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 5);

    REQUIRE(backend.undoCellEdit(patchView).has_value());
    CHECK(scripts().at("scripts").size() == 1);
}

// Invariant: this test must fail on script values being checked against the script list from before the same edit's structure changes, which the apply step runs first.
TEST_CASE("Native placed reference script values may address a script and property the same edit adds") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto patchView = nlohmann::json::array({"Patch.esp"});
    const auto one = [](nlohmann::json entry) { return nlohmann::json::array({std::move(entry)}); };
    const auto setCount = one({{"script", 0}, {"property", 0}, {"kind", "int"}, {"value", 7}});
    const nlohmann::json structure = nlohmann::json::array({
        {{"op", "addScript"}, {"name", "TestScript"}},
        {{"op", "addProperty"}, {"script", 0}, {"name", "Count"}, {"type", "Int"}},
    });
    REQUIRE(editRefusalType(backend, {{"scriptStructure", structure}, {"scriptValues", setCount}}).empty());
    const auto stored = referenceDetails(backend).at("scripts").at("scripts").at(0).at("properties");
    REQUIRE(stored.size() == 1);
    CHECK(stored.at(0).at("value") == 7);
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 1);

    CHECK(editRefusalType(backend, {{"scriptStructure", one({{"op", "removeScript"}, {"script", 0}})}, {"scriptValues", setCount}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"scriptStructure", one({{"op", "removeProperty"}, {"script", 0}, {"property", 3}})}, {"scriptValues", setCount}}) == "PlacedEditInvalid");
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 1);
}

TEST_CASE("Native placed reference layer assigns a LAYR, lists it with its editor id, clears it and undo restores it") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto cellView = nlohmann::json::array({"000870:Base.esm"});
    const auto patchView = nlohmann::json::array({"Patch.esp"});
    const auto layerOf = [&]() {
        const auto listed = parseStringResult(backend.getPlacedReferences(cellView));
        for (const auto& ref : listed.at("references")) {
            if (ref.at("formKey") == "000871:Base.esm") return ref;
        }
        return nlohmann::json(nullptr);
    };
    CHECK(layerOf().at("layer").is_null());

    REQUIRE(backend.editPlacedReference(nlohmann::json::array({
        "000871:Base.esm", "Patch.esp", nlohmann::json{{"layer", "000880:Base.esm"}}
    })).has_value());
    CHECK(layerOf().at("layer") == "000880:Base.esm");
    CHECK(layerOf().at("layerEditorId") == "TestLayer");

    REQUIRE(backend.editPlacedReference(nlohmann::json::array({
        "000871:Base.esm", "Patch.esp", nlohmann::json{{"layer", nullptr}}
    })).has_value());
    CHECK(layerOf().at("layer").is_null());
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 2);

    REQUIRE(backend.undoCellEdit(patchView).has_value());
    CHECK(layerOf().at("layer") == "000880:Base.esm");
}

TEST_CASE("Native placed reference layer refuses non-LAYR targets, bad keys and wrong types without staging") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    CHECK(editRefusalType(backend, {{"layer", "000820:Base.esm"}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"layer", "000999:Base.esm"}}) == "PlacedEditInvalid");
    CHECK(editRefusalType(backend, {{"layer", "not a key"}}) == "InvalidFormKey");
    CHECK(editRefusalType(backend, {{"layer", 7}}) == "PlacedEditArgumentsMissing");
    CHECK(parseStringResult(backend.getCellEditHistory(nlohmann::json::array({"Patch.esp"}))).at("undoCount") == 0);
}

TEST_CASE("Native placed reference map marker name from a localized plugin is copied as text into a plain patch") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeFixture(root);
    writeBytes(root / "Source.esp", localizedSourcePlugin());
    std::filesystem::create_directories(root / "Strings");
    const std::string_view text{"Sanctuary"};
    std::vector<std::byte> stored;
    for (const char ch : text) stored.push_back(static_cast<std::byte>(ch));
    fo4::localization::write_string_table_file(
        {fo4::localization::StringTableKind::strings, {{0x61, stored}}}, root / "Strings" / "Source_en.STRINGS");

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto patchView = nlohmann::json::array({"Patch.esp"});
    const auto marker = [](std::uint32_t id) {
        return nlohmann::json{{"mapMarker", nlohmann::json::array({
            nlohmann::json::array({"XMRK"}), nlohmann::json::array({"FNAM", 1}),
            nlohmann::json::array({"FULL", id}), nlohmann::json::array({"TNAM", 3})})}};
    };
    CHECK(editRefusalType(backend, {{"fields", marker(0x99)}}) == "PlacedEditInvalid");
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 0);

    CHECK(editRefusalType(backend, {{"fields", marker(0x61)}}).empty());
    const auto details = referenceDetails(backend);
    CHECK(details.at("winningPlugin") == "Patch.esp");
    CHECK(details.at("mapMarker").at("name") == "Sanctuary");
    CHECK(details.at("mapMarker").at("nameStringId").is_null());
}
