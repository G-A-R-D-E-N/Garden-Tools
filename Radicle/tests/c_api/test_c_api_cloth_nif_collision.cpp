#include "../../src/hkx/cloth/cloth_mesh.hpp"
#include "c_api_test_common.hpp"
#include "fo4/c_api_collision_plain.h"
#include "fo4/c_api_nif.h"
#include "fo4/hkx/cloth/edit.hpp"
#include "fo4/hkx/layout.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "nif_fixture.hpp"

#include <algorithm>
#include <nlohmann/json.hpp>

namespace part_test_c_api_cloth {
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

std::size_t member_at(std::string_view class_name, std::string_view member) {
  for (const auto& row : fo4::hkx::all_members(*fo4::hkx::find_layout(class_name))) {
    if (row.name == member) return row.offset;
  }
  ADD_FAILURE() << class_name << " has no member " << member;
  return 0;
}

HknpPackObject laid_out(std::string class_name) {
  const std::size_t size = (fo4::hkx::find_layout(class_name)->size + 15u) & ~std::size_t{15};
  return make_object(std::move(class_name), size);
}

void set_u32(HknpPackObject& object, std::string_view member, std::uint32_t value) {
  put_u32(object, member_at(object.class_name, member), value);
}

void set_floats(HknpPackObject& object, std::size_t at, std::initializer_list<float> values) {
  for (const float value : values) {
    put_f32(object, at, value);
    at += 4;
  }
}

std::size_t add_array(HknpPackObject& object, std::string_view member, std::size_t count, std::size_t element) {
  const std::size_t header = member_at(object.class_name, member);
  const std::size_t where = object.bytes.size();
  object.bytes.resize(where + ((count * element + 15) & ~std::size_t{15}), std::byte{0});
  put_local(object, header, where);
  put_u32(object, header + 8, static_cast<std::uint32_t>(count));
  put_u32(object, header + 12, static_cast<std::uint32_t>(count) | 0x80000000u);
  return where;
}

void add_pointers(HknpPackObject& object, std::string_view member, std::initializer_list<std::size_t> targets) {
  std::size_t at = add_array(object, member, targets.size(), 8);
  for (const std::size_t target : targets) {
    put_global(object, at, target);
    at += 8;
  }
}

void add_u16s(HknpPackObject& object, std::string_view member, std::initializer_list<std::uint16_t> values) {
  std::size_t at = add_array(object, member, values.size(), 2);
  for (const std::uint16_t value : values) {
    put_u16(object, at, value);
    at += 2;
  }
}

void add_link_row(HknpPackObject& object, std::size_t at, std::uint16_t a, std::uint16_t b, float rest, float stored) {
  put_u16(object, at, a);
  put_u16(object, at + 2, b);
  set_floats(object, at + 4, {rest, stored});
}

std::vector<std::byte> packed_floats(std::initializer_list<float> values) {
  fo4::cloth::detail::Rows rows{4, {}};
  for (const float value : values) rows.f32(rows.add(), value);
  return rows.bytes;
}

std::vector<std::byte> packed_words(std::initializer_list<std::uint32_t> values) {
  fo4::cloth::detail::Rows rows{4, {}};
  for (const auto value : values) rows.u32(rows.add(), value);
  return rows.bytes;
}

void set_path(HknpPackObject& object, std::string_view path, std::size_t element,
              const std::vector<std::byte>& bytes) {
  fo4::cloth::detail::set_flat_array(object, fo4::cloth::detail::field(object.class_name, path), element, bytes);
}

std::size_t add_object(HknpPackfile& pack, HknpPackObject object) {
  const bool known = std::any_of(pack.classes.begin(), pack.classes.end(),
                                 [&](const auto& entry) { return entry.name == object.class_name; });
  if (!known) {
    pack.classes.push_back({static_cast<std::uint32_t>(pack.classes.size() + 1), object.class_name});
  }
  pack.objects.push_back(std::move(object));
  return pack.objects.size() - 1;
}

// Constraint: three particles hang in a chain from a pinned first one; stored standard stiffness is painted 1.0 over the summed inverse masses.
// Folded adds a fourth particle and a second triangle across the edge of particles 1 and 2, with a skin, collidable lists and an empty bend set.
std::vector<std::byte> build_pipeline_packfile(bool folded = false) {
  HknpPackObject data = laid_out("hclClothData");
  add_pointers(data, "simClothDatas", {1});
  if (folded) {
    add_pointers(data, "bufferDefinitions", {3, 13});
    add_pointers(data, "operators", {4, 5, 6, 7, 14});
  } else {
    add_pointers(data, "bufferDefinitions", {3});
    add_pointers(data, "operators", {4, 5, 6, 7});
  }

  HknpPackObject sim = laid_out("hclSimClothData");
  const std::size_t info = member_at("hclSimClothData", "simulationInfo");
  set_floats(sim, info, {0.0f, 0.0f, -10.0f, 0.0f, 0.05f, 0.01f});
  const std::size_t count = folded ? 4 : 3;
  const std::size_t particles = add_array(sim, "particleDatas", count, 16);
  set_floats(sim, particles, {0.0f, 0.0f, 0.1f, 0.5f, 0.5f, 2.0f, 0.1f, 0.5f, 0.5f, 2.0f, 0.1f, 0.5f});
  add_u16s(sim, "fixedParticles", {0});
  if (folded) {
    set_floats(sim, particles + 48, {0.5f, 2.0f, 0.1f, 0.5f});
    add_u16s(sim, "triangleIndices", {0, 1, 2, 1, 3, 2});
  } else {
    add_u16s(sim, "triangleIndices", {0, 1, 2});
  }
  put_f32(sim, member_at("hclSimClothData", "totalMass"), folded ? 1.5f : 1.0f);
  add_pointers(sim, "perInstanceCollidables", {11});
  if (folded) {
    add_pointers(sim, "staticConstraintSets", {8, 9, 10, 15});
    set_path(sim, "collidableTransformMap.transformIndices", 4, packed_words({0}));
    set_path(sim, "collidableTransformMap.offsets", 64,
             packed_floats({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}));
    set_path(sim, "collidablePinchingDatas", 8, packed_words({0, 0}));
    set_path(sim, "staticCollisionMasks", 4, packed_words({0, 1, 1, 1}));
  } else {
    add_pointers(sim, "staticConstraintSets", {8, 9, 10});
  }
  add_pointers(sim, "simClothPoses", {2});

  HknpPackObject pose = laid_out("hclSimClothPose");
  const std::size_t positions = add_array(pose, "positions", count, 16);
  set_floats(pose, positions, {0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 0.0f, 9.0f, 0.0f, 0.0f, 0.0f, 8.0f, 0.0f});
  if (folded) set_floats(pose, positions, {0.0f, 0.0f, 10.0f, 0.0f, 1.0f, 0.0f, 9.0f, 0.0f,
                                           0.0f, 0.0f, 8.0f, 0.0f, 2.0f, 0.0f, 8.0f, 0.0f});

  HknpPackObject buffer = laid_out("hclBufferDefinition");
  set_u32(buffer, "numVertices", static_cast<std::uint32_t>(count));

  HknpPackObject move = laid_out("hclMoveParticlesOperator");
  const std::size_t pair = add_array(move, "vertexParticlePairs", 1, 4);
  put_u16(move, pair, 0);
  put_u16(move, pair + 2, 0);

  HknpPackObject simulate = laid_out("hclSimulateOperator");
  set_u32(simulate, "subSteps", 1);
  set_u32(simulate, "numberOfSolveIterations", 4);
  const std::size_t order = add_array(simulate, "constraintExecution", 4, 4);
  put_u32(simulate, order + 4, 1);
  put_u32(simulate, order + 8, 2);
  put_u32(simulate, order + 12, 0xFFFFFFFFu);

  HknpPackObject deform = laid_out("hclSimpleMeshBoneDeformOperator");
  set_u32(deform, "inputBufferIdx", 1);

  HknpPackObject gather = laid_out("hclGatherAllVerticesOperator");
  if (folded) {
    add_u16s(gather, "vertexInputFromVertexOutput", {0, 1, 2, 3});
  } else {
    add_u16s(gather, "vertexInputFromVertexOutput", {0, 1, 2});
  }
  set_u32(gather, "outputBufferIdx", 1);

  HknpPackObject standard = laid_out("hclStandardLinkConstraintSet");
  const std::size_t links = add_array(standard, "links", folded ? 3 : 2, 12);
  add_link_row(standard, links, 0, 1, 1.0f, 0.5f);
  add_link_row(standard, links + 12, 1, 2, 1.0f, 0.25f);
  if (folded) add_link_row(standard, links + 24, 1, 3, 1.0f, 0.25f);

  HknpPackObject stretch = laid_out("hclStretchLinkConstraintSet");
  const std::size_t tether = add_array(stretch, "links", 1, 12);
  add_link_row(stretch, tether, 0, 2, 2.0f, 0.9f);

  HknpPackObject local = laid_out("hclLocalRangeConstraintSet");
  put_f32(local, member_at("hclLocalRangeConstraintSet", "stiffness"), 1.0f);
  const std::size_t ranges = add_array(local, "localConstraints", 2, 16);
  for (std::uint16_t i = 0; i < 2; ++i) {
    put_u16(local, ranges + 16u * i, static_cast<std::uint16_t>(i + 1));
    put_f32(local, ranges + 16u * i + 4, 0.5f);
  }

  HknpPackObject collidable = laid_out("hclCollidable");
  const std::size_t transform = member_at("hclCollidable", "transform");
  put_f32(collidable, transform, 1.0f);
  put_f32(collidable, transform + 20, 1.0f);
  put_f32(collidable, transform + 40, 1.0f);
  put_f32(collidable, transform + 48, 5.0f);
  put_global(collidable, member_at("hclCollidable", "shape"), 12);

  HknpPackObject tapered = laid_out("hclTaperedCapsuleShape");
  put_f32(tapered, member_at("hclTaperedCapsuleShape", "big") + 8, 2.0f);
  put_f32(tapered, member_at("hclTaperedCapsuleShape", "smallRadius"), 0.5f);
  put_f32(tapered, member_at("hclTaperedCapsuleShape", "bigRadius"), 1.0f);

  HknpPackfile pack;
  pack.header_tail.assign(16, std::byte{0});
  pack.objects = {data,     sim,    pose,     buffer,  move,  simulate,   deform,
                  gather,   standard, stretch, local, collidable, tapered};
  for (const auto& object : pack.objects) {
    pack.classes.push_back({static_cast<std::uint32_t>(pack.classes.size() + 1), object.class_name});
  }
  if (folded) {
    HknpPackObject second = laid_out("hclBufferDefinition");
    set_u32(second, "numVertices", 4);
    add_object(pack, std::move(second));
    add_object(pack, laid_out("hclObjectSpaceSkinPNOperator"));
    add_object(pack, laid_out("hclBendStiffnessConstraintSet"));
    std::vector<fo4::cloth::detail::SkinVertex> skin;
    for (const float x : {0.0f, 1.0f, 0.0f, 2.0f}) {
      skin.push_back({{x, 0.0f, 9.0f}, {0.0f, 1.0f, 0.0f}, {{0, 1.0f}}});
    }
    fo4::cloth::detail::write_skin(pack, 14, skin, {fo4::cloth::detail::Matrix{}});
  }
  return fo4::nif::write_hknp_packfile(pack);
}

NifHandle open_nif(const std::vector<std::byte>& bytes) {
  radicle_nif* raw = nullptr;
  EXPECT_EQ(radicle_nif_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &raw), RADICLE_STATUS_OK)
      << radicle_last_error();
  return NifHandle(raw);
}

std::vector<std::byte> nif_around(const std::vector<std::byte>& pack) {
  nif_fixture::Writer w;
  w.i32(-1);
  w.u32(static_cast<std::uint32_t>(pack.size()));
  w.append(pack);
  return nif_fixture::build_nif({}, {nif_fixture::Block{"BSClothExtraData", w.bytes()}}, {});
}

std::vector<std::byte> edit_nif(const radicle_nif* nif, const char* ops) {
  uint8_t* bytes = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_nif_cloth_edit(nif, 0, ops, &bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto* first = reinterpret_cast<const std::byte*>(bytes);
  std::vector<std::byte> out(first, first + size);
  radicle_free_bytes(bytes);
  return out;
}

nlohmann::json describe(const radicle_nif* nif) {
  uint8_t* bytes = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_nif_cloth_describe(nif, 0, R"({"ops":[]})", &bytes, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  return nlohmann::json::parse(take_text(bytes, size));
}

radicle_cloth_sim_mesh_info sim_mesh(const radicle_nif* nif) {
  radicle_cloth* raw = nullptr;
  EXPECT_EQ(radicle_cloth_read_from_nif(nif, 0, &raw), RADICLE_STATUS_OK) << radicle_last_error();
  ClothHandle cloth(raw);
  radicle_cloth_sim_mesh_info info{};
  EXPECT_EQ(radicle_cloth_sim_mesh_read(cloth.get(), 0, &info), RADICLE_STATUS_OK) << radicle_last_error();
  return info;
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

TEST(CApiCloth, EditsRewriteTheClothAndKeepPaintedStiffness) {
  const NifHandle source = open_nif(nif_around(build_pipeline_packfile()));
  const auto edited = open_nif(edit_nif(source.get(), R"({"ops":[
      {"op":"sim","cloth":0,"gravity":[0,0,-20],"iterations":6},
      {"op":"pin","cloth":0,"indices":[1],"pinned":true},
      {"op":"particles","cloth":0,"indices":[2],"mass":1.0,"radius":0.25},
      {"op":"addLink","cloth":0,"set":0,"a":0,"b":2,"stiffness":0.5},
      {"op":"capsule","collidable":0,"end":[0,0,3]}]})"));

  const auto mesh = sim_mesh(edited.get());
  EXPECT_EQ(mesh.fixed_particle_count, 2U);
  EXPECT_FLOAT_EQ(mesh.total_mass, 1.0f);
  EXPECT_FLOAT_EQ(mesh.max_particle_radius, 0.25f);

  const auto view = describe(edited.get());
  const auto& cloth = view.at("cloths").at(0);
  EXPECT_TRUE(cloth.at("canPin").get<bool>());
  EXPECT_TRUE(cloth.at("particles").at(1).at("fixed").get<bool>());
  EXPECT_FLOAT_EQ(cloth.at("particles").at(2).at("mass").get<float>(), 1.0f);
  EXPECT_EQ(cloth.at("template").at("iterations").get<int>(), 6);
  EXPECT_FLOAT_EQ(cloth.at("template").at("gravity").at(2).get<float>(), -20.0f);
  const auto& links = cloth.at("sets").at(0).at("links");
  ASSERT_EQ(links.size(), 3U);
  EXPECT_FLOAT_EQ(links.at(1).at(3).get<float>(), 1.0f);
  EXPECT_FLOAT_EQ(links.at(2).at(2).get<float>(), 2.0f);
  EXPECT_FLOAT_EQ(links.at(2).at(3).get<float>(), 0.5f);
  EXPECT_FLOAT_EQ(view.at("collidables").at(0).at("end").at(2).get<float>(), 3.0f);
}

TEST(CApiCloth, UnpinningDropsTheTetherAndPinningAgainRegrowsTheLists) {
  const NifHandle source = open_nif(nif_around(build_pipeline_packfile()));
  const auto freed = open_nif(edit_nif(source.get(), R"({"ops":[{"op":"pin","cloth":0,"indices":[0],"pinned":false}]})"));
  EXPECT_EQ(sim_mesh(freed.get()).fixed_particle_count, 0U);
  const auto loose = describe(freed.get()).at("cloths").at(0);
  EXPECT_EQ(loose.at("sets").at(1).at("count").get<int>(), 0);
  EXPECT_FLOAT_EQ(loose.at("particles").at(0).at("mass").get<float>(), 0.5f);
  EXPECT_FLOAT_EQ(loose.at("sets").at(0).at("links").at(0).at(3).get<float>(), 1.0f);

  const auto again = open_nif(edit_nif(freed.get(), R"({"ops":[{"op":"pin","cloth":0,"indices":[0],"pinned":true}]})"));
  EXPECT_EQ(sim_mesh(again.get()).fixed_particle_count, 1U);
  EXPECT_TRUE(describe(again.get()).at("cloths").at(0).at("canPin").get<bool>());
}

TEST(CApiCloth, AnEmptyOpListKeepsThePayloadBytes) {
  const auto pack = build_pipeline_packfile();
  const NifHandle source = open_nif(nif_around(pack));
  const auto out = edit_nif(source.get(), R"({"ops":[]})");
  EXPECT_NE(std::search(out.begin(), out.end(), pack.begin(), pack.end()), out.end());
}

TEST(CApiCloth, ARefusedOpIsNamedAndNothingIsWritten) {
  const NifHandle source = open_nif(nif_around(build_pipeline_packfile()));
  uint8_t* bytes = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_nif_cloth_edit(source.get(), 0, R"({"ops":[
      {"op":"particles","cloth":0,"indices":[2],"mass":4},
      {"op":"pin","cloth":0,"indices":[1,2],"pinned":true}]})",
                                   &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bytes, nullptr);
  EXPECT_NE(std::string(radicle_last_error()).find("cloth op 2"), std::string::npos);
  EXPECT_EQ(radicle_nif_cloth_edit(source.get(), 0, "not json", &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_cloth_edit(source.get(), 1, R"({"ops":[]})", &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

// Detects: cloth attached to a NIF that lacks its bones, or a root left without the extra data reference.
TEST(CApiCloth, AttachesDonorClothOnlyWhereTheBoneNodesExist) {
  auto pack = fo4::nif::read_hknp_packfile(build_pipeline_packfile());
  HknpPackObject skeleton = laid_out("hkaSkeleton");
  const std::size_t bone = add_array(skeleton, "bones", 1, 16);
  const std::size_t text = skeleton.bytes.size();
  skeleton.bytes.resize(text + 16, std::byte{0});
  put_text(skeleton, text, "Bone");
  put_local(skeleton, bone + member_at("hkaBone", "name"), text);
  pack.objects.push_back(skeleton);
  pack.classes.push_back({static_cast<std::uint32_t>(pack.classes.size() + 1), "hkaSkeleton"});
  const auto payload = fo4::nif::write_hknp_packfile(pack);

  const auto skinned = [](const std::string& name, const std::vector<std::byte>* cloth) {
    std::vector<nif_fixture::Block> blocks = {
        nif_fixture::node_block("NiNode", 0, fo4::nif::Transform{}, {1}),
        nif_fixture::node_block("NiNode", 1, fo4::nif::Transform{}, {})};
    if (cloth != nullptr) {
      nif_fixture::Writer w;
      w.i32(-1);
      w.u32(static_cast<std::uint32_t>(cloth->size()));
      w.append(*cloth);
      blocks.push_back({"BSClothExtraData", w.bytes()});
    }
    return nif_fixture::build_nif({"Root", name}, blocks, {0});
  };
  const NifHandle donor = open_nif(skinned("Bone", &payload));
  const NifHandle bare = open_nif(skinned("Bone", nullptr));
  const NifHandle other = open_nif(skinned("Elsewhere", nullptr));

  uint8_t* bytes = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_nif_cloth_attach(other.get(), donor.get(), &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_nif_cloth_attach(bare.get(), donor.get(), &bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto* first = reinterpret_cast<const std::byte*>(bytes);
  const std::vector<std::byte> attached(first, first + size);
  radicle_free_bytes(bytes);

  const NifHandle result = open_nif(attached);
  EXPECT_EQ(describe(result.get())["cloths"].size(), 1U);
  const fo4::nif::NifFile parsed = fo4::nif::read_nif(attached);
  const auto& root = parsed.blocks().at(0);
  EXPECT_EQ(std::to_integer<int>(parsed.bytes()[root.offset + 4]), 1);
  EXPECT_EQ(std::to_integer<int>(parsed.bytes()[root.offset + 8]), 2);
  EXPECT_EQ(radicle_nif_cloth_attach(result.get(), donor.get(), &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

HknpPackfile cloth_of(const std::vector<std::byte>& nif) {
  return fo4::nif::read_hknp_packfile(fo4::cloth::nif_cloth_payload(fo4::nif::read_nif(nif), 0));
}

std::vector<std::uint32_t> collision_masks(const std::vector<std::byte>& nif) {
  const auto pack = cloth_of(nif);
  const auto& sim = pack.objects.at(1);
  const auto masks = fo4::cloth::detail::array_of(
      sim, fo4::cloth::detail::field("hclSimClothData", "staticCollisionMasks"), 4);
  std::vector<std::uint32_t> out;
  for (std::size_t i = 0; i < masks.count; ++i) {
    out.push_back(fo4::cloth::detail::get_u32(sim, masks.offset + 4 * i));
  }
  return out;
}

// Detects: a split that leaves the new particle unlinked, unskinned or missing from the mass totals.
TEST(CApiCloth, SplittingATriangleAddsALinkedAndSkinnedParticle) {
  const NifHandle source = open_nif(nif_around(build_pipeline_packfile(true)));
  const auto bytes = edit_nif(source.get(), R"({"ops":[{"op":"addParticle","cloth":0,"triangle":1}]})");
  const NifHandle edited = open_nif(bytes);
  EXPECT_FLOAT_EQ(sim_mesh(edited.get()).total_mass, 2.0f);
  const auto cloth = describe(edited.get()).at("cloths").at(0);
  EXPECT_EQ(cloth.at("particles").size(), 5U);
  EXPECT_EQ(cloth.at("triangles").size(), 12U);
  EXPECT_EQ(cloth.at("sets").at(0).at("count").get<int>(), 6);

  const auto skin = fo4::cloth::detail::read_skin(cloth_of(bytes), 14);
  ASSERT_EQ(skin.size(), 5U);
  EXPECT_NEAR(skin[4].position[0], 1.0f, 0.01f);
  EXPECT_NEAR(skin[4].position[2], 9.0f, 0.01f);
}

// Detects: a deletion that leaves constraints or triangles naming the removed or renumbered particles.
TEST(CApiCloth, DeletingAParticleDropsItsTrianglesAndLinks) {
  const NifHandle source = open_nif(nif_around(build_pipeline_packfile(true)));
  const NifHandle edited =
      open_nif(edit_nif(source.get(), R"({"ops":[{"op":"removeParticles","cloth":0,"indices":[3]}]})"));
  const auto cloth = describe(edited.get()).at("cloths").at(0);
  EXPECT_EQ(cloth.at("particles").size(), 3U);
  EXPECT_EQ(cloth.at("triangles"), nlohmann::json::array({0, 1, 2}));
  EXPECT_EQ(cloth.at("sets").at(0).at("count").get<int>(), 2);

  const char* shared = R"({"ops":[{"op":"removeParticles","cloth":0,"indices":[1]}]})";
  uint8_t* bytes = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_nif_cloth_edit(source.get(), 0, shared, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

// Detects: bend rows with the wrong edge or wing order, or a second bend over the same pair.
TEST(CApiCloth, ABendIsBuiltAcrossTheSharedEdge) {
  const NifHandle source = open_nif(nif_around(build_pipeline_packfile(true)));
  const NifHandle edited = open_nif(
      edit_nif(source.get(), R"({"ops":[{"op":"addBend","cloth":0,"set":3,"a":0,"b":3,"stiffness":-0.1}]})"));
  const auto links = describe(edited.get()).at("cloths").at(0).at("sets").at(3).at("links");
  ASSERT_EQ(links.size(), 1U);
  EXPECT_EQ(links.at(0).at(0).get<int>(), 0);
  EXPECT_EQ(links.at(0).at(1).get<int>(), 3);
  EXPECT_EQ(links.at(0).at(2).get<int>() + links.at(0).at(3).get<int>(), 3);
  EXPECT_FLOAT_EQ(links.at(0).at(4).get<float>(), -0.1f);

  const char* again = R"({"ops":[{"op":"addBend","cloth":0,"set":3,"a":3,"b":0,"stiffness":-0.1}]})";
  uint8_t* bytes = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_nif_cloth_edit(edited.get(), 0, again, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

// Detects: collision mask bits or collidable lists that drift out of step when capsules are copied and removed.
TEST(CApiCloth, CopyingAndRemovingCapsulesKeepsTheCollisionMasksInStep) {
  const NifHandle source = open_nif(nif_around(build_pipeline_packfile(true)));
  const auto copied = edit_nif(
      source.get(), R"({"ops":[{"op":"addCapsule","cloth":0,"collidable":0,"end":[0,0,3],"endRadius":1}]})");
  EXPECT_EQ(collision_masks(copied), (std::vector<std::uint32_t>{0, 3, 3, 3}));
  const NifHandle two = open_nif(copied);
  EXPECT_EQ(describe(two.get()).at("collidables").size(), 2U);

  const auto removed = edit_nif(two.get(), R"({"ops":[{"op":"removeCapsule","cloth":0,"collidable":0}]})");
  EXPECT_EQ(collision_masks(removed), (std::vector<std::uint32_t>{0, 1, 1, 1}));
  const auto view = describe(open_nif(removed).get());
  ASSERT_EQ(view.at("collidables").size(), 1U);
  EXPECT_FLOAT_EQ(view.at("collidables").at(0).at("end").at(2).get<float>(), 3.0f);
  EXPECT_EQ(view.at("cloths").at(0).at("collidables"), nlohmann::json::array({0}));
}

std::vector<float> last_frame(const std::vector<std::byte>& pack) {
  const NifHandle nif = open_nif(nif_around(pack));
  uint8_t* bytes = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_nif_cloth_simulate(nif.get(), 0, R"({"ops":[]})", R"({"cloth":0,"frames":30,"wind":[10,0,0]})",
                                       &bytes, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  return nlohmann::json::parse(take_text(bytes, size)).at("frames").back().get<std::vector<float>>();
}

// Detects: a volume constraint the preview skips, which lets the wind carry the particle away from its frame.
TEST(CApiCloth, PreviewPullsParticlesBackToTheirVolumeFrame) {
  auto pack = fo4::nif::read_hknp_packfile(build_pipeline_packfile());
  HknpPackObject volume = laid_out("hclVolumeConstraintMx");
  const std::size_t frame = add_array(volume, "frameSingleDatas", 1, 32);
  put_f32(volume, frame + 20, 1.0f);
  const std::size_t apply = add_array(volume, "applySingleDatas", 1, 32);
  set_floats(volume, apply, {0.0f, 0.0f, -2.0f});
  put_u16(volume, apply + 16, 2);
  put_f32(volume, apply + 20, 1.0f);
  pack.classes.push_back({static_cast<std::uint32_t>(pack.classes.size() + 1), volume.class_name});
  pack.objects.at(10) = std::move(volume);

  const auto last = last_frame(fo4::nif::write_hknp_packfile(pack));
  EXPECT_NEAR(last.at(6), 0.0f, 1e-3f);
  EXPECT_NEAR(last.at(8), 8.0f, 1e-3f);
}

// Detects: a bone plane the preview skips or applies with the wrong sign.
TEST(CApiCloth, PreviewKeepsParticlesOnTheAllowedSideOfABonePlane) {
  auto pack = fo4::nif::read_hknp_packfile(build_pipeline_packfile());
  HknpPackObject planes = laid_out("hclBonePlanesConstraintSet");
  const std::size_t plane = add_array(planes, "bonePlanes", 1, 32);
  set_floats(planes, plane, {0.0f, 0.0f, 1.0f, -8.5f});
  put_u16(planes, plane + 16, 2);
  put_f32(planes, plane + 20, 1.0f);
  pack.classes.push_back({static_cast<std::uint32_t>(pack.classes.size() + 1), planes.class_name});
  pack.objects.at(10) = std::move(planes);
  HknpPackObject skeleton = laid_out("hkaSkeleton");
  add_u16s(skeleton, "parentIndices", {0xFFFF});
  const std::size_t pose = add_array(skeleton, "referencePose", 1, 48);
  set_floats(skeleton, pose, {0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0});
  add_object(pack, std::move(skeleton));

  EXPECT_GE(last_frame(fo4::nif::write_hknp_packfile(pack)).at(8), 8.5f - 1e-3f);
}

TEST(CApiCloth, PreviewHoldsThePinAndKeepsFreeParticlesInRange) {
  const NifHandle source = open_nif(nif_around(build_pipeline_packfile()));
  uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_nif_cloth_simulate(source.get(), 0, R"({"ops":[]})",
                                       R"({"cloth":0,"frames":30,"wind":[10,0,0]})", &bytes, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto frames = nlohmann::json::parse(take_text(bytes, size)).at("frames");
  ASSERT_EQ(frames.size(), 30U);
  const auto& last = frames.back();
  EXPECT_FLOAT_EQ(last.at(0).get<float>(), 0.0f);
  EXPECT_FLOAT_EQ(last.at(2).get<float>(), 10.0f);
  const float x = last.at(6).get<float>();
  const float z = last.at(8).get<float>() - 8.0f;
  EXPECT_GT(x, 0.05f);
  EXPECT_LE(std::sqrt(x * x + z * z), 0.51f);
}
}  // namespace part_test_c_api_cloth

namespace part_test_c_api_nif_collision {
namespace {

using nif_fixture::Block;
using nif_fixture::Writer;

class Nif {
public:
  explicit Nif(const std::vector<std::byte>& bytes) {
    const auto status = radicle_nif_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &handle_);
    EXPECT_EQ(status, RADICLE_STATUS_OK) << radicle_last_error();
  }
  ~Nif() { radicle_nif_destroy(handle_); }
  Nif(const Nif&) = delete;
  Nif& operator=(const Nif&) = delete;

  radicle_nif* get() const { return handle_; }

private:
  radicle_nif* handle_{nullptr};
};

Block collision_block(const std::string& type, const std::vector<std::uint8_t>& payload) {
  Writer w;
  w.u32(static_cast<std::uint32_t>(payload.size()));
  for (const auto value : payload) w.u8(value);
  return Block{type, w.bytes()};
}

Block collision_object_block(std::int32_t target,
                             std::int32_t data,
                             std::uint32_t body_id,
                             std::uint16_t flags = 0) {
  Writer w;
  w.i32(target);
  w.u16(flags);
  w.i32(data);
  w.u32(body_id);
  return Block{"bhkNPCollisionObject", w.bytes()};
}

std::vector<std::uint8_t> take_bytes(uint8_t* bytes, size_t size) {
  std::vector<std::uint8_t> result(bytes, bytes + size);
  radicle_free_bytes(bytes);
  return result;
}

}  // namespace

TEST(CapiNifCollision, ReadsTheBlobBlockTypeAndPayload) {
  const std::vector<std::byte> bytes = nif_fixture::build_nif(
      {}, {collision_block("bhkPhysicsSystem", {0x57, 0xE0, 0xE0, 0x57, 0x10, 0xC0, 0xC0, 0x10})}, {});
  Nif nif(bytes);
  ASSERT_NE(nif.get(), nullptr);

  size_t count = 99;
  ASSERT_EQ(radicle_nif_collision_count(nif.get(), &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 1U);

  uint32_t block = 99;
  ASSERT_EQ(radicle_nif_collision_block(nif.get(), 0, &block), RADICLE_STATUS_OK);
  EXPECT_EQ(block, 0U);

  uint8_t* type = nullptr;
  size_t type_size = 0;
  ASSERT_EQ(radicle_nif_collision_type(nif.get(), 0, &type, &type_size), RADICLE_STATUS_OK);
  EXPECT_EQ(std::string(reinterpret_cast<const char*>(type), type_size), "bhkPhysicsSystem");
  radicle_free_bytes(type);

  uint8_t* payload = nullptr;
  size_t payload_size = 0;
  ASSERT_EQ(radicle_nif_collision_bytes(nif.get(), 0, &payload, &payload_size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_bytes(payload, payload_size),
            (std::vector<std::uint8_t>{0x57, 0xE0, 0xE0, 0x57, 0x10, 0xC0, 0xC0, 0x10}));
}

TEST(CapiNifCollision, ReportsAnEmptyCollisionListAsZeroAndAnEmptyPayloadAsNull) {
  const std::vector<std::byte> none = nif_fixture::build_nif({}, {}, {});
  Nif plain(none);
  size_t count = 99;
  ASSERT_EQ(radicle_nif_collision_count(plain.get(), &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0U);

  const std::vector<std::byte> empty =
      nif_fixture::build_nif({}, {collision_block("bhkRagdollSystem", {})}, {});
  Nif held(empty);
  uint8_t* payload = reinterpret_cast<uint8_t*>(0x1);
  size_t payload_size = 99;
  ASSERT_EQ(radicle_nif_collision_bytes(held.get(), 0, &payload, &payload_size), RADICLE_STATUS_OK);
  EXPECT_EQ(payload, nullptr);
  EXPECT_EQ(payload_size, 0U);
}

TEST(CapiNifCollision, RejectsBadArgumentsAndIndexes) {
  const std::vector<std::byte> bytes =
      nif_fixture::build_nif({}, {collision_block("bhkPhysicsSystem", {0x01})}, {});
  Nif nif(bytes);

  size_t count = 0;
  EXPECT_EQ(radicle_nif_collision_count(nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_collision_count(nif.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);

  uint32_t block = 0;
  EXPECT_EQ(radicle_nif_collision_block(nif.get(), 3, &block), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_collision_block(nif.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);

  EXPECT_EQ(radicle_nif_collision_type(nif.get(), 3, nullptr, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_collision_type(nif.get(), 0, nullptr, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);

  uint8_t* payload = nullptr;
  size_t payload_size = 0;
  EXPECT_EQ(radicle_nif_collision_bytes(nif.get(), 3, &payload, &payload_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_collision_bytes(nif.get(), 0, nullptr, &payload_size),
            RADICLE_STATUS_INVALID_ARGUMENT);

  int32_t owner = 0;
  EXPECT_EQ(radicle_nif_collision_owner_block(nif.get(), 3, &owner), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_collision_owner_block(nif.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_collision_flags(nif.get(), 3, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_collision_flags(nif.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_collision_system_ref(nif.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_collision_body_id(nif.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_collision_target_block(nif.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_collision_target_node(nif.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CapiNifCollision, ReadsTheOwnerFlagsSystemBodyAndTargetOfASystem) {
  const std::vector<std::byte> bytes = nif_fixture::build_nif(
      {"collision"},
      {nif_fixture::node_block("NiNode", 0, {}, {}), collision_block("bhkPhysicsSystem", {0x57, 0xE0, 0xE0, 0x57}),
       collision_object_block(0, 1, 0x77, 0x0002)},
      {0});
  Nif nif(bytes);
  ASSERT_NE(nif.get(), nullptr);

  int32_t owner = -2;
  ASSERT_EQ(radicle_nif_collision_owner_block(nif.get(), 0, &owner), RADICLE_STATUS_OK);
  EXPECT_EQ(owner, 2);

  uint16_t flags = 0;
  ASSERT_EQ(radicle_nif_collision_flags(nif.get(), 0, &flags), RADICLE_STATUS_OK);
  EXPECT_EQ(flags, std::uint16_t{0x0002});

  int32_t system_ref = -2;
  ASSERT_EQ(radicle_nif_collision_system_ref(nif.get(), 0, &system_ref), RADICLE_STATUS_OK);
  EXPECT_EQ(system_ref, 1);

  uint32_t body = 0;
  ASSERT_EQ(radicle_nif_collision_body_id(nif.get(), 0, &body), RADICLE_STATUS_OK);
  EXPECT_EQ(body, 0x77U);

  int32_t target = -2;
  ASSERT_EQ(radicle_nif_collision_target_block(nif.get(), 0, &target), RADICLE_STATUS_OK);
  EXPECT_EQ(target, 0);

  int32_t node = -2;
  ASSERT_EQ(radicle_nif_collision_target_node(nif.get(), 0, &node), RADICLE_STATUS_OK);
  EXPECT_EQ(node, 0);
}

TEST(CapiNifCollision, RefusesAMalformedCollisionBlockWithoutACrash) {
  Writer w;
  w.u32(64);
  w.u8(0x01);
  const std::vector<std::byte> bytes =
      nif_fixture::build_nif({}, {Block{"bhkPhysicsSystem", w.bytes()}}, {});
  radicle_nif* handle = nullptr;
  EXPECT_EQ(radicle_nif_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &handle),
            RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(handle, nullptr);
  EXPECT_NE(std::string(radicle_last_error()).find("collision blob length runs past the end of its block"),
            std::string::npos)
      << radicle_last_error();
}

TEST(CapiNifCollision, ListsEveryObjectNamingASystemInBlockOrder) {
  const std::vector<std::byte> bytes = nif_fixture::build_nif(
      {"collision"},
      {nif_fixture::node_block("NiNode", 0, {}, {1}), nif_fixture::node_block("NiNode", 0, {}, {}),
       collision_block("bhkPhysicsSystem", {0x57, 0xE0, 0xE0, 0x57}), collision_object_block(0, 2, 0x05, 0x0002),
       collision_object_block(1, 2, 0x09), collision_block("bhkPhysicsSystem", {0x10, 0xC0, 0xC0, 0x10})},
      {0});
  Nif nif(bytes);
  ASSERT_NE(nif.get(), nullptr);

  size_t count = 99;
  ASSERT_EQ(radicle_nif_collision_owner_count(nif.get(), 0, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 2U);

  radicle_nif_collision_owner first{};
  radicle_nif_collision_owner second{};
  ASSERT_EQ(radicle_nif_collision_owner_read(nif.get(), 0, 0, &first), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_nif_collision_owner_read(nif.get(), 0, 1, &second), RADICLE_STATUS_OK);
  EXPECT_EQ(first.body_id, 0x05U);
  EXPECT_EQ(first.flags, 0x0002U);
  EXPECT_EQ(second.body_id, 0x09U);
  EXPECT_LT(first.owner_block, second.owner_block);
  EXPECT_EQ(first.target_block, 0);
  EXPECT_EQ(first.target_node, 0);
  EXPECT_EQ(second.target_block, 1);
  EXPECT_EQ(second.target_node, 1);

  size_t unnamed = 99;
  ASSERT_EQ(radicle_nif_collision_owner_count(nif.get(), 1, &unnamed), RADICLE_STATUS_OK);
  EXPECT_EQ(unnamed, 0U);
  radicle_nif_collision_owner absent{};
  EXPECT_EQ(radicle_nif_collision_owner_read(nif.get(), 1, 0, &absent), RADICLE_STATUS_INVALID_ARGUMENT);

  uint32_t scalar_body = 0;
  ASSERT_EQ(radicle_nif_collision_body_id(nif.get(), 0, &scalar_body), RADICLE_STATUS_OK);
  EXPECT_EQ(scalar_body, first.body_id);

  radicle_nif_collision_owner none{};
  EXPECT_EQ(radicle_nif_collision_owner_read(nif.get(), 0, 2, &none), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_collision_owner_read(nif.get(), 0, 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_collision_owner_count(nif.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_collision_owner_count(nif.get(), 5, &count), RADICLE_STATUS_INVALID_ARGUMENT);
}
}  // namespace part_test_c_api_nif_collision
