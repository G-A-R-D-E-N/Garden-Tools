#pragma once

#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct radicle_validate_options {
  const char* contract_json;
  const char* minimum_severity;
  const char* const* script_dirs;
  size_t script_dir_count;
} radicle_validate_options;

/* Rows must be freed with radicle_free_string_array. */
RADICLE_API radicle_status radicle_env_identical_to_master(const radicle_env* env,
                                                           const char* plugin,
                                                           size_t limit,
                                                           char*** out_strings,
                                                           size_t* out_count);
RADICLE_API radicle_status radicle_env_deleted_counts(const radicle_env* env,
                                                      const char* plugin,
                                                      size_t* out_records,
                                                      size_t* out_references,
                                                      size_t* out_navmeshes);
/* Names must be freed with radicle_free_string_array. */
RADICLE_API radicle_status radicle_env_unused_masters(const radicle_env* env,
                                                      const char* plugin,
                                                      char*** out_strings,
                                                      size_t* out_count,
                                                      int32_t* out_complete);
RADICLE_API radicle_status radicle_env_esl_eligibility(const radicle_env* env,
                                                       const char* plugin,
                                                       size_t* out_native_records,
                                                       size_t* out_out_of_range,
                                                       size_t* out_capacity);

/* Validates one loaded plugin. options and each of its members may be NULL: contract_json (camelCase records, globals, vmad, requiredFields arrays), minimum_severity (info, warning, error) and script_dirs. The JSON report (errors, warnings, infos, clean, findings) is freed with radicle_free_bytes. */
RADICLE_API radicle_status radicle_env_validate_plugin(const radicle_env* env,
                                                       const char* plugin,
                                                       const radicle_validate_options* options,
                                                       uint8_t** out_text,
                                                       size_t* out_size);

/* Checks the FormIDs and links of a .fo4txt or .fo4yaml source folder, reading its masters from master_dirs in order. JSON (freed with radicle_free_bytes): {plugin, records, missingMasters[], findings[{code, severity, record, subrecord, offset, target, message}]}. limit 0 is unlimited. */
RADICLE_API radicle_status radicle_validate_plugin_source(const char* source_dir,
                                                          const char* const* master_dirs,
                                                          size_t master_dir_count,
                                                          size_t limit,
                                                          uint8_t** out_text,
                                                          size_t* out_size);

/* RADICLE_STATUS_NOT_FOUND when the plugin has no QUST record with that key. JSON (freed with radicle_free_bytes): {quest, truncated, findings[{code, severity, plugin, record, subrecord, offset, target, message, detail}]}. limit 0 is unlimited. */
RADICLE_API radicle_status radicle_env_check_quest(const radicle_env* env,
                                                   const char* plugin,
                                                   radicle_form_key quest,
                                                   size_t limit,
                                                   uint8_t** out_text,
                                                   size_t* out_size);
/* JSON: {plugin, records[{form_key, signature}]} for records of the plugin no other record reaches. */
RADICLE_API radicle_status radicle_env_find_unreachable(const radicle_env* env,
                                                        const char* plugin,
                                                        uint8_t** out_text,
                                                        size_t* out_size);
/* JSON: {cycles[[form_key...]]} over every loaded leveled list. */
RADICLE_API radicle_status radicle_env_leveled_list_cycles(const radicle_env* env,
                                                           uint8_t** out_text,
                                                           size_t* out_size);

/* Editor reports, named by the host method. `env` and `patch` may be null; `data_dir` may be null or empty.
   Reply is {"result":...} or {"error":{"code":...,"message":...}}; free it with radicle_free_bytes. */
RADICLE_API radicle_status radicle_editor_report(const radicle_env* env,
                                                 radicle_plugin* patch,
                                                 const char* data_dir,
                                                 const char* method,
                                                 const char* args_json,
                                                 uint8_t** out_bytes,
                                                 size_t* out_size);

#ifdef __cplusplus
}
#endif
