#pragma once

#include "fo4/c_api.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Constraint: only the vfs_launch op runs a program, so the caller applies any write guard first and frees out_json
 * with radicle_free_bytes. */
RADICLE_API radicle_status radicle_mods_run_json(const char* op, const char* request_json, uint8_t** out_json,
                                                 size_t* out_size);

#ifdef __cplusplus
}
#endif
