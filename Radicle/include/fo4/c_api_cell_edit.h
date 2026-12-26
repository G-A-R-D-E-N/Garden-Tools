#pragma once

#include "fo4/c_api_cell.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A patch handle is changed in place and only on success; a refused call must leave its bytes unchanged. */

typedef enum radicle_placed_edit_status {
  RADICLE_PLACED_EDIT_EDITED = 0,
  RADICLE_PLACED_EDIT_REFERENCE_MISSING = 1,
  RADICLE_PLACED_EDIT_REFERENCE_DELETED = 2,
  RADICLE_PLACED_EDIT_TARGET_CELL_MISSING = 3,
  RADICLE_PLACED_EDIT_FIELD_ABSENT = 4
} radicle_placed_edit_status;

typedef enum radicle_duplicate_status {
  RADICLE_DUPLICATE_DUPLICATED = 0,
  RADICLE_DUPLICATE_REFERENCE_MISSING = 1,
  RADICLE_DUPLICATE_REFERENCE_DELETED = 2,
  RADICLE_DUPLICATE_PARENT_CELL_MISSING = 3,
  RADICLE_DUPLICATE_UNSUPPORTED_SIGNATURE = 4
} radicle_duplicate_status;

typedef enum radicle_delete_status {
  RADICLE_DELETE_DELETED = 0,
  RADICLE_DELETE_MARKED_DELETED = 1,
  RADICLE_DELETE_REFERENCED = 2,
  RADICLE_DELETE_REFERENCE_MISSING = 3,
  RADICLE_DELETE_ALREADY_DELETED = 4
} radicle_delete_status;

typedef enum radicle_cell_override_status {
  RADICLE_CELL_OVERRIDE_INSERTED = 0,
  RADICLE_CELL_OVERRIDE_ALREADY_EXISTS = 1,
  RADICLE_CELL_OVERRIDE_SOURCE_MISSING = 2,
  RADICLE_CELL_OVERRIDE_NOT_A_CELL = 3
} radicle_cell_override_status;

typedef enum radicle_cell_edit_status {
  RADICLE_CELL_EDIT_EDITED = 0,
  RADICLE_CELL_EDIT_CELL_MISSING = 1,
  RADICLE_CELL_EDIT_CELL_DELETED = 2,
  RADICLE_CELL_EDIT_NOT_A_CELL = 3,
  RADICLE_CELL_EDIT_TARGET_MISSING = 4,
  RADICLE_CELL_EDIT_TARGET_TYPE_NOT_ALLOWED = 5,
  RADICLE_CELL_EDIT_TARGET_NOT_MASTER = 6,
  RADICLE_CELL_EDIT_INTERIOR_FLAG_LOCKED = 7,
  RADICLE_CELL_EDIT_INVALID_VALUE = 8,
  RADICLE_CELL_EDIT_MALFORMED = 9
} radicle_cell_edit_status;

/* A link key with a NULL plugin must mean no link; a non-null plugin must name a valid FormKey. */
typedef struct radicle_linked_reference_edit {
  radicle_form_key keyword;
  radicle_form_key reference;
} radicle_linked_reference_edit;

/* A has_ flag must be set for its field to apply; with has_comments set, a NULL comments must clear the text. */
typedef struct radicle_placed_edit {
  int32_t has_transform;
  float position[3];
  float rotation[3];
  int32_t has_scale;
  int32_t has_scale_value;
  float scale;
  int32_t has_editor_id;
  const char* editor_id;
  int32_t has_record_flags;
  uint32_t record_flags;
  int32_t has_comments;
  const char* comments;
  int32_t has_location_reference;
  radicle_form_key location_reference;
  int32_t has_ownership;
  radicle_form_key owner;
  int32_t no_crime;
  int32_t has_faction_rank;
  int32_t faction_rank;
  int32_t has_enable_parent;
  radicle_form_key enable_parent;
  uint8_t enable_parent_flags;
  int32_t has_linked_references;
  const radicle_linked_reference_edit* linked_references;
  size_t linked_reference_count;
  int32_t has_teleport;
  radicle_form_key teleport_door;
  float teleport_position[3];
  float teleport_rotation[3];
  int32_t has_primitive;
  float primitive_bounds[3];
  uint32_t primitive_type;
} radicle_placed_edit;

/* copied_from must borrow from env and dangles once env is destroyed or reloaded; it must be NULL unless status is EDITED. */
typedef struct radicle_placed_edit_result {
  radicle_placed_edit_status status;
  const char* copied_from;
  int32_t relocated;
} radicle_placed_edit_result;

typedef struct radicle_duplicate_options {
  float offset_position[3];
  float offset_rotation[3];
  int32_t keep_editor_id;
} radicle_duplicate_options;

typedef struct radicle_cell_lighting_edit {
  int32_t has_ambient;
  radicle_byte_color ambient;
  int32_t has_directional;
  radicle_byte_color directional;
  int32_t has_fog_near_color;
  radicle_byte_color fog_near_color;
  int32_t has_fog_near;
  float fog_near;
  int32_t has_fog_far;
  float fog_far;
  int32_t has_directional_rotation_xy;
  int32_t directional_rotation_xy;
  int32_t has_directional_rotation_z;
  int32_t directional_rotation_z;
  int32_t has_directional_fade;
  float directional_fade;
  int32_t has_fog_clip_distance;
  float fog_clip_distance;
  int32_t has_fog_power;
  float fog_power;
} radicle_cell_lighting_edit;

/* A has_ flag must be set for its field to apply; a link key with a NULL plugin must clear the link. */
typedef struct radicle_cell_edit {
  int32_t has_flags;
  uint16_t flags;
  int32_t has_lighting;
  radicle_cell_lighting_edit lighting;
  int32_t has_lighting_template;
  radicle_form_key lighting_template;
  int32_t has_water_height;
  float water_height;
  int32_t has_water;
  radicle_form_key water;
  int32_t has_image_space;
  radicle_form_key image_space;
  int32_t has_encounter_zone;
  radicle_form_key encounter_zone;
  int32_t has_location;
  radicle_form_key location;
  int32_t has_acoustic_space;
  radicle_form_key acoustic_space;
  int32_t has_music_type;
  radicle_form_key music_type;
  int32_t has_sky_weather_region;
  radicle_form_key sky_weather_region;
  int32_t has_god_rays;
  radicle_form_key god_rays;
  int32_t has_lock_list;
  radicle_form_key lock_list;
  int32_t has_owner;
  radicle_form_key owner;
  int32_t has_owner_rank;
  int32_t owner_rank;
  int32_t has_regions;
  const radicle_form_key* regions;
  size_t region_count;
} radicle_cell_edit;

typedef enum radicle_cell_relocate_status {
  RADICLE_CELL_RELOCATE_RELOCATED = 0,
  RADICLE_CELL_RELOCATE_UNCHANGED = 1,
  RADICLE_CELL_RELOCATE_CELL_MISSING = 2,
  RADICLE_CELL_RELOCATE_CELL_DELETED = 3,
  RADICLE_CELL_RELOCATE_NOT_A_CELL = 4,
  RADICLE_CELL_RELOCATE_NOT_EXTERIOR = 5,
  RADICLE_CELL_RELOCATE_PERSISTENT_CELL = 6,
  RADICLE_CELL_RELOCATE_INVALID_COORDINATE = 7,
  RADICLE_CELL_RELOCATE_DESTINATION_OCCUPIED = 8,
  RADICLE_CELL_RELOCATE_MALFORMED = 9
} radicle_cell_relocate_status;

typedef enum radicle_persistence_status {
  RADICLE_PERSISTENCE_CHANGED = 0,
  RADICLE_PERSISTENCE_UNCHANGED = 1,
  RADICLE_PERSISTENCE_REFERENCE_MISSING = 2,
  RADICLE_PERSISTENCE_REFERENCE_DELETED = 3,
  RADICLE_PERSISTENCE_NOT_A_PLACED_REFERENCE = 4,
  RADICLE_PERSISTENCE_TARGET_CELL_MISSING = 5
} radicle_persistence_status;

/* env is a disk snapshot, so an edit to patch must stay invisible to it until patch is written and env is reloaded. */
/* Status pointers must be written only once the arguments validate; a refusal must return an error status with radicle_last_error text. */
RADICLE_API radicle_status radicle_plugin_edit_placed_reference(radicle_plugin* patch,
                                                                const radicle_env* env,
                                                                radicle_form_key reference,
                                                                const radicle_placed_edit* edit,
                                                                radicle_placed_edit_result* out_result);

/* extras_json is an object of lock, primitive, openByDefault, ignoredBySandbox, removeTeleport, fields, layer, teleport (flags, transitionInterior; needs has_teleport), scriptValues, scriptArrays, scriptStructure and shownBase; an unknown key refuses the edit. */
/* shownBase refuses a lock, teleport (set or removed), script, linked reference, ownership, enable parent or primitive edit when the patch record no longer holds what env shows. */
RADICLE_API radicle_status radicle_plugin_edit_placed_reference_json(radicle_plugin* patch,
                                                                     const radicle_env* env,
                                                                     radicle_form_key reference,
                                                                     const radicle_placed_edit* edit,
                                                                     const char* extras_json,
                                                                     radicle_placed_edit_result* out_result);

/* Deletes a CELL that patch created, with its children; refused while a loaded plugin overrides or links to any of them. */
RADICLE_API radicle_status radicle_plugin_delete_cell(radicle_plugin* patch,
                                                      const radicle_env* env,
                                                      radicle_form_key cell,
                                                      size_t* out_references,
                                                      size_t* out_navmeshes);
/* options may be NULL and must then mean a zero offset; out_new must be set only when the status is DUPLICATED. */
/* out_new must borrow its plugin name from patch and dangles once patch is destroyed; it must not refer to env. */
RADICLE_API radicle_status radicle_plugin_duplicate_placed_reference(radicle_plugin* patch,
                                                                     const radicle_env* env,
                                                                     radicle_form_key reference,
                                                                     const radicle_duplicate_options* options,
                                                                     radicle_duplicate_status* out_status,
                                                                     radicle_form_key* out_new);
RADICLE_API radicle_status radicle_plugin_delete_placed_reference(radicle_plugin* patch,
                                                                  const radicle_env* env,
                                                                  radicle_form_key reference,
                                                                  radicle_delete_status* out_status);
/* The source must be a different handle from patch; an already present CELL reports ALREADY_EXISTS with OK. */
/* cell must be located in source by its full FormKey, so its owner may name a master of source; it is not ignored. */
RADICLE_API radicle_status radicle_plugin_copy_cell_override(radicle_plugin* patch,
                                                             const radicle_plugin* source,
                                                             radicle_form_key cell,
                                                             radicle_cell_override_status* out_status);
RADICLE_API radicle_status radicle_plugin_edit_cell(radicle_plugin* patch,
                                                    const radicle_env* env,
                                                    radicle_form_key cell,
                                                    const radicle_cell_edit* edit,
                                                    radicle_cell_edit_status* out_status);
/* Refuses an empty editor_id and one another CELL in the patch already uses; adds the CELL override if needed. */
RADICLE_API radicle_status radicle_plugin_set_cell_editor_id(radicle_plugin* patch,
                                                             const radicle_env* env,
                                                             radicle_form_key cell,
                                                             const char* editor_id,
                                                             radicle_cell_edit_status* out_status);
/* A moved exterior CELL carries its CELL children group to the destination; a refused move must leave patch bytes unchanged. */
/* The cell must already be in patch; a caller must treat RELOCATED and UNCHANGED as success and must not expect UNCHANGED to rewrite bytes. */
/* A master-only cell, an interior cell and the persistent exterior cell must be refused rather than filed into a grid group. */
RADICLE_API radicle_status radicle_plugin_relocate_exterior_cell(radicle_plugin* patch,
                                                                 radicle_form_key cell,
                                                                 int32_t x,
                                                                 int32_t y,
                                                                 radicle_cell_relocate_status* out_status);

/* A nonzero persistent must file the reference in its CELL persistent group and zero in its temporary group, keeping its FormID. */
/* A refusal must leave patch unchanged; an exterior destination CELL missing from patch must be copied from env or created. */
RADICLE_API radicle_status radicle_plugin_set_placed_persistent(radicle_plugin* patch,
                                                                const radicle_env* env,
                                                                radicle_form_key reference,
                                                                int32_t persistent,
                                                                radicle_persistence_status* out_status);

typedef struct radicle_edit_history radicle_edit_history;

/* Must start with empty undo and redo stacks; the handle is released with radicle_plugin_history_destroy. */
RADICLE_API radicle_status radicle_plugin_history_create(radicle_edit_history** out_history);
RADICLE_API void radicle_plugin_history_destroy(radicle_edit_history* history);
/* Must be called with the patch as it is before an edit; the history keeps its own copy of that snapshot. */
RADICLE_API radicle_status radicle_plugin_history_record(radicle_edit_history* history,
                                                         const radicle_plugin* before);
/* Must replace patch only on success; an empty stack must refuse with INVALID_ARGUMENT and leave patch unchanged. */
RADICLE_API radicle_status radicle_plugin_history_undo(radicle_edit_history* history, radicle_plugin* patch);
/* Must replace patch only on success; an empty stack must refuse with INVALID_ARGUMENT and leave patch unchanged. */
RADICLE_API radicle_status radicle_plugin_history_redo(radicle_edit_history* history, radicle_plugin* patch);
RADICLE_API radicle_status radicle_plugin_history_undo_count(const radicle_edit_history* history, size_t* out_count);
RADICLE_API radicle_status radicle_plugin_history_redo_count(const radicle_edit_history* history, size_t* out_count);
/* Must advance on record, undo and redo, and never on a refusal. */
RADICLE_API radicle_status radicle_plugin_history_revision(const radicle_edit_history* history,
                                                           uint64_t* out_revision);

typedef enum radicle_paste_status {
  RADICLE_PASTE_PASTED = 0,
  RADICLE_PASTE_REFERENCE_MISSING = 1,
  RADICLE_PASTE_REFERENCE_DELETED = 2,
  RADICLE_PASTE_UNSUPPORTED_SIGNATURE = 3,
  RADICLE_PASTE_TARGET_CELL_MISSING = 4,
  RADICLE_PASTE_OUTSIDE_WORLDSPACE = 5
} radicle_paste_status;

typedef struct radicle_paste_item {
  radicle_form_key reference;
  float position[3];
  float rotation[3];
} radicle_paste_item;

/* Must paste every item or none: the first refusal leaves patch unchanged, sets out_status and out_failed_index, and returns a non-OK status. */
/* out_new_references gets one key per item in item order, owned by the patch filename; free the array with radicle_free_form_keys. */
/* out_status is meaningful with PASTED or a per-item refusal; every other failure leaves it at REFERENCE_MISSING. */
/* Pasting follows paste_placed_reference: the copy keeps every field but its editor ID, a persistent exterior copy lands in the worldspace persistent CELL and a temporary one in the grid CELL its position falls in. */
RADICLE_API radicle_status radicle_plugin_paste_placed_references(radicle_plugin* patch,
                                                                  const radicle_env* env,
                                                                  radicle_form_key target_cell,
                                                                  const radicle_paste_item* items,
                                                                  size_t count,
                                                                  radicle_paste_status* out_status,
                                                                  size_t* out_failed_index,
                                                                  radicle_form_key** out_new_references);

typedef enum radicle_batch_scope {
  RADICLE_BATCH_SCOPE_REFERENCES = 0,
  RADICLE_BATCH_SCOPE_CELL = 1,
  RADICLE_BATCH_SCOPE_LOADED = 2
} radicle_batch_scope;

typedef struct radicle_batch_selection {
  int32_t scope;
  const radicle_form_key* references;
  size_t reference_count;
  radicle_form_key cell;
  int32_t has_match_base;
  radicle_form_key match_base;
} radicle_batch_selection;

/* The most references one batch, multibound assignment or collection takes. */
RADICLE_API size_t radicle_batch_target_limit(void);

/* RADICLE_BATCH_SCOPE_LOADED must carry match_base; collecting stops one past 2000 references, so a count above 2000 means the batch is too large. */
/* out_cells counts the CELLs the references live in; the keys are owned by env and the array is freed with radicle_free_form_keys. */
RADICLE_API radicle_status radicle_env_collect_batch_targets(const radicle_env* env,
                                                             const radicle_batch_selection* selection,
                                                             radicle_form_key** out_references,
                                                             size_t* out_count,
                                                             size_t* out_cells);

/* A has_ flag of zero leaves that field alone; a NULL plugin in enable_parent or layer clears the field instead of linking. */
typedef struct radicle_batch_action {
  int32_t has_replace_base;
  radicle_form_key replace_base;
  int32_t has_enable_parent;
  radicle_form_key enable_parent;
  uint8_t enable_parent_flags;
  int32_t has_layer;
  radicle_form_key layer;
  int32_t has_persistent;
  int32_t persistent;
} radicle_batch_action;

/* Requires at most 2000 references and every linked key a master of patch; a refused batch leaves patch unchanged. */
/* out_skipped is one message per reference the action could not change, freed with radicle_free_string_array; out_changed counts changed references. */
RADICLE_API radicle_status radicle_plugin_apply_placed_batch(radicle_plugin* patch,
                                                             const radicle_env* env,
                                                             const radicle_form_key* references,
                                                             size_t count,
                                                             const radicle_batch_action* action,
                                                             size_t* out_changed,
                                                             char*** out_skipped,
                                                             size_t* out_skipped_count);

typedef struct radicle_cell_duplicate_result {
  radicle_form_key cell;
  size_t references;
  size_t navmeshes_skipped;
} radicle_cell_duplicate_result;

/* The cell must be a live interior CELL and editor_id unused by the CELLs of patch; a refusal is INVALID_ARGUMENT and leaves patch unchanged. */
/* Navmeshes are not copied; their count comes back in navmeshes_skipped. */
RADICLE_API radicle_status radicle_plugin_duplicate_interior_cell(radicle_plugin* patch,
                                                                  const radicle_env* env,
                                                                  radicle_form_key cell,
                                                                  const char* editor_id,
                                                                  radicle_cell_duplicate_result* out_result);

/* The WRLD takes the schema defaults and gets its persistent CELL; editor_id must be non-empty and unused by the WRLDs of plugin, otherwise INVALID_ARGUMENT with plugin unchanged. */
RADICLE_API radicle_status radicle_plugin_create_worldspace(radicle_plugin* plugin,
                                                            const char* editor_id,
                                                            radicle_form_key* out_worldspace,
                                                            radicle_form_key* out_persistent_cell);

typedef enum radicle_world_edit_status {
  RADICLE_WORLD_EDIT_EDITED = 0,
  RADICLE_WORLD_EDIT_WORLD_MISSING = 1,
  RADICLE_WORLD_EDIT_WORLD_DELETED = 2,
  RADICLE_WORLD_EDIT_NOT_A_WORLD = 3,
  RADICLE_WORLD_EDIT_TARGET_MISSING = 4,
  RADICLE_WORLD_EDIT_TARGET_TYPE_NOT_ALLOWED = 5,
  RADICLE_WORLD_EDIT_TARGET_NOT_MASTER = 6,
  RADICLE_WORLD_EDIT_INVALID_VALUE = 7,
  RADICLE_WORLD_EDIT_MALFORMED = 8
} radicle_world_edit_status;

/* changes_json is a nonempty object keyed by Parent, ParentFlags, Climate, Water, LightingTemplate, DefaultLandHeight, DefaultWaterHeight, BoundsMin, BoundsMax, Flags, LodWater, LodWaterHeight, MapUsable, MapNW, MapSE, FixedCenter, MapOffset, LodMultiplier, Music, EncounterZone, Location and MapImage. */
/* A link is a "<hex id>:<plugin>" FormKey string or null to clear it, a point is [x, y], MapOffset is [scale, x, y, z] and MapImage is a path or null; an unknown key or a malformed value is INVALID_ARGUMENT. */
/* A refusal leaves patch unchanged; out_copied_from names the plugin the WRLD was copied from, borrowed from env and NULL when the patch already held it. */
RADICLE_API radicle_status radicle_plugin_set_world_properties(radicle_plugin* patch,
                                                               const radicle_env* env,
                                                               radicle_form_key world,
                                                               const char* changes_json,
                                                               radicle_world_edit_status* out_status,
                                                               const char** out_copied_from);

typedef enum radicle_region_edit_status {
  RADICLE_REGION_EDIT_EDITED = 0,
  RADICLE_REGION_EDIT_REGION_MISSING = 1,
  RADICLE_REGION_EDIT_REGION_DELETED = 2,
  RADICLE_REGION_EDIT_NOT_A_REGION = 3,
  RADICLE_REGION_EDIT_TARGET_MISSING = 4,
  RADICLE_REGION_EDIT_TARGET_TYPE_NOT_ALLOWED = 5,
  RADICLE_REGION_EDIT_TARGET_NOT_MASTER = 6,
  RADICLE_REGION_EDIT_INVALID_VALUE = 7,
  RADICLE_REGION_EDIT_MALFORMED = 8
} radicle_region_edit_status;

/* changes_json is a nonempty object with mapColor [r, g, b], worldspace, areas [{edgeFalloff, points [[x, y]], anam}] and entries [{source, type, override, priority, music, mapName {text | bytes | stringId}, objects, grasses, weathers [{weather, chance, global}], sounds [{sound, flags, chance}], lodMultiplier, occlusion}]. */
/* Each block named is rewritten and the others stay byte-identical; a mapName stringId is accepted only by a localized patch and is INVALID_VALUE for a non-localized one, so a caller must resolve it to mapName text or bytes first. So is copying a localized region with a map name into a non-localized patch without new entries. A non-localized patch stores mapName bytes verbatim and an empty name as an empty string; a null mapName writes none. A refusal leaves patch unchanged. */
RADICLE_API radicle_status radicle_plugin_set_region(radicle_plugin* patch,
                                                     const radicle_env* env,
                                                     radicle_form_key region,
                                                     const char* changes_json,
                                                     radicle_region_edit_status* out_status,
                                                     const char** out_copied_from);

/* Creates a REGN with that editor ID in patch and points it at the worldspace; a refusal leaves patch unchanged. */
RADICLE_API radicle_status radicle_plugin_create_region(radicle_plugin* patch,
                                                        const radicle_env* env,
                                                        radicle_form_key worldspace,
                                                        const char* editor_id,
                                                        radicle_form_key* out_key);

/* The base must be a base object record (the schema sigBaseObjects set) of patch or env; NPC_ makes an ACHR and every other base a REFR. */
/* A cell owned by a master is copied into patch as an override first; the base's plugin must be a master of patch or patch itself. */
/* editor_id may be null or empty; has_scale zero keeps the default scale. Any refusal leaves patch unchanged. */
RADICLE_API radicle_status radicle_plugin_place_reference(radicle_plugin* patch,
                                                          const radicle_env* env,
                                                          radicle_form_key cell,
                                                          radicle_form_key base,
                                                          const float position[3],
                                                          const float rotation[3],
                                                          int32_t persistent,
                                                          int32_t initially_disabled,
                                                          int32_t has_scale,
                                                          float scale,
                                                          const char* editor_id,
                                                          radicle_form_key* out_key);

typedef struct radicle_cell_move_result {
  radicle_cell_relocate_status status;
  int32_t relocated;
  size_t incoming_teleports_updated;
  int32_t navmesh_links_updated;
} radicle_cell_move_result;

/* Interior CELLs are refused with NOT_EXTERIOR and a move to the current grid reports UNCHANGED; both leave patch untouched, including no override copy. */
/* A CELL owned by a master is copied into patch first, with its placed references and navmeshes; teleports into the moved cell are translated by the grid delta and counted. */
/* Navmesh links of neighbouring cells are not rebuilt: navmesh_links_updated stays zero and the caller must finalize the navmeshes. */
RADICLE_API radicle_status radicle_plugin_move_cell_to_grid(radicle_plugin* patch,
                                                            const radicle_env* env,
                                                            radicle_form_key cell,
                                                            int32_t x,
                                                            int32_t y,
                                                            radicle_cell_move_result* out_result);

typedef enum radicle_cleanup_mode { RADICLE_CLEANUP_MODE_DEDUPE = 0, RADICLE_CLEANUP_MODE_EXCESS = 1 } radicle_cleanup_mode;

typedef struct radicle_cleanup_options {
  radicle_cleanup_mode mode;
  int32_t has_max_count;
  size_t max_count;
  int32_t by_model;
} radicle_cleanup_options;

/* The plan JSON is {cell, mode, entries[{formKey, keptFormKey|null, reason: duplicate|duplicateOfSpecial|excess}], counts{total, duplicate, duplicateOfSpecial, excess}}; free it with radicle_free_text. */
/* Excess mode requires has_max_count; by_model also treats references to different bases with the same model as duplicates. */
RADICLE_API radicle_status radicle_env_plan_cell_cleanup(const radicle_env* env,
                                                         radicle_form_key cell,
                                                         const radicle_cleanup_options* options,
                                                         char** out_plan_json);

/* Plans against env and deletes the planned references in patch; a refused plan (a referenced or missing entry) leaves patch unchanged. out_deleted counts the planned entries. */
RADICLE_API radicle_status radicle_plugin_apply_cell_cleanup(radicle_plugin* patch,
                                                             const radicle_env* env,
                                                             radicle_form_key cell,
                                                             const radicle_cleanup_options* options,
                                                             size_t* out_deleted);

typedef struct radicle_workshop_setup {
  radicle_form_key workbench;
  radicle_form_key primitive_keyword;
  int32_t has_primitive;
  radicle_form_key primitive;
  int32_t has_location;
  radicle_form_key location;
  int32_t has_primitive_base;
  radicle_form_key primitive_base;
  int32_t has_primitive_size;
  float primitive_size[3];
} radicle_workshop_setup;

/* The context JSON is {keywords[{name, required, found}], primitiveKeyword, primitiveBase|null}; free it with radicle_free_text. */
/* A load order without the required keyword is NOT_FOUND; a location that is not a LCTN record is INVALID_ARGUMENT. */
RADICLE_API radicle_status radicle_env_workshop_context(const radicle_env* env,
                                                        int32_t has_location,
                                                        radicle_form_key location,
                                                        char** out_context_json);

/* The report JSON is {issues[{code, message, fixable, fixed}], linkedPrimitive|null, location|null}; free it with radicle_free_text. */
/* The workbench must be a placed REFR present in env; a missing env record is NOT_FOUND. Without has_primitive_size the primitive is 2048 x 2048 x 1024. */
RADICLE_API radicle_status radicle_env_validate_workshop_setup(const radicle_env* env,
                                                               const radicle_workshop_setup* setup,
                                                               char** out_report_json);

/* Fixes only the issues the validation marked fixable; the keyword, primitive, primitive base and location owners must be masters of patch. */
RADICLE_API radicle_status radicle_plugin_apply_workshop_setup(radicle_plugin* patch,
                                                               const radicle_env* env,
                                                               const radicle_workshop_setup* setup,
                                                               char** out_report_json);

/* The request JSON is {kind: "scol"|"pkin", references: [FormKey text], cell?, matchBase?, pivot?: {x, y, z}}; cell with matchBase adds that cell's matching references. */
/* The plan JSON is {cell, pivot, members[{reference, base, baseType}], refused[], skipped[]}; free it with radicle_free_text. At most 2000 references. */
RADICLE_API radicle_status radicle_env_plan_collection(const radicle_env* env,
                                                       const char* request_json,
                                                       char** out_plan_json);

/* The request adds editorId (required) and replaceMembers; a plan with refusals or no members is INVALID_ARGUMENT, as is a member that already has a record in patch (collections are planned from the load order only). */
/* Every member base and owner must already be a master of patch; the result JSON is {record, cell, replacement, members, skipped[]} where skipped holds planning skips and failed replacement deletions. */
RADICLE_API radicle_status radicle_plugin_create_collection(radicle_plugin* patch,
                                                            const radicle_env* env,
                                                            const char* request_json,
                                                            char** out_result_json);

/* kind is room, portal, occlusionPlane, occlusionBox, multibound or primitive; cell, transform {x, y, z, rx, ry, rz}, size, color, width, height, editorId and base are optional per kind. */
/* A missing base is looked up by the marker editor ID in env; portal needs roomA and roomB. The base and room owners are added to the masters of patch. Result JSON: {reference, base, references?}. */
RADICLE_API radicle_status radicle_plugin_create_authored_reference(radicle_plugin* patch,
                                                                    const radicle_env* env,
                                                                    const char* request_json,
                                                                    char** out_result_json);

/* has_multibound zero clears the link. Takes 1 to 2000 references; out_skipped_json is a JSON array of reasons, freed with radicle_free_text. */
/* The multibound owner must be a master of patch; patch is left unchanged when nothing changed. */
RADICLE_API radicle_status radicle_plugin_assign_multibound(radicle_plugin* patch,
                                                            const radicle_env* env,
                                                            int32_t has_multibound,
                                                            radicle_form_key multibound,
                                                            const radicle_form_key* references,
                                                            size_t count,
                                                            size_t* out_changed,
                                                            char** out_skipped_json);

/* The audit lists the plugin's own duplicate placed references and identical overrides, optionally narrowed to one CELL; row_limit 0 means 500 and is capped at 5000. */
/* The audit JSON is {counts{duplicates, identicalOverrides, deletedReferences}, duplicates[{cell, entries[{formKey, keptFormKey, reason}]}], identicalOverrides[{formKey, type, previousPlugin}], truncated}; free it with radicle_free_text. */
/* env must hold the plugin by file name; deleted references are only counted. */
RADICLE_API radicle_status radicle_plugin_audit_cells(const radicle_plugin* plugin,
                                                      const radicle_env* env,
                                                      int32_t has_cell,
                                                      radicle_form_key cell,
                                                      int32_t by_model,
                                                      size_t row_limit,
                                                      char** out_audit_json);

/* Removes every audited duplicate and identical override; a refusal leaves patch unchanged. env must hold the same content as patch: an audited record changed since env was loaded is a refusal. */
RADICLE_API radicle_status radicle_plugin_apply_cell_audit(radicle_plugin* patch,
                                                           const radicle_env* env,
                                                           int32_t has_cell,
                                                           radicle_form_key cell,
                                                           int32_t by_model,
                                                           size_t* out_duplicates,
                                                           size_t* out_identical);

/* blueprint_path is a settlement blueprint JSON file; without has_cell the blueprint's own cell is used and must be loaded. */
/* The report JSON is {settlementName, cellFormKey, interior, itemCount, placeCount, skippedCount, skippedByReason, baseOwners[], connectedObjectsSkipped, extraDataSkipped, placements[], skipped[], listTruncated}, 500 rows per list, baseOwners covering every placement; free it with radicle_free_text. */
/* Items with a base the schema does not list as a base object are skipped with reason not_placeable; a bad file is PARSE_ERROR. */
RADICLE_API radicle_status radicle_env_plan_settlement_blueprint(const radicle_env* env,
                                                                 const char* blueprint_path,
                                                                 int32_t has_cell,
                                                                 radicle_form_key cell,
                                                                 char** out_report_json);

/* Places every planned item as a temporary reference and adds created to the report; the base owners must be masters of patch, otherwise INVALID_ARGUMENT with patch unchanged. */
RADICLE_API radicle_status radicle_plugin_apply_settlement_blueprint(radicle_plugin* patch,
                                                                     const radicle_env* env,
                                                                     const char* blueprint_path,
                                                                     int32_t has_cell,
                                                                     radicle_form_key cell,
                                                                     char** out_report_json);

#ifdef __cplusplus
}
#endif
