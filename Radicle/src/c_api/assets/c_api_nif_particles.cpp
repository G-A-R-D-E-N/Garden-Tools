#include "fo4/c_api_nif_particles.h"

#include "../core/c_api_internal.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/particles.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

namespace {

using namespace radicle_c_detail;
namespace nif = fo4::nif;

struct Field {
  std::string name;
  std::vector<double> values;
};

struct Parsed {
  std::uint32_t block{0};
  std::string type;
  std::string name;
  std::string text;
  std::vector<Field> fields;
};

class Sink {
 public:
  explicit Sink(Parsed& out) : out_(out) {}

  void one(const char* name, double value) { out_.fields.push_back({name, {value}}); }

  template <typename Range> void many(const char* name, const Range& range) {
    out_.fields.push_back({name, std::vector<double>(range.begin(), range.end())});
  }

  template <typename Rows> void rows(const char* name, const Rows& rows) {
    Field field{name, {}};
    for (const auto& row : rows)
      field.values.insert(field.values.end(), row.begin(), row.end());
    out_.fields.push_back(std::move(field));
  }

  void name(const std::string& value) { out_.name = value; }
  void text(const std::string& value) { out_.text = value; }

 private:
  Parsed& out_;
};

void put(Sink& s, const nif::ParticleAvObject& o) {
  s.name(o.name);
  s.many("extra_data", o.extra_data);
  s.one("controller", o.controller);
  s.one("flags", o.flags);
  s.many("translation", std::span<const float>(o.local.t, 3));
  s.many("rotation", std::span<const float>(o.local.r, 9));
  s.one("scale", o.local.s);
  s.one("collision", o.collision);
}

void put(Sink& s, const nif::ParticleModifier& m) {
  s.name(m.name);
  s.one("order", m.order);
  s.one("target", m.target);
  s.one("active", m.active);
}

void put(Sink& s, const nif::ParticleEmitter& e) {
  put(s, static_cast<const nif::ParticleModifier&>(e));
  s.one("speed", e.speed);
  s.one("speed_variation", e.speed_variation);
  s.one("declination", e.declination);
  s.one("declination_variation", e.declination_variation);
  s.one("planar_angle", e.planar_angle);
  s.one("planar_angle_variation", e.planar_angle_variation);
  s.many("initial_color", e.initial_color);
  s.one("initial_radius", e.initial_radius);
  s.one("radius_variation", e.radius_variation);
  s.one("life_span", e.life_span);
  s.one("life_span_variation", e.life_span_variation);
}

void put(Sink& s, const nif::ParticleCollider& c) {
  s.one("bounce", c.bounce);
  s.one("spawn_on_collide", c.spawn_on_collide);
  s.one("die_on_collide", c.die_on_collide);
  s.one("spawn_modifier", c.spawn_modifier);
  s.one("manager", c.manager);
  s.one("next_collider", c.next_collider);
  s.one("collider_object", c.collider_object);
}

void put(Sink& s, const nif::ParticleController& c) {
  s.one("next_controller", c.next_controller);
  s.one("flags", c.flags);
  s.one("frequency", c.frequency);
  s.one("phase", c.phase);
  s.one("start_time", c.start_time);
  s.one("stop_time", c.stop_time);
  s.one("target", c.target);
}

void put(Sink& s, const nif::ParticleModifierController& c) {
  put(s, static_cast<const nif::ParticleController&>(c));
  s.one("interpolator", c.interpolator);
  s.text(c.modifier_name);
}

void put(Sink& s, const nif::ParticleEmitterController& c) {
  put(s, static_cast<const nif::ParticleModifierController&>(c));
  s.one("visibility_interpolator", c.visibility_interpolator);
}

void put(Sink& s, const nif::ParticleSystem& v) {
  put(s, v.object);
  s.many("bound", v.bound);
  s.one("skin", v.skin);
  s.one("shader_property", v.shader_property);
  s.one("alpha_property", v.alpha_property);
  s.one("vertex_desc_lo", static_cast<double>(v.vertex_desc & 0xFFFFFFFFULL));
  s.one("vertex_desc_hi", static_cast<double>(v.vertex_desc >> 32));
  s.one("far_begin", v.far_begin);
  s.one("far_end", v.far_end);
  s.one("near_begin", v.near_begin);
  s.one("near_end", v.near_end);
  s.one("data", v.data);
  s.one("world_space", v.world_space);
  s.many("modifiers", v.modifiers);
}

void put(Sink& s, const nif::ParticleSystemData& v) {
  s.one("group_id", v.group_id);
  s.one("max_vertices", v.max_vertices);
  s.one("keep_flags", v.keep_flags);
  s.one("compress_flags", v.compress_flags);
  s.one("has_vertices", v.has_vertices);
  s.one("data_flags", v.data_flags);
  s.one("material_crc", v.material_crc);
  s.one("has_normals", v.has_normals);
  s.many("bound", v.bound);
  s.one("has_vertex_colors", v.has_vertex_colors);
  s.one("consistency_flags", v.consistency_flags);
  s.one("additional_data", v.additional_data);
  s.one("has_radii", v.has_radii);
  s.one("active_count", v.active_count);
  s.one("has_sizes", v.has_sizes);
  s.one("has_rotations", v.has_rotations);
  s.one("has_rotation_angles", v.has_rotation_angles);
  s.one("has_rotation_axes", v.has_rotation_axes);
  s.one("has_texture_indices", v.has_texture_indices);
  s.rows("subtexture_offsets", v.subtexture_offsets);
  s.one("aspect_ratio", v.aspect_ratio);
  s.one("aspect_flags", v.aspect_flags);
  s.one("speed_to_aspect_aspect2", v.speed_to_aspect_aspect2);
  s.one("speed_to_aspect_speed1", v.speed_to_aspect_speed1);
  s.one("speed_to_aspect_speed2", v.speed_to_aspect_speed2);
  s.one("has_rotation_speeds", v.has_rotation_speeds);
}

void put(Sink& s, const nif::MasterParticleSystem& v) {
  put(s, v.object);
  s.many("children", v.children);
  s.one("max_emitter_objects", v.max_emitter_objects);
  s.many("particle_systems", v.particle_systems);
}

void put(Sink& s, const nif::AgeDeathModifier& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
  s.one("spawn_on_death", v.spawn_on_death);
  s.one("spawn_modifier", v.spawn_modifier);
}

void put(Sink& s, const nif::SpawnModifier& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
  s.one("spawn_generations", v.spawn_generations);
  s.one("percentage_spawned", v.percentage_spawned);
  s.one("min_to_spawn", v.min_to_spawn);
  s.one("max_to_spawn", v.max_to_spawn);
  s.one("speed_variation", v.speed_variation);
  s.one("direction_variation", v.direction_variation);
  s.one("life_span", v.life_span);
  s.one("life_span_variation", v.life_span_variation);
}

void put(Sink& s, const nif::PositionModifier& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
}

void put(Sink& s, const nif::BoundUpdateModifier& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
  s.one("update_skip", v.update_skip);
}

void put(Sink& s, const nif::LodModifier& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
  s.one("begin_distance", v.begin_distance);
  s.one("end_distance", v.end_distance);
  s.one("end_emit_scale", v.end_emit_scale);
  s.one("end_size", v.end_size);
}

void put(Sink& s, const nif::ColorModifier& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
  s.one("data", v.data);
}

void put(Sink& s, const nif::SimpleColorModifier& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
  s.one("fade_in_percent", v.fade_in_percent);
  s.one("fade_out_percent", v.fade_out_percent);
  s.one("color1_end_percent", v.color1_end_percent);
  s.one("color1_start_percent", v.color1_start_percent);
  s.one("color2_end_percent", v.color2_end_percent);
  s.one("color2_start_percent", v.color2_start_percent);
  s.rows("colors", v.colors);
}

void put(Sink& s, const nif::BoxEmitter& v) {
  put(s, static_cast<const nif::ParticleEmitter&>(v));
  s.one("emitter_object", v.emitter_object);
  s.one("width", v.width);
  s.one("height", v.height);
  s.one("depth", v.depth);
}

void put(Sink& s, const nif::CylinderEmitter& v) {
  put(s, static_cast<const nif::ParticleEmitter&>(v));
  s.one("emitter_object", v.emitter_object);
  s.one("radius", v.radius);
  s.one("height", v.height);
}

void put(Sink& s, const nif::SphereEmitter& v) {
  put(s, static_cast<const nif::ParticleEmitter&>(v));
  s.one("emitter_object", v.emitter_object);
  s.one("radius", v.radius);
}

void put(Sink& s, const nif::MeshEmitter& v) {
  put(s, static_cast<const nif::ParticleEmitter&>(v));
  s.many("emitter_meshes", v.emitter_meshes);
  s.one("initial_velocity_type", v.initial_velocity_type);
  s.one("emission_type", v.emission_type);
  s.many("emission_axis", v.emission_axis);
}

void put(Sink& s, const nif::GravityModifier& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
  s.one("gravity_object", v.gravity_object);
  s.many("axis", v.axis);
  s.one("decay", v.decay);
  s.one("strength", v.strength);
  s.one("force_type", v.force_type);
  s.one("turbulence", v.turbulence);
  s.one("turbulence_scale", v.turbulence_scale);
  s.one("world_aligned", v.world_aligned);
}

void put(Sink& s, const nif::DragModifier& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
  s.one("drag_object", v.drag_object);
  s.many("axis", v.axis);
  s.one("percentage", v.percentage);
  s.one("range", v.range);
  s.one("range_falloff", v.range_falloff);
}

void put(Sink& s, const nif::RotationModifier& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
  s.one("speed", v.speed);
  s.one("speed_variation", v.speed_variation);
  s.one("angle", v.angle);
  s.one("angle_variation", v.angle_variation);
  s.one("random_speed_sign", v.random_speed_sign);
  s.one("random_axis", v.random_axis);
  s.many("axis", v.axis);
}

void put(Sink& s, const nif::ScaleModifier& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
  s.many("scales", v.scales);
}

void put(Sink& s, const nif::BombModifier& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
  s.one("bomb_object", v.bomb_object);
  s.many("axis", v.axis);
  s.one("decay", v.decay);
  s.one("delta_v", v.delta_v);
  s.one("decay_type", v.decay_type);
  s.one("symmetry_type", v.symmetry_type);
}

void put(Sink& s, const nif::InheritVelocityModifier& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
  s.one("inherit_object", v.inherit_object);
  s.one("chance", v.chance);
  s.one("multiplier", v.multiplier);
  s.one("variation", v.variation);
}

void put(Sink& s, const nif::SubTexModifier& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
  s.one("start_frame", v.start_frame);
  s.one("start_frame_fudge", v.start_frame_fudge);
  s.one("end_frame", v.end_frame);
  s.one("loop_start_frame", v.loop_start_frame);
  s.one("loop_start_frame_fudge", v.loop_start_frame_fudge);
  s.one("frame_count", v.frame_count);
  s.one("frame_count_fudge", v.frame_count_fudge);
}

void put(Sink& s, const nif::WindModifier& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
  s.one("strength", v.strength);
}

void put(Sink& s, const nif::ParentVelocityModifier& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
  s.one("damping", v.damping);
}

void put(Sink& s, const nif::RecycleBoundModifier& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
  s.many("bound_offset", v.bound_offset);
  s.many("bound_extent", v.bound_extent);
  s.one("bound_object", v.bound_object);
}

void put(Sink& s, const nif::MeshUpdateModifier& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
  s.many("meshes", v.meshes);
}

void put(Sink& s, const nif::HavokUpdateModifier& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
  s.many("nodes", v.nodes);
  s.one("modifier", v.modifier);
}

void put(Sink& s, const nif::StripUpdateModifier& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
  s.one("update_delta_time", v.update_delta_time);
}

void put(Sink& s, const nif::ColliderManager& v) {
  put(s, static_cast<const nif::ParticleModifier&>(v));
  s.one("collider", v.collider);
}

void put(Sink& s, const nif::PlanarCollider& v) {
  put(s, static_cast<const nif::ParticleCollider&>(v));
  s.one("width", v.width);
  s.one("height", v.height);
  s.many("x_axis", v.x_axis);
  s.many("y_axis", v.y_axis);
}

void put(Sink& s, const nif::SphericalCollider& v) {
  put(s, static_cast<const nif::ParticleCollider&>(v));
  s.one("radius", v.radius);
}

void put(Sink& s, const nif::MultiTargetEmitterController& v) {
  put(s, static_cast<const nif::ParticleEmitterController&>(v));
  s.one("max_emitters", v.max_emitters);
  s.one("master_particle_system", v.master_particle_system);
}

struct EmitterEntry {
  radicle_nif_particle_emitter_info info{};
  std::string name;
  std::vector<std::int32_t> emitter_meshes;
};

void fill_emitter_base(EmitterEntry& entry, const nif::ParticleEmitter& e, radicle_nif_particle_emitter_kind kind) {
  entry.name = e.name;
  auto& i = entry.info;
  i.kind = kind;
  i.block = e.block;
  i.order = e.order;
  i.target = e.target;
  i.active = e.active ? 1 : 0;
  i.speed = e.speed;
  i.speed_variation = e.speed_variation;
  i.declination = e.declination;
  i.declination_variation = e.declination_variation;
  i.planar_angle = e.planar_angle;
  i.planar_angle_variation = e.planar_angle_variation;
  for (std::size_t k = 0; k < 4; ++k) i.initial_color[k] = e.initial_color[k];
  i.initial_radius = e.initial_radius;
  i.radius_variation = e.radius_variation;
  i.life_span = e.life_span;
  i.life_span_variation = e.life_span_variation;
  i.emitter_object = -1;
}

void maybe_collect_emitter(std::vector<EmitterEntry>& emitters, const nif::ParticleBlock& block) {
  if (const auto* box = std::get_if<nif::BoxEmitter>(&block)) {
    EmitterEntry entry;
    fill_emitter_base(entry, *box, RADICLE_NIF_EMITTER_BOX);
    entry.info.emitter_object = box->emitter_object;
    entry.info.width = box->width;
    entry.info.height = box->height;
    entry.info.depth = box->depth;
    emitters.push_back(std::move(entry));
  } else if (const auto* cyl = std::get_if<nif::CylinderEmitter>(&block)) {
    EmitterEntry entry;
    fill_emitter_base(entry, *cyl, RADICLE_NIF_EMITTER_CYLINDER);
    entry.info.emitter_object = cyl->emitter_object;
    entry.info.radius = cyl->radius;
    entry.info.height = cyl->height;
    emitters.push_back(std::move(entry));
  } else if (const auto* sph = std::get_if<nif::SphereEmitter>(&block)) {
    EmitterEntry entry;
    fill_emitter_base(entry, *sph, RADICLE_NIF_EMITTER_SPHERE);
    entry.info.emitter_object = sph->emitter_object;
    entry.info.radius = sph->radius;
    emitters.push_back(std::move(entry));
  } else if (const auto* mesh = std::get_if<nif::MeshEmitter>(&block)) {
    EmitterEntry entry;
    fill_emitter_base(entry, *mesh, RADICLE_NIF_EMITTER_MESH);
    entry.info.initial_velocity_type = mesh->initial_velocity_type;
    entry.info.emission_type = mesh->emission_type;
    for (std::size_t k = 0; k < 3; ++k) entry.info.emission_axis[k] = mesh->emission_axis[k];
    entry.emitter_meshes = mesh->emitter_meshes;
    entry.info.emitter_mesh_count = entry.emitter_meshes.size();
    emitters.push_back(std::move(entry));
  }
}

}  // namespace

struct radicle_nif_particles {
  std::vector<Parsed> blocks;
  std::vector<EmitterEntry> emitters;
};

namespace {

const Parsed* find(const radicle_nif_particles* particles, size_t index, radicle_status& status) {
  if (!particles) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "particles is required");
    return nullptr;
  }
  if (index >= particles->blocks.size()) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "particle block index is out of range");
    return nullptr;
  }
  status = RADICLE_STATUS_OK;
  return &particles->blocks[index];
}

}  // namespace

extern "C" {

radicle_status radicle_nif_particles_read(const uint8_t* bytes, size_t size, radicle_nif_particles** out_particles) {
  clear_error();
  if (out_particles)
    *out_particles = nullptr;
  if (!bytes || size == 0 || !out_particles) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and out_particles are required");
  }
  return guard_exceptions("unknown exception while reading NIF particles", [&] {
    const auto file = nif::read_nif(std::span<const std::byte>(reinterpret_cast<const std::byte*>(bytes), size));
    auto handle = std::make_unique<radicle_nif_particles>();
    for (std::uint32_t i = 0; i < file.blocks().size(); ++i) {
      if (!nif::is_particle_block_type(file.blocks()[i].type))
        continue;
      Parsed parsed;
      parsed.block = i;
      parsed.type = file.blocks()[i].type;
      Sink sink(parsed);
      const auto decoded_block = nif::read_particle_block(file, i);
      std::visit([&](const auto& value) { put(sink, value); }, decoded_block);
      maybe_collect_emitter(handle->emitters, decoded_block);
      handle->blocks.push_back(std::move(parsed));
    }
    *out_particles = handle.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_nif_particles_destroy(radicle_nif_particles* particles) {
  clear_error();
  delete particles;
}

radicle_status radicle_nif_particles_count(const radicle_nif_particles* particles, size_t* out_count) {
  clear_error();
  if (!particles)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "particles is required");
  if (!out_count)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_count is required");
  *out_count = particles->blocks.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_nif_particles_block(const radicle_nif_particles* particles, size_t index,
                                           radicle_nif_particle_block* out_block) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* parsed = find(particles, index, status);
  if (!parsed)
    return status;
  if (!out_block)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_block is required");
  *out_block = {parsed->block, parsed->type.c_str(), parsed->name.c_str(), parsed->text.c_str(), parsed->fields.size()};
  return RADICLE_STATUS_OK;
}

radicle_status radicle_nif_particles_field(const radicle_nif_particles* particles, size_t index, size_t field_index,
                                           radicle_nif_particle_field* out_field) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* parsed = find(particles, index, status);
  if (!parsed)
    return status;
  if (!out_field)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_field is required");
  if (field_index >= parsed->fields.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "particle field index is out of range");
  }
  const auto& field = parsed->fields[field_index];
  *out_field = {field.name.c_str(), field.values.data(), field.values.size()};
  return RADICLE_STATUS_OK;
}

radicle_status radicle_nif_particles_emitter_count(const radicle_nif_particles* particles, size_t* out_count) {
  clear_error();
  if (!particles)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "particles is required");
  if (!out_count)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_count is required");
  *out_count = particles->emitters.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_nif_particles_emitter(const radicle_nif_particles* particles, size_t emitter_index,
                                             radicle_nif_particle_emitter_info* out_info) {
  clear_error();
  if (!particles)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "particles is required");
  if (!out_info)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info is required");
  if (emitter_index >= particles->emitters.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "particle emitter index is out of range");
  }
  const auto& entry = particles->emitters[emitter_index];
  *out_info = entry.info;
  out_info->name = entry.name.c_str();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_nif_particles_emitter_mesh(const radicle_nif_particles* particles, size_t emitter_index,
                                                  size_t mesh_index, int32_t* out_block) {
  clear_error();
  if (!particles)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "particles is required");
  if (!out_block)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_block is required");
  if (emitter_index >= particles->emitters.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "particle emitter index is out of range");
  }
  const auto& entry = particles->emitters[emitter_index];
  if (mesh_index >= entry.emitter_meshes.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "particle emitter mesh index is out of range");
  }
  *out_block = entry.emitter_meshes[mesh_index];
  return RADICLE_STATUS_OK;
}

}  // extern "C"
