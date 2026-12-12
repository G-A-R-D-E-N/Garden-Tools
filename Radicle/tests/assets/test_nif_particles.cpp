#include "fo4/core/error.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/particles.hpp"
#include "nif_build.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string>
#include <variant>
#include <vector>

namespace {

using namespace nif_build;
using fo4::nif::ParticleBlock;

constexpr std::int32_t k_filler_blocks = 4;

void modifier_prefix(Writer& w, std::uint32_t order, std::int32_t target, bool active) {
  w.i32(1);
  w.u32(order);
  w.i32(target);
  w.u8(active ? 1 : 0);
}

void av_prefix(Writer& w) {
  w.i32(0);
  w.u32(1);
  w.i32(3);
  w.i32(2);
  w.u32(0x0E);
  for (const float value : {1.0f, 2.0f, 3.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 2.5f}) w.f32(value);
  w.i32(-1);
}

void floats(Writer& w, std::initializer_list<float> values) {
  for (const float value : values) w.f32(value);
}

template <typename T>
const T& as(const ParticleBlock& block) {
  return std::get<T>(block);
}

void expect_modifier(const fo4::nif::ParticleModifier& m, std::uint32_t order, std::int32_t target, bool active) {
  EXPECT_EQ(m.block, 0U);
  EXPECT_EQ(m.name, "Mod");
  EXPECT_EQ(m.order, order);
  EXPECT_EQ(m.target, target);
  EXPECT_EQ(m.active, active);
}

void expect_av(const fo4::nif::ParticleAvObject& o) {
  EXPECT_EQ(o.name, "Sys");
  EXPECT_EQ(o.extra_data, (std::vector<std::int32_t>{3}));
  EXPECT_EQ(o.controller, 2);
  EXPECT_EQ(o.flags, 0x0EU);
  EXPECT_FLOAT_EQ(o.local.t[2], 3.0f);
  EXPECT_FLOAT_EQ(o.local.r[4], 1.0f);
  EXPECT_FLOAT_EQ(o.local.s, 2.5f);
  EXPECT_EQ(o.collision, -1);
}

void emitter_prefix(Writer& w) {
  modifier_prefix(w, 1000, 4, true);
  floats(w, {2.0f, 0.5f, 0.25f, 0.1f, 3.0f, 0.2f, 1.0f, 0.5f, 0.25f, 1.0f, 4.0f, 0.4f, 1.5f, 0.3f});
}

void controller_prefix(Writer& w) {
  w.i32(-1);
  w.u16(0x48);
  floats(w, {1.0f, 0.0f, 0.0f, 2.0f});
  w.i32(4);
}

void controller_prefix(Writer& w, std::int32_t interpolator) {
  controller_prefix(w);
  w.i32(interpolator);
  w.i32(1);
}

void expect_emitter(const fo4::nif::ParticleEmitter& e) {
  expect_modifier(e, 1000, 4, true);
  EXPECT_FLOAT_EQ(e.speed, 2.0f);
  EXPECT_FLOAT_EQ(e.declination_variation, 0.1f);
  EXPECT_FLOAT_EQ(e.planar_angle, 3.0f);
  EXPECT_FLOAT_EQ(e.initial_color[1], 0.5f);
  EXPECT_FLOAT_EQ(e.initial_radius, 4.0f);
  EXPECT_FLOAT_EQ(e.radius_variation, 0.4f);
  EXPECT_FLOAT_EQ(e.life_span, 1.5f);
  EXPECT_FLOAT_EQ(e.life_span_variation, 0.3f);
}

void collider_prefix(Writer& w) {
  w.f32(0.6f);
  w.u8(1);
  w.u8(0);
  w.i32(1);
  w.i32(2);
  w.i32(3);
  w.i32(-1);
}

void expect_collider(const fo4::nif::ParticleCollider& c) {
  EXPECT_EQ(c.block, 0U);
  EXPECT_FLOAT_EQ(c.bounce, 0.6f);
  EXPECT_TRUE(c.spawn_on_collide);
  EXPECT_FALSE(c.die_on_collide);
  EXPECT_EQ(c.spawn_modifier, 1);
  EXPECT_EQ(c.manager, 2);
  EXPECT_EQ(c.next_collider, 3);
  EXPECT_EQ(c.collider_object, -1);
}

void expect_controller(const fo4::nif::ParticleController& c) {
  EXPECT_EQ(c.next_controller, -1);
  EXPECT_EQ(c.flags, 0x48);
  EXPECT_FLOAT_EQ(c.frequency, 1.0f);
  EXPECT_FLOAT_EQ(c.stop_time, 2.0f);
  EXPECT_EQ(c.target, 4);
}

struct Case {
  std::string name;
  std::function<Block()> build;
  std::function<void(const ParticleBlock&)> check;
};

std::vector<Case> cases() {
  return {
      {"ParticleSystem",
       [] {
         Writer w;
         av_prefix(w);
         floats(w, {0.5f, 1.5f, 2.5f, 9.0f});
         w.i32(-1);
         w.i32(1);
         w.i32(2);
         w.u64(0x0000400000000065ULL);
         for (const std::uint16_t lod : {std::uint16_t{10}, std::uint16_t{20}, std::uint16_t{30}, std::uint16_t{40}}) w.u16(lod);
         w.i32(4);
         w.u8(1);
         w.u32(2);
         w.i32(1);
         w.i32(3);
         return Block{"NiParticleSystem", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& s = as<fo4::nif::ParticleSystem>(b);
         expect_av(s.object);
         EXPECT_FLOAT_EQ(s.bound[3], 9.0f);
         EXPECT_EQ(s.skin, -1);
         EXPECT_EQ(s.shader_property, 1);
         EXPECT_EQ(s.alpha_property, 2);
         EXPECT_EQ(s.vertex_desc, 0x0000400000000065ULL);
         EXPECT_EQ(s.far_begin, 10);
         EXPECT_EQ(s.far_end, 20);
         EXPECT_EQ(s.near_begin, 30);
         EXPECT_EQ(s.near_end, 40);
         EXPECT_EQ(s.data, 4);
         EXPECT_TRUE(s.world_space);
         EXPECT_EQ(s.modifiers, (std::vector<std::int32_t>{1, 3}));
       }},
      {"ParticleSystemData",
       [] {
         Writer w;
         w.i32(0);
         w.u16(300);
         w.u8(1);
         w.u8(2);
         w.u8(1);
         w.u16(0x1001);
         w.u32(0xDEADBEEFU);
         w.u8(0);
         floats(w, {1.0f, 2.0f, 3.0f, 64.0f});
         w.u8(1);
         w.u16(0x4000);
         w.i32(-1);
         w.u8(1);
         w.u16(0);
         w.u8(1);
         w.u8(1);
         w.u8(0);
         w.u8(1);
         w.u8(0);
         w.u32(2);
         floats(w, {0.0f, 0.0f, 0.5f, 0.5f, 0.5f, 0.0f, 1.0f, 0.5f});
         floats(w, {1.5f});
         w.u16(3);
         floats(w, {2.0f, 4.0f, 8.0f});
         w.u8(1);
         return Block{"NiPSysData", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& d = as<fo4::nif::ParticleSystemData>(b);
         EXPECT_EQ(d.max_vertices, 300);
         EXPECT_EQ(d.keep_flags, 1);
         EXPECT_EQ(d.compress_flags, 2);
         EXPECT_TRUE(d.has_vertices);
         EXPECT_EQ(d.data_flags, 0x1001);
         EXPECT_EQ(d.material_crc, 0xDEADBEEFU);
         EXPECT_FALSE(d.has_normals);
         EXPECT_FLOAT_EQ(d.bound[3], 64.0f);
         EXPECT_TRUE(d.has_vertex_colors);
         EXPECT_EQ(d.consistency_flags, 0x4000);
         EXPECT_EQ(d.additional_data, -1);
         EXPECT_TRUE(d.has_radii);
         EXPECT_EQ(d.active_count, 0);
         EXPECT_TRUE(d.has_sizes);
         EXPECT_TRUE(d.has_rotations);
         EXPECT_FALSE(d.has_rotation_angles);
         EXPECT_TRUE(d.has_rotation_axes);
         EXPECT_FALSE(d.has_texture_indices);
         ASSERT_EQ(d.subtexture_offsets.size(), 2U);
         EXPECT_FLOAT_EQ(d.subtexture_offsets[1][2], 1.0f);
         EXPECT_FLOAT_EQ(d.aspect_ratio, 1.5f);
         EXPECT_EQ(d.aspect_flags, 3);
         EXPECT_FLOAT_EQ(d.speed_to_aspect_aspect2, 2.0f);
         EXPECT_FLOAT_EQ(d.speed_to_aspect_speed1, 4.0f);
         EXPECT_FLOAT_EQ(d.speed_to_aspect_speed2, 8.0f);
         EXPECT_TRUE(d.has_rotation_speeds);
       }},
      {"MasterParticleSystem",
       [] {
         Writer w;
         av_prefix(w);
         w.u32(2);
         w.i32(1);
         w.i32(2);
         w.u16(20);
         w.u32(1);
         w.i32(4);
         return Block{"BSMasterParticleSystem", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::MasterParticleSystem>(b);
         expect_av(m.object);
         EXPECT_EQ(m.children, (std::vector<std::int32_t>{1, 2}));
         EXPECT_EQ(m.max_emitter_objects, 20);
         EXPECT_EQ(m.particle_systems, (std::vector<std::int32_t>{4}));
       }},
      {"AgeDeathModifier",
       [] {
         Writer w;
         modifier_prefix(w, 0, 4, true);
         w.u8(1);
         w.i32(2);
         return Block{"NiPSysAgeDeathModifier", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::AgeDeathModifier>(b);
         expect_modifier(m, 0, 4, true);
         EXPECT_TRUE(m.spawn_on_death);
         EXPECT_EQ(m.spawn_modifier, 2);
       }},
      {"SpawnModifier",
       [] {
         Writer w;
         modifier_prefix(w, 1000, 4, false);
         w.u16(2);
         w.f32(0.75f);
         w.u16(1);
         w.u16(5);
         floats(w, {0.1f, 0.2f, 3.0f, 0.4f});
         return Block{"NiPSysSpawnModifier", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::SpawnModifier>(b);
         expect_modifier(m, 1000, 4, false);
         EXPECT_EQ(m.spawn_generations, 2);
         EXPECT_FLOAT_EQ(m.percentage_spawned, 0.75f);
         EXPECT_EQ(m.min_to_spawn, 1);
         EXPECT_EQ(m.max_to_spawn, 5);
         EXPECT_FLOAT_EQ(m.speed_variation, 0.1f);
         EXPECT_FLOAT_EQ(m.direction_variation, 0.2f);
         EXPECT_FLOAT_EQ(m.life_span, 3.0f);
         EXPECT_FLOAT_EQ(m.life_span_variation, 0.4f);
       }},
      {"PositionModifier",
       [] {
         Writer w;
         modifier_prefix(w, 6000, 4, true);
         return Block{"NiPSysPositionModifier", w.bytes()};
       },
       [](const ParticleBlock& b) { expect_modifier(as<fo4::nif::PositionModifier>(b), 6000, 4, true); }},
      {"BoundUpdateModifier",
       [] {
         Writer w;
         modifier_prefix(w, 7000, 4, true);
         w.u16(3);
         return Block{"NiPSysBoundUpdateModifier", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::BoundUpdateModifier>(b);
         expect_modifier(m, 7000, 4, true);
         EXPECT_EQ(m.update_skip, 3);
       }},
      {"LodModifier",
       [] {
         Writer w;
         modifier_prefix(w, 8000, 4, true);
         floats(w, {0.1f, 0.7f, 0.2f, 1.0f});
         return Block{"BSPSysLODModifier", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::LodModifier>(b);
         expect_modifier(m, 8000, 4, true);
         EXPECT_FLOAT_EQ(m.begin_distance, 0.1f);
         EXPECT_FLOAT_EQ(m.end_distance, 0.7f);
         EXPECT_FLOAT_EQ(m.end_emit_scale, 0.2f);
         EXPECT_FLOAT_EQ(m.end_size, 1.0f);
       }},
      {"ColorModifier",
       [] {
         Writer w;
         modifier_prefix(w, 3000, 4, true);
         w.i32(3);
         return Block{"NiPSysColorModifier", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::ColorModifier>(b);
         expect_modifier(m, 3000, 4, true);
         EXPECT_EQ(m.data, 3);
       }},
      {"SimpleColorModifier",
       [] {
         Writer w;
         modifier_prefix(w, 3000, 4, true);
         floats(w, {0.1f, 0.9f, 0.2f, 0.3f, 0.6f, 1.0f});
         for (const float red : {0.0f, 0.25f, 0.5f}) floats(w, {red, 0.5f, 0.75f, 1.0f});
         return Block{"BSPSysSimpleColorModifier", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::SimpleColorModifier>(b);
         expect_modifier(m, 3000, 4, true);
         EXPECT_FLOAT_EQ(m.fade_in_percent, 0.1f);
         EXPECT_FLOAT_EQ(m.fade_out_percent, 0.9f);
         EXPECT_FLOAT_EQ(m.color1_end_percent, 0.2f);
         EXPECT_FLOAT_EQ(m.color1_start_percent, 0.3f);
         EXPECT_FLOAT_EQ(m.color2_end_percent, 0.6f);
         EXPECT_FLOAT_EQ(m.color2_start_percent, 1.0f);
         EXPECT_FLOAT_EQ(m.colors[2][0], 0.5f);
         EXPECT_FLOAT_EQ(m.colors[1][3], 1.0f);
       }},
      {"BoxEmitter",
       [] {
         Writer w;
         emitter_prefix(w);
         w.i32(3);
         floats(w, {10.0f, 20.0f, 30.0f});
         return Block{"NiPSysBoxEmitter", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& e = as<fo4::nif::BoxEmitter>(b);
         expect_emitter(e);
         EXPECT_EQ(e.emitter_object, 3);
         EXPECT_FLOAT_EQ(e.width, 10.0f);
         EXPECT_FLOAT_EQ(e.height, 20.0f);
         EXPECT_FLOAT_EQ(e.depth, 30.0f);
       }},
      {"CylinderEmitter",
       [] {
         Writer w;
         emitter_prefix(w);
         w.i32(3);
         floats(w, {5.0f, 12.0f});
         return Block{"NiPSysCylinderEmitter", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& e = as<fo4::nif::CylinderEmitter>(b);
         expect_emitter(e);
         EXPECT_EQ(e.emitter_object, 3);
         EXPECT_FLOAT_EQ(e.radius, 5.0f);
         EXPECT_FLOAT_EQ(e.height, 12.0f);
       }},
      {"SphereEmitter",
       [] {
         Writer w;
         emitter_prefix(w);
         w.i32(-1);
         w.f32(7.0f);
         return Block{"NiPSysSphereEmitter", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& e = as<fo4::nif::SphereEmitter>(b);
         expect_emitter(e);
         EXPECT_EQ(e.emitter_object, -1);
         EXPECT_FLOAT_EQ(e.radius, 7.0f);
       }},
      {"MeshEmitter",
       [] {
         Writer w;
         emitter_prefix(w);
         w.u32(2);
         w.i32(2);
         w.i32(3);
         w.u32(1);
         w.u32(2);
         floats(w, {0.0f, 0.0f, 1.0f});
         return Block{"NiPSysMeshEmitter", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& e = as<fo4::nif::MeshEmitter>(b);
         expect_emitter(e);
         EXPECT_EQ(e.emitter_meshes, (std::vector<std::int32_t>{2, 3}));
         EXPECT_EQ(e.initial_velocity_type, 1U);
         EXPECT_EQ(e.emission_type, 2U);
         EXPECT_FLOAT_EQ(e.emission_axis[2], 1.0f);
       }},
      {"UpdateController",
       [] {
         Writer w;
         controller_prefix(w);
         return Block{"NiPSysUpdateCtlr", w.bytes()};
       },
       [](const ParticleBlock& b) { expect_controller(as<fo4::nif::ParticleController>(b)); }},
      {"LifeSpanController",
       [] {
         Writer w;
         controller_prefix(w, 2);
         return Block{"NiPSysEmitterLifeSpanCtlr", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& c = as<fo4::nif::ParticleModifierController>(b);
         expect_controller(c);
         EXPECT_EQ(c.interpolator, 2);
         EXPECT_EQ(c.modifier_name, "Mod");
       }},
      {"EmitterController",
       [] {
         Writer w;
         controller_prefix(w, 2);
         w.i32(3);
         return Block{"NiPSysEmitterCtlr", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& c = as<fo4::nif::ParticleEmitterController>(b);
         expect_controller(c);
         EXPECT_EQ(c.interpolator, 2);
         EXPECT_EQ(c.visibility_interpolator, 3);
       }},
      {"MultiTargetEmitterController",
       [] {
         Writer w;
         controller_prefix(w, 2);
         w.i32(3);
         w.u16(12);
         w.i32(1);
         return Block{"BSPSysMultiTargetEmitterCtlr", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& c = as<fo4::nif::MultiTargetEmitterController>(b);
         expect_controller(c);
         EXPECT_EQ(c.modifier_name, "Mod");
         EXPECT_EQ(c.visibility_interpolator, 3);
         EXPECT_EQ(c.max_emitters, 12);
         EXPECT_EQ(c.master_particle_system, 1);
       }},
      {"ResetOnLoopController",
       [] {
         Writer w;
         controller_prefix(w);
         return Block{"NiPSysResetOnLoopCtlr", w.bytes()};
       },
       [](const ParticleBlock& b) { expect_controller(as<fo4::nif::ParticleController>(b)); }},
      {"GravityModifier",
       [] {
         Writer w;
         modifier_prefix(w, 4000, 4, true);
         w.i32(3);
         floats(w, {0.0f, 0.0f, -1.0f, 0.5f, 9.8f});
         w.u32(1);
         floats(w, {0.25f, 2.0f});
         w.u8(1);
         return Block{"NiPSysGravityModifier", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::GravityModifier>(b);
         expect_modifier(m, 4000, 4, true);
         EXPECT_EQ(m.gravity_object, 3);
         EXPECT_FLOAT_EQ(m.axis[2], -1.0f);
         EXPECT_FLOAT_EQ(m.decay, 0.5f);
         EXPECT_FLOAT_EQ(m.strength, 9.8f);
         EXPECT_EQ(m.force_type, 1U);
         EXPECT_FLOAT_EQ(m.turbulence, 0.25f);
         EXPECT_FLOAT_EQ(m.turbulence_scale, 2.0f);
         EXPECT_TRUE(m.world_aligned);
       }},
      {"DragModifier",
       [] {
         Writer w;
         modifier_prefix(w, 4500, 4, true);
         w.i32(3);
         floats(w, {1.0f, 0.0f, 0.0f, 0.3f, 12.0f, 4.0f});
         return Block{"NiPSysDragModifier", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::DragModifier>(b);
         expect_modifier(m, 4500, 4, true);
         EXPECT_EQ(m.drag_object, 3);
         EXPECT_FLOAT_EQ(m.axis[0], 1.0f);
         EXPECT_FLOAT_EQ(m.percentage, 0.3f);
         EXPECT_FLOAT_EQ(m.range, 12.0f);
         EXPECT_FLOAT_EQ(m.range_falloff, 4.0f);
       }},
      {"RotationModifier",
       [] {
         Writer w;
         modifier_prefix(w, 2000, 4, true);
         floats(w, {1.5f, 0.5f, 0.25f, 0.125f});
         w.u8(1);
         w.u8(0);
         floats(w, {0.0f, 1.0f, 0.0f});
         return Block{"NiPSysRotationModifier", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::RotationModifier>(b);
         expect_modifier(m, 2000, 4, true);
         EXPECT_FLOAT_EQ(m.speed, 1.5f);
         EXPECT_FLOAT_EQ(m.speed_variation, 0.5f);
         EXPECT_FLOAT_EQ(m.angle, 0.25f);
         EXPECT_FLOAT_EQ(m.angle_variation, 0.125f);
         EXPECT_TRUE(m.random_speed_sign);
         EXPECT_FALSE(m.random_axis);
         EXPECT_FLOAT_EQ(m.axis[1], 1.0f);
       }},
      {"ScaleModifier",
       [] {
         Writer w;
         modifier_prefix(w, 2500, 4, true);
         w.u32(3);
         floats(w, {0.0f, 1.0f, 0.5f});
         return Block{"BSPSysScaleModifier", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::ScaleModifier>(b);
         expect_modifier(m, 2500, 4, true);
         EXPECT_EQ(m.scales, (std::vector<float>{0.0f, 1.0f, 0.5f}));
       }},
      {"BombModifier",
       [] {
         Writer w;
         modifier_prefix(w, 4600, 4, false);
         w.i32(2);
         floats(w, {0.0f, 1.0f, 0.0f, 0.5f, 7.0f});
         w.u32(1);
         w.u32(2);
         return Block{"NiPSysBombModifier", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::BombModifier>(b);
         expect_modifier(m, 4600, 4, false);
         EXPECT_EQ(m.bomb_object, 2);
         EXPECT_FLOAT_EQ(m.axis[1], 1.0f);
         EXPECT_FLOAT_EQ(m.decay, 0.5f);
         EXPECT_FLOAT_EQ(m.delta_v, 7.0f);
         EXPECT_EQ(m.decay_type, 1U);
         EXPECT_EQ(m.symmetry_type, 2U);
       }},
      {"InheritVelocityModifier",
       [] {
         Writer w;
         modifier_prefix(w, 4700, 4, true);
         w.i32(3);
         floats(w, {0.75f, 1.5f, 0.25f});
         return Block{"BSPSysInheritVelocityModifier", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::InheritVelocityModifier>(b);
         expect_modifier(m, 4700, 4, true);
         EXPECT_EQ(m.inherit_object, 3);
         EXPECT_FLOAT_EQ(m.chance, 0.75f);
         EXPECT_FLOAT_EQ(m.multiplier, 1.5f);
         EXPECT_FLOAT_EQ(m.variation, 0.25f);
       }},
      {"SubTexModifier",
       [] {
         Writer w;
         modifier_prefix(w, 5000, 4, true);
         floats(w, {0.5f, 1.0f, 15.0f, 4.0f, 2.0f, 16.0f, 3.0f});
         return Block{"BSPSysSubTexModifier", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::SubTexModifier>(b);
         expect_modifier(m, 5000, 4, true);
         EXPECT_FLOAT_EQ(m.start_frame, 0.5f);
         EXPECT_FLOAT_EQ(m.start_frame_fudge, 1.0f);
         EXPECT_FLOAT_EQ(m.end_frame, 15.0f);
         EXPECT_FLOAT_EQ(m.loop_start_frame, 4.0f);
         EXPECT_FLOAT_EQ(m.loop_start_frame_fudge, 2.0f);
         EXPECT_FLOAT_EQ(m.frame_count, 16.0f);
         EXPECT_FLOAT_EQ(m.frame_count_fudge, 3.0f);
       }},
      {"WindModifier",
       [] {
         Writer w;
         modifier_prefix(w, 4800, 4, true);
         w.f32(6.5f);
         return Block{"BSWindModifier", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::WindModifier>(b);
         expect_modifier(m, 4800, 4, true);
         EXPECT_FLOAT_EQ(m.strength, 6.5f);
       }},
      {"ParentVelocityModifier",
       [] {
         Writer w;
         modifier_prefix(w, 4900, 4, true);
         w.f32(0.9f);
         return Block{"BSParentVelocityModifier", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::ParentVelocityModifier>(b);
         expect_modifier(m, 4900, 4, true);
         EXPECT_FLOAT_EQ(m.damping, 0.9f);
       }},
      {"RecycleBoundModifier",
       [] {
         Writer w;
         modifier_prefix(w, 9000, 4, true);
         floats(w, {1.0f, 2.0f, 3.0f, 10.0f, 20.0f, 30.0f});
         w.i32(3);
         return Block{"BSPSysRecycleBoundModifier", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::RecycleBoundModifier>(b);
         expect_modifier(m, 9000, 4, true);
         EXPECT_FLOAT_EQ(m.bound_offset[2], 3.0f);
         EXPECT_FLOAT_EQ(m.bound_extent[0], 10.0f);
         EXPECT_EQ(m.bound_object, 3);
       }},
      {"MeshUpdateModifier",
       [] {
         Writer w;
         modifier_prefix(w, 5500, 4, true);
         w.u32(2);
         w.i32(2);
         w.i32(3);
         return Block{"NiPSysMeshUpdateModifier", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::MeshUpdateModifier>(b);
         expect_modifier(m, 5500, 4, true);
         EXPECT_EQ(m.meshes, (std::vector<std::int32_t>{2, 3}));
       }},
      {"HavokUpdateModifier",
       [] {
         Writer w;
         modifier_prefix(w, 5600, 4, true);
         w.u32(1);
         w.i32(3);
         w.i32(2);
         return Block{"BSPSysHavokUpdateModifier", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::HavokUpdateModifier>(b);
         expect_modifier(m, 5600, 4, true);
         EXPECT_EQ(m.nodes, (std::vector<std::int32_t>{3}));
         EXPECT_EQ(m.modifier, 2);
       }},
      {"StripUpdateModifier",
       [] {
         Writer w;
         modifier_prefix(w, 5700, 4, true);
         w.f32(0.033f);
         return Block{"BSPSysStripUpdateModifier", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::StripUpdateModifier>(b);
         expect_modifier(m, 5700, 4, true);
         EXPECT_FLOAT_EQ(m.update_delta_time, 0.033f);
       }},
      {"ColliderManager",
       [] {
         Writer w;
         modifier_prefix(w, 7500, 4, true);
         w.i32(2);
         return Block{"NiPSysColliderManager", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& m = as<fo4::nif::ColliderManager>(b);
         expect_modifier(m, 7500, 4, true);
         EXPECT_EQ(m.collider, 2);
       }},
      {"PlanarCollider",
       [] {
         Writer w;
         collider_prefix(w);
         floats(w, {8.0f, 6.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f});
         return Block{"NiPSysPlanarCollider", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& c = as<fo4::nif::PlanarCollider>(b);
         expect_collider(c);
         EXPECT_FLOAT_EQ(c.width, 8.0f);
         EXPECT_FLOAT_EQ(c.height, 6.0f);
         EXPECT_FLOAT_EQ(c.x_axis[0], 1.0f);
         EXPECT_FLOAT_EQ(c.y_axis[1], 1.0f);
       }},
      {"SphericalCollider",
       [] {
         Writer w;
         collider_prefix(w);
         w.f32(3.5f);
         return Block{"NiPSysSphericalCollider", w.bytes()};
       },
       [](const ParticleBlock& b) {
         const auto& c = as<fo4::nif::SphericalCollider>(b);
         expect_collider(c);
         EXPECT_FLOAT_EQ(c.radius, 3.5f);
       }},
  };
}

Block filler() {
  Writer w;
  modifier_prefix(w, 6000, -1, true);
  return Block{"NiPSysPositionModifier", w.bytes()};
}

std::vector<std::byte> particle_nif(const Block& tested) {
  std::vector<Block> blocks{tested};
  for (std::int32_t i = 0; i < k_filler_blocks; ++i) blocks.push_back(filler());
  return build_nif({"Sys", "Mod"}, blocks, {0});
}

class NifParticleBlocks : public ::testing::TestWithParam<Case> {};

TEST_P(NifParticleBlocks, DecodesEveryFieldWithNoLeftoverBytes) {
  const auto& c = GetParam();
  const auto nif = fo4::nif::read_nif(particle_nif(c.build()));
  EXPECT_TRUE(fo4::nif::is_particle_block_type(nif.blocks()[0].type));
  c.check(fo4::nif::read_particle_block(nif, 0));
}

TEST_P(NifParticleBlocks, RefusesTrailingAndMissingBytes) {
  auto longer = GetParam().build();
  longer.data.push_back(std::byte{0});
  expect_parse_error([&] { fo4::nif::read_particle_block(fo4::nif::read_nif(particle_nif(longer)), 0); },
                     "1 bytes past its layout");
  auto shorter = GetParam().build();
  shorter.data.pop_back();
  EXPECT_THROW(fo4::nif::read_particle_block(fo4::nif::read_nif(particle_nif(shorter)), 0), fo4::parse_error);
}

INSTANTIATE_TEST_SUITE_P(EveryBlock, NifParticleBlocks, ::testing::ValuesIn(cases()),
                         [](const ::testing::TestParamInfo<Case>& info) { return info.param.name; });

TEST(NifParticles, ReadsEveryParticleBlockInOrderAndRefusesOtherTypes) {
  Writer w;
  modifier_prefix(w, 0, 9, true);
  w.u8(0);
  w.i32(-1);
  const auto bad_link = fo4::nif::read_nif(particle_nif(Block{"NiPSysAgeDeathModifier", w.bytes()}));
  expect_parse_error([&] { fo4::nif::read_particle_block(bad_link, 0); }, "links to a block past the file");

  const auto nif = fo4::nif::read_nif(
      build_nif({"Sys", "Mod"}, {named_node_block("NiNode", -1, fo4::nif::Transform{}, {}), filler(), filler()}, {0}));
  EXPECT_FALSE(fo4::nif::is_particle_block_type("NiNode"));
  expect_parse_error([&] { fo4::nif::read_particle_block(nif, 0); }, "is not a decoded particle block");
  const auto blocks = fo4::nif::read_particle_blocks(nif);
  ASSERT_EQ(blocks.size(), 2U);
  EXPECT_EQ(as<fo4::nif::PositionModifier>(blocks[1]).block, 2U);
}

Block controller(const char* type, std::int32_t interpolator, std::int32_t visibility = -2) {
  Writer w;
  controller_prefix(w, interpolator);
  if (visibility > -2) w.i32(visibility);
  return Block{type, w.bytes()};
}

Block interpolator(const char* type, std::int32_t data, bool keyed_bool) {
  Writer w;
  if (keyed_bool) {
    w.u8(1);
  } else {
    w.f32(5.0f);
  }
  w.i32(data);
  return Block{type, w.bytes()};
}

TEST(NifParticles, ReadsBirthRateActiveAndModifierTracks) {
  Writer floats_data;
  floats_data.u32(2);
  floats_data.u32(1);
  floats(floats_data, {0.0f, 10.0f, 1.0f, 20.0f});
  Writer bools_data;
  bools_data.u32(2);
  bools_data.u32(5);
  bools_data.f32(0.0f);
  bools_data.u8(1);
  bools_data.f32(0.5f);
  bools_data.u8(0);
  Writer update;
  controller_prefix(update);
  const auto nif = fo4::nif::read_nif(build_nif(
      {"Sys", "Mod"},
      {controller("NiPSysEmitterCtlr", 1, 3), interpolator("NiFloatInterpolator", 2, false),
       Block{"NiFloatData", floats_data.bytes()}, interpolator("NiBoolInterpolator", 4, true),
       Block{"NiBoolData", bools_data.bytes()}, controller("NiPSysModifierActiveCtlr", 3),
       controller("NiPSysEmitterSpeedCtlr", 1), Block{"NiPSysUpdateCtlr", update.bytes()},
       controller("NiPSysEmitterInitialRadiusCtlr", -1), interpolator("NiBoolTimelineInterpolator", 2, true),
       controller("NiPSysModifierActiveCtlr", 9)},
      {0}));

  const auto emitter = fo4::nif::read_particle_tracks(nif, 0);
  ASSERT_TRUE(emitter.value.has_value());
  EXPECT_FLOAT_EQ(emitter.value->pose[0], 5.0f);
  ASSERT_EQ(emitter.value->keys.size(), 2U);
  EXPECT_FLOAT_EQ(emitter.value->keys[1].value[0], 20.0f);
  ASSERT_TRUE(emitter.active.has_value());
  EXPECT_TRUE(emitter.active->pose);
  EXPECT_EQ(emitter.active->interpolation, 5U);
  ASSERT_EQ(emitter.active->keys.size(), 2U);
  EXPECT_TRUE(emitter.active->keys[0].value);
  EXPECT_FLOAT_EQ(emitter.active->keys[1].time, 0.5f);
  EXPECT_FALSE(emitter.active->keys[1].value);

  const auto active = fo4::nif::read_particle_tracks(nif, 5);
  EXPECT_FALSE(active.value.has_value());
  ASSERT_TRUE(active.active.has_value());
  EXPECT_EQ(active.active->keys.size(), 2U);
  const auto speed = fo4::nif::read_particle_tracks(nif, 6);
  ASSERT_TRUE(speed.value.has_value());
  EXPECT_FALSE(speed.active.has_value());
  EXPECT_EQ(speed.value->interpolation, 1U);
  const auto unkeyed = fo4::nif::read_particle_tracks(nif, 8);
  EXPECT_FALSE(unkeyed.value.has_value() || unkeyed.active.has_value());
  expect_parse_error([&] { fo4::nif::read_particle_tracks(nif, 7); }, "is not a particle modifier controller");
  expect_parse_error([&] { fo4::nif::read_particle_tracks(nif, 10); }, "not NiBoolData");
}

TEST(NifParticles, RefusesAScaleListLongerThanItsBlock) {
  Writer w;
  modifier_prefix(w, 2500, 4, true);
  w.u32(1000);
  w.f32(1.0f);
  expect_parse_error(
      [&] { fo4::nif::read_particle_block(fo4::nif::read_nif(particle_nif(Block{"BSPSysScaleModifier", w.bytes()})), 0); },
      "list runs past the end of its block");
}

}
