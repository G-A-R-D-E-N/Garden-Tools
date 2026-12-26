#pragma once

#include "fo4/c_api_components.h"
#include "fo4/c_api_conditions.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct radicle_ui_text {
  radicle_name_kind kind;
  const char* text;
  uint32_t string_id;
} radicle_ui_text;

typedef struct radicle_form_link {
  char subrecord[5];
  size_t ordinal;
  size_t offset;
  uint32_t raw_form_id;
  radicle_form_key key;
} radicle_form_link;

typedef struct radicle_form_links {
  const radicle_form_link* links;
  size_t link_count;
  void* internal;
} radicle_form_links;

RADICLE_API radicle_status radicle_record_form_links(const radicle_env* env,
                                                     const radicle_record* record,
                                                     radicle_form_links** out_links);
RADICLE_API void radicle_form_links_free(radicle_form_links* links);

/* Constraint: a key with an empty owner means the CTDA slot is not a form link for that function; keys are resolved through the plugin masters, unlike the raw ids in radicle_condition. */
typedef struct radicle_condition_links {
  radicle_form_key global;
  radicle_form_key param1;
  radicle_form_key param2;
  radicle_form_key reference;
} radicle_condition_links;

typedef struct radicle_constructible_object {
  radicle_form_key record;
  radicle_form_key workbench_keyword;
  radicle_form_key created_object;
  uint8_t has_created_count;
  uint8_t has_priority;
  uint16_t created_count;
  uint16_t priority;
  radicle_ui_text description;
  const radicle_form_key* category_keywords;
  size_t category_keyword_count;
  const radicle_component_entry* components;
  size_t component_count;
  /* Constraint: conditions[i] and condition_links[i] describe the same CTDA row; all rows must hold for the recipe to be craftable. */
  const radicle_condition* conditions;
  const radicle_condition_links* condition_links;
  size_t condition_count;
  void* internal;
} radicle_constructible_object;

RADICLE_API radicle_status radicle_constructible_object_decode(const radicle_env* env,
                                                               const radicle_record* record,
                                                               radicle_constructible_object** out_object);
RADICLE_API void radicle_constructible_object_free(radicle_constructible_object* object);

/* Constraint: value is valid only when has_value is 1; entry_point and function are raw bytes; conditions[i] pairs with condition_links[i]. */
typedef struct radicle_perk_entry_point_tab {
  int8_t run_on;
  const radicle_condition* conditions;
  const radicle_condition_links* condition_links;
  size_t condition_count;
} radicle_perk_entry_point_tab;

typedef struct radicle_perk_entry_point_effect {
  uint8_t rank;
  uint8_t priority;
  uint8_t entry_point;
  uint8_t function;
  uint8_t has_parameter_type;
  uint8_t parameter_type;
  uint8_t has_value;
  float value;
  const radicle_perk_entry_point_tab* tabs;
  size_t tab_count;
} radicle_perk_entry_point_effect;

typedef struct radicle_perk_entry_points_info {
  radicle_form_key record;
  const radicle_perk_entry_point_effect* effects;
  size_t effect_count;
  void* internal;
} radicle_perk_entry_points_info;

RADICLE_API radicle_status radicle_perk_entry_points_decode(const radicle_env* env,
                                                            const radicle_record* record,
                                                            radicle_perk_entry_points_info** out_info);
RADICLE_API void radicle_perk_entry_points_free(radicle_perk_entry_points_info* info);

/* Constraint: effects[i] is the typed EPFD value of radicle_perk_entry_points_info.effects[i] for the same record, in the same order and count. function_type is the EPFD shape, taken from EPFT, documented 0 to 8 (0 none, 1 single float, 2 float pair, 3 leveled item, 4 labeled spell, 5 spell, 6 text, 7 localized text, 8 actor value and float) and passed through unchanged above 8; each typed field is valid only for its shape: value_pair_first and value_pair_second when has_value_pair is 1, form (null for an absent, null or unresolvable link) for shapes 3 to 5, actor_value and actor_value_amount when has_actor_value is 1, text (NULL when absent) for shape 6. */
typedef struct radicle_perk_entry_point_effect_typed {
  uint8_t function_type;
  uint8_t has_value_pair;
  uint8_t has_actor_value;
  float value_pair_first;
  float value_pair_second;
  radicle_form_key form;
  radicle_form_key actor_value;
  float actor_value_amount;
  const char* text;
} radicle_perk_entry_point_effect_typed;

typedef struct radicle_perk_entry_points_typed_info {
  radicle_form_key record;
  const radicle_perk_entry_point_effect_typed* effects;
  size_t effect_count;
  void* internal;
} radicle_perk_entry_points_typed_info;

RADICLE_API radicle_status radicle_perk_entry_points_typed_decode(const radicle_env* env,
                                                                  const radicle_record* record,
                                                                  radicle_perk_entry_points_typed_info** out_info);
RADICLE_API void radicle_perk_entry_points_typed_free(radicle_perk_entry_points_typed_info* info);

/* Constraint: value1 and value2 are the raw four-byte slots; value1_form is the master-resolved key when value_type is 4 or 6 and a null key otherwise. */
typedef struct radicle_omod_property_row {
  uint8_t value_type;
  uint8_t function_type;
  uint16_t property;
  uint8_t value1[4];
  uint8_t value2[4];
  float step;
  radicle_form_key value1_form;
} radicle_omod_property_row;

typedef struct radicle_omod_properties_info {
  radicle_form_key record;
  const radicle_omod_property_row* properties;
  size_t property_count;
  void* internal;
} radicle_omod_properties_info;

RADICLE_API radicle_status radicle_omod_properties_decode(const radicle_env* env,
                                                          const radicle_record* record,
                                                          radicle_omod_properties_info** out_info);
RADICLE_API void radicle_omod_properties_free(radicle_omod_properties_info* info);

typedef enum radicle_terminal_item_type {
  RADICLE_TERMINAL_ITEM_SUBMENU = 4,
  RADICLE_TERMINAL_ITEM_RETURN_TO_TOP = 5,
  RADICLE_TERMINAL_ITEM_FORCE_REDRAW = 6,
  RADICLE_TERMINAL_ITEM_DISPLAY_TEXT = 8,
  RADICLE_TERMINAL_ITEM_DISPLAY_IMAGE = 16
} radicle_terminal_item_type;

typedef struct radicle_terminal_body_text {
  radicle_ui_text text;
  size_t condition_count;
  /* Constraint: conditions[i] and condition_links[i] describe the same CTDA row of this body text; all rows must hold for it to be chosen. */
  const radicle_condition* conditions;
  const radicle_condition_links* condition_links;
} radicle_terminal_body_text;

typedef struct radicle_terminal_menu_item {
  radicle_ui_text item_text;
  radicle_ui_text response_text;
  radicle_ui_text display_text;
  uint8_t has_type;
  uint8_t type;
  uint8_t has_item_id;
  uint16_t item_id;
  const char* image;
  radicle_form_key submenu;
  size_t condition_count;
  /* Constraint: conditions[i] and condition_links[i] describe the same CTDA row of this menu item; all rows must hold for it to be listed. */
  const radicle_condition* conditions;
  const radicle_condition_links* condition_links;
} radicle_terminal_menu_item;

typedef struct radicle_terminal_holotape {
  radicle_form_key holotape;
  int32_t count;
} radicle_terminal_holotape;

typedef struct radicle_terminal_info {
  radicle_form_key record;
  radicle_ui_text full_name;
  radicle_ui_text header_text;
  radicle_ui_text welcome_text;
  const radicle_terminal_body_text* body_texts;
  size_t body_text_count;
  const radicle_terminal_menu_item* menu_items;
  size_t menu_item_count;
  const radicle_terminal_holotape* holotapes;
  size_t holotape_count;
  void* internal;
} radicle_terminal_info;

RADICLE_API radicle_status radicle_terminal_decode(const radicle_env* env,
                                                   const radicle_record* record,
                                                   radicle_terminal_info** out_info);
RADICLE_API void radicle_terminal_free(radicle_terminal_info* info);

typedef struct radicle_item_count {
  radicle_form_key item;
  int32_t count;
} radicle_item_count;

/* Constraint: a link with plugin == NULL is absent; a text of kind ABSENT is absent; each decode requires its matching free. */
typedef struct radicle_activator_info {
  radicle_form_key record;
  radicle_ui_text full_name;
  radicle_ui_text activate_text;
  uint8_t has_flags;
  uint16_t flags;
  radicle_form_key interaction_keyword;
  radicle_form_key looping_sound;
  radicle_form_key activation_sound;
  radicle_form_key water_type;
  void* internal;
} radicle_activator_info;

RADICLE_API radicle_status radicle_activator_decode(const radicle_env* env,
                                                    const radicle_record* record,
                                                    radicle_activator_info** out_info);
RADICLE_API void radicle_activator_free(radicle_activator_info* info);

/* Constraint: items keep CNTO order and drop null item links. */
typedef struct radicle_container_info {
  radicle_form_key record;
  radicle_ui_text full_name;
  uint8_t has_data;
  uint8_t flags;
  float weight;
  const radicle_item_count* items;
  size_t item_count;
  radicle_form_key open_sound;
  radicle_form_key close_sound;
  radicle_form_key take_all_sound;
  radicle_form_key filter_list;
  void* internal;
} radicle_container_info;

RADICLE_API radicle_status radicle_container_decode(const radicle_env* env,
                                                    const radicle_record* record,
                                                    radicle_container_info** out_info);
RADICLE_API void radicle_container_free(radicle_container_info* info);

/* Constraint: random_destinations are the TNAM CELL/WRLD links in stored order. */
typedef struct radicle_door_info {
  radicle_form_key record;
  radicle_ui_text full_name;
  uint8_t has_flags;
  uint8_t flags;
  radicle_form_key open_sound;
  radicle_form_key close_sound;
  radicle_form_key loop_sound;
  radicle_ui_text open_text;
  radicle_ui_text close_text;
  const radicle_form_key* random_destinations;
  size_t random_destination_count;
  void* internal;
} radicle_door_info;

RADICLE_API radicle_status radicle_door_decode(const radicle_env* env,
                                               const radicle_record* record,
                                               radicle_door_info** out_info);
RADICLE_API void radicle_door_free(radicle_door_info* info);

typedef struct radicle_furniture_marker {
  int32_t index;
  uint8_t has_disabled_entry_points;
  uint16_t disabled_entry_points;
} radicle_furniture_marker;

typedef struct radicle_furniture_entry_point {
  uint16_t anim_type;
  uint16_t entry_points;
} radicle_furniture_entry_point;

/* Constraint: entry_types is 0 below record form version 125. */
typedef struct radicle_furniture_marker_params {
  float offset[3];
  float rotation_z;
  radicle_form_key keyword;
  uint8_t entry_types;
} radicle_furniture_marker_params;

/* Constraint: marker_model is NULL when XMRK is absent. */
typedef struct radicle_furniture_info {
  radicle_form_key record;
  radicle_ui_text full_name;
  radicle_ui_text activate_text;
  uint8_t has_flags;
  uint16_t flags;
  uint8_t has_marker_flags;
  uint32_t marker_flags;
  uint8_t has_bench_type;
  uint8_t bench_type;
  radicle_form_key drinking_water_type;
  radicle_form_key associated_form;
  const radicle_item_count* items;
  size_t item_count;
  const radicle_furniture_marker* markers;
  size_t marker_count;
  const radicle_furniture_entry_point* entry_points;
  size_t entry_point_count;
  const radicle_furniture_marker_params* marker_params;
  size_t marker_param_count;
  const char* marker_model;
  void* internal;
} radicle_furniture_info;

RADICLE_API radicle_status radicle_furniture_decode(const radicle_env* env,
                                                    const radicle_record* record,
                                                    radicle_furniture_info** out_info);
RADICLE_API void radicle_furniture_free(radicle_furniture_info* info);

typedef enum radicle_body_part_type {
  RADICLE_BODY_PART_TORSO = 0,
  RADICLE_BODY_PART_HEAD1 = 1,
  RADICLE_BODY_PART_EYE = 2,
  RADICLE_BODY_PART_LOOK_AT = 3,
  RADICLE_BODY_PART_FLY_GRAB = 4,
  RADICLE_BODY_PART_HEAD2 = 5,
  RADICLE_BODY_PART_LEFT_ARM1 = 6,
  RADICLE_BODY_PART_LEFT_ARM2 = 7,
  RADICLE_BODY_PART_RIGHT_ARM1 = 8,
  RADICLE_BODY_PART_RIGHT_ARM2 = 9,
  RADICLE_BODY_PART_LEFT_LEG1 = 10,
  RADICLE_BODY_PART_LEFT_LEG2 = 11,
  RADICLE_BODY_PART_LEFT_LEG3 = 12,
  RADICLE_BODY_PART_RIGHT_LEG1 = 13,
  RADICLE_BODY_PART_RIGHT_LEG2 = 14,
  RADICLE_BODY_PART_RIGHT_LEG3 = 15,
  RADICLE_BODY_PART_BRAIN = 16,
  RADICLE_BODY_PART_WEAPON = 17,
  RADICLE_BODY_PART_ROOT = 18,
  RADICLE_BODY_PART_COM = 19,
  RADICLE_BODY_PART_PELVIS = 20,
  RADICLE_BODY_PART_CAMERA = 21,
  RADICLE_BODY_PART_OFFSET_ROOT = 22,
  RADICLE_BODY_PART_LEFT_FOOT = 23,
  RADICLE_BODY_PART_RIGHT_FOOT = 24,
  RADICLE_BODY_PART_FACE_TARGET_SOURCE = 25
} radicle_body_part_type;

/* Constraint: has_data is 0 when the part has no BPND and the fields after it must then be ignored; flags is the raw BPND flag byte (bit 0 Severable, 1 Hit Reaction, 2 Hit Reaction - Default, 3 Explodable, 4 Cut - Meat Cap Sever, 5 On Cripple, 6 Explodable - Absolute Chance, 7 Show Cripple Geometry); part_type holds a radicle_body_part_type or an unlisted raw byte; name.kind is RADICLE_NAME_ABSENT and part_node and vats_target are NULL when the part lacks BPTN, BPNN or BPNT. */
typedef struct radicle_body_part_info {
  radicle_ui_text name;
  const char* part_node;
  const char* vats_target;
  uint8_t has_data;
  float damage_mult;
  uint8_t flags;
  uint8_t part_type;
  uint8_t health_percent;
  radicle_form_key actor_value;
  uint8_t to_hit_chance;
  uint8_t explodable_explosion_chance;
  uint8_t non_lethal_dismemberment_chance;
  uint8_t geometry_segment_index;
} radicle_body_part_info;

typedef struct radicle_body_part_data_info {
  radicle_form_key record;
  const radicle_body_part_info* parts;
  size_t part_count;
  void* internal;
} radicle_body_part_data_info;

RADICLE_API radicle_status radicle_body_part_data_decode(const radicle_env* env,
                                                         const radicle_record* record,
                                                         radicle_body_part_data_info** out_info);
RADICLE_API void radicle_body_part_data_free(radicle_body_part_data_info* info);

typedef enum radicle_lock_kind {
  RADICLE_LOCK_NONE = 0,
  RADICLE_LOCK_NOVICE = 1,
  RADICLE_LOCK_ADVANCED = 2,
  RADICLE_LOCK_EXPERT = 3,
  RADICLE_LOCK_MASTER = 4,
  RADICLE_LOCK_BARRED = 5,
  RADICLE_LOCK_CHAINED = 6,
  RADICLE_LOCK_REQUIRES_TERMINAL = 7,
  RADICLE_LOCK_INACCESSIBLE = 8,
  RADICLE_LOCK_REQUIRES_KEY = 9
} radicle_lock_kind;

typedef struct radicle_lock_info {
  uint8_t has_lock_data;
  uint8_t level;
  radicle_lock_kind kind;
  radicle_form_key key;
  uint8_t flags;
  uint8_t leveled_lock;
} radicle_lock_info;

RADICLE_API radicle_status radicle_lock_info_read(const radicle_env* env,
                                                  const radicle_record* record,
                                                  radicle_lock_info* out_info);

/* Constraint: use is a 4-character NUL-terminated role signature; object.plugin == NULL means a null FormID entry. */
typedef struct radicle_default_object_entry {
  char use[5];
  radicle_form_key object;
} radicle_default_object_entry;

typedef struct radicle_default_object_manager_info {
  radicle_form_key record;
  const radicle_default_object_entry* entries;
  size_t entry_count;
  void* internal;
} radicle_default_object_manager_info;

RADICLE_API radicle_status radicle_default_object_manager_decode(
    const radicle_env* env,
    const radicle_record* record,
    radicle_default_object_manager_info** out_info);
RADICLE_API void radicle_default_object_manager_free(radicle_default_object_manager_info* info);
RADICLE_API radicle_status radicle_default_object_manager_lookup(
    const radicle_default_object_manager_info* info,
    const char* use,
    radicle_form_key* out_object);

typedef struct radicle_object_bounds {
  int16_t min_x;
  int16_t min_y;
  int16_t min_z;
  int16_t max_x;
  int16_t max_y;
  int16_t max_z;
} radicle_object_bounds;

/* Constraint: model is NULL when MODL is absent; idles and keywords drop null FormID entries. */
typedef struct radicle_idle_marker_info {
  radicle_form_key record;
  uint8_t has_bounds;
  radicle_object_bounds bounds;
  const char* model;
  uint8_t has_flags;
  uint8_t flags;
  uint8_t has_animation_count;
  uint8_t animation_count;
  uint8_t has_idle_timer;
  float idle_timer;
  const radicle_form_key* idles;
  size_t idle_count;
  const radicle_form_key* keywords;
  size_t keyword_count;
  void* internal;
} radicle_idle_marker_info;

RADICLE_API radicle_status radicle_idle_marker_decode(const radicle_env* env,
                                                      const radicle_record* record,
                                                      radicle_idle_marker_info** out_info);
RADICLE_API void radicle_idle_marker_free(radicle_idle_marker_info* info);

/* Constraint: record must be a BOOK; teaches_form is populated when flags & 0x15 is non-zero; release with radicle_book_free. */
typedef struct radicle_book_info {
  radicle_form_key record;
  radicle_ui_text full_name;
  radicle_ui_text description;
  radicle_ui_text short_description;
  uint8_t has_data;
  uint32_t value;
  float weight;
  uint8_t has_dnam;
  uint8_t flags;
  uint32_t teaches_raw;
  radicle_form_key teaches_form;
  uint32_t text_offset_x;
  uint32_t text_offset_y;
  const char* model;
  radicle_form_key inventory_art;
  radicle_form_key featured_item_message;
  radicle_form_key pickup_sound;
  radicle_form_key putdown_sound;
  const char* icon;
  const char* message_icon;
  void* internal;
} radicle_book_info;

RADICLE_API radicle_status radicle_book_decode(const radicle_env* env,
                                               const radicle_record* record,
                                               radicle_book_info** out_info);
RADICLE_API void radicle_book_free(radicle_book_info* info);

/* Constraint: record must be an LSCR; release with radicle_loading_screen_free. */
typedef struct radicle_loading_screen_info {
  radicle_form_key record;
  radicle_ui_text description;
  radicle_form_key loading_screen_nif;
  radicle_form_key transform;
  uint8_t has_rotation_limits;
  int16_t rotation_min;
  int16_t rotation_max;
  uint8_t has_zoom_limits;
  float zoom_min;
  float zoom_max;
  const char* camera_path;
  uint8_t has_rotation;
  float rotation[3];
  uint8_t has_offset;
  float offset[3];
  uint8_t has_scale;
  float scale;
  size_t condition_count;
  void* internal;
} radicle_loading_screen_info;

RADICLE_API radicle_status radicle_loading_screen_decode(
    const radicle_env* env,
    const radicle_record* record,
    radicle_loading_screen_info** out_info);
RADICLE_API void radicle_loading_screen_free(radicle_loading_screen_info* info);

typedef struct radicle_message_button_info {
  radicle_ui_text text;
  size_t condition_count;
} radicle_message_button_info;

/* Constraint: record must be a MESG; release with radicle_message_free. */
typedef struct radicle_message_info {
  radicle_form_key record;
  radicle_ui_text full_name;
  radicle_ui_text description;
  radicle_ui_text short_title;
  uint8_t has_icon_index;
  uint32_t icon_index;
  radicle_form_key owner_quest;
  uint8_t has_flags;
  uint32_t flags;
  uint8_t has_display_time;
  uint32_t display_time;
  const char* swf;
  const radicle_message_button_info* buttons;
  size_t button_count;
  void* internal;
} radicle_message_info;

RADICLE_API radicle_status radicle_message_decode(const radicle_env* env,
                                                  const radicle_record* record,
                                                  radicle_message_info** out_info);
RADICLE_API void radicle_message_free(radicle_message_info* info);

/* Constraint: HUD, compass, crosshair, stealth, and Power Armor battery GMST thresholds; plain struct. */
typedef struct radicle_hud_stealth_config {
  float compass_max_visible_distance;
  float compass_min_visible_distance;
  float compass_icon_max_scale;
  float compass_icon_min_scale;
  float sneak_max_distance;
  float sneak_running_mult;
  float sneak_light_mult;
  float sneak_equipped_weight_base;
  float sneak_equipped_weight_mult;
  float sneak_action_mult;
  int32_t detection_level_caution;
  int32_t detection_level_danger;
  float activate_pick_length;
  float activate_pick_radius;
  float power_armor_battery_drain_rate;
  float power_armor_low_battery_threshold;
  float power_armor_sprint_drain_mult;
  uint32_t overridden_count;
} radicle_hud_stealth_config;

RADICLE_API radicle_status radicle_hud_stealth_config_read(
    const radicle_env* env,
    radicle_hud_stealth_config* out_config);

/* Constraint: record must be a REFR or LCTN; release with radicle_compass_marker_free. */
typedef struct radicle_compass_marker_info {
  radicle_form_key record;
  radicle_form_key marker_ref;
  radicle_form_key location;
  radicle_ui_text full_name;
  uint8_t has_map_marker;
  uint16_t marker_type;
  uint8_t marker_flags;
  uint8_t has_position;
  float world_pos[3];
  float distance_2d;
  float distance_3d;
  float delta_z;
  float bearing_deg;
  uint8_t within_visible_range;
  void* internal;
} radicle_compass_marker_info;

RADICLE_API radicle_status radicle_compass_marker_resolve(
    const radicle_env* env,
    const radicle_record* record,
    float viewer_x,
    float viewer_y,
    float viewer_z,
    float viewer_yaw_deg,
    radicle_compass_marker_info** out_info);
RADICLE_API void radicle_compass_marker_free(radicle_compass_marker_info* info);

/* Constraint: record must be a NOTE; release with radicle_holotape_free. */
typedef struct radicle_holotape_info {
  radicle_form_key record;
  radicle_ui_text full_name;
  uint8_t has_note_type;
  uint8_t note_type;
  const char* program_swf;
  radicle_form_key target_form;
  const char* model;
  radicle_form_key pickup_sound;
  radicle_form_key putdown_sound;
  uint8_t has_data;
  uint32_t value;
  float weight;
  uint8_t is_minigame;
  uint8_t has_terminal;
  uint8_t has_voice_or_sound;
  void* internal;
} radicle_holotape_info;

RADICLE_API radicle_status radicle_holotape_decode(const radicle_env* env,
                                                   const radicle_record* record,
                                                   radicle_holotape_info** out_info);
RADICLE_API void radicle_holotape_free(radicle_holotape_info* info);

typedef enum radicle_pipboy_tab {
  RADICLE_PIPBOY_TAB_UNKNOWN = 0,
  RADICLE_PIPBOY_TAB_STAT = 1,
  RADICLE_PIPBOY_TAB_INV = 2,
  RADICLE_PIPBOY_TAB_DATA = 3,
  RADICLE_PIPBOY_TAB_MAP = 4,
  RADICLE_PIPBOY_TAB_RADIO = 5
} radicle_pipboy_tab;

typedef enum radicle_pipboy_subtab {
  RADICLE_PIPBOY_SUBTAB_NONE = 0,
  RADICLE_PIPBOY_SUBTAB_WEAPONS = 1,
  RADICLE_PIPBOY_SUBTAB_APPAREL = 2,
  RADICLE_PIPBOY_SUBTAB_AID = 3,
  RADICLE_PIPBOY_SUBTAB_MISC = 4,
  RADICLE_PIPBOY_SUBTAB_JUNK = 5,
  RADICLE_PIPBOY_SUBTAB_MODS = 6,
  RADICLE_PIPBOY_SUBTAB_AMMO = 7,
  RADICLE_PIPBOY_SUBTAB_QUESTS = 8,
  RADICLE_PIPBOY_SUBTAB_WORKSHOPS = 9,
  RADICLE_PIPBOY_SUBTAB_STATS = 10,
  RADICLE_PIPBOY_SUBTAB_WORLD_MAP = 11,
  RADICLE_PIPBOY_SUBTAB_LOCAL_MAP = 12,
  RADICLE_PIPBOY_SUBTAB_RADIO = 13
} radicle_pipboy_subtab;

typedef struct radicle_pipboy_category_info {
  radicle_form_key record;
  radicle_pipboy_tab tab;
  radicle_pipboy_subtab subtab;
  uint8_t is_junk;
  uint8_t is_mod;
  uint8_t is_holotape;
  uint8_t is_magazine_or_book;
  uint8_t is_quest_item;
  uint8_t has_value_weight;
  uint32_t value;
  float weight;
  size_t keyword_count;
} radicle_pipboy_category_info;

RADICLE_API radicle_status radicle_pipboy_classify_record(
    const radicle_env* env,
    const radicle_record* record,
    radicle_pipboy_category_info* out_info);

/* Constraint: Favorites, VATS, and Dialogue UI GMST thresholds; plain struct. */
typedef struct radicle_favorites_vats_dialogue_ui_config {
  int32_t favorites_cross_slots;
  int32_t favorites_arm_depth;
  float vats_max_engage_distance;
  float vats_hit_chance_mult;
  float vats_action_points_base;
  float vats_critical_charge_base;
  float vats_player_damage_mult;
  float vats_time_scale;
  float dialogue_camera_max_distance;
  float dialogue_subtitle_max_distance;
  float speech_challenge_easy_chance;
  float speech_challenge_medium_chance;
  float speech_challenge_hard_chance;
  uint32_t overridden_count;
} radicle_favorites_vats_dialogue_ui_config;

RADICLE_API radicle_status radicle_favorites_vats_dialogue_ui_config_read(
    const radicle_env* env,
    radicle_favorites_vats_dialogue_ui_config* out_config);

typedef struct radicle_ui_binding_metadata {
  radicle_form_key record;
  uint8_t can_favorite;
  uint8_t default_slot_group;
  uint8_t has_vats_data;
  float vats_ap_cost;
  uint32_t vats_body_part_count;
  uint8_t dialogue_response_slot;
  uint8_t speech_challenge_level;
  radicle_form_key camera_target_form;
  radicle_form_key equip_type;
} radicle_ui_binding_metadata;

RADICLE_API radicle_status radicle_ui_binding_metadata_decode(
    const radicle_env* env,
    const radicle_record* record,
    radicle_ui_binding_metadata* out_info);

typedef struct radicle_quickloot_item {
  radicle_form_key item;
  int32_t count;
  uint8_t has_stats;
  uint32_t unit_value;
  float unit_weight;
} radicle_quickloot_item;

/* Constraint: record must be REFR, CONT, or NPC_; release with radicle_quickloot_preview_free. */
typedef struct radicle_quickloot_preview {
  radicle_form_key source_record;
  radicle_form_key base_record;
  radicle_ui_text display_name;
  uint8_t is_locked;
  uint8_t lock_level;
  uint8_t is_owned;
  radicle_form_key owner;
  uint8_t is_empty;
  uint32_t total_item_count;
  uint32_t total_value;
  float total_weight;
  const radicle_quickloot_item* items;
  size_t item_count;
  void* internal;
} radicle_quickloot_preview;

RADICLE_API radicle_status radicle_quickloot_preview_resolve(
    const radicle_env* env,
    const radicle_record* record,
    radicle_quickloot_preview** out_preview);
RADICLE_API void radicle_quickloot_preview_free(radicle_quickloot_preview* preview);

/* Constraint: Lockpicking 3D GMST curve thresholds and difficulty profile; plain structs. */
typedef struct radicle_lockpick_curve_config {
  float sweet_spot_base_deg;
  float sweet_spot_level_mult;
  float partial_pick_base_deg;
  float partial_pick_level_mult;
  float pick_break_base;
  float pick_break_level_mult;
  int32_t max_level_novice;
  int32_t max_level_advanced;
  int32_t max_level_expert;
  int32_t max_level_master;
  uint32_t overridden_count;
} radicle_lockpick_curve_config;

typedef struct radicle_lockpick_difficulty_profile {
  uint8_t tier;
  float sweet_spot_angle_deg;
  float partial_angle_deg;
  float pick_break_rate;
  uint8_t required_perk_rank;
} radicle_lockpick_difficulty_profile;

RADICLE_API radicle_status radicle_lockpick_curve_config_read(
    const radicle_env* env,
    radicle_lockpick_curve_config* out_config);

RADICLE_API radicle_status radicle_lockpick_evaluate_difficulty(
    const radicle_lockpick_curve_config* config,
    uint8_t lock_level,
    float perk_sweet_spot_mult,
    radicle_lockpick_difficulty_profile* out_profile);

/* Constraint: record must be TERM or REFR pointing to TERM; release with radicle_terminal_hacking_free. */
typedef struct radicle_terminal_hacking_info {
  radicle_form_key terminal;
  radicle_form_key source_ref;
  radicle_ui_text full_name;
  radicle_ui_text header_text;
  radicle_ui_text welcome_text;
  uint8_t has_lock_level;
  uint8_t lock_level;
  uint8_t hacking_difficulty_tier;
  uint32_t word_length;
  uint32_t word_count;
  uint32_t max_attempts;
  float lockout_seconds;
  uint8_t required_perk_rank;
  size_t body_text_count;
  size_t menu_item_count;
  const radicle_form_key* sub_terminals;
  size_t sub_terminal_count;
  const radicle_form_key* holotapes;
  size_t holotape_count;
  void* internal;
} radicle_terminal_hacking_info;

RADICLE_API radicle_status radicle_terminal_hacking_decode(
    const radicle_env* env,
    const radicle_record* record,
    radicle_terminal_hacking_info** out_info);
RADICLE_API void radicle_terminal_hacking_free(radicle_terminal_hacking_info* info);

typedef struct radicle_crafting_category_entry {
  radicle_form_key keyword;
  const char* editor_id;
  radicle_ui_text full_name;
} radicle_crafting_category_entry;

typedef struct radicle_crafting_ingredient {
  radicle_form_key form;
  uint32_t count;
  uint8_t is_component;
} radicle_crafting_ingredient;

typedef struct radicle_crafting_perk_gate {
  radicle_form_key perk;
  uint8_t required_rank;
} radicle_crafting_perk_gate;

/* Constraint: record must be a COBJ; release with radicle_crafting_recipe_resolved_free. */
typedef struct radicle_crafting_recipe_resolved {
  radicle_form_key recipe;
  radicle_form_key workbench_keyword;
  radicle_form_key created_object;
  uint16_t created_count;
  uint16_t priority;
  radicle_ui_text description;
  const char* preview_model;
  radicle_form_key preview_transform;
  uint8_t has_preview_bounds;
  radicle_object_bounds preview_bounds;
  const radicle_crafting_category_entry* categories;
  size_t category_count;
  const radicle_crafting_ingredient* ingredients;
  size_t ingredient_count;
  const radicle_crafting_perk_gate* perk_gates;
  size_t perk_gate_count;
  void* internal;
} radicle_crafting_recipe_resolved;

RADICLE_API radicle_status radicle_crafting_recipe_resolve(
    const radicle_env* env,
    const radicle_record* record,
    radicle_crafting_recipe_resolved** out_recipe);
RADICLE_API void radicle_crafting_recipe_resolved_free(
    radicle_crafting_recipe_resolved* recipe);

/* Constraint: record must be KYWD, BOBJ, or FURN; release with radicle_crafting_category_metadata_free. */
typedef struct radicle_crafting_category_metadata {
  radicle_form_key record;
  const char* editor_id;
  radicle_ui_text full_name;
  uint8_t has_color;
  uint8_t color_rgba[4];
  uint8_t has_keyword_type;
  uint32_t keyword_type;
  const char* display_model;
  uint8_t has_workbench_type;
  uint8_t workbench_type;
  radicle_form_key associated_form;
  void* internal;
} radicle_crafting_category_metadata;

RADICLE_API radicle_status radicle_crafting_category_decode(
    const radicle_env* env,
    const radicle_record* record,
    radicle_crafting_category_metadata** out_info);
RADICLE_API void radicle_crafting_category_metadata_free(
    radicle_crafting_category_metadata* info);
typedef struct radicle_instance_naming_rule {
  radicle_ui_text text;
  const radicle_form_key* keywords;
  size_t keyword_count;
  uint8_t has_property;
  float property_value;
  uint8_t property_target;
  uint8_t property_operator;
  uint8_t has_name_index;
  uint16_t name_index;
} radicle_instance_naming_rule;

typedef struct radicle_instance_naming_ruleset {
  uint32_t declared_count;
  const radicle_instance_naming_rule* rules;
  size_t rule_count;
} radicle_instance_naming_ruleset;

/* Constraint: record must be an INNR; release with radicle_instance_naming_free. */
typedef struct radicle_instance_naming_info {
  radicle_form_key record;
  const char* editor_id;
  uint8_t has_target;
  uint32_t target;
  const radicle_instance_naming_ruleset* rulesets;
  size_t ruleset_count;
  void* internal;
} radicle_instance_naming_info;

RADICLE_API radicle_status radicle_instance_naming_decode(
    const radicle_env* env,
    const radicle_record* record,
    radicle_instance_naming_info** out_info);
RADICLE_API void radicle_instance_naming_free(radicle_instance_naming_info* info);

/* Constraint: record must be an OMOD; release with radicle_legendary_mod_free. */
typedef struct radicle_legendary_mod_info {
  radicle_form_key record;
  const char* editor_id;
  radicle_ui_text full_name;
  radicle_ui_text description;
  uint8_t has_data;
  uint32_t include_count;
  uint32_t property_count;
  uint32_t form_type;
  uint8_t max_rank;
  uint8_t level_tier_scaled_offset;
  uint8_t has_attach_point;
  radicle_form_key attach_point;
  uint8_t has_loose_mod;
  radicle_form_key loose_mod;
  const radicle_form_key* target_keywords;
  size_t target_keyword_count;
  const radicle_form_key* filter_keywords;
  size_t filter_keyword_count;
  uint8_t is_legendary;
  void* internal;
} radicle_legendary_mod_info;

RADICLE_API radicle_status radicle_legendary_mod_decode(
    const radicle_env* env,
    const radicle_record* record,
    radicle_legendary_mod_info** out_info);
RADICLE_API void radicle_legendary_mod_free(radicle_legendary_mod_info* info);

/* Constraint: UTF-16 LE/BE (by BOM) or UTF-8 decoded with replacement; keeps `$key<TAB>value` lines with CR trimmed, the first value of a repeated key wins; out_keys and out_values are parallel, free each with radicle_free_string_array. */
RADICLE_API radicle_status radicle_ui_translation_pairs(const uint8_t* bytes, size_t size,
                                                        char*** out_keys, char*** out_values,
                                                        size_t* out_count);
/* Constraint: UTF-8 with an optional BOM; splits on LF, trims CR and drops the first line; free with radicle_free_string_array. */
RADICLE_API radicle_status radicle_ui_credits_lines(const uint8_t* bytes, size_t size,
                                                    char*** out_lines, size_t* out_count);
/* Constraint: distinct upper-case ASCII words in first-seen order; a leading BOM is dropped and tokens split on space, CR and LF, a token with any other character is skipped; free with radicle_free_string_array. */
RADICLE_API radicle_status radicle_ui_hacking_words(const uint8_t* bytes, size_t size,
                                                    char*** out_words, size_t* out_count);

#ifdef __cplusplus
}
#endif
