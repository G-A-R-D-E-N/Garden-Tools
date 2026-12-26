#pragma once

#include "fo4/c_api.h"
#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

RADICLE_API radicle_status radicle_ba2_rewrite_version(const char* source_path,
                                                       const char* output_path,
                                                       uint32_t version,
                                                       int32_t overwrite,
                                                       uint32_t* out_from_version,
                                                       size_t* out_entry_count,
                                                       size_t* out_bytes_written);

RADICLE_API radicle_status radicle_ba2_extract_file(const char* archive_path,
                                                    const char* inner_path,
                                                    const char* output_path,
                                                    int32_t overwrite);

RADICLE_API radicle_status radicle_ba2_sanitize_relative_path(const char* raw_path,
                                                              uint8_t** out_utf8,
                                                              size_t* out_size);

typedef struct radicle_ba2_pack_settings {
  radicle_ba2_kind kind;
  uint32_t version;
  const char* compression_mode;
  int32_t compress;
  int32_t share_data;
  uint64_t split_mb;
} radicle_ba2_pack_settings;

/* Invariant: settings->kind is RADICLE_BA2_GENERAL or RADICLE_BA2_TEXTURE; version 0 selects the default 1 and only 1, 7 and 8 pass; compression_mode is perType, all or none in any case (NULL or empty is perType); compress is forced off by none; split_mb is at most 1048576; out_file_compression is the radicle_ba2_compression to give every packed file (deflate for all, else stored when compress is off and auto when it is on). */
RADICLE_API radicle_status radicle_ba2_resolve_pack_options(const radicle_ba2_pack_settings* settings,
                                                            radicle_ba2_pack_options* out_options,
                                                            radicle_ba2_compression* out_file_compression);

/* Invariant: part 0 is base_path and part n inserts n+1 before the extension, so Name.ba2 splits to Name2.ba2; out_utf8 is released with radicle_free_bytes. */
RADICLE_API radicle_status radicle_ba2_split_path(const char* base_path,
                                                  size_t part_index,
                                                  uint8_t** out_utf8,
                                                  size_t* out_size);

/* Invariant: mode is simple, wildcard or regex (NULL or empty is simple), anything else is INVALID_ARGUMENT; simple and wildcard fold case and treat / as \, regex sees the path as given; an empty filter matches every path. */
RADICLE_API radicle_status radicle_ba2_path_matches(const char* path,
                                                    const char* filter,
                                                    const char* mode,
                                                    int32_t* out_matches);

/* Invariant: filter and mode follow radicle_ba2_path_matches and the filter is built once for the whole archive; out_json is {"total": every matching entry, "indices": the first limit matching entry indices in archive order}; release with radicle_free_bytes. */
RADICLE_API radicle_status radicle_ba2_filter_entries(const radicle_ba2* ba2,
                                                      const char* filter,
                                                      const char* mode,
                                                      size_t limit,
                                                      uint8_t** out_json,
                                                      size_t* out_size);

/* Invariant: sources_json is an array of file and folder paths; root may be NULL; out_json is an array of {sourcePath, relativePath} with archive-safe relative paths, without case-folded duplicates; NOT_FOUND names a missing source and an empty result is INVALID_ARGUMENT; release with radicle_free_bytes. */
RADICLE_API radicle_status radicle_ba2_collect_pack_sources(const char* sources_json,
                                                            const char* root,
                                                            uint8_t** out_json,
                                                            size_t* out_size);

/* Invariant: request_json is {modName, format ba2|loose, overwrite, outputDir, shareData, splitMb, compress, compressionMode, version, plugins [{name, sourcePath}], assets [{sourcePath, relativePath}]}; nothing is written; the plan lists copies (plugins and loose files), the Main and Textures archives with their files and the resolved pack options; a failure message starts with the error code; release out_json with radicle_free_bytes. */
RADICLE_API radicle_status radicle_ba2_plan_mod_export(const char* request_json, uint8_t** out_json, size_t* out_size);

/* Invariant: takes the same request as radicle_ba2_plan_mod_export, writes the plan and, when it fails, removes the files it created and restores the files it replaced, where they still hold what it wrote; a backup it cannot restore is left beside the file; the caller resolves outputDir and applies any game-folder write guard first. */
RADICLE_API radicle_status radicle_ba2_run_mod_export(const char* request_json, uint8_t** out_json, size_t* out_size);

/* Invariant: request_json is {action create|describe|build|scripts|pack|deploy|undeploy|override, root, dryRun, overwrite, loose, name, plugin, masters[], target, enable, pluginsList, from, record, language, assetRoots[], archives[]}; dryRun writes nothing and defaults to false here, while the FO4IDE host and its MCP tool default it to true; override copies record from the plugin file from into the patch plugin, and overwrite replaces it there; enable needs pluginsList, the full path of plugins.txt; deploy and undeploy need overwrite to put back a replaced file that was since deleted; out_json is {name, plugin, dryRun, sources[], scripts[], scriptSourceDir, scriptOutputDir, deployedTo, pluginsList, actions[{op, path, detail}], notes[]}; the caller compiles the scripts action's list and applies any write guard to target and pluginsList; release with radicle_free_bytes. */
RADICLE_API radicle_status radicle_mod_project_run(const char* request_json, uint8_t** out_json, size_t* out_size);

/* Invariant: out_json is the array of every category radicle_asset_classify_path can return, in display order; release with radicle_free_bytes. */
RADICLE_API radicle_status radicle_asset_categories(uint8_t** out_json, size_t* out_size);

/* Invariant: out_category points at a static string: nif, swf, textures, materials, audio, hkx, scripts, ba2, fomod or other; do not free it. */
RADICLE_API radicle_status radicle_asset_classify_path(const char* relative_path, const char** out_category);

/* Invariant: request_json is {inputDir, outputDir, nif, dds, compressTextures, apply}; files are written only when apply is true, never into the input folder and never over an existing file; the caller applies any write guard first; out_json is {nifFiles, ddsFiles, changed, written, failed, warnings, items [{path, kind, action, detail, checks, written}]}; release with radicle_free_bytes. */
RADICLE_API radicle_status radicle_asset_optimize_folder(const char* request_json, uint8_t** out_json, size_t* out_size);

/* Invariant: request_json is {inputs [.bgsm or .nif paths], dataFolders, output, dryRun, overwrite}; dryRun defaults to true and writes nothing; files are written only under output, which must not be a source Data folder; the caller applies any write guard first; out_json is {dryRun, found, ready, upgraded, skipped, failed, warnings, items [{source, status, detail, outputs}]}; the result needs the Fallout 4 Fusion Shaders plugin; release with radicle_free_bytes. */
RADICLE_API radicle_status radicle_asset_pbr_upgrade(const char* request_json, uint8_t** out_json, size_t* out_size);

/* Invariant: reads only and writes no file; request_json is {pluginFolder, roots, archives, includeOtherRoots, modName, limit}; out_json is the collect report of the plugin's own asset and script paths plus pack [{sourcePath, relativePath}], every loose file that may be packed; release with radicle_free_bytes. */
RADICLE_API radicle_status radicle_asset_collect_plugin(const radicle_plugin* plugin,
                                                        const char* request_json,
                                                        uint8_t** out_json,
                                                        size_t* out_size);

#ifdef __cplusplus
}
#endif
