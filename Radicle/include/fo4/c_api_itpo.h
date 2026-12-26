#pragma once

#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

RADICLE_API radicle_status radicle_env_identical_to_previous_override(const radicle_env* env,
                                                                      const char* plugin,
                                                                      size_t limit,
                                                                      char*** out_strings,
                                                                      size_t* out_count);
RADICLE_API radicle_status radicle_plugin_remove_identical_to_previous_override(radicle_plugin* plugin,
                                                                                const radicle_env* env,
                                                                                size_t* out_removed);
/* Requires radicle_free_string_array; removes the records identical to their master (the comparison radicle_env_identical_to_master uses, but on this plugin handle) and returns one "formKey\tsignature\tpreviousPlugin" row per removed record. */
RADICLE_API radicle_status radicle_plugin_remove_identical_to_master(radicle_plugin* plugin,
                                                                     const radicle_env* env,
                                                                     char*** out_strings,
                                                                     size_t* out_count);
typedef struct radicle_undelete_counts {
  size_t undeleted;
  size_t injected;
  size_t incomplete;
  size_t undecodable;
  size_t non_reference;
  size_t navmeshes;
} radicle_undelete_counts;
/* Invariant: every deleted reference goes through radicle_plugin_undelete_and_disable_reference's rule; a refused one stays deleted and is counted. With skip_if_deleted_navmesh set, a plugin holding a deleted navmesh is only counted. */
RADICLE_API radicle_status radicle_plugin_undelete_and_disable_references(radicle_plugin* plugin,
                                                                          const radicle_env* env,
                                                                          int32_t skip_if_deleted_navmesh,
                                                                          radicle_undelete_counts* out_counts);

#ifdef __cplusplus
}
#endif
