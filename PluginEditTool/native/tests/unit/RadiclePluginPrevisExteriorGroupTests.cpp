#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstring>
#include <span>
#include <string_view>

#include <fo4/archive/ba2.hpp>
#include <fo4/nif/nif.hpp>
#include <fo4/nif/nif_import.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/previs/uvd_tile_build.hpp>
#include <fo4/previs/bake_oc.hpp>
#include <fo4/previs/cdx.hpp>
#include <fo4/previs/csg.hpp>
#include <fo4/previs/shared_geom_extra.hpp>
#include <fo4/previs/xcri.hpp>
#include <fo4/core/signature.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "../../src/plugin/previs/RadiclePluginPrevisAssets.hpp"
#include "../../src/plugin/previs/RadiclePluginPrevisPrep.hpp"
#include "../helpers/PrevisMeshId.hpp"
#include "../helpers/TempRoot.hpp"
#include "env_node_fixture.hpp"
#include "plugin_bytes.hpp"

using fo4ide_test::makeEmptyPatch;
using fo4ide_test::makeSingleStatCellSource;
using fo4ide_test::pluginEntry;
using fo4ide_test::readBytes;
using fo4ide_test::sharedObjects;
using fo4ide_test::writeBytes;
using fo4ide_test::writeObjMesh;
using fo4ide_test::writeRockMesh;

namespace {

std::vector<std::byte> twoShapeNif() {
    constexpr std::string_view k_json =
        R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"Pair","mesh":0}],)"
        R"("meshes":[{"name":"Pair","primitives":[{"attributes":{"POSITION":0},"indices":1},)"
        R"({"attributes":{"POSITION":2},"indices":3}]}],"accessors":[)"
        R"({"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},)"
        R"({"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"},)"
        R"({"bufferView":2,"componentType":5126,"count":4,"type":"VEC3"},)"
        R"({"bufferView":3,"componentType":5123,"count":6,"type":"SCALAR"}],"bufferViews":[)"
        R"({"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6},)"
        R"({"buffer":0,"byteOffset":44,"byteLength":48},{"buffer":0,"byteOffset":92,"byteLength":12}],)"
        R"("buffers":[{"byteLength":104,"uri":"pair.bin"}]})";
    std::vector<std::byte> bin;
    const auto putFloats = [&](std::initializer_list<float> values) {
        for (const float value : values) {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &value, sizeof bits);
            for (unsigned shift = 0; shift < 32; shift += 8) bin.push_back(static_cast<std::byte>(bits >> shift));
        }
    };
    const auto putIndices = [&](std::initializer_list<std::uint16_t> values) {
        for (const auto value : values) {
            bin.push_back(static_cast<std::byte>(value & 0xFFu));
            bin.push_back(static_cast<std::byte>(value >> 8));
        }
    };
    putFloats({0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f});
    putIndices({0, 1, 2, 0});
    putFloats({0.0f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f, 2.0f, 2.0f, 0.0f, 0.0f, 2.0f, 0.0f});
    putIndices({0, 1, 2, 0, 2, 3});
    const fo4::nif::ImportOptions options{.material = "PIPEMETAL:Materials\\metal\\PipeMetal.bgsm",
                                          .tex_diffuse = {},
                                          .tex_normal = {},
                                          .box_collision = false,
                                          .hull_collision = false,
                                          .mesh_collision = false,
                                          .body_mass = 0.0f,
                                          .from_blender = false,
                                          .skeleton = {}};
    const auto json = std::as_bytes(std::span<const char>(k_json.data(), k_json.size()));
    return fo4::nif::import_gltf(json, options, [&](std::string_view) { return bin; });
}

}  // namespace

// Detects: a model with several shapes must bake every shape, one CSG row, one _OC object and its physics triangles each, not only the first shape.
TEST_CASE("Native GenerateCellPrevis bakes every shape of a multi-shape model") {
    fo4ide_test::TempRoot root{"fo4ide_previs_two_shapes"};
    const auto dataDir = root.path() / "data";
    const auto pluginDir = root.path() / "plugins";
    const auto sourcePath = pluginDir / "Source.esp";
    const auto patchPath = pluginDir / "Patch.esp";
    writeBytes(sourcePath, makeSingleStatCellSource());
    fo4::previs::CdxFile winnerCdx;
    winnerCdx.rows.push_back({0x80u, 0x00000801u, 3u, 4u});
    writeBytes(dataDir / "Source.cdx", fo4::previs::write_cdx(winnerCdx));
    writeBytes(patchPath, makeEmptyPatch());
    const auto pairBytes = twoShapeNif();
    REQUIRE(fo4::previs::stat_mesh_nif(pairBytes));
    writeBytes(dataDir / std::filesystem::path("Meshes/Rock.nif"), pairBytes);
    const std::filesystem::path shell{FO4IDE_PREVIS_FIXTURES_DIR "/00000FEC_0A82376A_OC.NIF"};
    REQUIRE(std::filesystem::exists(shell));

    auto source = fo4::read_plugin_file(sourcePath);
    fo4::assign_record_form_keys(source);
    std::string cellText;
    for (const auto* rec : fo4::collect_records(source)) {
        if (rec->header.signature == fo4::Signature::from_string("CELL")) {
            cellText = rec->form_key.to_string();
            break;
        }
    }
    REQUIRE(!cellText.empty());

    fo4ide::plugin::RadiclePluginBackend backend;
    const nlohmann::json environment{
        {"plugins",
         nlohmann::json::array({pluginEntry("Source.esp", sourcePath), pluginEntry("Patch.esp", patchPath)})}};
    REQUIRE(backend.invoke("environment.LoadMo2", environment).has_value());
    backend.setDataDirectory(dataDir);

    const auto generated = backend.invokeBackend(
        "GenerateCellPrevis",
        nlohmann::json::array({std::string("Patch.esp"), cellText, std::string("Source.esp"),
                               shell.string(), 1u, true}));
    if (!generated.has_value()) FAIL(generated.error().type + ": " + generated.error().message);
    CHECK((*generated)["csg"]["rows"] == 2);
    CHECK((*generated)["physics"]["triangles"] == 3);
    REQUIRE((*generated)["groups"].size() == 1u);
    const std::filesystem::path ocPath((*generated)["groups"][0]["path"].get<std::string>());
    REQUIRE(std::filesystem::exists(ocPath));
    const auto objects = sharedObjects(ocPath);
    REQUIRE(objects.size() == 2u);
    CHECK(objects[0].data_offset != objects[1].data_offset);
    CHECK(objects[0].vertex_count != objects[1].vertex_count);
    CHECK(objects[0].combined_count == 1u);
    CHECK(objects[1].combined_count == 1u);
}

namespace {

std::vector<std::byte> shapeUnderNodeNif(double translationX, std::string_view rotation = "0,0,0,1") {
    const std::string json =
        R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"Root","children":[1]},)"
        R"({"name":"Part","translation":[)" + std::to_string(translationX) +
        R"(,0,0],"rotation":[)" + std::string(rotation) + R"(],"mesh":0}],"meshes":[{"name":"Part","primitives":[{"attributes":{"POSITION":0},"indices":1}]}],)"
        R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},)"
        R"({"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],"bufferViews":[)"
        R"({"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6}],)"
        R"("buffers":[{"byteLength":44,"uri":"part.bin"}]})";
    std::vector<std::byte> bin;
    for (const float value : {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f}) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof bits);
        for (unsigned shift = 0; shift < 32; shift += 8) bin.push_back(static_cast<std::byte>(bits >> shift));
    }
    for (const std::uint16_t value : {std::uint16_t{0}, std::uint16_t{1}, std::uint16_t{2}, std::uint16_t{0}}) {
        bin.push_back(static_cast<std::byte>(value & 0xFFu));
        bin.push_back(static_cast<std::byte>(value >> 8));
    }
    const fo4::nif::ImportOptions options{.material = "PIPEMETAL:Materials\\metal\\PipeMetal.bgsm",
                                          .tex_diffuse = {},
                                          .tex_normal = {},
                                          .box_collision = false,
                                          .hull_collision = false,
                                          .mesh_collision = false,
                                          .body_mass = 0.0f,
                                          .from_blender = false,
                                          .skeleton = {}};
    return fo4::nif::import_gltf(std::as_bytes(std::span<const char>(json.data(), json.size())), options,
                                 [&](std::string_view) { return bin; });
}

float bakedBoundCentreX(const std::vector<std::byte>& modelBytes, const char* tag) {
    fo4ide_test::TempRoot root{tag};
    const auto dataDir = root.path() / "data";
    const auto pluginDir = root.path() / "plugins";
    const auto sourcePath = pluginDir / "Source.esp";
    const auto patchPath = pluginDir / "Patch.esp";
    writeBytes(sourcePath, makeSingleStatCellSource());
    fo4::previs::CdxFile winnerCdx;
    winnerCdx.rows.push_back({0x80u, 0x00000801u, 3u, 4u});
    writeBytes(dataDir / "Source.cdx", fo4::previs::write_cdx(winnerCdx));
    writeBytes(patchPath, makeEmptyPatch());
    writeBytes(dataDir / std::filesystem::path("Meshes/Rock.nif"), modelBytes);
    const std::filesystem::path shell{FO4IDE_PREVIS_FIXTURES_DIR "/00000FEC_0A82376A_OC.NIF"};
    auto source = fo4::read_plugin_file(sourcePath);
    fo4::assign_record_form_keys(source);
    std::string cellText;
    for (const auto* rec : fo4::collect_records(source)) {
        if (rec->header.signature == fo4::Signature::from_string("CELL")) {
            cellText = rec->form_key.to_string();
            break;
        }
    }
    fo4ide::plugin::RadiclePluginBackend backend;
    const nlohmann::json environment{
        {"plugins",
         nlohmann::json::array({pluginEntry("Source.esp", sourcePath), pluginEntry("Patch.esp", patchPath)})}};
    REQUIRE(backend.invoke("environment.LoadMo2", environment).has_value());
    backend.setDataDirectory(dataDir);
    const auto generated = backend.invokeBackend(
        "GenerateCellPrevis",
        nlohmann::json::array({std::string("Patch.esp"), cellText, std::string("Source.esp"), shell.string(), 1u, true}));
    if (!generated.has_value()) FAIL(generated.error().type + ": " + generated.error().message);
    const std::filesystem::path ocPath((*generated)["groups"][0]["path"].get<std::string>());
    const auto bytes = readBytes(ocPath);
    const auto nif = fo4::nif::read_nif(bytes);
    for (const auto& block : nif.blocks()) {
        if (block.type != "BSPackedCombinedSharedGeomDataExtra") continue;
        fo4::previs::SharedCombinedRecordXform record;
        REQUIRE(fo4::previs::read_shared_combined_record_xform(
            std::span<const std::byte>(bytes).subspan(block.offset, block.size), 0, 0, record));
        return record.bound_center[0];
    }
    FAIL("the emitted _OC carries no shared geometry extra");
    return 0.0f;
}

}  // namespace

// Detects: a shape under a translated node must be baked where the node puts it, so the record's bound moves by the node's translation while the record keeps the reference's own placement.
TEST_CASE("Native GenerateCellPrevis bakes a shape under a translated node where the node puts it") {
    const auto moved = shapeUnderNodeNif(5.0);
    const auto nif = fo4::nif::read_nif(moved);
    float chainX = 0.0f;
    for (std::uint32_t block = 0; block < nif.blocks().size(); ++block) {
        if (fo4::nif::is_shape_block_type(nif.blocks()[block].type)) chainX = fo4::nif::shape_to_global(nif, block).t[0];
    }
    REQUIRE(chainX > 1.0f);
    const auto still = bakedBoundCentreX(shapeUnderNodeNif(0.0), "fo4ide_previs_node_still");
    const auto shifted = bakedBoundCentreX(moved, "fo4ide_previs_node_moved");
    CHECK(shifted - still == Catch::Approx(chainX).margin(1.0));
}

namespace {

std::vector<std::byte> makeMixedExteriorCellSource() {
    namespace en = fo4::test::envnode;
    const auto world_children = static_cast<std::int32_t>(fo4::GroupType::world_children);
    const auto block = static_cast<std::int32_t>(fo4::GroupType::exterior_cell_block);
    const auto subblock = static_cast<std::int32_t>(fo4::GroupType::exterior_cell_subblock);
    const auto cell_children = static_cast<std::int32_t>(fo4::GroupType::cell_children);
    const auto cell_temporary = static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children);
    const auto stat = [](std::uint32_t form, std::string_view model) {
        return en::rec("STAT", form, {{.signature = "MODL", .data = en::zstring(std::string(model))}});
    };
    const auto placed = [](std::uint32_t form, std::uint32_t base, float x, float y) {
        return en::rec("REFR", form,
                       {{.signature = "NAME", .data = en::bytes_of({base})},
                        {.signature = "DATA", .data = en::floats({x, y, 0.0f, 0.0f, 0.0f, 0.0f})}});
    };
    return en::make_plugin(
        {},
        {en::top("STAT", {stat(0x810u, "Meshes/Rock.nif"), stat(0x811u, "Meshes/Pebble.nif"),
                          stat(0x812u, "Meshes/Void.nif")}),
         en::top("WRLD",
                 {en::rec("WRLD", 0x800u, {{.signature = "EDID", .data = en::zstring("Wilderness")}}),
                  en::grp(0x800u, world_children,
                          {en::grp(0u, block,
                                   {en::grp(0u, subblock,
                                            {en::rec("CELL", 0x801u,
                                                     {{.signature = "DATA", .data = {std::byte{0}}},
                                                      {.signature = "XCLC", .data = en::bytes_of({0u, 0u, 0u})}}),
                                             en::grp(0x801u, cell_children,
                                                     {en::grp(0x801u, cell_temporary,
                                                              {placed(0x820u, 0x810u, 0.0f, 0.0f),
                                                               placed(0x821u, 0x811u, 0.0f, 0.0f),
                                                               placed(0x822u, 0x810u, 3000.0f, 3000.0f),
                                                               placed(0x823u, 0x812u, 0.0f, 0.0f)})})})})})})});
}

}  // namespace

// Detects: an exterior cell must bake one _OC per Creation Kit mesh id, with one object per model inside it, one CSG row per model, XCRI ids per reference, kind-6 CDX rows from those ids, and a reference with no model bound left out of all of it; BuildPrevisCdx afterwards must rebuild the same kind-6 rows from the XCRI instead of copying the index row.
TEST_CASE("Native GenerateCellPrevis bakes one _OC per exterior mesh id with matching XCRI and CDX rows") {
    fo4ide_test::TempRoot root{"fo4ide_previs_exterior_ids"};
    const auto dataDir = root.path() / "data";
    const auto pluginDir = root.path() / "plugins";
    const auto sourcePath = pluginDir / "Source.esp";
    const auto patchPath = pluginDir / "Patch.esp";
    writeBytes(sourcePath, makeMixedExteriorCellSource());
    writeBytes(patchPath, makeEmptyPatch());
    fo4::previs::CdxFile winnerCdx;
    winnerCdx.rows.push_back({0u, 0x00000800u, 7u, 9u});
    winnerCdx.rows.push_back({6u, 0x00000800u, 0x7777u, 9u});
    writeBytes(dataDir / "Source.cdx", fo4::previs::write_cdx(winnerCdx));
    writeRockMesh(dataDir);
    writeObjMesh(dataDir, "Meshes/Pebble.nif", "o tri\nv 0 0 0\nv 2 0 0\nv 0 2 0\nf 1 2 3\n");
    writeBytes(dataDir / std::filesystem::path("Meshes/Void.nif"),
               {std::byte{0x4E}, std::byte{0x49}, std::byte{0x46}, std::byte{0}});
    const std::filesystem::path shell{FO4IDE_PREVIS_FIXTURES_DIR "/00000FEC_0A82376A_OC.NIF"};
    REQUIRE(std::filesystem::exists(shell));

    const auto rockBytes = readBytes(dataDir / "Meshes" / "Rock.nif");
    const auto pebbleBytes = readBytes(dataDir / "Meshes" / "Pebble.nif");
    const auto sharedId = fo4ide_test::exteriorMeshId(rockBytes, 0.0, 0.0, 0.0);
    const auto farId = fo4ide_test::exteriorMeshId(rockBytes, 3000.0, 3000.0, 0.0);
    REQUIRE(fo4ide_test::exteriorMeshId(pebbleBytes, 0.0, 0.0, 0.0) == sharedId);
    REQUIRE(farId != sharedId);
    const std::vector<std::uint32_t> ids = std::min(sharedId, farId) == sharedId
                                               ? std::vector<std::uint32_t>{sharedId, farId}
                                               : std::vector<std::uint32_t>{farId, sharedId};

    auto source = fo4::read_plugin_file(sourcePath);
    fo4::assign_record_form_keys(source);
    std::string cellText;
    for (const auto* rec : fo4::collect_records(source)) {
        if (rec->header.signature == fo4::Signature::from_string("CELL")) {
            cellText = rec->form_key.to_string();
            break;
        }
    }
    REQUIRE(!cellText.empty());

    fo4ide::plugin::RadiclePluginBackend backend;
    const nlohmann::json environment{
        {"plugins",
         nlohmann::json::array({pluginEntry("Source.esp", sourcePath), pluginEntry("Patch.esp", patchPath)})}};
    REQUIRE(backend.invoke("environment.LoadMo2", environment).has_value());
    backend.setDataDirectory(dataDir);

    const auto generated = backend.invokeBackend(
        "GenerateCellPrevis",
        nlohmann::json::array({std::string("Patch.esp"), cellText, std::string("Source.esp"),
                               shell.string(), 1u, true}));
    if (!generated.has_value()) FAIL(generated.error().type + ": " + generated.error().message);
    CHECK((*generated)["complete"] == true);
    CHECK((*generated)["meshIds"] == 2);
    CHECK((*generated)["references"] == 3);
    CHECK((*generated)["planSkipped"]["unbounded"] == 1);
    CHECK((*generated)["csg"]["rows"] == 2);

    REQUIRE((*generated)["groups"].size() == 2u);
    std::vector<std::vector<fo4::previs::SharedGeomObject>> objects;
    for (std::size_t index = 0; index < ids.size(); ++index) {
        const auto& group = (*generated)["groups"][index];
        CHECK(group["ocId"] == ids[index]);
        const std::filesystem::path ocPath(group["path"].get<std::string>());
        CHECK(ocPath == dataDir / "Meshes" / "PreCombined" / "Patch.esp" /
                            ("00000801_" + fo4ide_test::meshIdText(ids[index]) + "_OC.NIF"));
        CHECK(group["objects"] == (ids[index] == sharedId ? 2 : 1));
        CHECK(group["instanceCount"] == (ids[index] == sharedId ? 2 : 1));
        REQUIRE(std::filesystem::exists(ocPath));
        objects.push_back(sharedObjects(ocPath));
        CHECK(objects.back().size() == (ids[index] == sharedId ? 2u : 1u));
    }
    const auto& sharedObjectsOfId = objects[ids[0] == sharedId ? 0 : 1];
    const auto& farObjects = objects[ids[0] == sharedId ? 1 : 0];
    REQUIRE(sharedObjectsOfId.size() == 2u);
    REQUIRE(farObjects.size() == 1u);
    CHECK(sharedObjectsOfId[0].data_offset != sharedObjectsOfId[1].data_offset);
    CHECK((farObjects[0].data_offset == sharedObjectsOfId[0].data_offset ||
           farObjects[0].data_offset == sharedObjectsOfId[1].data_offset));

    REQUIRE(backend.invokeBackend("SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    auto patch = fo4::read_plugin_file(patchPath);
    fo4::assign_record_form_keys(patch);
    const auto* cell = fo4::find_record(patch, fo4::FormKey::parse(cellText));
    REQUIRE(cell != nullptr);
    const fo4::Subrecord* xcri = nullptr;
    for (const auto& sub : cell->subrecords) {
        if (sub.signature == fo4::Signature::from_string("XCRI")) xcri = &sub;
    }
    REQUIRE(xcri != nullptr);
    const auto parsed = fo4::previs::parse_xcri_bytes(xcri->data);
    CHECK(parsed.mesh_ids == ids);
    const std::vector<std::pair<std::uint32_t, std::uint32_t>> expectedRefs{
        {0x820u, sharedId}, {0x821u, sharedId}, {0x822u, farId}};
    CHECK(parsed.refs == expectedRefs);

    const auto cdxBytes = readBytes(pluginDir / "Patch.cdx");
    CHECK(fo4::previs::validate_cdx(cdxBytes).empty());
    const auto cdx = fo4::previs::parse_cdx(cdxBytes);
    REQUIRE(cdx.rows.size() == 3u);
    CHECK(cdx.rows[0].key == 0u);
    CHECK(cdx.rows[0].value == 7u);
    for (std::size_t index = 0; index < ids.size(); ++index) {
        const auto& row = cdx.rows[index + 1];
        CHECK(row.form == 0x00000800u);
        CHECK(row.key == 6u);
        CHECK(row.value == ids[index]);
        CHECK(row.extra == 0x00000801u);
    }

    std::filesystem::remove(pluginDir / "Patch.cdx");
    const auto rebuilt = backend.invokeBackend(
        "BuildPrevisCdx", nlohmann::json::array({std::string("Patch.esp"), nlohmann::json::array({cellText}), true}));
    if (!rebuilt.has_value()) FAIL(rebuilt.error().type + ": " + rebuilt.error().message);
    CHECK((*rebuilt)["written"] == 1);
    const auto rebuiltCdx = fo4::previs::parse_cdx(readBytes(pluginDir / "Patch.cdx"));
    REQUIRE(rebuiltCdx.rows.size() == 3u);
    CHECK(rebuiltCdx.rows[0].key == 0u);
    CHECK(rebuiltCdx.rows[0].value == 7u);
    for (std::size_t index = 0; index < ids.size(); ++index) {
        CHECK(rebuiltCdx.rows[index + 1].key == 6u);
        CHECK(rebuiltCdx.rows[index + 1].value == ids[index]);
        CHECK(rebuiltCdx.rows[index + 1].extra == 0x00000801u);
    }
}

// Detects: one model with a shape under a rotated node must leave the plan, XCRI and CDX rows, not abort the whole cell.
TEST_CASE("Native GenerateCellPrevis leaves a rotated-node model out and bakes the rest of the cell") {
    fo4ide_test::TempRoot root{"fo4ide_previs_rotated_node"};
    const auto dataDir = root.path() / "data";
    const auto pluginDir = root.path() / "plugins";
    const auto sourcePath = pluginDir / "Source.esp";
    const auto patchPath = pluginDir / "Patch.esp";
    writeBytes(sourcePath, makeMixedExteriorCellSource());
    writeBytes(patchPath, makeEmptyPatch());
    fo4::previs::CdxFile winnerCdx;
    winnerCdx.rows.push_back({0u, 0x00000800u, 7u, 9u});
    writeBytes(dataDir / "Source.cdx", fo4::previs::write_cdx(winnerCdx));
    writeRockMesh(dataDir);
    const auto turned = shapeUnderNodeNif(0.0, "0,0,0.7071068,0.7071068");
    const auto nif = fo4::nif::read_nif(turned);
    bool rotated = false;
    for (std::uint32_t block = 0; block < nif.blocks().size(); ++block) {
        if (!fo4::nif::is_shape_block_type(nif.blocks()[block].type)) continue;
        rotated = !fo4::previs::csg_frame_is_unrotated(fo4::nif::shape_to_global(nif, block));
    }
    REQUIRE(rotated);
    writeBytes(dataDir / std::filesystem::path("Meshes/Pebble.nif"), turned);
    writeBytes(dataDir / std::filesystem::path("Meshes/Void.nif"),
               {std::byte{0x4E}, std::byte{0x49}, std::byte{0x46}, std::byte{0}});
    const std::filesystem::path shell{FO4IDE_PREVIS_FIXTURES_DIR "/00000FEC_0A82376A_OC.NIF"};
    auto source = fo4::read_plugin_file(sourcePath);
    fo4::assign_record_form_keys(source);
    std::string cellText;
    for (const auto* rec : fo4::collect_records(source)) {
        if (rec->header.signature == fo4::Signature::from_string("CELL")) {
            cellText = rec->form_key.to_string();
            break;
        }
    }
    REQUIRE(!cellText.empty());

    fo4ide::plugin::RadiclePluginBackend backend;
    const nlohmann::json environment{
        {"plugins",
         nlohmann::json::array({pluginEntry("Source.esp", sourcePath), pluginEntry("Patch.esp", patchPath)})}};
    REQUIRE(backend.invoke("environment.LoadMo2", environment).has_value());
    backend.setDataDirectory(dataDir);
    const auto generated = backend.invokeBackend(
        "GenerateCellPrevis",
        nlohmann::json::array({std::string("Patch.esp"), cellText, std::string("Source.esp"), shell.string(), 1u, true}));
    if (!generated.has_value()) FAIL(generated.error().type + ": " + generated.error().message);
    CHECK((*generated)["references"] == 2);
    CHECK((*generated)["planSkipped"]["rotatedNode"] == 1);
    CHECK((*generated)["complete"] == false);
    CHECK((*generated)["ok"] == true);
    CHECK((*generated)["limitations"] == nlohmann::json::array({"rotated_node_refs:1"}));
    CHECK((*generated)["csg"]["rows"] == 1);

    REQUIRE(backend.invokeBackend("SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    auto patch = fo4::read_plugin_file(patchPath);
    fo4::assign_record_form_keys(patch);
    const auto* cell = fo4::find_record(patch, fo4::FormKey::parse(cellText));
    REQUIRE(cell != nullptr);
    const fo4::Subrecord* xcri = nullptr;
    for (const auto& sub : cell->subrecords) {
        if (sub.signature == fo4::Signature::from_string("XCRI")) xcri = &sub;
    }
    REQUIRE(xcri != nullptr);
    const auto parsed = fo4::previs::parse_xcri_bytes(xcri->data);
    REQUIRE(parsed.refs.size() == 2u);
    CHECK(parsed.refs[0].first == 0x820u);
    CHECK(parsed.refs[1].first == 0x822u);
}
