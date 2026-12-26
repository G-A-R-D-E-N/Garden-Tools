#pragma once

#include "fo4/c_api.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Invariant: each call takes one plain 2D DDS or PNG; free out buffers with radicle_free_bytes and out strings with radicle_free_text. */

/* request_json: container, format, mips, max_side or width and height, no_upscale, filter, colours, like_dxgi (auto format of that DXGI); a skipped upscale returns no bytes. */
RADICLE_API radicle_status radicle_image_process(const uint8_t* bytes,
                                                 size_t size,
                                                 const char* request_json,
                                                 uint8_t** out_bytes,
                                                 size_t* out_size,
                                                 char** out_info_json);

/* Invariant: out_bytes holds files back to back and out_info_json lists each as {name, offset, size} under "parts". */
RADICLE_API radicle_status radicle_image_palette(const uint8_t* bytes,
                                                 size_t size,
                                                 const char* request_json,
                                                 uint8_t** out_bytes,
                                                 size_t* out_size,
                                                 char** out_info_json);

/* Invariant: with a non-null archive_path the paths are BA2 entry names; an unreadable file is listed under "failed". */
RADICLE_API radicle_status radicle_image_colour_report_json(const char* archive_path,
                                                            const char* const* paths,
                                                            size_t path_count,
                                                            uint32_t top,
                                                            char** out_json);

#ifdef __cplusplus
}
#endif
