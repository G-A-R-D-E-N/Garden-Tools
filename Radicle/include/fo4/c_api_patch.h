#pragma once

#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct radicle_delta_patch_counts {
  size_t kept;
  size_t removed;
} radicle_delta_patch_counts;

typedef struct radicle_list_merge_counts {
  size_t merged;
  size_t unchanged;
} radicle_list_merge_counts;

typedef struct radicle_revert_filter {
  const char* signature;
  const radicle_form_key* component;
} radicle_revert_filter;

RADICLE_API radicle_status radicle_env_build_delta_patch(const radicle_env* env,
                                                         const char* older_plugin,
                                                         const char* newer_plugin,
                                                         const char* output_path,
                                                         radicle_delta_patch_counts* out_counts);

/* Requires LVLI, LVLN, LVSP, FLST, CONT, FACT, RACE, NPC_, ALCH, AMMO, ARMO, BOOK, FLOR, FURN, INGR,
   MGEF, MISC, SCRL, SLGM, SPEL or WEAP. The patch is written to output_path only when out_counts->merged is
   above zero; when nothing needs merging no file is written and RADICLE_STATUS_OK is returned. */
RADICLE_API radicle_status radicle_env_build_list_merge_patch(const radicle_env* env,
                                                              const char* signature,
                                                              const char* patch_name,
                                                              const char* output_path,
                                                              radicle_list_merge_counts* out_counts);

/* The report is JSON text freed with radicle_free_bytes. A non-zero apply writes the result into patch; zero previews it and leaves patch unchanged. No sources means every loaded plugin except the patch. */
RADICLE_API radicle_status radicle_env_merged_patch(const radicle_env* env,
                                                    radicle_plugin* patch,
                                                    const char* const* sources,
                                                    size_t source_count,
                                                    int32_t apply,
                                                    uint8_t** out_text,
                                                    size_t* out_size);

/* Merges every leveled list and form list the sources change into patch and drops masters the patch no longer uses; JSON report as radicle_env_merged_patch. */
RADICLE_API radicle_status radicle_env_full_merged_patch(const radicle_env* env,
                                                         radicle_plugin* patch,
                                                         const char* const* sources,
                                                         size_t source_count,
                                                         int32_t apply,
                                                         uint8_t** out_text,
                                                         size_t* out_size);

/* Restores records bad_plugin wins from the version directly below it into patch. filter and each of its members may be NULL; patch may be NULL unless apply is non-zero. */
RADICLE_API radicle_status radicle_env_revert_overrides(const radicle_env* env,
                                                        radicle_plugin* patch,
                                                        const char* bad_plugin,
                                                        const radicle_revert_filter* filter,
                                                        int32_t apply,
                                                        uint8_t** out_text,
                                                        size_t* out_size);

#ifdef __cplusplus
}
#endif
