#pragma once

#include "fo4/c_api.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum radicle_official_table {
  RADICLE_OFFICIAL_TABLE_OG_NG = 0,
  RADICLE_OFFICIAL_TABLE_AE = 1
} radicle_official_table;

/* Rows are "name<TAB>active(0|1)<TAB>line". Requires radicle_free_string_array. */
RADICLE_API radicle_status radicle_plugin_list_read(const char* path,
                                                    char*** out_rows,
                                                    size_t* out_count);

/* Names in file order. Requires radicle_free_string_array. */
RADICLE_API radicle_status radicle_ccc_read(const char* path,
                                            char*** out_names,
                                            size_t* out_count);

/* May pass NULL plugin_list_path or ccc_path. Requires radicle_free_string_array. */
RADICLE_API radicle_status radicle_load_order_assemble(const char* data_dir,
                                                       const char* plugin_list_path,
                                                       const char* ccc_path,
                                                       radicle_official_table table,
                                                       char*** out_rows,
                                                       size_t* out_row_count,
                                                       char*** out_findings,
                                                       size_t* out_finding_count,
                                                       int32_t* out_failed);

/* Requires radicle_free_string_array. */
RADICLE_API radicle_status radicle_mo2_instance_read(const char* instance_dir,
                                                     char*** out_fields,
                                                     size_t* out_count);

/* NULL profile selects the instance profile; "" is invalid. Requires radicle_free_string_array. */
RADICLE_API radicle_status radicle_mo2_profile_read(const char* instance_dir,
                                                    const char* profile,
                                                    char*** out_mod_rows,
                                                    size_t* out_mod_count,
                                                    char*** out_plugin_rows,
                                                    size_t* out_plugin_count);

/* Invariant: roots are LOW to HIGH; callers must reverse for open_roots (HIGH to LOW). Requires radicle_free_string_array. */
RADICLE_API radicle_status radicle_mo2_asset_roots(const char* instance_dir,
                                                   const char* profile,
                                                   char*** out_roots,
                                                   size_t* out_count);

/* Requires radicle_free_string_array. */
RADICLE_API radicle_status radicle_mo2_plugin_paths(const char* instance_dir,
                                                    const char* profile,
                                                    char*** out_rows,
                                                    size_t* out_count);

/* Invariant: DLC masters in the order assemble places them, without Fallout4.esm. Requires radicle_free_string_array. */
RADICLE_API radicle_status radicle_official_plugins(radicle_official_table table,
                                                    char*** out_names,
                                                    size_t* out_count);

typedef struct radicle_ini radicle_ini;

RADICLE_API radicle_status radicle_ini_create(radicle_ini** out);

RADICLE_API radicle_status radicle_ini_parse_text(const char* text,
                                                  size_t size,
                                                  radicle_ini** out);

RADICLE_API radicle_status radicle_ini_merge_text(radicle_ini* ini,
                                                  const char* text,
                                                  size_t size);

RADICLE_API radicle_status radicle_ini_load_file(radicle_ini* ini, const char* path);

RADICLE_API radicle_status radicle_ini_load_fo4_cascade(const char* config_dir,
                                                        radicle_ini** out);

/* Invariant: borrowed pointer valid until next mutation or radicle_ini_free. */
RADICLE_API radicle_status radicle_ini_get_string(const radicle_ini* ini,
                                                  const char* section,
                                                  const char* key,
                                                  const char** out_value);

RADICLE_API radicle_status radicle_ini_get_int(const radicle_ini* ini,
                                               const char* section,
                                               const char* key,
                                               int64_t* out_value);

RADICLE_API radicle_status radicle_ini_get_float(const radicle_ini* ini,
                                                 const char* section,
                                                 const char* key,
                                                 double* out_value);

RADICLE_API radicle_status radicle_ini_get_bool(const radicle_ini* ini,
                                                const char* section,
                                                const char* key,
                                                int32_t* out_value);

RADICLE_API radicle_status radicle_ini_section_count(const radicle_ini* ini, size_t* out_count);

RADICLE_API radicle_status radicle_ini_entry_count(const radicle_ini* ini, size_t* out_count);

RADICLE_API void radicle_ini_free(radicle_ini* ini);

#ifdef __cplusplus
}
#endif
