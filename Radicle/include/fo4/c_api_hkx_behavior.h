#pragma once

#include "fo4/c_api.h"
#include "fo4/c_api_hkx.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Requires a behaviour packfile read by radicle_hkx_read; node, generator and effect indexes are valid or -1, event ids and variable indexes are raw file values. */
typedef struct radicle_hkx_behavior_summary {
  int32_t root_node;
  size_t event_count;
  size_t variable_count;
  size_t node_count;
  size_t state_machine_count;
  size_t state_count;
  size_t transition_count;
  size_t blender_count;
  size_t blend_child_count;
  size_t clip_count;
  size_t binding_count;
  size_t diagnostic_count;
} radicle_hkx_behavior_summary;

typedef struct radicle_hkx_behavior_event_info {
  uint32_t flags;
} radicle_hkx_behavior_event_info;

/* Invariant: type is the hkbVariableInfo enum (0 bool, 1 int8, 2 int16, 3 int32, 4 real, 5 pointer, 6 vector3, 7 vector4, 8 quaternion); word is the 32-bit initial value, int_value and real_value are two views of it, and vector is set only when has_vector is 1. */
typedef struct radicle_hkx_behavior_variable_info {
  int32_t type;
  int32_t role;
  uint32_t role_flags;
  uint32_t word;
  int32_t int_value;
  float real_value;
  int32_t has_vector;
  float vector[4];
} radicle_hkx_behavior_variable_info;

/* Invariant: object indexes the packfile's object list; kind is 0 other, 1 state machine, 2 blender, 3 clip, 4 manual selector, 5 layer generator, 6 pose matching, 7 modifier generator, 8 state tagging, 9 cyclic blend transition, 10 offset animation, 11 behavior graph swap, 12 bone switch, 13 behavior reference, 14 gamebryo sequence, 15 dynamic animation tagging or 16 reference pose; kind_index indexes the table of kinds 1 to 3 and is 0 for every other kind. */
typedef struct radicle_hkx_behavior_node_info {
  size_t object;
  int32_t kind;
  size_t kind_index;
} radicle_hkx_behavior_node_info;

/* Invariant: the states and wildcard transitions are contiguous runs of the state and transition tables. */
typedef struct radicle_hkx_behavior_state_machine_info {
  size_t node;
  int32_t start_state_id;
  int32_t change_event_id;
  int32_t return_to_previous_event_id;
  int32_t random_transition_event_id;
  int32_t next_higher_event_id;
  int32_t next_lower_event_id;
  int32_t sync_variable_index;
  int32_t start_state_mode;
  int32_t self_transition_mode;
  size_t first_state;
  size_t state_count;
  size_t first_wildcard;
  size_t wildcard_count;
} radicle_hkx_behavior_state_machine_info;

typedef struct radicle_hkx_behavior_state_info {
  size_t state_machine;
  int32_t state_id;
  float probability;
  int32_t enable;
  int32_t generator_node;
  size_t first_transition;
  size_t transition_count;
} radicle_hkx_behavior_state_info;

/* Invariant: state is the owning state's index in the state table, -1 for a state machine wildcard; condition_kind is 0 none, 1 expression, 2 string or 3 another class, and only kinds 1 and 2 carry condition text. */
typedef struct radicle_hkx_behavior_transition_info {
  size_t state_machine;
  int32_t state;
  int32_t event_id;
  int32_t to_state_id;
  int32_t from_nested_state_id;
  int32_t to_nested_state_id;
  int32_t priority;
  uint32_t flags;
  int32_t trigger_enter_event_id;
  int32_t trigger_exit_event_id;
  float trigger_enter_time;
  float trigger_exit_time;
  int32_t initiate_enter_event_id;
  int32_t initiate_exit_event_id;
  float initiate_enter_time;
  float initiate_exit_time;
  int32_t effect_node;
  int32_t condition_kind;
} radicle_hkx_behavior_transition_info;

/* Invariant: resolved is 1 only when the file alone fixes every child's contribution: no binding drives the blend parameter or a weight, no bone weights, no flag beyond parametric, no subtractive last child. */
typedef struct radicle_hkx_behavior_blender_info {
  size_t node;
  float blend_parameter;
  float min_cyclic_blend_parameter;
  float max_cyclic_blend_parameter;
  int32_t index_of_sync_master_child;
  int32_t flags;
  int32_t parametric;
  int32_t subtract_last_child;
  int32_t blend_parameter_variable;
  int32_t resolved;
  size_t first_child;
  size_t child_count;
} radicle_hkx_behavior_blender_info;

/* Invariant: weight_variable is the variable bound to the weight, -1 when none or when the binding is a character property; contribution is the static share and is only meaningful when the blender is resolved. */
typedef struct radicle_hkx_behavior_blend_child_info {
  size_t blender;
  int32_t generator_node;
  float weight;
  float world_from_model_weight;
  int32_t has_bone_weights;
  int32_t weight_variable;
  float contribution;
} radicle_hkx_behavior_blend_child_info;

typedef struct radicle_hkx_behavior_clip_info {
  size_t node;
  int32_t mode;
  uint32_t flags;
  float start_time;
  float playback_speed;
  float crop_start;
  float crop_end;
  float enforced_duration;
  size_t trigger_count;
} radicle_hkx_behavior_clip_info;

typedef struct radicle_hkx_behavior_clip_trigger_info {
  float local_time;
  int32_t event_id;
  int32_t relative_to_end_of_clip;
  int32_t acyclic;
  int32_t is_annotation;
} radicle_hkx_behavior_clip_trigger_info;

/* Invariant: node indexes the node table and equals a transition's effect_node; flags, end_mode and blend_curve are the file's raw hkbBlendingTransitionEffect values; a file with no such effect has zero rows. */
typedef struct radicle_hkx_behavior_effect_info {
  size_t node;
  float duration;
  float start_fraction;
  uint32_t flags;
  int32_t end_mode;
  int32_t blend_curve;
} radicle_hkx_behavior_effect_info;

typedef struct radicle_hkx_behavior_sequence_info {
  size_t node;
  int32_t blend_mode_function;
  float percent;
  int32_t use_time_percentage;
  float time_percent;
} radicle_hkx_behavior_sequence_info;

typedef struct radicle_hkx_behavior_selector_info {
  size_t node;
  int32_t selected_generator_index;
  size_t generator_count;
  size_t null_generator_count;
  int32_t has_index_selector;
  int32_t selected_index_can_change_after_activate;
  int32_t generator_changed_transition_effect;
} radicle_hkx_behavior_selector_info;

/* Invariant: state indexes the state table; exit is 0 for a state's enter notify event and 1 for an exit one; event_id is the raw file value; rows of one state keep file order. */
typedef struct radicle_hkx_behavior_notify_info {
  size_t state;
  int32_t exit;
  int32_t event_id;
} radicle_hkx_behavior_notify_info;

/* Invariant: owner_kind is 1 state machine, 2 state, 3 blender, 4 blend child or 5 clip, and owner_index indexes that table; binding_type is the file's value (0 variable, 1 character property). */
typedef struct radicle_hkx_behavior_binding_info {
  int32_t owner_kind;
  size_t owner_index;
  int32_t variable_index;
  int32_t bit_index;
  int32_t binding_type;
} radicle_hkx_behavior_binding_info;

/* Invariant: parent and child index the node table; role is 1 wrapped default generator, 2 offset clip, 3 selector entry, 4 layer, 5 bone switch child or 6 pose matching child; slot is the entry's index in its parent's list (0 for a single pointer); weight is the stored weight for roles 4 and 6 and 0 otherwise; the edges of one parent are contiguous in slot order. */
typedef struct radicle_hkx_behavior_edge_info {
  size_t parent;
  int32_t child;
  int32_t role;
  int32_t slot;
  float weight;
  int32_t has_bone_weights;
} radicle_hkx_behavior_edge_info;

RADICLE_API radicle_status radicle_hkx_behavior_read_summary(const radicle_hkx* hkx,
                                                             radicle_hkx_behavior_summary* out_summary);
RADICLE_API radicle_status radicle_hkx_behavior_graph_name(const radicle_hkx* hkx,
                                                           uint8_t** out_bytes,
                                                           size_t* out_size);
RADICLE_API radicle_status radicle_hkx_behavior_diagnostic(const radicle_hkx* hkx,
                                                           size_t index,
                                                           uint8_t** out_bytes,
                                                           size_t* out_size);

RADICLE_API radicle_status radicle_hkx_behavior_event_read_info(const radicle_hkx* hkx,
                                                                size_t index,
                                                                radicle_hkx_behavior_event_info* out_info);
RADICLE_API radicle_status radicle_hkx_behavior_event_name(const radicle_hkx* hkx,
                                                           size_t index,
                                                           uint8_t** out_bytes,
                                                           size_t* out_size);

RADICLE_API radicle_status radicle_hkx_behavior_variable_read_info(const radicle_hkx* hkx,
                                                                   size_t index,
                                                                   radicle_hkx_behavior_variable_info* out_info);
RADICLE_API radicle_status radicle_hkx_behavior_variable_name(const radicle_hkx* hkx,
                                                              size_t index,
                                                              uint8_t** out_bytes,
                                                              size_t* out_size);

RADICLE_API radicle_status radicle_hkx_behavior_node_read_info(const radicle_hkx* hkx,
                                                               size_t index,
                                                               radicle_hkx_behavior_node_info* out_info);
RADICLE_API radicle_status radicle_hkx_behavior_node_name(const radicle_hkx* hkx,
                                                          size_t index,
                                                          uint8_t** out_bytes,
                                                          size_t* out_size);
RADICLE_API radicle_status radicle_hkx_behavior_node_class(const radicle_hkx* hkx,
                                                           size_t index,
                                                           uint8_t** out_bytes,
                                                           size_t* out_size);

RADICLE_API radicle_status radicle_hkx_behavior_state_machine_read_info(
    const radicle_hkx* hkx, size_t index, radicle_hkx_behavior_state_machine_info* out_info);
RADICLE_API radicle_status radicle_hkx_behavior_state_machine_has_start_state_selector(
    const radicle_hkx* hkx, size_t index, uint8_t* out_has_selector);

RADICLE_API radicle_status radicle_hkx_behavior_state_read_info(const radicle_hkx* hkx,
                                                                size_t index,
                                                                radicle_hkx_behavior_state_info* out_info);
RADICLE_API radicle_status radicle_hkx_behavior_state_name(const radicle_hkx* hkx,
                                                           size_t index,
                                                           uint8_t** out_bytes,
                                                           size_t* out_size);

RADICLE_API radicle_status radicle_hkx_behavior_notify_count(const radicle_hkx* hkx, size_t* out_count);
RADICLE_API radicle_status radicle_hkx_behavior_notify_read_info(const radicle_hkx* hkx,
                                                                 size_t index,
                                                                 radicle_hkx_behavior_notify_info* out_info);
/* Invariant: the text of an hkbStringEventPayload, empty for no payload or another payload class. */
RADICLE_API radicle_status radicle_hkx_behavior_notify_payload(const radicle_hkx* hkx,
                                                               size_t index,
                                                               uint8_t** out_bytes,
                                                               size_t* out_size);

RADICLE_API radicle_status radicle_hkx_behavior_transition_read_info(const radicle_hkx* hkx,
                                                                     size_t index,
                                                                     radicle_hkx_behavior_transition_info* out_info);
RADICLE_API radicle_status radicle_hkx_behavior_transition_condition(const radicle_hkx* hkx,
                                                                     size_t index,
                                                                     uint8_t** out_bytes,
                                                                     size_t* out_size);
RADICLE_API radicle_status radicle_hkx_behavior_transition_condition_class(const radicle_hkx* hkx,
                                                                           size_t index,
                                                                           uint8_t** out_bytes,
                                                                           size_t* out_size);

RADICLE_API radicle_status radicle_hkx_behavior_blender_read_info(const radicle_hkx* hkx,
                                                                  size_t index,
                                                                  radicle_hkx_behavior_blender_info* out_info);
RADICLE_API radicle_status radicle_hkx_behavior_blend_child_read_info(const radicle_hkx* hkx,
                                                                      size_t index,
                                                                      radicle_hkx_behavior_blend_child_info* out_info);

RADICLE_API radicle_status radicle_hkx_behavior_clip_read_info(const radicle_hkx* hkx,
                                                               size_t index,
                                                               radicle_hkx_behavior_clip_info* out_info);
RADICLE_API radicle_status radicle_hkx_behavior_clip_animation_binding_index(const radicle_hkx* hkx,
                                                                             size_t index,
                                                                             int32_t* out_index);
RADICLE_API radicle_status radicle_hkx_behavior_clip_animation(const radicle_hkx* hkx,
                                                               size_t index,
                                                               uint8_t** out_bytes,
                                                               size_t* out_size);
RADICLE_API radicle_status radicle_hkx_behavior_clip_bundle(const radicle_hkx* hkx,
                                                            size_t index,
                                                            uint8_t** out_bytes,
                                                            size_t* out_size);
RADICLE_API radicle_status radicle_hkx_behavior_clip_trigger_read_info(
    const radicle_hkx* hkx, size_t clip, size_t trigger, radicle_hkx_behavior_clip_trigger_info* out_info);

RADICLE_API radicle_status radicle_hkx_behavior_effect_count(const radicle_hkx* hkx, size_t* out_count);
RADICLE_API radicle_status radicle_hkx_behavior_effect_read_info(const radicle_hkx* hkx,
                                                                 size_t index,
                                                                 radicle_hkx_behavior_effect_info* out_info);

RADICLE_API radicle_status radicle_hkx_behavior_binding_read_info(const radicle_hkx* hkx,
                                                                  size_t index,
                                                                  radicle_hkx_behavior_binding_info* out_info);
RADICLE_API radicle_status radicle_hkx_behavior_binding_member_path(const radicle_hkx* hkx,
                                                                    size_t index,
                                                                    uint8_t** out_bytes,
                                                                    size_t* out_size);

RADICLE_API radicle_status radicle_hkx_behavior_edge_count(const radicle_hkx* hkx, size_t* out_count);
RADICLE_API radicle_status radicle_hkx_behavior_edge_read_info(const radicle_hkx* hkx,
                                                               size_t index,
                                                               radicle_hkx_behavior_edge_info* out_info);

RADICLE_API radicle_status radicle_hkx_behavior_sequence_count(const radicle_hkx* hkx, size_t* out_count);
RADICLE_API radicle_status radicle_hkx_behavior_sequence_read_info(const radicle_hkx* hkx,
                                                                   size_t index,
                                                                   radicle_hkx_behavior_sequence_info* out_info);
RADICLE_API radicle_status radicle_hkx_behavior_sequence_name(const radicle_hkx* hkx,
                                                              size_t index,
                                                              uint8_t** out_bytes,
                                                              size_t* out_size);

RADICLE_API radicle_status radicle_hkx_behavior_reference_count(const radicle_hkx* hkx, size_t* out_count);
RADICLE_API radicle_status radicle_hkx_behavior_reference_name(const radicle_hkx* hkx,
                                                               size_t index,
                                                               uint8_t** out_bytes,
                                                               size_t* out_size);

RADICLE_API radicle_status radicle_hkx_behavior_selector_count(const radicle_hkx* hkx, size_t* out_count);
RADICLE_API radicle_status radicle_hkx_behavior_selector_read_info(const radicle_hkx* hkx,
                                                                   size_t index,
                                                                   radicle_hkx_behavior_selector_info* out_info);

/* Invariant: object indexes the packfile's object list; decoded is 0 when no generated layout matches or holds the object, and such a row has a class name and no name, fields or bindings. */
typedef struct radicle_hkx_behavior_modifier_info {
  size_t object;
  int32_t decoded;
  int32_t enable;
} radicle_hkx_behavior_modifier_info;

/* Invariant: owner_kind is 1 node (owner_index indexes the node table) or 2 modifier (owner_index indexes the modifier table); slot is the entry's index in a modifier list and 0 for a single pointer. */
typedef struct radicle_hkx_behavior_modifier_link_info {
  int32_t owner_kind;
  size_t owner_index;
  size_t modifier;
  int32_t slot;
} radicle_hkx_behavior_modifier_link_info;

/* Invariant: kind is 0 bool, 1 int, 2 real, 3 vector, 4 text, 5 event, 6 variable index or 7 node index; integer is set for kinds 0, 1, 5, 6 and 7 (-1 is no node), real[0] for kind 2 and all four lanes for kind 3; the text call gives a kind 4 value, a kind 5 string payload or a kind 1 enum name; rows of one modifier are contiguous. */
typedef struct radicle_hkx_behavior_modifier_field_info {
  size_t modifier;
  int32_t kind;
  int64_t integer;
  float real[4];
} radicle_hkx_behavior_modifier_field_info;

/* Invariant: variable_index is the file's value and binding_type as in radicle_hkx_behavior_binding_info; these rows are not part of that table. */
typedef struct radicle_hkx_behavior_modifier_binding_info {
  size_t modifier;
  int32_t variable_index;
  int32_t bit_index;
  int32_t binding_type;
} radicle_hkx_behavior_modifier_binding_info;

/* Invariant: node indexes the node table, one row per transition effect of any class; self_transition_mode is the file's selfTransitionMode (0 continue if cyclic blend if acyclic, 1 continue, 2 reset, 3 blend) and event_mode its eventMode (0 default, 1 process all, 2 ignore from generator, 3 ignore to generator). */
typedef struct radicle_hkx_behavior_effect_mode_info {
  size_t node;
  int32_t self_transition_mode;
  int32_t event_mode;
} radicle_hkx_behavior_effect_mode_info;

/* Invariant: the text of the trigger's hkbStringEventPayload, empty for no payload or another payload class. */
RADICLE_API radicle_status radicle_hkx_behavior_clip_trigger_payload(const radicle_hkx* hkx,
                                                                     size_t clip,
                                                                     size_t trigger,
                                                                     uint8_t** out_bytes,
                                                                     size_t* out_size);

RADICLE_API radicle_status radicle_hkx_behavior_modifier_count(const radicle_hkx* hkx, size_t* out_count);
RADICLE_API radicle_status radicle_hkx_behavior_modifier_read_info(const radicle_hkx* hkx,
                                                                   size_t index,
                                                                   radicle_hkx_behavior_modifier_info* out_info);
RADICLE_API radicle_status radicle_hkx_behavior_modifier_name(const radicle_hkx* hkx,
                                                              size_t index,
                                                              uint8_t** out_bytes,
                                                              size_t* out_size);
RADICLE_API radicle_status radicle_hkx_behavior_modifier_class(const radicle_hkx* hkx,
                                                               size_t index,
                                                               uint8_t** out_bytes,
                                                               size_t* out_size);

RADICLE_API radicle_status radicle_hkx_behavior_modifier_link_count(const radicle_hkx* hkx, size_t* out_count);
RADICLE_API radicle_status radicle_hkx_behavior_modifier_link_read_info(
    const radicle_hkx* hkx, size_t index, radicle_hkx_behavior_modifier_link_info* out_info);
RADICLE_API radicle_status radicle_hkx_behavior_modifier_link_member(const radicle_hkx* hkx,
                                                                     size_t index,
                                                                     uint8_t** out_bytes,
                                                                     size_t* out_size);

RADICLE_API radicle_status radicle_hkx_behavior_modifier_field_count(const radicle_hkx* hkx, size_t* out_count);
RADICLE_API radicle_status radicle_hkx_behavior_modifier_field_read_info(
    const radicle_hkx* hkx, size_t index, radicle_hkx_behavior_modifier_field_info* out_info);
RADICLE_API radicle_status radicle_hkx_behavior_modifier_field_path(const radicle_hkx* hkx,
                                                                    size_t index,
                                                                    uint8_t** out_bytes,
                                                                    size_t* out_size);
RADICLE_API radicle_status radicle_hkx_behavior_modifier_field_text(const radicle_hkx* hkx,
                                                                    size_t index,
                                                                    uint8_t** out_bytes,
                                                                    size_t* out_size);

RADICLE_API radicle_status radicle_hkx_behavior_modifier_binding_count(const radicle_hkx* hkx, size_t* out_count);
RADICLE_API radicle_status radicle_hkx_behavior_modifier_binding_read_info(
    const radicle_hkx* hkx, size_t index, radicle_hkx_behavior_modifier_binding_info* out_info);
RADICLE_API radicle_status radicle_hkx_behavior_modifier_binding_member_path(const radicle_hkx* hkx,
                                                                             size_t index,
                                                                             uint8_t** out_bytes,
                                                                             size_t* out_size);

RADICLE_API radicle_status radicle_hkx_behavior_effect_mode_count(const radicle_hkx* hkx, size_t* out_count);
RADICLE_API radicle_status radicle_hkx_behavior_effect_mode_read_info(
    const radicle_hkx* hkx, size_t index, radicle_hkx_behavior_effect_mode_info* out_info);

typedef struct radicle_hkx_ik_summary {
  size_t foot_ik_driver_count;
  size_t foot_ik_leg_count;
  size_t foot_ik_controls_count;
  size_t foot_ik_control_leg_count;
  size_t look_at_count;
  size_t bs_look_at_count;
  size_t bs_look_at_bone_count;
  size_t hand_ik_driver_count;
  size_t hand_ik_hand_count;
  size_t hand_ik_controls_count;
  size_t hand_ik_control_hand_count;
} radicle_hkx_ik_summary;

typedef struct radicle_hkx_foot_ik_gains {
  float on_off_gain;
  float ground_ascending_gain;
  float ground_descending_gain;
  float foot_planted_gain;
  float foot_raised_gain;
  float foot_locking_gain;
  float world_from_model_feedback_gain;
  float error_up_down_bias;
  float align_world_from_model_gain;
  float hip_orientation_gain;
  float max_knee_angle_difference;
  float ankle_orientation_gain;
} radicle_hkx_foot_ik_gains;

/* Invariant: kind is 0 for hkbFootIkDriverInfo, 1 for hkbFootIkModifier; legs are contiguous at first_leg..first_leg + leg_count. */
typedef struct radicle_hkx_foot_ik_driver_info {
  size_t object;
  int32_t kind;
  int32_t enable;
  int32_t has_gains;
  radicle_hkx_foot_ik_gains gains;
  float raycast_distance_up;
  float raycast_distance_down;
  float original_ground_height_ms;
  float vertical_offset;
  uint32_t collision_filter_info;
  float forward_align_fraction;
  float sideways_align_fraction;
  float sideways_sample_width;
  int32_t lock_feet_when_planted;
  int32_t use_character_up_vector;
  int32_t is_quadruped_narrow;
  int32_t keep_source_foot_end_above_ground;
  int32_t align_mode;
  size_t first_leg;
  size_t leg_count;
} radicle_hkx_foot_ik_driver_info;

typedef struct radicle_hkx_foot_ik_leg_info {
  size_t driver;
  float knee_axis_ls[4];
  float foot_end_ls[4];
  float foot_planted_ankle_height_ms;
  float foot_raised_ankle_height_ms;
  float max_ankle_height_ms;
  float min_ankle_height_ms;
  float max_knee_angle_degrees;
  float min_knee_angle_degrees;
  float max_ankle_angle_degrees;
  int32_t hip_index;
  int32_t hip_sibling_index;
  int32_t knee_index;
  int32_t knee_sibling_index;
  int32_t ankle_index;
} radicle_hkx_foot_ik_leg_info;

typedef struct radicle_hkx_foot_ik_controls_info {
  size_t object;
  int32_t enable;
  radicle_hkx_foot_ik_gains gains;
  float error_out_translation[4];
  float align_with_ground_rotation[4];
  size_t first_leg;
  size_t leg_count;
} radicle_hkx_foot_ik_controls_info;

typedef struct radicle_hkx_foot_ik_control_leg_info {
  size_t controls;
  float ground_position[4];
  float vertical_error;
  int32_t hit_something;
  int32_t is_planted_ms;
  int32_t enabled;
} radicle_hkx_foot_ik_control_leg_info;

typedef struct radicle_hkx_look_at_info {
  size_t object;
  int32_t enable;
  float target_ws[4];
  float head_forward_ls[4];
  float neck_forward_ls[4];
  float neck_right_ls[4];
  float eye_position_hs[4];
  float new_target_gain;
  float on_gain;
  float off_gain;
  float limit_angle_degrees;
  float limit_angle_left;
  float limit_angle_right;
  float limit_angle_up;
  float limit_angle_down;
  int32_t head_index;
  int32_t neck_index;
  int32_t is_on;
  int32_t individual_limits_on;
  int32_t is_target_inside_limit_cone;
} radicle_hkx_look_at_info;

typedef struct radicle_hkx_bs_look_at_info {
  size_t object;
  int32_t enable;
  int32_t additive;
  int32_t clamp_additive;
  int32_t target_mode;
  int32_t character_type;
  int32_t use_individual_limit_angles;
  float limit_angle_threshold_degrees;
  int32_t continue_look_outside_of_limit;
  float on_gain;
  float off_gain;
  float on_lead_in;
  float off_lead_in;
  int32_t use_bone_gains;
  float ref_pose_blend_gain;
  float target_location[4];
  size_t first_bone;
  size_t bone_count;
} radicle_hkx_bs_look_at_info;

/* Invariant: role is 0 root bone, 1 body bone, 2 eye bone. */
typedef struct radicle_hkx_bs_look_at_bone_info {
  size_t modifier;
  int32_t role;
  int32_t bone_index;
  float fwd_axis_ls[4];
  float up_axis_ls[4];
  float limit_angle_degrees;
  float limit_angle_left;
  float limit_angle_right;
  float limit_angle_up;
  float limit_angle_down;
  float on_gain;
  float off_gain;
  float on_lead_in;
  float off_lead_in;
  int32_t enabled;
} radicle_hkx_bs_look_at_bone_info;

/* Invariant: kind is 0 for hkbHandIkDriverInfo, 1 for hkbHandIkModifier. */
typedef struct radicle_hkx_hand_ik_driver_info {
  size_t object;
  int32_t kind;
  int32_t enable;
  int32_t fade_in_out_curve;
  size_t first_hand;
  size_t hand_count;
} radicle_hkx_hand_ik_driver_info;

typedef struct radicle_hkx_hand_ik_hand_info {
  size_t driver;
  float elbow_axis_ls[4];
  float back_hand_normal_ls[4];
  float hand_offset_ls[4];
  float hand_orientation_offset_ls[4];
  float max_elbow_angle_degrees;
  float min_elbow_angle_degrees;
  int32_t shoulder_index;
  int32_t shoulder_sibling_index;
  int32_t elbow_index;
  int32_t elbow_sibling_index;
  int32_t wrist_index;
  int32_t enforce_end_position;
  int32_t enforce_end_rotation;
} radicle_hkx_hand_ik_hand_info;

typedef struct radicle_hkx_hand_ik_controls_info {
  size_t object;
  int32_t enable;
  size_t first_hand;
  size_t hand_count;
} radicle_hkx_hand_ik_controls_info;

typedef struct radicle_hkx_hand_ik_control_hand_info {
  size_t controls;
  float target_position[4];
  float target_rotation[4];
  float target_normal[4];
  float transform_on_fraction;
  float normal_on_fraction;
  float fade_in_duration;
  float fade_out_duration;
  float extrapolation_time_step;
  float handle_change_speed;
  int32_t handle_change_mode;
  int32_t fix_up;
  int32_t hand_index;
  int32_t enable;
} radicle_hkx_hand_ik_control_hand_info;

RADICLE_API radicle_status radicle_hkx_ik_read_summary(const radicle_hkx* hkx,
                                                       radicle_hkx_ik_summary* out_summary);

RADICLE_API radicle_status radicle_hkx_foot_ik_driver_read(const radicle_hkx* hkx,
                                                           size_t index,
                                                           radicle_hkx_foot_ik_driver_info* out_info);
RADICLE_API radicle_status radicle_hkx_foot_ik_driver_name(const radicle_hkx* hkx,
                                                           size_t index,
                                                           uint8_t** out_bytes,
                                                           size_t* out_size);
RADICLE_API radicle_status radicle_hkx_foot_ik_leg_read(const radicle_hkx* hkx,
                                                        size_t index,
                                                        radicle_hkx_foot_ik_leg_info* out_info);

RADICLE_API radicle_status radicle_hkx_foot_ik_controls_read(const radicle_hkx* hkx,
                                                             size_t index,
                                                             radicle_hkx_foot_ik_controls_info* out_info);
RADICLE_API radicle_status radicle_hkx_foot_ik_controls_name(const radicle_hkx* hkx,
                                                             size_t index,
                                                             uint8_t** out_bytes,
                                                             size_t* out_size);
RADICLE_API radicle_status radicle_hkx_foot_ik_control_leg_read(const radicle_hkx* hkx,
                                                                size_t index,
                                                                radicle_hkx_foot_ik_control_leg_info* out_info);

RADICLE_API radicle_status radicle_hkx_look_at_read(const radicle_hkx* hkx,
                                                    size_t index,
                                                    radicle_hkx_look_at_info* out_info);
RADICLE_API radicle_status radicle_hkx_look_at_name(const radicle_hkx* hkx,
                                                    size_t index,
                                                    uint8_t** out_bytes,
                                                    size_t* out_size);

RADICLE_API radicle_status radicle_hkx_bs_look_at_read(const radicle_hkx* hkx,
                                                       size_t index,
                                                       radicle_hkx_bs_look_at_info* out_info);
RADICLE_API radicle_status radicle_hkx_bs_look_at_name(const radicle_hkx* hkx,
                                                       size_t index,
                                                       uint8_t** out_bytes,
                                                       size_t* out_size);
RADICLE_API radicle_status radicle_hkx_bs_look_at_bone_read(const radicle_hkx* hkx,
                                                            size_t index,
                                                            radicle_hkx_bs_look_at_bone_info* out_info);

RADICLE_API radicle_status radicle_hkx_hand_ik_driver_read(const radicle_hkx* hkx,
                                                           size_t index,
                                                           radicle_hkx_hand_ik_driver_info* out_info);
RADICLE_API radicle_status radicle_hkx_hand_ik_driver_name(const radicle_hkx* hkx,
                                                           size_t index,
                                                           uint8_t** out_bytes,
                                                           size_t* out_size);
RADICLE_API radicle_status radicle_hkx_hand_ik_hand_read(const radicle_hkx* hkx,
                                                         size_t index,
                                                         radicle_hkx_hand_ik_hand_info* out_info);
RADICLE_API radicle_status radicle_hkx_hand_ik_hand_local_frame_name(const radicle_hkx* hkx,
                                                                     size_t index,
                                                                     uint8_t** out_bytes,
                                                                     size_t* out_size);

RADICLE_API radicle_status radicle_hkx_hand_ik_controls_read(const radicle_hkx* hkx,
                                                             size_t index,
                                                             radicle_hkx_hand_ik_controls_info* out_info);
RADICLE_API radicle_status radicle_hkx_hand_ik_controls_name(const radicle_hkx* hkx,
                                                             size_t index,
                                                             uint8_t** out_bytes,
                                                             size_t* out_size);
RADICLE_API radicle_status radicle_hkx_hand_ik_control_hand_read(const radicle_hkx* hkx,
                                                                 size_t index,
                                                                 radicle_hkx_hand_ik_control_hand_info* out_info);

/* Constraint: bytes are a whole packfile; limit 0 means 4096 nodes. The reply is UTF-8 JSON {"object_count","matched","classes","nodes":[{"object","class_name","offset","size","layout_known","references_out","references_in"}],"links":[{"from","to","member"}],"diagnostics"}. */
RADICLE_API radicle_status radicle_hkx_inspect_behavior(const uint8_t* bytes,
                                                        size_t size,
                                                        size_t limit,
                                                        uint8_t** out_json,
                                                        size_t* out_size);

/* The calls below take one JSON object as request_json; a missing or null text key means "not given", and a text value holding a NUL is refused. "Sources" are {data_dir, mo2_instance, profile}: a game Data folder or an MO2 instance, and profile needs mo2_instance. Every id that can pass 2^53 is a decimal string. Every out_json is owned by the caller and freed with radicle_free_bytes. */

/* {id | behavior_path + path_prefixes, sources}; out_json is {id, id_source, behavior_path, path_prefixes, manifest or null, notes}. */
RADICLE_API radicle_status radicle_hkx_subgraph_manifest(const char* request_json, uint8_t** out_json, size_t* out_size);

/* {sources}; out_json lists the subgraphs with a weapon animation gap. */
RADICLE_API radicle_status radicle_hkx_subgraph_sweep(const char* request_json, uint8_t** out_json, size_t* out_size);

/* {sources}, which must name an MO2 instance; out_json compares its subgraphs with the Data folder alone. */
RADICLE_API radicle_status radicle_hkx_subgraph_diff(const char* request_json, uint8_t** out_json, size_t* out_size);

/* {log, text, sources}: a crash log file or its text, not both; a log that cannot be used is named in "refusal". */
RADICLE_API radicle_status radicle_hkx_crash_subgraph(const char* request_json, uint8_t** out_json, size_t* out_size);

/* {mode: "characters" | "clips", sources}, which must name an MO2 instance. */
RADICLE_API radicle_status radicle_hkx_modlist_scan(const char* request_json, uint8_t** out_json, size_t* out_size);

/* {sources, kind, project, race, character, query, resolve_path, offset, limit, refresh}; limit is 1 to 5000, default 200. One index is kept until refresh or other sources are asked for. */
RADICLE_API radicle_status radicle_hkx_animation_index(const char* request_json, uint8_t** out_json, size_t* out_size);

/* {sources, path, scratch_dir}: a loose .hkx, .hkt or .nif is named where it is; an archived one is written under scratch_dir. out_json is {path, extracted, asset, provider, size}. */
RADICLE_API radicle_status radicle_hkx_animation_extract(const char* request_json, uint8_t** out_json, size_t* out_size);

/* {skeleton, ragdoll, mapper, body_nif, skeleton_nif, project_hkx, sources}; only skeleton is required and project_hkx is Data-relative. */
RADICLE_API radicle_status radicle_hkx_character_check(const char* request_json, uint8_t** out_json, size_t* out_size);

/* {skeleton, skeleton_out, ragdoll, ragdoll_out, mapper, mapper_out, skin, skin_out, edits, overwrite}; writes nothing. */
RADICLE_API radicle_status radicle_hkx_character_save_plan(const char* request_json, uint8_t** out_json, size_t* out_size);

/* {<doc>, <doc>_out, <doc>_edits, <doc>_sha for skeleton, ragdoll, mapper and skin, mapper_index, overwrite}; a replaced file keeps a .bak copy and a refused save answers RADICLE_STATUS_OK with "saved" false. */
RADICLE_API radicle_status radicle_hkx_character_save(const char* request_json, uint8_t** out_json, size_t* out_size);

#ifdef __cplusplus
}
#endif
