#pragma once

#include "fo4/c_api_env.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct radicle_localization_tables radicle_localization_tables;

typedef enum radicle_plugin_localization_status {
  RADICLE_PLUGIN_LOCALIZATION_CONVERTED = 0,
  RADICLE_PLUGIN_LOCALIZATION_ALREADY_LOCALIZED = 1,
  RADICLE_PLUGIN_LOCALIZATION_NOT_LOCALIZED = 2,
  RADICLE_PLUGIN_LOCALIZATION_UNCONVERTIBLE_FIELD = 3,
  RADICLE_PLUGIN_LOCALIZATION_UNRESOLVED_STRING_ID = 4
} radicle_plugin_localization_status;

typedef struct radicle_plugin_localization_result {
  radicle_plugin_localization_status status;
  size_t converted;
  size_t empty_text;
} radicle_plugin_localization_result;

typedef enum radicle_localized_value_status {
  RADICLE_LOCALIZED_VALUE_UPDATED = 0,
  RADICLE_LOCALIZED_VALUE_UNCHANGED = 1,
  RADICLE_LOCALIZED_VALUE_RECORD_MISSING = 2,
  RADICLE_LOCALIZED_VALUE_SUBRECORD_MISSING = 3,
  RADICLE_LOCALIZED_VALUE_FIELD_NOT_LOCALIZED = 4,
  RADICLE_LOCALIZED_VALUE_PLUGIN_NOT_LOCALIZED = 5,
  RADICLE_LOCALIZED_VALUE_PAYLOAD_NOT_AN_ID = 6,
  RADICLE_LOCALIZED_VALUE_EMPTY_TEXT = 7,
  /* The string table that would hold the text is not the kind this field reads. */
  RADICLE_LOCALIZED_VALUE_TABLE_KIND_MISMATCH = 8
} radicle_localized_value_status;

RADICLE_API radicle_status radicle_localization_tables_create(radicle_localization_tables** out_tables);
RADICLE_API radicle_status radicle_localization_tables_load(const char* data_dir,
                                                            const char* plugin_file_name,
                                                            const char* language,
                                                            radicle_localization_tables** out_tables);
RADICLE_API radicle_status radicle_localization_tables_write(const radicle_localization_tables* tables,
                                                             const char* data_dir,
                                                             const char* plugin_file_name,
                                                             const char* language);
RADICLE_API void radicle_localization_tables_destroy(radicle_localization_tables* tables);

RADICLE_API radicle_status radicle_plugin_localize(radicle_plugin* plugin,
                                                   radicle_localization_tables* tables,
                                                   radicle_plugin_localization_result* out_result);
RADICLE_API radicle_status radicle_plugin_delocalize(radicle_plugin* plugin,
                                                     radicle_localization_tables* tables,
                                                     radicle_plugin_localization_result* out_result);

RADICLE_API radicle_status radicle_plugin_set_localized_string(radicle_plugin* plugin,
                                                               radicle_form_key record,
                                                               const char* subrecord_signature,
                                                               size_t index,
                                                               const char* text,
                                                               radicle_localization_tables* tables,
                                                               radicle_localized_value_status* out_status);

/* The string ID held by one occurrence of a subrecord and the table it reads. *out_found is 0 when the record or occurrence is absent or does not hold 4 bytes. */
RADICLE_API radicle_status radicle_plugin_localized_string_id(const radicle_plugin* plugin,
                                                              radicle_form_key record,
                                                              const char* subrecord_signature,
                                                              size_t index,
                                                              int32_t* out_found,
                                                              uint32_t* out_id,
                                                              radicle_string_source* out_source);

/* IDs of one table file's bytes. size / 8 entries always suffice; a smaller capacity is INVALID_ARGUMENT with *out_count set. */
RADICLE_API radicle_status radicle_string_table_bytes_ids(const uint8_t* bytes,
                                                          size_t size,
                                                          radicle_string_source source,
                                                          uint32_t* out_ids,
                                                          size_t capacity,
                                                          size_t* out_count);

typedef enum radicle_string_copy_status {
  RADICLE_STRING_COPY_UNCHANGED = 0,
  RADICLE_STRING_COPY_CHANGED = 1,
  RADICLE_STRING_COPY_UNRELATED_TEXT = 2,
  RADICLE_STRING_COPY_DIFFERENT_TEXT = 3
} radicle_string_copy_status;

/* Copies the text at each old_ids[i] to new_ids[i] in one table file's bytes. out_bytes is set only when CHANGED and is freed with radicle_free_bytes; the two conflict statuses name the ID in *out_conflict_id. */
RADICLE_API radicle_status radicle_string_table_bytes_copy_ids(const uint8_t* bytes,
                                                               size_t size,
                                                               radicle_string_source source,
                                                               const uint32_t* old_ids,
                                                               const uint32_t* new_ids,
                                                               size_t count,
                                                               radicle_string_copy_status* out_status,
                                                               uint32_t* out_conflict_id,
                                                               uint8_t** out_bytes,
                                                               size_t* out_size);

/* Crash-safe save of a plugin and its string tables for one language through the shared journal; NULL assets reads loose tables only, NULL journal_root uses the shared default. */
typedef struct radicle_localized_save radicle_localized_save;

RADICLE_API radicle_status radicle_localized_save_open(const radicle_plugin* plugin,
                                                       const char* plugin_path,
                                                       const char* language,
                                                       const radicle_assets* assets,
                                                       const char* journal_root,
                                                       radicle_localized_save** out_save);
RADICLE_API radicle_status radicle_localized_save_set_text(radicle_localized_save* save,
                                                           radicle_plugin* plugin,
                                                           radicle_form_key record,
                                                           const char* subrecord_signature,
                                                           size_t index,
                                                           const char* utf8_text,
                                                           radicle_localized_value_status* out_status,
                                                           uint32_t* out_string_id);
RADICLE_API radicle_status radicle_localized_save_publish(radicle_localized_save* save,
                                                          const radicle_plugin* plugin);
RADICLE_API void radicle_localized_save_destroy(radicle_localized_save* save);
RADICLE_API radicle_status radicle_localized_saves_recover(const char* journal_root,
                                                           const char* const* plugin_paths,
                                                           size_t plugin_count,
                                                           int32_t* out_recovered);

/* Reads a loose .STRINGS/.DLSTRINGS/.ILSTRINGS table and returns UTF-8 JSON:
 * {kind, total, offset, returned, entries: [{id, text}]}; free out_json with radicle_free_text.
 * filter may be NULL or empty (case-insensitive substring match); limit == 0 requests all matching
 * entries from offset (subject to the scan caps below).
 * BOTH filtered and unfiltered enumeration enforce scan caps of 250000 entries and 64 MiB of record
 * text; when either cap ends enumeration early, the JSON payload includes "truncated": true. */
RADICLE_API radicle_status radicle_string_table_entries_json(const char* path,
                                                             radicle_string_source source,
                                                             const char* filter,
                                                             size_t offset,
                                                             size_t limit,
                                                             char** out_json);

/* Same as radicle_string_table_entries_json, reading raw table bytes in memory. limit == 0
 * requests all matching entries from offset (subject to the scan caps). BOTH filtered and
 * unfiltered enumeration enforce scan caps of 250000 entries and 64 MiB of record text; when
 * either cap ends enumeration early, the JSON payload includes "truncated": true. */
RADICLE_API radicle_status radicle_string_table_bytes_entries_json(const uint8_t* bytes,
                                                                   size_t size,
                                                                   radicle_string_source source,
                                                                   const char* filter,
                                                                   size_t offset,
                                                                   size_t limit,
                                                                   char** out_json);

/* Constraint: a localized plugin needs its string tables loaded on source (and on target, the same plugin in the other language, or NULL); state is all, translated or untranslated, format is empty, csv or json; out_json is freed with radicle_free_text. */
RADICLE_API radicle_status radicle_plugin_translation_page(const radicle_plugin* source,
                                                           const radicle_plugin* target,
                                                           const char* source_language,
                                                           const char* target_language,
                                                           const char* filter,
                                                           const char* state,
                                                           size_t offset,
                                                           size_t limit,
                                                           const char* format,
                                                           char** out_json);

/* By-ID edits on loaded tables; language sets the text encoding and utf8_text is UTF-8. set and remove return RADICLE_STATUS_NOT_FOUND for an unlisted id. */
RADICLE_API radicle_status radicle_localization_tables_set_string(radicle_localization_tables* tables,
                                                                  radicle_string_source source,
                                                                  uint32_t id,
                                                                  const char* language,
                                                                  const char* utf8_text);
/* out_id is one above every ID in tables, in others and in the localized fields of plugins; empty text is refused. */
RADICLE_API radicle_status radicle_localization_tables_add_string(radicle_localization_tables* tables,
                                                                  radicle_string_source source,
                                                                  const char* language,
                                                                  const char* utf8_text,
                                                                  const radicle_plugin* const* plugins,
                                                                  size_t plugin_count,
                                                                  const radicle_localization_tables* const* others,
                                                                  size_t other_count,
                                                                  uint32_t* out_id);
/* Later radicle_plugin_set_localized_string calls on tables take IDs above every ID in others. */
RADICLE_API radicle_status radicle_localization_tables_reserve_ids(radicle_localization_tables* tables,
                                                                   const radicle_localization_tables* const* others,
                                                                   size_t other_count);
/* Invariant: an ID a record of plugins still uses is never removed, and an undecodable record refuses the removal. */
RADICLE_API radicle_status radicle_localization_tables_remove_string(radicle_localization_tables* tables,
                                                                     radicle_string_source source,
                                                                     uint32_t id,
                                                                     const radicle_plugin* const* plugins,
                                                                     size_t plugin_count);
/* json is {rows: [{id, text}]} or the entries export; replace != 0 also removes unlisted IDs under the removal rule. All or nothing. */
RADICLE_API radicle_status radicle_localization_tables_import(radicle_localization_tables* tables,
                                                              radicle_string_source source,
                                                              const char* language,
                                                              const char* json,
                                                              int32_t replace,
                                                              const radicle_plugin* const* plugins,
                                                              size_t plugin_count,
                                                              size_t* out_rows);

/* rows is a JSON or CSV translation document. A localized plugin needs source_tables and target_tables and writes into target_tables; any other plugin is edited in place. dry_run != 0 changes nothing. out_json is {mode, applied, filled, counts, tables, results}, freed with radicle_free_text. */
RADICLE_API radicle_status radicle_plugin_translation_apply(radicle_plugin* plugin,
                                                            const char* rows,
                                                            const radicle_localization_tables* source_tables,
                                                            radicle_localization_tables* target_tables,
                                                            const char* target_language,
                                                            int32_t fill_untranslated,
                                                            int32_t dry_run,
                                                            char** out_json);

typedef struct radicle_translation_dictionary radicle_translation_dictionary;

RADICLE_API radicle_status radicle_translation_dictionary_create(radicle_translation_dictionary** out_dictionary);
RADICLE_API void radicle_translation_dictionary_destroy(radicle_translation_dictionary* dictionary);
/* Replaces the pairs this source and target file name contributed; localized plugins need their string tables loaded. out_json is {pairsAdded, total, offset, limit, rows}. */
RADICLE_API radicle_status radicle_translation_dictionary_add(radicle_translation_dictionary* dictionary,
                                                              const radicle_plugin* source,
                                                              const radicle_plugin* target,
                                                              size_t offset,
                                                              size_t limit,
                                                              char** out_json);

/* radicle_plugin_translation_page that also gives untranslated rows the dictionary's suggestion; dictionary may be NULL. */
RADICLE_API radicle_status radicle_plugin_translation_page_suggested(const radicle_plugin* source,
                                                                     const radicle_plugin* target,
                                                                     const char* source_language,
                                                                     const char* target_language,
                                                                     const char* filter,
                                                                     const char* state,
                                                                     size_t offset,
                                                                     size_t limit,
                                                                     const char* format,
                                                                     const radicle_translation_dictionary* dictionary,
                                                                     char** out_json);

#ifdef __cplusplus
}
#endif
