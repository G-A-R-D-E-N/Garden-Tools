#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "plugin_bytes.hpp"
#include "RadiclePluginCellFixture.hpp"

using namespace cell_fixture;

namespace {

void formId(fo4::test::ByteWriter& out, std::uint32_t id) { out.u32(id); }

void floats(fo4::test::ByteWriter& out, std::initializer_list<float> values) {
    for (const float value : values) out.f32(value);
}

std::size_t beginRef(fo4::test::ByteWriter& out, std::uint32_t id, float x, float y, float z) {
    const auto ref = fo4::test::begin_record(out, "REFR", 0, id);
    fo4::test::ByteWriter name;
    formId(name, 0x00000810u);
    fo4::test::write_subrecord(out, "NAME", name.bytes);
    fo4::test::ByteWriter transform;
    floats(transform, {x, y, z, 0.0f, 0.0f, 0.0f});
    fo4::test::write_subrecord(out, "DATA", transform.bytes);
    return ref;
}

void teleport(fo4::test::ByteWriter& out, std::uint32_t door) {
    fo4::test::ByteWriter tel;
    formId(tel, door);
    floats(tel, {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f});
    tel.u32(0);
    fo4::test::write_subrecord(out, "XTEL", tel.bytes);
}

void cellBlock(fo4::test::ByteWriter& out, std::uint32_t cellId, const auto& writeRefs) {
    const auto top = fo4::test::begin_group(out, "CELL", 0);
    const auto block = beginGroupRaw(out, 0, fo4::GroupType::interior_cell_block);
    const auto subblock = beginGroupRaw(out, 0, fo4::GroupType::interior_cell_subblock);
    const auto cell = fo4::test::begin_record(out, "CELL", 0, cellId);
    const std::vector<std::byte> cellData{std::byte{1}, std::byte{0}};
    fo4::test::write_subrecord(out, "DATA", cellData);
    fo4::test::end_record(out, cell);
    const auto children = beginGroupRaw(out, cellId, fo4::GroupType::cell_children);
    const auto temporary = beginGroupRaw(out, cellId, fo4::GroupType::cell_temporary_children);
    writeRefs();
    endGroupRaw(out, temporary);
    endGroupRaw(out, children);
    endGroupRaw(out, subblock);
    endGroupRaw(out, block);
    fo4::test::end_group(out, top);
}

std::vector<std::byte> relationsPlugin() {
    fo4::test::ByteWriter out;
    writeHeader(out, {});

    const auto statTop = fo4::test::begin_group(out, "STAT", 0);
    const auto stat = fo4::test::begin_record(out, "STAT", 0, 0x00000810u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"Thing\0", 6});
    fo4::test::end_record(out, stat);
    fo4::test::end_group(out, statTop);

    const auto kywdTop = fo4::test::begin_group(out, "KYWD", 0);
    const auto kywd = fo4::test::begin_record(out, "KYWD", 0, 0x00000820u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"LinkWire\0", 9});
    fo4::test::end_record(out, kywd);
    fo4::test::end_group(out, kywdTop);

    cellBlock(out, 0x00000800u, [&] {
        const auto hub = beginRef(out, 0x00000900u, 1.0f, 2.0f, 3.0f);
        fo4::test::ByteWriter parent;
        formId(parent, 0x00000901u);
        parent.u8(0);
        parent.u8(0);
        parent.u8(0);
        parent.u8(0);
        fo4::test::write_subrecord(out, "XESP", parent.bytes);
        fo4::test::ByteWriter linked;
        formId(linked, 0x00000820u);
        formId(linked, 0x00000902u);
        fo4::test::write_subrecord(out, "XLKR", linked.bytes);
        fo4::test::ByteWriter activator;
        formId(activator, 0x00000903u);
        activator.f32(0.5f);
        fo4::test::write_subrecord(out, "XAPR", activator.bytes);
        teleport(out, 0x00000A00u);
        fo4::test::end_record(out, hub);

        fo4::test::end_record(out, beginRef(out, 0x00000901u, 10.0f, 0.0f, 0.0f));
        fo4::test::end_record(out, beginRef(out, 0x00000902u, 20.0f, 0.0f, 0.0f));
        fo4::test::end_record(out, beginRef(out, 0x00000903u, 30.0f, 0.0f, 0.0f));

        const auto child = beginRef(out, 0x00000904u, 40.0f, 0.0f, 0.0f);
        fo4::test::ByteWriter childParent;
        formId(childParent, 0x00000900u);
        childParent.u8(1);
        childParent.u8(0);
        childParent.u8(0);
        childParent.u8(0);
        fo4::test::write_subrecord(out, "XESP", childParent.bytes);
        fo4::test::ByteWriter back;
        formId(back, 0);
        formId(back, 0x00000900u);
        fo4::test::write_subrecord(out, "XLKR", back.bytes);
        fo4::test::end_record(out, child);
    });

    cellBlock(out, 0x00000801u, [&] {
        const auto door = beginRef(out, 0x00000A00u, 500.0f, 600.0f, 700.0f);
        teleport(out, 0x00000900u);
        fo4::test::end_record(out, door);
    });
    return out.bytes;
}

void load(fo4ide::plugin::RadiclePluginBackend& backend, const std::filesystem::path& root) {
    const auto path = root / "Base.esm";
    writeBytes(path, relationsPlugin());
    const nlohmann::json environment{{"plugins", nlohmann::json::array({pluginEntry("Base.esm", path)})}};
    REQUIRE(backend.invoke("environment.LoadMo2", environment).has_value());
}

const nlohmann::json* findRelation(const nlohmann::json& relations, std::string_view kind, std::string_view key) {
    for (const auto& entry : relations) {
        if (entry["kind"] == kind && entry["formKey"] == key) return &entry;
    }
    return nullptr;
}

}  // namespace

TEST_CASE("Native reference relations list both directions with each related reference's cell and position") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, root);

    const auto reply = parseStringResult(backend.getReferenceRelations(nlohmann::json::array({"000900:Base.esm"})));
    CHECK(reply["formKey"] == "000900:Base.esm");
    CHECK(reply["cell"] == "000800:Base.esm");
    CHECK(reply["position"]["z"] == 3.0);
    const auto& relations = reply["relations"];

    const auto* parent = findRelation(relations, "enableParent", "000901:Base.esm");
    REQUIRE(parent != nullptr);
    CHECK((*parent)["position"]["x"] == 10.0);
    CHECK((*parent)["missing"] == false);

    const auto* linked = findRelation(relations, "linkedRef", "000902:Base.esm");
    REQUIRE(linked != nullptr);
    CHECK((*linked)["keyword"]["editorId"] == "LinkWire");

    CHECK(findRelation(relations, "activateParent", "000903:Base.esm") != nullptr);

    const auto* door = findRelation(relations, "teleportDoor", "000A00:Base.esm");
    REQUIRE(door != nullptr);
    CHECK((*door)["cell"] == "000801:Base.esm");
    CHECK((*door)["position"]["y"] == 600.0);
    // Detects: the paired door's own XTEL listed a second time as an incoming teleport.
    CHECK(findRelation(relations, "teleportFrom", "000A00:Base.esm") == nullptr);

    const auto* child = findRelation(relations, "enableChild", "000904:Base.esm");
    REQUIRE(child != nullptr);
    CHECK((*child)["position"]["x"] == 40.0);
    const auto* from = findRelation(relations, "linkedFrom", "000904:Base.esm");
    REQUIRE(from != nullptr);
    CHECK((*from)["keyword"].is_null());
    CHECK(relations.size() == 6);

    const auto childReply = parseStringResult(backend.getReferenceRelations(nlohmann::json::array({"000904:Base.esm"})));
    CHECK(findRelation(childReply["relations"], "enableParent", "000900:Base.esm") != nullptr);
    CHECK(findRelation(childReply["relations"], "linkedRef", "000900:Base.esm") != nullptr);
}

TEST_CASE("Native reference relations refuse a missing argument, a bad key and a record that is not placed") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, root);

    const auto missing = backend.getReferenceRelations(nlohmann::json::array());
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().type == "ReferenceFormKeyMissing");
    const auto bad = backend.getReferenceRelations(nlohmann::json::array({"not a key"}));
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error().type == "InvalidFormKey");
    const auto absent = backend.getReferenceRelations(nlohmann::json::array({"000FFF:Base.esm"}));
    REQUIRE_FALSE(absent.has_value());
    CHECK(absent.error().type == "PlacedReferenceNotFound");
    const auto stat = backend.getReferenceRelations(nlohmann::json::array({"000810:Base.esm"}));
    REQUIRE_FALSE(stat.has_value());
    CHECK(stat.error().type == "PlacedReferenceUnsupported");
}
