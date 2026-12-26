#pragma once

#include "fo4/forms/typed_record_common.hpp"

#include <array>
#include <variant>
#include <vector>

namespace fo4::forms {
struct PackIn {
  std::string editor_id;
  std::optional<RecordBounds> bounds;
  std::optional<std::string> filter;
  std::optional<FormKey> cell;
  std::optional<std::uint32_t> version;
};

struct DualCastData {
  std::string editor_id;
  std::optional<RecordBounds> bounds;
  FormKey projectile;
  FormKey explosion;
  FormKey effect_shader;
  FormKey hit_effect_art;
  FormKey impact_data_set;
  std::uint32_t inherit_scale{0};
};

struct SoundKeywordSound {
  std::uint32_t reverb_class{0};
  FormKey descriptor;

  friend bool operator==(const SoundKeywordSound&, const SoundKeywordSound&) = default;
};

struct SoundKeywordMapping {
  std::string editor_id;
  std::optional<FormKey> primary_descriptor;
  std::optional<FormKey> exterior_tail;
  std::optional<FormKey> vats_descriptor;
  std::optional<float> vats_threshold;
  std::vector<FormKey> keywords;
  std::vector<SoundKeywordSound> sounds;
};

struct CollisionLayer {
  std::string editor_id;
  std::optional<schema::LocalizedString> description;
  std::uint32_t index{0};
  std::array<std::uint8_t, 4> debug_color{};
  std::uint32_t flags{0};
  std::string name;
  std::uint32_t interactables_count{0};
  std::optional<std::vector<FormKey>> collides_with;
};

struct AnimChangeThresholds {
  float directional{0.0F};
  float movement_speed{0.0F};
  float rotation_speed{0.0F};

  friend bool operator==(const AnimChangeThresholds&, const AnimChangeThresholds&) = default;
};

enum class MovementLayout : std::uint8_t { legacy_40, legacy_44, legacy_68, current_112 };

struct MovementSpeed {
  float standing{0.0F};
  float walk{0.0F};
  float run{0.0F};
  float sprint{0.0F};

  friend bool operator==(const MovementSpeed&, const MovementSpeed&) = default;
};

struct MovementSpeeds {
  MovementLayout layout{MovementLayout::current_112};
  MovementSpeed left;
  MovementSpeed right;
  MovementSpeed forward;
  MovementSpeed back;
  MovementSpeed pitch;
  MovementSpeed roll;
  MovementSpeed yaw;
  std::array<float, 3> unknown_angles{};

  friend bool operator==(const MovementSpeeds&, const MovementSpeeds&) = default;
};

struct MovementType {
  std::string editor_id;
  std::optional<std::string> name;
  std::optional<MovementSpeeds> speeds;
  std::optional<AnimChangeThresholds> anim_change_thresholds;
  std::optional<float> float_height;
  std::optional<float> flight_angle_gain;
};

struct ClassRecord {
  std::string editor_id;
  std::optional<schema::LocalizedString> full_name;
  std::optional<schema::LocalizedString> description;
  std::optional<std::string> icon;
  std::optional<std::vector<ObjectProperty>> properties;
  std::array<std::uint8_t, 4> unknown{};
  float bleedout_default{0.0F};
};

struct AssociationType {
  std::string editor_id;
  std::optional<std::string> male_parent_title;
  std::optional<std::string> female_parent_title;
  std::optional<std::string> male_child_title;
  std::optional<std::string> female_child_title;
  std::uint32_t flags{0};
};

PackIn decode_pack_in(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_pack_in(const Plugin& plugin, const PackIn& value);

DualCastData decode_dual_cast_data(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_dual_cast_data(const Plugin& plugin, const DualCastData& value);

SoundKeywordMapping decode_sound_keyword_mapping(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_sound_keyword_mapping(const Plugin& plugin, const SoundKeywordMapping& value);

CollisionLayer decode_collision_layer(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_collision_layer(const Plugin& plugin, const CollisionLayer& value);

struct PluginCollisionLayer {
  std::uint32_t index{0};
  std::string name;

  friend bool operator==(const PluginCollisionLayer&, const PluginCollisionLayer&) = default;
};

std::vector<PluginCollisionLayer> collect_plugin_collision_layers(const Plugin& plugin);

MovementType decode_movement_type(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_movement_type(const Plugin& plugin, const MovementType& value);

ClassRecord decode_class(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_class(const Plugin& plugin, const ClassRecord& value);

AssociationType decode_association_type(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_association_type(const Plugin& plugin, const AssociationType& value);

struct MoveableStatic {
  std::string editor_id;
  std::optional<RawBytes> script_data;
  std::optional<RecordBounds> bounds;
  std::optional<FormKey> preview_transform;
  std::optional<schema::LocalizedString> full_name;
  std::optional<ModelBlock> model;
  std::optional<Destructible> destructible;
  std::optional<std::vector<FormKey>> keywords;
  std::optional<std::vector<ObjectProperty>> properties;
  std::uint8_t on_local_map{1};
  std::optional<FormKey> looping_sound;
};

struct TalkingActivator {
  std::string editor_id;
  std::optional<RawBytes> script_data;
  std::optional<RecordBounds> bounds;
  std::optional<schema::LocalizedString> full_name;
  std::optional<ModelBlock> model;
  std::optional<Destructible> destructible;
  std::optional<std::vector<FormKey>> keywords;
  RawBytes unknown_pnam;
  std::optional<FormKey> looping_sound;
  RawBytes unknown_fnam;
  std::optional<FormKey> voice_type;
};

MoveableStatic decode_moveable_static(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_moveable_static(const Plugin& plugin, const MoveableStatic& value);

TalkingActivator decode_talking_activator(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_talking_activator(const Plugin& plugin, const TalkingActivator& value);

struct ObstacleEntry {
  std::uint32_t index{0};
  std::vector<RawBytes> data;
  RawBytes interval;

  friend bool operator==(const ObstacleEntry&, const ObstacleEntry&) = default;
};

struct ObstacleGroup {
  std::vector<ObstacleEntry> entries;
  std::optional<std::string> model;

  friend bool operator==(const ObstacleGroup&, const ObstacleGroup&) = default;
};

struct NavmeshObstacleManager {
  std::string editor_id;
  std::vector<ObstacleGroup> groups;
};

struct VisibleObject {
  FormKey object;
  std::array<float, 6> bounds{};
};

struct ObjectVisibilityManager {
  std::string editor_id;
  std::vector<VisibleObject> objects;
};

NavmeshObstacleManager decode_navmesh_obstacle_manager(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_navmesh_obstacle_manager(const Plugin& plugin, const NavmeshObstacleManager& value);

ObjectVisibilityManager decode_object_visibility_manager(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_object_visibility_manager(const Plugin& plugin, const ObjectVisibilityManager& value);

struct ActionRecord {
  std::string editor_id;
  std::optional<std::array<std::uint8_t, 4>> color;
  std::optional<std::string> notes;
  std::optional<std::uint32_t> type;
  std::optional<FormKey> attraction_rule;
  std::optional<schema::LocalizedString> full_name;
};

struct LocationReferenceType {
  std::string editor_id;
  std::optional<std::array<std::uint8_t, 4>> color;
  std::optional<std::uint32_t> type;
};

struct AimModelData {
  float cone_min_angle{0.0F};
  float cone_max_angle{0.0F};
  float cone_increase_per_shot{0.0F};
  float cone_decrease_per_second{0.0F};
  std::uint32_t cone_decrease_delay_ms{0};
  float cone_sneak_mult{0.0F};
  float recoil_diminish_spring_force{0.0F};
  float recoil_diminish_sights_mult{0.0F};
  float recoil_max_per_shot{0.0F};
  float recoil_min_per_shot{0.0F};
  float recoil_hip_mult{0.0F};
  std::uint32_t runaway_recoil_shots{0};
  float recoil_arc{0.0F};
  float recoil_arc_rotate{0.0F};
  float cone_iron_sights_mult{0.0F};
  float base_stability{0.0F};
};

struct AimModel {
  std::string editor_id;
  std::optional<AimModelData> data;
};

struct AttractionRuleData {
  float radius{0.0F};
  float min_delay{0.0F};
  float max_delay{0.0F};
  std::uint8_t requires_line_of_sight{0};
  std::uint8_t combat_target{0};
  std::array<std::uint8_t, 2> reserved{};
};

struct AttractionRule {
  std::string editor_id;
  std::optional<AttractionRuleData> data;
};

struct DefaultObject {
  std::string editor_id;
  std::optional<LooseLink> object;
};

struct DialogView {
  std::string editor_id;
  std::optional<FormKey> quest;
  std::optional<FormKey> branch;
  std::optional<RawBytes> unused_enam;
  std::optional<RawBytes> unused_dnam;
};

struct DamageTypeEntry {
  FormKey actor_value;
  FormKey spell;

  friend bool operator==(const DamageTypeEntry&, const DamageTypeEntry&) = default;
};

struct DamageType {
  std::string editor_id;
  std::optional<std::vector<std::uint32_t>> actor_value_indices;
  std::optional<std::vector<DamageTypeEntry>> damage_types;
};

struct EquipType {
  std::string editor_id;
  std::optional<std::vector<FormKey>> slot_parents;
  std::optional<std::uint32_t> flags;
  std::optional<LooseLink> condition_actor_value;
};

struct PlayerReference {
  std::string editor_id;
  std::optional<FormKey> player;
};

struct RelationshipData {
  FormKey parent;
  FormKey child;
  std::uint8_t rank{0};
  std::array<std::uint8_t, 2> unknown{};
  std::uint8_t flags{0};
  FormKey association_type;

  friend bool operator==(const RelationshipData&, const RelationshipData&) = default;
};

struct Relationship {
  std::string editor_id;
  std::optional<RelationshipData> data;
};

struct VisualEffectData {
  FormKey effect_art;
  FormKey shader;
  std::uint32_t flags{0};

  friend bool operator==(const VisualEffectData&, const VisualEffectData&) = default;
};

struct VisualEffect {
  std::string editor_id;
  std::optional<VisualEffectData> data;
};

struct ReferenceGroup {
  std::string editor_id;
  std::optional<std::string> name;
  std::optional<FormKey> reference;
  std::optional<FormKey> pack_in;
};

struct VoiceType {
  std::string editor_id;
  std::optional<std::uint8_t> flags;
};

struct ZoomData {
  float fov_mult{1.0F};
  std::uint32_t overlay{0};
  FormKey imagespace_modifier;
  std::array<float, 3> camera_offset{};
};

struct Zoom {
  std::string editor_id;
  std::optional<ZoomData> data;
};

ActionRecord decode_action(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_action(const Plugin& plugin, const ActionRecord& value);

LocationReferenceType decode_location_reference_type(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_location_reference_type(const Plugin& plugin, const LocationReferenceType& value);

AimModel decode_aim_model(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_aim_model(const Plugin& plugin, const AimModel& value);

AttractionRule decode_attraction_rule(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_attraction_rule(const Plugin& plugin, const AttractionRule& value);

DefaultObject decode_default_object(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_default_object(const Plugin& plugin, const DefaultObject& value);

DialogView decode_dialog_view(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_dialog_view(const Plugin& plugin, const DialogView& value);

DamageType decode_damage_type(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_damage_type(const Plugin& plugin, const DamageType& value);

EquipType decode_equip_type(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_equip_type(const Plugin& plugin, const EquipType& value);

PlayerReference decode_player_reference(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_player_reference(const Plugin& plugin, const PlayerReference& value);

Relationship decode_relationship(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_relationship(const Plugin& plugin, const Relationship& value);

VisualEffect decode_visual_effect(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_visual_effect(const Plugin& plugin, const VisualEffect& value);

ReferenceGroup decode_reference_group(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_reference_group(const Plugin& plugin, const ReferenceGroup& value);

VoiceType decode_voice_type(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_voice_type(const Plugin& plugin, const VoiceType& value);

Zoom decode_zoom(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_zoom(const Plugin& plugin, const Zoom& value);

struct OverdriveEffect {
  float input_gain{0.0F};
  float output_gain{0.0F};
  float upper_threshold{0.0F};
  float lower_threshold{0.0F};

  friend bool operator==(const OverdriveEffect&, const OverdriveEffect&) = default;
};

struct StateVariableFilterEffect {
  float center_frequency{0.0F};
  float q_value{0.0F};
  std::uint32_t filter_mode{0};

  friend bool operator==(const StateVariableFilterEffect&, const StateVariableFilterEffect&) = default;
};

struct DelayEffect {
  float feedback_percent{0.0F};
  float wet_mix_percent{0.0F};
  std::uint32_t delay_ms{0};

  friend bool operator==(const DelayEffect&, const DelayEffect&) = default;
};

struct AudioEffect {
  std::uint32_t enabled{0};
  std::variant<OverdriveEffect, StateVariableFilterEffect, DelayEffect> values;

  friend bool operator==(const AudioEffect&, const AudioEffect&) = default;
};

struct AudioEffectChain {
  std::string editor_id;
  std::vector<AudioEffect> effects;
};

struct SoundOutputFlags {
  std::uint8_t flags{0};
  std::array<std::uint8_t, 2> unknown{};
  std::uint8_t reverb_send_percent{0};

  friend bool operator==(const SoundOutputFlags&, const SoundOutputFlags&) = default;
};

struct OutputChannel {
  std::uint8_t front_left{0};
  std::uint8_t front_right{0};
  std::uint8_t center{0};
  std::uint8_t lfe{0};
  std::uint8_t rear_left{0};
  std::uint8_t rear_right{0};
  std::uint8_t side_left{0};
  std::uint8_t side_right{0};

  friend bool operator==(const OutputChannel&, const OutputChannel&) = default;
};

struct DynamicAttenuation {
  float fade_in_start{0.0F};
  float fade_in_end{0.0F};
  float fade_out_start{0.0F};
  float fade_out_end{0.0F};
  std::array<std::uint8_t, 4> fade_in_curve{};
  std::array<std::uint8_t, 4> fade_out_curve{};
};

struct SoundOutputModel {
  std::string editor_id;
  std::optional<SoundOutputFlags> data;
  std::optional<std::uint32_t> type;
  std::optional<std::int16_t> static_attenuation;
  std::optional<std::array<OutputChannel, 3>> output_channels;
  std::optional<DynamicAttenuation> dynamic_attenuation;
  std::optional<FormKey> effect_chain;
};

struct CategoryMultiplier {
  FormKey category;
  float multiplier{0.0F};
};

struct AudioCategorySnapshot {
  std::string editor_id;
  std::optional<std::uint16_t> priority;
  std::vector<CategoryMultiplier> multipliers;
};

struct AnimationSound {
  FormKey sound;
  std::string action;

  friend bool operator==(const AnimationSound&, const AnimationSound&) = default;
};

struct AnimationSoundTagSet {
  std::string editor_id;
  std::vector<AnimationSound> sounds;
};

AudioEffectChain decode_audio_effect_chain(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_audio_effect_chain(const Plugin& plugin, const AudioEffectChain& value);

SoundOutputModel decode_sound_output_model(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_sound_output_model(const Plugin& plugin, const SoundOutputModel& value);

AudioCategorySnapshot decode_audio_category_snapshot(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_audio_category_snapshot(const Plugin& plugin, const AudioCategorySnapshot& value);

AnimationSoundTagSet decode_animation_sound_tag_set(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_animation_sound_tag_set(const Plugin& plugin, const AnimationSoundTagSet& value);

struct AnimatedObject {
  std::string editor_id;
  std::optional<ModelBlock> model;
  std::optional<std::string> unload_event;
};

struct DebrisModel {
  std::uint8_t percentage{0};
  std::string path;
  std::uint8_t has_collision{0};
  std::optional<RawBytes> texture_data;

  friend bool operator==(const DebrisModel&, const DebrisModel&) = default;
};

struct Debris {
  std::string editor_id;
  std::vector<DebrisModel> models;
};

struct LensFlareSprite {
  std::string sprite_id;
  std::string texture;
  std::array<float, 3> tint{};
  float width{0.0F};
  float height{0.0F};
  float position{0.0F};
  float angular_fade{0.0F};
  float opacity{0.0F};
  std::uint32_t flags{0};
};

struct LensFlare {
  std::string editor_id;
  std::optional<float> color_influence;
  std::optional<float> fade_distance_radius_scale;
  std::optional<std::uint32_t> sprite_count;
  std::vector<LensFlareSprite> sprites;
};

struct MaterialObjectData {
  float falloff_scale{0.0F};
  float falloff_bias{0.0F};
  float noise_uv_scale{0.0F};
  float material_uv_scale{0.0F};
  std::array<float, 3> projection_vector{};
  std::optional<float> normal_dampener;
  std::optional<std::array<float, 3>> single_pass_color;
  std::optional<std::uint32_t> single_pass;
};

struct MaterialObject {
  std::string editor_id;
  std::optional<ModelBlock> model;
  std::vector<RawBytes> property_data;
  std::optional<MaterialObjectData> data;
};

struct ParticleGeometryData {
  float gravity_velocity{0.0F};
  float rotation_velocity{0.0F};
  float particle_size_x{0.0F};
  float particle_size_y{0.0F};
  float center_offset_min{0.0F};
  float center_offset_max{0.0F};
  float initial_rotation{0.0F};
  std::uint32_t subtextures_x{0};
  std::uint32_t subtextures_y{0};
  std::uint32_t type{0};
  std::uint32_t box_size{0};
  float particle_density{0.0F};
  std::array<std::uint32_t, 12> unused{};
  std::uint8_t stored_words{24};
};

struct ShaderParticleGeometry {
  std::string editor_id;
  std::optional<ParticleGeometryData> data;
  std::optional<std::string> particle_texture;
};

AnimatedObject decode_animated_object(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_animated_object(const Plugin& plugin, const AnimatedObject& value);

Debris decode_debris(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_debris(const Plugin& plugin, const Debris& value);

LensFlare decode_lens_flare(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_lens_flare(const Plugin& plugin, const LensFlare& value);

MaterialObject decode_material_object(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_material_object(const Plugin& plugin, const MaterialObject& value);

ShaderParticleGeometry decode_shader_particle_geometry(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_shader_particle_geometry(const Plugin& plugin, const ShaderParticleGeometry& value);

struct PlacedWaterEffect {
  FormKey reference;
  std::optional<std::uint32_t> type;
};

struct PlacedLinkedReference {
  FormKey keyword_or_reference;
  std::optional<FormKey> reference;
};

struct PlacedActivateParent {
  FormKey reference;
  float delay{0.0F};
};

struct PlacedEnableParent {
  FormKey reference;
  std::uint8_t flags{0};
  std::array<std::uint8_t, 3> reserved{};
};

struct PlacedOwner {
  FormKey owner;
  std::uint32_t reserved_after_owner{0};
  std::uint8_t no_crime{0};
  std::array<std::uint8_t, 3> reserved_after_no_crime{};
};

struct PlacedPositionRotation {
  std::array<float, 3> position{};
  std::array<float, 3> rotation{};
};

struct PlacedRagdollBone {
  std::uint8_t bone_id{0};
  std::array<std::uint8_t, 3> reserved{};
  std::array<float, 3> position{};
  std::array<float, 3> rotation{};

  friend bool operator==(const PlacedRagdollBone&, const PlacedRagdollBone&) = default;
};

struct PlacedProjectile {
  std::vector<std::string> stored_order;
  std::optional<std::string> editor_id;
  std::optional<RawBytes> script_data;
  std::optional<FormKey> projectile;
  std::optional<FormKey> encounter_zone;
  std::optional<float> head_tracking_weight;
  std::optional<float> favor_cost;
  std::vector<PlacedWaterEffect> water_effects;
  std::vector<PlacedLinkedReference> linked_references;
  std::optional<std::uint8_t> parent_activate_only;
  std::vector<PlacedActivateParent> activate_parents;
  std::optional<FormKey> acoustic_parent;
  bool has_activation_point{false};
  std::optional<std::uint32_t> ammo_count;
  bool has_linked_ref_transient{false};
  std::optional<FormKey> layer;
  std::optional<FormKey> material_swap;
  std::optional<FormKey> reference_group;
  std::optional<std::array<float, 3>> water_current_zone;
  std::optional<PlacedEnableParent> enable_parent;
  std::optional<PlacedOwner> ownership;
  std::optional<std::int32_t> faction_rank;
  std::optional<std::vector<PlacedRagdollBone>> ragdoll_bones;
  std::optional<std::array<float, 3>> biped_rotation;
  std::optional<std::uint32_t> health_percent;
  std::optional<FormKey> emittance;
  std::optional<FormKey> multibound_reference;
  bool ignored_by_sandbox{false};
  std::optional<std::vector<FormKey>> location_ref_types;
  std::optional<FormKey> location_reference;
  std::optional<float> scale;
  std::optional<std::array<float, 3>> distant_lod;
  std::optional<PlacedPositionRotation> placement;
  std::optional<std::string> comments;
};

PlacedProjectile decode_placed_projectile(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_placed_projectile(const Plugin& plugin, const PlacedProjectile& value);

struct WaterCurrent {
  std::optional<FormKey> reference;
  std::optional<FormKey> cell;
  std::optional<RawBytes> unknown;

  friend bool operator==(const WaterCurrent&, const WaterCurrent&) = default;
};

std::vector<WaterCurrent> decode_water_currents(const Plugin& plugin, const FormKey& refr);
std::vector<Subrecord> encode_water_currents(const Plugin& plugin, const std::vector<WaterCurrent>& currents);
}  // namespace fo4::forms
