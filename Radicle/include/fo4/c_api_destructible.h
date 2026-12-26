#pragma once

#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum radicle_destructible_header_status {
  RADICLE_DESTRUCTIBLE_HEADER_UPDATED = 0,
  RADICLE_DESTRUCTIBLE_HEADER_PRESENT = 1,
  RADICLE_DESTRUCTIBLE_HEADER_MISSING = 2,
  RADICLE_DESTRUCTIBLE_HEADER_UNKNOWN_ORDER = 3,
  RADICLE_DESTRUCTIBLE_HEADER_TOO_MANY_STAGES = 4
} radicle_destructible_header_status;

typedef enum radicle_destructible_stage_status {
  RADICLE_DESTRUCTIBLE_STAGE_UPDATED = 0,
  RADICLE_DESTRUCTIBLE_STAGE_HEADER_MISSING = 1,
  RADICLE_DESTRUCTIBLE_STAGE_INDEX_OUT_OF_RANGE = 2,
  RADICLE_DESTRUCTIBLE_STAGE_TOO_MANY_STAGES = 3,
  RADICLE_DESTRUCTIBLE_STAGE_INTERLEAVED = 4,
  RADICLE_DESTRUCTIBLE_STAGE_MALFORMED = 5,
  RADICLE_DESTRUCTIBLE_STAGE_PRESENT = 6
} radicle_destructible_stage_status;

typedef enum radicle_destructible_stage_member_status {
  RADICLE_DESTRUCTIBLE_STAGE_MEMBER_UPDATED = 0,
  RADICLE_DESTRUCTIBLE_STAGE_MEMBER_HEADER_MISSING = 1,
  RADICLE_DESTRUCTIBLE_STAGE_MEMBER_STAGE_INDEX_OUT_OF_RANGE = 2,
  RADICLE_DESTRUCTIBLE_STAGE_MEMBER_NOT_OPTIONAL = 3,
  RADICLE_DESTRUCTIBLE_STAGE_MEMBER_NO_DEFAULT = 4,
  RADICLE_DESTRUCTIBLE_STAGE_MEMBER_PRESENT = 5,
  RADICLE_DESTRUCTIBLE_STAGE_MEMBER_ABSENT = 6,
  RADICLE_DESTRUCTIBLE_STAGE_MEMBER_MODEL_REQUIRED = 7,
  RADICLE_DESTRUCTIBLE_STAGE_MEMBER_INTERLEAVED = 8,
  RADICLE_DESTRUCTIBLE_STAGE_MEMBER_MALFORMED = 9
} radicle_destructible_stage_member_status;

typedef enum radicle_destructible_edit_status {
  RADICLE_DESTRUCTIBLE_EDIT_UPDATED = 0,
  RADICLE_DESTRUCTIBLE_EDIT_HEADER_MISSING = 1,
  RADICLE_DESTRUCTIBLE_EDIT_INDEX_OUT_OF_RANGE = 2,
  RADICLE_DESTRUCTIBLE_EDIT_VALUE_OUT_OF_RANGE = 3,
  RADICLE_DESTRUCTIBLE_EDIT_INVALID_LINK = 4,
  RADICLE_DESTRUCTIBLE_EDIT_INTERLEAVED = 5,
  RADICLE_DESTRUCTIBLE_EDIT_MALFORMED = 6
} radicle_destructible_edit_status;

typedef enum radicle_destructible_stage_field {
  RADICLE_DESTRUCTIBLE_STAGE_FIELD_HEALTH_PERCENT = 0,
  RADICLE_DESTRUCTIBLE_STAGE_FIELD_INDEX = 1,
  RADICLE_DESTRUCTIBLE_STAGE_FIELD_MODEL_DAMAGE_STAGE = 2,
  RADICLE_DESTRUCTIBLE_STAGE_FIELD_FLAGS = 3,
  RADICLE_DESTRUCTIBLE_STAGE_FIELD_SELF_DAMAGE = 4,
  RADICLE_DESTRUCTIBLE_STAGE_FIELD_DEBRIS_COUNT = 5
} radicle_destructible_stage_field;

typedef struct radicle_destructible_member {
  char signature[5];
  const uint8_t* data;
  size_t size;
} radicle_destructible_member;

typedef struct radicle_destructible_resistance {
  radicle_form_key damage_type;
  uint32_t value;
} radicle_destructible_resistance;

typedef struct radicle_destructible_stage {
  const radicle_destructible_member* members;
  size_t member_count;
} radicle_destructible_stage;

typedef struct radicle_destructible_header {
  int32_t health;
  uint8_t stage_count;
  uint8_t flags;
} radicle_destructible_header;

typedef struct radicle_destructible_group {
  radicle_destructible_header header;
  const radicle_destructible_resistance* resistances;
  size_t resistance_count;
  const radicle_destructible_stage* stages;
  size_t stage_count;
} radicle_destructible_group;

// Constraint: group arrays and resistance owner names are owned by the caller and must be released with radicle_free_destructible_group; a refusal fills no group fields.
RADICLE_API radicle_status radicle_plugin_destructible_group_read(
    const radicle_plugin* plugin, radicle_form_key record, radicle_destructible_group* out_group,
    radicle_destructible_stage_status* out_status);
RADICLE_API void radicle_free_destructible_group(radicle_destructible_group* group);

RADICLE_API radicle_status radicle_plugin_insert_destructible_header(
    radicle_plugin* plugin, radicle_form_key record,
    radicle_destructible_header_status* out_status);
RADICLE_API radicle_status radicle_plugin_remove_destructible_header(
    radicle_plugin* plugin, radicle_form_key record,
    radicle_destructible_header_status* out_status);
RADICLE_API radicle_status radicle_plugin_insert_destructible_stage(
    radicle_plugin* plugin, radicle_form_key record, size_t index,
    radicle_destructible_stage_status* out_status);
RADICLE_API radicle_status radicle_plugin_remove_destructible_stage(
    radicle_plugin* plugin, radicle_form_key record, size_t index,
    radicle_destructible_stage_status* out_status);
RADICLE_API radicle_status radicle_plugin_insert_destructible_stage_member(
    radicle_plugin* plugin, radicle_form_key record, size_t stage_index, const char* member,
    radicle_destructible_stage_member_status* out_status);
RADICLE_API radicle_status radicle_plugin_remove_destructible_stage_member(
    radicle_plugin* plugin, radicle_form_key record, size_t stage_index, const char* member,
    radicle_destructible_stage_member_status* out_status);

// Constraint: the setters range check against the schema row and refuse with an edit status before any byte changes; set_header writes health and flags together or not at all; a record or index that does not exist is NOT_FOUND or INDEX_OUT_OF_RANGE, never an append.
RADICLE_API radicle_status radicle_plugin_destructible_set_header(
    radicle_plugin* plugin, radicle_form_key record, int64_t health, int64_t flags,
    radicle_destructible_edit_status* out_status);
RADICLE_API radicle_status radicle_plugin_destructible_set_stage_value(
    radicle_plugin* plugin, radicle_form_key record, size_t stage_index,
    radicle_destructible_stage_field field, int64_t value,
    radicle_destructible_edit_status* out_status);
// Constraint: *out_text is released with radicle_free_text; a record, stage or field that is not there is NOT_FOUND.
RADICLE_API radicle_status radicle_plugin_destructible_stage_value_text(
    const radicle_plugin* plugin, radicle_form_key record, size_t stage_index,
    radicle_destructible_stage_field field, char** out_text);
RADICLE_API radicle_status radicle_plugin_destructible_set_resistance_value(
    radicle_plugin* plugin, radicle_form_key record, size_t index, int64_t value,
    radicle_destructible_edit_status* out_status);
// Constraint: damage_type is LLLLLL:plugin.esp, or a bare hex FormID read against the plugin's master list; an empty or unresolvable link is INVALID_LINK.
RADICLE_API radicle_status radicle_plugin_destructible_set_resistance_damage_type(
    radicle_plugin* plugin, radicle_form_key record, size_t index, const char* damage_type,
    radicle_destructible_edit_status* out_status);
// Constraint: as above, and a target owned by another plugin must be a damage type in env, else INVALID_LINK; a null env refuses every such target.
RADICLE_API radicle_status radicle_plugin_destructible_set_resistance_damage_type_in_env(
    radicle_plugin* plugin, const radicle_env* env, radicle_form_key record, size_t index,
    const char* damage_type, radicle_destructible_edit_status* out_status);
// Constraint: text is [0x]HEX with an optional :plugin suffix that is ignored; the id has at most eight digits and a value up to 0xFFFFFF, else INVALID_ARGUMENT with the reason in the last error.
RADICLE_API radicle_status radicle_form_local_id_parse(const char* text, uint32_t* out_local_id);

#ifdef __cplusplus
}
#endif
