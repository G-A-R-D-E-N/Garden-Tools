#include "fo4/c_api_collision_plain.h"
#include "fo4/c_api_nif.h"
#include "fo4/nif/havok/hcl_cloth.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "nif_fixture.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using fo4::nif::HknpPackfile;
using fo4::nif::HknpPackObject;

struct ClothDeleter {
  void operator()(radicle_cloth* c) const { radicle_cloth_destroy(c); }
};
using ClothHandle = std::unique_ptr<radicle_cloth, ClothDeleter>;

struct ProfileDeleter {
  void operator()(radicle_cloth_profile* p) const { radicle_cloth_profile_destroy(p); }
};
using ProfileHandle = std::unique_ptr<radicle_cloth_profile, ProfileDeleter>;

struct NifDeleter {
  void operator()(radicle_nif* n) const { radicle_nif_destroy(n); }
};
using NifHandle = std::unique_ptr<radicle_nif, NifDeleter>;

std::string take_text(uint8_t* bytes, size_t size) {
  if (!bytes) return {};
  std::string out(reinterpret_cast<const char*>(bytes), size);
  radicle_free_bytes(bytes);
  return out;
}

HknpPackObject make_object(std::string class_name, std::size_t size) {
  HknpPackObject object;
  object.class_name = std::move(class_name);
  object.bytes.assign(size, std::byte{0});
  return object;
}

void put_u16(HknpPackObject& object, std::size_t at, std::uint16_t value) {
  object.bytes[at] = static_cast<std::byte>(value & 0xFFu);
  object.bytes[at + 1] = static_cast<std::byte>((value >> 8) & 0xFFu);
}

void put_u32(HknpPackObject& object, std::size_t at, std::uint32_t value) {
  for (std::size_t i = 0; i < 4; ++i) object.bytes[at + i] = static_cast<std::byte>((value >> (8 * i)) & 0xFFu);
}

void put_f32(HknpPackObject& object, std::size_t at, float value) {
  std::uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof bits);
  put_u32(object, at, bits);
}

void put_text(HknpPackObject& object, std::size_t at, const std::string& text) {
  for (std::size_t i = 0; i < text.size(); ++i) object.bytes[at + i] = static_cast<std::byte>(text[i]);
}

void put_local(HknpPackObject& object, std::size_t source, std::size_t target) {
  object.local.push_back({static_cast<std::uint32_t>(source), static_cast<std::uint32_t>(target)});
}

void put_global(HknpPackObject& object, std::size_t source, std::size_t target_object) {
  object.global.push_back({static_cast<std::uint32_t>(source), static_cast<std::uint32_t>(target_object)});
}

std::vector<std::byte> build_cloth_packfile() {
  HknpPackObject collidable = make_object("hclCollidable", 176);
  put_local(collidable, 16, 0x90);
  put_text(collidable, 0x90, "Coat_Skirt");
  put_f32(collidable, 32, 1.0f);
  put_f32(collidable, 80, 2.5f);
  put_f32(collidable, 132, 0.2f);
  put_global(collidable, 136, 1);

  HknpPackObject capsule = make_object("hclCapsuleShape", 96);
  put_f32(capsule, 32, 0.5f);
  put_f32(capsule, 48, 1.5f);
  put_f32(capsule, 64 + 8, 1.0f);
  put_f32(capsule, 80, 0.35f);
  put_f32(capsule, 84, 0.8f);

  HknpPackObject tapered = make_object("hclTaperedCapsuleShape", 176);
  put_f32(tapered, 144, 0.1f);
  put_f32(tapered, 148, 0.3f);
  put_f32(tapered, 152, 1.2f);
  put_f32(tapered, 156, 0.9f);

  HknpPackObject skeleton = make_object("hkaSkeleton", 0x100);
  put_local(skeleton, 0x28, 0x80);
  put_u32(skeleton, 0x30, 2);
  put_local(skeleton, 0x80, 0xC0);
  put_local(skeleton, 0x90, 0xD0);
  put_text(skeleton, 0xC0, "Pelvis");
  put_text(skeleton, 0xD0, "Spine1");

  HknpPackObject sim = make_object("hclSimClothData", 0x200);
  put_f32(sim, 16 + 8, -9.81f);
  put_f32(sim, 32, 0.05f);
  put_f32(sim, 36, 0.01f);
  put_u32(sim, 40, 4u);
  sim.bytes[44] = std::byte{1};
  sim.bytes[45] = std::byte{1};
  sim.bytes[46] = std::byte{0};
  put_local(sim, 48, 0x190);
  put_text(sim, 0x190, "SimCoat");
  put_u32(sim, 64, 12u);
  put_local(sim, 72, 0x1B0);
  put_u32(sim, 80, 2u);
  put_u16(sim, 0x1B0, 0u);
  put_u16(sim, 0x1B2, 3u);
  put_local(sim, 88, 0x1C0);
  put_u32(sim, 96, 3u);
  put_u16(sim, 0x1C0, 0u);
  put_u16(sim, 0x1C2, 1u);
  put_u16(sim, 0x1C4, 2u);
  put_f32(sim, 120, 1.5f);
  put_u32(sim, 300, 64u);
  put_f32(sim, 304, 0.04f);
  sim.bytes[332] = std::byte{1};

  HknpPackObject buf = make_object("hclBufferDefinition", 96);
  put_local(buf, 16, 0x48);
  put_text(buf, 0x48, "CoatSimBuffer");
  put_u32(buf, 24, 1u);
  put_u32(buf, 28, 2u);
  put_u32(buf, 32, 12u);
  put_u32(buf, 36, 1u);

  HknpPackfile pack;
  pack.header_tail.assign(16, std::byte{0});
  pack.classes = {
      {1u, "hclCollidable"},
      {2u, "hclCapsuleShape"},
      {3u, "hclTaperedCapsuleShape"},
      {4u, "hkaSkeleton"},
      {5u, "hclSimClothData"},
      {6u, "hclBufferDefinition"},
  };
  pack.objects = {collidable, capsule, tapered, skeleton, sim, buf};
  return fo4::nif::write_hknp_packfile(pack);
}

}  // namespace

TEST(CApiCloth, ReadsPackfileAndExposesCollidablesCapsulesSimMeshAndBuffers) {
  const auto bytes = build_cloth_packfile();
  radicle_cloth* raw = nullptr;
  ASSERT_EQ(radicle_cloth_read_packfile(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &raw),
            RADICLE_STATUS_OK);
  ClothHandle cloth(raw);

  radicle_cloth_summary summary{};
  ASSERT_EQ(radicle_cloth_read_summary(cloth.get(), &summary), RADICLE_STATUS_OK);
  EXPECT_EQ(summary.collidable_count, 1U);
  EXPECT_EQ(summary.capsule_count, 1U);
  EXPECT_EQ(summary.tapered_capsule_count, 1U);
  EXPECT_EQ(summary.bone_count, 2U);
  EXPECT_EQ(summary.sim_mesh_count, 1U);
  EXPECT_EQ(summary.buffer_count, 1U);

  radicle_cloth_collidable_info col{};
  ASSERT_EQ(radicle_cloth_collidable_read(cloth.get(), 0, &col), RADICLE_STATUS_OK);
  EXPECT_EQ(col.shape_object, 1);
  EXPECT_FLOAT_EQ(col.transform[12], 2.5f);
  EXPECT_FLOAT_EQ(col.pinch_detection_radius, 0.2f);
  uint8_t* str_bytes = nullptr;
  size_t str_size = 0;
  ASSERT_EQ(radicle_cloth_collidable_name(cloth.get(), 0, &str_bytes, &str_size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(str_bytes, str_size), "Coat_Skirt");

  radicle_cloth_capsule_info cap{};
  ASSERT_EQ(radicle_cloth_capsule_read(cloth.get(), 0, &cap), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(cap.radius, 0.35f);
  EXPECT_FLOAT_EQ(cap.end[0], 1.5f);

  radicle_cloth_tapered_capsule_info tap{};
  ASSERT_EQ(radicle_cloth_tapered_capsule_read(cloth.get(), 0, &tap), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(tap.small_radius, 0.1f);
  EXPECT_FLOAT_EQ(tap.big_radius, 0.3f);

  ASSERT_EQ(radicle_cloth_bone_name(cloth.get(), 1, &str_bytes, &str_size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(str_bytes, str_size), "Spine1");

  radicle_cloth_sim_mesh_info sim{};
  ASSERT_EQ(radicle_cloth_sim_mesh_read(cloth.get(), 0, &sim), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(sim.gravity[2], -9.81f);
  EXPECT_EQ(sim.sub_steps, 4U);
  EXPECT_EQ(sim.particle_count, 12U);
  EXPECT_EQ(sim.fixed_particle_count, 2U);
  EXPECT_EQ(sim.triangle_index_count, 3U);
  EXPECT_EQ(sim.do_normals, 1);
  ASSERT_EQ(radicle_cloth_sim_mesh_name(cloth.get(), 0, &str_bytes, &str_size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(str_bytes, str_size), "SimCoat");

  uint16_t* fixed = nullptr;
  size_t fixed_count = 0;
  ASSERT_EQ(radicle_cloth_sim_mesh_fixed_particles(cloth.get(), 0, &fixed, &fixed_count), RADICLE_STATUS_OK);
  ASSERT_EQ(fixed_count, 2U);
  EXPECT_EQ(fixed[0], 0U);
  EXPECT_EQ(fixed[1], 3U);
  radicle_free_triangles(fixed);

  uint16_t* tris = nullptr;
  size_t tri_count = 0;
  ASSERT_EQ(radicle_cloth_sim_mesh_triangle_indices(cloth.get(), 0, &tris, &tri_count), RADICLE_STATUS_OK);
  ASSERT_EQ(tri_count, 3U);
  EXPECT_EQ(tris[2], 2U);
  radicle_free_triangles(tris);

  radicle_cloth_buffer_info buf{};
  ASSERT_EQ(radicle_cloth_buffer_read(cloth.get(), 0, &buf), RADICLE_STATUS_OK);
  EXPECT_EQ(buf.num_vertices, 12U);
  EXPECT_EQ(buf.num_triangles, 1U);
  ASSERT_EQ(radicle_cloth_buffer_name(cloth.get(), 0, &str_bytes, &str_size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(str_bytes, str_size), "CoatSimBuffer");
}

TEST(CApiCloth, ReadsBSClothExtraDataFromNifAndParsesClothProfile) {
  const auto pack_bytes = build_cloth_packfile();
  nif_fixture::Writer w;
  w.i32(-1);
  w.u32(static_cast<std::uint32_t>(pack_bytes.size()));
  w.append(pack_bytes);
  const auto nif_bytes = nif_fixture::build_nif({}, {nif_fixture::Block{"BSClothExtraData", w.bytes()}}, {});

  radicle_nif* raw_nif = nullptr;
  ASSERT_EQ(radicle_nif_read(reinterpret_cast<const uint8_t*>(nif_bytes.data()), nif_bytes.size(), &raw_nif),
            RADICLE_STATUS_OK);
  NifHandle nif(raw_nif);

  size_t cloth_count = 0;
  ASSERT_EQ(radicle_nif_cloth_block_count(nif.get(), &cloth_count), RADICLE_STATUS_OK);
  ASSERT_EQ(cloth_count, 1U);
  uint32_t block_idx = 99;
  ASSERT_EQ(radicle_nif_cloth_block_at(nif.get(), 0, &block_idx), RADICLE_STATUS_OK);
  EXPECT_EQ(block_idx, 0U);

  radicle_cloth* raw_cloth = nullptr;
  ASSERT_EQ(radicle_cloth_read_from_nif(nif.get(), block_idx, &raw_cloth), RADICLE_STATUS_OK);
  ClothHandle cloth(raw_cloth);
  radicle_cloth_summary summary{};
  ASSERT_EQ(radicle_cloth_read_summary(cloth.get(), &summary), RADICLE_STATUS_OK);
  EXPECT_EQ(summary.sim_mesh_count, 1U);

  uint8_t* path_bytes = nullptr;
  size_t path_size = 0;
  ASSERT_EQ(radicle_cloth_profile_path("Meshes/Armor/Coat.nif", &path_bytes, &path_size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(path_bytes, path_size), "Meshes/Armor/Coat.sclp");

  const char* profile_json = R"([{"Name":"Pelvis","Scale":{"x":1.0,"y":1.1,"z":0.9}}])";
  radicle_cloth_profile* raw_profile = nullptr;
  ASSERT_EQ(radicle_cloth_profile_parse(profile_json, &raw_profile), RADICLE_STATUS_OK);
  ProfileHandle profile(raw_profile);

  size_t bone_count = 0;
  ASSERT_EQ(radicle_cloth_profile_bone_count(profile.get(), &bone_count), RADICLE_STATUS_OK);
  ASSERT_EQ(bone_count, 1U);
  radicle_cloth_profile_bone_info bone{};
  ASSERT_EQ(radicle_cloth_profile_bone_read(profile.get(), 0, &bone), RADICLE_STATUS_OK);
  EXPECT_DOUBLE_EQ(bone.scale_y, 1.1);
  ASSERT_EQ(radicle_cloth_profile_bone_name(profile.get(), 0, &path_bytes, &path_size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(path_bytes, path_size), "Pelvis");

  ASSERT_EQ(radicle_cloth_profile_serialize(profile.get(), &path_bytes, &path_size), RADICLE_STATUS_OK);
  EXPECT_NE(take_text(path_bytes, path_size).find("Pelvis"), std::string::npos);
}
