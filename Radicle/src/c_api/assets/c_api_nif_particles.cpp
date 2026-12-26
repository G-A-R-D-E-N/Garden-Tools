#include "fo4/c_api_nif_particles.h"
#include "fo4/c_api_collision_names.h"

#include "../core/c_api_env_internal.hpp"

#include "fo4/nif/nif.hpp"
#include "fo4/nif/anim.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include "fo4/schema/scalar.hpp"

#include <algorithm>
#include <cstring>
#include <type_traits>
#include <variant>
#include <charconv>
#include <map>
#include <set>

// --- c_api_nif_particles.cpp ---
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
  if (!bytes || size == 0 || !out_particles) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and out_particles are required");
  return guard_exceptions("unknown exception while reading NIF particles", [&] {
    const auto file = nif::read_nif(radicle_c_detail::as_bytes(bytes, size));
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

radicle_status radicle_nif_particles_block(const radicle_nif_particles* particles,  size_t index, 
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

radicle_status radicle_nif_particles_field(const radicle_nif_particles* particles,  size_t index,  size_t field_index, 
    radicle_nif_particle_field* out_field) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* parsed = find(particles, index, status);
  if (!parsed)
    return status;
  if (!out_field)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_field is required");
  if (field_index >= parsed->fields.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "particle field index is out of range");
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

radicle_status radicle_nif_particles_emitter(const radicle_nif_particles* particles,  size_t emitter_index, 
    radicle_nif_particle_emitter_info* out_info) {
  clear_error();
  if (!particles)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "particles is required");
  if (!out_info)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info is required");
  if (emitter_index >= particles->emitters.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "particle emitter index is out of range");
  const auto& entry = particles->emitters[emitter_index];
  *out_info = entry.info;
  out_info->name = entry.name.c_str();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_nif_particles_emitter_mesh(const radicle_nif_particles* particles,  size_t emitter_index, 
    size_t mesh_index,  int32_t* out_block) {
  clear_error();
  if (!particles)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "particles is required");
  if (!out_block)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_block is required");
  if (emitter_index >= particles->emitters.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "particle emitter index is out of range");
  const auto& entry = particles->emitters[emitter_index];
  if (mesh_index >= entry.emitter_meshes.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "particle emitter mesh index is out of range");
  }
  *out_block = entry.emitter_meshes[mesh_index];
  return RADICLE_STATUS_OK;
}

}  // extern "C"

// --- c_api_collision_names.cpp ---
struct radicle_collision_names {
  std::vector<std::string> layers;
  std::vector<std::uint8_t> layer_present;
  std::vector<std::uint32_t> layer_flags;
  std::vector<std::uint8_t> collides_with_nothing;
  std::vector<std::vector<std::uint32_t>> collides_with;
  std::vector<std::pair<std::uint32_t, std::string>> materials;
  std::vector<float> material_buoyancy;
  std::vector<std::uint32_t> material_flags;
  std::vector<std::uint32_t> material_parent_form_id;
  std::vector<std::uint32_t> material_havok_impact_dataset_form_id;
};

using namespace radicle_c_env_detail;

namespace {

constexpr std::uint32_t k_layer_limit = 256;

std::optional<std::string> scalar_text(const radicle_env& env, const fo4::env::RecordRef& ref, std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(ref.record->header.signature, path);
  if (!field) return std::nullopt;
  try {
    return fo4::record_scalar_text(env.value.plugin(ref.plugin), *ref.record, *field, 0);
  } catch (const fo4::schema::ScalarError&) {
    return std::nullopt;
  }
}

struct CollectedCollides {
  std::vector<std::uint8_t> nothing;
  std::vector<std::vector<std::uint32_t>> lists;
};

struct CollectedLayers {
  std::vector<std::string> names;
  std::vector<std::uint8_t> present;
  std::vector<std::uint32_t> flags;
  std::vector<std::uint8_t> collides_with_nothing;
  std::vector<std::vector<std::uint32_t>> collides_with;
};

std::uint32_t read_u32_subrecord(const fo4::env::RecordRef& ref, fo4::Signature sig) {
  if (ref.record == nullptr) return 0U;
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature != sig || sub.data.size() < 4) continue;
    const auto* bytes = reinterpret_cast<const unsigned char*>(sub.data.data());
    return static_cast<std::uint32_t>(bytes[0]) |
           (static_cast<std::uint32_t>(bytes[1]) << 8) |
           (static_cast<std::uint32_t>(bytes[2]) << 16) |
           (static_cast<std::uint32_t>(bytes[3]) << 24);
  }
  return 0U;
}

CollectedCollides collect_collides_with(const radicle_env& env,
                                        const std::map<std::uint32_t, const fo4::env::RecordRef*>& refs,
                                        std::size_t count) {
  CollectedCollides out{std::vector<std::uint8_t>(count, 0), std::vector<std::vector<std::uint32_t>>(count)};
  const auto descriptor = fo4::schema::formlink_list_descriptor(fo4::Signature::from_string("COLL"), "COLL\\CollidesWith");
  if (!descriptor) return out;
  std::unordered_map<const fo4::Record*, std::uint32_t> index_of;
  for (const auto& [index, ref] : refs) index_of[ref->record] = index;
  std::set<std::uint32_t> empty;
  std::set<std::uint32_t> listed;
  for (const auto& [index, ref] : refs) {
    std::vector<fo4::FormKey> values;
    try {
      auto read = fo4::schema::record_formlink_list_values(env.value.plugin(ref->plugin), ref->record->form_key, *descriptor);
      if (!read) continue;
      values = std::move(*read);
    } catch (const fo4::schema::FormLinkListError&) {
      continue;
    }
    if (values.empty()) empty.insert(index);
    std::set<std::uint32_t> targets;
    for (const auto& key : values) {
      const auto* target = env.value.winner(key);
      if (!target) continue;
      const auto found = index_of.find(target->record);
      if (found == index_of.end()) continue;
      listed.insert(found->second);
      targets.insert(found->second);
    }
    if (index < count) out.lists[index].assign(targets.begin(), targets.end());
  }
  for (const auto index : empty) {
    if (index < count && !listed.contains(index)) out.nothing[index] = 1;
  }
  return out;
}

CollectedLayers collect_layers(const radicle_env& env) {
  std::map<std::uint32_t, std::string> named;
  std::map<std::uint32_t, const fo4::env::RecordRef*> refs;
  for (const auto* ref : env.value.winners_of(fo4::Signature::from_string("COLL"))) {
    const auto index_text = scalar_text(env, *ref, "COLL\\Index");
    const auto name = scalar_text(env, *ref, "COLL\\Name");
    if (!index_text || !name) continue;
    std::uint32_t index = 0;
    const auto parsed = std::from_chars(index_text->data(), index_text->data() + index_text->size(), index);
    if (parsed.ec != std::errc{} || index >= k_layer_limit) continue;
    named[index] = *name;
    refs[index] = ref;
  }
  if (named.empty()) return {};
  std::vector<fo4::nif::HavokLayerRow> rows;
  const auto count = named.rbegin()->first + 1;
  rows.reserve(count);
  std::vector<std::uint8_t> present(count, 0);
  std::vector<std::uint32_t> flags(count, 0);
  const auto gnam = fo4::Signature::from_string("GNAM");
  for (std::uint32_t index = 0; index < count; ++index) {
    const auto found = named.find(index);
    const std::string row_name = found == named.end() ? std::string{} : found->second;
    rows.push_back({index, row_name});
    if (const auto ref_it = refs.find(index); ref_it != refs.end() && !row_name.empty()) {
      present[index] = 1;
      flags[index] = read_u32_subrecord(*ref_it->second, gnam);
    }
  }
  auto collides = collect_collides_with(env, refs, count);
  return {fo4::nif::build_havok_layer_names(rows), std::move(present), std::move(flags),
          std::move(collides.nothing), std::move(collides.lists)};
}

struct MaterialRow {
  std::string name;
  float buoyancy{0.0F};
  std::uint32_t flags{0};
  std::uint32_t parent_form_id{0};
  std::uint32_t havok_impact_dataset_form_id{0};
};

float read_material_buoyancy(const fo4::env::RecordRef& ref) {
  if (ref.record == nullptr) return 0.0F;
  const auto bnam = fo4::Signature::from_string("BNAM");
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature != bnam || sub.data.size() < 4) continue;
    const auto* bytes = reinterpret_cast<const unsigned char*>(sub.data.data());
    const std::uint32_t bits = static_cast<std::uint32_t>(bytes[0]) |
                               (static_cast<std::uint32_t>(bytes[1]) << 8) |
                               (static_cast<std::uint32_t>(bytes[2]) << 16) |
                               (static_cast<std::uint32_t>(bytes[3]) << 24);
    float value = 0.0F;
    std::memcpy(&value, &bits, 4);
    return value;
  }
  return 0.0F;
}

std::map<std::uint32_t, MaterialRow> collect_materials(const radicle_env& env) {
  std::map<std::uint32_t, MaterialRow> materials;
  const auto fnam = fo4::Signature::from_string("FNAM");
  const auto pnam = fo4::Signature::from_string("PNAM");
  const auto hnam = fo4::Signature::from_string("HNAM");
  for (const auto* ref : env.value.winners_of(fo4::Signature::from_string("MATT"))) {
    const auto meta = env.value.metadata(*ref);
    if (!meta.editor_id || meta.editor_id->empty()) continue;
    materials[fo4::nif::havok_material_crc(*meta.editor_id)] = {
        fo4::text::windows1252_to_utf8(*meta.editor_id),
        read_material_buoyancy(*ref),
        read_u32_subrecord(*ref, fnam),
        read_u32_subrecord(*ref, pnam),
        read_u32_subrecord(*ref, hnam)};
  }
  return materials;
}

}

extern "C" {

radicle_status radicle_collision_names_build(const radicle_env* env, radicle_collision_names** out_names) {
  clear_error();
  if (out_names) *out_names = nullptr;
  if (!env || !out_names) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_names are required");
  return guard_exceptions("unknown exception while building collision names", [&] {
    auto handle = std::make_unique<radicle_collision_names>();
    auto layers = collect_layers(*env);
    handle->layers = std::move(layers.names);
    handle->layer_present = std::move(layers.present);
    handle->layer_flags = std::move(layers.flags);
    handle->collides_with_nothing = std::move(layers.collides_with_nothing);
    handle->collides_with = std::move(layers.collides_with);
    const auto materials = collect_materials(*env);
    handle->materials.reserve(materials.size());
    handle->material_buoyancy.reserve(materials.size());
    handle->material_flags.reserve(materials.size());
    handle->material_parent_form_id.reserve(materials.size());
    handle->material_havok_impact_dataset_form_id.reserve(materials.size());
    for (const auto& [id, row] : materials) {
      handle->materials.emplace_back(id, row.name);
      handle->material_buoyancy.push_back(row.buoyancy);
      handle->material_flags.push_back(row.flags);
      handle->material_parent_form_id.push_back(row.parent_form_id);
      handle->material_havok_impact_dataset_form_id.push_back(row.havok_impact_dataset_form_id);
    }
    *out_names = handle.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_collision_names_destroy(radicle_collision_names* names) {
  clear_error();
  delete names;
}

radicle_status radicle_collision_names_layer(const radicle_collision_names* names,  std::uint32_t layer, 
    const char** out_name) {
  clear_error();
  if (out_name) *out_name = nullptr;
  if (!names || !out_name) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "names and out_name are required");
  if (layer < names->layers.size() && !names->layers[layer].empty()) *out_name = names->layers[layer].c_str();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_collision_names_layer_collides_with_nothing(const radicle_collision_names* names, 
    std::uint32_t layer,  int32_t* out_flag) {
  clear_error();
  if (out_flag) *out_flag = 0;
  if (!names || !out_flag) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "names and out_flag are required");
  if (layer < names->collides_with_nothing.size()) *out_flag = names->collides_with_nothing[layer] ? 1 : 0;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_collision_names_layer_collides_with(const radicle_collision_names* names,  std::uint32_t layer, 
    const std::uint32_t** out_layers,  size_t* out_count) {
  clear_error();
  radicle_c_detail::zero_outs(out_layers, out_count);
  if (!names || !out_layers || !out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "names, out_layers and out_count are required");
  if (layer < names->collides_with.size() && !names->collides_with[layer].empty()) {
    *out_layers = names->collides_with[layer].data();
    *out_count = names->collides_with[layer].size();
  }
  return RADICLE_STATUS_OK;
}

radicle_status radicle_collision_names_material(const radicle_collision_names* names,  std::uint32_t material, 
    const char** out_name) {
  clear_error();
  if (out_name) *out_name = nullptr;
  if (!names || !out_name) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "names and out_name are required");
  const auto found = std::lower_bound(names->materials.begin(), names->materials.end(), material,
      [](const auto& row, std::uint32_t id) { return row.first < id; });
  if (found != names->materials.end() && found->first == material) *out_name = found->second.c_str();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_collision_names_material_at(const radicle_collision_names* names, size_t index,
    std::uint32_t* out_id, const char** out_name) {
  clear_error();
  radicle_c_detail::zero_outs(out_id, out_name);
  if (!names || !out_id || !out_name) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "names, out_id and out_name are required");
  return guard_exceptions("unknown exception while reading collision material", [&] {
    if (index < names->materials.size()) {
      *out_id = names->materials[index].first;
      *out_name = names->materials[index].second.c_str();
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_collision_names_material_buoyancy(const radicle_collision_names* names, std::uint32_t material,
    float* out_buoyancy, int32_t* out_found) {
  clear_error();
  radicle_c_detail::zero_outs(out_buoyancy, out_found);
  if (!names || !out_buoyancy || !out_found) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "names, out_buoyancy and out_found are required");
  }
  return guard_exceptions("unknown exception while reading collision material buoyancy", [&] {
    const auto found = std::lower_bound(names->materials.begin(), names->materials.end(), material,
        [](const auto& row, std::uint32_t id) { return row.first < id; });
    if (found != names->materials.end() && found->first == material) {
      const auto index = static_cast<size_t>(found - names->materials.begin());
      *out_buoyancy = names->material_buoyancy[index];
      *out_found = 1;
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_collision_names_layer_flags(const radicle_collision_names* names, std::uint32_t layer,
    std::uint32_t* out_flags, int32_t* out_found) {
  clear_error();
  radicle_c_detail::zero_outs(out_flags, out_found);
  if (!names || !out_flags || !out_found) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "names, out_flags and out_found are required");
  }
  return guard_exceptions("unknown exception while reading collision layer flags", [&] {
    if (layer < names->layer_present.size() && names->layer_present[layer]) {
      *out_flags = names->layer_flags[layer];
      *out_found = 1;
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_collision_names_material_flags(const radicle_collision_names* names, std::uint32_t material,
    std::uint32_t* out_flags, int32_t* out_found) {
  clear_error();
  radicle_c_detail::zero_outs(out_flags, out_found);
  if (!names || !out_flags || !out_found) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "names, out_flags and out_found are required");
  }
  return guard_exceptions("unknown exception while reading collision material flags", [&] {
    const auto found = std::lower_bound(names->materials.begin(), names->materials.end(), material,
        [](const auto& row, std::uint32_t id) { return row.first < id; });
    if (found != names->materials.end() && found->first == material) {
      const auto index = static_cast<size_t>(found - names->materials.begin());
      *out_flags = names->material_flags[index];
      *out_found = 1;
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_collision_names_material_parent_form_id(const radicle_collision_names* names,
    std::uint32_t material, std::uint32_t* out_form_id, int32_t* out_found) {
  clear_error();
  radicle_c_detail::zero_outs(out_form_id, out_found);
  if (!names || !out_form_id || !out_found) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "names, out_form_id and out_found are required");
  }
  return guard_exceptions("unknown exception while reading collision material parent form id", [&] {
    const auto found = std::lower_bound(names->materials.begin(), names->materials.end(), material,
        [](const auto& row, std::uint32_t id) { return row.first < id; });
    if (found != names->materials.end() && found->first == material) {
      const auto index = static_cast<size_t>(found - names->materials.begin());
      *out_form_id = names->material_parent_form_id[index];
      *out_found = 1;
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_collision_names_material_havok_impact_dataset_form_id(const radicle_collision_names* names,
    std::uint32_t material, std::uint32_t* out_form_id, int32_t* out_found) {
  clear_error();
  radicle_c_detail::zero_outs(out_form_id, out_found);
  if (!names || !out_form_id || !out_found) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "names, out_form_id and out_found are required");
  }
  return guard_exceptions("unknown exception while reading collision material impact dataset form id", [&] {
    const auto found = std::lower_bound(names->materials.begin(), names->materials.end(), material,
        [](const auto& row, std::uint32_t id) { return row.first < id; });
    if (found != names->materials.end() && found->first == material) {
      const auto index = static_cast<size_t>(found - names->materials.begin());
      *out_form_id = names->material_havok_impact_dataset_form_id[index];
      *out_found = 1;
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_collision_names_counts(const radicle_collision_names* names,  size_t* out_layers, 
    size_t* out_materials) {
  clear_error();
  if (!names || !out_layers || !out_materials)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "names, out_layers and out_materials are required");
  *out_layers = names->layers.size();
  *out_materials = names->materials.size();
  return RADICLE_STATUS_OK;
}

}
