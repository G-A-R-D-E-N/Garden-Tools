#pragma once

#include "fo4/c_api.h"

#ifdef __cplusplus
extern "C" {
#endif

RADICLE_API void radicle_fomod_string_free(char* text);

/* Requires: radicle_fomod_string_free. */
RADICLE_API radicle_status radicle_fomod_read_folder_json(const char* mod_folder, char** out_json);

/* Requires: radicle_fomod_string_free; NULL or empty document_json reads from disk. */
RADICLE_API radicle_status radicle_fomod_validate_json(const char* mod_folder,
                                                       const char* document_json,
                                                       char** out_json);

/* Requires: radicle_fomod_string_free. */
RADICLE_API radicle_status radicle_fomod_write_folder_json(const char* mod_folder,
                                                           const char* document_json,
                                                           int32_t dry_run,
                                                           char** out_json);

/* Requires: radicle_fomod_string_free. */
RADICLE_API radicle_status radicle_fomod_list_directory_json(const char* mod_folder,
                                                             const char* relative_path,
                                                             char** out_json);

#ifdef __cplusplus
}
#endif
