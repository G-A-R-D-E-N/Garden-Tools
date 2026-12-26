#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/environment/environment.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/schema/ctda.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "fo4/schema/vmad.hpp"

namespace fo4::env {

struct PackageData {
  std::uint32_t flags{0};
  std::uint8_t type{0}, interrupt_override{0}, preferred_speed{0}, unknown{0};
  std::uint16_t interrupt_flags{0};
  std::uint16_t trailing_value{0};
};
struct PackageSchedule {
  std::int8_t month{0}, weekday{0}, date{0}, hour{0}, minute{0};
  std::uint32_t duration_minutes{0};
};
struct PackageCounter { std::uint32_t input_count{0}, version{0}; FormKey template_package; };
struct PackageLocation {
  std::size_t subrecord_index{0};
  std::int32_t type{0};
  std::uint32_t value{0};
  std::optional<std::int32_t> radius;
  std::optional<std::uint32_t> item_index;
  std::optional<FormKey> form;
};
struct PackageTarget {
  std::size_t subrecord_index{0};
  std::int32_t type{0};
  std::uint32_t value{0};
  std::int32_t count_or_distance{0};
  std::optional<FormKey> form;
};
struct PackageEventTopic {
  std::uint32_t event{0};
  std::uint32_t type{0};
  std::uint32_t value{0};
  std::optional<FormKey> form;
};
struct Package {
  std::optional<PackageData> data;
  std::optional<PackageSchedule> schedule;
  std::optional<PackageCounter> counter;
  std::optional<FormKey> combat_style, owner_quest, begin_idle, end_idle, change_idle;
  std::vector<CtdaCondition> conditions;
  std::vector<PackageLocation> locations;
  std::vector<PackageTarget> targets;
  std::vector<FormKey> idle_animations;
  std::span<const Subrecord> opaque;
  std::vector<PackageEventTopic> event_topics;
};
struct CombatCloseRange { std::array<float, 9> values{}; std::uint32_t throw_max_targets{0}; float flank_variance{0}; };
struct CombatStyle {
  std::optional<std::array<float, 12>> general;
  std::vector<float> melee, long_range;
  std::optional<CombatCloseRange> close_range;
  std::optional<std::array<float, 8>> flight;
  std::optional<float> ranged_accuracy, cover_search;
  std::optional<std::uint32_t> flags;
};
struct IdleData { std::uint8_t loop_min{0}, loop_max{0}, flags{0}, group_section{0}; std::uint16_t replay_delay{0}; };

inline constexpr std::uint8_t k_idle_flag_parent = 0x01u;
inline constexpr std::uint8_t k_idle_flag_sequence = 0x02u;
inline constexpr std::uint8_t k_idle_flag_no_attacking = 0x04u;
inline constexpr std::uint8_t k_idle_flag_blocking = 0x08u;

inline constexpr std::uint32_t k_idle_actor_slot_subject = 0x01u;
inline constexpr std::uint32_t k_idle_actor_slot_target = 0x02u;

struct Idle {
  std::optional<IdleData> data;
  std::optional<FormKey> parent, previous;
  std::optional<std::string_view> behavior_graph, animation_event, animation_file;
  std::vector<CtdaCondition> conditions;
};

struct IdlePairedInfo {
  Idle idle;
  bool is_parent{false};
  bool is_sequence{false};
  bool no_attacking{false};
  bool is_blocking{false};
  bool is_paired{false};
  bool is_killmove{false};
  bool has_target_condition{false};
  std::uint8_t actor_count{0};
  std::uint32_t actor_slot_mask{0};
};

Package decode_package(const Environment& env, const RecordRef& ref);
CombatStyle decode_combat_style(const Environment& env, const RecordRef& ref);
Idle decode_idle(const Environment& env, const RecordRef& ref);
IdlePairedInfo classify_idle_paired(const Idle& idle);
IdlePairedInfo decode_idle_paired(const Environment& env, const RecordRef& ref);

}

namespace fo4::env {

struct PackageScheduleFields {
  std::int8_t month{-1};
  std::int8_t weekday{-1};
  std::int8_t date{-1};
  std::int8_t hour{-1};
  std::int8_t minute{-1};
  std::uint32_t duration_minutes{0};
};

struct ScheduleClock {
  std::int32_t minute_of_day{0};
  std::int8_t month{0};
  std::int8_t weekday{0};
  std::int8_t date{0};
  std::int8_t previous_month{0};
  std::int8_t previous_weekday{0};
  std::int8_t previous_date{0};
};

struct ScheduleWindow {
  bool evaluable{false};
  bool in_window{false};
  std::int32_t start_minute{0};
  std::int32_t end_minute{0};
  std::int32_t minutes_remaining{0};
};

ScheduleWindow schedule_window(const PackageScheduleFields& schedule, const ScheduleClock& clock);

struct ConditionRow {
  std::uint8_t flags_byte{0};
  std::uint32_t comparison_raw{0};
  std::uint16_t function{0};
  std::uint32_t run_on{0};
  std::uint32_t reference{0};
};

struct ConditionValue {
  bool known{false};
  double value{0.0};
  bool global_known{false};
  double global_value{0.0};
  std::uint32_t resolved_run_on{0};
  std::uint32_t resolved_reference{0};
};

enum class ConditionVerdict : std::uint8_t { false_value, true_value, unevaluable };

struct ConditionEvaluation {
  ConditionVerdict verdict{ConditionVerdict::true_value};
  std::size_t first_unevaluable_row{0};
  std::uint16_t first_unevaluable_function{0};
  std::size_t rows_evaluated{0};
};

ConditionEvaluation evaluate_conditions(std::span<const ConditionRow> rows, std::span<const ConditionValue> values);

struct PackageCandidate {
  PackageScheduleFields schedule{};
  std::span<const ConditionRow> conditions;
  std::span<const ConditionValue> values;
};

enum class CandidateReason : std::uint8_t {
  selected,
  forced,
  overridden,
  not_reached,
  schedule_outside_window,
  schedule_unevaluable,
  condition_false,
  condition_unevaluable,
};

enum class SelectionStatus : std::uint8_t { selected, none_eligible, undecided };

struct PackageSelection {
  SelectionStatus status{SelectionStatus::none_eligible};
  std::int32_t selected_index{-1};
  std::int32_t blocking_index{-1};
  std::vector<CandidateReason> reasons;
};

// forced_index must be a decision the caller already made; it is not an engine rule (re-answers actor-package-merge F9).
PackageSelection select_package(std::span<const PackageCandidate> candidates,
                                const ScheduleClock& clock,
                                std::int32_t forced_index);

}  // namespace fo4::env

namespace fo4::env {

using Vec3 = std::array<float, 3>;

struct EnableParent {
  FormKey reference;
  std::optional<std::uint8_t> flags;
};

struct Ownership {
  FormKey owner;
  std::optional<bool> no_crime;
};

struct LinkedReference {
  FormKey keyword;
  FormKey reference;
};

struct ActivateParent {
  FormKey reference;
  float delay{0.0f};
};

struct Portal {
  FormKey origin;
  FormKey destination;
};

// PDTO type 0 carries a DIAL link, type 1 a four-character subtype.
struct TopicReference {
  std::uint32_t type{0};
  FormKey topic;
  std::uint32_t subtype{0};
};

struct Patrol {
  float idle_time{0.0f};
  std::optional<FormKey> idle;
  std::vector<TopicReference> topics;
  std::optional<FormKey> topic;
};

struct MapMarker {
  static constexpr std::uint8_t k_flag_visible = 0x01;
  static constexpr std::uint8_t k_flag_can_travel_to = 0x02;
  static constexpr std::uint8_t k_flag_show_all_hidden = 0x04;
  static constexpr std::uint8_t k_flag_use_location_name = 0x08;

  std::optional<std::uint8_t> flags;
  RecordName name{};
  std::optional<std::uint8_t> type;

  bool has_flag(std::uint8_t bit) const noexcept { return flags.has_value() && (*flags & bit) != 0; }
  bool visible() const noexcept { return has_flag(k_flag_visible); }
  bool can_travel_to() const noexcept { return has_flag(k_flag_can_travel_to); }
  bool show_all_hidden() const noexcept { return has_flag(k_flag_show_all_hidden); }
  bool use_location_name() const noexcept { return has_flag(k_flag_use_location_name); }
};

struct Teleport {
  FormKey door;
  Vec3 position{};
  Vec3 rotation{};
  std::uint32_t flags{0};
  FormKey transition_interior;
};

// XLOC as stored: level byte, key FormID at offset 4, flags byte at offset 8.
struct LockData {
  std::uint8_t level{0};
  FormKey key;
  std::uint8_t flags{0};
};

struct Primitive {
  Vec3 bounds{};
  std::array<float, 4> color{};
  std::uint32_t type{0};
};

struct Spline {
  float slack{0.0f};
  float thickness{0.0f};
  Vec3 half_extents{};
  std::optional<bool> wind_detached_end;
};

// XBSD holds the detached-end byte at 28 below form version 131.
constexpr std::size_t spline_flag_offset(std::uint16_t form_version) noexcept { return form_version >= 131 ? 20 : 28; }

// XPTL/XOCP: width, height, position, then a rotation quaternion.
struct SizePositionRotation {
  float width{0.0f};
  float height{0.0f};
  Vec3 position{};
  std::array<float, 4> rotation{};
};

struct RoomBounds {
  std::uint8_t linked_room_count{0};
  std::uint8_t flags{0};
  std::optional<FormKey> lighting_template;
  std::optional<FormKey> image_space;
  std::vector<FormKey> linked_rooms;
  std::uint16_t link_flags{0};
};

struct ScriptProperty {
  std::string name;
  std::uint8_t type{0};
  std::uint8_t flags{0};
  std::optional<FormKey> object;
  std::optional<std::int16_t> alias;
  std::optional<std::string> text;
  std::optional<std::int32_t> integer;
  std::optional<float> real;
  std::optional<bool> boolean;
  std::optional<std::uint32_t> element_count;
  std::optional<std::vector<FormKey>> object_elements;
  std::optional<std::vector<std::vector<std::optional<FormKey>>>> struct_member_objects;
};

struct Script {
  std::string name;
  std::uint8_t flags{0};
  std::vector<ScriptProperty> properties;
};

struct Scripts {
  VmadScripts raw;
  std::vector<Script> scripts;
};

// XLIG offset 16 holds the near clip and offset 20 the volumetric intensity.
struct PlacedLightData {
  float fov{0.0f};
  float fade{0.0f};
  float end_distance_cap{0.0f};
  float shadow_depth_bias{0.0f};
  std::optional<float> near_clip;
  std::optional<float> volumetric_intensity;
};

struct PlacedReferenceData {
  Signature signature{};
  std::optional<FormKey> base;
  std::optional<Vec3> position;
  std::optional<Vec3> rotation;
  std::optional<float> scale;
  std::optional<FormKey> layer;
  std::optional<FormKey> encounter_zone;
  std::optional<FormKey> emittance;
  std::optional<float> radius;
  std::optional<PlacedLightData> light_data;
  std::optional<FormKey> location_reference;
  std::vector<FormKey> location_ref_types;
  std::optional<EnableParent> enable_parent;
  std::optional<Ownership> ownership;
  std::optional<std::int32_t> faction_rank;
  std::vector<LinkedReference> linked_references;
  std::optional<std::uint8_t> activate_parent_flags;
  std::vector<ActivateParent> activate_parents;
  std::optional<std::string_view> comments;
  bool ignored_by_sandbox{false};
  bool open_by_default{false};
  bool linked_ref_transient{false};
  bool multi_bound_primitive{false};
  std::optional<MapMarker> map_marker;
  std::optional<Teleport> teleport;
  std::optional<LockData> lock;
  std::optional<Primitive> primitive;
  std::optional<Spline> spline;
  std::vector<Portal> portals;
  std::optional<SizePositionRotation> room_portal;
  std::optional<RoomBounds> room;
  std::vector<Patrol> patrols;
  std::optional<FormKey> attach_ref;
  std::optional<std::int32_t> count;
  std::optional<std::int32_t> level_modifier;
  std::optional<std::uint32_t> health;
  std::optional<float> head_tracking_weight;
  std::optional<std::uint32_t> action_flags;
  std::optional<FormKey> multibound_reference;
  std::optional<std::array<std::uint8_t, 2>> alpha;
  std::optional<Scripts> scripts;
};

using fo4::is_placed_reference_signature;

// REFR, ACHR and the placed trap/projectile/hazard family; throws WorldDecodeError when malformed.
PlacedReferenceData decode_placed_reference(const Environment& env, const RecordRef& ref);

std::optional<std::string_view> primary_model_path(const RecordRef& ref) noexcept;

}  // namespace fo4::env

namespace fo4::env {

enum class PackageProcedureKind : std::uint8_t { container, leaf };

enum class PackageBranchType : std::uint8_t {
  procedure = 0,
  sequence = 1,
  stacked = 2,
  simultaneous = 3,
  random = 4,
  random_percent = 5
};

struct PackageFlagOverride {
  std::uint32_t set_flags{0};
  std::uint32_t clear_flags{0};
  std::uint16_t set_interrupt_flags{0};
  std::uint16_t clear_interrupt_flags{0};
  std::uint8_t preferred_speed{0};
};

struct PackageTopic {
  std::uint32_t type{0};
  std::uint32_t value{0};
  std::optional<FormKey> form;
  std::string subtype;
};

struct PackageProcedureNode {
  PackageProcedureKind kind{PackageProcedureKind::leaf};
  PackageBranchType branch_type{PackageBranchType::procedure};
  std::string name;
  std::uint32_t condition_count{0};
  std::uint32_t child_count{0};
  std::optional<std::uint32_t> flags;
  std::optional<std::uint32_t> leaf_flags;
  std::optional<PackageFlagOverride> flag_override;
  std::vector<std::uint8_t> input_bindings;
  std::vector<CtdaCondition> conditions;
  std::size_t opaque_begin{0}, opaque_end{0};
  std::vector<std::size_t> children;
  std::size_t begin{0}, end{0};
  std::size_t condition_begin{0}, condition_end{0};
  std::size_t children_anchor{0};
  std::size_t prcb_index{0};
};

enum class PackageInputValueKind : std::uint8_t {
  none, boolean, integer, real, reference, target, location, object_list, topic
};

struct PackageDataInput {
  std::string type_name;
  std::size_t subrecord_begin{0}, subrecord_end{0};
  std::size_t value_index{0};
  std::size_t id_index{0}, id_end{0};
  Signature value_tag{};
  PackageInputValueKind kind{PackageInputValueKind::none};
  std::uint8_t index{0};
  bool boolean{false};
  std::int32_t integer{0};
  std::uint32_t integer_raw{0};
  float real{0.0f};
  std::string display_name;
  std::optional<std::uint32_t> input_flags;
  std::optional<FormKey> form;
  std::optional<PackageLocation> location;
  std::optional<PackageTarget> target;
  std::optional<PackageTopic> topic;
  bool from_template{false};
};

struct PackageProcedureTree {
  bool decoded{false};
  std::size_t region_begin{0}, region_end{0};
  std::vector<PackageDataInput> inputs;
  std::optional<std::uint8_t> next_input_id;
  std::vector<PackageProcedureNode> nodes;
  std::uint32_t version{0};
  std::optional<FormKey> template_package;
  bool resolved_from_template{false};
};

enum class PackageLocationType : std::int32_t {
  near_reference, in_cell, near_package_start, near_editor_location, search_result_4, search_result_5,
  near_linked_reference, package_location_7, quest_alias_8, location_handle_9, named_special_reference,
  data_input_id_match, near_self, editor_location_cell, alias_collection_item
};

enum class PackageTargetType : std::int32_t {
  specific_reference, object_id, object_type, linked_reference, quest_reference_alias,
  special_reference, self, keyword, alias_collection_item
};

enum class PackageInputMutationStatus {
  updated,
  unchanged,
  record_missing,
  not_a_package,
  undecodable,
  unknown_input_type,
  input_id_missing,
  duplicate_input_id,
  kind_mismatch,
  payload_size_invalid,
  payload_layout_undetermined,
  payload_tag_mismatch,
  procedure_tree_present,
  no_free_input_id,
};

struct PackageInputValue {
  PackageInputValueKind kind{PackageInputValueKind::boolean};
  bool boolean{false};
  std::int32_t integer{0};
  float real{0.0f};
  std::vector<std::byte> payload;
};

const char* package_location_type_name(PackageLocationType type);
const char* package_target_type_name(PackageTargetType type);
const char* package_procedure_name(std::size_t index);

PackageProcedureTree decode_package_procedure(const Record& record);
PackageProcedureTree decode_package_procedure(const Environment& env, const RecordRef& ref);
PackageProcedureTree resolve_package_procedure(const Environment& env, const RecordRef& ref);
std::optional<std::uint32_t> expected_input_count(std::string_view leaf_name);
bool is_known_procedure(std::string_view name);
bool is_known_branch(std::string_view name);
std::optional<PackageInputValueKind> package_input_value_kind(std::string_view type_name);

PackageInputMutationStatus add_package_data_input(Plugin& plugin,
                                                  const FormKey& record_key,
                                                  std::string_view type_name,
                                                  const PackageInputValue& value);

PackageInputMutationStatus set_package_data_input(Plugin& plugin,
                                                  const FormKey& record_key,
                                                  std::uint8_t id,
                                                  const PackageInputValue& value);

PackageInputMutationStatus remove_package_data_input(Plugin& plugin,
                                                     const FormKey& record_key,
                                                     std::uint8_t id);

enum class PackageTreeMutationStatus {
  updated,
  unchanged,
  record_missing,
  not_a_package,
  undecodable,
  index_out_of_range,
  not_a_container,
  not_a_leaf,
  root_node,
  unknown_procedure,
  leaf_payload_undetermined,
  input_id_conflict,
  reference_orphaned,
  templated_package,
  input_creation_failed,
  tree_full,
};

inline constexpr std::size_t package_tree_max_depth = 64;

const char* package_tree_mutation_status_message(PackageTreeMutationStatus status);

// Constraint: the tree is rebuilt from the decoded model and every branch count is recomputed.
PackageTreeMutationStatus add_package_procedure_node(Plugin& plugin,
                                                     const FormKey& record_key,
                                                     std::size_t parent_index,
                                                     std::string_view procedure,
                                                     std::size_t* out_node_index = nullptr);

PackageTreeMutationStatus remove_package_procedure_node(Plugin& plugin,
                                                        const FormKey& record_key,
                                                        std::size_t node_index);

enum class TravelPackageStatus {
  created,
  invalid_editor_id,
  location_unsupported,
  location_form_missing,
  location_form_unexpected,
  speed_invalid,
  form_unresolvable,
};

struct TravelPackageOptions {
  PackageLocationType location_type{PackageLocationType::near_reference};
  std::optional<FormKey> location_form;
  std::int32_t radius{0};
  std::uint8_t preferred_speed{1};
  bool prefer_preferred_path{false};
  bool use_soft_radius{false};
  bool ignore_marker_orientation{false};
};

struct TravelPackageResult {
  TravelPackageStatus status;
  FormKey key;
};

TravelPackageResult create_travel_package(Plugin& plugin,
                                          std::string_view editor_id,
                                          const TravelPackageOptions& options);

const char* travel_package_status_message(TravelPackageStatus status);

}
