#pragma once

#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum radicle_esl_compaction_status {
  RADICLE_ESL_COMPACTED = 0,
  RADICLE_ESL_ALREADY_COMPATIBLE = 1,
  RADICLE_ESL_CAPACITY_EXCEEDED = 2,
  RADICLE_ESL_BLOCKED_NESTED_RECORDS = 3,
  RADICLE_ESL_REKEY_FAILED = 4
} radicle_esl_compaction_status;

typedef enum radicle_record_flag_status {
  RADICLE_RECORD_FLAGS_CHANGED = 0,
  RADICLE_RECORD_FLAGS_UNCHANGED = 1,
  RADICLE_RECORD_FLAGS_RECORD_MISSING = 2,
  RADICLE_RECORD_FLAGS_HEADER_RECORD = 3,
  RADICLE_RECORD_FLAGS_DELETED_BIT = 4,
  RADICLE_RECORD_FLAGS_TARGET_CELL_MISSING = 5
} radicle_record_flag_status;

typedef enum radicle_record_flag_bit_status {
  RADICLE_RECORD_FLAG_BIT_CHANGED = 0,
  RADICLE_RECORD_FLAG_BIT_UNCHANGED = 1,
  RADICLE_RECORD_FLAG_BIT_RECORD_MISSING = 2,
  RADICLE_RECORD_FLAG_BIT_HEADER_RECORD = 3,
  RADICLE_RECORD_FLAG_BIT_DELETED_BIT = 4,
  RADICLE_RECORD_FLAG_BIT_TARGET_CELL_MISSING = 5,
  RADICLE_RECORD_FLAG_BIT_STORAGE_BIT = 6,
  RADICLE_RECORD_FLAG_BIT_PERSISTENT_ON_PLACED = 7,
  RADICLE_RECORD_FLAG_BIT_NOT_A_NAMED_FLAG = 8
} radicle_record_flag_bit_status;

typedef enum radicle_master_reorder_status {
  RADICLE_MASTER_REORDERED = 0,
  RADICLE_MASTER_REORDER_WRONG_COUNT = 1,
  RADICLE_MASTER_REORDER_EMPTY_NAME = 2,
  RADICLE_MASTER_REORDER_DUPLICATE = 3,
  RADICLE_MASTER_REORDER_UNKNOWN_MASTER = 4
} radicle_master_reorder_status;

typedef enum radicle_mark_deleted_status {
  RADICLE_MARK_DELETED_MARKED = 0,
  RADICLE_MARK_DELETED_ALREADY_DELETED = 1,
  RADICLE_MARK_DELETED_RECORD_MISSING = 2,
  RADICLE_MARK_DELETED_LOCAL_RECORD = 3,
  RADICLE_MARK_DELETED_HEADER_RECORD = 4
} radicle_mark_deleted_status;

typedef enum radicle_record_delete_status {
  RADICLE_RECORD_DELETE_DELETED = 0,
  RADICLE_RECORD_DELETE_RECORD_MISSING = 1,
  RADICLE_RECORD_DELETE_NOT_LOCAL = 2,
  RADICLE_RECORD_DELETE_REFERENCED = 3
} radicle_record_delete_status;

typedef enum radicle_undelete_status {
  RADICLE_UNDELETE_UNDELETED = 0,
  RADICLE_UNDELETE_NOT_DELETED = 1,
  RADICLE_UNDELETE_RECORD_MISSING = 2,
  RADICLE_UNDELETE_HEADER_RECORD = 3,
  RADICLE_UNDELETE_NOT_A_REFERENCE = 4,
  RADICLE_UNDELETE_INCOMPLETE_REFERENCE = 5,
  RADICLE_UNDELETE_INJECTED_RECORD = 6
} radicle_undelete_status;

typedef enum radicle_master_add_status {
  RADICLE_MASTER_ADDED = 0,
  RADICLE_MASTER_ALREADY_PRESENT = 1
} radicle_master_add_status;

typedef enum radicle_clean_masters_status {
  RADICLE_CLEAN_MASTERS_CLEANED = 0,
  RADICLE_CLEAN_MASTERS_NOTHING_UNUSED = 1,
  RADICLE_CLEAN_MASTERS_INCOMPLETE_USAGE = 2
} radicle_clean_masters_status;

RADICLE_API radicle_status radicle_plugin_set_hedr_next_form_id(radicle_plugin* plugin,
                                                                uint32_t next_form_id);

RADICLE_API radicle_status radicle_plugin_compact_to_esl_detailed(radicle_plugin* plugin,
                                                                  radicle_esl_compaction_status* out_status,
                                                                  size_t* out_remapped,
                                                                  uint32_t* out_next_form_id,
                                                                  char*** out_blockers,
                                                                  size_t* out_blocker_count);

RADICLE_API radicle_status radicle_plugin_set_record_flags(radicle_plugin* plugin,
                                                           radicle_form_key record,
                                                           uint32_t flags,
                                                           radicle_record_flag_status* out_status);

/* Constraint: bit is 0 to 31, else INVALID_ARGUMENT; out_editable is 0 for Deleted (5), the storage bits 14 and 18, a placed reference's Persistent bit (10) and a missing record, else 1. env is optional and, when it holds this plugin, picks a placed reference's flag table by its base signature. The plugin changes only on CHANGED; a bit the record's flag table does not name is NOT_A_NAMED_FLAG. */
RADICLE_API radicle_status radicle_plugin_set_record_flag_bit(radicle_plugin* plugin,
                                                              const radicle_env* env,
                                                              radicle_form_key record,
                                                              uint32_t bit,
                                                              int32_t value,
                                                              radicle_record_flag_bit_status* out_status,
                                                              int32_t* out_editable);

/* request_json is {"plugin": loaded plugin name, "form_keys": null or ["00XXXXXX:Plugin.esp"], "roots": [folder, high to low priority], "archives": [BA2 path]}. Lists the plugin's exterior references that lack Visible when distant although their base has a distant mesh; when target is not NULL it also sets that flag on them in target. out_json is UTF-8 JSON {"candidates","changed","formKeys" (first 200),"alreadyVisibleWhenDistant","baseHasNoDistantMesh","inInteriorCells","baseHasNoVisibleWhenDistantFlag","unresolved","unreadableArchives"}. Release with radicle_free_bytes. */
RADICLE_API radicle_status radicle_env_vwd_from_meshes(const radicle_env* env,
                                                       radicle_plugin* target,
                                                       const char* request_json,
                                                       uint8_t** out_json,
                                                       size_t* out_size);

/* request_json is {"form_keys": ["00XXXXXX:Plugin.esp"] or [] for every record with a model, "apply": bool, "roots": [folder, high to low priority], "archives": [BA2 path]}. Measures each record's model and reports the OBND differences; with apply true it also writes them into plugin. out_json is UTF-8 JSON {"plugin","applied","written" (when applied),"changedCount","unchanged","skippedCount","changed","skipped","truncated","skippedArchives"}. Release with radicle_free_bytes. */
RADICLE_API radicle_status radicle_plugin_recalculate_object_bounds(radicle_plugin* plugin,
                                                                    const char* request_json,
                                                                    uint8_t** out_json,
                                                                    size_t* out_size);

/* Constraint: order must hold every existing master exactly once (names compare case-insensitively) in the new order; masters keep their plugin kind and the plugin changes only on REORDERED. env is optional; when given, links to master records are typed from its winners, else only from the plugin's own records. */
RADICLE_API radicle_status radicle_plugin_reorder_masters(radicle_plugin* plugin,
                                                          const radicle_env* env,
                                                          const char* const* order,
                                                          size_t count,
                                                          radicle_master_reorder_status* out_status);

RADICLE_API radicle_status radicle_plugin_mark_override_deleted(radicle_plugin* plugin,
                                                                radicle_form_key record,
                                                                radicle_mark_deleted_status* out_status);

RADICLE_API radicle_status radicle_plugin_delete_local_record(radicle_plugin* plugin,
                                                              radicle_form_key record,
                                                              radicle_record_delete_status* out_status);

RADICLE_API radicle_status radicle_plugin_undelete_and_disable_reference(radicle_plugin* plugin,
                                                                         const radicle_env* env,
                                                                         radicle_form_key record,
                                                                         radicle_undelete_status* out_status);

RADICLE_API radicle_status radicle_plugin_add_master_detailed(radicle_plugin* plugin,
                                                     const char* filename,
                                                     radicle_plugin_kind kind,
                                                     radicle_master_add_status* out_status);

RADICLE_API radicle_status radicle_plugin_clean_unused_masters(radicle_plugin* plugin,
                                                               radicle_clean_masters_status* out_status,
                                                               char*** out_removed,
                                                               size_t* out_removed_count);

RADICLE_API radicle_status radicle_plugin_list_write(const char* path,
                                                     const char* const* names,
                                                     const int32_t* active,
                                                     size_t count);

/* Creates a plugin holding only what changed from older to newer: identical records are removed from a copy of newer
 * and older's own records that newer lacks become deleted stubs; missing master overrides are only counted as skipped.
 * Both must list the same masters. The caller frees out_patch with radicle_plugin_destroy. */
RADICLE_API radicle_status radicle_plugin_create_delta_patch(const radicle_plugin* older,
                                                             const radicle_plugin* newer,
                                                             radicle_plugin** out_patch,
                                                             size_t* out_removed_identical,
                                                             size_t* out_deleted_added,
                                                             size_t* out_skipped_nested_deleted);

/* Requires radicle_free_string_array; one tab-separated "entry" row (line, from, to, signature, old editor id, new editor id) per readable row and one "message" row per skipped line. */
RADICLE_API radicle_status radicle_parse_reference_remap_list(const char* text,
                                                              char*** out_rows,
                                                              size_t* out_count);

/* Requires radicle_plugin_destroy. */
RADICLE_API radicle_status radicle_plugin_make_empty(const char* filename,
                                                     radicle_plugin** out_plugin);

/* Requires radicle_free_string_array. */
RADICLE_API radicle_status radicle_plugin_collect_collision_layers(const radicle_plugin* plugin,
                                                                   char*** out_rows,
                                                                   size_t* out_count);

RADICLE_API radicle_status radicle_record_changed_subrecord_count(const radicle_plugin* previous_plugin,
                                                                  const radicle_plugin* current_plugin,
                                                                  radicle_form_key record,
                                                                  size_t* out_count);

/* Copies the sources, named plugins of env, into target. The JSON report (freed with radicle_free_bytes) carries the merge status, the FormID map text and any refusals; target changes only when apply is non-zero and the status is "merged". */
RADICLE_API radicle_status radicle_plugin_merge_plugins(radicle_plugin* target,
                                                        const radicle_env* env,
                                                        const char* const* sources,
                                                        size_t source_count,
                                                        int32_t apply,
                                                        uint8_t** out_text,
                                                        size_t* out_size);

/* Writes <parent_dir>/<plugin>.fo4txt and returns its path; free it with radicle_free_text. An existing export of the same plugin is replaced. */
RADICLE_API radicle_status radicle_plugin_export_text(const radicle_plugin* plugin,
                                                      const char* parent_dir,
                                                      int32_t schema_labels,
                                                      char** out_path);

/* radicle_plugin_export_text written as one YAML file per record into <parent_dir>/<plugin>.fo4yaml. */
RADICLE_API radicle_status radicle_plugin_export_yaml(const radicle_plugin* plugin,
                                                      const char* parent_dir,
                                                      int32_t schema_labels,
                                                      char** out_path);

/* Rebuilds a plugin from a .fo4txt or .fo4yaml directory; requires radicle_plugin_destroy. */
RADICLE_API radicle_status radicle_plugin_import_text(const char* text_dir, radicle_plugin** out_plugin);

/* Constraint: request_json is {"method","args"} in FO4IDE host argument order; the reply is {"result"} or {"error":{"code","message"}}, freed with radicle_free_bytes. base_env may be NULL; it supplies string table folders. */
RADICLE_API radicle_status radicle_env_typed_read_json(const radicle_env* env,
                                                       const radicle_env* base_env,
                                                       const char* request_json,
                                                       uint8_t** out_text,
                                                       size_t* out_size);

/* Constraint: the reply is {"result","changed"} or {"error"}; plugin changes only when changed is true. env is the load order that holds this plugin. */
RADICLE_API radicle_status radicle_plugin_typed_edit_json(radicle_plugin* plugin,
                                                          const radicle_env* env,
                                                          const char* request_json,
                                                          uint8_t** out_text,
                                                          size_t* out_size);

#ifdef __cplusplus
}
#endif
