#pragma once

#include "support_test_common.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/archive/ba2.hpp"
#include "fo4/archive/ba2_hash.hpp"
#include "fo4/material/material_file.hpp"
#include "fo4/nif/nif.hpp"
#include "material_file_builder.hpp"
#include "nif_build.hpp"
#include "temp_data_dir.hpp"

// --- real_meshes_archive.hpp ---
namespace fo4::test {

inline const fo4::archive::Ba2GeneralArchive* shared_meshes_archive(const std::filesystem::path& data_dir) {
  static const std::optional<fo4::archive::Ba2GeneralArchive> archive = [&]() -> std::optional<fo4::archive::Ba2GeneralArchive> {
    const auto path = data_dir / "Fallout4 - Meshes.ba2";
    if (!std::filesystem::exists(path)) return std::nullopt;
    return fo4::archive::read_ba2_general_file(path);
  }();
  return archive ? &*archive : nullptr;
}

}  // namespace fo4::test

// --- ba2_fixture.hpp ---
namespace ba2_fixture {

using fo4::archive::Ba2GeneralArchive;
using fo4::archive::Ba2GeneralEntry;

inline std::vector<std::byte> bytes_of(std::string_view text) {
  std::vector<std::byte> out;
  for (const char ch : text) out.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  return out;
}

inline std::string text_of(const std::vector<std::byte>& bytes) {
  return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

inline Ba2GeneralEntry general(std::string path, std::string_view payload, bool compressed = false) {
  Ba2GeneralEntry entry;
  const auto hashes = fo4::archive::compute_ba2_hashes(path);
  entry.name_hash = hashes.name;
  entry.extension_hash = hashes.extension;
  entry.directory_hash = hashes.directory;
  entry.path = std::move(path);
  entry.chunks.push_back(compressed ? fo4::archive::make_compressed_ba2_chunk(bytes_of(payload))
                                    : fo4::archive::make_stored_ba2_chunk(bytes_of(payload)));
  return entry;
}

class Ba2ReaderTest : public ::testing::Test {
protected:
  void SetUp() override {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    root_ = std::filesystem::temp_directory_path() / ("radicle_ba2_reader_" + std::to_string(id));
    std::filesystem::create_directories(root_ / "Data");
  }

  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }

  std::filesystem::path data() const { return root_ / "Data"; }

  std::filesystem::path write_general(std::string_view name, std::vector<Ba2GeneralEntry> entries,
                                      bool named = true) {
    Ba2GeneralArchive archive;
    archive.has_string_table = named;
    archive.entries = std::move(entries);
    const auto path = data() / std::string(name);
    fo4::archive::write_ba2_general_file(archive, path);
    return path;
  }

  std::filesystem::path write_file(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return path;
  }

  std::filesystem::path root_;
};

}  // namespace ba2_fixture

// --- resolved_material_fixture.hpp ---
namespace resolved_fixture {

struct Scene {
  std::string material;
  std::vector<std::string> slots;
  std::string root;
  bool alpha{false};
  std::uint16_t alpha_flags{0xED};
  std::uint8_t threshold{77};
};

struct Loaded {
  fo4::nif::NifFile file;
  fo4::nif::Shape shape;
};

inline Loaded load(const std::vector<std::byte>& bytes) {
  auto file = fo4::nif::read_nif(bytes);
  auto shapes = fo4::nif::read_shapes(file);
  auto shape = shapes.at(0);
  return Loaded{std::move(file), std::move(shape)};
}

inline std::vector<std::byte> lighting_bytes(const Scene& scene) {
  using namespace nif_build;
  LightingFields fields;
  fields.shader_type = 0;
  fields.name = scene.material.empty() ? -1 : 1;
  fields.texture_set = 3;
  fields.root_material = scene.root.empty() ? -1 : 3;
  std::vector<Block> blocks{named_node_block("NiNode", 2, fo4::nif::Transform{}, {1}),
                            shape_with_refs("BSTriShape", 0, fo4::nif::Transform{}, k_full, 16, -1, 2,
                                            scene.alpha ? 4 : -1, triangle_vertices(), {0, 1, 2}),
                            full_lighting_shader_block(fields), texture_set_record(scene.slots),
                            alpha_block(scene.alpha_flags, scene.threshold)};
  std::vector<std::string> strings{"Tri", scene.material, "Root"};
  if (!scene.root.empty()) strings.push_back(scene.root);
  return build_nif(strings, blocks, {0});
}

inline Loaded lighting(const Scene& scene) { return load(lighting_bytes(scene)); }

inline Loaded effect(const std::string& material, const std::vector<std::string>& textures) {
  using namespace nif_build;
  std::vector<Block> blocks{named_node_block("NiNode", 2, fo4::nif::Transform{}, {1}),
                            shape_with_refs("BSTriShape", 0, fo4::nif::Transform{}, k_full, 16, -1, 2, -1,
                                            triangle_vertices(), {0, 1, 2}),
                            effect_shader_block(1, textures)};
  return load(build_nif({"Tri", material, "Root"}, blocks, {0}));
}

inline fo4::material::MaterialFile bgsm(bool emit = false) {
  fo4::test::MaterialShape shape;
  shape.emit = emit;
  return fo4::material::read_material_file(fo4::test::material_bgsm(shape));
}

inline fo4::material::MaterialFile bgem() {
  return fo4::material::read_material_file(fo4::test::material_bgem(fo4::test::MaterialShape{}));
}

inline void put(fo4::test::TempDataDir& dir, const std::string& path, const fo4::material::MaterialFile& file) {
  dir.write(path, fo4::material::write_material_file(file), 0);
}

inline void touch(fo4::test::TempDataDir& dir, const std::string& path) { dir.write(path, {std::byte{1}}, 0); }

inline fo4::archive::AssetResolver open_dir(const fo4::test::TempDataDir& dir) {
  const auto roots = std::vector<std::filesystem::path>{dir.path()};
  return fo4::archive::AssetResolver::open_roots(roots, {});
}

}  // namespace resolved_fixture

// --- mesh_plain_fixture.hpp ---
namespace mesh_plain_fixture {

using fo4::nif::Transform;
using namespace nif_build;

inline constexpr float k_units = 10.0f;

inline Transform rotated_z_xf() {
  return Transform{{10.0f, 20.0f, 30.0f}, {0.0f, -1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 2.0f};
}

inline std::vector<std::byte> rigid_nif(const Transform& xf, std::uint32_t flags = k_full, std::size_t stride = 16,
                                        const std::vector<std::byte>& vertices = triangle_vertices()) {
  return build_nif({"node"},
                   {node_block("NiNode", Transform{}, {1}),
                    shape_block("BSTriShape", -1, xf, flags, stride, vertices, {0, 1, 2})},
                   {0});
}

inline std::vector<std::byte> frame_vertices() {
  Writer w;
  const float positions[9] = {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f};
  for (std::size_t v = 0; v < 3; ++v) {
    for (std::size_t i = 0; i < 3; ++i) w.f32(positions[v * 3 + i]);
    w.u32(0);
    w.u8(128);
    w.u8(128);
    w.u8(255);
    w.u8(255);
    w.u8(255);
    w.u8(128);
    w.u8(128);
    w.u8(128);
  }
  return w.bytes();
}

inline constexpr std::uint32_t k_frame_flags = k_full | k_has_normal | k_has_tangent;
inline constexpr std::size_t k_frame_stride = 24;

inline std::vector<std::byte> bone_data(std::size_t count, float tz) {
  Writer w;
  w.u32(static_cast<std::uint32_t>(count));
  for (std::size_t i = 0; i < count; ++i) {
    for (int j = 0; j < 4; ++j) w.f32(0.0f);
    for (int j = 0; j < 9; ++j) w.f32(j % 4 == 0 ? 1.0f : 0.0f);
    w.f32(0.0f);
    w.f32(0.0f);
    w.f32(tz);
    w.f32(1.0f);
  }
  return w.bytes();
}

inline std::vector<std::byte> skinned_nif() {
  const Transform bone_xf{{0.0f, 0.0f, 5.0f}, {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 1.0f};
  return build_nif({"Bone"},
                   {node_block("BSFadeNode", Transform{}, {1, 2}, root_trailer()),
                    named_node_block("NiNode", 0, bone_xf, {}),
                    shape_with_refs("BSTriShape", -1, Transform{}, k_has_skin, 20, 3, -1, -1, skinned_vertices(3),
                                    {0, 1, 2}),
                    skin_instance_block(4, {1, 1, 1, 1, 1}), Block{"BSSkin::BoneData", bone_data(5, -3.0f)}},
                   {0});
}

inline std::vector<std::byte> material_nif() {
  const std::uint32_t flags = k_full;
  const auto verts = triangle_vertices();
  LightingFields fields;
  fields.name = 2;
  fields.texture_set = 7;
  fields.flags1 = 0x04000009U;
  fields.flags2 = 0x50U;
  fields.root_material = 4;
  const std::vector<std::string> slots{"d.dds", "n.dds", "g.dds", "grey.dds", "cube.dds", "env.dds", "x.dds", "spec.dds"};
  const auto shape = [&](std::int32_t shader, std::int32_t alpha) {
    return shape_with_refs("BSTriShape", 1, Transform{}, flags, 16, -1, shader, alpha, verts, {0, 1, 2});
  };
  return build_nif({"Root", "Shape", "materials/test.bgsm", "materials/fx.bgem", "materials/wet.bgsm"},
                   {node_block("NiNode", Transform{}, {1, 2, 3, 4, 10}), shape(5, 6), shape(5, 6), shape(8, -1),
                    shape(5, 9), full_lighting_shader_block(fields), alpha_block(0x1, 0), texture_set_record(slots),
                    effect_shader_block(3, {"src.dds", "grey.dds", "cube.dds", "norm.dds", "envm.dds"}),
                    alpha_block(0x200, 128), shape(-1, -1)},
                   {0});
}

}  // namespace mesh_plain_fixture
