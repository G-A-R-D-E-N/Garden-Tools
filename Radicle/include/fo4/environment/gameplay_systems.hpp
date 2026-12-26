#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "fo4/environment/environment.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/schema/ctda.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/schema/vmad.hpp"

namespace fo4::env {

struct DialogueTopic {
  struct Data { std::uint8_t flags{0}, category{0}; std::uint16_t subtype{0}; };
  std::optional<Data> data;
  std::optional<float> priority;
  std::optional<std::uint32_t> info_count;
  std::optional<std::array<std::uint8_t, 4>> subtype_name;
  std::optional<FormKey> branch, quest, keyword;
};

struct DialogueBranch {
  std::optional<FormKey> quest, start_topic;
  std::optional<std::uint32_t> category, flags;
};

struct DialogueResponse {
  FormKey emotion, sound;
  std::uint8_t number{0}, unknown{0};
  std::uint16_t interrupt_percent{0};
  std::int32_t camera_target_alias{0}, camera_location_alias{0};
  RecordName text;
  std::optional<FormKey> speaker_idle, listener_idle;
  std::uint32_t emotion_raw{0xFFFFFFFFu};
  std::optional<std::string_view> emotion_editor_id;
  std::optional<FormKey> camera_path;
  std::optional<std::uint16_t> idle_interrupt_percent;
  std::optional<std::string_view> script_notes;
  std::optional<std::string_view> edits;
  std::optional<std::string_view> alternate_lip_text;
};

struct DialogueInfo {
  std::optional<std::array<std::uint16_t, 2>> data;
  std::optional<FormKey> previous_topic, previous_info, shared_info, info_group, speaker, start_scene;
  RecordName prompt;
  std::vector<DialogueResponse> responses;
  std::vector<CtdaCondition> conditions;
  std::optional<double> reset_hours() const;
};

enum class SceneActionType : std::uint16_t {
  dialogue = 0,
  package = 1,
  timer = 2,
  player_dialogue = 3,
  start_scene = 4,
  npc_response_dialogue = 5,
  radio = 6
};

std::optional<SceneActionType> scene_action_type(std::uint16_t type);
std::string_view scene_action_type_name(std::uint16_t type);

struct ScenePhase {
  std::optional<std::string_view> name;
  std::optional<std::uint32_t> editor_width;
  std::optional<std::uint16_t> flags;
  std::optional<std::array<std::int16_t, 2>> quest_stages;
  std::vector<CtdaCondition> start_conditions, completion_conditions;
};

struct SceneActor { std::int32_t alias{0}; std::uint32_t flags{0}, behavior_flags{0}; };

struct SceneAction {
  std::uint16_t type{0};
  std::optional<std::string_view> name;
  std::optional<std::int32_t> actor_alias;
  std::optional<std::uint32_t> index, flags;
  std::optional<std::uint32_t> start_phase, end_phase;
  std::span<const Subrecord> payload;
};

struct Scene {
  std::optional<std::uint32_t> flags;
  std::optional<FormKey> parent_quest;
  std::optional<FormKey> template_scene;
  std::optional<std::uint32_t> index;
  std::optional<std::uint32_t> last_action_index;
  std::optional<float> fov_override;
  std::optional<float> camera_distance_override, dialogue_distance_override;
  std::optional<std::string_view> notes;
  std::vector<ScenePhase> phases;
  std::vector<SceneActor> actors;
  std::vector<SceneAction> actions;
  std::vector<CtdaCondition> conditions;
};

DialogueTopic decode_dialogue_topic(const Environment& env, const RecordRef& ref);
DialogueBranch decode_dialogue_branch(const Environment& env, const RecordRef& ref);
// Constraint: counts the PNAM of every non-deleted winning DIAL; a tie goes to the lowest value and no counted priority gives nullopt.
std::optional<float> most_common_dialogue_topic_priority(const Environment& env);
DialogueInfo decode_dialogue_info(const Environment& env, const RecordRef& ref);
Scene decode_scene(const Environment& env, const RecordRef& ref);

}

namespace fo4::env {

struct ActorValueInfoData {
  FormKey form_key{};
  std::optional<schema::LocalizedString> full_name;
  std::optional<schema::LocalizedString> description;
  std::optional<std::string> abbreviation;
  std::optional<std::uint32_t> flags;
  std::optional<std::uint32_t> av_type;
  std::optional<float> default_value;
  std::vector<std::string> enum_names;
};

enum class CompanionAffinityTier : std::uint8_t {
  hated = 0,
  disliked = 1,
  neutral = 2,
  liked = 3,
  admired = 4,
  idolized = 5,
  infatuated = 6,
};

struct CompanionAffinityConfig {
  float threshold_hated{-500.0f};
  float threshold_disliked{-250.0f};
  float threshold_neutral{0.0f};
  float threshold_liked{500.0f};
  float threshold_admired{750.0f};
  float threshold_idolized{1000.0f};
  float threshold_infatuated{1100.0f};
  float event_size_small{7.5f};
  float event_size_medium{15.0f};
  float event_size_large{25.0f};
  float event_size_huge{35.0f};
  float event_cooldown_hours{2.0f};
  float command_max_distance{2048.0f};
  std::uint32_t gmst_override_mask{0};
};

struct CompanionActorValueProp {
  FormKey actor_value{};
  float value{0.0f};
};

struct CompanionFactionEntry {
  FormKey faction{};
  std::int8_t rank{0};
};

struct NpcCompanionMetadata {
  FormKey npc{};
  std::uint32_t acbs_flags{0};
  std::int16_t disposition_base{0};
  std::uint16_t bleedout_override{0};
  bool essential{false};
  bool protected_actor{false};
  bool unique{false};
  bool invulnerable{false};
  bool doesnt_bleed{false};
  bool no_bleedout_recovery{false};
  bool is_ghost{false};
  bool is_companion_candidate{false};
  std::optional<FormKey> voice_type;
  std::optional<FormKey> class_form;
  std::optional<FormKey> default_outfit;
  std::optional<FormKey> sleep_outfit;
  std::optional<FormKey> spectator_override_list;
  std::optional<FormKey> observe_dead_override_list;
  std::optional<FormKey> guard_warn_override_list;
  std::optional<FormKey> combat_override_list;
  std::vector<FormKey> packages;
  std::vector<FormKey> keywords;
  std::vector<CompanionFactionEntry> factions;
  std::vector<CompanionActorValueProp> properties;
};

ActorValueInfoData decode_actor_value_info(const Environment& env, const RecordRef& ref);
CompanionAffinityConfig decode_companion_affinity_config(const Environment& env);
CompanionAffinityTier classify_companion_affinity(float affinity,
                                                  const CompanionAffinityConfig& config) noexcept;
NpcCompanionMetadata decode_npc_companion_metadata(const Environment& env, const RecordRef& ref);

struct VatsConfig {
  float min_chance{0.0f};
  float max_chance{95.0f};
  float target_select_cam_time{0.25f};
  float cam_zoom_in_time{0.25f};
  float menu_time_scale{0.05f};
  float playback_time_scale{0.25f};
  float max_engage_distance{4096.0f};
  float base_ap_cost{20.0f};
  float melee_ap_mult{1.0f};
  float distance_factor{0.0005f};
  float perception_bonus{0.04f};
  float crit_meter_max{100.0f};
  float crit_meter_fill_base{5.0f};
  float crit_meter_fill_luck_mult{1.5f};
  float crit_damage_mult{2.0f};
  float vats_damage_mult{1.0f};
  float player_damage_mult{0.1f};
  float stranger_chance{0.10f};
  std::uint32_t gmst_override_mask{0};
};

struct VatsBodyPart {
  std::optional<schema::LocalizedString> name;
  std::optional<std::string> part_node;
  std::optional<std::string> vats_target;
  bool has_data{false};
  float damage_mult{1.0f};
  std::uint8_t flags{0};
  std::uint8_t part_type{0};
  std::uint8_t health_percent{0};
  std::uint8_t to_hit_chance{0};
  std::uint8_t explodable_explosion_chance{0};
  std::uint8_t non_lethal_dismemberment_chance{0};
  std::uint8_t geometry_segment_index{0};
  bool severable{false};
  bool hit_reaction{false};
  bool explodable{false};
  bool on_cripple{false};
  bool is_vats_targetable{false};
  std::optional<FormKey> actor_value;
};

struct VatsBodyPartList {
  FormKey bptd{};
  std::vector<VatsBodyPart> parts;
};

// Constraint: defaults are Fallout4.exe 1.11.240 setting objects; see docs/code-notes/radicle.md.
struct CombatGrenadeConfig {
  float throw_chance_min{0.0f};
  float throw_chance_max{0.05f};
  float throw_delay{7.5f};
  float throw_group_delay{5.0f};
  float throw_minimum_range{512.0f};
  float throw_unreachable_delay{2.5f};
  float inventory_equip_range{512.0f};
  std::uint32_t gmst_override_mask{0};
};

VatsConfig decode_vats_config(const Environment& env);
CombatGrenadeConfig decode_combat_grenade_config(const Environment& env);
float vats_compute_hit_chance(const VatsConfig& config,
                              float weapon_range,
                              float distance,
                              float body_part_to_hit_percent,
                              std::int32_t perception,
                              float accuracy_mult) noexcept;
float vats_compute_ap_cost(const VatsConfig& config,
                           float weapon_ap_cost,
                           float agility_mult,
                           bool is_melee) noexcept;
float vats_compute_crit_fill(const VatsConfig& config,
                             std::int32_t luck,
                             float crit_mult) noexcept;
float vats_compute_limb_damage(const VatsConfig& config,
                               float base_damage,
                               float limb_damage_mult,
                               bool is_critical,
                               float extra_crit_mult) noexcept;
VatsBodyPartList decode_vats_body_parts(const Environment& env, const RecordRef& ref);

enum class WorkshopRecipeKind : std::uint8_t {
  unknown = 0,
  build = 1,
  scrap = 2,
};

struct WorkshopComponentCost {
  FormKey component{};
  std::uint32_t count{0};
};

struct WorkshopRecipeData {
  FormKey cobj{};
  WorkshopRecipeKind kind{WorkshopRecipeKind::unknown};
  std::optional<FormKey> workbench_keyword;
  std::optional<FormKey> created_object;
  std::optional<std::uint16_t> created_count;
  std::optional<std::uint16_t> priority;
  std::optional<schema::LocalizedString> description;
  std::vector<FormKey> category_keywords;
  std::vector<WorkshopComponentCost> components;
  std::size_t condition_count{0};
};

struct WorkshopStaticData {
  FormKey stat{};
  std::optional<ObjectBounds> bounds;
  std::optional<std::string> model;
  std::optional<float> max_angle;
  std::optional<FormKey> directional_material;
  std::optional<FormKey> preview_transform;
  bool can_scrap{true};
  bool can_store{true};
  bool can_move{true};
  bool can_be_powered{false};
  bool has_snap_behavior{false};
  std::vector<FormKey> keywords;
  std::vector<CompanionActorValueProp> properties;
};

struct WorkshopKeywordData {
  FormKey kywd{};
  std::optional<std::string> editor_id;
  std::optional<schema::LocalizedString> full_name;
  std::optional<std::string> notes;
  std::optional<std::string> legacy_display_name;
  std::optional<std::array<std::uint8_t, 4>> color_rgba;
  std::optional<std::uint32_t> keyword_type;
};

struct WorkshopBudgetConfig {
  std::uint32_t max_triangles{1000000u};
  std::uint32_t max_draws{1000u};
  std::uint32_t triangles_used{0u};
  std::uint32_t draws_used{0u};
  float percent_used{0.0f};
  bool over_budget{false};
  std::uint32_t gmst_override_mask{0};
};

WorkshopRecipeData decode_workshop_recipe(const Environment& env, const RecordRef& ref);
WorkshopStaticData decode_workshop_static(const Environment& env, const RecordRef& ref);
WorkshopKeywordData decode_workshop_keyword(const Environment& env, const RecordRef& ref);
WorkshopBudgetConfig decode_workshop_budget(const Environment& env,
                                            std::uint32_t triangles_used,
                                            std::uint32_t draws_used);

struct RadioReceiverData {
  FormKey form_key{};
  std::optional<FormKey> base_activator;
  std::optional<schema::LocalizedString> full_name;
  std::optional<std::string> model;
  bool has_xrdo{false};
  float frequency{0.0f};
  float min_weak_distance{0.0f};
  float max_weak_distance{0.0f};
  std::uint32_t radio_flags{0};
  bool ignores_distance_checks{false};
  std::optional<std::uint16_t> activator_flags;
  bool is_radio_activator{false};
  std::optional<FormKey> radio_receiver_sound;
  std::optional<FormKey> looping_sound;
  std::optional<FormKey> activate_sound;
  std::optional<FormKey> interaction_keyword;
  bool has_placement{false};
  std::array<float, 3> position{};
  std::array<float, 3> rotation{};
  float scale{1.0f};
};

struct RadioBroadcastEntry {
  FormKey topic{};
  FormKey info{};
  std::optional<FormKey> speaker;
  std::optional<FormKey> sound;
  std::optional<FormKey> shared_info;
  std::optional<FormKey> start_scene;
  std::uint16_t info_flags{0};
  bool has_reset_hours{false};
  double reset_hours{0.0};
  std::size_t response_count{0};
  std::size_t condition_count{0};
  bool is_dj_commentary{false};
  bool is_music_track{false};
  std::optional<std::string> first_response_text;
};

struct RadioStationData {
  FormKey quest{};
  std::optional<schema::LocalizedString> full_name;
  std::optional<std::uint16_t> quest_flags;
  std::optional<std::uint8_t> quest_priority;
  std::optional<std::uint8_t> quest_type;
  std::size_t topic_count{0};
  std::size_t radio_scene_count{0};
  std::vector<RadioBroadcastEntry> entries;
};

RadioReceiverData decode_radio_receiver(const Environment& env, const RecordRef& ref);
float radio_compute_signal_strength(const RadioReceiverData& receiver, float distance) noexcept;
RadioStationData decode_radio_station(const Environment& env, const RecordRef& ref);

}  // namespace fo4::env

namespace fo4::env {

enum class SceneLinkSlot : std::uint32_t {
  topic = 0,
  sound = 1,
  dialogue_subtype = 2,
  anim_arch_type = 3,
  audio_output_override = 4,
  player_positive_response = 5,
  player_negative_response = 6,
  player_neutral_response = 7,
  player_question_response = 8,
  player_positive_subtype = 9,
  player_negative_subtype = 10,
  player_neutral_subtype = 11,
  player_question_subtype = 12,
  npc_positive_response = 13,
  npc_negative_response = 14,
  npc_neutral_response = 15,
  npc_question_response = 16,
  npc_positive_subtype = 17,
  npc_negative_subtype = 18,
  npc_neutral_subtype = 19,
  npc_question_subtype = 20
};

struct SceneStartEntry {
  FormKey scene;
  std::uint16_t phase_index{0};
  std::optional<std::string_view> phase_name;
  std::vector<CtdaCondition> conditions;
};

struct SceneActionTarget {
  std::uint16_t type{0};
  bool malformed{false};
  bool end_scene_greeting{false};
  std::vector<std::pair<SceneLinkSlot, FormKey>> links;
  std::optional<float> max_seconds, min_seconds;
  std::optional<std::array<float, 2>> camera;
  std::optional<std::uint32_t> emotion_type, emotion_value;
  std::optional<std::int16_t> quest_stage;
  std::optional<std::int32_t> dialogue_target_actor;
  std::vector<std::int32_t> head_tracking;
  std::vector<FormKey> packages;
  std::vector<SceneStartEntry> start_entries;
};

struct SceneTargets {
  std::optional<std::array<std::int16_t, 2>> quest_stages;
  std::vector<SceneActionTarget> actions;
};

SceneTargets decode_scene_targets(const Environment& env, const RecordRef& ref);

enum class SceneFragmentState : std::uint8_t { no_vmad = 0, no_section = 1, unreadable = 2, present = 3 };

struct SceneFragments {
  SceneFragmentState state{SceneFragmentState::no_vmad};
  std::string failure;
  std::int32_t version{0};
  std::uint8_t flags{0};
  VmadScript script;
  std::optional<SceneVmadFragment> on_begin;
  std::optional<SceneVmadFragment> on_end;
  std::vector<SceneVmadPhaseFragment> phases;
};

SceneFragments decode_scene_fragments(const Environment& env, const RecordRef& ref);

}  // namespace fo4::env
