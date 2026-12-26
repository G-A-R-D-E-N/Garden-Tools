#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "fo4/nif/nif.hpp"

namespace fo4::nif {

// Invariant: KeyType values are nif.xml KeyType (1 linear, 2 quadratic, 3 TBC, 4 XYZ-rot, 5 const).
enum class AnimKeyType : std::uint32_t {
  Linear = 1,
  Quadratic = 2,
  Tbc = 3,
  XyzRot = 4,
  Const = 5,
};

// Invariant: CycleType values are nif.xml CycleType (0 loop, 1 reverse, 2 clamp).
enum class AnimCycleType : std::uint32_t {
  Loop = 0,
  Reverse = 1,
  Clamp = 2,
};

// Invariant: forward and backward are filled only for quadratic keys and tbc (tension, continuity, bias in file order) only for TBC keys.
struct AnimKeyVec3 {
  float time{0.0f};
  float value[3]{};
  float forward[3]{};
  float backward[3]{};
  float tbc[3]{};
};

struct AnimKeyFloat {
  float time{0.0f};
  float value{0.0f};
  float forward{0.0f};
  float backward{0.0f};
  float tbc[3]{};
};

struct AnimKeyQuat {
  float time{0.0f};
  float value[4]{1.0f, 0.0f, 0.0f, 0.0f};
};

struct AnimControlledBlock {
  std::string node_name;
  std::string property_type;
  std::string controller_type;
  std::string controller_id;
  std::string interpolator_id;
  std::int32_t interpolator_ref{-1};
  std::int32_t controller_ref{-1};
  std::uint8_t priority{0};
};

struct AnimSequence {
  std::uint32_t block{0};
  std::string name;
  float weight{1.0f};
  std::int32_t text_keys_ref{-1};
  AnimCycleType cycle{AnimCycleType::Clamp};
  float frequency{1.0f};
  float start_time{0.0f};
  float stop_time{0.0f};
  std::int32_t manager_ref{-1};
  std::string accum_root_name;
  std::vector<std::int32_t> anim_note_refs;
  std::vector<AnimControlledBlock> controlled;
};

struct AnimManager {
  std::uint32_t block{0};
  bool cumulative{false};
  std::vector<std::uint32_t> sequences;
  std::int32_t object_palette_ref{-1};
};

struct AnimTextKey {
  float time{0.0f};
  std::string text;
};

struct AnimBehaviourGraph {
  std::uint32_t block{0};
  std::string graph_file;
  bool controls_base_skeleton{false};
};

struct AnimTransformPose {
  float translation[3]{};
  float rotation[4]{1.0f, 0.0f, 0.0f, 0.0f};
  float scale{1.0f};
};

struct AnimNodePose {
  std::string node_name;
  AnimTransformPose pose;
};

struct TransformKeys {
  AnimKeyType rotation_type{AnimKeyType::Linear};
  std::vector<AnimKeyQuat> rotation_quat;
  std::vector<AnimKeyFloat> rotation_x;
  std::vector<AnimKeyFloat> rotation_y;
  std::vector<AnimKeyFloat> rotation_z;
  AnimKeyType translation_type{AnimKeyType::Linear};
  std::vector<AnimKeyVec3> translation;
  AnimKeyType scale_type{AnimKeyType::Linear};
  std::vector<AnimKeyFloat> scale;
  AnimTransformPose pose{};
  bool has_data{false};
};

struct AnimValueKey {
  float time{0.0f};
  float value[3]{};
  float forward[3]{};
  float backward[3]{};
  float tbc[3]{};
};

// Invariant: components is 1 for NiFloatInterpolator and 3 for NiPoint3Interpolator; a float key fills value[0] only.
// Invariant: interpolation is the nif.xml KeyType word, 0 when there are no keys; forward, backward and tbc stay zero unless that type carries them.
struct ValueKeys {
  std::uint32_t components{0};
  std::uint32_t interpolation{0};
  std::int32_t data_ref{-1};
  float pose[3]{};
  std::vector<AnimValueKey> keys;
};

// Requires FO4 20.2.0.7 NIF; throws parse_error when a block layout does not match nif.xml.
std::vector<AnimManager> read_anim_managers(const NifFile& nif);
// Invariant: -1 unless the block is a BSEffectShaderProperty or BSLightingShaderProperty float or color controller.
std::int32_t read_controlled_variable(const NifFile& nif, std::int32_t controller_ref);
// Requires FO4 20.2.0.7 NIF; throws parse_error when a block layout does not match nif.xml.
std::vector<AnimSequence> read_anim_sequences(const NifFile& nif);
// Requires a NiTextKeyExtraData block; throws parse_error for any other block.
std::vector<AnimTextKey> read_text_keys(const NifFile& nif, std::uint32_t block);
// Requires a BSBehaviorGraphExtraData block; throws parse_error for any other block.
AnimBehaviourGraph read_behaviour_graph(const NifFile& nif, std::uint32_t block);
// Requires a NiTransformInterpolator or NiFloatInterpolator block with its data block present.
TransformKeys read_transform_keys(const NifFile& nif, std::uint32_t interpolator);
// Requires a NiFloatInterpolator or NiPoint3Interpolator block; its data block must be NiFloatData or NiPosData when present.
ValueKeys read_value_keys(const NifFile& nif, std::uint32_t interpolator);
// Requires a NiControllerSequence block; samples every controlled block that resolves to transform keys.
std::vector<AnimNodePose> evaluate_sequence(const NifFile& nif, std::uint32_t sequence_block, float time);

}  // namespace fo4::nif

namespace fo4::nif {

// Invariant: controller key layouts follow nif.xml KeyGroup order.
// Invariant: quaternion keys follow Num Rotation Keys inline, sharing one layout with anim.hpp readers.
// Invariant: tangent bytes are preserved verbatim here; only anim_keys.cpp decodes them, for sampling.
// Invariant: a plain key is the value, plus forward and backward tangents (quadratic) or 12 TBC bytes (TBC).
// Invariant: a quaternion key never has tangents: 16 bytes, or 28 with its TBC tail.
// Invariant: a text key value is the 4-byte header string-table index (NifFile::strings), never inline text.
// Invariant: exactly one rotation representation is set per block.
inline constexpr std::uint32_t k_key_linear = 1;
inline constexpr std::uint32_t k_key_quadratic = 2;
inline constexpr std::uint32_t k_key_tbc = 3;
inline constexpr std::uint32_t k_key_xyz = 4;
inline constexpr std::uint32_t k_key_const = 5;

struct KeyRecord {
  float time{0.0f};
  // Invariant: the raw value bytes for this key, exactly as stored.
  // Invariant: times are decoded for ordering; values are never interpreted.
  std::vector<std::byte> value;
};

struct KeyChannel {
  // Invariant: 0 means the group is empty; otherwise a KeyType word (1-5).
  std::uint32_t interpolation{0};
  std::vector<KeyRecord> keys;
};

struct NifKeys {
  std::string block_type;  // Invariant: exactly one rotation representation is set.
  // Invariant: quaternions cover types 1, 2, 3 and 5; the XYZ trio covers type 4.
  std::uint32_t rotation_type{0};
  KeyChannel rotation_quat;
  std::array<KeyChannel, 3> rotation_xyz;
  KeyChannel translations;
  KeyChannel scales;
  // Invariant: only one scalar channel below is set, matching the block type.
  KeyChannel data;
};

NifKeys read_controller_keys(const NifFile& nif, std::uint32_t block);

// Constraint: the replacement keeps the block type and every channel layout.
// Constraint: value sizes must match the read shape exactly.
// Constraint: times must be finite and non-decreasing.
// Constraint: text values must be string-table indices the file already holds (or -1).
// Invariant: a text block keeps its own name reference.
// Invariant: interpolator and controller links are untouched.
std::vector<std::byte> write_controller_keys(const NifFile& nif, std::uint32_t block, const NifKeys& keys);

// Constraint: a quadratic value is value, forward, backward (a quaternion has no tangents); TBC appends three numbers.
struct FloatKey {
  float time{0.0f};
  std::vector<float> value;
};

struct FloatKeyChannel {
  std::string name;
  std::uint32_t interpolation{0};
  std::size_t components{1};
  std::vector<FloatKey> keys;
};

// Invariant: lists only channels that hold keys, under the names replace_key_channel accepts.
std::vector<FloatKeyChannel> read_key_channels(const NifFile& nif, std::uint32_t block);
// Constraint: replaces one whole channel of a float key block; keys must not be empty.
std::vector<std::byte> replace_key_channel(const NifFile& nif, std::uint32_t block, std::string_view channel,
                                           std::optional<std::uint32_t> interpolation, std::span<const FloatKey> keys);

}  // namespace fo4::nif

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
