#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/hkx/packfile.hpp"

namespace fo4::hkx {

// Invariant: a node keeps the packfile object index, so a caller can jump from the graph to the typed object view.
struct HkxBehaviorNode {
  std::size_t object{0};
  std::string class_name;
  std::uint32_t offset{0};
  std::size_t size{0};
  bool layout_known{false};
  std::size_t references_out{0};
  std::size_t references_in{0};
};

// Constraint: a link exists only between two behavior objects, because a link to anything else is not a graph edge.
struct HkxBehaviorLink {
  std::size_t from{0};
  std::size_t to{0};
  std::string member;
};

struct HkxBehaviorGraph {
  std::size_t object_count{0};
  std::size_t matched{0};
  std::vector<std::string> classes;
  std::vector<HkxBehaviorNode> nodes;
  std::vector<HkxBehaviorLink> links;
  std::vector<std::string> diagnostics;
};

// Requires every object class name to start with hkb for a behavior object; other classes stay in the packfile view.
HkxStatus inspect_behavior(const HkxPackfile& packfile, std::size_t limit, HkxBehaviorGraph& out);

}  // namespace fo4::hkx

namespace fo4::hkx {

// Invariant: values follow the hkbVariableInfo type enum, so an unknown file value is kept as read and never remapped.
enum class HkxVariableType : std::int8_t {
  Bool = 0,
  Int8 = 1,
  Int16 = 2,
  Int32 = 3,
  Real = 4,
  Pointer = 5,
  Vector3 = 6,
  Vector4 = 7,
  Quaternion = 8,
};

// Invariant: values 4 and up name a generator class that has no table of its own, so kind_index is 0 for them; the edges table holds their children.
enum class HkxGraphNodeKind : std::uint8_t {
  Other = 0,
  StateMachine = 1,
  Blender = 2,
  Clip = 3,
  Selector = 4,
  Layer = 5,
  PoseMatching = 6,
  ModifierGenerator = 7,
  StateTagging = 8,
  CyclicBlendTransition = 9,
  OffsetAnimation = 10,
  BehaviorGraphSwap = 11,
  BoneSwitch = 12,
  BehaviorReference = 13,
  GamebryoSequence = 14,
  DynamicAnimationTagging = 15,
  ReferencePose = 16,
};

// Invariant: Wrapped is the one generator a wrapper plays by default; Selected, Layer, BoneSwitchChild and BlendChild are list entries and keep their list index in slot.
enum class HkxGraphEdgeRole : std::uint8_t {
  Wrapped = 1,
  OffsetClip = 2,
  Selected = 3,
  Layer = 4,
  BoneSwitchChild = 5,
  BlendChild = 6,
};

enum class HkxGraphConditionKind : std::uint8_t { None = 0, Expression = 1, String = 2, Other = 3 };

enum class HkxGraphOwnerKind : std::uint8_t { StateMachine = 1, State = 2, Blender = 3, BlendChild = 4, Clip = 5 };

struct HkxGraphEvent {
  std::string name;
  std::uint32_t flags{0};
};

// Invariant: word is the file's 32-bit initial value; int_value and real_value are two views of it, and vector holds the quad it indexes for the vector and quaternion types.
struct HkxGraphVariable {
  std::string name;
  std::int8_t type{0};
  std::int16_t role{0};
  std::uint16_t role_flags{0};
  std::uint32_t word{0};
  std::int32_t int_value{0};
  float real_value{0.0f};
  std::array<float, 4> vector{};
  bool has_vector{false};
};

// Invariant: object indexes the packfile's object list; kind_index indexes the matching table below for a state machine, blender or clip, and is 0 for every other kind.
struct HkxGraphNode {
  std::size_t object{0};
  std::string class_name;
  std::string name;
  HkxGraphNodeKind kind{HkxGraphNodeKind::Other};
  std::size_t kind_index{0};
};

struct HkxGraphTimeInterval {
  std::int32_t enter_event_id{-1};
  std::int32_t exit_event_id{-1};
  float enter_time{0.0f};
  float exit_time{0.0f};
};

// Invariant: state is the owning state's index in the states table, or -1 for a state machine wildcard; event_id and the state ids are raw file values.
struct HkxGraphTransition {
  std::size_t state_machine{0};
  std::int32_t state{-1};
  std::int32_t event_id{-1};
  std::int32_t to_state_id{0};
  std::int32_t from_nested_state_id{0};
  std::int32_t to_nested_state_id{0};
  std::int16_t priority{0};
  std::uint16_t flags{0};
  HkxGraphTimeInterval trigger_interval;
  HkxGraphTimeInterval initiate_interval;
  std::int32_t effect_node{-1};
  HkxGraphConditionKind condition_kind{HkxGraphConditionKind::None};
  std::string condition;
  std::string condition_class;
  // Invariant: offset is the row's byte offset in the data section and array_object the packfile object holding the row array; locators for an editor, not file values.
  std::size_t offset{0};
  std::size_t array_object{0};
};

// Invariant: a state's transitions are the contiguous run first_transition..first_transition + transition_count of the transitions table.
struct HkxGraphState {
  std::size_t state_machine{0};
  std::string name;
  std::int32_t state_id{0};
  float probability{1.0f};
  bool enable{true};
  std::int32_t generator_node{-1};
  std::size_t first_transition{0};
  std::size_t transition_count{0};
  // Invariant: object is the packfile object index of the state info, a locator for an editor.
  std::size_t object{0};
};

// Invariant: state indexes the states table; exit is false for an enterNotifyEvents row and true for an exitNotifyEvents row; event_id is the raw file value; payload is the hkbStringEventPayload text, empty for no payload or another payload class; rows of one state keep file order.
struct HkxGraphNotify {
  std::size_t state{0};
  bool exit{false};
  std::int32_t event_id{-1};
  std::string payload;
};

// Invariant: states and wildcards are contiguous runs of their tables; the *_event_id members and sync_variable_index are raw file values, so a consumer range-checks them against the events and variables tables.
struct HkxGraphStateMachine {
  std::size_t node{0};
  std::int32_t start_state_id{0};
  std::int32_t change_event_id{-1};
  std::int32_t return_to_previous_event_id{-1};
  std::int32_t random_transition_event_id{-1};
  std::int32_t next_higher_event_id{-1};
  std::int32_t next_lower_event_id{-1};
  std::int32_t sync_variable_index{-1};
  std::int8_t start_state_mode{0};
  std::int8_t self_transition_mode{0};
  std::size_t first_state{0};
  std::size_t state_count{0};
  std::size_t first_wildcard{0};
  std::size_t wildcard_count{0};
  // Invariant: set when startStateIdSelector points at an object, so the file does not choose the start state alone.
  bool has_start_state_selector{false};
};

struct HkxGraphVariableBound {
  std::uint32_t min_word{0};
  std::uint32_t max_word{0};
  std::int32_t min_int{0};
  std::int32_t max_int{0};
  float min_real{0.0f};
  float max_real{0.0f};
};

struct HkxGraphCharacterProperty {
  std::int8_t type{0};
  std::int16_t role{0};
  std::uint16_t role_flags{0};
};

// Invariant: weight_variable is the variable index bound to the child's weight, -1 when the stored weight is the value; contribution is the static share and is only meaningful when the owning blender is resolved.
struct HkxGraphBlendChild {
  std::size_t blender{0};
  std::int32_t generator_node{-1};
  float weight{0.0f};
  float world_from_model_weight{0.0f};
  bool has_bone_weights{false};
  std::vector<float> bone_weights;
  std::int32_t weight_variable{-1};
  float contribution{0.0f};
  // Invariant: object is the packfile object index of the blend child info, a locator for an editor.
  std::size_t object{0};
};

// Invariant: resolved means every contribution is fixed by the file: no variable drives the blend parameter or a weight, no bone weights, no flag beyond parametric and no subtractive last child.
struct HkxGraphBlender {
  std::size_t node{0};
  float blend_parameter{0.0f};
  float min_cyclic_blend_parameter{0.0f};
  float max_cyclic_blend_parameter{0.0f};
  std::int16_t index_of_sync_master_child{-1};
  std::int16_t flags{0};
  bool parametric{false};
  bool subtract_last_child{false};
  std::int32_t blend_parameter_variable{-1};
  bool resolved{false};
  std::size_t first_child{0};
  std::size_t child_count{0};
};

// Invariant: node is the hkbBlendingTransitionEffect's index in the nodes table, so a transition's effect_node matches it; flags, end_mode and blend_curve are the file's raw values.
struct HkxGraphEffect {
  std::size_t node{0};
  float duration{0.0f};
  float start_fraction{0.0f};
  std::uint16_t flags{0};
  std::int8_t end_mode{0};
  std::int8_t blend_curve{0};
};

struct HkxGraphSequence {
  std::size_t node{0};
  std::string sequence;
  std::int8_t blend_mode_function{0};
  float percent{0.0f};
  std::int8_t use_time_percentage{0};
  float time_percent{0.0f};
};

struct HkxGraphClipTrigger {
  float local_time{0.0f};
  std::int32_t event_id{-1};
  bool relative_to_end_of_clip{false};
  bool acyclic{false};
  bool is_annotation{false};
  std::string payload;
};

struct HkxGraphClip {
  std::size_t node{0};
  std::string animation;
  std::string animation_bundle;
  std::int8_t mode{0};
  std::uint8_t flags{0};
  float start_time{0.0f};
  float playback_speed{1.0f};
  float crop_start{0.0f};
  float crop_end{0.0f};
  float enforced_duration{0.0f};
  std::int16_t animation_binding_index{-1};
  std::vector<HkxGraphClipTrigger> triggers;
};

// Invariant: generator_count is the raw length of the generators array, null slots included, and selected_generator_index is the file's raw value.
struct HkxGraphSelector {
  std::size_t node{0};
  std::int16_t selected_generator_index{0};
  std::size_t generator_count{0};
  std::size_t null_generator_count{0};
  bool has_index_selector{false};
  bool selected_index_can_change_after_activate{true};
  std::int32_t generator_changed_transition_effect{-1};
};

struct HkxGraphLayer {
  std::size_t node{0};
  std::int32_t slot{0};
  std::int32_t generator_node{-1};
  float weight{1.0f};
  float fade_in_duration{0.0f};
  float fade_out_duration{0.0f};
  std::int32_t on_event_id{-1};
  std::int32_t off_event_id{-1};
  bool on_by_default{false};
  bool use_motion{true};
  bool force_full_fade_durations{false};
  bool has_bone_weights{false};
  std::vector<float> bone_weights;
};

struct HkxGraphLayerGenerator {
  std::size_t node{0};
  std::int16_t index_of_sync_master_child{-1};
  std::uint16_t flags{0};
  std::size_t first_layer{0};
  std::size_t layer_count{0};
};

struct HkxGraphPoseMatching {
  std::size_t node{0};
  std::size_t blender{0};
  std::array<float, 4> world_from_model_rotation{0.0f, 0.0f, 0.0f, 1.0f};
  float blend_speed{1.0f};
  float min_speed_to_switch{0.2f};
  float min_switch_time_no_error{0.2f};
  float min_switch_time_full_error{0.0f};
  std::int32_t start_playing_event_id{-1};
  std::int32_t start_matching_event_id{-1};
  std::int16_t root_bone_index{-1};
  std::int16_t other_bone_index{-1};
  std::int16_t another_bone_index{-1};
  std::int16_t pelvis_index{-1};
  std::int8_t mode{0};
};

struct HkxGraphCyclicBlendTransition {
  std::size_t node{0};
  std::int32_t event_to_freeze_blend_value{-1};
  std::int32_t event_to_cross_blend{-1};
  std::int32_t transition_out_event{-1};
  std::int32_t transition_in_event{-1};
  float blend_parameter{0.0f};
  float transition_duration{0.4f};
  std::int8_t blend_curve{0};
};

struct HkxGraphOffsetAnimation {
  std::size_t node{0};
  float offset_variable{0.0f};
  float offset_range_start{0.0f};
  float offset_range_end{1.0f};
};

struct HkxGraphStateTagging {
  std::size_t node{0};
  std::int32_t state_to_set_as{0};
  std::int32_t priority{0};
};

// Invariant: owner_index indexes the table named by owner_kind; variable_index is the file's variableIndex, -1 for none.
struct HkxGraphBinding {
  HkxGraphOwnerKind owner_kind{HkxGraphOwnerKind::StateMachine};
  std::size_t owner_index{0};
  std::string member_path;
  std::int32_t variable_index{-1};
  std::int8_t bit_index{-1};
  std::int8_t binding_type{0};
};

// Invariant: parent and child are valid indexes in the nodes table; the edges of one parent are contiguous, ordered by slot, and parents follow node order; weight is the stored weight for Layer and BlendChild and 0 for the other roles; has_bone_weights is set when the list entry points at a bone weight array.
struct HkxGraphEdge {
  std::size_t parent{0};
  std::int32_t child{-1};
  HkxGraphEdgeRole role{HkxGraphEdgeRole::Wrapped};
  std::int32_t slot{0};
  float weight{0.0f};
  bool has_bone_weights{false};
};

// Invariant: offset is the data-section offset of an object pointer that did not resolve; wrong_class is false for a target that is not an object start and true for an object of another class; diagnostic indexes the diagnostics line that carries the text, or k_no_diagnostic when the line was cut by the limit.
struct HkxGraphPointerFault {
  static constexpr std::size_t k_no_diagnostic = static_cast<std::size_t>(-1);
  std::size_t offset{0};
  bool wrong_class{false};
  std::size_t diagnostic{k_no_diagnostic};
  std::string message;
};

// Invariant: an event or variable index read from an object the tables above do not decode; object indexes the packfile's object list and member is the "Class.path" of the slot; negative values are never kept.
struct HkxGraphObjectSlot {
  std::size_t object{0};
  std::string member;
  std::int32_t value{0};
};

// Invariant: node, generator and effect indexes and the table runs are validated (valid or -1); event ids, variable indexes and state ids are raw file values that may point outside their tables.
struct HkxGraphModel {
  std::string graph_name;
  std::int32_t root_node{-1};
  std::vector<HkxGraphEvent> events;
  std::vector<HkxGraphVariable> variables;
  std::vector<HkxGraphNode> nodes;
  std::vector<HkxGraphStateMachine> state_machines;
  std::vector<HkxGraphState> states;
  std::vector<HkxGraphTransition> transitions;
  std::vector<HkxGraphNotify> notifies;
  std::vector<HkxGraphBlender> blenders;
  std::vector<HkxGraphBlendChild> blend_children;
  std::vector<HkxGraphClip> clips;
  std::vector<HkxGraphSelector> selectors;
  std::vector<HkxGraphLayerGenerator> layer_generators;
  std::vector<HkxGraphLayer> layers;
  std::vector<HkxGraphPoseMatching> pose_matchers;
  std::vector<HkxGraphCyclicBlendTransition> cyclic_blend_transitions;
  std::vector<HkxGraphOffsetAnimation> offset_animations;
  std::vector<HkxGraphStateTagging> state_taggings;
  std::vector<HkxGraphEffect> effects;
  std::vector<HkxGraphSequence> sequences;
  std::vector<HkxGraphBinding> bindings;
  std::vector<HkxGraphEdge> edges;
  std::vector<std::string> behavior_references;
  std::vector<float> attribute_defaults;
  std::vector<HkxGraphVariableBound> variable_bounds;
  std::vector<HkxGraphCharacterProperty> character_properties;
  std::vector<std::string> diagnostics;
  // Invariant: raw lengths of the parallel tables as stored, because events and variables are padded to the longer of names and infos; variable_value_count is k_no_value_set when the file has no initial value set.
  static constexpr std::size_t k_no_value_set = static_cast<std::size_t>(-1);
  std::size_t event_name_count{0};
  std::size_t event_info_count{0};
  std::size_t variable_name_count{0};
  std::size_t variable_info_count{0};
  std::size_t variable_value_count{k_no_value_set};
  std::size_t variable_bounds_count{0};
  std::vector<HkxGraphPointerFault> pointer_faults;
  // Invariant: variable slots exclude the binding sets already decoded into the bindings table.
  std::vector<HkxGraphObjectSlot> object_event_slots;
  std::vector<HkxGraphObjectSlot> object_variable_slots;
};

// Requires an x64 packfile whose behaviour classes match the generated layout signatures; a file with no hkbBehaviorGraph comes back as MissingObject.
HkxStatus read_behavior_model(const HkxPackfile& packfile, HkxGraphModel& out);

// Constraint: non-parametric shares are max(0, weight) over their sum; parametric shares interpolate the two weights around the parameter, clamping to the ends; a non-finite parameter or an empty sum gives zeros.
std::vector<float> blend_contributions(std::span<const float> weights, bool parametric, float parameter);

}  // namespace fo4::hkx

namespace fo4::hkx {

struct HkxBehaviorClip {
  std::string generator;
  std::string animation;
  std::int8_t mode{0};
  float playback_speed{1.0f};
};

// Requires an x64 packfile; a file with no hkbClipGenerator object comes back as MissingObject.
HkxStatus read_behavior_clips(const HkxPackfile& packfile, std::vector<HkxBehaviorClip>& out);

struct HkxClipRole {
  std::string role;
  std::string entry;
  bool loop{false};
  float playback_speed{1.0f};
};

// Constraint: a role comes from the animation file name only, never from the generator name.
std::string_view clip_role_of(std::string_view animation);

// Constraint: the first clip in packfile order wins each role; entries are lowercase `/` archive paths ending .hkx.
std::vector<HkxClipRole> resolve_clip_roles(std::span<const HkxBehaviorClip> clips, std::string_view animation_root,
                                            std::string_view directory);

}  // namespace fo4::hkx

namespace fo4::hkx {

enum class HkxGraphIssueSeverity : std::uint8_t { Error = 0, Warning = 1 };

// Invariant: table names the model table index points into ("events", "states", "transitions", ...) and is empty for a graph-level issue; "objects" indexes the packfile's object list and "pointers" is a data-section offset, neither a model table; code is a stable dotted name a consumer may switch on.
struct HkxGraphIssue {
  HkxGraphIssueSeverity severity{HkxGraphIssueSeverity::Error};
  std::string code;
  std::string table;
  std::size_t index{0};
  std::string message;
};

struct HkxGraphValidation {
  std::vector<HkxGraphIssue> issues;
  std::size_t errors{0};
  std::size_t warnings{0};
};

// Requires a model from read_behavior_model; an Error is a reference or table fact the engine cannot resolve, a Warning one that may be intended.
HkxGraphValidation validate_behavior_model(const HkxGraphModel& model);

}  // namespace fo4::hkx

namespace fo4::hkx {

enum class HkxHitKind : std::uint8_t { Object = 0, Class, Event, Variable, Asset, Name, Field };

// Invariant: this is the one spelling of a hit kind for every consumer.
const char* hkx_hit_kind_name(HkxHitKind kind);

// Invariant: text is at most kSearchTextLimit characters; object is -1 when the hit is not tied to one object.
inline constexpr std::size_t kSearchTextLimit = 500;

struct HkxSearchHit {
  HkxHitKind kind{HkxHitKind::Name};
  std::string text;
  std::int32_t object{-1};
};

struct HkxSearchResult {
  std::vector<HkxSearchHit> hits;
  bool truncated{false};
};

// Constraint: an empty query returns no hits; matching ignores ASCII case; a "#N" query also matches object index N; limit 0 means no hits are kept; a value hit reads only members the generated layout types as written scalars, strings and their arrays, and its text is "Class.path = value".
HkxStatus search_symbols(const HkxPackfile& packfile, std::string_view query, std::size_t limit, HkxSearchResult& out);

enum class HkxEventSite : std::uint8_t {
  ClipTrigger = 0,
  StateMachineChange,
  StateMachineReturnToPrevious,
  StateMachineRandomTransition,
  StateMachineNextHigher,
  StateMachineNextLower,
  Transition,
  TriggerEnter,
  TriggerExit,
  InitiateEnter,
  InitiateExit,
  ObjectMember,
};

const char* hkx_event_site_name(HkxEventSite site);

// Invariant: node indexes the model's nodes table; state indexes the states table, -1 for a wildcard or a non-transition site; object and member are set only for an ObjectMember site, where object is the packfile object index and member the "Class.path" of the event slot.
struct HkxEventSiteRow {
  HkxEventSite site{HkxEventSite::ClipTrigger};
  std::int32_t node{-1};
  std::int32_t state{-1};
  std::string owner;
  std::int32_t object{-1};
  std::string member;
};

// Invariant: in_range is false for an id outside the events table, whose name stays empty; an in-range event with no site only has no decoded site.
struct HkxEventUsage {
  std::int32_t event_id{0};
  std::string name;
  bool in_range{true};
  std::vector<HkxEventSiteRow> sites;
};

struct HkxVariableSiteRow {
  HkxGraphOwnerKind owner_kind{HkxGraphOwnerKind::StateMachine};
  std::size_t owner_index{0};
  std::string member_path;
};

struct HkxVariableUsage {
  std::int32_t variable_index{0};
  std::string name;
  bool in_range{true};
  std::vector<HkxVariableSiteRow> sites;
};

// Invariant: incoming counts transitions of the same machine, wildcards included, whose to_state_id equals this state's id.
struct HkxStateUsage {
  std::size_t state{0};
  std::string name;
  std::int32_t state_id{0};
  std::size_t state_machine{0};
  std::size_t incoming{0};
  std::size_t outgoing{0};
  bool is_start{false};
};

struct HkxSymbolUsage {
  std::vector<HkxEventUsage> events;
  std::vector<HkxVariableUsage> variables;
  std::vector<HkxStateUsage> states;
};

// Constraint: covers the event sites read_behavior_model decodes only; the sites collect_object_event_sites adds are separate, so a missing site proves nothing about use.
void collect_symbol_usage(const HkxGraphModel& model, HkxSymbolUsage& out);

// Requires usage from collect_symbol_usage of the model read from this packfile; adds the event slots of objects the model does not decode, found only through the generated layout table (struct members typed hkbEventProperty or hkbEvent, and the listed event id members). A class with no layout, or a slot the table does not type, adds nothing, so the usage stays partial.
void collect_object_event_sites(const HkxPackfile& packfile, HkxSymbolUsage& usage);

// Requires decoded_binding_sets to hold the object indexes of the binding sets the model already decoded, so their rows are not read twice; variables may be null. Reads event slots as collect_object_event_sites does and, for variables, hkbExpressionData.assignmentVariableIndex and the variableIndex of a graph-variable binding (bindingType 0); negative values are dropped.
void collect_object_slots(const HkxPackfile& packfile, std::span<const std::size_t> decoded_binding_sets,
                          std::vector<HkxGraphObjectSlot>& events, std::vector<HkxGraphObjectSlot>* variables);

}  // namespace fo4::hkx

namespace fo4::hkx {

enum class HkxBehaviorEditKind : std::uint8_t {
  SetTransition = 1,
  AddTransition = 2,
  RemoveTransition = 3,
  AddEvent = 4,
  RenameEvent = 5,
  SetEventFlags = 6,
  RemoveEvent = 7,
  AddVariable = 8,
  RemoveVariable = 9,
  SetClipAnimation = 10,
  RenameVariable = 11,
  SetStartState = 12,
  AddState = 13,
  RemoveState = 14,
  SetBinding = 15,
  AddBinding = 16,
  RemoveBinding = 17,
  SetGeneratorField = 18,
  AddBlendChild = 19,
  RemoveBlendChild = 20,
  AddSelectorChild = 21,
  RemoveSelectorChild = 22,
  RemoveSubtree = 23,
  AddClipNode = 24,
  AddBlenderNode = 25,
  AddSelectorNode = 26,
  AddModifierNode = 27,
};

// Invariant: state is an index in the states table, or -1 for the wildcard run of state_machine; index is the row inside that run (AddTransition inserts before it, so index == run size appends), the event, variable or clip index; transition supplies every field of Set and Add except its condition, which is kept on Set and empty on Add. AddVariable takes the variable type in flags (0 to 4) and the name in name; value is a state id (SetStartState, AddState) and node the generator node index of AddState; RemoveState names the state in state, an index in the states table. SetBinding and RemoveBinding name a row by index in the bindings table and SetBinding takes the variable in value; AddBinding names the owner by kind in flags (an HkxGraphOwnerKind value) and index, the member path in name and the variable in value.
// Invariant: SetGeneratorField names the owner by kind in flags (Blender, BlendChild or Clip of HkxGraphOwnerKind) and the table index in index, the member in name; a real member takes real (NaN means not given) and an integer member takes value.
// Invariant: AddBlendChild names the blender by index in the blenders table in index, the generator node in node and the weight in real, and appends the child last; RemoveBlendChild names the child by index in the blend children table; AddSelectorChild names the selector node in node and the generator node in value, and appends; RemoveSelectorChild names the child by the index of its Selected edge in the edges table; RemoveSubtree names the generator node in node. The sync master and selected indexes are renumbered only by a removal before them and a removal of the sync master or selected child is refused.
struct HkxBehaviorEdit {
  HkxBehaviorEditKind kind{HkxBehaviorEditKind::SetTransition};
  std::size_t state_machine{0};
  std::int32_t state{-1};
  std::size_t index{0};
  HkxGraphTransition transition;
  std::string name;
  std::string secondary_name;
  std::uint32_t flags{0};
  std::int32_t value{0};
  std::int32_t node{-1};
  float real{std::numeric_limits<float>::quiet_NaN()};
};

// Invariant: ok is false whenever refusal is set, and refused_edit is the position in the edit list of the edit that was refused; before and after hold the validation of the source and of the result.
struct HkxBehaviorEditReport {
  bool ok{false};
  std::string refusal;
  std::size_t refused_edit{0};
  std::size_t applied{0};
  HkxGraphValidation before;
  HkxGraphValidation after;
};

// Requires a packfile read_behavior_model accepts. Constraint: source is never changed and out is assigned only when ok; edits apply in order to a private copy, each addressing the graph as the previous edit left it, and the result is refused when any validation code has more errors than in the source.
HkxBehaviorEditReport apply_behavior_edits(std::span<const std::byte> source, std::span<const HkxBehaviorEdit> edits,
                                           std::vector<std::byte>& out);

}  // namespace fo4::hkx
