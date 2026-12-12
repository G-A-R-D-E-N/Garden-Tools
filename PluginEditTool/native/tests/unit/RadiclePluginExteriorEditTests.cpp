#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4ide/core/Base64.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include <fo4/land/height_image.hpp>

#include "RadiclePluginCellFixture.hpp"

using namespace cell_fixture;

TEST_CASE("Native exterior grid move reports its coordinate, keeps an edited property and survives save and reopen") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", exteriorCellPlugin());
    writeBytes(root / "Patch.esp", patchPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());

    const auto cellView = nlohmann::json::array({"000901:Base.esm"});
    const auto patchView = nlohmann::json::array({"Patch.esp"});
    const auto before = parseStringResult(backend.getCellProperties(cellView));
    CHECK(before.at("gridX") == 0);
    CHECK(before.at("gridY") == 0);
    CHECK(before.at("descriptors").size() > 0);

    const auto tooFar = backend.moveCellToGrid(nlohmann::json::array({"000901:Base.esm", "Patch.esp", 200, 0}));
    REQUIRE_FALSE(tooFar.has_value());
    CHECK(tooFar.error().type == "CellRelocateInvalidCoordinate");
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 0);
    CHECK(parseStringResult(backend.getCellProperties(cellView)).at("gridX") == 0);

    const auto moved = parseStringResult(
        backend.moveCellToGrid(nlohmann::json::array({"000901:Base.esm", "Patch.esp", 3, 5})));
    CHECK(moved.at("gridX") == 3);
    CHECK(moved.at("changed") == true);
    CHECK(moved.at("formKey") == "000901:Base.esm");
    CHECK(moved.at("teleportsUpdated") == 0);
    const auto afterMove = parseStringResult(backend.getCellProperties(cellView));
    CHECK(afterMove.at("gridX") == 3);
    CHECK(afterMove.at("gridY") == 5);
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 1);

    const auto edited = parseStringResult(backend.setCellProperties(nlohmann::json::array({
        "000901:Base.esm", "Patch.esp", nlohmann::json{{"WaterHeight", 7.5}}
    })));
    CHECK(edited.at("formKey") == "000901:Base.esm");
    CHECK(parseStringResult(backend.getCellProperties(cellView)).at("values").at("WaterHeight") == 7.5f);

    REQUIRE(backend.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());

    fo4ide::plugin::RadiclePluginBackend reopened;
    REQUIRE(reopened.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());
    const auto reloaded = parseStringResult(reopened.getCellProperties(cellView));
    CHECK(reloaded.at("gridX") == 3);
    CHECK(reloaded.at("gridY") == 5);
    CHECK(reloaded.at("values").at("WaterHeight") == 7.5f);
}

TEST_CASE("Native exterior grid move refuses a destination held by a master cell and leaves the master untouched") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", exteriorCellWithLandPlugin());
    writeBytes(root / "Patch.esp", patchPlugin());
    const auto readFile = [&](const char* name) {
        std::ifstream stream(root / name, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    };
    const auto masterBefore = readFile("Base.esm");

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());

    const auto cellView = nlohmann::json::array({"000901:Base.esm"});
    const auto patchView = nlohmann::json::array({"Patch.esp"});
    const auto occupied = backend.moveCellToGrid(nlohmann::json::array({"000901:Base.esm", "Patch.esp", 1, 0}));
    REQUIRE_FALSE(occupied.has_value());
    CHECK(occupied.error().type == "CellRelocateDestinationOccupied");
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 0);
    CHECK(parseStringResult(backend.getCellProperties(cellView)).at("gridX") == 0);

    const auto vacated = parseStringResult(
        backend.moveCellToGrid(nlohmann::json::array({"000903:Base.esm", "Patch.esp", 7, 7})));
    CHECK(vacated.at("changed") == true);
    const auto intoVacated = parseStringResult(
        backend.moveCellToGrid(nlohmann::json::array({"000901:Base.esm", "Patch.esp", 1, 0})));
    CHECK(intoVacated.at("changed") == true);
    CHECK(parseStringResult(backend.getCellProperties(cellView)).at("gridX") == 1);

    REQUIRE(backend.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    CHECK(readFile("Base.esm") == masterBefore);
}

namespace {

std::vector<std::byte> sourceWithExteriorCellPlugin(std::int32_t gridX, std::int32_t gridY) {
    fo4::test::ByteWriter out;
    writeHeader(out, {"Base.esm"});
    const auto wrld = fo4::test::begin_group(out, "WRLD", 0);
    const auto worldspace = fo4::test::begin_record(out, "WRLD", 0, 0x00000800u);
    fo4::test::end_record(out, worldspace);
    const auto worldChildren = beginGroupRaw(out, 0x00000800u, fo4::GroupType::world_children);
    const auto block = beginGroupRaw(out, 0u, fo4::GroupType::exterior_cell_block);
    const auto subblock = beginGroupRaw(out, 0u, fo4::GroupType::exterior_cell_subblock);
    writeExteriorCell(out, 0x01000A00u, gridX, gridY);
    endGroupRaw(out, subblock);
    endGroupRaw(out, block);
    endGroupRaw(out, worldChildren);
    fo4::test::end_group(out, wrld);
    return out.bytes;
}

}  // namespace

TEST_CASE("Native exterior grid move still sees a master occupant that a higher plugin cell used to hide, and the stale grid of a moved cell is free") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", exteriorCellWithLandPlugin());
    writeBytes(root / "Source.esp", sourceWithExteriorCellPlugin(1, 0));
    writeBytes(root / "Patch.esp", patchPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto cellView = nlohmann::json::array({"000901:Base.esm"});
    const auto patchView = nlohmann::json::array({"Patch.esp"});
    const auto visitorOut = parseStringResult(
        backend.moveCellToGrid(nlohmann::json::array({"000A00:Source.esp", "Patch.esp", 9, 9})));
    CHECK(visitorOut.at("changed") == true);

    const auto hidden = backend.moveCellToGrid(nlohmann::json::array({"000901:Base.esm", "Patch.esp", 1, 0}));
    REQUIRE_FALSE(hidden.has_value());
    CHECK(hidden.error().type == "CellRelocateDestinationOccupied");
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 1);
    CHECK(parseStringResult(backend.getCellProperties(cellView)).at("gridX") == 0);

    const auto intoStale = parseStringResult(
        backend.moveCellToGrid(nlohmann::json::array({"000903:Base.esm", "Patch.esp", 7, 7})));
    CHECK(intoStale.at("changed") == true);
    const auto intoVacated = parseStringResult(
        backend.moveCellToGrid(nlohmann::json::array({"000901:Base.esm", "Patch.esp", 1, 0})));
    CHECK(intoVacated.at("changed") == true);
}

TEST_CASE("Native exterior grid move to the current coordinate reports no change and records no undo step") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", exteriorCellWithLandPlugin());
    writeBytes(root / "Patch.esp", patchPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());

    const auto same = parseStringResult(
        backend.moveCellToGrid(nlohmann::json::array({"000901:Base.esm", "Patch.esp", 0, 0})));
    CHECK(same.at("changed") == false);
    CHECK(same.at("gridX") == 0);
    CHECK(parseStringResult(backend.getCellEditHistory(nlohmann::json::array({"Patch.esp"}))).at("undoCount") == 0);
}

TEST_CASE("Native cell terrain write accepts heights as a JSON string and refuses unparseable text") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", exteriorCellWithLandPlugin());
    writeBytes(root / "Patch.esp", patchPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());

    const auto cellView = nlohmann::json::array({"000901:Base.esm"});
    auto raised = parseStringResult(backend.getCellLand(cellView)).at("heights").get<std::vector<float>>();
    raised[34] = 88.0f;

    const auto written = backend.setCellLand(nlohmann::json::array(
        {"000901:Base.esm", "Patch.esp", nlohmann::json(raised).dump()}));
    if (!written.has_value()) INFO(written.error().type + ": " + written.error().message);
    REQUIRE(written.has_value());
    CHECK(parseStringResult(backend.getCellLand(cellView)).at("heights").at(34) == 88.0f);
    CHECK(parseStringResult(backend.getCellEditHistory(nlohmann::json::array({"Patch.esp"}))).at("undoCount") == 1);

    const auto garbled = backend.setCellLand(nlohmann::json::array({"000901:Base.esm", "Patch.esp", "[1, 2,"}));
    REQUIRE_FALSE(garbled.has_value());
    CHECK(garbled.error().type == "CellLandInvalid");
    const auto notAnArray = backend.setCellLand(nlohmann::json::array({"000901:Base.esm", "Patch.esp", "{}"}));
    REQUIRE_FALSE(notAnArray.has_value());
    CHECK(notAnArray.error().type == "CellLandArgumentsMissing");
    CHECK(parseStringResult(backend.getCellEditHistory(nlohmann::json::array({"Patch.esp"}))).at("undoCount") == 1);
}

TEST_CASE("Native exterior grid move refuses an interior cell without writing an override") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", basePlugin());
    writeBytes(root / "Source.esp", sourcePlugin());
    writeBytes(root / "Patch.esp", patchPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root)).has_value());

    const auto interior = backend.moveCellToGrid(nlohmann::json::array({"000800:Base.esm", "Patch.esp", 3, 5}));
    REQUIRE_FALSE(interior.has_value());
    CHECK(interior.error().type == "CellRelocateNotExterior");
    CHECK(parseStringResult(backend.getCellEditHistory(nlohmann::json::array({"Patch.esp"}))).at("undoCount") == 0);
    CHECK(parseStringResult(backend.getCellProperties(nlohmann::json::array({"000800:Base.esm"})))
              .at("gridX").is_null());
}

TEST_CASE("Native heightmap export writes an image and settings that import reads back, and an edited image changes one cell") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", exteriorCellWithLandPlugin());
    writeBytes(root / "Patch.esp", patchPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());
    const auto image = root / "world.png";

    const auto noBounds = backend.exportWorldHeightmap(nlohmann::json::array({"000800:Base.esm", image.string()}));
    REQUIRE_FALSE(noBounds.has_value());
    CHECK(noBounds.error().type == "HeightmapRangeMissing");

    const nlohmann::json range{{"minX", 0}, {"minY", 0}, {"maxX", 0}, {"maxY", 0}};
    const auto exported = parseStringResult(
        backend.exportWorldHeightmap(nlohmann::json::array({"000800:Base.esm", image.string(), range})));
    CHECK(exported.at("width") == 33);
    CHECK(exported.at("height") == 33);
    CHECK(exported.at("format") == "png");
    CHECK(exported.at("offset") == 80.0f);
    CHECK(exported.at("scale") == 8.0f);
    CHECK(exported.at("cellsWithLand") == 1);
    REQUIRE(std::filesystem::exists(image));
    REQUIRE(std::filesystem::exists(root / "world.png.heightmap.json"));

    const nlohmann::json stepOnly{{"minX", 0}, {"minY", 0}, {"maxX", 0}, {"maxY", 0}, {"scale", 4.0}};
    const auto stepped = parseStringResult(backend.exportWorldHeightmap(
        nlohmann::json::array({"000800:Base.esm", (root / "step.raw").string(), stepOnly})));
    CHECK(stepped.at("offset") == 80.0f);
    CHECK(stepped.at("scale") == 4.0f);
    CHECK(stepped.at("clippedSamples") == 0);
    const auto rawBack = parseStringResult(backend.importWorldHeightmap(nlohmann::json::array(
        {"000800:Base.esm", "Patch.esp", (root / "step.raw").string(), nlohmann::json::object(), false})));
    CHECK(rawBack.at("usedSettingsFile") == true);
    CHECK(rawBack.at("changedCells") == 0);

    const auto args = [&](bool apply) {
        return nlohmann::json::array({"000800:Base.esm", "Patch.esp", image.string(), nlohmann::json::object(), apply});
    };
    const auto unedited = parseStringResult(backend.importWorldHeightmap(args(true)));
    CHECK(unedited.at("usedSettingsFile") == true);
    CHECK(unedited.at("changedCells") == 0);
    CHECK(unedited.at("applied") == false);
    CHECK(parseStringResult(backend.getCellEditHistory(nlohmann::json::array({"Patch.esp"}))).at("undoCount") == 0);

    std::ifstream in(image, std::ios::binary);
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    auto decoded = fo4::land::decode_height_image(bytes, fo4::land::HeightImageFormat::png16);
    REQUIRE(decoded.image.has_value());
    decoded.image->samples[31 * 33 + 1] = 5;
    const auto edited = fo4::land::encode_height_image(*decoded.image, fo4::land::HeightImageFormat::png16);
    std::ofstream(image, std::ios::binary | std::ios::trunc)
        .write(reinterpret_cast<const char*>(edited.data()), static_cast<std::streamsize>(edited.size()));

    const auto preview = parseStringResult(backend.importWorldHeightmap(args(false)));
    CHECK(preview.at("changedCells") == 1);
    CHECK(preview.at("largestChange") == 40.0f);
    CHECK(preview.at("cells").at(0).at("formKey") == "000901:Base.esm");
    CHECK(preview.at("applied") == false);
    CHECK(parseStringResult(backend.getCellLand(nlohmann::json::array({"000901:Base.esm"}))).at("heights").at(34) == 80.0f);

    const auto applied = parseStringResult(backend.importWorldHeightmap(args(true)));
    CHECK(applied.at("applied") == true);
    CHECK(applied.at("editedCells") == 1);
    CHECK(applied.at("skipped").empty());
    const auto heights = parseStringResult(backend.getCellLand(nlohmann::json::array({"000901:Base.esm"}))).at("heights");
    CHECK(heights.at(34) == 120.0f);
    CHECK(heights.at(0) == 80.0f);
    CHECK(parseStringResult(backend.getCellEditHistory(nlohmann::json::array({"Patch.esp"}))).at("undoCount") == 1);

    std::filesystem::remove(root / "world.png.heightmap.json");
    const auto noScale = backend.importWorldHeightmap(args(false));
    REQUIRE_FALSE(noScale.has_value());
    CHECK(noScale.error().type == "HeightmapScaleMissing");
    const auto wrongSize = backend.importWorldHeightmap(nlohmann::json::array(
        {"000800:Base.esm", "Patch.esp", image.string(), nlohmann::json{{"offset", 80}, {"minX", 0}, {"minY", 0}, {"rawWidth", 7}, {"format", "raw"}}}));
    REQUIRE_FALSE(wrongSize.has_value());
}

TEST_CASE("Native cell terrain reads the winning heightmap and a written edit survives save and reopen") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", exteriorCellWithLandPlugin());
    writeBytes(root / "Patch.esp", patchPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());

    const auto cellView = nlohmann::json::array({"000901:Base.esm"});
    const auto patchView = nlohmann::json::array({"Patch.esp"});
    const auto before = parseStringResult(backend.getCellLand(cellView));
    CHECK(before.at("cellFormKey") == "000901:Base.esm");
    CHECK(before.at("landFormKey") == "000980:Base.esm");
    CHECK(before.at("width") == 33);
    CHECK(before.at("height") == 33);
    CHECK(before.at("offset") == 10.0f);
    REQUIRE(before.at("heights").size() == 1089);
    CHECK(before.at("heights").at(0) == 80.0f);
    CHECK(before.at("heights").at(34) == 80.0f);

    auto raised = before.at("heights").get<std::vector<float>>();
    raised[34] = 88.0f;
    const auto writeResult =
        backend.setCellLand(nlohmann::json::array({"000901:Base.esm", "Patch.esp", raised}));
    if (!writeResult.has_value()) {
        INFO(writeResult.error().type + ": " + writeResult.error().message);
        REQUIRE(writeResult.has_value());
    }
    const auto written = nlohmann::json::parse(writeResult->get<std::string>());
    CHECK(written.at("formKey") == "000901:Base.esm");
    CHECK(written.at("copiedFrom") == "Base.esm");
    const auto after = parseStringResult(backend.getCellLand(cellView));
    CHECK(after.at("heights").at(34) == 88.0f);
    CHECK(after.at("heights").at(0) == 80.0f);
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 1);

    REQUIRE(backend.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());

    fo4ide::plugin::RadiclePluginBackend reopened;
    REQUIRE(reopened.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());
    const auto reloaded = parseStringResult(reopened.getCellLand(cellView));
    CHECK(reloaded.at("offset") == 10.0f);
    CHECK(reloaded.at("heights").at(34) == 88.0f);
    CHECK(reloaded.at("heights").at(0) == 80.0f);
}

TEST_CASE("Native cell terrain reports each refusal with its own error and stages nothing") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", exteriorCellWithLandPlugin());
    writeBytes(root / "Patch.esp", patchPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());

    const auto flat = std::vector<float>(1089, 80.0f);
    const auto write = [&](const char* cell, const std::vector<float>& heights) {
        return backend.setCellLand(nlohmann::json::array({cell, "Patch.esp", heights}));
    };
    const auto read = [&](const char* cell) { return backend.getCellLand(nlohmann::json::array({cell})); };

    const auto missing = write("000999:Base.esm", flat);
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().type == "CellNotFound");
    const auto notACell = write("000800:Base.esm", flat);
    REQUIRE_FALSE(notACell.has_value());
    CHECK(notACell.error().type == "CellLandNotACell");
    const auto deleted = write("000904:Base.esm", flat);
    REQUIRE_FALSE(deleted.has_value());
    CHECK(deleted.error().type == "CellDeleted");
    const auto noLand = write("000903:Base.esm", flat);
    REQUIRE_FALSE(noLand.has_value());
    CHECK(noLand.error().type == "CellLandMissing");
    const auto malformed = write("000905:Base.esm", flat);
    REQUIRE_FALSE(malformed.has_value());
    CHECK(malformed.error().type == "CellLandMalformed");
    const auto shortHeights = write("000901:Base.esm", std::vector<float>(64, 80.0f));
    REQUIRE_FALSE(shortHeights.has_value());
    CHECK(shortHeights.error().type == "CellLandInvalid");

    auto steep = flat;
    steep[100] = 80.0f + 8.0f * 200.0f;
    const auto unencodable = write("000901:Base.esm", steep);
    REQUIRE_FALSE(unencodable.has_value());
    CHECK(unencodable.error().type == "CellLandInvalid");
    CHECK(parseStringResult(backend.getCellEditHistory(nlohmann::json::array({"Patch.esp"}))).at("undoCount") == 0);

    const auto readMissing = read("000999:Base.esm");
    REQUIRE_FALSE(readMissing.has_value());
    CHECK(readMissing.error().type == "CellNotFound");
    const auto readNotACell = read("000800:Base.esm");
    REQUIRE_FALSE(readNotACell.has_value());
    CHECK(readNotACell.error().type == "CellLandNotACell");
    const auto readDeleted = read("000904:Base.esm");
    REQUIRE_FALSE(readDeleted.has_value());
    CHECK(readDeleted.error().type == "CellDeleted");
    const auto readNoLand = read("000903:Base.esm");
    REQUIRE_FALSE(readNoLand.has_value());
    CHECK(readNoLand.error().type == "CellLandMissing");
    const auto readMalformed = read("000905:Base.esm");
    REQUIRE_FALSE(readMalformed.has_value());
    CHECK(readMalformed.error().type == "CellLandMalformed");
}

TEST_CASE("Native world properties read the winning worldspace and an edited flag and height survive save and reopen") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", exteriorCellWithLandPlugin());
    writeBytes(root / "Patch.esp", patchPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());

    const auto readWorld = [](fo4ide::plugin::RadiclePluginBackend& from, const std::string& key) {
        const auto result = from.getWorldProperties(nlohmann::json::array({key}));
        if (!result.has_value()) INFO(result.error().type + ": " + result.error().message);
        REQUIRE(result.has_value());
        return nlohmann::json::parse(result->get<std::string>());
    };

    const auto before = readWorld(backend, "000800:Base.esm");
    CHECK(before.at("formKey") == "000800:Base.esm");
    CHECK(before.at("descriptors").size() >= 10);
    CHECK(before.at("values").at("Flags").is_null());
    CHECK(before.at("values").at("Parent").is_null());

    const auto written = parseStringResult(backend.setWorldProperties(nlohmann::json::array(
        {"000800:Base.esm", "Patch.esp",
         nlohmann::json{{"Flags", 3}, {"DefaultLandHeight", 1.5}, {"DefaultWaterHeight", -2.5}}})));
    CHECK(written.at("formKey") == "000800:Base.esm");
    CHECK(written.at("copiedFrom") == "Base.esm");

    const auto after = readWorld(backend, "000800:Base.esm");
    CHECK(after.at("values").at("Flags") == 3);
    CHECK(after.at("values").at("DefaultLandHeight") == 1.5f);
    CHECK(after.at("values").at("DefaultWaterHeight") == -2.5f);
    CHECK(parseStringResult(backend.getCellEditHistory(nlohmann::json::array({"Patch.esp"}))).at("undoCount") == 1);

    REQUIRE(backend.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());

    fo4ide::plugin::RadiclePluginBackend reopened;
    REQUIRE(reopened.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());
    const auto reloaded = readWorld(reopened, "000800:Base.esm");
    CHECK(reloaded.at("values").at("Flags") == 3);
    CHECK(reloaded.at("values").at("DefaultLandHeight") == 1.5f);
}

TEST_CASE("Native world properties edit map data, map offset, fixed centre and map image and reject malformed shapes") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", exteriorCellWithLandPlugin());
    writeBytes(root / "Patch.esp", patchPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());

    const auto world = [&] {
        return parseStringResult(backend.getWorldProperties(nlohmann::json::array({"000800:Base.esm"})));
    };
    CHECK(world().at("values").at("MapNW").is_null());
    bool sawMapImage = false;
    const auto descriptors = world().at("descriptors");
    for (const auto& descriptor : descriptors) {
        if (descriptor.at("name") == "MapImage") sawMapImage = descriptor.at("kind") == "text";
    }
    CHECK(sawMapImage);

    parseStringResult(backend.setWorldProperties(nlohmann::json::array(
        {"000800:Base.esm", "Patch.esp",
         nlohmann::json{{"MapNW", {-4, 5}}, {"MapSE", {6, -7}}, {"MapUsable", {100, 200}},
                        {"MapOffset", {1.5, 2.0, 3.0, 4.0}}, {"FixedCenter", {-1, 2}},
                        {"LodMultiplier", 2.5}, {"MapImage", "Textures\\Map.dds"}}})));
    const auto after = world().at("values");
    CHECK(after.at("MapNW") == nlohmann::json::array({-4, 5}));
    CHECK(after.at("MapSE") == nlohmann::json::array({6, -7}));
    CHECK(after.at("MapUsable") == nlohmann::json::array({100, 200}));
    CHECK(after.at("FixedCenter") == nlohmann::json::array({-1, 2}));
    CHECK(after.at("LodMultiplier") == 2.5f);
    CHECK(after.at("MapImage") == "Textures\\Map.dds");

    const auto outOfRange = backend.setWorldProperties(nlohmann::json::array(
        {"000800:Base.esm", "Patch.esp", nlohmann::json{{"MapNW", {40000, 0}}}}));
    REQUIRE_FALSE(outOfRange.has_value());
    CHECK(outOfRange.error().type == "WorldPropertyInvalid");
    const auto wrongShape = backend.setWorldProperties(nlohmann::json::array(
        {"000800:Base.esm", "Patch.esp", nlohmann::json{{"MapOffset", {1.0, 2.0}}}}));
    REQUIRE_FALSE(wrongShape.has_value());
    CHECK(wrongShape.error().type == "WorldPropertyInvalid");
}

TEST_CASE("Native world properties report each refusal with its own error and stage nothing") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", exteriorCellWithLandPlugin());
    writeBytes(root / "Patch.esp", patchPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());

    const auto write = [&](const char* world, nlohmann::json changes) {
        return backend.setWorldProperties(nlohmann::json::array({world, "Patch.esp", std::move(changes)}));
    };

    const auto missing = write("000999:Base.esm", nlohmann::json{{"Flags", 1}});
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().type == "WorldNotFound");
    const auto notAWorld = write("000901:Base.esm", nlohmann::json{{"Flags", 1}});
    REQUIRE_FALSE(notAWorld.has_value());
    CHECK(notAWorld.error().type == "WorldNotAWorld");
    const auto targetMissing = write("000800:Base.esm", nlohmann::json{{"Climate", "000999:Base.esm"}});
    REQUIRE_FALSE(targetMissing.has_value());
    CHECK(targetMissing.error().type == "WorldTargetMissing");
    const auto notMaster = write("000800:Base.esm", nlohmann::json{{"Climate", "000900:Nowhere.esm"}});
    REQUIRE_FALSE(notMaster.has_value());
    CHECK(notMaster.error().type == "WorldTargetNotMaster");
    const auto wrongType = write("000800:Base.esm", nlohmann::json{{"Water", "000901:Base.esm"}});
    REQUIRE_FALSE(wrongType.has_value());
    CHECK(wrongType.error().type == "WorldTargetTypeNotAllowed");
    const auto badValue = write("000800:Base.esm", nlohmann::json{{"DefaultLandHeight", nullptr}});
    REQUIRE_FALSE(badValue.has_value());
    CHECK(badValue.error().type == "WorldPropertyInvalid");
    CHECK(parseStringResult(backend.getCellEditHistory(nlohmann::json::array({"Patch.esp"}))).at("undoCount") == 0);

    const auto readMissing = backend.getWorldProperties(nlohmann::json::array({"000999:Base.esm"}));
    REQUIRE_FALSE(readMissing.has_value());
    CHECK(readMissing.error().type == "WorldNotFound");
    const auto readNotAWorld = backend.getWorldProperties(nlohmann::json::array({"000901:Base.esm"}));
    if (readNotAWorld.has_value()) INFO(readNotAWorld->get<std::string>());
    if (!readNotAWorld.has_value()) INFO(readNotAWorld.error().type);
    REQUIRE_FALSE(readNotAWorld.has_value());
    CHECK(readNotAWorld.error().type == "WorldNotAWorld");
}

TEST_CASE("Native exterior cell editor loop keeps terrain, cell and worldspace edits through save and reopen, and undo and redo follow them") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", exteriorCellWithLandPlugin());
    writeBytes(root / "Patch.esp", patchPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());

    const auto cellView = nlohmann::json::array({"000901:Base.esm"});
    const auto patchView = nlohmann::json::array({"Patch.esp"});

    const auto opened = parseStringResult(backend.getCellLand(cellView));
    CHECK(opened.at("width") == 33);
    CHECK(opened.at("height") == 33);
    CHECK(opened.at("offset") == 10.0f);
    CHECK(opened.at("landFormKey") == "000980:Base.esm");
    REQUIRE(opened.at("heights").size() == 1089);
    CHECK(opened.at("heights").at(0) == 80.0f);
    CHECK(opened.at("heights").at(34) == 80.0f);
    const auto properties = parseStringResult(backend.getCellProperties(cellView));
    CHECK(properties.at("descriptors").size() > 1);
    CHECK(properties.at("gridX") == 0);
    CHECK(properties.at("values").at("WaterHeight").is_null());
    CHECK(properties.at("values").at("Water").is_null());

    auto raised = opened.at("heights").get<std::vector<float>>();
    raised[34] = 88.0f;
    const auto terrainWrite =
        parseStringResult(backend.setCellLand(nlohmann::json::array({"000901:Base.esm", "Patch.esp", raised})));
    CHECK(terrainWrite.at("formKey") == "000901:Base.esm");
    CHECK(terrainWrite.at("copiedFrom") == "Base.esm");
    CHECK(parseStringResult(backend.setCellProperties(nlohmann::json::array({
        "000901:Base.esm", "Patch.esp", nlohmann::json{{"WaterHeight", 7.5}}
    }))).at("formKey") == "000901:Base.esm");
    CHECK(parseStringResult(backend.getCellLand(cellView)).at("heights").at(34) == 88.0f);
    CHECK(parseStringResult(backend.getCellProperties(cellView)).at("values").at("WaterHeight") == 7.5f);

    const auto worldView = nlohmann::json::array({"000800:Base.esm"});
    const auto worldBefore = parseStringResult(backend.getWorldProperties(worldView));
    CHECK(worldBefore.at("formKey") == "000800:Base.esm");
    CHECK(worldBefore.at("values").at("Flags").is_null());
    CHECK(worldBefore.at("values").at("DefaultLandHeight").is_null());
    CHECK(worldBefore.at("values").at("DefaultWaterHeight").is_null());
    const auto worldWrite = parseStringResult(backend.setWorldProperties(nlohmann::json::array({
        "000800:Base.esm", "Patch.esp",
        nlohmann::json{{"Flags", 3}, {"DefaultLandHeight", 1.5}, {"DefaultWaterHeight", 450.0}}
    })));
    CHECK(worldWrite.at("formKey") == "000800:Base.esm");
    CHECK(worldWrite.at("copiedFrom") == "");
    const auto worldAfter = parseStringResult(backend.getWorldProperties(worldView));
    CHECK(worldAfter.at("values").at("Flags") == 3);
    CHECK(worldAfter.at("values").at("DefaultLandHeight") == 1.5f);
    CHECK(worldAfter.at("values").at("DefaultWaterHeight") == 450.0f);
    CHECK(parseStringResult(backend.getCellLand(cellView)).at("heights").at(34) == 88.0f);
    CHECK(parseStringResult(backend.getCellProperties(cellView)).at("values").at("WaterHeight") == 7.5f);
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 3);

    const auto steep = raised;
    auto unencodable = steep;
    unencodable[100] = 80.0f + 8.0f * 200.0f;
    const auto refusedTerrain =
        backend.setCellLand(nlohmann::json::array({"000901:Base.esm", "Patch.esp", unencodable}));
    REQUIRE_FALSE(refusedTerrain.has_value());
    CHECK(refusedTerrain.error().type == "CellLandInvalid");
    const auto refusedProperty = backend.setCellProperties(nlohmann::json::array({
        "000901:Base.esm", "Patch.esp", nlohmann::json{{"NoSuchField", 1}}
    }));
    REQUIRE_FALSE(refusedProperty.has_value());
    CHECK(refusedProperty.error().type == "CellPropertyInvalid");
    const auto refusedWorld = backend.setWorldProperties(nlohmann::json::array({
        "000800:Base.esm", "Patch.esp", nlohmann::json{{"DefaultLandHeight", nullptr}}
    }));
    REQUIRE_FALSE(refusedWorld.has_value());
    CHECK(refusedWorld.error().type == "WorldPropertyInvalid");
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 3);
    CHECK(parseStringResult(backend.getCellLand(cellView)).at("heights").at(34) == 88.0f);

    REQUIRE(backend.undoCellEdit(patchView).has_value());
    const auto worldUndone = parseStringResult(backend.getWorldProperties(worldView));
    CHECK(worldUndone.at("values").at("Flags").is_null());
    CHECK(worldUndone.at("values").at("DefaultLandHeight").is_null());
    CHECK(worldUndone.at("values").at("DefaultWaterHeight").is_null());
    CHECK(parseStringResult(backend.getCellProperties(cellView)).at("values").at("WaterHeight") == 7.5f);
    CHECK(parseStringResult(backend.getCellLand(cellView)).at("heights").at(34) == 88.0f);
    REQUIRE(backend.undoCellEdit(patchView).has_value());
    CHECK(parseStringResult(backend.getCellProperties(cellView)).at("values").at("WaterHeight").is_null());
    CHECK(parseStringResult(backend.getCellLand(cellView)).at("heights").at(34) == 88.0f);
    REQUIRE(backend.undoCellEdit(patchView).has_value());
    CHECK(parseStringResult(backend.getCellLand(cellView)).at("heights").at(34) == 80.0f);
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("undoCount") == 0);
    CHECK(parseStringResult(backend.getCellEditHistory(patchView)).at("redoCount") == 3);

    REQUIRE(backend.redoCellEdit(patchView).has_value());
    REQUIRE(backend.redoCellEdit(patchView).has_value());
    REQUIRE(backend.redoCellEdit(patchView).has_value());
    CHECK(parseStringResult(backend.getCellLand(cellView)).at("heights").at(34) == 88.0f);
    CHECK(parseStringResult(backend.getCellProperties(cellView)).at("values").at("WaterHeight") == 7.5f);
    CHECK(parseStringResult(backend.getWorldProperties(worldView)).at("values").at("Flags") == 3);

    REQUIRE(backend.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());

    fo4ide::plugin::RadiclePluginBackend reopened;
    REQUIRE(reopened.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());
    const auto landAfter = parseStringResult(reopened.getCellLand(cellView));
    REQUIRE(landAfter.at("heights").size() == 1089);
    CHECK(landAfter.at("offset") == 10.0f);
    CHECK(landAfter.at("heights").at(0) == 80.0f);
    CHECK(landAfter.at("heights").at(34) == 88.0f);
    CHECK(landAfter.at("heights").at(1088) == 80.0f);
    const auto propertiesAfter = parseStringResult(reopened.getCellProperties(cellView));
    CHECK(propertiesAfter.at("values").at("WaterHeight") == 7.5f);
    CHECK(propertiesAfter.at("gridX") == 0);
    CHECK(propertiesAfter.at("descriptors").size() > 1);
    const auto worldReopened = parseStringResult(reopened.getWorldProperties(worldView));
    CHECK(worldReopened.at("values").at("Flags") == 3);
    CHECK(worldReopened.at("values").at("DefaultLandHeight") == 1.5f);
    CHECK(worldReopened.at("values").at("DefaultWaterHeight") == 450.0f);
    CHECK(worldReopened.at("descriptors").size() >= 10);
    CHECK(parseStringResult(reopened.getCellEditHistory(patchView)).at("undoCount") == 0);

    const auto savedPatch = [&] {
        REQUIRE(backend.invoke("backend.SavePlugin", patchView).has_value());
        std::ifstream stream(root / "Patch.esp", std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    };
    const auto bytesBeforeMove = savedPatch();
    const auto farMove = parseStringResult(
        backend.moveCellToGrid(nlohmann::json::array({"000901:Base.esm", "Patch.esp", 100, -100})));
    CHECK(farMove.at("changed") == true);
    CHECK(farMove.at("teleportsUpdated") == 0);
    CHECK(parseStringResult(backend.getCellProperties(cellView)).at("gridX") == 100);
    const auto bytesAfterMove = savedPatch();
    CHECK(bytesAfterMove != bytesBeforeMove);

    REQUIRE(backend.undoCellEdit(patchView).has_value());
    CHECK(parseStringResult(backend.getCellProperties(cellView)).at("gridX") == 0);
    CHECK(savedPatch() == bytesBeforeMove);
    REQUIRE(backend.redoCellEdit(patchView).has_value());
    CHECK(parseStringResult(backend.getCellProperties(cellView)).at("gridX") == 100);
    CHECK(savedPatch() == bytesAfterMove);
}

TEST_CASE("Native world terrain returns the cells around a grid with their LAND heights and counts malformed LAND") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", exteriorCellWithLandPlugin());
    writeBytes(root / "Patch.esp", patchPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());

    const auto terrain = parseStringResult(backend.getWorldTerrain(nlohmann::json::array({"TestWorld", 0, 0, 2})));
    CHECK(terrain.at("malformedCells") == 1);
    REQUIRE(terrain.at("cells").size() == 1);
    const auto& cell = terrain.at("cells").at(0);
    CHECK(cell.at("gridX") == 0);
    CHECK(cell.at("gridY") == 0);
    CHECK(cell.at("cellFormKey") == "000901:Base.esm");
    CHECK(cell.at("colors").is_null());
    CHECK(cell.at("layers").empty());

    std::vector<std::uint8_t> bytes;
    REQUIRE(fo4ide::core::decodeBase64(cell.at("heights").get<std::string>(), bytes) == fo4ide::core::Base64Error::None);
    const auto expected = parseStringResult(backend.getCellLand(nlohmann::json::array({"000901:Base.esm"})))
                              .at("heights").get<std::vector<float>>();
    REQUIRE(bytes.size() == expected.size() * sizeof(float));
    std::vector<float> heights(expected.size());
    std::memcpy(heights.data(), bytes.data(), bytes.size());
    CHECK(heights == expected);

    const auto tooWide = backend.getWorldTerrain(nlohmann::json::array({"TestWorld", 0, 0, 5}));
    REQUIRE_FALSE(tooWide.has_value());
    CHECK(tooWide.error().type == "WorldTerrainRadiusInvalid");
    const auto unknown = backend.getWorldTerrain(nlohmann::json::array({"NoSuchWorld", 0, 0, 1}));
    REQUIRE_FALSE(unknown.has_value());
    CHECK(unknown.error().type == "WorldNotFound");
}

namespace {

std::vector<std::byte> texturedLandPlugin() {
    fo4::test::ByteWriter out;
    writeHeader(out, {});
    const auto record = [&](std::string_view group, std::uint32_t id, std::string_view subrecord,
                            const std::vector<std::byte>& data) {
        const auto top = fo4::test::begin_group(out, group, 0);
        const auto written = fo4::test::begin_record(out, group, 0, id);
        fo4::test::write_subrecord(out, subrecord, data);
        fo4::test::end_record(out, written);
        fo4::test::end_group(out, top);
    };
    fo4::test::ByteWriter textureSet;
    textureSet.u32(0x821u);
    record("LTEX", 0x820u, "TNAM", textureSet.bytes);
    const std::string diffuse{"landscape\\dirt01_d.dds"};
    std::vector<std::byte> diffuseBytes(diffuse.size() + 1, std::byte{0});
    std::memcpy(diffuseBytes.data(), diffuse.data(), diffuse.size());
    record("TXST", 0x821u, "TX00", diffuseBytes);

    const auto wrld = fo4::test::begin_group(out, "WRLD", 0);
    const auto worldspace = fo4::test::begin_record(out, "WRLD", 0, 0x00000800u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"TestWorld\0", 10});
    fo4::test::end_record(out, worldspace);
    const auto worldChildren = beginGroupRaw(out, 0x00000800u, fo4::GroupType::world_children);
    const auto block = beginGroupRaw(out, 0u, fo4::GroupType::exterior_cell_block);
    const auto subblock = beginGroupRaw(out, 0u, fo4::GroupType::exterior_cell_subblock);
    writeExteriorCell(out, 0x00000901u, 0, 0);
    const auto children = beginGroupRaw(out, 0x00000901u, fo4::GroupType::cell_children);
    const auto temporary = beginGroupRaw(out, 0x00000901u, fo4::GroupType::cell_temporary_children);
    const auto land = fo4::test::begin_record(out, "LAND", 0, 0x00000980u);
    fo4::test::write_subrecord(out, "VHGT", vhgtBytes(10.0f));
    fo4::test::write_subrecord(out, "VCLR", std::vector<std::byte>(33 * 33 * 3, std::byte{200}));
    for (std::uint8_t quadrant = 0; quadrant < 4; ++quadrant) {
        fo4::test::ByteWriter base;
        base.u32(0x820u);
        base.u8(quadrant);
        base.u8(0);
        base.u16(0);
        fo4::test::write_subrecord(out, "BTXT", base.bytes);
    }
    fo4::test::end_record(out, land);
    endGroupRaw(out, temporary);
    endGroupRaw(out, children);
    endGroupRaw(out, subblock);
    endGroupRaw(out, block);
    endGroupRaw(out, worldChildren);
    fo4::test::end_group(out, wrld);
    return out.bytes;
}

std::vector<std::uint8_t> decoded(const nlohmann::json& value) {
    std::vector<std::uint8_t> bytes;
    REQUIRE(fo4ide::core::decodeBase64(value.get<std::string>(), bytes) == fo4ide::core::Base64Error::None);
    return bytes;
}

}  // namespace

TEST_CASE("Native world terrain sends texture layer weights and vertex colours, and refuses a request without a radius") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", texturedLandPlugin());
    writeBytes(root / "Patch.esp", patchPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());

    for (const int maxLayers : {0, 4, 99}) {
        const auto terrain = parseStringResult(
            backend.getWorldTerrain(nlohmann::json::array({"TestWorld", 0, 0, 0, maxLayers})));
        CHECK(terrain.at("malformedCells") == 0);
        REQUIRE(terrain.at("cells").size() == 1);
        const auto& cell = terrain.at("cells").at(0);
        const auto colors = decoded(cell.at("colors"));
        CHECK(colors.size() == 33u * 33u * 3u);
        CHECK(colors.front() == 200);
        REQUIRE(cell.at("layers").size() == 1);
        CHECK(cell.at("layers").at(0).at("diffuse") == "landscape\\dirt01_d.dds");
        const auto weights = decoded(cell.at("layers").at(0).at("weights"));
        REQUIRE(weights.size() == 33u * 33u);
        CHECK(weights.front() == 255);
        CHECK(weights.back() == 255);
    }

    const auto missing = backend.getWorldTerrain(nlohmann::json::array({"TestWorld", 0, 0}));
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().type == "WorldTerrainArgumentsMissing");
}

namespace {

std::vector<std::byte> regionFixturePlugin() {
    fo4::test::ByteWriter out;
    writeHeader(out, {});
    const auto simple = [&](std::string_view signature, std::uint32_t id, std::string_view editor) {
        const auto group = fo4::test::begin_group(out, signature, 0);
        const auto record = fo4::test::begin_record(out, signature, 0, id);
        fo4::test::write_subrecord(out, "EDID", editor);
        fo4::test::end_record(out, record);
        fo4::test::end_group(out, group);
    };
    simple("WRLD", 0x800u, std::string_view{"TestWorld\0", 10});
    simple("WTHR", 0x810u, std::string_view{"TestWeather\0", 12});
    const auto group = fo4::test::begin_group(out, "REGN", 0);
    const auto record = fo4::test::begin_record(out, "REGN", 0, 0x820u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"TestRegion\0", 11});
    fo4::test::write_subrecord(out, "RCLR", std::vector<std::byte>{std::byte{9}, std::byte{8}, std::byte{7}, std::byte{0}});
    fo4::test::ByteWriter world;
    world.u32(0x800u);
    fo4::test::write_subrecord(out, "WNAM", world.bytes);
    fo4::test::ByteWriter edge;
    edge.u32(64u);
    fo4::test::write_subrecord(out, "RPLI", edge.bytes);
    fo4::test::ByteWriter points;
    for (const float value : {0.0f, 0.0f, 4096.0f, 0.0f, 4096.0f, 4096.0f}) points.f32(value);
    fo4::test::write_subrecord(out, "RPLD", points.bytes);
    fo4::test::ByteWriter header;
    header.u32(3u);
    header.u32(0x00002800u);
    fo4::test::write_subrecord(out, "RDAT", header.bytes);
    fo4::test::ByteWriter weather;
    weather.u32(0x810u);
    weather.u32(40u);
    weather.u32(0u);
    fo4::test::write_subrecord(out, "RDWT", weather.bytes);
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
    return out.bytes;
}

}  // namespace

TEST_CASE("Native regions list a worldspace's regions, edit areas and entries separately, and create a new region") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", regionFixturePlugin());
    writeBytes(root / "Patch.esp", patchPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());

    const auto listed = [&] {
        return parseStringResult(backend.getWorldRegions(nlohmann::json::array({"000800:Base.esm"})));
    };
    const auto first = listed();
    REQUIRE(first.at("regions").size() == 1);
    const auto region = first.at("regions").at(0);
    CHECK(region.at("editorId") == "TestRegion");
    CHECK(region.at("mapColor") == nlohmann::json::array({9, 8, 7}));
    CHECK(region.at("areas").at(0).at("edgeFalloff") == 64);
    CHECK(region.at("areas").at(0).at("points").size() == 3);
    CHECK(region.at("entries").at(0).at("type") == 3);
    CHECK(region.at("entries").at(0).at("priority") == 0x28);

    const nlohmann::json square = nlohmann::json::array(
        {nlohmann::json{{"edgeFalloff", 10}, {"points", {{0, 0}, {100, 0}, {100, 100}, {0, 100}}}, {"anam", nullptr}}});
    parseStringResult(backend.setRegion(nlohmann::json::array(
        {"000820:Base.esm", "Patch.esp", nlohmann::json{{"areas", square}, {"mapColor", {1, 2, 3}}}})));
    const auto edited = listed().at("regions").at(0);
    CHECK(edited.at("areas").size() == 1);
    CHECK(edited.at("areas").at(0).at("points").size() == 4);
    CHECK(edited.at("mapColor") == nlohmann::json::array({1, 2, 3}));
    CHECK(edited.at("entries") == region.at("entries"));

    auto entries = edited.at("entries");
    entries[0]["weathers"][0]["chance"] = 75;
    parseStringResult(backend.setRegion(nlohmann::json::array(
        {"000820:Base.esm", "Patch.esp", nlohmann::json{{"entries", entries}}})));
    CHECK(listed().at("regions").at(0).at("entries").at(0).at("weathers").at(0).at("chance") == 75);

    const auto tooFew = backend.setRegion(nlohmann::json::array(
        {"000820:Base.esm", "Patch.esp",
         nlohmann::json{{"areas", nlohmann::json::array({nlohmann::json{{"edgeFalloff", 0}, {"points", {{0, 0}, {1, 1}}}}})}}}));
    REQUIRE_FALSE(tooFew.has_value());
    CHECK(tooFew.error().type == "RegionValueInvalid");
    const auto unknown = backend.setRegion(nlohmann::json::array(
        {"000820:Base.esm", "Patch.esp", nlohmann::json{{"nonsense", 1}}}));
    REQUIRE_FALSE(unknown.has_value());
    CHECK(unknown.error().type == "RegionValueInvalid");

    const auto created = parseStringResult(
        backend.createRegion(nlohmann::json::array({"000800:Base.esm", "Patch.esp", "NewTestRegion"})));
    CHECK(created.at("worldspace") == "000800:Base.esm");
    CHECK(listed().at("regions").size() == 2);
}

namespace {

std::vector<std::byte> landPaintFixturePlugin() {
    fo4::test::ByteWriter out;
    writeHeader(out, {});
    const auto sets = fo4::test::begin_group(out, "TXST", 0);
    const auto set = fo4::test::begin_record(out, "TXST", 0, 0x820u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"SetA\0", 5});
    fo4::test::write_subrecord(out, "TX00", std::string_view{"Landscape\\TexA_d.dds\0", 21});
    fo4::test::end_record(out, set);
    fo4::test::end_group(out, sets);
    const auto textures = fo4::test::begin_group(out, "LTEX", 0);
    for (const auto& [id, name] : {std::pair{0x810u, std::string_view{"TexA\0", 5}}, std::pair{0x811u, std::string_view{"TexB\0", 5}}}) {
        const auto record = fo4::test::begin_record(out, "LTEX", 0, id);
        fo4::test::write_subrecord(out, "EDID", name);
        if (id == 0x810u) {
            fo4::test::ByteWriter link;
            link.u32(0x820u);
            fo4::test::write_subrecord(out, "TNAM", link.bytes);
        }
        fo4::test::end_record(out, record);
    }
    fo4::test::end_group(out, textures);

    const auto wrld = fo4::test::begin_group(out, "WRLD", 0);
    const auto worldspace = fo4::test::begin_record(out, "WRLD", 0, 0x00000800u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"TestWorld\0", 10});
    fo4::test::end_record(out, worldspace);
    const auto worldChildren = beginGroupRaw(out, 0x00000800u, fo4::GroupType::world_children);
    const auto block = beginGroupRaw(out, 0u, fo4::GroupType::exterior_cell_block);
    const auto subblock = beginGroupRaw(out, 0u, fo4::GroupType::exterior_cell_subblock);
    writeExteriorCell(out, 0x00000901u, 0, 0);
    writeLandChild(out, 0x00000901u, 0x00000980u, vhgtBytes(10.0f));
    endGroupRaw(out, subblock);
    endGroupRaw(out, block);
    endGroupRaw(out, worldChildren);
    fo4::test::end_group(out, wrld);
    return out.bytes;
}

}  // namespace

TEST_CASE("Native landscape paint reads colours and layers, writes them as one undoable edit and refuses bad input") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", landPaintFixturePlugin());
    writeBytes(root / "Patch.esp", patchPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());
    const auto patchView = nlohmann::json::array({"Patch.esp"});
    const auto read = [&] { return parseStringResult(backend.getCellLandPaint(nlohmann::json::array({"000901:Base.esm"}))); };

    const auto diffuse = [&](const char* texture) {
        return parseStringResult(backend.getLandTextureDiffuse(nlohmann::json::array({texture})));
    };
    CHECK(diffuse("000810:Base.esm").at("diffuse") == "Landscape\\TexA_d.dds");
    CHECK(diffuse("000811:Base.esm").at("diffuse") == "");
    CHECK(diffuse("000999:Base.esm").at("diffuse") == "");

    const auto before = read();
    CHECK(before.at("hasColors") == false);
    CHECK(before.at("layers").empty());

    nlohmann::json alpha = nlohmann::json::array();
    for (int cell = 0; cell < 289; ++cell) alpha.push_back(cell == 3 ? 0.5 : 0.0);
    const nlohmann::json paint{
        {"colors", nlohmann::json(std::vector<int>(3267, 200))},
        {"layers", nlohmann::json::array({
            nlohmann::json{{"base", true}, {"quadrant", 0}, {"layer", 65535}, {"texture", "000810:Base.esm"}},
            nlohmann::json{{"base", false}, {"quadrant", 0}, {"layer", 0}, {"texture", "000811:Base.esm"}, {"alpha", alpha}}})}};
    const auto written = parseStringResult(backend.setCellLandPaint(nlohmann::json::array({"000901:Base.esm", "Patch.esp", paint})));
    CHECK(written.at("copiedFrom") == "Base.esm");

    const auto after = read();
    CHECK(after.at("hasColors") == true);
    CHECK(after.at("colors").size() == 3267);
    REQUIRE(after.at("layers").size() == 2);
    CHECK(after.at("layers").at(0).at("base") == true);
    CHECK(after.at("layers").at(0).at("textureName") == "TexA");
    CHECK(after.at("layers").at(1).at("textureName") == "TexB");
    CHECK(after.at("layers").at(1).at("alpha").at(3) == 0.5);

    const auto shortColours = backend.setCellLandPaint(nlohmann::json::array(
        {"000901:Base.esm", "Patch.esp", nlohmann::json{{"colors", nlohmann::json(std::vector<int>(10, 1))}}}));
    REQUIRE_FALSE(shortColours.has_value());
    CHECK(shortColours.error().type == "CellLandInvalid");
    const auto notTexture = backend.setCellLandPaint(nlohmann::json::array(
        {"000901:Base.esm", "Patch.esp",
         nlohmann::json{{"layers", nlohmann::json::array({nlohmann::json{{"base", true}, {"quadrant", 0}, {"texture", "000800:Base.esm"}}})}}}));
    REQUIRE_FALSE(notTexture.has_value());
    CHECK(notTexture.error().type == "CellLandTextureInvalid");
    CHECK(read() == after);

    REQUIRE(backend.undoCellEdit(patchView).has_value());
    CHECK(read() == before);
}

TEST_CASE("Native distant land samples a tile of cells into one coarse grid with its terrain texture") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    writeBytes(root / "Base.esm", exteriorCellWithLandPlugin());
    writeBytes(root / "Patch.esp", patchPlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", patchEnvironment(root, false)).has_value());

    const auto tile = parseStringResult(backend.getDistantLand(nlohmann::json::array({"TestWorld", 4, 0, 0})));
    CHECK(tile.at("level") == 4);
    CHECK(tile.at("side") == 17);
    CHECK(tile.at("landCells") == 1);
    CHECK(tile.at("malformedCells") == 1);
    CHECK(tile.at("texture") == "Textures\\Terrain\\TestWorld\\TestWorld.4.0.0.DDS");

    std::vector<std::uint8_t> bytes;
    REQUIRE(fo4ide::core::decodeBase64(tile.at("heights").get<std::string>(), bytes) == fo4ide::core::Base64Error::None);
    REQUIRE(bytes.size() == 17u * 17u * sizeof(float));
    std::vector<float> heights(17u * 17u);
    std::memcpy(heights.data(), bytes.data(), bytes.size());
    const auto land = parseStringResult(backend.getCellLand(nlohmann::json::array({"000901:Base.esm"})))
                          .at("heights").get<std::vector<float>>();
    CHECK(heights[0] == land[0]);
    CHECK(heights[2 * 17 + 3] == land[16 * 33 + 24]);
    CHECK(heights[4 * 17 + 4] == land[32 * 33 + 32]);
    CHECK(std::isnan(heights[5]));
    CHECK(std::isnan(heights[5 * 17]));

    const auto empty = parseStringResult(backend.getDistantLand(nlohmann::json::array({"TestWorld", 4, 8, 8})));
    CHECK(empty.at("landCells") == 0);
    CHECK_FALSE(empty.contains("heights"));

    const auto badLevel = backend.getDistantLand(nlohmann::json::array({"TestWorld", 5, 0, 0}));
    REQUIRE_FALSE(badLevel.has_value());
    CHECK(badLevel.error().type == "DistantLandLevelInvalid");
}
