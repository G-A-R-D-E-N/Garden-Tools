#include "c_api_test_common.hpp"
#include "fo4/c_api_nif_mesh.h"
#include "fo4/c_api_nif_particles.h"
#include "material_asset_test_support.hpp"
#include "nif_build.hpp"
#include <initializer_list>

namespace part_test_c_api_nif_mesh {
namespace {

using namespace mesh_plain_fixture;

radicle_nif* read_handle(const std::vector<std::byte>& bytes) {
  radicle_nif* handle = nullptr;
  EXPECT_EQ(radicle_nif_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &handle), RADICLE_STATUS_OK)
      << radicle_last_error();
  return handle;
}

radicle_mesh_options options(uint32_t flags = 0) {
  radicle_mesh_options out{};
  out.units_per_metre = k_units;
  out.flags = flags;
  return out;
}

}  // namespace

TEST(CApiNifMesh, RigidPartReadsInEngineSpaceAndOutlivesTheNifHandle) {
  auto* nif = read_handle(rigid_nif(rotated_z_xf()));
  const auto settings = options(RADICLE_MESH_FLIP_WINDING);
  radicle_mesh* mesh = nullptr;
  ASSERT_EQ(radicle_nif_mesh_read(nif, &settings, &mesh), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_nif_destroy(nif);
  ASSERT_NE(mesh, nullptr);
  ASSERT_EQ(mesh->part_count, 1U);
  EXPECT_EQ(mesh->material_count, 0U);
  const auto& part = mesh->parts[0];
  EXPECT_EQ(part.vertex_count, 3U);
  EXPECT_EQ(part.index_count, 3U);
  expect_floats({part.positions, part.positions + 9}, {1.0f, 3.0f, -2.0f, 1.0f, 3.0f, -2.2f, 0.8f, 3.0f, -2.0f});
  EXPECT_EQ(part.indices[0], 0U);
  EXPECT_EQ(part.indices[1], 2U);
  EXPECT_EQ(part.indices[2], 1U);
  EXPECT_EQ(part.normals, nullptr);
  EXPECT_EQ(part.tangents, nullptr);
  EXPECT_EQ(part.skin, nullptr);
  EXPECT_EQ(part.material, -1);
  EXPECT_NEAR(part.bounds_radius, 0.1414214f, 1e-5);
  radicle_nif_mesh_free(mesh);
}

TEST(CApiNifMesh, SkinAndMaterialsSurviveTheBoundary) {
  auto* skinned = read_handle(skinned_nif());
  radicle_mesh* mesh = nullptr;
  const auto settings = options();
  ASSERT_EQ(radicle_nif_mesh_read(skinned, &settings, &mesh), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_nif_destroy(skinned);
  ASSERT_EQ(mesh->part_count, 1U);
  const auto* skin = mesh->parts[0].skin;
  ASSERT_NE(skin, nullptr);
  ASSERT_EQ(skin->bone_count, 5U);
  EXPECT_STREQ(skin->bone_names[0], "Bone");
  expect_floats({skin->inverse_binds[4].origin, skin->inverse_binds[4].origin + 3}, {0.0f, -0.5f, 0.0f});
  EXPECT_EQ(skin->bone_indices[0], 1U);
  EXPECT_NEAR(skin->bone_weights[0], 4.0f / 7.0f, 1e-3);
  radicle_nif_mesh_free(mesh);

  auto* textured = read_handle(material_nif());
  ASSERT_EQ(radicle_nif_mesh_read(textured, nullptr, &mesh), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_nif_destroy(textured);
  ASSERT_EQ(mesh->part_count, 5U);
  ASSERT_EQ(mesh->material_count, 3U);
  EXPECT_EQ(mesh->parts[0].material, 0);
  EXPECT_EQ(mesh->parts[4].material, -1);
  const auto& lit = mesh->materials[0];
  EXPECT_EQ(lit.kind, 1U);
  EXPECT_EQ(lit.alpha_mode, 2U);
  EXPECT_STREQ(lit.key, "materials/test.bgsm");
  EXPECT_STREQ(lit.diffuse, "d.dds");
  EXPECT_STREQ(lit.smooth_spec, "spec.dds");
  EXPECT_EQ(lit.two_sided, 1U);
  EXPECT_EQ(lit.decal, 1U);
  EXPECT_EQ(lit.hair, 0U);
  EXPECT_EQ(mesh->materials[1].kind, 2U);
  EXPECT_EQ(mesh->materials[2].alpha_mode, 1U);
  radicle_nif_mesh_free(mesh);
}

TEST(CApiNifMesh, ShaderValuesBlendFactorsAndEffectValuesSurviveTheBoundary) {
  auto* nif = read_handle(material_nif());
  radicle_mesh* mesh = nullptr;
  ASSERT_EQ(radicle_nif_mesh_read(nif, nullptr, &mesh), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_nif_destroy(nif);
  ASSERT_EQ(mesh->material_count, 3U);

  const auto& lit = mesh->materials[0];
  EXPECT_EQ(lit.shader_type, 1U);
  EXPECT_EQ(lit.shader_flags1, 0x04000009U);
  EXPECT_EQ(lit.shader_flags2, 0x50U);
  EXPECT_EQ(lit.texture_clamp, 3U);
  EXPECT_STREQ(lit.root_material, "materials/wet.bgsm");
  expect_floats({lit.emissive_color, lit.emissive_color + 3}, {0.5f, 0.25f, 0.125f});
  EXPECT_FLOAT_EQ(lit.emissive_multiple, 4.0f);
  EXPECT_EQ(lit.has_env_map, 1U);
  EXPECT_FLOAT_EQ(lit.env_map_scale, 1.5f);
  EXPECT_FLOAT_EQ(lit.glossiness, 0.75f);
  expect_floats({lit.specular_color, lit.specular_color + 3}, {0.1f, 0.2f, 0.3f});
  EXPECT_FLOAT_EQ(lit.specular_strength, 0.875f);
  EXPECT_FLOAT_EQ(lit.alpha, 0.5f);
  EXPECT_FLOAT_EQ(lit.fresnel_power, 7.5f);
  EXPECT_FLOAT_EQ(lit.subsurface_rolloff, 0.125f);
  EXPECT_EQ(lit.has_backlight, 1U);
  EXPECT_FLOAT_EQ(lit.backlight_power, 2.5f);
  EXPECT_EQ(lit.has_grayscale_to_palette_scale, 1U);
  EXPECT_FLOAT_EQ(lit.grayscale_to_palette_scale, 0.625f);
  EXPECT_EQ(lit.has_alpha_property, 1U);
  EXPECT_EQ(lit.alpha_source_blend, 0U);
  EXPECT_EQ(lit.alpha_destination_blend, 0U);

  const auto& effect = mesh->materials[1];
  EXPECT_STREQ(effect.root_material, "");
  EXPECT_EQ(effect.has_alpha_property, 0U);
  EXPECT_EQ(effect.shader_flags1, 0x80000000U);
  EXPECT_EQ(effect.has_env_map, 1U);
  EXPECT_FLOAT_EQ(effect.env_map_scale, 1.75f);
  expect_floats({effect.effect_base_color, effect.effect_base_color + 4}, {0.4f, 0.3f, 0.2f, 0.6f});
  EXPECT_FLOAT_EQ(effect.effect_base_color_scale, 1.5f);
  EXPECT_FLOAT_EQ(effect.effect_falloff_start_angle, 1.0f);
  EXPECT_FLOAT_EQ(effect.effect_falloff_stop_angle, 0.5f);
  EXPECT_FLOAT_EQ(effect.effect_falloff_start_opacity, 0.75f);
  EXPECT_FLOAT_EQ(effect.effect_falloff_stop_opacity, 0.25f);
  EXPECT_FLOAT_EQ(effect.effect_soft_falloff_depth, 100.0f);

  const auto& masked = mesh->materials[2];
  EXPECT_EQ(masked.has_alpha_property, 1U);
  EXPECT_EQ(masked.alpha_threshold, 128U);
  radicle_nif_mesh_free(mesh);
}

TEST(CApiNifMesh, BadArgumentsReportInvalidArgumentAndLeaveNoView) {
  auto* nif = read_handle(rigid_nif(Transform{}));
  radicle_mesh* mesh = reinterpret_cast<radicle_mesh*>(1);
  EXPECT_EQ(radicle_nif_mesh_read(nullptr, nullptr, &mesh), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(mesh, nullptr);
  EXPECT_EQ(radicle_nif_mesh_read(nif, nullptr, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  const auto unknown_flag = options(2U);
  EXPECT_EQ(radicle_nif_mesh_read(nif, &unknown_flag, &mesh), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(mesh, nullptr);
  auto negative = options();
  negative.units_per_metre = -1.0f;
  EXPECT_EQ(radicle_nif_mesh_read(nif, &negative, &mesh), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(mesh, nullptr);
  radicle_nif_mesh_free(nullptr);
  radicle_nif_destroy(nif);
}
}  // namespace part_test_c_api_nif_mesh

namespace part_test_c_api_nif_particles {
namespace {

using namespace nif_build;
using ParticlesPtr = std::unique_ptr<radicle_nif_particles, decltype(&radicle_nif_particles_destroy)>;

void floats(Writer& w, std::initializer_list<float> values) {
  for (const float v : values) w.f32(v);
}

void emitter_prefix(Writer& w, std::int32_t name_idx, std::uint32_t order, std::int32_t target, bool active) {
  w.i32(name_idx);
  w.u32(order);
  w.i32(target);
  w.u8(active ? 1 : 0);
  floats(w, {2.0F, 0.5F, 0.25F, 0.1F, 3.0F, 0.2F, 1.0F, 0.5F, 0.25F, 0.9F, 4.0F, 0.4F, 1.5F, 0.3F});
}

std::vector<std::byte> build_emitter_nif() {
  std::vector<Block> blocks;

  Writer box;
  emitter_prefix(box, 0, 1000, 4, true);
  box.i32(4);
  floats(box, {10.0F, 20.0F, 30.0F});
  blocks.push_back(Block{"NiPSysBoxEmitter", box.bytes()});

  Writer cyl;
  emitter_prefix(cyl, 1, 1001, 4, false);
  cyl.i32(4);
  floats(cyl, {5.0F, 12.0F});
  blocks.push_back(Block{"NiPSysCylinderEmitter", cyl.bytes()});

  Writer sph;
  emitter_prefix(sph, 2, 1002, 4, true);
  sph.i32(-1);
  sph.f32(7.5F);
  blocks.push_back(Block{"NiPSysSphereEmitter", sph.bytes()});

  Writer mesh;
  emitter_prefix(mesh, 3, 1003, 4, true);
  mesh.u32(2);
  mesh.i32(4);
  mesh.i32(5);
  mesh.u32(1);
  mesh.u32(2);
  floats(mesh, {0.0F, 1.0F, 0.0F});
  blocks.push_back(Block{"NiPSysMeshEmitter", mesh.bytes()});

  Writer pos;
  pos.i32(0);
  pos.u32(6000);
  pos.i32(-1);
  pos.u8(1);
  blocks.push_back(Block{"NiPSysPositionModifier", pos.bytes()});
  blocks.push_back(Block{"NiPSysPositionModifier", pos.bytes()});

  return build_nif({"BoxEmit", "CylEmit", "SphEmit", "MeshEmit"}, blocks, {0});
}

TEST(NifParticlesCApiTest, ExposesTypedEmitterParameters) {
  const auto bytes = build_emitter_nif();
  radicle_nif_particles* raw = nullptr;
  ASSERT_EQ(radicle_nif_particles_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &raw),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  ParticlesPtr particles(raw, radicle_nif_particles_destroy);

  size_t count = 0;
  ASSERT_EQ(radicle_nif_particles_emitter_count(particles.get(), &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 4U);

  radicle_nif_particle_emitter_info info{};
  ASSERT_EQ(radicle_nif_particles_emitter(particles.get(), 0, &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.kind, RADICLE_NIF_EMITTER_BOX);
  EXPECT_EQ(info.block, 0U);
  EXPECT_STREQ(info.name, "BoxEmit");
  EXPECT_EQ(info.order, 1000U);
  EXPECT_EQ(info.target, 4);
  EXPECT_EQ(info.active, 1);
  EXPECT_FLOAT_EQ(info.speed, 2.0F);
  EXPECT_FLOAT_EQ(info.initial_color[3], 0.9F);
  EXPECT_FLOAT_EQ(info.life_span, 1.5F);
  EXPECT_EQ(info.emitter_object, 4);
  EXPECT_FLOAT_EQ(info.width, 10.0F);
  EXPECT_FLOAT_EQ(info.height, 20.0F);
  EXPECT_FLOAT_EQ(info.depth, 30.0F);

  ASSERT_EQ(radicle_nif_particles_emitter(particles.get(), 1, &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.kind, RADICLE_NIF_EMITTER_CYLINDER);
  EXPECT_STREQ(info.name, "CylEmit");
  EXPECT_EQ(info.active, 0);
  EXPECT_FLOAT_EQ(info.radius, 5.0F);
  EXPECT_FLOAT_EQ(info.height, 12.0F);

  ASSERT_EQ(radicle_nif_particles_emitter(particles.get(), 2, &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.kind, RADICLE_NIF_EMITTER_SPHERE);
  EXPECT_STREQ(info.name, "SphEmit");
  EXPECT_EQ(info.emitter_object, -1);
  EXPECT_FLOAT_EQ(info.radius, 7.5F);

  ASSERT_EQ(radicle_nif_particles_emitter(particles.get(), 3, &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.kind, RADICLE_NIF_EMITTER_MESH);
  EXPECT_STREQ(info.name, "MeshEmit");
  EXPECT_EQ(info.initial_velocity_type, 1U);
  EXPECT_EQ(info.emission_type, 2U);
  EXPECT_FLOAT_EQ(info.emission_axis[1], 1.0F);
  ASSERT_EQ(info.emitter_mesh_count, 2U);

  int32_t mesh_block = -1;
  ASSERT_EQ(radicle_nif_particles_emitter_mesh(particles.get(), 3, 0, &mesh_block), RADICLE_STATUS_OK);
  EXPECT_EQ(mesh_block, 4);
  ASSERT_EQ(radicle_nif_particles_emitter_mesh(particles.get(), 3, 1, &mesh_block), RADICLE_STATUS_OK);
  EXPECT_EQ(mesh_block, 5);

  EXPECT_EQ(radicle_nif_particles_emitter(particles.get(), 4, &info), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_particles_emitter_mesh(particles.get(), 3, 2, &mesh_block), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_particles_emitter_count(nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
}

}  // namespace
}  // namespace part_test_c_api_nif_particles

namespace part_test_c_api_nif_uv {
namespace {

struct Floats {
  float* data{nullptr};
  size_t count{0};
  Floats() = default;
  Floats(const Floats&) = delete;
  Floats& operator=(const Floats&) = delete;
  ~Floats() { radicle_free_floats(data); }
  std::vector<float> values() const { return std::vector<float>(data, data + count); }
};

const std::vector<float> k_quad_verts{0, 0, 0, 2, 0, 0, 2, 2, 0, 0, 2, 0};
const std::vector<uint32_t> k_quad_tris{0, 1, 2, 0, 2, 3};
const std::vector<uint32_t> k_quad_ids{0, 0, 0, 0};
const std::vector<uint32_t> k_all{0, 1, 2, 3};

}  // namespace

TEST(CApiNifUv, IslandsNumbersTwoDisjointTrianglesAsTwoIslands) {
  const std::vector<uint32_t> tris{0, 1, 2, 3, 4, 5};
  uint32_t* ids = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_uv_islands(6, tris.data(), tris.size(), &ids, &count), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(count, 6u);
  EXPECT_EQ(std::vector<uint32_t>(ids, ids + count), (std::vector<uint32_t>{0, 0, 0, 1, 1, 1}));
  radicle_free_node_refs(ids);
}

TEST(CApiNifUv, ResolvePivotAnswersTheModeAndRefusesAnUnknownOne) {
  const std::vector<float> uvs{0.25f, 0.5f, 0.75f, 0.5f, 0.5f, 0.25f};
  const std::vector<uint32_t> sel{0, 2};
  float u = -1, v = -1;
  ASSERT_EQ(radicle_uv_resolve_pivot(uvs.data(), 3, sel.data(), sel.size(), 0, &u, &v), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(u, 0.375f);
  EXPECT_FLOAT_EQ(v, 0.375f);
  ASSERT_EQ(radicle_uv_resolve_pivot(uvs.data(), 3, sel.data(), sel.size(), 2, &u, &v), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(u, 0.5f);
  EXPECT_EQ(radicle_uv_resolve_pivot(uvs.data(), 3, sel.data(), sel.size(), 3, &u, &v), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiNifUv, TransformScalesAboutThePivotAndLeavesUnselectedVerticesAlone) {
  const std::vector<float> uvs{0.25f, 0.5f, 0.75f, 0.5f, 0.5f, 0.25f};
  const std::vector<uint32_t> sel{0, 1};
  Floats out;
  ASSERT_EQ(radicle_uv_transform(uvs.data(), 3, sel.data(), sel.size(), 0, 0, 2, 1, 0, 0.5, 0.5, &out.data, &out.count), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(out.values(), (std::vector<float>{0.0f, 0.5f, 1.0f, 0.5f, 0.5f, 0.25f}));
}

TEST(CApiNifUv, PackReportsFitsAndReturnsTheInputUnchangedWhenItDoesNot) {
  const std::vector<float> uvs{0, 0, 0.5f, 0, 0.5f, 0.5f, 0, 0.5f, 0.6f, 0.6f, 0.9f, 0.6f, 0.9f, 0.9f, 0.6f, 0.9f};
  const std::vector<uint32_t> ids{0, 0, 0, 0, 1, 1, 1, 1};
  const std::vector<uint32_t> sel{0, 4};
  Floats fit;
  uint8_t fits = 0;
  ASSERT_EQ(radicle_uv_pack(uvs.data(), 8, ids.data(), sel.data(), sel.size(), 0.1, &fit.data, &fit.count, &fits), RADICLE_STATUS_OK);
  EXPECT_EQ(fits, 1);
  ASSERT_EQ(fit.count, 16u);
  EXPECT_NEAR(fit.data[0], 0.1f, 5e-6f);
  EXPECT_NEAR(fit.data[2], 0.5375f, 5e-6f);
  std::vector<float> nine;
  std::vector<uint32_t> nine_ids, nine_sel;
  for (uint32_t k = 0; k < 9; ++k) {
    const float a = 0.1f * static_cast<float>(k), b = a + 0.05f;
    for (const float x : {a, a, b, a, b, b, a, b}) nine.push_back(x);
    for (uint32_t c = 0; c < 4; ++c) {
      nine_ids.push_back(k);
      nine_sel.push_back(4 * k + c);
    }
  }
  Floats tight;
  ASSERT_EQ(radicle_uv_pack(nine.data(), 36, nine_ids.data(), nine_sel.data(), nine_sel.size(), 0.25, &tight.data, &tight.count, &fits),
            RADICLE_STATUS_OK);
  EXPECT_EQ(fits, 0);
  EXPECT_EQ(tight.values(), nine);
}

TEST(CApiNifUv, AverageScaleScalesTwoIslandsToTheAreaWeightedMean) {
  const std::vector<float> verts{0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 0, 0, 2, 2, 0, 2, 2, 2, 2, 0, 2, 2};
  const std::vector<float> uvs{0, 0, 0.5f, 0, 0.5f, 0.5f, 0, 0.5f, 0.5f, 0.5f, 1, 0.5f, 1, 1, 0.5f, 1};
  const std::vector<uint32_t> tris{0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7};
  const std::vector<uint32_t> ids{0, 0, 0, 0, 1, 1, 1, 1};
  const std::vector<uint32_t> sel{0, 4};
  Floats out;
  ASSERT_EQ(radicle_uv_average_scale(uvs.data(), verts.data(), 8, tris.data(), tris.size(), ids.data(), sel.data(), sel.size(), &out.data, &out.count),
            RADICLE_STATUS_OK);
  ASSERT_EQ(out.count, 16u);
  EXPECT_NEAR(out.data[2], 0.4f, 5e-6f);
  EXPECT_NEAR(out.data[8], 0.45f, 5e-6f);
}

TEST(CApiNifUv, TriStretchGivesOneValuePerWholeTriangle) {
  const std::vector<float> uvs{0, 0, 2, 0, 2, 2, 0, 2};
  const std::vector<float> verts{0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0};
  Floats out;
  ASSERT_EQ(radicle_uv_tri_stretch(uvs.data(), verts.data(), 4, k_quad_tris.data(), k_quad_tris.size(), &out.data, &out.count), RADICLE_STATUS_OK);
  EXPECT_EQ(out.values(), (std::vector<float>{0.0f, 0.0f}));
}

TEST(CApiNifUv, SmartProjectFillsTheUnitTileAndReportsTheCounts) {
  const std::vector<float> uvs(8, 0.0f);
  Floats out;
  uint32_t projected = 0, skipped = 9;
  uint8_t fits = 0;
  ASSERT_EQ(radicle_uv_smart_project(uvs.data(), k_quad_verts.data(), 4, k_quad_tris.data(), k_quad_tris.size(), k_quad_ids.data(), k_all.data(), k_all.size(),
                                     0.01, &out.data, &out.count, &projected, &skipped, &fits),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(projected, 4u);
  EXPECT_EQ(skipped, 0u);
  EXPECT_EQ(fits, 1);
  ASSERT_EQ(out.count, 8u);
  float lo = 2, hi = -1;
  for (size_t i = 0; i < out.count; ++i) {
    lo = out.data[i] < lo ? out.data[i] : lo;
    hi = out.data[i] > hi ? out.data[i] : hi;
  }
  EXPECT_NEAR(lo, 0.01f, 5e-6f);
  EXPECT_NEAR(hi, 0.99f, 5e-6f);
}

TEST(CApiNifUv, LscmUnwrapKeepsThePinsExactAndCountsTheIslands) {
  const std::vector<float> uvs(8, 0.0f);
  const std::vector<uint32_t> pin_vertices{0, 1};
  const std::vector<float> pin_uvs{0, 0, 2, 0};
  Floats out;
  uint32_t unwrapped = 0, skipped = 9;
  ASSERT_EQ(radicle_uv_lscm_unwrap(uvs.data(), k_quad_verts.data(), 4, k_quad_tris.data(), k_quad_tris.size(), k_quad_ids.data(), k_all.data(), k_all.size(),
                                   pin_vertices.data(), pin_uvs.data(), pin_vertices.size(), &out.data, &out.count, &unwrapped, &skipped),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(unwrapped, 1u);
  EXPECT_EQ(skipped, 0u);
  ASSERT_EQ(out.count, 8u);
  EXPECT_NEAR(out.data[2], 2.0f, 5e-6f);
  EXPECT_NEAR(out.data[3], 0.0f, 5e-6f);
  EXPECT_NEAR(out.data[4], 2.0f, 5e-5f);
  EXPECT_NEAR(out.data[5], 2.0f, 5e-5f);
}

TEST(CApiNifUv, MissingArraysAndOutputsAreInvalidArgumentsThatZeroTheOutputs) {
  Floats out;
  out.count = 7;
  uint8_t fits = 1;
  EXPECT_EQ(radicle_uv_pack(nullptr, 4, k_quad_ids.data(), k_all.data(), k_all.size(), 0.1, &out.data, &out.count, &fits), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(out.count, 0u);
  EXPECT_EQ(fits, 0);
  const std::vector<float> uvs(8, 0.0f);
  EXPECT_EQ(radicle_uv_pack(uvs.data(), 4, k_quad_ids.data(), k_all.data(), k_all.size(), 0.1, &out.data, &out.count, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_uv_tri_stretch(uvs.data(), k_quad_verts.data(), 4, nullptr, 6, &out.data, &out.count), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiNifUv, AnEmptyMeshAnswersAnEmptyResult) {
  Floats out;
  uint8_t fits = 0;
  ASSERT_EQ(radicle_uv_pack(nullptr, 0, nullptr, nullptr, 0, 0.1, &out.data, &out.count, &fits), RADICLE_STATUS_OK);
  EXPECT_EQ(out.count, 0u);
  EXPECT_EQ(out.data, nullptr);
  EXPECT_EQ(fits, 1);
}
}  // namespace part_test_c_api_nif_uv

namespace part_test_c_api_nif_uv_edit {
namespace {

using Vec = std::vector<float>;
using Ids = std::vector<uint32_t>;

struct Floats {
  float* data{nullptr};
  size_t count{0};
  Floats() = default;
  Floats(const Floats&) = delete;
  Floats& operator=(const Floats&) = delete;
  ~Floats() { radicle_free_floats(data); }
  Vec values() const { return Vec(data, data + count); }
};

struct Indices {
  uint32_t* data{nullptr};
  size_t count{0};
  Indices() = default;
  Indices(const Indices&) = delete;
  Indices& operator=(const Indices&) = delete;
  ~Indices() { radicle_free_node_refs(data); }
  Ids values() const { return Ids(data, data + count); }
};

const Ids k_fan_tris{0, 1, 2, 0, 2, 3, 0, 3, 4, 0, 4, 1};
const Vec k_fan_uvs{0.2f, 0.2f, 0, 0, 1, 0, 1, 1, 0, 1, 0.9f, 0.9f};
const Vec k_hide_uvs{0.1f, 0.1f, 0.3f, 0.1f, 0.1f, 0.3f, 0.2f, 0.2f, 0.4f, 0.4f};
const Ids k_hide_tris{0, 1, 2, 2, 3, 4};
const Ids k_hidden1{1};
const Vec k_edge_uvs{0, 0, 1, 0, 0, 1, 0.4f, 0.12f, 0.6f, 0.12f, 0.5f, 0.2f};
const Ids k_edge_tris{0, 1, 2, 3, 4, 5};
const Vec k_overlap_uvs{0, 0, 1, 0, 0, 1, 0.1f, 0.1f, 0.9f, 0.1f, 0.1f, 0.9f};
const Ids k_strip_tris{0, 1, 2, 0, 2, 3, 1, 4, 5, 1, 5, 2};

}  // namespace

TEST(CApiNifUvEdit, BoundaryVertsKeepsTheFanCentreInterior) {
  Indices out;
  ASSERT_EQ(radicle_uv_boundary_verts(5, k_fan_tris.data(), k_fan_tris.size(), &out.data, &out.count), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(out.values(), (Ids{1, 2, 3, 4}));
}

TEST(CApiNifUvEdit, RelaxMovesOnlyTheSelectedInteriorVertex) {
  const Ids sel{0, 1, 5};
  Floats out;
  ASSERT_EQ(radicle_uv_relax(k_fan_uvs.data(), 6, k_fan_tris.data(), k_fan_tris.size(), sel.data(), sel.size(), 1, &out.data, &out.count),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(out.values(), (Vec{0.5f, 0.5f, 0, 0, 1, 0, 1, 1, 0, 1, 0.9f, 0.9f}));
}

TEST(CApiNifUvEdit, FindStitchPairsAnswersFlatPairsCountedInPairs) {
  const Vec verts{0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 1, -1, 0};
  const Ids ids{0, 0, 0, 1, 1, 1};
  const Ids sel{0, 1, 2, 3, 4, 5};
  Indices out;
  ASSERT_EQ(radicle_uv_find_stitch_pairs(verts.data(), 6, ids.data(), sel.data(), sel.size(), 1e-6, &out.data, &out.count), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(out.count, 2u);
  EXPECT_EQ(std::vector<uint32_t>(out.data, out.data + 2 * out.count), (Ids{0, 4, 1, 3}));
}

TEST(CApiNifUvEdit, StitchMovesTheMobileSquareOntoItsNeighbour) {
  const Vec uvs{0, 0, 1, 0, 1, 1, 0, 1, 2, 2, 2, 3, 1, 3, 1, 2, 5, 5, 6, 5, 5, 6};
  const Vec verts{0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 1, -1, 0, 0, -1, 0, 10, 10, 0, 11, 10, 0, 10, 11, 0};
  const Ids ids{0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2};
  Ids sel(11);
  for (uint32_t i = 0; i < 11; ++i) sel[i] = i;
  Floats out;
  ASSERT_EQ(radicle_uv_stitch(uvs.data(), verts.data(), 11, ids.data(), sel.data(), sel.size(), 1e-6, &out.data, &out.count), RADICLE_STATUS_OK)
      << radicle_last_error();
  const std::vector<double> expected{0, 0, 1, 0, 1, 1, 0, 1, 0, 0, 1, 0, 1, 1, 0, 1, 5, 5, 6, 5, 5, 6};
  ASSERT_EQ(out.count, expected.size());
  for (size_t i = 0; i < expected.size(); ++i) EXPECT_NEAR(out.data[i], expected[i], 5e-7) << "component " << i;
}

TEST(CApiNifUvEdit, OverlappingFacesReportsTwoStackedTrianglesAndHonoursHidden) {
  const Vec uvs{0, 0, 1, 0, 0, 1};
  const Ids tris{0, 1, 2, 0, 1, 2};
  Indices out;
  ASSERT_EQ(radicle_uv_overlapping_faces(uvs.data(), 3, tris.data(), tris.size(), nullptr, 0, &out.data, &out.count), RADICLE_STATUS_OK);
  EXPECT_EQ(out.values(), (Ids{0, 1}));
  Indices none;
  const Ids hidden{1};
  ASSERT_EQ(radicle_uv_overlapping_faces(uvs.data(), 3, tris.data(), tris.size(), hidden.data(), hidden.size(), &none.data, &none.count),
            RADICLE_STATUS_OK);
  EXPECT_EQ(none.count, 0u);
  EXPECT_EQ(none.data, nullptr);
}

TEST(CApiNifUvEdit, VisibleVertsDropsVerticesOnlyAHiddenTriangleUses) {
  Indices out;
  ASSERT_EQ(radicle_uv_visible_verts(6, k_hide_tris.data(), k_hide_tris.size(), k_hidden1.data(), k_hidden1.size(), &out.data, &out.count),
            RADICLE_STATUS_OK);
  EXPECT_EQ(out.values(), (Ids{0, 1, 2, 5}));
}

TEST(CApiNifUvEdit, PickEdgeAnswersTheNearestEdgeOrNotFound) {
  uint32_t a = 9, b = 9;
  uint8_t found = 7;
  ASSERT_EQ(radicle_uv_pick_edge(k_edge_uvs.data(), 6, k_edge_tris.data(), k_edge_tris.size(), nullptr, 0, 0.5, 0.1, 0.5, &a, &b, &found),
            RADICLE_STATUS_OK);
  EXPECT_EQ(found, 1);
  EXPECT_EQ(a, 3u);
  EXPECT_EQ(b, 4u);
  ASSERT_EQ(radicle_uv_pick_edge(k_edge_uvs.data(), 6, k_edge_tris.data(), k_edge_tris.size(), nullptr, 0, 0.5, 0.1, 0.01, &a, &b, &found),
            RADICLE_STATUS_OK);
  EXPECT_EQ(found, 0);
  EXPECT_EQ(a, 0u);
  EXPECT_EQ(b, 0u);
}

TEST(CApiNifUvEdit, PickFaceAnswersTheTopmostVisibleTriangle) {
  uint32_t corners[3]{};
  uint8_t found = 0;
  ASSERT_EQ(radicle_uv_pick_face(k_overlap_uvs.data(), 6, k_edge_tris.data(), k_edge_tris.size(), nullptr, 0, 0.2, 0.2, corners, &found),
            RADICLE_STATUS_OK);
  EXPECT_EQ(found, 1);
  EXPECT_EQ((Ids{corners[0], corners[1], corners[2]}), (Ids{3, 4, 5}));
  ASSERT_EQ(radicle_uv_pick_face(k_overlap_uvs.data(), 6, k_edge_tris.data(), k_edge_tris.size(), k_hidden1.data(), k_hidden1.size(), 0.2, 0.2,
                                 corners, &found),
            RADICLE_STATUS_OK);
  EXPECT_EQ((Ids{corners[0], corners[1], corners[2]}), (Ids{0, 1, 2}));
  ASSERT_EQ(radicle_uv_pick_face(k_overlap_uvs.data(), 6, k_edge_tris.data(), k_edge_tris.size(), nullptr, 0, 5, 5, corners, &found),
            RADICLE_STATUS_OK);
  EXPECT_EQ(found, 0);
}

TEST(CApiNifUvEdit, BoxVertsFollowsTheModeAndRefusesAnUnknownOne) {
  Indices out;
  ASSERT_EQ(radicle_uv_box_verts(k_hide_uvs.data(), 5, k_hide_tris.data(), k_hide_tris.size(), k_hidden1.data(), k_hidden1.size(), 0, 0, 0.5, 0.5, 0,
                                 &out.data, &out.count),
            RADICLE_STATUS_OK);
  EXPECT_EQ(out.values(), (Ids{0, 1, 2}));
  const Vec uvs{0.1f, 0.1f, 0.15f, 0.1f, 0.1f, 0.5f};
  const Ids tri{0, 1, 2};
  Indices edge;
  ASSERT_EQ(radicle_uv_box_verts(uvs.data(), 3, tri.data(), tri.size(), nullptr, 0, 0, 0, 0.2, 0.2, 1, &edge.data, &edge.count), RADICLE_STATUS_OK);
  EXPECT_EQ(edge.values(), (Ids{0, 1}));
  Indices face;
  ASSERT_EQ(radicle_uv_box_verts(uvs.data(), 3, tri.data(), tri.size(), nullptr, 0, 0, 0, 0.2, 0.2, 2, &face.data, &face.count), RADICLE_STATUS_OK);
  EXPECT_EQ(face.count, 0u);
  Indices bad;
  EXPECT_EQ(radicle_uv_box_verts(uvs.data(), 3, tri.data(), tri.size(), nullptr, 0, 0, 0, 0.2, 0.2, 3, &bad.data, &bad.count),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiNifUvEdit, InvertLinkedAndSelectedTrisAnswerVertexAndFaceLists) {
  const Ids visible{0, 1, 2, 5};
  const Ids one{0};
  Indices inverted;
  ASSERT_EQ(radicle_uv_invert(visible.data(), visible.size(), one.data(), one.size(), &inverted.data, &inverted.count), RADICLE_STATUS_OK);
  EXPECT_EQ(inverted.values(), (Ids{1, 2, 5}));

  const Ids ids{0, 0, 0, 1, 1, 1};
  const Ids picked{1};
  Indices linked;
  ASSERT_EQ(radicle_uv_linked(ids.data(), ids.size(), picked.data(), picked.size(), &linked.data, &linked.count), RADICLE_STATUS_OK);
  EXPECT_EQ(linked.values(), (Ids{0, 1, 2}));

  const Ids sel{0, 1, 2, 3};
  const Ids tris{0, 1, 2, 2, 3, 4};
  Indices faces;
  ASSERT_EQ(radicle_uv_selected_tris(tris.data(), tris.size(), 5, sel.data(), sel.size(), nullptr, 0, &faces.data, &faces.count), RADICLE_STATUS_OK);
  EXPECT_EQ(faces.values(), (Ids{0}));
}

TEST(CApiNifUvEdit, MergeAtCentreAndByDistanceWeldSelectedVertices) {
  const Vec centre{0.25f, 0.25f, 0.75f, 0.25f, 0.5f, 0.75f};
  const Ids two{0, 1};
  Floats at_centre;
  ASSERT_EQ(radicle_uv_merge_at_centre(centre.data(), 3, two.data(), two.size(), &at_centre.data, &at_centre.count), RADICLE_STATUS_OK);
  EXPECT_EQ(at_centre.values(), (Vec{0.5f, 0.25f, 0.5f, 0.25f, 0.5f, 0.75f}));

  const Vec near{0.5f, 0.5f, 0.75f, 0.5f, 0.9f, 0.9f, 0.625f, 0.5f};
  const Ids three{0, 1, 2};
  Floats by_distance;
  ASSERT_EQ(radicle_uv_merge_by_distance(near.data(), 4, three.data(), three.size(), 0.25, &by_distance.data, &by_distance.count), RADICLE_STATUS_OK);
  EXPECT_EQ(by_distance.values(), (Vec{0.625f, 0.5f, 0.625f, 0.5f, 0.9f, 0.9f, 0.625f, 0.5f}));
}

TEST(CApiNifUvEdit, AlignFollowsAxisAndTargetAndRefusesUnknownCodes) {
  const Vec uvs{0.25f, 0.5f, 0.75f, 0.25f, 0.5f, 0.75f};
  const Ids sel{0, 2};
  Floats centre;
  ASSERT_EQ(radicle_uv_align(uvs.data(), 3, sel.data(), sel.size(), 0, 1, &centre.data, &centre.count), RADICLE_STATUS_OK);
  EXPECT_EQ(centre.values(), (Vec{0.375f, 0.5f, 0.75f, 0.25f, 0.375f, 0.75f}));
  Floats bad;
  EXPECT_EQ(radicle_uv_align(uvs.data(), 3, sel.data(), sel.size(), 2, 1, &bad.data, &bad.count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_uv_align(uvs.data(), 3, sel.data(), sel.size(), 0, 3, &bad.data, &bad.count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bad.count, 0u);
}

TEST(CApiNifUvEdit, SnapGridSnapPixelsAndClampTileRewriteOnlySelectedVertices) {
  const Vec uvs{0.3f, 0.6f, 0.3f, 0.6f};
  const Ids one{0};
  Floats grid;
  ASSERT_EQ(radicle_uv_snap_grid(uvs.data(), 2, one.data(), one.size(), 0.25, &grid.data, &grid.count), RADICLE_STATUS_OK);
  EXPECT_EQ(grid.values(), (Vec{0.25f, 0.5f, 0.3f, 0.6f}));
  Floats pixels;
  ASSERT_EQ(radicle_uv_snap_pixels(uvs.data(), 2, one.data(), one.size(), 4, 4, 1, &pixels.data, &pixels.count), RADICLE_STATUS_OK);
  EXPECT_EQ(pixels.values(), (Vec{0.375f, 0.625f, 0.3f, 0.6f}));

  const Vec wide{-0.2f, 0.5f, 1.4f, 1.2f, 0.3f, 0.7f, 1.5f, -0.1f};
  const Ids three{0, 1, 2};
  Floats clamped;
  ASSERT_EQ(radicle_uv_clamp_tile(wide.data(), 4, three.data(), three.size(), &clamped.data, &clamped.count), RADICLE_STATUS_OK);
  EXPECT_EQ(clamped.values(), (Vec{0, 0.5f, 1, 1, 0.3f, 0.7f, 1.5f, -0.1f}));
}

TEST(CApiNifUvEdit, SeamsInSelectionAnswersFlatPairsAndSplitPlanDuplicatesTheSeamVertices) {
  const Ids sel{1, 2};
  Indices seams;
  ASSERT_EQ(radicle_uv_seams_in_selection(k_strip_tris.data(), k_strip_tris.size(), sel.data(), sel.size(), nullptr, 0, &seams.data, &seams.count),
            RADICLE_STATUS_OK);
  EXPECT_EQ(seams.count, 1u);
  EXPECT_EQ(std::vector<uint32_t>(seams.data, seams.data + 2), (Ids{1, 2}));

  Indices sources, tris;
  ASSERT_EQ(radicle_uv_split_plan(6, k_strip_tris.data(), k_strip_tris.size(), seams.data, seams.count, &sources.data, &sources.count, &tris.data,
                                  &tris.count),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(sources.values(), (Ids{1, 2}));
  EXPECT_EQ(tris.values(), (Ids{0, 1, 2, 0, 2, 3, 6, 4, 5, 6, 5, 7}));
}

TEST(CApiNifUvEdit, SplitPlanWithNoSeamsLeavesTheTrianglesAlone) {
  Indices sources, tris;
  ASSERT_EQ(radicle_uv_split_plan(6, k_strip_tris.data(), k_strip_tris.size(), nullptr, 0, &sources.data, &sources.count, &tris.data, &tris.count),
            RADICLE_STATUS_OK);
  EXPECT_EQ(sources.count, 0u);
  EXPECT_EQ(tris.values(), k_strip_tris);
}

TEST(CApiNifUvEdit, MissingArraysAndOutputsAreRefused) {
  Indices out;
  EXPECT_EQ(radicle_uv_boundary_verts(5, nullptr, 3, &out.data, &out.count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_uv_boundary_verts(5, k_fan_tris.data(), k_fan_tris.size(), nullptr, &out.count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_uv_split_plan(6, k_strip_tris.data(), k_strip_tris.size(), nullptr, 1, &out.data, &out.count, &out.data, &out.count),
            RADICLE_STATUS_INVALID_ARGUMENT);
  uint8_t found = 7;
  uint32_t a = 1, b = 1;
  EXPECT_EQ(radicle_uv_pick_edge(nullptr, 3, k_edge_tris.data(), k_edge_tris.size(), nullptr, 0, 0, 0, 1, &a, &b, &found),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(found, 0);
}
}  // namespace part_test_c_api_nif_uv_edit
