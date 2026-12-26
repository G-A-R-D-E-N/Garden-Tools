#pragma once

#include "fo4/c_api.h"
#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Quest runtime rows.
 *
 * radicle_quest_runtime_rows decodes one QUST record's VMAD and DNAM through Radicle's
 * QUST/VMAD reader and returns one tab-separated row per structural fact. Rows are released
 * with radicle_free_string_array from fo4/c_api.h, and the same contract applies: a row is a
 * NUL-terminated string owned by the caller.
 *
 *   quest <form key> <start game enabled 0|1>
 *   script <script name>
 *   fragment-script <script name>
 *   fragment <stage> <stage index> <script> <function>
 *   alias <alias id>
 *   alias-script <alias id> <script name>
 *   unsupported <reason>
 *
 * Script properties are not rows. A property carries a typed value, a value can hold a tab or
 * a newline, and an object property carries a FormID and an alias at once, so properties
 * travel through radicle_quest_runtime_properties instead of the tab-separated grammar.
 *
 * An `unsupported` row is the explicit report the evidence rules require: the reader never
 * guesses, so anything it could not decode is counted in the row set instead of being
 * silently dropped. It is not an error status. A missing quest, or a form key that is not a
 * QUST, produces an `unsupported` row as well.
 *
 * `form_key` is the same "000800:Plugin.esp" text radicle_plugin_collect_form_keys returns.
 */
RADICLE_API radicle_status radicle_quest_runtime_rows(const radicle_plugin* plugin,
                                                       const char* form_key,
                                                       char*** out_rows,
                                                       size_t* out_count);

/*
 * What a property is attached to. A fragment property belongs to the fragment script the
 * `fragment-script` row names, so its own script name is empty and the fragment script name
 * is transferred exactly once, through that row.
 */
typedef enum radicle_quest_property_owner {
  RADICLE_QUEST_PROPERTY_SCRIPT = 0,
  RADICLE_QUEST_PROPERTY_FRAGMENT = 1,
  RADICLE_QUEST_PROPERTY_ALIAS_SCRIPT = 2
} radicle_quest_property_owner;

/*
 * One VMAD property with its decoded value.
 *
 * The scalar and reference values each have a `has_` companion: `has_integer`, `has_real`,
 * `has_boolean`, `has_object`, `has_property_alias` and `has_element_count`. A VMAD property
 * carries at most one value of its type, and an object property carries a FormID and an alias
 * together. The string value has no such flag: absence is a NULL `text`, and a non-NULL `text`
 * with a `text_size` of 0 is the empty string. `element_count` is the leading count of a
 * struct or array property. `alias` is the owning alias for
 * RADICLE_QUEST_PROPERTY_ALIAS_SCRIPT and -1 otherwise, while `property_alias` is the alias
 * the property itself names.
 *
 * `text` and `text_size` describe the string value, and `text_size` is the transfer contract:
 * a NULL `text` means the property holds no string, a non-NULL `text` points at exactly
 * `text_size` raw bytes followed by one trailing NUL for convenience, and a non-NULL `text`
 * with a `text_size` of 0 is the empty string. `text_size` counts embedded NUL bytes as data,
 * so the 12 bytes Garden NUL Patch arrive as `text_size` 12 and not as the 6 bytes a
 * NUL-terminated reader would see. The bytes are not claimed to be any particular character
 * encoding: this ABI carries bytes and a length, and naming a charset is the caller's business.
 *
 * `has_elements` is 1 only when every element of an array property was decoded; then `elements`
 * points at `element_value_count` radicle_script_element values. Otherwise `has_elements` and
 * `element_value_count` are 0 and `elements` is NULL.
 *
 * `has_structs` is 1 only when every member of every struct of a struct or struct array property
 * is an object, string, int, float or bool; then `structs` points at `struct_count` radicle_script_struct
 * values (1 for a struct, n for a struct array). Otherwise `has_structs` and `struct_count` are 0
 * and `structs` is NULL.
 *
 * `script`, `name`, `text`, `elements` and `structs`, with each element's and member's `object`
 * plugin and `text` and each member's `name`, are owned by the caller and released with
 * radicle_free_quest_properties.
 */
typedef struct radicle_quest_property {
  radicle_quest_property_owner owner;
  int32_t alias;
  const char* script;
  const char* name;
  uint8_t type;
  uint8_t flags;
  uint8_t has_integer;
  int32_t integer;
  uint8_t has_real;
  float real;
  uint8_t has_boolean;
  uint8_t boolean;
  const char* text;
  size_t text_size;
  uint8_t has_object;
  uint32_t object_form_id;
  uint8_t has_property_alias;
  int16_t property_alias;
  uint8_t has_element_count;
  uint32_t element_count;
  uint8_t has_elements;
  const radicle_script_element* elements;
  size_t element_value_count;
  uint8_t has_structs;
  const radicle_script_struct* structs;
  size_t struct_count;
} radicle_quest_property;

/*
 * Every property of one quest's VMAD in file order: the record's own scripts, then the
 * fragment script, then each alias's scripts. A quest with no properties, a missing quest and
 * a form key that is not a QUST all return OK with a NULL array and a zero count;
 * radicle_quest_runtime_rows reports which of those happened.
 */
RADICLE_API radicle_status radicle_quest_runtime_properties(const radicle_plugin* plugin,
                                                            const char* form_key,
                                                            radicle_quest_property** out_properties,
                                                            size_t* out_count);
RADICLE_API void radicle_free_quest_properties(radicle_quest_property* properties, size_t count);

typedef struct radicle_quest_structure radicle_quest_structure;

RADICLE_API radicle_status radicle_quest_runtime_rows_env(const radicle_env* env, radicle_form_key key,
                                                          char*** out_rows, size_t* out_count);
RADICLE_API radicle_status radicle_quest_runtime_properties_env(const radicle_env* env, radicle_form_key key,
                                                                radicle_quest_property** out_properties,
                                                                size_t* out_count);

typedef enum radicle_quest_scope {
  RADICLE_QUEST_SCOPE_DIALOGUE = 0,
  RADICLE_QUEST_SCOPE_STORY_MANAGER = 1,
  RADICLE_QUEST_SCOPE_LOG_ENTRY = 2,
  RADICLE_QUEST_SCOPE_OBJECTIVE_TARGET = 3,
  RADICLE_QUEST_SCOPE_ALIAS = 4,
  RADICLE_QUEST_SCOPE_STAGES = 5,
  RADICLE_QUEST_SCOPE_OBJECTIVES = 6,
  RADICLE_QUEST_SCOPE_ALIASES = 7
} radicle_quest_scope;

typedef enum radicle_quest_alias_kind {
  RADICLE_QUEST_ALIAS_REFERENCE = 0,
  RADICLE_QUEST_ALIAS_LOCATION = 1,
  RADICLE_QUEST_ALIAS_COLLECTION = 2
} radicle_quest_alias_kind;

typedef enum radicle_quest_fill_type {
  RADICLE_QUEST_FILL_NONE = 0,
  RADICLE_QUEST_FILL_SPECIFIC_REFERENCE = 1,
  RADICLE_QUEST_FILL_UNIQUE_ACTOR = 2,
  RADICLE_QUEST_FILL_LOCATION_ALIAS_REFERENCE = 3,
  RADICLE_QUEST_FILL_EXTERNAL_ALIAS_REFERENCE = 4,
  RADICLE_QUEST_FILL_CREATE_REFERENCE = 5,
  RADICLE_QUEST_FILL_MATCHING_NEAR_ALIAS = 6,
  RADICLE_QUEST_FILL_MATCHING_REFERENCE_EVENT = 7,
  RADICLE_QUEST_FILL_MATCHING_CLOSEST = 8,
  RADICLE_QUEST_FILL_SPECIFIC_LOCATION = 9,
  RADICLE_QUEST_FILL_REFERENCE_ALIAS_LOCATION = 10,
  RADICLE_QUEST_FILL_EXTERNAL_ALIAS_LOCATION = 11,
  RADICLE_QUEST_FILL_MATCHING_LOCATION_EVENT = 12
} radicle_quest_fill_type;

typedef struct radicle_quest_text {
  radicle_name_kind kind;
  uint32_t string_id;
  const uint8_t* bytes;
  size_t size;
} radicle_quest_text;

typedef struct radicle_quest_stage {
  uint16_t index;
  uint8_t flags;
  uint8_t opaque_byte;
  /* Constraint: decoded from flags bit 0x02; it fills former padding, so the struct size and the other offsets are unchanged. */
  uint8_t is_startup_stage;
  size_t first_log;
  size_t log_count;
} radicle_quest_stage;

typedef struct radicle_quest_log {
  uint8_t flags;
  radicle_quest_text text;
  const uint8_t* note;
  size_t note_size;
} radicle_quest_log;

typedef struct radicle_quest_objective {
  uint16_t index;
  uint32_t flags;
  radicle_quest_text text;
  size_t first_target;
  size_t target_count;
} radicle_quest_objective;

typedef struct radicle_quest_target {
  int32_t alias;
  uint32_t flags;
  radicle_form_key keyword;
} radicle_quest_target;

typedef struct radicle_quest_alias {
  radicle_quest_alias_kind kind;
  uint32_t id;
  const uint8_t* name;
  size_t name_size;
  uint8_t has_flags;
  uint32_t flags;
  uint8_t has_force_into_alias;
  int32_t force_into_alias;
  uint8_t has_closest_to_alias;
  int32_t closest_to_alias;
  uint8_t fill_supported;
  radicle_quest_fill_type fill_type;
  radicle_form_key target;
  radicle_form_key secondary_target;
  uint8_t has_fill_alias;
  int32_t fill_alias;
  uint16_t create_mode;
  uint8_t has_level;
  uint32_t level;
  uint32_t near_type;
  uint32_t event;
  uint32_t event_data;
  size_t first_collection_entry;
  size_t collection_entry_count;
  /* Constraint: a range of radicle_quest_structure_view.packages in stored ALPC order. */
  size_t first_package;
  size_t package_count;
  radicle_form_key display_name;
  /* Constraint: a range of radicle_quest_structure_view.alias_links. */
  size_t first_link;
  size_t link_count;
} radicle_quest_alias;

typedef enum radicle_quest_alias_link_kind {
  RADICLE_QUEST_LINK_KEYWORD = 0,
  RADICLE_QUEST_LINK_ITEM = 1,
  RADICLE_QUEST_LINK_SPELL = 2,
  RADICLE_QUEST_LINK_FACTION = 3,
  RADICLE_QUEST_LINK_LINKED_ALIAS = 4,
  RADICLE_QUEST_LINK_SPECTATOR_OVERRIDE = 5,
  RADICLE_QUEST_LINK_OBSERVE_DEAD_BODY_OVERRIDE = 6,
  RADICLE_QUEST_LINK_GUARD_WARN_OVERRIDE = 7,
  RADICLE_QUEST_LINK_COMBAT_OVERRIDE = 8,
  RADICLE_QUEST_LINK_FORCED_VOICE = 9,
  RADICLE_QUEST_LINK_DEATH_ITEM = 10,
  RADICLE_QUEST_LINK_VOICE_TYPES = 11
} radicle_quest_alias_link_kind;

/* Constraint: value is the item count for ITEM and the alias id for LINKED_ALIAS, else 0; form is empty for a LINKED_ALIAS with no keyword; the extra fields are set only for ITEM. */
typedef struct radicle_quest_alias_link {
  radicle_quest_alias_link_kind kind;
  radicle_form_key form;
  int32_t value;
  uint8_t has_extra;
  radicle_form_key owner;
  radicle_form_key global;
  uint8_t has_required_rank;
  int32_t required_rank;
  float item_condition;
} radicle_quest_alias_link;

typedef struct radicle_quest_collection_entry {
  uint32_t id;
  uint8_t has_max_initial_fill_count;
  uint8_t max_initial_fill_count;
} radicle_quest_collection_entry;

typedef struct radicle_quest_condition {
  uint8_t flags_byte;
  uint32_t comparison_raw;
  uint16_t function;
  uint16_t unknown2;
  int32_t param1;
  int32_t param2;
  uint32_t run_on;
  uint32_t reference;
  int32_t unknown3;
  const uint8_t* parameter1_string;
  size_t parameter1_size;
  const uint8_t* parameter2_string;
  size_t parameter2_size;
} radicle_quest_condition;

typedef struct radicle_quest_condition_list {
  radicle_quest_scope scope;
  size_t primary;
  size_t secondary;
  uint8_t supported;
  size_t first_condition;
  size_t condition_count;
} radicle_quest_condition_list;

typedef struct radicle_quest_unsupported {
  radicle_quest_scope scope;
  size_t primary;
  size_t secondary;
  size_t member;
  char signature[5];
  const char* reason;
} radicle_quest_unsupported;

typedef struct radicle_quest_structure_view {
  const char* source_plugin;
  uint8_t stages_supported;
  uint8_t objectives_supported;
  uint8_t aliases_supported;
  const radicle_quest_stage* stages;
  size_t stage_count;
  const radicle_quest_log* logs;
  size_t log_count;
  const radicle_quest_objective* objectives;
  size_t objective_count;
  const radicle_quest_target* targets;
  size_t target_count;
  const radicle_quest_alias* aliases;
  size_t alias_count;
  const radicle_quest_collection_entry* collection_entries;
  size_t collection_entry_count;
  const radicle_quest_condition_list* condition_lists;
  size_t condition_list_count;
  const radicle_quest_condition* conditions;
  size_t condition_count;
  const radicle_quest_unsupported* unsupported;
  size_t unsupported_count;
  const radicle_form_key* packages;
  size_t package_count;
  const radicle_quest_alias_link* alias_links;
  size_t alias_link_count;
} radicle_quest_structure_view;

RADICLE_API radicle_status radicle_quest_structure_read(const radicle_plugin* plugin,
                                                        const char* form_key,
                                                        radicle_quest_structure** out_structure);
/* Constraint: the quest record's EDID and FULL; the strings live as long as the structure. */
RADICLE_API radicle_status radicle_quest_structure_identity(const radicle_quest_structure* structure,
                                                            const char** out_editor_id,
                                                            radicle_quest_text* out_name);
RADICLE_API radicle_status radicle_quest_structure_get_view(const radicle_quest_structure* structure,
                                                            radicle_quest_structure_view* out_view);
RADICLE_API void radicle_quest_structure_destroy(radicle_quest_structure* structure);

// Constraint: rows must be released with radicle_env_quest_bulk_free, which also frees each structure.
typedef struct radicle_quest_bulk_row {
  radicle_form_key key;
  int32_t start_game_enabled;
  radicle_quest_structure* structure;
} radicle_quest_bulk_row;

RADICLE_API radicle_status radicle_env_quest_bulk(const radicle_env* env,
                                                  radicle_quest_bulk_row** out_rows,
                                                  size_t* out_count);
RADICLE_API void radicle_env_quest_bulk_free(radicle_quest_bulk_row* rows, size_t count);

// Constraint: reads the winning QUST of key across the env; source_plugin names the winner.
RADICLE_API radicle_status radicle_quest_structure_read_env(const radicle_env* env,
                                                            radicle_form_key key,
                                                            radicle_quest_structure** out_structure);

typedef struct radicle_quest_start_stage {
  uint8_t stages_supported;
  uint8_t resolved;
  uint16_t stage;
  size_t marked_count;
} radicle_quest_start_stage;

// Invariant: resolved is 1 only when exactly one stage carries the run-on-start flag; then stage is its index.
RADICLE_API radicle_status radicle_quest_structure_start_stage(const radicle_quest_structure* structure,
                                                               radicle_quest_start_stage* out_start_stage);

// Constraint: each quest write edits one QUST array and leaves the others as they were; a missing record, index or alias is NOT_FOUND.
RADICLE_API radicle_status radicle_plugin_add_quest_stage(radicle_plugin* plugin, radicle_form_key key,
                                                          uint16_t index, uint8_t flags);
// Constraint: only the INDX flags byte changes; log entries and the unknown byte stay.
RADICLE_API radicle_status radicle_plugin_set_quest_stage_flags(radicle_plugin* plugin, radicle_form_key key,
                                                                uint16_t index, uint8_t flags);
RADICLE_API radicle_status radicle_plugin_remove_quest_stage(radicle_plugin* plugin, radicle_form_key key,
                                                             uint16_t index);
RADICLE_API radicle_status radicle_plugin_reorder_quest_stage(radicle_plugin* plugin, radicle_form_key key,
                                                              uint16_t index, size_t to);
RADICLE_API radicle_status radicle_plugin_set_quest_log_entry(radicle_plugin* plugin, radicle_form_key key,
                                                              uint16_t stage_index, size_t log_index,
                                                              uint8_t flags, radicle_name_kind text_kind,
                                                              const char* text, uint32_t text_string_id,
                                                              const char* note);
RADICLE_API radicle_status radicle_plugin_add_quest_log_entry(radicle_plugin* plugin, radicle_form_key key,
                                                              uint16_t stage_index, uint8_t flags,
                                                              radicle_name_kind text_kind, const char* text,
                                                              uint32_t text_string_id, const char* note);
/* Constraint: free with radicle_free_bytes; a log entry token is only valid for the plugin and master list it was read from. */
RADICLE_API radicle_status radicle_plugin_quest_log_tokens(radicle_plugin* plugin, radicle_form_key key,
                                                           uint8_t** out_text, size_t* out_size);
/* Constraint: entries_json is the stage's whole log list: {flags, logText, note, logTextId?, conditions?, native?}. */
RADICLE_API radicle_status radicle_plugin_set_quest_stage_log(radicle_plugin* plugin, radicle_form_key key,
                                                              uint16_t stage_index, const char* entries_json);

// Constraint: text_kind is ABSENT, INLINE (UTF-8 input stored as Windows-1252, non-localized plugin; text Windows-1252 cannot hold is refused) or STRING_ID (localized plugin).
RADICLE_API radicle_status radicle_plugin_add_quest_objective(radicle_plugin* plugin, radicle_form_key key,
                                                              uint16_t index, uint32_t flags,
                                                              radicle_name_kind text_kind, const char* text,
                                                              uint32_t text_string_id);
// Constraint: replaces the flags; ABSENT text keeps the display text; targets stay.
RADICLE_API radicle_status radicle_plugin_set_quest_objective(radicle_plugin* plugin, radicle_form_key key,
                                                              uint16_t index, uint32_t flags,
                                                              radicle_name_kind text_kind, const char* text,
                                                              uint32_t text_string_id);
RADICLE_API radicle_status radicle_plugin_remove_quest_objective(radicle_plugin* plugin, radicle_form_key key,
                                                                 uint16_t index);
RADICLE_API radicle_status radicle_plugin_reorder_quest_objective(radicle_plugin* plugin, radicle_form_key key,
                                                                  uint16_t index, size_t to);
// Constraint: keyword.plugin == NULL writes no keyword.
RADICLE_API radicle_status radicle_plugin_add_quest_objective_target(radicle_plugin* plugin,
                                                                     radicle_form_key key,
                                                                     uint16_t objective_index, int32_t alias,
                                                                     uint32_t flags, radicle_form_key keyword);
RADICLE_API radicle_status radicle_plugin_set_quest_objective_target(radicle_plugin* plugin,
                                                                     radicle_form_key key,
                                                                     uint16_t objective_index, size_t target_index,
                                                                     int32_t alias, uint32_t flags,
                                                                     radicle_form_key keyword);
RADICLE_API radicle_status radicle_plugin_remove_quest_objective_target(radicle_plugin* plugin,
                                                                        radicle_form_key key,
                                                                        uint16_t objective_index,
                                                                        size_t target_index);

// Constraint: flags are always written; name is UTF-8 stored as Windows-1252; a form key with a NULL plugin is absent; other alias members are not input.
typedef struct radicle_quest_alias_input {
  radicle_quest_alias_kind kind;
  uint32_t id;
  const char* name;
  uint32_t flags;
  uint8_t has_force_into_alias;
  int32_t force_into_alias;
  uint8_t has_closest_to_alias;
  int32_t closest_to_alias;
  radicle_quest_fill_type fill_type;
  radicle_form_key target;
  radicle_form_key secondary_target;
  uint8_t has_fill_alias;
  int32_t fill_alias;
  uint16_t create_mode;
  uint32_t level;
  uint32_t near_type;
  uint32_t event;
  uint32_t event_data;
  const radicle_quest_collection_entry* collection_entries;
  size_t collection_entry_count;
} radicle_quest_alias_input;

RADICLE_API radicle_status radicle_plugin_add_quest_alias(radicle_plugin* plugin, radicle_form_key key,
                                                          const radicle_quest_alias_input* alias);
// Constraint: replace keeps the alias members the input does not write, so FILL_NONE leaves an existing fill in place; reference and location aliases only, alias->id == alias_id.
RADICLE_API radicle_status radicle_plugin_replace_quest_alias(radicle_plugin* plugin, radicle_form_key key,
                                                              uint32_t alias_id,
                                                              const radicle_quest_alias_input* alias);
RADICLE_API radicle_status radicle_plugin_remove_quest_alias(radicle_plugin* plugin, radicle_form_key key,
                                                             uint32_t alias_id);
RADICLE_API radicle_status radicle_plugin_reorder_quest_alias(radicle_plugin* plugin, radicle_form_key key,
                                                              uint32_t alias_id, size_t to);
RADICLE_API radicle_status radicle_plugin_set_quest_alias_packages(radicle_plugin* plugin, radicle_form_key key,
                                                                   uint32_t alias_id,
                                                                   const radicle_form_key* packages,
                                                                   size_t package_count);

typedef struct radicle_story_manager_tree radicle_story_manager_tree;

typedef enum radicle_story_manager_node_kind {
  RADICLE_STORY_MANAGER_NODE_BRANCH = 0,
  RADICLE_STORY_MANAGER_NODE_QUEST = 1,
  RADICLE_STORY_MANAGER_NODE_EVENT = 2
} radicle_story_manager_node_kind;

typedef struct radicle_story_manager_quest_entry {
  radicle_form_key quest;
  uint8_t has_hours_until_reset;
  float hours_until_reset;
} radicle_story_manager_quest_entry;

typedef struct radicle_story_manager_node {
  radicle_form_key key;
  radicle_story_manager_node_kind kind;
  const char* source_plugin;
  const char* editor_id;
  radicle_form_key parent_node;
  radicle_form_key previous_node;
  uint32_t flags;
  uint8_t has_max_concurrent_quests;
  uint32_t max_concurrent_quests;
  uint8_t has_event_type;
  uint32_t event_type;
  uint8_t has_num_quests_to_run;
  uint32_t num_quests_to_run;
  uint8_t has_hours_until_reset;
  float hours_until_reset;
  uint8_t has_parent_index;
  size_t parent_index;
  size_t first_child;
  size_t child_count;
  size_t first_condition;
  size_t condition_count;
  size_t first_quest;
  size_t quest_count;
  size_t unresolved_link_count;
} radicle_story_manager_node;

typedef struct radicle_story_manager_tree_view {
  const radicle_story_manager_node* nodes;
  size_t node_count;
  const size_t* roots;
  size_t root_count;
  const size_t* children;
  size_t child_count;
  const radicle_quest_condition* conditions;
  size_t condition_count;
  const radicle_story_manager_quest_entry* quests;
  size_t quest_count;
} radicle_story_manager_tree_view;

RADICLE_API radicle_status radicle_story_manager_node_read(const radicle_plugin* plugin,
                                                           const char* form_key,
                                                           radicle_story_manager_tree** out_tree);
RADICLE_API radicle_status radicle_story_manager_node_read_env(const radicle_env* env,
                                                               radicle_form_key key,
                                                               radicle_story_manager_tree** out_tree);
RADICLE_API radicle_status radicle_story_manager_tree_read(const radicle_plugin* plugin,
                                                           radicle_story_manager_tree** out_tree);
RADICLE_API radicle_status radicle_story_manager_tree_read_env(const radicle_env* env,
                                                               radicle_story_manager_tree** out_tree);
RADICLE_API radicle_status radicle_story_manager_tree_get_view(const radicle_story_manager_tree* tree,
                                                               radicle_story_manager_tree_view* out_view);
RADICLE_API void radicle_story_manager_tree_destroy(radicle_story_manager_tree* tree);

/* Constraint: version of key held by the named plugin, not the winner; NOT_FOUND when the plugin is not loaded or holds no version. */
RADICLE_API radicle_status radicle_env_version_in_plugin(const radicle_env* env, radicle_form_key key,
                                                         const char* plugin_filename,
                                                         const radicle_record** out_record);

/* Constraint: the env holds a copy of the plugin as it is now, unsaved edits included, and never sees later edits; destroy it with radicle_env_destroy; master kinds come from the plugin's own master list. */
RADICLE_API radicle_status radicle_env_from_plugin(const radicle_plugin* plugin, radicle_env** out_env);

/* Constraint: the _record variants read the QUST version the record handle names instead of the winner, and the record must be a QUST of env. */
RADICLE_API radicle_status radicle_quest_runtime_rows_record(const radicle_env* env, const radicle_record* record,
                                                             char*** out_rows, size_t* out_count);
RADICLE_API radicle_status radicle_quest_runtime_properties_record(const radicle_env* env, const radicle_record* record,
                                                                   radicle_quest_property** out_properties,
                                                                   size_t* out_count);
RADICLE_API radicle_status radicle_quest_structure_read_record(const radicle_env* env, const radicle_record* record,
                                                               radicle_quest_structure** out_structure);

#ifdef __cplusplus
}
#endif
