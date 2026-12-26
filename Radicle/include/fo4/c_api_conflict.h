#pragma once

#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Requires radicle_free_string_array; one tab-separated row per element: record, level, path, category, roles. Level is record, subrecord or field; roles are comma-separated, one per plugin in load order. */
RADICLE_API radicle_status radicle_env_classify_conflicts(const radicle_env* env,
                                                          char*** out_strings,
                                                          size_t* out_count);

/* Requires radicle_free_string_array; same rows as radicle_env_classify_conflicts, with versions hidden by the enabled, valid ModGroups in mod_groups (xEdit .modgroups text) marked hidden_by_modgroup. File CRC-32 values come from the loaded plugin paths. */
RADICLE_API radicle_status radicle_env_classify_conflicts_with_mod_groups(const radicle_env* env,
                                                                         const char* mod_groups,
                                                                         char*** out_strings,
                                                                         size_t* out_count);

/* Requires radicle_free_string_array; same rows as radicle_env_classify_conflicts_with_mod_groups (NULL mod_groups hides nothing) with the owner plugin filename of the record appended as a sixth tab-separated column, so a caller never splits the record key. */
RADICLE_API radicle_status radicle_env_classify_conflicts_with_owner(const radicle_env* env,
                                                                    const char* mod_groups,
                                                                    char*** out_strings,
                                                                    size_t* out_count);

/* Requires radicle_free_string_array; filenames of the plugins that load after target_plugin and also hold the record, in load order. *out_loses is 1 when there are any (a copied override in the target would not win). A target that is not loaded gives 0 with no rows. */
RADICLE_API radicle_status radicle_env_override_check(const radicle_env* env,
                                                      const char* target_plugin,
                                                      radicle_form_key key,
                                                      int32_t* out_loses,
                                                      char*** out_strings,
                                                      size_t* out_count);

/* Requires radicle_free_string_array; one tab-separated row per plugin holding the record, lowest priority first: filename, plugin index, role (master, override or winner; a lone version is the master). An unknown record is OK with NULL/0. */
RADICLE_API radicle_status radicle_env_version_stack(const radicle_env* env,
                                                     radicle_form_key key,
                                                     char*** out_strings,
                                                     size_t* out_count);

/* Requires radicle_free_string_array; one string holding JSON {formKey, versions[{plugin, pluginIndex, role}], sections[{id, title, rows[{path, values, differs}]}]}: the record's decoded fields compared across every version, values null where a plugin lacks the field. NOT_FOUND when no plugin holds the record. */
RADICLE_API radicle_status radicle_env_record_diff(const radicle_env* env,
                                                   radicle_form_key key,
                                                   int32_t include_raw,
                                                   char*** out_strings,
                                                   size_t* out_count);

/* Requires radicle_free_string_array; one string holding a JSON array of {Kind, Plugin, FormKey, EditorID, Type, Via[], Refs?}: one row per record that links to the key, placed references rolled up to their cell with a Refs count, Kind Cell, Quest, LeveledList, Script (a VMAD link) or Other. A key nothing links to gives "[]". */
RADICLE_API radicle_status radicle_env_record_use_info(const radicle_env* env,
                                                       radicle_form_key key,
                                                       char*** out_strings,
                                                       size_t* out_count);

/* Requires radicle_free_string_array; one string holding a JSON array of {Kind (link or missing), FormKey, EditorId, Type, Plugin}: the distinct targets the record's winning plugin links to. NOT_FOUND when no plugin holds the record. */
RADICLE_API radicle_status radicle_env_record_dependencies(const radicle_env* env,
                                                           radicle_form_key key,
                                                           char*** out_strings,
                                                           size_t* out_count);

/* Requires radicle_free_string_array; one string holding a JSON array of {Plugin, LoadOrder, Action (Origin, Override or Winning override), ChangedFields (subrecords that differ from the previous version, 0 for the first), LastModified (UTC ISO-8601 of the plugin file, empty without one)}, lowest priority first. NOT_FOUND when no plugin holds the record. */
RADICLE_API radicle_status radicle_env_record_history(const radicle_env* env,
                                                      radicle_form_key key,
                                                      char*** out_strings,
                                                      size_t* out_count);

/* Requires radicle_free_string_array; one "group" row (name, valid 0/1, present count) per ModGroup followed by its "message" rows (name, level, text). */
RADICLE_API radicle_status radicle_env_check_mod_groups(const radicle_env* env,
                                                        const char* mod_groups,
                                                        char*** out_strings,
                                                        size_t* out_count);

/* Constraint: stored_json is the host's per-profile ModGroups array (NULL or empty means none); the result is the JSON freed with radicle_free_bytes. Groups from .modgroups files beside the loaded plugins are merged in and marked source "file", the others "profile". */
RADICLE_API radicle_status radicle_env_describe_mod_groups(const radicle_env* env,
                                                          const char* stored_json,
                                                          uint8_t** out_bytes,
                                                          size_t* out_size);

/* Constraint: rows_json is the "groups" array radicle_env_describe_mod_groups returned, edited by the host; the result is the stored array to keep, with file groups reduced to disabled markers. Returns INVALID_ARGUMENT for a bad name, a duplicate name, a plugin name with a path character or a CRC that is not 32-bit hex. Free with radicle_free_bytes. */
RADICLE_API radicle_status radicle_mod_groups_stored_from_rows(const char* rows_json,
                                                              uint8_t** out_bytes,
                                                              size_t* out_size);

/* Constraint: text is xEdit .modgroups text; replace drops every stored group first. *out_imported counts the groups parsed. Returns INVALID_ARGUMENT when no [Name] section is found or stored_json is unreadable. Free *out_bytes with radicle_free_bytes. */
RADICLE_API radicle_status radicle_mod_groups_import(const char* text,
                                                    int32_t replace,
                                                    const char* stored_json,
                                                    uint8_t** out_bytes,
                                                    size_t* out_size,
                                                    size_t* out_imported);

typedef enum radicle_mod_group_crc_mode {
  RADICLE_MOD_GROUP_CRC_ADD = 1,
  RADICLE_MOD_GROUP_CRC_UPDATE = 2
} radicle_mod_group_crc_mode;

/* Constraint: name NULL or empty updates every stored group, groups from .modgroups files are skipped, an unknown name returns INVALID_ARGUMENT. mode combines radicle_mod_group_crc_mode bits (any other bit is INVALID_ARGUMENT): ADD pins the current CRC-32 on present items that list none, UPDATE appends it to items whose list lacks it. *out_changed counts changed groups; the stored array comes back unchanged when it is 0. Free *out_bytes with radicle_free_bytes. */
RADICLE_API radicle_status radicle_env_update_mod_group_crcs(const radicle_env* env,
                                                            const char* stored_json,
                                                            const char* name,
                                                            uint32_t mode,
                                                            uint8_t** out_bytes,
                                                            size_t* out_size,
                                                            size_t* out_changed);

/* Constraint: writable is NULL (every plugin writable) or one int32 per loaded plugin in load order; a zero entry marks the plugin read-only, so it is not cleaning-scanned and not counted toward the ESL totals. Returns {Plugins[...], Totals{...}} JSON; free with radicle_free_bytes. */
RADICLE_API radicle_status radicle_env_load_order_health(const radicle_env* env,
                                                        const int32_t* writable,
                                                        uint8_t** out_bytes,
                                                        size_t* out_size);

typedef struct radicle_worklist_query {
  const char* kind;
  const char* signature;
  size_t limit;
  size_t offset;
} radicle_worklist_query;

/* Constraint: query NULL means every row with the defaults; kind is all, added, overrides, winning, losing or conflicted (NULL or empty means all); signature is NULL, empty or four characters; limit 0 means 200 and is clamped to 5000. Returns {Plugin, Total, Offset, Counts, Rows[...]} JSON; free with radicle_free_bytes. */
RADICLE_API radicle_status radicle_env_plugin_worklist(const radicle_env* env,
                                                      size_t plugin_index,
                                                      const radicle_worklist_query* query,
                                                      uint8_t** out_bytes,
                                                      size_t* out_size);

/* Constraint: results index the winning placeable base objects (STAT, FURN, ACTI, ...) of env; free with radicle_free_bytes. plugin may be NULL; returns {plugin, total, groups, plugins} JSON. */
RADICLE_API radicle_status radicle_env_browse_asset_categories(const radicle_env* env,
                                                              const char* plugin,
                                                              uint8_t** out_bytes,
                                                              size_t* out_size);

/* Constraint: group is NULL, empty or one of the group names from radicle_env_browse_asset_categories (case-insensitive); depth 0 means 1 and is clamped to 10. Returns {path, group, total, direct, folders} JSON. */
RADICLE_API radicle_status radicle_env_browse_asset_folder(const radicle_env* env,
                                                          const char* path,
                                                          const char* group,
                                                          size_t depth,
                                                          uint8_t** out_bytes,
                                                          size_t* out_size);

/* Constraint: strings may be NULL; when set it must belong to env (INVALID_ARGUMENT otherwise) and resolves localized plugin names for the name field. Every text argument may be NULL; match is contains, startsWith or exact; field is any, editorId, name, formKey or modelPath; sort is editorId, name, type, modelPath, plugin or formKey; has_model is -1 (any), 0 or 1; limit 0 means 50 and is clamped to 200. Returns {total, offset, limit, sort, nextOffset, items, hint?} JSON. */
RADICLE_API radicle_status radicle_env_search_assets(const radicle_env* env,
                                                    const radicle_strings* strings,
                                                    const char* text,
                                                    const char* group,
                                                    const char* folder,
                                                    const char* plugin,
                                                    const char* match,
                                                    const char* field,
                                                    int32_t has_model,
                                                    const char* sort,
                                                    size_t limit,
                                                    size_t offset,
                                                    uint8_t** out_bytes,
                                                    size_t* out_size);

#ifdef __cplusplus
}
#endif
