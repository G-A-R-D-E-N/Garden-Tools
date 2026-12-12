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

/* Requires radicle_free_string_array; one "group" row (name, valid 0/1, present count) per ModGroup followed by its "message" rows (name, level, text). */
RADICLE_API radicle_status radicle_env_check_mod_groups(const radicle_env* env,
                                                        const char* mod_groups,
                                                        char*** out_strings,
                                                        size_t* out_count);

#ifdef __cplusplus
}
#endif
