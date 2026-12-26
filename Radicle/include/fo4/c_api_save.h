#pragma once

#include "fo4/c_api.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Owns a parsed save header and a copy of its screenshot; released with radicle_save_header_free. */
typedef struct radicle_save_header radicle_save_header;

/* Invariant: every pointer is borrowed and valid until radicle_save_header_free; text is UTF-8 and ends at its first NUL. */
typedef struct radicle_save_header_info {
  uint32_t version;
  uint32_t save_number;
  const char* player_name;
  uint32_t level;
  const char* location;
  const char* playtime;
  const char* race;
  uint16_t sex;
  float current_xp;
  float required_xp;
  uint64_t filetime; /* raw 100 ns ticks since 1601-01-01 */
  uint32_t screenshot_width;
  uint32_t screenshot_height;
  const uint8_t* screenshot; /* 4 bytes per pixel as stored; NULL when screenshot_size is 0 */
  size_t screenshot_size;
  uint8_t form_version;
  const char* game_version;
  size_t plugin_count;
  size_t light_plugin_count;
} radicle_save_header_info;

/* Reads only the header; `bytes` may be NULL only when size is 0 and may be freed on return. Any failure leaves *out NULL, with PARSE_ERROR for bytes that are not a supported save and the reason in radicle_last_error. */
RADICLE_API radicle_status radicle_save_header_parse(const uint8_t* bytes,
                                                     size_t size,
                                                     radicle_save_header** out);

RADICLE_API radicle_status radicle_save_header_get_info(const radicle_save_header* header,
                                                        radicle_save_header_info* out_info);

/* `kind` selects the full or the light list; an index past its count is INVALID_ARGUMENT. */
RADICLE_API radicle_status radicle_save_header_plugin(const radicle_save_header* header,
                                                      radicle_plugin_kind kind,
                                                      size_t index,
                                                      const char** out_name);

/* Accepts NULL. */
RADICLE_API void radicle_save_header_free(radicle_save_header* header);

typedef enum radicle_f4se_cosave_status {
  RADICLE_F4SE_COSAVE_MISSING = 0,
  RADICLE_F4SE_COSAVE_VALID = 1,
  RADICLE_F4SE_COSAVE_CORRUPT = 2
} radicle_f4se_cosave_status;

typedef struct radicle_save_health {
  uint32_t save_version;
  uint32_t save_number;
  uint32_t player_level;
  uint32_t string_table_count;
  uint32_t string_table_cap;
  double string_table_usage_ratio;
  int32_t string_table_bloated;
  uint32_t plugin_count;
  uint32_t light_plugin_count;
  uint32_t missing_plugin_count;
  uint32_t missing_light_plugin_count;
  uint32_t script_def_count;
  uint32_t script_instance_count;
  uint32_t unattached_instance_count;
  uint32_t undefined_element_count;
  uint32_t active_thread_count;
  uint32_t change_form_count;
  uint32_t orphan_change_form_count;
  uint32_t global_variable_count;
  radicle_f4se_cosave_status f4se_status;
  uint32_t f4se_version;
  uint32_t f4se_runtime_version;
  uint32_t f4se_plugin_count;
  uint32_t f4se_chunk_count;
} radicle_save_health;

typedef struct radicle_save_global_edit {
  uint32_t form_id;
  float value;
} radicle_save_global_edit;

typedef struct radicle_save_clean_options {
  int32_t purge_unattached_instances;
  int32_t purge_undefined_elements;
  int32_t purge_orphan_change_forms;
  const uint32_t* terminate_thread_ids;
  size_t terminate_thread_count;
  const char* const* active_plugins;
  size_t active_plugin_count;
  const radicle_save_global_edit* global_edits;
  size_t global_edit_count;
  int32_t create_backup;
} radicle_save_clean_options;

typedef struct radicle_save_clean_report {
  int32_t dry_run;
  uint32_t removed_unattached_instances;
  uint32_t removed_undefined_elements;
  uint32_t terminated_threads;
  uint32_t removed_orphan_change_forms;
  uint32_t edited_globals;
  size_t original_size;
  size_t cleaned_size;
} radicle_save_clean_report;

/* Invariant: active_plugins and f4se_bytes may be NULL when their counts are 0. */
RADICLE_API radicle_status radicle_save_analyze(const uint8_t* fos_bytes,
                                                size_t fos_size,
                                                const char* const* active_plugins,
                                                size_t active_plugin_count,
                                                const uint8_t* f4se_bytes,
                                                size_t f4se_size,
                                                radicle_save_health* out_health);

RADICLE_API radicle_status radicle_save_analyze_file(const char* fos_path,
                                                     const char* const* active_plugins,
                                                     size_t active_plugin_count,
                                                     radicle_save_health* out_health);

/* Invariant: *out_comparable is 0 and both arrays are empty when active_plugins is empty or does not hold the save's
   first plugin. Each array requires radicle_free_string_array. */
RADICLE_API radicle_status radicle_save_missing_plugins(const uint8_t* fos_bytes, size_t fos_size,
                                                        const char* const* active_plugins, size_t active_plugin_count,
                                                        int32_t* out_comparable, char*** out_full_names,
                                                        size_t* out_full_count, char*** out_light_names,
                                                        size_t* out_light_count);

RADICLE_API radicle_status radicle_save_preview_clean(const uint8_t* fos_bytes,
                                                      size_t fos_size,
                                                      const radicle_save_clean_options* options,
                                                      radicle_save_clean_report* out_report);

/* Invariant: caller owns *out_bytes and must release with radicle_free_bytes. */
RADICLE_API radicle_status radicle_save_apply_clean(const uint8_t* fos_bytes,
                                                    size_t fos_size,
                                                    const radicle_save_clean_options* options,
                                                    radicle_save_clean_report* out_report,
                                                    uint8_t** out_bytes,
                                                    size_t* out_size);

RADICLE_API radicle_status radicle_save_apply_clean_file(const char* fos_path,
                                                         const char* output_path,
                                                         const radicle_save_clean_options* options,
                                                         radicle_save_clean_report* out_report);

/* Invariant: nothing is written unless the file at fos_path holds exactly checked_bytes. */
RADICLE_API radicle_status radicle_save_apply_checked_clean_file(const char* fos_path,
                                                                 const uint8_t* checked_bytes,
                                                                 size_t checked_size,
                                                                 const char* output_path,
                                                                 const radicle_save_clean_options* options,
                                                                 radicle_save_clean_report* out_report);

/* Owns the map marker flags read from one save; released with radicle_save_markers_free. */
typedef struct radicle_save_markers radicle_save_markers;

/* Invariant: flags is the runtime XMRK byte the save stored and the three fields are that byte decoded. */
typedef struct radicle_save_map_marker {
  uint32_t form_id;
  uint8_t flags;
  int32_t visible;       /* 0x01: the marker is on the map */
  int32_t can_travel_to; /* 0x02 */
  int32_t discovered;    /* visible and can_travel_to */
} radicle_save_map_marker;

/* Reads every changed reference that carries map marker extra data; `fos_bytes` may be freed on return. */
RADICLE_API radicle_status radicle_save_markers_open(const uint8_t* fos_bytes,
                                                     size_t fos_size,
                                                     radicle_save_markers** out);

RADICLE_API radicle_status radicle_save_markers_count(const radicle_save_markers* markers,
                                                      size_t* out_count);

/* An index past the count is INVALID_ARGUMENT. */
RADICLE_API radicle_status radicle_save_markers_at(const radicle_save_markers* markers,
                                                   size_t index,
                                                   radicle_save_map_marker* out_marker);

/* A form id the save did not record returns OK with *out_found 0 and a zeroed *out_marker. */
RADICLE_API radicle_status radicle_save_markers_lookup(const radicle_save_markers* markers,
                                                       uint32_t form_id,
                                                       radicle_save_map_marker* out_marker,
                                                       int32_t* out_found);

/* Accepts NULL. */
RADICLE_API void radicle_save_markers_free(radicle_save_markers* markers);

#ifdef __cplusplus
}
#endif
