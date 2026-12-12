#include "fo4/c_api_nif_particles.h"
#include "nif_build.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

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
