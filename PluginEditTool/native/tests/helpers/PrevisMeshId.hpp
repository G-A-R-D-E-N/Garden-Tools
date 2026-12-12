#pragma once

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include <fo4/environment/world.hpp>
#include <fo4/nif/nif.hpp>
#include <fo4/nif/nif_import.hpp>
#include <fo4/previs/shared_geom_extra.hpp>
#include <fo4/previs/precombine_plan.hpp>

#include "env_node_fixture.hpp"
#include "plugin_bytes.hpp"

namespace fo4ide_test {

// Requires: a cell at grid (0, 0) with no LAND, so the cell-local centre is the world position.
inline std::uint32_t exteriorMeshId(std::span<const std::byte> statBytes, double x, double y, double z) {
    fo4::previs::PrecombinePlanInstance instance;
    instance.transform.x = static_cast<float>(x);
    instance.transform.y = static_cast<float>(y);
    instance.transform.z = static_cast<float>(z);
    const auto spheres = fo4::previs::model_bound_spheres(statBytes);
    REQUIRE(!spheres.empty());
    const auto id = fo4::previs::precombine_mesh_id(instance, spheres, fo4::env::CellGrid{0, 0, std::nullopt}, 0.0);
    REQUIRE(id.has_value());
    return *id;
}

inline std::string meshIdText(std::uint32_t id) {
    char buffer[9]{};
    std::snprintf(buffer, sizeof(buffer), "%08X", id);
    return buffer;
}

inline void writeBytes(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    REQUIRE(stream.good());
    stream.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
}

inline std::vector<std::byte> readBytes(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    REQUIRE(stream.good());
    stream.seekg(0, std::ios::end);
    const auto size = stream.tellg();
    REQUIRE(size > 0);
    stream.seekg(0, std::ios::beg);
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    stream.read(reinterpret_cast<char*>(bytes.data()), size);
    REQUIRE(stream.good());
    return bytes;
}

inline std::vector<std::byte> makeEmptyPatch() {
    fo4::test::ByteWriter out;
    const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(0);
    hedr.u32(0x801);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);
    const auto group = fo4::test::begin_group(out, "CELL", 0);
    fo4::test::end_group(out, group);
    return out.bytes;
}

inline nlohmann::json pluginEntry(std::string name, const std::filesystem::path& path) {
    return {{"name", std::move(name)},
            {"path", path.string()},
            {"source", "test"},
            {"resolved", true}};
}

inline void writeRockMesh(const std::filesystem::path& dataDir) {
    constexpr std::string_view k_obj = "o tri\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
    const fo4::nif::ImportOptions options{.material = "PIPEMETAL:Materials\\metal\\PipeMetal.bgsm",
                                          .tex_diffuse = {},
                                          .tex_normal = {},
                                          .box_collision = false,
                                          .hull_collision = false,
                                          .mesh_collision = false,
                                          .body_mass = 0.0f,
                                          .from_blender = false,
                                          .skeleton = {}};
    writeBytes(dataDir / std::filesystem::path("Meshes/Rock.nif"), fo4::nif::import_obj(k_obj, options));
}

inline void writeObjMesh(const std::filesystem::path& dataDir, const std::filesystem::path& relative, std::string_view obj) {
    const fo4::nif::ImportOptions options{.material = "PIPEMETAL:Materials\\metal\\PipeMetal.bgsm",
                                          .tex_diffuse = {},
                                          .tex_normal = {},
                                          .box_collision = false,
                                          .hull_collision = false,
                                          .mesh_collision = false,
                                          .body_mass = 0.0f,
                                          .from_blender = false,
                                          .skeleton = {}};
    writeBytes(dataDir / relative, fo4::nif::import_obj(obj, options));
}

inline std::vector<fo4::previs::SharedGeomObject> sharedObjects(const std::filesystem::path& ocPath) {
    const auto bytes = readBytes(ocPath);
    const auto nif = fo4::nif::read_nif(bytes);
    for (const auto& block : nif.blocks()) {
        if (block.type != "BSPackedCombinedSharedGeomDataExtra") continue;
        const auto header = fo4::previs::read_shared_geom_header(
            std::span<const std::byte>(bytes).subspan(block.offset, block.size));
        REQUIRE(header.has_value());
        return header->objects;
    }
    FAIL("the emitted _OC carries no shared geometry extra");
    return {};
}

inline std::vector<std::byte> makeSingleStatCellSource() {
    namespace en = fo4::test::envnode;
    const auto cell_children = static_cast<std::int32_t>(fo4::GroupType::cell_children);
    const auto cell_temporary = static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children);
    return en::make_plugin(
        {},
        {en::top("STAT", {en::rec("STAT", 0x810u,
                                  {{.signature = "MODL", .data = en::zstring("Meshes/Rock.nif")}})}),
         en::top("CELL", {en::rec("CELL", 0x801u, {{.signature = "DATA", .data = {std::byte{1}}}}),
                          en::grp(0x801u, cell_children,
                                  {en::grp(0x801u, cell_temporary,
                                           {en::rec("REFR", 0x820u,
                                                    {{.signature = "NAME", .data = en::bytes_of({0x810u})},
                                                     {.signature = "DATA",
                                                      .data = en::floats({0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                                                          0.0f})}})})})})});
}

}  // namespace fo4ide_test
