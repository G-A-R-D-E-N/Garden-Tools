#include "../nif_internal.hpp"
#include "fo4/binary/cursor.hpp"
#include "fo4/core/error.hpp"
#include "fo4/nif/anim.hpp"
#include "fo4/nif/controller_keys.hpp"
#include "fo4/nif/particles.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

namespace fo4::nif::particle_detail {

class ParticleReader {
public:
  ParticleReader(const NifFile& nif, std::uint32_t block);

  std::uint8_t u8() { return cursor_.read_u8(); }
  std::uint16_t u16() { return cursor_.read_u16(); }
  std::uint32_t u32() { return cursor_.read_u32(); }
  std::uint64_t u64();
  float f32() { return cursor_.read_f32(); }
  bool flag() { return cursor_.read_u8() != 0; }
  std::int32_t ref();
  std::vector<std::int32_t> refs();
  std::string string();

  template <std::size_t N>
  std::array<float, N> floats() {
    std::array<float, N> values{};
    for (float& value : values) value = f32();
    return values;
  }

  std::size_t count(std::size_t item_bytes);
  ParticleAvObject av_object();
  void modifier(ParticleModifier& out);
  void finish();

private:
  const NifFile& nif_;
  std::string_view type_;
  binary::Cursor cursor_;
};

ParticleReader::ParticleReader(const NifFile& nif, std::uint32_t block)
    : nif_(nif), type_(nif.blocks().at(block).type), cursor_(detail::block_cursor(nif, block)) {}

std::uint64_t ParticleReader::u64() {
  const std::uint64_t low = cursor_.read_u32();
  const std::uint64_t high = cursor_.read_u32();
  return low | (high << 32U);
}

std::int32_t ParticleReader::ref() {
  const auto value = cursor_.read_i32();
  if (value < -1 || (value >= 0 && static_cast<std::size_t>(value) >= nif_.blocks().size())) {
    throw parse_error(cursor_.absolute_offset(), std::string(type_) + " links to a block past the file");
  }
  return value;
}

std::size_t ParticleReader::count(std::size_t item_bytes) {
  const auto value = cursor_.read_u32();
  if (static_cast<std::size_t>(value) > cursor_.remaining() / item_bytes) {
    throw parse_error(cursor_.absolute_offset(), std::string(type_) + " list runs past the end of its block");
  }
  return value;
}

std::vector<std::int32_t> ParticleReader::refs() {
  std::vector<std::int32_t> values(count(4));
  for (auto& value : values) value = ref();
  return values;
}

std::string ParticleReader::string() { return detail::read_string_ref(cursor_, nif_); }

ParticleAvObject ParticleReader::av_object() {
  ParticleAvObject object;
  object.name = string();
  object.extra_data = refs();
  object.controller = ref();
  object.flags = u32();
  for (float& value : object.local.t) value = f32();
  for (float& value : object.local.r) value = f32();
  object.local.s = f32();
  object.collision = ref();
  return object;
}

void ParticleReader::modifier(ParticleModifier& out) {
  out.name = string();
  out.order = u32();
  out.target = ref();
  out.active = flag();
}

void ParticleReader::finish() {
  if (!cursor_.at_end()) {
    throw parse_error(cursor_.absolute_offset(), std::string(type_) + " has " + std::to_string(cursor_.remaining()) +
                                                     " bytes past its layout");
  }
}

namespace {

ParticleBlock read_system(ParticleReader& r) {
  ParticleSystem out;
  out.object = r.av_object();
  out.bound = r.floats<4>();
  out.skin = r.ref();
  out.shader_property = r.ref();
  out.alpha_property = r.ref();
  out.vertex_desc = r.u64();
  out.far_begin = r.u16();
  out.far_end = r.u16();
  out.near_begin = r.u16();
  out.near_end = r.u16();
  out.data = r.ref();
  out.world_space = r.flag();
  out.modifiers = r.refs();
  return out;
}

ParticleBlock read_system_data(ParticleReader& r) {
  ParticleSystemData out;
  out.group_id = static_cast<std::int32_t>(r.u32());
  out.max_vertices = r.u16();
  out.keep_flags = r.u8();
  out.compress_flags = r.u8();
  out.has_vertices = r.flag();
  out.data_flags = r.u16();
  out.material_crc = r.u32();
  out.has_normals = r.flag();
  out.bound = r.floats<4>();
  out.has_vertex_colors = r.flag();
  out.consistency_flags = r.u16();
  out.additional_data = r.ref();
  out.has_radii = r.flag();
  out.active_count = r.u16();
  out.has_sizes = r.flag();
  out.has_rotations = r.flag();
  out.has_rotation_angles = r.flag();
  out.has_rotation_axes = r.flag();
  out.has_texture_indices = r.flag();
  out.subtexture_offsets.resize(r.count(16));
  for (auto& offset : out.subtexture_offsets) offset = r.floats<4>();
  out.aspect_ratio = r.f32();
  out.aspect_flags = r.u16();
  out.speed_to_aspect_aspect2 = r.f32();
  out.speed_to_aspect_speed1 = r.f32();
  out.speed_to_aspect_speed2 = r.f32();
  out.has_rotation_speeds = r.flag();
  return out;
}

ParticleBlock read_master(ParticleReader& r) {
  MasterParticleSystem out;
  out.object = r.av_object();
  out.children = r.refs();
  out.max_emitter_objects = r.u16();
  out.particle_systems = r.refs();
  return out;
}

ParticleBlock read_age_death(ParticleReader& r) {
  AgeDeathModifier out;
  r.modifier(out);
  out.spawn_on_death = r.flag();
  out.spawn_modifier = r.ref();
  return out;
}

ParticleBlock read_spawn(ParticleReader& r) {
  SpawnModifier out;
  r.modifier(out);
  out.spawn_generations = r.u16();
  out.percentage_spawned = r.f32();
  out.min_to_spawn = r.u16();
  out.max_to_spawn = r.u16();
  out.speed_variation = r.f32();
  out.direction_variation = r.f32();
  out.life_span = r.f32();
  out.life_span_variation = r.f32();
  return out;
}

ParticleBlock read_position(ParticleReader& r) {
  PositionModifier out;
  r.modifier(out);
  return out;
}

ParticleBlock read_bound_update(ParticleReader& r) {
  BoundUpdateModifier out;
  r.modifier(out);
  out.update_skip = r.u16();
  return out;
}

ParticleBlock read_lod(ParticleReader& r) {
  LodModifier out;
  r.modifier(out);
  out.begin_distance = r.f32();
  out.end_distance = r.f32();
  out.end_emit_scale = r.f32();
  out.end_size = r.f32();
  return out;
}

ParticleBlock read_color(ParticleReader& r) {
  ColorModifier out;
  r.modifier(out);
  out.data = r.ref();
  return out;
}

ParticleBlock read_simple_color(ParticleReader& r) {
  SimpleColorModifier out;
  r.modifier(out);
  out.fade_in_percent = r.f32();
  out.fade_out_percent = r.f32();
  out.color1_end_percent = r.f32();
  out.color1_start_percent = r.f32();
  out.color2_end_percent = r.f32();
  out.color2_start_percent = r.f32();
  for (auto& color : out.colors) color = r.floats<4>();
  return out;
}

void read_emitter(ParticleReader& r, ParticleEmitter& out) {
  r.modifier(out);
  out.speed = r.f32();
  out.speed_variation = r.f32();
  out.declination = r.f32();
  out.declination_variation = r.f32();
  out.planar_angle = r.f32();
  out.planar_angle_variation = r.f32();
  out.initial_color = r.floats<4>();
  out.initial_radius = r.f32();
  out.radius_variation = r.f32();
  out.life_span = r.f32();
  out.life_span_variation = r.f32();
}

void read_volume(ParticleReader& r, VolumeEmitter& out) {
  read_emitter(r, out);
  out.emitter_object = r.ref();
}

ParticleBlock read_box(ParticleReader& r) {
  BoxEmitter out;
  read_volume(r, out);
  out.width = r.f32();
  out.height = r.f32();
  out.depth = r.f32();
  return out;
}

ParticleBlock read_cylinder(ParticleReader& r) {
  CylinderEmitter out;
  read_volume(r, out);
  out.radius = r.f32();
  out.height = r.f32();
  return out;
}

ParticleBlock read_sphere(ParticleReader& r) {
  SphereEmitter out;
  read_volume(r, out);
  out.radius = r.f32();
  return out;
}

ParticleBlock read_mesh(ParticleReader& r) {
  MeshEmitter out;
  read_emitter(r, out);
  out.emitter_meshes = r.refs();
  out.initial_velocity_type = r.u32();
  out.emission_type = r.u32();
  out.emission_axis = r.floats<3>();
  return out;
}

ParticleBlock read_gravity(ParticleReader& r) {
  GravityModifier out;
  r.modifier(out);
  out.gravity_object = r.ref();
  out.axis = r.floats<3>();
  out.decay = r.f32();
  out.strength = r.f32();
  out.force_type = r.u32();
  out.turbulence = r.f32();
  out.turbulence_scale = r.f32();
  out.world_aligned = r.flag();
  return out;
}

ParticleBlock read_drag(ParticleReader& r) {
  DragModifier out;
  r.modifier(out);
  out.drag_object = r.ref();
  out.axis = r.floats<3>();
  out.percentage = r.f32();
  out.range = r.f32();
  out.range_falloff = r.f32();
  return out;
}

ParticleBlock read_rotation(ParticleReader& r) {
  RotationModifier out;
  r.modifier(out);
  out.speed = r.f32();
  out.speed_variation = r.f32();
  out.angle = r.f32();
  out.angle_variation = r.f32();
  out.random_speed_sign = r.flag();
  out.random_axis = r.flag();
  out.axis = r.floats<3>();
  return out;
}

ParticleBlock read_scale(ParticleReader& r) {
  ScaleModifier out;
  r.modifier(out);
  out.scales.resize(r.count(4));
  for (float& scale : out.scales) scale = r.f32();
  return out;
}

ParticleBlock read_bomb(ParticleReader& r) {
  BombModifier out;
  r.modifier(out);
  out.bomb_object = r.ref();
  out.axis = r.floats<3>();
  out.decay = r.f32();
  out.delta_v = r.f32();
  out.decay_type = r.u32();
  out.symmetry_type = r.u32();
  return out;
}

ParticleBlock read_inherit_velocity(ParticleReader& r) {
  InheritVelocityModifier out;
  r.modifier(out);
  out.inherit_object = r.ref();
  out.chance = r.f32();
  out.multiplier = r.f32();
  out.variation = r.f32();
  return out;
}

ParticleBlock read_sub_tex(ParticleReader& r) {
  SubTexModifier out;
  r.modifier(out);
  out.start_frame = r.f32();
  out.start_frame_fudge = r.f32();
  out.end_frame = r.f32();
  out.loop_start_frame = r.f32();
  out.loop_start_frame_fudge = r.f32();
  out.frame_count = r.f32();
  out.frame_count_fudge = r.f32();
  return out;
}

ParticleBlock read_wind(ParticleReader& r) {
  WindModifier out;
  r.modifier(out);
  out.strength = r.f32();
  return out;
}

ParticleBlock read_parent_velocity(ParticleReader& r) {
  ParentVelocityModifier out;
  r.modifier(out);
  out.damping = r.f32();
  return out;
}

ParticleBlock read_recycle_bound(ParticleReader& r) {
  RecycleBoundModifier out;
  r.modifier(out);
  out.bound_offset = r.floats<3>();
  out.bound_extent = r.floats<3>();
  out.bound_object = r.ref();
  return out;
}

ParticleBlock read_mesh_update(ParticleReader& r) {
  MeshUpdateModifier out;
  r.modifier(out);
  out.meshes = r.refs();
  return out;
}

ParticleBlock read_havok_update(ParticleReader& r) {
  HavokUpdateModifier out;
  r.modifier(out);
  out.nodes = r.refs();
  out.modifier = r.ref();
  return out;
}

ParticleBlock read_strip_update(ParticleReader& r) {
  StripUpdateModifier out;
  r.modifier(out);
  out.update_delta_time = r.f32();
  return out;
}

ParticleBlock read_collider_manager(ParticleReader& r) {
  ColliderManager out;
  r.modifier(out);
  out.collider = r.ref();
  return out;
}

void read_collider(ParticleReader& r, ParticleCollider& out) {
  out.bounce = r.f32();
  out.spawn_on_collide = r.flag();
  out.die_on_collide = r.flag();
  out.spawn_modifier = r.ref();
  out.manager = r.ref();
  out.next_collider = r.ref();
  out.collider_object = r.ref();
}

ParticleBlock read_planar_collider(ParticleReader& r) {
  PlanarCollider out;
  read_collider(r, out);
  out.width = r.f32();
  out.height = r.f32();
  out.x_axis = r.floats<3>();
  out.y_axis = r.floats<3>();
  return out;
}

ParticleBlock read_spherical_collider(ParticleReader& r) {
  SphericalCollider out;
  read_collider(r, out);
  out.radius = r.f32();
  return out;
}

void read_time_controller(ParticleReader& r, ParticleController& out) {
  out.next_controller = r.ref();
  out.flags = r.u16();
  out.frequency = r.f32();
  out.phase = r.f32();
  out.start_time = r.f32();
  out.stop_time = r.f32();
  out.target = r.ref();
}

void read_modifier_controller(ParticleReader& r, ParticleModifierController& out) {
  read_time_controller(r, out);
  out.interpolator = r.ref();
  out.modifier_name = r.string();
}

void read_emitter_controller(ParticleReader& r, ParticleEmitterController& out) {
  read_modifier_controller(r, out);
  out.visibility_interpolator = r.ref();
}

ParticleBlock read_update_ctlr(ParticleReader& r) {
  ParticleController out;
  read_time_controller(r, out);
  return out;
}

ParticleBlock read_modifier_ctlr(ParticleReader& r) {
  ParticleModifierController out;
  read_modifier_controller(r, out);
  return out;
}

ParticleBlock read_emitter_ctlr(ParticleReader& r) {
  ParticleEmitterController out;
  read_emitter_controller(r, out);
  return out;
}

ParticleBlock read_multi_target_ctlr(ParticleReader& r) {
  MultiTargetEmitterController out;
  read_emitter_controller(r, out);
  out.max_emitters = r.u16();
  out.master_particle_system = r.ref();
  return out;
}

struct Decoder {
  std::string_view type;
  ParticleBlock (*read)(ParticleReader&);
};

constexpr Decoder k_decoders[] = {
    {"NiParticleSystem", read_system},
    {"NiPSysData", read_system_data},
    {"BSMasterParticleSystem", read_master},
    {"NiPSysAgeDeathModifier", read_age_death},
    {"NiPSysSpawnModifier", read_spawn},
    {"NiPSysPositionModifier", read_position},
    {"NiPSysBoundUpdateModifier", read_bound_update},
    {"BSPSysLODModifier", read_lod},
    {"NiPSysColorModifier", read_color},
    {"BSPSysSimpleColorModifier", read_simple_color},
    {"NiPSysBoxEmitter", read_box},
    {"NiPSysCylinderEmitter", read_cylinder},
    {"NiPSysSphereEmitter", read_sphere},
    {"NiPSysMeshEmitter", read_mesh},
    {"NiPSysGravityModifier", read_gravity},
    {"NiPSysDragModifier", read_drag},
    {"NiPSysRotationModifier", read_rotation},
    {"BSPSysScaleModifier", read_scale},
    {"NiPSysBombModifier", read_bomb},
    {"BSPSysInheritVelocityModifier", read_inherit_velocity},
    {"BSPSysSubTexModifier", read_sub_tex},
    {"BSWindModifier", read_wind},
    {"BSParentVelocityModifier", read_parent_velocity},
    {"BSPSysRecycleBoundModifier", read_recycle_bound},
    {"NiPSysMeshUpdateModifier", read_mesh_update},
    {"BSPSysHavokUpdateModifier", read_havok_update},
    {"BSPSysStripUpdateModifier", read_strip_update},
    {"NiPSysColliderManager", read_collider_manager},
    {"NiPSysPlanarCollider", read_planar_collider},
    {"NiPSysSphericalCollider", read_spherical_collider},
    {"NiPSysUpdateCtlr", read_update_ctlr},
    {"NiPSysResetOnLoopCtlr", read_update_ctlr},
    {"NiPSysEmitterCtlr", read_emitter_ctlr},
    {"BSPSysMultiTargetEmitterCtlr", read_multi_target_ctlr},
    {"NiPSysModifierActiveCtlr", read_modifier_ctlr},
    {"NiPSysEmitterSpeedCtlr", read_modifier_ctlr},
    {"NiPSysEmitterInitialRadiusCtlr", read_modifier_ctlr},
    {"NiPSysEmitterLifeSpanCtlr", read_modifier_ctlr},
    {"NiPSysEmitterDeclinationCtlr", read_modifier_ctlr},
    {"NiPSysEmitterDeclinationVarCtlr", read_modifier_ctlr},
    {"NiPSysEmitterPlanarAngleCtlr", read_modifier_ctlr},
    {"NiPSysEmitterPlanarAngleVarCtlr", read_modifier_ctlr},
    {"NiPSysGravityStrengthCtlr", read_modifier_ctlr},
    {"NiPSysInitialRotSpeedCtlr", read_modifier_ctlr},
    {"NiPSysInitialRotSpeedVarCtlr", read_modifier_ctlr},
    {"NiPSysInitialRotAngleCtlr", read_modifier_ctlr},
    {"NiPSysInitialRotAngleVarCtlr", read_modifier_ctlr},
    {"NiPSysFieldMagnitudeCtlr", read_modifier_ctlr},
    {"NiPSysFieldAttenuationCtlr", read_modifier_ctlr},
    {"NiPSysFieldMaxDistanceCtlr", read_modifier_ctlr},
    {"NiPSysAirFieldAirFrictionCtlr", read_modifier_ctlr},
    {"NiPSysAirFieldInheritVelocityCtlr", read_modifier_ctlr},
    {"NiPSysAirFieldSpreadCtlr", read_modifier_ctlr},
};

const Decoder* find_decoder(std::string_view type) noexcept {
  const auto found = std::find_if(std::begin(k_decoders), std::end(k_decoders),
                                  [type](const Decoder& decoder) { return decoder.type == type; });
  return found == std::end(k_decoders) ? nullptr : found;
}

std::optional<ValueKeys> float_track(const NifFile& nif, std::int32_t interpolator) {
  if (interpolator < 0 || nif.blocks()[static_cast<std::size_t>(interpolator)].type != "NiFloatInterpolator") {
    return std::nullopt;
  }
  return read_value_keys(nif, static_cast<std::uint32_t>(interpolator));
}

std::optional<ParticleBoolTrack> bool_track(const NifFile& nif, std::int32_t interpolator) {
  if (interpolator < 0) return std::nullopt;
  const auto block = static_cast<std::uint32_t>(interpolator);
  const auto& type = nif.blocks()[block].type;
  if (type != "NiBoolInterpolator" && type != "NiBoolTimelineInterpolator") return std::nullopt;
  ParticleReader r(nif, block);
  ParticleBoolTrack out;
  out.pose = r.flag();
  out.data = r.ref();
  r.finish();
  if (out.data < 0) return out;
  const auto& data = nif.blocks()[static_cast<std::size_t>(out.data)];
  if (data.type != "NiBoolData") {
    throw parse_error(data.offset, type + " keys live in " + data.type + ", not NiBoolData");
  }
  const auto keys = read_controller_keys(nif, static_cast<std::uint32_t>(out.data)).data;
  out.interpolation = keys.interpolation;
  for (const auto& key : keys.keys) out.keys.push_back({key.time, key.value.at(0) != std::byte{0}});
  return out;
}

}

}

namespace fo4::nif {

bool is_particle_block_type(std::string_view type) noexcept { return particle_detail::find_decoder(type) != nullptr; }

ParticleBlock read_particle_block(const NifFile& nif, std::uint32_t block) {
  const auto& info = nif.blocks().at(block);
  const auto* decoder = particle_detail::find_decoder(info.type);
  if (decoder == nullptr) throw parse_error(info.offset, "block " + info.type + " is not a decoded particle block");
  particle_detail::ParticleReader reader(nif, block);
  auto out = decoder->read(reader);
  reader.finish();
  std::visit([block](auto& decoded) { decoded.block = block; }, out);
  return out;
}

std::vector<ParticleBlock> read_particle_blocks(const NifFile& nif) {
  std::vector<ParticleBlock> out;
  for (std::uint32_t block = 0; block < nif.blocks().size(); ++block) {
    if (is_particle_block_type(nif.blocks()[block].type)) out.push_back(read_particle_block(nif, block));
  }
  return out;
}

ParticleTracks read_particle_tracks(const NifFile& nif, std::uint32_t controller) {
  const auto decoded = read_particle_block(nif, controller);
  ParticleTracks out;
  const bool keyed = std::visit(
      [&](const auto& block) {
        using Block = std::decay_t<decltype(block)>;
        if constexpr (std::is_base_of_v<ParticleModifierController, Block>) {
          if (nif.blocks()[controller].type == "NiPSysModifierActiveCtlr") {
            out.active = particle_detail::bool_track(nif, block.interpolator);
          } else {
            out.value = particle_detail::float_track(nif, block.interpolator);
          }
          if constexpr (std::is_base_of_v<ParticleEmitterController, Block>) {
            out.active = particle_detail::bool_track(nif, block.visibility_interpolator);
          }
          return true;
        } else {
          return false;
        }
      },
      decoded);
  if (!keyed) {
    const auto& info = nif.blocks()[controller];
    throw parse_error(info.offset, "block " + info.type + " is not a particle modifier controller");
  }
  return out;
}

}
