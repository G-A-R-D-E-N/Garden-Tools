#pragma once

#include "fo4/c_api.h"
#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Constraint: every call here returns JSON, either {"refused":{"code","message"}} or {"reply":...,"changed":bool}; free with radicle_free_bytes. A plugin is mutated only when changed is true. */

/* Appends masters_csv in load order and remaps; env supplies master kinds and load positions. */
RADICLE_API radicle_status radicle_plugin_add_masters_in_load_order(radicle_plugin* plugin,
                                                                   const radicle_env* env,
                                                                   const char* masters_csv,
                                                                   uint8_t** out_bytes,
                                                                   size_t* out_size);

/* Rebuilds TES4 ONAM of a master-flagged plugin. */
RADICLE_API radicle_status radicle_plugin_refresh_onam(radicle_plugin* plugin,
                                                      uint8_t** out_bytes,
                                                      size_t* out_size);

/* apply 0 is a dry run. */
RADICLE_API radicle_status radicle_plugin_renumber_native(radicle_plugin* plugin,
                                                         const char* start_hex,
                                                         int32_t apply,
                                                         uint8_t** out_bytes,
                                                         size_t* out_size);

/* Injects every record the plugin owns into a declared, loaded master; apply 0 is a dry run. */
RADICLE_API radicle_status radicle_plugin_inject_native(radicle_plugin* plugin,
                                                       const radicle_env* env,
                                                       const char* master,
                                                       const char* start_hex,
                                                       int32_t apply,
                                                       uint8_t** out_bytes,
                                                       size_t* out_size);

/* Rebuilds LCTN reference data; every declared master must be loaded in env. reply is an object. */
RADICLE_API radicle_status radicle_plugin_rebuild_location_refs(radicle_plugin* plugin,
                                                               const radicle_env* env,
                                                               uint8_t** out_bytes,
                                                               size_t* out_size);

/* Writes <output_dir>/<plugin stem>.seq for newly start-game-enabled quests; nothing is written when there are none. */
RADICLE_API radicle_status radicle_plugin_write_seq(const radicle_plugin* plugin,
                                                   const radicle_env* env,
                                                   const char* output_dir,
                                                   uint8_t** out_bytes,
                                                   size_t* out_size);

/* reply is {records, skipped, json}; plugins_csv names plugins loaded in env. */
RADICLE_API radicle_status radicle_env_export_innr(const radicle_env* env,
                                                  const char* plugins_csv,
                                                  uint8_t** out_bytes,
                                                  size_t* out_size);

/* patch NULL previews on a copy of the loaded patch; env is the load order, patch_name its patch; max_records 0 is the default 300, at most 2000. */
RADICLE_API radicle_status radicle_plugin_repoint_referencing_records(radicle_plugin* patch,
                                                                     const radicle_env* env,
                                                                     const char* patch_name,
                                                                     const char* from,
                                                                     const char* to,
                                                                     size_t max_records,
                                                                     uint8_t** out_bytes,
                                                                     size_t* out_size);

/* Each line of a remap list; NULL previews on a copy of the loaded patch. reply {entries, messages, failed, skipped, dryRun}. */
RADICLE_API radicle_status radicle_plugin_repoint_referencing_list(radicle_plugin* patch,
                                                                  const radicle_env* env,
                                                                  const char* patch_name,
                                                                  const char* list_text,
                                                                  size_t max_records,
                                                                  uint8_t** out_bytes,
                                                                  size_t* out_size);

/* Copies a leveled list as a new record and overrides the original with that one entry; editor_id NULL or empty gives the copy none. */
RADICLE_API radicle_status radicle_plugin_copy_record_as_wrapper(radicle_plugin* destination,
                                                                const radicle_plugin* source,
                                                                const char* form_key,
                                                                const char* editor_id,
                                                                uint8_t** out_bytes,
                                                                size_t* out_size);

typedef struct radicle_sorter_request {
  const char* patch_name;
  const char* style;
  const char* plugins_csv;
  const char* excluded_csv;
  const char* rules_path;
  const char* language;
  const char* data_dir;
} radicle_sorter_request;

/* patch NULL is a dry run whose reply is the preview JSON text; "planned" counts the rows an apply would tag. */
RADICLE_API radicle_status radicle_env_item_sorter(const radicle_env* env,
                                                  const radicle_sorter_request* request,
                                                  radicle_plugin* patch,
                                                  uint8_t** out_bytes,
                                                  size_t* out_size);

typedef struct radicle_facegen_request {
  const char* plugin_name;
  const char* form_keys_json;
  const char* data_dir;
  const char* output_dir;
} radicle_facegen_request;

/* Constraint: the caller has already confined output_dir to data_dir; write 0 only reports state. */
RADICLE_API radicle_status radicle_env_facegen_run(const radicle_env* env,
                                                  const radicle_facegen_request* request,
                                                  int32_t write,
                                                  uint8_t** out_bytes,
                                                  size_t* out_size);

#ifdef __cplusplus
}
#endif
