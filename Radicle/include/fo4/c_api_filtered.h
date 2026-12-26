#pragma once

#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Constraint: args_json is the positional SearchRecords array (text, types, regex or form id, editor id, editor id pattern, display name, field value, conflict categories, limit, language, regex, conflict roles, plugins, deleted, itm, offset, record flags, base signatures); strings_dir NULL resolves no localized names. The reply is UTF-8 JSON {"rows":[{"FormKey","EditorID","Name","Type","Plugin"}]} or {"error":{"type":..,"message":..}}. */
RADICLE_API radicle_status radicle_env_search_records_filtered(const radicle_env* env,
                                                               const char* args_json,
                                                               const char* strings_dir,
                                                               uint8_t** out_json,
                                                               size_t* out_size);

/* Constraint: NULL or empty plugin, form_key and signature each mean unrestricted. The reply is {"rows":[finding]} in the CheckForErrors row shape, or {"error":{..}}. */
RADICLE_API radicle_status radicle_env_check_errors_scoped(const radicle_env* env,
                                                           const char* plugin,
                                                           const char* form_key,
                                                           const char* signature,
                                                           size_t limit,
                                                           uint8_t** out_json,
                                                           size_t* out_size);

/* Constraint: text is 1 to 256 bytes; limit 0 means 2000 and larger values are clamped to it. assets NULL resolves no localized text; NULL or empty language means "en". The search stops once *cancelled_through, read atomically, reaches a nonzero search_id. The reply is {"Hits":[{"FormKey","EditorID","Type","Plugin","Field","Excerpt"}],"Truncated","Cancelled","Scanned"}. */
RADICLE_API radicle_status radicle_env_find_text(const radicle_env* env,
                                                 const char* text,
                                                 size_t limit,
                                                 const radicle_assets* assets,
                                                 const char* language,
                                                 const uint64_t* cancelled_through,
                                                 uint64_t search_id,
                                                 uint8_t** out_json,
                                                 size_t* out_size);

#ifdef __cplusplus
}
#endif
