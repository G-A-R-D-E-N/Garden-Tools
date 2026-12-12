#pragma once

#include "fo4/nif/anim.hpp"
#include "fo4/nif/nif.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace fo4::nif {

struct ParticleObjectNet {
  std::string name;
  std::vector<std::int32_t> extra_data;
  std::int32_t controller{-1};
};

struct ParticleAvObject : ParticleObjectNet {
  std::uint32_t flags{0};
  Transform local;
  std::int32_t collision{-1};
};

struct ParticleSystem {
  std::uint32_t block{0};
  ParticleAvObject object;
  std::array<float, 4> bound{};
  std::int32_t skin{-1};
  std::int32_t shader_property{-1};
  std::int32_t alpha_property{-1};
  std::uint64_t vertex_desc{0};
  std::uint16_t far_begin{0};
  std::uint16_t far_end{0};
  std::uint16_t near_begin{0};
  std::uint16_t near_end{0};
  std::int32_t data{-1};
  bool world_space{false};
  std::vector<std::int32_t> modifiers;
};

struct ParticleSystemData {
  std::uint32_t block{0};
  std::int32_t group_id{0};
  std::uint16_t max_vertices{0};
  std::uint8_t keep_flags{0};
  std::uint8_t compress_flags{0};
  bool has_vertices{false};
  std::uint16_t data_flags{0};
  std::uint32_t material_crc{0};
  bool has_normals{false};
  std::array<float, 4> bound{};
  bool has_vertex_colors{false};
  std::uint16_t consistency_flags{0};
  std::int32_t additional_data{-1};
  bool has_radii{false};
  std::uint16_t active_count{0};
  bool has_sizes{false};
  bool has_rotations{false};
  bool has_rotation_angles{false};
  bool has_rotation_axes{false};
  bool has_texture_indices{false};
  std::vector<std::array<float, 4>> subtexture_offsets;
  float aspect_ratio{0.0f};
  std::uint16_t aspect_flags{0};
  float speed_to_aspect_aspect2{0.0f};
  float speed_to_aspect_speed1{0.0f};
  float speed_to_aspect_speed2{0.0f};
  bool has_rotation_speeds{false};
};

struct MasterParticleSystem {
  std::uint32_t block{0};
  ParticleAvObject object;
  std::vector<std::int32_t> children;
  std::uint16_t max_emitter_objects{0};
  std::vector<std::int32_t> particle_systems;
};

struct ParticleModifier {
  std::uint32_t block{0};
  std::string name;
  std::uint32_t order{0};
  std::int32_t target{-1};
  bool active{false};
};

struct AgeDeathModifier : ParticleModifier {
  bool spawn_on_death{false};
  std::int32_t spawn_modifier{-1};
};

struct SpawnModifier : ParticleModifier {
  std::uint16_t spawn_generations{0};
  float percentage_spawned{0.0f};
  std::uint16_t min_to_spawn{0};
  std::uint16_t max_to_spawn{0};
  float speed_variation{0.0f};
  float direction_variation{0.0f};
  float life_span{0.0f};
  float life_span_variation{0.0f};
};

struct PositionModifier : ParticleModifier {};

struct BoundUpdateModifier : ParticleModifier {
  std::uint16_t update_skip{0};
};

struct LodModifier : ParticleModifier {
  float begin_distance{0.0f};
  float end_distance{0.0f};
  float end_emit_scale{0.0f};
  float end_size{0.0f};
};

struct ColorModifier : ParticleModifier {
  std::int32_t data{-1};
};

struct SimpleColorModifier : ParticleModifier {
  float fade_in_percent{0.0f};
  float fade_out_percent{0.0f};
  float color1_end_percent{0.0f};
  float color1_start_percent{0.0f};
  float color2_end_percent{0.0f};
  float color2_start_percent{0.0f};
  std::array<std::array<float, 4>, 3> colors{};
};

struct ParticleEmitter : ParticleModifier {
  float speed{0.0f};
  float speed_variation{0.0f};
  float declination{0.0f};
  float declination_variation{0.0f};
  float planar_angle{0.0f};
  float planar_angle_variation{0.0f};
  std::array<float, 4> initial_color{};
  float initial_radius{0.0f};
  float radius_variation{0.0f};
  float life_span{0.0f};
  float life_span_variation{0.0f};
};

struct VolumeEmitter : ParticleEmitter {
  std::int32_t emitter_object{-1};
};

struct BoxEmitter : VolumeEmitter {
  float width{0.0f};
  float height{0.0f};
  float depth{0.0f};
};

struct CylinderEmitter : VolumeEmitter {
  float radius{0.0f};
  float height{0.0f};
};

struct SphereEmitter : VolumeEmitter {
  float radius{0.0f};
};

struct MeshEmitter : ParticleEmitter {
  std::vector<std::int32_t> emitter_meshes;
  std::uint32_t initial_velocity_type{0};
  std::uint32_t emission_type{0};
  std::array<float, 3> emission_axis{};
};

struct GravityModifier : ParticleModifier {
  std::int32_t gravity_object{-1};
  std::array<float, 3> axis{};
  float decay{0.0f};
  float strength{0.0f};
  std::uint32_t force_type{0};
  float turbulence{0.0f};
  float turbulence_scale{0.0f};
  bool world_aligned{false};
};

struct DragModifier : ParticleModifier {
  std::int32_t drag_object{-1};
  std::array<float, 3> axis{};
  float percentage{0.0f};
  float range{0.0f};
  float range_falloff{0.0f};
};

struct RotationModifier : ParticleModifier {
  float speed{0.0f};
  float speed_variation{0.0f};
  float angle{0.0f};
  float angle_variation{0.0f};
  bool random_speed_sign{false};
  bool random_axis{false};
  std::array<float, 3> axis{};
};

struct ScaleModifier : ParticleModifier {
  std::vector<float> scales;
};

struct BombModifier : ParticleModifier {
  std::int32_t bomb_object{-1};
  std::array<float, 3> axis{};
  float decay{0.0f};
  float delta_v{0.0f};
  std::uint32_t decay_type{0};
  std::uint32_t symmetry_type{0};
};

struct InheritVelocityModifier : ParticleModifier {
  std::int32_t inherit_object{-1};
  float chance{0.0f};
  float multiplier{0.0f};
  float variation{0.0f};
};

struct SubTexModifier : ParticleModifier {
  float start_frame{0.0f};
  float start_frame_fudge{0.0f};
  float end_frame{0.0f};
  float loop_start_frame{0.0f};
  float loop_start_frame_fudge{0.0f};
  float frame_count{0.0f};
  float frame_count_fudge{0.0f};
};

struct WindModifier : ParticleModifier {
  float strength{0.0f};
};

struct ParentVelocityModifier : ParticleModifier {
  float damping{0.0f};
};

struct RecycleBoundModifier : ParticleModifier {
  std::array<float, 3> bound_offset{};
  std::array<float, 3> bound_extent{};
  std::int32_t bound_object{-1};
};

struct MeshUpdateModifier : ParticleModifier {
  std::vector<std::int32_t> meshes;
};

struct HavokUpdateModifier : ParticleModifier {
  std::vector<std::int32_t> nodes;
  std::int32_t modifier{-1};
};

struct StripUpdateModifier : ParticleModifier {
  float update_delta_time{0.0f};
};

struct ColliderManager : ParticleModifier {
  std::int32_t collider{-1};
};

struct ParticleCollider {
  std::uint32_t block{0};
  float bounce{0.0f};
  bool spawn_on_collide{false};
  bool die_on_collide{false};
  std::int32_t spawn_modifier{-1};
  std::int32_t manager{-1};
  std::int32_t next_collider{-1};
  std::int32_t collider_object{-1};
};

struct PlanarCollider : ParticleCollider {
  float width{0.0f};
  float height{0.0f};
  std::array<float, 3> x_axis{};
  std::array<float, 3> y_axis{};
};

struct SphericalCollider : ParticleCollider {
  float radius{0.0f};
};

struct ParticleController {
  std::uint32_t block{0};
  std::int32_t next_controller{-1};
  std::uint16_t flags{0};
  float frequency{0.0f};
  float phase{0.0f};
  float start_time{0.0f};
  float stop_time{0.0f};
  std::int32_t target{-1};
};

struct ParticleModifierController : ParticleController {
  std::int32_t interpolator{-1};
  std::string modifier_name;
};

struct ParticleEmitterController : ParticleModifierController {
  std::int32_t visibility_interpolator{-1};
};

struct MultiTargetEmitterController : ParticleEmitterController {
  std::uint16_t max_emitters{0};
  std::int32_t master_particle_system{-1};
};

struct ParticleBoolKey {
  float time{0.0f};
  bool value{false};
};

struct ParticleBoolTrack {
  bool pose{false};
  std::int32_t data{-1};
  std::uint32_t interpolation{0};
  std::vector<ParticleBoolKey> keys;
};

struct ParticleTracks {
  std::optional<ValueKeys> value;
  std::optional<ParticleBoolTrack> active;
};

using ParticleBlock = std::variant<ParticleSystem, ParticleSystemData, MasterParticleSystem, AgeDeathModifier,
                                   SpawnModifier, PositionModifier, BoundUpdateModifier, LodModifier, ColorModifier,
                                   SimpleColorModifier, BoxEmitter, CylinderEmitter, SphereEmitter, MeshEmitter,
                                   ParticleController, ParticleModifierController, ParticleEmitterController,
                                   MultiTargetEmitterController, GravityModifier, DragModifier, RotationModifier,
                                   ScaleModifier, BombModifier, InheritVelocityModifier, SubTexModifier, WindModifier,
                                   ParentVelocityModifier, RecycleBoundModifier, MeshUpdateModifier,
                                   HavokUpdateModifier, StripUpdateModifier, ColliderManager, PlanarCollider,
                                   SphericalCollider>;

bool is_particle_block_type(std::string_view type) noexcept;
ParticleBlock read_particle_block(const NifFile& nif, std::uint32_t block);
std::vector<ParticleBlock> read_particle_blocks(const NifFile& nif);
ParticleTracks read_particle_tracks(const NifFile& nif, std::uint32_t controller);

}
