#include <algorithm>
#include "../helpers/TempRoot.hpp"
#include <cctype>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4/forms/cell.hpp>
#include <fo4/forms/placed_reference.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4ide/app/PluginBackendTarget.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "plugin_bytes.hpp"

namespace {

std::filesystem::path tempRoot() {
    const auto id = fo4ide_test::uniqueTempName();
    return std::filesystem::temp_directory_path() /
           ("fo4ide_exterior_cell_" + id);
}

struct Cleanup {
    std::filesystem::path root;
    ~Cleanup() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

std::vector<std::byte> worldspacePlugin() {
    fo4::test::ByteWriter out;
    const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0, 131);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(2);
    hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);

    const auto group = fo4::test::begin_group(out, "WRLD", 0);
    const auto world = fo4::test::begin_record(out, "WRLD", 0, 0x00000800, 131);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"TestWorld\0", 10});
    fo4::test::end_record(out, world);
    fo4::test::end_group(out, group);
    return out.bytes;
}

void writeBytes(const std::filesystem::path& path,
                const std::vector<std::byte>& bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    REQUIRE(stream.good());
    stream.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    REQUIRE(stream.good());
}

std::vector<std::byte> readBytes(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    REQUIRE(stream.good());
    const auto size = stream.tellg();
    REQUIRE(size >= 0);
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    stream.seekg(0);
    if (!bytes.empty()) {
        stream.read(reinterpret_cast<char*>(bytes.data()),
                    static_cast<std::streamsize>(bytes.size()));
        REQUIRE(stream.good());
    }
    return bytes;
}

void load(fo4ide::plugin::RadiclePluginBackend& backend,
          const std::filesystem::path& path) {
    const auto result = backend.invoke(
        "environment.LoadMo2",
        nlohmann::json{{"plugins", nlohmann::json::array({{
            {"name", "Patch.esp"},
            {"path", path.string()},
            {"source", "ExteriorCellTest"},
            {"resolved", true}
        }})}});
    REQUIRE(result.has_value());
}

nlohmann::json parseStringResult(const fo4ide::Result<nlohmann::json>& result) {
    REQUIRE(result.has_value());
    REQUIRE(result->is_string());
    return nlohmann::json::parse(result->get<std::string>());
}

bool pendingPlugin(fo4ide::plugin::RadiclePluginBackend& backend, std::size_t index) {
    const auto plugins = backend.invoke("appInterop.GetPlugins", nlohmann::json::array());
    REQUIRE(plugins.has_value());
    return nlohmann::json::parse(plugins->get<std::string>()).at(index).at("Pending").get<bool>();
}

std::string placedBaseKey(fo4ide::plugin::RadiclePluginBackend& backend) {
    return parseStringResult(backend.invokeBackend(
        "CreateRecord",
        nlohmann::json::array({
            "Patch.esp",
            "EYES",
            nlohmann::json{{"editorId", "PlacedBase"}, {"fullText", "Base"}, {"icon", "Textures\\Eyes\\base.dds"}}
        })))["formKey"].get<std::string>();
}

std::pair<std::string, std::string> interiorCellAndBase(fo4ide::plugin::RadiclePluginBackend& backend) {
    const auto cell = parseStringResult(backend.createInteriorCell(
        nlohmann::json::array({"Patch.esp", "Kitchen"})))["formKey"].get<std::string>();
    return {cell, placedBaseKey(backend)};
}

std::string lowerEditorId(const fo4::Record& record) {
    std::string text;
    for (const auto& subrecord : record.subrecords) {
        if (subrecord.signature != fo4::sig_edid) continue;
        for (const auto byte : subrecord.data) {
            if (byte == std::byte{0}) break;
            text.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(byte))));
        }
    }
    return text;
}

}

TEST_CASE("PluginEditTool stores a CELL UTF-8 EditorID as Windows-1252") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "mods" / "CellMod" / "Patch.esp";
    writeBytes(path, worldspacePlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);

    const nlohmann::json payload{
        {"worldspace", "000800:Patch.esp"},
        {"x", -33},
        {"y", 32},
        {"editorId", "Caf\xC3\xA9"}
    };
    REQUIRE(backend.invokeBackend(
        "CreateRecord",
        nlohmann::json::array({"Patch.esp", "CELL", payload})).has_value());
    REQUIRE(backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());

    const auto disk = fo4::read_plugin_file(path);
    const auto* record = fo4::find_record(disk, fo4::FormKey::parse("000900:Patch.esp"));
    REQUIRE(record != nullptr);
    const auto edid = std::find_if(record->subrecords.begin(), record->subrecords.end(),
        [](const fo4::Subrecord& sub) { return sub.signature == fo4::sig_edid; });
    REQUIRE(edid != record->subrecords.end());
    CHECK(edid->data == std::vector<std::byte>{
        std::byte{'C'}, std::byte{'a'}, std::byte{'f'}, std::byte{0xE9}, std::byte{0}});
}

TEST_CASE("PluginEditTool creates a new exterior CELL in the WRLD hierarchy") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "mods" / "CellMod" / "Patch.esp";
    writeBytes(path, worldspacePlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);

    const nlohmann::json payload{
        {"worldspace", "000800:Patch.esp"},
        {"x", -33},
        {"y", 32},
        {"editorId", "CreatedExterior"}
    };
    const auto created = parseStringResult(backend.invokeBackend(
        "CreateRecord",
        nlohmann::json::array({"Patch.esp", "CELL", payload})));
    CHECK(created.at("signature") == "CELL");
    CHECK(created.at("formKey") == "000900:Patch.esp");
    CHECK(backend.getPlacedReferencesAtGrid(
        nlohmann::json::array({"000800:Patch.esp", -33, 32})).has_value());
    const auto wrapped = backend.getPlacedReferencesAtGrid(
        nlohmann::json::array({"000800:Patch.esp", 4294967263u, 32}));
    REQUIRE_FALSE(wrapped.has_value());
    CHECK(wrapped.error().type == "CellGridArgumentsMissing");
    CHECK_FALSE(backend.getPlacedReferencesAtGrid(
        nlohmann::json::array({"000800:Patch.esp", -33, -2147483649LL})).has_value());

    REQUIRE(backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto disk = fo4::read_plugin_file(path);
    CHECK(disk.header.next_form_id == 0x901u);
    CHECK(disk.header.record_count == 6u);
    const auto world = fo4::FormKey::parse("000800:Patch.esp");
    const auto* cell = fo4::forms::find_exterior_cell(disk, world, -33, 32);
    REQUIRE(cell != nullptr);
    CHECK(cell->form_key == fo4::FormKey::parse("000900:Patch.esp"));
}

TEST_CASE("Native resolveWorldspace names the worldspace that owns an exterior CELL") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "mods" / "CellMod" / "Patch.esp";
    writeBytes(path, worldspacePlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);

    const nlohmann::json payload{
        {"worldspace", "000800:Patch.esp"},
        {"x", -33},
        {"y", 32},
        {"editorId", "CreatedExterior"}
    };
    REQUIRE(backend.invokeBackend(
        "CreateRecord",
        nlohmann::json::array({"Patch.esp", "CELL", payload})).has_value());

    const auto resolved = parseStringResult(backend.resolveWorldspace(
        nlohmann::json::array({"000900:Patch.esp"})));
    CHECK(resolved.at("cellFormKey") == "000900:Patch.esp");
    CHECK(resolved.at("worldspaceFormKey") == "000800:Patch.esp");

    const auto missing = parseStringResult(backend.resolveWorldspace(
        nlohmann::json::array({"000999:Patch.esp"})));
    CHECK(missing.at("error") == "Cell not found: 000999:Patch.esp");
}

TEST_CASE("Native resolveWorldspaceId maps a worldspace EditorID or FormKey to its FormKey") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "mods" / "CellMod" / "Patch.esp";
    writeBytes(path, worldspacePlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);

    const auto byEditorId = parseStringResult(backend.resolveWorldspaceId(
        nlohmann::json::array({"TestWorld"})));
    CHECK(byEditorId.at("worldspaceFormKey") == "000800:Patch.esp");

    const auto byFormKey = parseStringResult(backend.resolveWorldspaceId(
        nlohmann::json::array({"000800:Patch.esp"})));
    CHECK(byFormKey.at("worldspaceFormKey") == "000800:Patch.esp");

    const auto missing = parseStringResult(backend.resolveWorldspaceId(
        nlohmann::json::array({"NoSuchWorld"})));
    CHECK(missing.at("error") == "Worldspace not found: NoSuchWorld");
}

TEST_CASE("PluginEditTool refuses an occupied exterior CELL coordinate transactionally") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "mods" / "CellMod" / "Patch.esp";
    writeBytes(path, worldspacePlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);
    const nlohmann::json payload{
        {"worldspace", "000800:Patch.esp"},
        {"x", 1},
        {"y", 2}
    };
    REQUIRE(backend.invokeBackend(
        "CreateRecord",
        nlohmann::json::array({"Patch.esp", "CELL", payload})).has_value());
    const auto before = readBytes(path);

    const auto duplicate = backend.invokeBackend(
        "CreateRecord",
        nlohmann::json::array({"Patch.esp", "CELL", payload}));
    REQUIRE_FALSE(duplicate.has_value());
    CHECK(duplicate.error().type == "CellCreateFailed");
    CHECK(readBytes(path) == before);
}

TEST_CASE("PluginEditTool rejects invalid exterior CELL payloads before writing") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "mods" / "CellMod" / "Patch.esp";
    writeBytes(path, worldspacePlugin());
    const auto before = readBytes(path);

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);

    const auto missingWorld = backend.invokeBackend(
        "CreateRecord",
        nlohmann::json::array({
            "Patch.esp",
            "CELL",
            nlohmann::json{{"worldspace", "000801:Patch.esp"}, {"x", 0}, {"y", 0}}
        }));
    REQUIRE_FALSE(missingWorld.has_value());
    CHECK(missingWorld.error().type == "CellCreateFailed");

    const auto outOfBounds = backend.invokeBackend(
        "CreateRecord",
        nlohmann::json::array({
            "Patch.esp",
            "CELL",
            nlohmann::json{{"worldspace", "000800:Patch.esp"}, {"x", 111}, {"y", 0}}
        }));
    REQUIRE_FALSE(outOfBounds.has_value());
    CHECK(outOfBounds.error().type == "CellCreateFailed");

    const auto wrapped = backend.invokeBackend(
        "CreateRecord",
        nlohmann::json::array({
            "Patch.esp",
            "CELL",
            nlohmann::json{{"worldspace", "000800:Patch.esp"}, {"x", 18446744073709551583ULL}, {"y", 32}}
        }));
    REQUIRE_FALSE(wrapped.has_value());
    CHECK(wrapped.error().type == "InvalidRecordCreationPayload");
    CHECK(readBytes(path) == before);
}

TEST_CASE("PluginEditTool places a REFR in a CELL the plugin owns") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "mods" / "CellMod" / "Patch.esp";
    writeBytes(path, worldspacePlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);

    const auto cellResult = backend.invokeBackend(
        "CreateRecord",
        nlohmann::json::array({
            "Patch.esp",
            "CELL",
            nlohmann::json{{"worldspace", "000800:Patch.esp"}, {"x", -33}, {"y", 32}}
        }));
    const auto cell = parseStringResult(cellResult)["formKey"].get<std::string>();
    const auto baseResult = backend.invokeBackend(
        "CreateRecord",
        nlohmann::json::array({
            "Patch.esp",
            "EYES",
            nlohmann::json{{"editorId", "PlacedBase"}, {"fullText", "Base"}, {"icon", "Textures\\Eyes\\base.dds"}}
        }));
    const auto base = parseStringResult(baseResult)["formKey"].get<std::string>();

    const auto placed = backend.createPlacedObject(nlohmann::json::array({
        "Patch.esp", cell, base, -135068.0, 131172.0, 30.0, 0.25, -0.5, 1.75, false
    }));
    REQUIRE(placed.has_value());
    const auto placedKey = parseStringResult(placed)["formKey"].get<std::string>();
    REQUIRE(backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());

    const auto disk = fo4::read_plugin_file(path);
    const auto refs = fo4::forms::placed_references_for_cell(disk, fo4::FormKey::parse(cell));
    REQUIRE(refs.size() == 1u);
    CHECK(refs[0].record->form_key == fo4::FormKey::parse(placedKey));
    CHECK_FALSE(refs[0].persistent);
    CHECK(refs[0].base == fo4::FormKey::parse(base));
    CHECK(refs[0].transform.x == -135068.0f);
    CHECK(refs[0].transform.y == 131172.0f);
    CHECK(refs[0].transform.z == 30.0f);
    CHECK(refs[0].transform.rx == 0.25f);
    CHECK(refs[0].transform.ry == -0.5f);
    CHECK(refs[0].transform.rz == 1.75f);

    const auto foreign = backend.createPlacedObject(nlohmann::json::array({
        "Patch.esp", "000800:Patch.esp", base, 0.0, 0.0, 0.0
    }));
    REQUIRE_FALSE(foreign.has_value());
    CHECK(foreign.error().type == "PlacedReferenceCreateFailed");

    const auto missing = backend.createPlacedObject(nlohmann::json::array({"Patch.esp", cell, base}));
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().type == "PlacedObjectArgumentsMissing");
}

TEST_CASE("PluginEditTool places a persistent initially disabled REFR in a new interior CELL through the RPC target") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "mods" / "CellMod" / "Patch.esp";
    writeBytes(path, worldspacePlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);
    fo4ide::app::PluginBackendTarget target(backend, "backend");

    const auto cell = parseStringResult(target.invoke(
        "CreateInteriorCell",
        nlohmann::json::array({"Patch.esp", "Kitchen"})))["formKey"].get<std::string>();
    const auto base = parseStringResult(target.invoke(
        "CreateRecord",
        nlohmann::json::array({
            "Patch.esp",
            "EYES",
            nlohmann::json{{"editorId", "PlacedBase"}, {"fullText", "Base"}, {"icon", "Textures\\Eyes\\base.dds"}}
        })))["formKey"].get<std::string>();
    const auto placed = target.invoke(
        "CreatePlacedObject",
        nlohmann::json::array({"Patch.esp", cell, base, 1.0, 2.0, 3.0, 0.0, 0.0, 0.0, true, true}));
    REQUIRE(placed.has_value());
    REQUIRE(backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());

    const auto disk = fo4::read_plugin_file(path);
    const auto refs = fo4::forms::placed_references_for_cell(disk, fo4::FormKey::parse(cell));
    REQUIRE(refs.size() == 1u);
    CHECK(refs[0].persistent);
    CHECK(refs[0].record->header.flags.test(fo4::RecordFlags::persistent));
    CHECK(refs[0].record->header.flags.test(fo4::RecordFlags::initially_disabled));
}

TEST_CASE("PluginEditTool createPlacedObject defaults to a persistent enabled reference with zero rotation") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "mods" / "CellMod" / "Patch.esp";
    writeBytes(path, worldspacePlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);
    const auto [cell, base] = interiorCellAndBase(backend);

    const auto first = parseStringResult(backend.createPlacedObject(nlohmann::json::array({
        "Patch.esp", cell, base, 1.0, 2.0, 3.0})))["formKey"].get<std::string>();
    REQUIRE(backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());

    const auto disk = fo4::read_plugin_file(path);
    const auto refs = fo4::forms::placed_references_for_cell(disk, fo4::FormKey::parse(cell));
    REQUIRE(refs.size() == 1u);
    CHECK(refs[0].record->form_key == fo4::FormKey::parse(first));
    CHECK(refs[0].persistent);
    CHECK(refs[0].record->header.flags.test(fo4::RecordFlags::persistent));
    CHECK_FALSE(refs[0].record->header.flags.test(fo4::RecordFlags::initially_disabled));
    CHECK(refs[0].transform.x == 1.0f);
    CHECK(refs[0].transform.y == 2.0f);
    CHECK(refs[0].transform.z == 3.0f);
    CHECK(refs[0].transform.rx == 0.0f);
    CHECK(refs[0].transform.ry == 0.0f);
    CHECK(refs[0].transform.rz == 0.0f);

    const auto second = parseStringResult(backend.createPlacedObject(nlohmann::json::array({
        "Patch.esp", cell, base, 4.0, 5.0, 6.0, 0.0, 0.0, 0.0, false, nullptr})))["formKey"].get<std::string>();
    REQUIRE(backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());

    const auto reread = fo4::read_plugin_file(path);
    const auto twoRefs = fo4::forms::placed_references_for_cell(reread, fo4::FormKey::parse(cell));
    REQUIRE(twoRefs.size() == 2u);
    const auto secondKey = fo4::FormKey::parse(second);
    const auto found = std::find_if(twoRefs.begin(), twoRefs.end(), [&](const auto& ref) {
        return ref.record->form_key == secondKey;
    });
    REQUIRE(found != twoRefs.end());
    CHECK_FALSE(found->persistent);
    CHECK_FALSE(found->record->header.flags.test(fo4::RecordFlags::persistent));
    CHECK_FALSE(found->record->header.flags.test(fo4::RecordFlags::initially_disabled));
}

TEST_CASE("PluginEditTool createPlacedObject refuses malformed arguments without staging") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "mods" / "CellMod" / "Patch.esp";
    writeBytes(path, worldspacePlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);
    const auto [cell, base] = interiorCellAndBase(backend);
    REQUIRE(backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto before = readBytes(path);

    const std::vector<std::pair<nlohmann::json, std::string>> refusals{
        {nlohmann::json::array({"Patch.esp", "zz", base, 1.0, 2.0, 3.0}), "InvalidFormKey"},
        {nlohmann::json::array({"Patch.esp", cell, "zz", 1.0, 2.0, 3.0}), "InvalidFormKey"},
        {nlohmann::json::array({"Patch.esp", cell, base, "1", 2.0, 3.0}), "PlacedObjectArgumentsMissing"},
        {nlohmann::json::array({"Patch.esp", cell, base, 1.0, nullptr, 3.0}), "PlacedObjectArgumentsMissing"},
        {nlohmann::json::array({"Patch.esp", cell, base, 1.0, 2.0}), "PlacedObjectArgumentsMissing"},
        {nlohmann::json::array({"", "", "", 1.0, 2.0, 3.0}), "PlacedObjectArgumentsMissing"},
        {nlohmann::json::array({"Nope.esp", cell, base, 1.0, 2.0, 3.0}), "PluginNotLoaded"},
        {nlohmann::json::array({"Patch.esp", cell, "000899:Patch.esp", 1.0, 2.0, 3.0}), "PlacedReferenceCreateFailed"},
        {nlohmann::json::array({"Patch.esp", cell, "000800:Other.esm", 1.0, 2.0, 3.0}), "PlacedReferenceCreateFailed"},
        {nlohmann::json::array({"Patch.esp", base, base, 1.0, 2.0, 3.0}), "PlacedReferenceCreateFailed"},
        {nlohmann::json::array({"Patch.esp", cell, base, 1e39, 2.0, 3.0}), "PlacedReferenceCreateFailed"}
    };
    for (const auto& [arguments, type] : refusals) {
        INFO(type);
        const auto refused = backend.createPlacedObject(arguments);
        REQUIRE_FALSE(refused.has_value());
        CHECK(refused.error().type == type);
    }
    CHECK_FALSE(pendingPlugin(backend, 0));
    const bool unchanged = readBytes(path) == before;
    CHECK(unchanged);
}

TEST_CASE("PluginEditTool createInteriorCell refuses empty, duplicate and NUL editor IDs without staging a second cell") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "mods" / "CellMod" / "Patch.esp";
    writeBytes(path, worldspacePlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);

    const std::vector<std::pair<nlohmann::json, std::string>> missing{
        {nlohmann::json::array({"Patch.esp", ""}), "InteriorCellArgumentsMissing"},
        {nlohmann::json::array({"", "Kitchen"}), "InteriorCellArgumentsMissing"},
        {nlohmann::json::array({"Nope.esp", "Kitchen"}), "PluginNotLoaded"}
    };
    for (const auto& [arguments, type] : missing) {
        INFO(type);
        const auto refused = backend.createInteriorCell(arguments);
        REQUIRE_FALSE(refused.has_value());
        CHECK(refused.error().type == type);
    }

    REQUIRE(backend.createInteriorCell(nlohmann::json::array({"Patch.esp", "Kitchen"})).has_value());
    const std::vector<std::pair<nlohmann::json, std::string>> duplicates{
        {nlohmann::json::array({"Patch.esp", "Kitchen"}), "InteriorCellCreateFailed"},
        {nlohmann::json::array({"Patch.esp", "KITCHEN"}), "InteriorCellCreateFailed"},
        {nlohmann::json::array({"Patch.esp", std::string("Bad\0Id", 6)}), "InteriorCellCreateFailed"}
    };
    for (const auto& [arguments, type] : duplicates) {
        INFO(type);
        const auto refused = backend.createInteriorCell(arguments);
        REQUIRE_FALSE(refused.has_value());
        CHECK(refused.error().type == type);
    }

    REQUIRE(backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto disk = fo4::read_plugin_file(path);
    const auto records = fo4::collect_records(disk);
    const auto kitchens = std::count_if(records.begin(), records.end(), [](const fo4::Record* record) {
        return record->header.signature == fo4::Signature::from_string("CELL") &&
               lowerEditorId(*record) == "kitchen";
    });
    CHECK(kitchens == 1);
}

TEST_CASE("PluginEditTool createPlacedObject refuses a persistent reference and a position outside its exterior CELL grid") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "mods" / "CellMod" / "Patch.esp";
    writeBytes(path, worldspacePlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);
    const auto cell = parseStringResult(backend.invokeBackend(
        "CreateRecord",
        nlohmann::json::array({
            "Patch.esp",
            "CELL",
            nlohmann::json{{"worldspace", "000800:Patch.esp"}, {"x", -33}, {"y", 32}}
        })))["formKey"].get<std::string>();
    const auto base = placedBaseKey(backend);
    REQUIRE(backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());

    const auto persistent = backend.createPlacedObject(nlohmann::json::array({
        "Patch.esp", cell, base, -135068.0, 131172.0, 30.0, 0.0, 0.0, 0.0, true
    }));
    REQUIRE_FALSE(persistent.has_value());
    CHECK(persistent.error().type == "PlacedReferenceCreateFailed");

    const auto outside = backend.createPlacedObject(nlohmann::json::array({
        "Patch.esp", cell, base, 0.0, 0.0, 0.0
    }));
    REQUIRE_FALSE(outside.has_value());
    CHECK(outside.error().type == "PlacedReferenceCreateFailed");
    CHECK_FALSE(pendingPlugin(backend, 0));

    REQUIRE(backend.createPlacedObject(nlohmann::json::array({
        "Patch.esp", cell, base, -135068.0, 131172.0, 30.0, 0.25, -0.5, 1.75, false
    })).has_value());
    CHECK(pendingPlugin(backend, 0));
}

TEST_CASE("PluginEditTool placement and interior cell creation are refused on a protected plugin and when the file changed on disk") {
    const auto root = tempRoot();
    Cleanup cleanup{root};

    const auto protectedPath = root / "protected" / "Patch.esp";
    writeBytes(protectedPath, worldspacePlugin());
    const auto protectedBefore = readBytes(protectedPath);
    fo4ide::plugin::RadiclePluginBackend protectedBackend;
    const nlohmann::json environment{
        {"plugins", nlohmann::json::array({
            nlohmann::json{
                {"name", "Patch.esp"},
                {"path", protectedPath.string()},
                {"source", "data"},
                {"resolved", true}
            }
        })}
    };
    REQUIRE(protectedBackend.invoke("environment.LoadMo2", environment).has_value());
    const auto protectedCell = protectedBackend.createInteriorCell(
        nlohmann::json::array({"Patch.esp", "Kitchen"}));
    REQUIRE_FALSE(protectedCell.has_value());
    CHECK(protectedCell.error().type == "PluginReadOnly");
    const auto protectedPlaced = protectedBackend.createPlacedObject(nlohmann::json::array({
        "Patch.esp", "000801:Patch.esp", "000802:Patch.esp", 0.0, 0.0, 0.0
    }));
    REQUIRE_FALSE(protectedPlaced.has_value());
    CHECK(protectedPlaced.error().type == "PluginReadOnly");
    CHECK_FALSE(pendingPlugin(protectedBackend, 0));
    const bool protectedUnchanged = readBytes(protectedPath) == protectedBefore;
    CHECK(protectedUnchanged);

    const auto changedPath = root / "changed" / "Patch.esp";
    writeBytes(changedPath, worldspacePlugin());
    fo4ide::plugin::RadiclePluginBackend changedBackend;
    load(changedBackend, changedPath);
    const auto loadedTime = std::filesystem::last_write_time(changedPath);
    writeBytes(changedPath, worldspacePlugin());
    std::filesystem::last_write_time(changedPath, loadedTime + std::chrono::seconds(2));
    const auto changedBefore = readBytes(changedPath);

    const auto changedCell = changedBackend.createInteriorCell(
        nlohmann::json::array({"Patch.esp", "Kitchen"}));
    REQUIRE_FALSE(changedCell.has_value());
    CHECK(changedCell.error().type == "PluginChangedOnDisk");
    const auto changedPlaced = changedBackend.createPlacedObject(nlohmann::json::array({
        "Patch.esp", "000801:Patch.esp", "000802:Patch.esp", 0.0, 0.0, 0.0
    }));
    REQUIRE_FALSE(changedPlaced.has_value());
    CHECK(changedPlaced.error().type == "PluginChangedOnDisk");
    CHECK_FALSE(pendingPlugin(changedBackend, 0));
    const bool changedUnchanged = readBytes(changedPath) == changedBefore;
    CHECK(changedUnchanged);
}

TEST_CASE("PluginEditTool duplicateInteriorCell copies the cell and its references and refuses exterior cells and taken names") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "mods" / "CellMod" / "Patch.esp";
    writeBytes(path, worldspacePlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);
    const auto [cell, base] = interiorCellAndBase(backend);
    const auto placed = parseStringResult(backend.createPlacedObject(nlohmann::json::array({
        "Patch.esp", cell, base, 1.0, 2.0, 3.0})))["formKey"].get<std::string>();

    const auto copied = parseStringResult(backend.duplicateInteriorCell(
        nlohmann::json::array({"Patch.esp", cell, "KitchenCopy"})));
    CHECK(copied.at("references") == 1);
    CHECK(copied.at("navmeshesSkipped") == 0);
    const auto copy = copied.at("formKey").get<std::string>();
    CHECK(copy != cell);

    const std::vector<std::pair<nlohmann::json, std::string>> refusals{
        {nlohmann::json::array({"Patch.esp", cell, ""}), "InteriorCellArgumentsMissing"},
        {nlohmann::json::array({"Patch.esp", "zz", "Other"}), "InvalidFormKey"},
        {nlohmann::json::array({"Nope.esp", cell, "Other"}), "PluginNotLoaded"},
        {nlohmann::json::array({"Patch.esp", cell, "kitchencopy"}), "InteriorCellDuplicateFailed"},
        {nlohmann::json::array({"Patch.esp", "000800:Patch.esp", "Other"}), "InteriorCellDuplicateFailed"}
    };
    for (const auto& [arguments, type] : refusals) {
        INFO(type << " " << arguments.dump());
        const auto refused = backend.duplicateInteriorCell(arguments);
        REQUIRE_FALSE(refused.has_value());
        CHECK(refused.error().type == type);
    }

    REQUIRE(backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto disk = fo4::read_plugin_file(path);
    const auto copiedCell = fo4::FormKey::parse(copy);
    const auto* record = fo4::find_record(disk, copiedCell);
    REQUIRE(record != nullptr);
    CHECK(lowerEditorId(*record) == "kitchencopy");
    const auto refs = fo4::forms::placed_references_for_cell(disk, copiedCell);
    REQUIRE(refs.size() == 1u);
    CHECK(refs[0].record->form_key != fo4::FormKey::parse(placed));
    CHECK(refs[0].persistent);
    CHECK(fo4::forms::placed_references_for_cell(disk, fo4::FormKey::parse(cell)).size() == 1u);
}

TEST_CASE("PluginEditTool createWorldspace and deleteCell add a worldspace and remove the plugin's own cells") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "mods" / "CellMod" / "Patch.esp";
    writeBytes(path, worldspacePlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);
    const auto [cell, base] = interiorCellAndBase(backend);
    static_cast<void>(parseStringResult(backend.createPlacedObject(nlohmann::json::array({
        "Patch.esp", cell, base, 1.0, 2.0, 3.0}))));
    const auto pantry = parseStringResult(backend.createInteriorCell(
        nlohmann::json::array({"Patch.esp", "Pantry"})))["formKey"].get<std::string>();

    const auto world = parseStringResult(backend.createWorldspace(
        nlohmann::json::array({"Patch.esp", "NewLands"})));
    const auto worldspace = world.at("worldspace").get<std::string>();
    const auto persistentCell = world.at("persistentCell").get<std::string>();
    CHECK(worldspace != persistentCell);

    const auto removed = parseStringResult(backend.deleteCell(nlohmann::json::array({"Patch.esp", cell})));
    CHECK(removed.at("references") == 1);
    CHECK(removed.at("navmeshes") == 0);

    const std::vector<std::pair<nlohmann::json, std::string>> worldRefusals{
        {nlohmann::json::array({"Patch.esp", ""}), "WorldspaceArgumentsMissing"},
        {nlohmann::json::array({"Nope.esp", "Other"}), "PluginNotLoaded"},
        {nlohmann::json::array({"Patch.esp", "newlands"}), "WorldspaceCreateFailed"},
        {nlohmann::json::array({"Patch.esp", "testworld"}), "WorldspaceCreateFailed"}
    };
    for (const auto& [arguments, type] : worldRefusals) {
        INFO(type << " " << arguments.dump());
        const auto refused = backend.createWorldspace(arguments);
        REQUIRE_FALSE(refused.has_value());
        CHECK(refused.error().type == type);
    }
    const std::vector<std::pair<nlohmann::json, std::string>> deleteRefusals{
        {nlohmann::json::array({"Patch.esp", ""}), "CellArgumentsMissing"},
        {nlohmann::json::array({"Patch.esp", "zz"}), "InvalidFormKey"},
        {nlohmann::json::array({"Nope.esp", pantry}), "PluginNotLoaded"},
        {nlohmann::json::array({"Patch.esp", "000800:Other.esp"}), "CellNotLocal"},
        {nlohmann::json::array({"Patch.esp", cell}), "CellDeleteFailed"},
        {nlohmann::json::array({"Patch.esp", persistentCell}), "CellDeleteFailed"},
        {nlohmann::json::array({"Patch.esp", worldspace}), "CellDeleteFailed"}
    };
    for (const auto& [arguments, type] : deleteRefusals) {
        INFO(type << " " << arguments.dump());
        const auto refused = backend.deleteCell(arguments);
        REQUIRE_FALSE(refused.has_value());
        CHECK(refused.error().type == type);
    }

    REQUIRE(backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto disk = fo4::read_plugin_file(path);
    CHECK(fo4::find_record(disk, fo4::FormKey::parse(cell)) == nullptr);
    CHECK(fo4::find_record(disk, fo4::FormKey::parse(pantry)) != nullptr);
    const auto* worldRecord = fo4::find_record(disk, fo4::FormKey::parse(worldspace));
    REQUIRE(worldRecord != nullptr);
    CHECK(lowerEditorId(*worldRecord) == "newlands");
    CHECK(fo4::find_record(disk, fo4::FormKey::parse(persistentCell)) != nullptr);
}

// Detects: a cell delete that drops records another plugin overrides or refers to.
TEST_CASE("PluginEditTool deleteCell refuses a cell another plugin overrides or refers into") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto patchPath = root / "mods" / "CellMod" / "Patch.esp";
    const auto laterPath = root / "mods" / "LaterMod" / "Later.esp";
    writeBytes(patchPath, worldspacePlugin());
    fo4::test::ByteWriter later;
    const auto tes4 = fo4::test::begin_record(later, "TES4", 0, 0, 131);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(0);
    hedr.u32(0x900);
    fo4::test::write_subrecord(later, "HEDR", hedr.bytes);
    fo4::test::end_record(later, tes4);
    writeBytes(laterPath, later.bytes);

    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2", nlohmann::json{{"plugins", nlohmann::json::array({
        {{"name", "Patch.esp"}, {"path", patchPath.string()}, {"source", "ExteriorCellTest"}, {"resolved", true}},
        {{"name", "Later.esp"}, {"path", laterPath.string()}, {"source", "ExteriorCellTest"}, {"resolved", true}}
    })}}).has_value());
    const auto [pantry, base] = interiorCellAndBase(backend);
    const auto attic = parseStringResult(backend.createInteriorCell(
        nlohmann::json::array({"Patch.esp", "Attic"})))["formKey"].get<std::string>();
    const auto atticRef = parseStringResult(backend.createPlacedObject(nlohmann::json::array({
        "Patch.esp", attic, base, 1.0, 2.0, 3.0})))["formKey"].get<std::string>();

    REQUIRE(backend.invoke("backend.CopyAsOverride",
        nlohmann::json::array({"Patch.esp", pantry, "Later.esp", false})).has_value());
    const auto overridden = backend.deleteCell(nlohmann::json::array({"Patch.esp", pantry}));
    REQUIRE_FALSE(overridden.has_value());
    CHECK(overridden.error().type == "CellHasExternalVersions");

    const auto hall = parseStringResult(backend.createInteriorCell(
        nlohmann::json::array({"Later.esp", "Hall"})))["formKey"].get<std::string>();
    const auto hallRef = parseStringResult(backend.createPlacedObject(nlohmann::json::array({
        "Later.esp", hall, base, 4.0, 5.0, 6.0})))["formKey"].get<std::string>();
    REQUIRE(backend.editPlacedReference(nlohmann::json::array({
        hallRef, "Later.esp", nlohmann::json{{"enableParent", {{"parent", atticRef}, {"flags", 0}}}}
    })).has_value());
    const auto referenced = backend.deleteCell(nlohmann::json::array({"Patch.esp", attic}));
    REQUIRE_FALSE(referenced.has_value());
    CHECK(referenced.error().type == "CellReferenced");

    REQUIRE(backend.invoke(
        "backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto disk = fo4::read_plugin_file(patchPath);
    CHECK(fo4::find_record(disk, fo4::FormKey::parse(pantry)) != nullptr);
    CHECK(fo4::find_record(disk, fo4::FormKey::parse(attic)) != nullptr);
    CHECK(fo4::find_record(disk, fo4::FormKey::parse(atticRef)) != nullptr);
}

TEST_CASE("ListCells enumerates interior and exterior cells with filtering, grid matching, and loading") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "mods" / "ListMod" / "Patch.esp";
    writeBytes(path, worldspacePlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);

    const auto interiorKey = parseStringResult(backend.createInteriorCell(
        nlohmann::json::array({"Patch.esp", "TestInterior"})))["formKey"].get<std::string>();
    const auto exteriorKey = parseStringResult(backend.invokeBackend(
        "CreateRecord",
        nlohmann::json::array({
            "Patch.esp",
            "CELL",
            nlohmann::json{{"worldspace", "000800:Patch.esp"}, {"x", -4}, {"y", 7}, {"editorId", "TestExtCell"}}
        })))["formKey"].get<std::string>();

    fo4ide::app::PluginBackendTarget cellTarget(backend, "cell");
    const auto all = parseStringResult(cellTarget.invoke("ListCells", nlohmann::json::array({nlohmann::json::object()})));
    CHECK(all.at("total").get<std::size_t>() >= 2);
    CHECK(all.at("totalInteriors").get<std::size_t>() == 1);
    CHECK(all.at("totalExteriors").get<std::size_t>() >= 1);
    REQUIRE(all.at("worldspaces").is_array());
    REQUIRE_FALSE(all.at("worldspaces").empty());
    CHECK(all.at("worldspaces").at(0).at("editorId") == "TestWorld");
    REQUIRE(all.at("groups").is_array());
    REQUIRE_FALSE(all.at("groups").empty());

    const auto byGroup = parseStringResult(cellTarget.invoke("ListCells", nlohmann::json::array({
        nlohmann::json{{"worldspace", "TestWorld"}, {"parentGroup", "TestExtCell"}}})));
    REQUIRE(byGroup.at("items").size() == 1);
    CHECK(byGroup.at("items").at(0).at("formKey") == exteriorKey);
    CHECK(byGroup.at("items").at(0).at("parentGroup") == "TestExtCell");

    const auto onlyInteriors = parseStringResult(cellTarget.invoke("ListCells", nlohmann::json::array({
        nlohmann::json{{"kind", "interior"}}})));
    REQUIRE(onlyInteriors.at("items").size() == 1);
    CHECK(onlyInteriors.at("items").at(0).at("formKey") == interiorKey);
    CHECK(onlyInteriors.at("items").at(0).at("interior") == true);

    const auto byCoord = parseStringResult(cellTarget.invoke("ListCells", nlohmann::json::array({
        nlohmann::json{{"kind", "exterior"}, {"worldspace", "TestWorld"}, {"query", "-4,7"}}})));
    REQUIRE(byCoord.at("items").size() == 1);
    const auto& ext = byCoord.at("items").at(0);
    CHECK(ext.at("formKey") == exteriorKey);
    CHECK(ext.at("interior") == false);
    CHECK(ext.at("gridX") == -4);
    CHECK(ext.at("gridY") == 7);
    CHECK(ext.at("worldspaceEditorId") == "TestWorld");

    for (const auto& item : all.at("items")) {
        const auto loaded = parseStringResult(backend.getPlacedReferences(
            nlohmann::json::array({item.at("formKey").get<std::string>()})));
        CHECK_FALSE(loaded.contains("error"));
        CHECK(loaded.at("cellFormKey") == item.at("formKey"));
    }

    const auto badKind = cellTarget.invoke("ListCells", nlohmann::json::array({nlohmann::json{{"kind", "bogus"}}}));
    REQUIRE_FALSE(badKind.has_value());
    CHECK(badKind.error().type == "CellListQueryInvalid");
    const auto badOffset = cellTarget.invoke("ListCells", nlohmann::json::array({nlohmann::json{{"offset", -1}}}));
    REQUIRE_FALSE(badOffset.has_value());
    CHECK(badOffset.error().type == "CellListQueryInvalid");
    const auto badLimit = cellTarget.invoke("ListCells", nlohmann::json::array({nlohmann::json{{"limit", 0}}}));
    REQUIRE_FALSE(badLimit.has_value());
    CHECK(badLimit.error().type == "CellListQueryInvalid");
}

TEST_CASE("ListCells ranks an exact EditorID first, then prefixes, then word matches when sorting by relevance") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "mods" / "ListMod" / "Patch.esp";
    writeBytes(path, worldspacePlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);
    for (const char* editorId : {"OldSanctuaryHills", "SanctuaryHillsLab", "SanctuaryHills", "Diamond"}) {
        REQUIRE(backend.createInteriorCell(nlohmann::json::array({"Patch.esp", editorId})).has_value());
    }

    fo4ide::app::PluginBackendTarget cellTarget(backend, "cell");
    const auto editorIds = [&](const char* sortBy, const char* sortDir = "asc") {
        const auto listed = parseStringResult(cellTarget.invoke("ListCells", nlohmann::json::array({
            nlohmann::json{{"kind", "interior"}, {"query", "sanctuaryhills"}, {"sortBy", sortBy}, {"sortDir", sortDir}}})));
        std::vector<std::string> out;
        for (const auto& item : listed.at("items")) out.push_back(item.at("editorId").get<std::string>());
        return out;
    };

    CHECK(editorIds("relevance") == std::vector<std::string>{"SanctuaryHills", "SanctuaryHillsLab", "OldSanctuaryHills"});
    CHECK(editorIds("relevance", "desc") == std::vector<std::string>{"SanctuaryHills", "SanctuaryHillsLab", "OldSanctuaryHills"});
    CHECK(editorIds("editorId") == std::vector<std::string>{"OldSanctuaryHills", "SanctuaryHills", "SanctuaryHillsLab"});
}

TEST_CASE("ListCells pages, sorts, clamps the limit and refuses malformed paging arguments") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "mods" / "ListMod" / "Patch.esp";
    writeBytes(path, worldspacePlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);
    for (const char* editorId : {"BetaInt", "AlphaInt"}) {
        REQUIRE(backend.createInteriorCell(nlohmann::json::array({"Patch.esp", editorId})).has_value());
    }

    fo4ide::app::PluginBackendTarget cellTarget(backend, "cell");
    const auto list = [&](nlohmann::json options) {
        return parseStringResult(cellTarget.invoke("ListCells", nlohmann::json::array({std::move(options)})));
    };

    const auto asc = list(nlohmann::json{{"kind", "interior"}});
    REQUIRE(asc.at("items").size() == 2);
    CHECK(asc.at("items").at(0).at("editorId") == "AlphaInt");
    CHECK(asc.at("items").at(1).at("editorId") == "BetaInt");

    const auto desc = list(nlohmann::json{{"kind", "interior"}, {"sortDir", "desc"}});
    REQUIRE(desc.at("items").size() == 2);
    CHECK(desc.at("items").at(0).at("editorId") == "BetaInt");

    const auto page = list(nlohmann::json{{"kind", "interior"}, {"limit", 1}, {"offset", 1}});
    CHECK(page.at("filtered") == 2);
    CHECK(page.at("returned") == 1);
    CHECK(page.at("offset") == 1);
    CHECK(page.at("items").at(0).at("editorId") == "BetaInt");

    const auto pastEnd = list(nlohmann::json{{"kind", "interior"}, {"offset", 99}});
    CHECK(pastEnd.at("returned") == 0);
    CHECK(pastEnd.at("offset") == 2);

    CHECK(list(nlohmann::json{{"limit", 5000}}).at("limit") == 1000);
    CHECK(list(nlohmann::json{{"plugin", "Other.esp"}}).at("filtered") == 0);
    CHECK(list(nlohmann::json{{"query", "no-such-cell"}}).at("filtered") == 0);

    for (const auto& bad : {nlohmann::json{{"offset", "1"}}, nlohmann::json{{"limit", 1.5}}, nlohmann::json{{"limit", -3}}}) {
        const auto refused = cellTarget.invoke("ListCells", nlohmann::json::array({bad}));
        REQUIRE_FALSE(refused.has_value());
        CHECK(refused.error().type == "CellListQueryInvalid");
    }
}

// Regression: every page, filter and group expand rescanned the whole load order, so the cell browser stalled; an edit must still show up.
TEST_CASE("ListCells reuses its cell catalog across pages and filters and rebuilds it after a cell is created") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "mods" / "ListMod" / "Patch.esp";
    writeBytes(path, worldspacePlugin());

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);
    for (const char* editorId : {"BetaInt", "AlphaInt"}) {
        REQUIRE(backend.createInteriorCell(nlohmann::json::array({"Patch.esp", editorId})).has_value());
    }

    fo4ide::app::PluginBackendTarget cellTarget(backend, "cell");
    const auto list = [&](nlohmann::json options) {
        return parseStringResult(cellTarget.invoke("ListCells", nlohmann::json::array({std::move(options)})));
    };

    CHECK(list(nlohmann::json::object()).at("totalInteriors") == 2);
    const auto built = backend.testCellCatalogBuilds();
    CHECK(list(nlohmann::json{{"kind", "interior"}, {"limit", 1}, {"offset", 1}}).at("returned") == 1);
    CHECK(list(nlohmann::json{{"query", "alpha"}}).at("filtered") == 1);
    CHECK(list(nlohmann::json{{"parentGroup", "Beta"}, {"sortBy", "name"}}).at("filtered") == 1);
    CHECK(backend.testCellCatalogBuilds() == built);

    REQUIRE(backend.createInteriorCell(nlohmann::json::array({"Patch.esp", "GammaInt"})).has_value());
    const auto after = list(nlohmann::json{{"kind", "interior"}});
    CHECK(after.at("totalInteriors") == 3);
    REQUIRE(after.at("items").size() == 3);
    CHECK(after.at("items").at(2).at("editorId") == "GammaInt");
    CHECK(backend.testCellCatalogBuilds() == built + 1);
}
