#pragma once

#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A report must be destroyed before its radicle_env; every string stays borrowed until then. */
typedef struct radicle_previs_report radicle_previs_report;

typedef struct radicle_previs_summary {
  size_t cells;
  size_t broken;
  size_t outdated;
  size_t skipped;
  size_t cdx_files;
  size_t cdx_rows;
  size_t csg_files;
  size_t csg_rows;
  size_t csg_chunks;
  size_t tome_files;
  size_t oc_nif_files;
  size_t problem_count;
} radicle_previs_summary;

typedef struct radicle_previs_cell {
  radicle_form_key cell;
  size_t plugin_index;
  int32_t broken;
  int32_t outdated;
  int32_t skip_unsupported;
  size_t issue_count;
  size_t outdated_issue_count;
  size_t skip_count;
} radicle_previs_cell;

typedef struct radicle_previs_cdx_row {
  uint32_t key;
  uint32_t form;
  uint32_t value;
  uint32_t extra;
} radicle_previs_cdx_row;

typedef struct radicle_previs_uvd_header {
  uint32_t stored_crc;
  int32_t crc_matches;
  size_t banner_offset;
  size_t banner_size;
} radicle_previs_uvd_header;

/* Constraint: pass rows NULL to get the count; capacity below the count is an error. */
RADICLE_API radicle_status radicle_previs_cdx_rows(const uint8_t* data, size_t size,
                                                   radicle_previs_cdx_row* rows, size_t capacity,
                                                   size_t* out_count);
RADICLE_API radicle_status radicle_previs_uvd_read(const uint8_t* data, size_t size,
                                                   radicle_previs_uvd_header* out_header);
/* Compresses PSG bytes to CSG bytes (freed with radicle_free_bytes). A .psg that fails validation is an error. */
RADICLE_API radicle_status radicle_previs_compress_psg(const uint8_t* data, size_t size, uint8_t** out_csg,
                                                       size_t* out_size, size_t* out_rows, size_t* out_chunks);

/* Scan must cover the .cdx and CSG files, every General BA2 and the loose Vis and PreCombined trees. */
/* A missing or unreadable Data folder must return RADICLE_STATUS_IO_ERROR. */
RADICLE_API radicle_status radicle_previs_scan(const radicle_env* env,
                                               const char* data_dir,
                                               radicle_previs_report** out_report);
/* Roots are lowest to highest priority, the order radicle_mo2_asset_roots returns; the same relative path in a higher root wins. */
/* An empty list, a NULL or empty entry is INVALID_ARGUMENT; any root that is not a readable directory is IO_ERROR. */
RADICLE_API radicle_status radicle_previs_scan_roots(const radicle_env* env,
                                                     const char* const* roots,
                                                     size_t root_count,
                                                     radicle_previs_report** out_report);
RADICLE_API void radicle_previs_report_destroy(radicle_previs_report* report);

RADICLE_API radicle_status radicle_previs_report_summary(const radicle_previs_report* report,
                                                         radicle_previs_summary* out_summary);
RADICLE_API size_t radicle_previs_report_cell_count(const radicle_previs_report* report);
/* The index must be inside the report; outside it returns RADICLE_STATUS_NOT_FOUND. */
RADICLE_API radicle_status radicle_previs_report_cell(const radicle_previs_report* report,
                                                      size_t index,
                                                      radicle_previs_cell* out_cell);

/* Broken findings; the detail string must stay borrowed from the report. */
RADICLE_API radicle_status radicle_previs_report_issue(const radicle_previs_report* report,
                                                       size_t cell_index,
                                                       size_t issue_index,
                                                       int32_t* out_code,
                                                       const char** out_detail);
/* Staleness findings must stay outdated, never broken. */
RADICLE_API radicle_status radicle_previs_report_outdated_issue(
    const radicle_previs_report* report, size_t cell_index, size_t issue_index,
    int32_t* out_code, const char** out_detail);
/* An index that could not answer must report a skip reason here. */
RADICLE_API radicle_status radicle_previs_report_skip(const radicle_previs_report* report,
                                                      size_t cell_index,
                                                      size_t skip_index,
                                                      const char** out_detail);
/* Scan problems; a clean-mode .psg must make CSG fail closed. */
RADICLE_API radicle_status radicle_previs_report_problem(const radicle_previs_report* report,
                                                         size_t index,
                                                         const char** out_detail);

/* Stable token for an issue code; an unknown code must report "unknown". */
RADICLE_API const char* radicle_previs_issue_name(int32_t code);

/* Stage callback and cooperative cancel for the long previs calls. All three members may be NULL.
   report runs on the calling thread; cancel is polled (atomic, relaxed) between stages only. */
typedef struct radicle_previs_progress {
  void (*report)(void* user, const char* stage, size_t done, size_t total);
  void* user;
  int32_t* cancel;
} radicle_previs_progress;

/* Patch-workflow calls. Every options_json is a UTF-8 JSON object (NULL or "" means {}). Every result is a JSON
   document in out_json, freed with radicle_free_bytes. The patch plugin is replaced only when the call fully succeeds;
   a cancelled generate returns OK with "cancelled":true, writes no file and leaves the patch as it was.
   A dry-run generate reports "ok":false; its "planOk" is true when the plan shows nothing that would block an apply.
   generate keys: dataDir (required), outputRoot, patchDir, assetRoots[], sourcePlugin, shell, lodTargets, apply
   (default true), copyVanillaTome, patchIntoData. stamp keys: pcmb and visi (both required), xcri, sourcePlugin, apply.
   disable keys: sourcePlugin, apply. plan keys: plugin, minInstances, lodTargets, groupLimit, includeInstances.
   bake keys: source, output, placements, groupIndex, shell. container keys: kind (cdx|csg|uvd), source, output.
   resolve keys: dataDir, roots[], sourcePlugin, patchPlugin. */
RADICLE_API radicle_status radicle_previs_generate(radicle_plugin* patch, const radicle_env* env, radicle_form_key cell,
                                                   const char* options_json, const radicle_previs_progress* progress,
                                                   uint8_t** out_json, size_t* out_size);
RADICLE_API radicle_status radicle_previs_stamp(radicle_plugin* patch, const radicle_env* env, radicle_form_key cell,
                                                const char* options_json, uint8_t** out_json, size_t* out_size);
RADICLE_API radicle_status radicle_previs_disable(radicle_plugin* patch, const radicle_env* env, radicle_form_key cell,
                                                  const char* options_json, uint8_t** out_json, size_t* out_size);
/* Cells whose previs the edits of plugin_name lose or may lose; env must hold the plugin's pending edits.
   row_limit 0 is 500 and the cap is 5000. The JSON {cell, summary, cells, truncated} is freed with radicle_free_bytes. */
RADICLE_API radicle_status radicle_previs_impact_json(const radicle_env* env, const char* plugin_name, int32_t has_cell,
                                                      radicle_form_key cell, size_t row_limit, uint8_t** out_json,
                                                      size_t* out_size);
/* Writes no file; cell_count 0 means every patch CELL with XCRI; out_cdx stays NULL when no cell got a row; free both
 * with radicle_free_bytes. A report "ledger" string is the tome ledger to save before publishing the CDX. */
RADICLE_API radicle_status radicle_previs_build_cdx(const radicle_env* env, const char* plugin_name,
                                                    const radicle_form_key* cells, size_t cell_count,
                                                    const char* options_json, uint8_t** out_cdx, size_t* out_cdx_size,
                                                    uint8_t** out_json, size_t* out_size);
RADICLE_API radicle_status radicle_previs_plan_json(const radicle_env* env, radicle_form_key cell,
                                                    const char* options_json, uint8_t** out_json, size_t* out_size);
RADICLE_API radicle_status radicle_previs_bake_oc(const char* options_json, uint8_t** out_json, size_t* out_size);
RADICLE_API radicle_status radicle_previs_write_container(const char* options_json, uint8_t** out_json, size_t* out_size);
RADICLE_API radicle_status radicle_previs_resolve_oc_template(radicle_form_key cell, const char* options_json,
                                                              uint8_t** out_json, size_t* out_size);

#ifdef __cplusplus
}
#endif
