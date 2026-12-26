#pragma once

#include "fo4/c_api.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Every call here is read-only and replies with UTF-8 JSON freed by radicle_free_bytes; a limit or depth of 0 takes the default. A packfile that does not read is RADICLE_STATUS_PARSE_ERROR, except for packfile_diagnostics and repack_check, which report it. */

/* The reply is {"object_count","matched","classes","objects","diagnostics"}; limit defaults to 2000 objects and stops at 5000. */
RADICLE_API radicle_status radicle_hkx_inspect_objects(const uint8_t* bytes,
                                                       size_t size,
                                                       const char* class_prefix,
                                                       int32_t known_layout_only,
                                                       size_t limit,
                                                       uint8_t** out_json,
                                                       size_t* out_size);

/* Requires an object index, else RADICLE_STATUS_NOT_FOUND. The reply holds the decoded fields and the incoming and outgoing links; limit defaults to 50 rows per list and stops at 200. */
RADICLE_API radicle_status radicle_hkx_inspect_object(const uint8_t* bytes,
                                                      size_t size,
                                                      size_t object,
                                                      size_t limit,
                                                      uint8_t** out_json,
                                                      size_t* out_size);

/* The reply is {"object_count","roots","nodes","unreachable","truncated","partial","note"}; depth defaults to 32 and limit to 200 nodes, at most 5000. */
RADICLE_API radicle_status radicle_hkx_object_tree(const uint8_t* bytes,
                                                   size_t size,
                                                   size_t depth,
                                                   size_t limit,
                                                   uint8_t** out_json,
                                                   size_t* out_size);

/* The reply has "readable" and "issues", plus the section and class tables when the file reads. */
RADICLE_API radicle_status radicle_hkx_packfile_diagnostics(const uint8_t* bytes,
                                                            size_t size,
                                                            uint8_t** out_json,
                                                            size_t* out_size);

/* The reply is {"verdict","model_equal","status","bytes_identical","source_size","rewritten_size","first_difference"}, plus "reason" for read_failed. */
RADICLE_API radicle_status radicle_hkx_repack_check(const uint8_t* bytes,
                                                    size_t size,
                                                    uint8_t** out_json,
                                                    size_t* out_size);

/* The reply is {"summary","bone_total","truncated"}: summary has one line per object count, skeleton, bone, clip, undecoded animation and binding, with control bytes replaced; limit defaults to 200 bone lines and stops at 5000. */
RADICLE_API radicle_status radicle_hkx_summary(const uint8_t* bytes,
                                               size_t size,
                                               size_t limit,
                                               uint8_t** out_json,
                                               size_t* out_size);

/* Requires a behavior packfile. The reply lists event, variable and state usage; limit defaults to 200 rows per list and stops at 5000. */
RADICLE_API radicle_status radicle_hkx_symbol_usage(const uint8_t* bytes,
                                                    size_t size,
                                                    size_t limit,
                                                    uint8_t** out_json,
                                                    size_t* out_size);

/* Requires an .hkx file or a folder; a folder is read recursively without following links, up to 5000 files of at most 64 MiB. limit defaults to 200 hits and stops at 5000. A linked .hkx file is only counted in skipped. */
RADICLE_API radicle_status radicle_hkx_search(const char* target,
                                              const char* query,
                                              size_t limit,
                                              uint8_t** out_json,
                                              size_t* out_size);

/* Requires a skeleton packfile and an animation file or folder, scanned as radicle_hkx_search scans. A clip that cannot be audited is listed under skipped_files; limit defaults to 200 rows and stops at 5000. A linked file is counted in skipped but not listed. */
RADICLE_API radicle_status radicle_hkx_audit_channels(const uint8_t* skeleton_bytes,
                                                      size_t skeleton_size,
                                                      const char* animations,
                                                      size_t limit,
                                                      uint8_t** out_json,
                                                      size_t* out_size);

#ifdef __cplusplus
}
#endif
