#pragma once

#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum radicle_conflict_category_bit {
  RADICLE_CONFLICT_BIT_UNKNOWN = 1,
  RADICLE_CONFLICT_BIT_ONLY_ONE = 2,
  RADICLE_CONFLICT_BIT_NO_CONFLICT = 4,
  RADICLE_CONFLICT_BIT_BENIGN = 8,
  RADICLE_CONFLICT_BIT_OVERRIDE = 16,
  RADICLE_CONFLICT_BIT_CONFLICT = 32,
  RADICLE_CONFLICT_BIT_CRITICAL = 64
} radicle_conflict_category_bit;

typedef struct radicle_record_search {
  const char* text;
  const char* form_id;
  const char* const* signatures;
  size_t signature_count;
  const char* editor_id;
  const char* editor_id_pattern;
  const char* display_name;
  const char* field_value;
  uint32_t conflict_category_mask;
  size_t limit;
} radicle_record_search;

RADICLE_API radicle_status radicle_env_search_records(const radicle_env* env,
                                                      const radicle_record_search* query,
                                                      char*** out_strings,
                                                      size_t* out_count,
                                                      int32_t* out_truncated);
RADICLE_API radicle_status radicle_env_search_records_with_strings(const radicle_env* env,
                                                                   const radicle_record_search* query,
                                                                   const radicle_strings* strings,
                                                                   char*** out_strings,
                                                                   size_t* out_count,
                                                                   int32_t* out_truncated);

/* Constraint: a zeroed field filters nothing; roles are unknown, ignored, identical_to_master, only_one, hidden_by_modgroup, master, benign, override, identical_to_master_wins, wins or loses (else INVALID_ARGUMENT), and deleted with itm keeps records matching either. */
typedef struct radicle_record_filter {
  radicle_record_search search;
  const char* const* conflict_roles;
  size_t conflict_role_count;
  const char* const* plugins;
  size_t plugin_count;
  const char* const* base_signatures;
  size_t base_signature_count;
  size_t offset;
  int32_t text_is_regex;
  int32_t deleted;
  int32_t itm;
  int32_t persistent;
  int32_t initially_disabled;
  int32_t visible_when_distant;
  int32_t injected;
} radicle_record_filter;

/* Requires radicle_free_string_array; rows as radicle_env_search_records, skipping the first offset matches; strings may be NULL. A bad pattern is INVALID_ARGUMENT. */
RADICLE_API radicle_status radicle_env_filter_records(const radicle_env* env,
                                                      const radicle_record_filter* filter,
                                                      const radicle_strings* strings,
                                                      char*** out_strings,
                                                      size_t* out_count,
                                                      int32_t* out_truncated);

RADICLE_API radicle_status radicle_env_diff_plugins(const radicle_env* env,
                                                    const char* before_plugin,
                                                    const char* after_plugin,
                                                    char*** out_strings,
                                                    size_t* out_count);

/* Requires both plugins loaded (else NOT_FOUND) and a "00XXXXXX:Plugin.esp" form_key (else INVALID_ARGUMENT). out_json is UTF-8 JSON {"FormKey","Before","After","Differs"}: each side is null when that plugin has no such record, else its subrecords as {"Signature","Size","Hex","Text"}. Release with radicle_free_bytes. */
RADICLE_API radicle_status radicle_env_compare_record(const radicle_env* env,
                                                      const char* before_plugin,
                                                      const char* after_plugin,
                                                      const char* form_key,
                                                      uint8_t** out_json,
                                                      size_t* out_size);

/* Constraint: path must end in .esp, .esm or .esl (else INVALID_ARGUMENT); the file is read from disk and compared as the before side against the loaded plugin, rows are the same as radicle_env_diff_plugins and out_strings is released with radicle_free_string_array. NOT_FOUND when the plugin is not loaded. */
RADICLE_API radicle_status radicle_env_diff_plugin_file(const radicle_env* env,
                                                        const char* loaded_plugin,
                                                        const char* path,
                                                        char*** out_strings,
                                                        size_t* out_count);

#ifdef __cplusplus
}
#endif
