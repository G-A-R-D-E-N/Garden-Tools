#pragma once

#include "fo4/c_api.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct radicle_schema_flag_entry {
  uint32_t bit;
  const char* label;
  const char* short_label;
  const char* help;
  int32_t locked;
} radicle_schema_flag_entry;

typedef struct radicle_schema_enum_entry {
  uint32_t value;
  const char* label;
} radicle_schema_enum_entry;

/* Invariant: returned rows are static for the life of the process and never freed; unknown names return RADICLE_STATUS_NOT_FOUND. */
RADICLE_API radicle_status radicle_schema_flag_table(const char* table_name,
                                                     const radicle_schema_flag_entry** out_rows,
                                                     size_t* out_count);
RADICLE_API radicle_status radicle_schema_enum_table(const char* table_name,
                                                     const radicle_schema_enum_entry** out_rows,
                                                     size_t* out_count);
RADICLE_API radicle_status radicle_schema_string_enum_table(const char* table_name,
                                                            const char* const** out_values,
                                                            size_t* out_count);
RADICLE_API radicle_status radicle_schema_tables_json(const char** out_json);

#ifdef __cplusplus
}
#endif
