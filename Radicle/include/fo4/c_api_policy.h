#pragma once

#include "fo4/c_api.h"

#ifdef __cplusplus
extern "C" {
#endif

RADICLE_API int32_t radicle_policy_is_official_plugin_name(const char* name);
RADICLE_API int32_t radicle_policy_is_official_master_plugin_name(const char* name);
RADICLE_API int32_t radicle_policy_is_creation_club_plugin_name(const char* name);
RADICLE_API int32_t radicle_policy_is_official_archive_name(const char* name);
RADICLE_API int32_t radicle_policy_is_creation_club_archive_name(const char* name);

/* Requires: radicle_free_string_array. */
RADICLE_API radicle_status radicle_policy_official_master_plugins(int32_t include_ae,
                                                                  char*** out_names,
                                                                  size_t* out_count);

/* Requires: radicle_free_string_array. */
RADICLE_API radicle_status radicle_policy_official_archive_stems(int32_t include_ae,
                                                                 char*** out_stems,
                                                                 size_t* out_count);

#ifdef __cplusplus
}
#endif
