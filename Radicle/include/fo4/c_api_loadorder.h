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

/* Invariant: names of the regular .esm/.esl/.esp files directly in data_dir, sorted, spelled as on disk; a missing data_dir gives an empty list. Requires radicle_free_string_array. */
RADICLE_API radicle_status radicle_data_plugin_files(const char* data_dir,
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

/* Invariant: rows are full paths in load order: game master, official plugins, .ccc plugins, then active plugins.txt rows; unresolved names are dropped. NULL profile selects the instance profile; "" is invalid. Requires radicle_free_string_array. */
RADICLE_API radicle_status radicle_mo2_active_plugin_paths(const char* instance_dir,
                                                           const char* profile,
                                                           radicle_official_table table,
                                                           char*** out_paths,
                                                           size_t* out_count);

/* Invariant: DLC masters in the order assemble places them, without Fallout4.esm. Requires radicle_free_string_array. */
RADICLE_API radicle_status radicle_official_plugins(radicle_official_table table,
                                                    char*** out_names,
                                                    size_t* out_count);

/* Invariant: names come from the [Archive] lists of the INIs the game reads: the MO2 profile's when it has LocalSettings, else My Games. NULL instance_dir skips MO2; NULL profile is the instance's selected one. Requires radicle_free_string_array. */
RADICLE_API radicle_status radicle_ini_archive_list(const char* instance_dir,
                                                    const char* profile,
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

typedef struct radicle_exe_settings radicle_exe_settings;

typedef enum radicle_exe_setting_type {
  RADICLE_EXE_SETTING_BOOL = 0,
  RADICLE_EXE_SETTING_CHAR = 1,
  RADICLE_EXE_SETTING_UCHAR = 2,
  RADICLE_EXE_SETTING_INT = 3,
  RADICLE_EXE_SETTING_UINT = 4,
  RADICLE_EXE_SETTING_FLOAT = 5,
  RADICLE_EXE_SETTING_STRING = 6,
  RADICLE_EXE_SETTING_RGB = 7,
  RADICLE_EXE_SETTING_RGBA = 8
} radicle_exe_setting_type;

/* Engine defaults stored in the game executable. NOT_FOUND when it holds no setting objects. */
RADICLE_API radicle_status radicle_exe_settings_load(const char* exe_path,
                                                     radicle_exe_settings** out);

/* INI names are "key:Section". out_string is empty unless the type is STRING and lives until free. */
RADICLE_API radicle_status radicle_exe_settings_get(const radicle_exe_settings* settings,
                                                    const char* name,
                                                    radicle_exe_setting_type* out_type,
                                                    double* out_number,
                                                    const char** out_string);

RADICLE_API void radicle_exe_settings_free(radicle_exe_settings* settings);

#ifdef __cplusplus
}
#endif
