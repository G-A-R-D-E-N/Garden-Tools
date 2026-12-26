#pragma once

#include "fo4/c_api.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Invariant: text must not be NULL; a position outside the text is out_offset -1 with status OK. */
RADICLE_API radicle_status radicle_papyrus_line_column_to_offset(const uint8_t* text,
                                                                 size_t size,
                                                                 int32_t line,
                                                                 int32_t column,
                                                                 int32_t* out_offset);

/* Invariant: source is a .psc path or a folder on disk; a failure is a RESULT line in the text, not an error status. Requires radicle_free_bytes. */
RADICLE_API radicle_status radicle_papyrus_check(const char* source,
                                                 int32_t semantic,
                                                 const char* imports,
                                                 const char* const* base_imports,
                                                 size_t base_count,
                                                 uint8_t** out_text,
                                                 size_t* out_size);

/* Requires radicle_free_bytes. */
RADICLE_API radicle_status radicle_papyrus_outline(const char* source,
                                                   uint8_t** out_text,
                                                   size_t* out_size);

/* Invariant: a position that resolves to nothing is a RESULT: not resolved text with status OK. Requires radicle_free_bytes. */
RADICLE_API radicle_status radicle_papyrus_definition(const char* source,
                                                      int32_t line,
                                                      int32_t column,
                                                      const char* imports,
                                                      const char* const* base_imports,
                                                      size_t base_count,
                                                      uint8_t** out_text,
                                                      size_t* out_size);

/* Invariant: text is the buffer analysed, file_path may be NULL, and a parse failure is an {"error"} JSON object with status OK. Requires radicle_free_bytes. */
RADICLE_API radicle_status radicle_papyrus_analyze_json(const uint8_t* text,
                                                        size_t size,
                                                        const char* file_path,
                                                        uint8_t** out_text,
                                                        size_t* out_size);

/* Invariant: an unresolved offset is {"resolved":false} with status OK. Requires radicle_free_bytes. */
RADICLE_API radicle_status radicle_papyrus_symbol_at_json(const uint8_t* text,
                                                          size_t size,
                                                          const char* file_path,
                                                          int32_t offset,
                                                          const char* imports,
                                                          const char* const* base_imports,
                                                          size_t base_count,
                                                          uint8_t** out_text,
                                                          size_t* out_size);

/* Invariant: text is the unsaved buffer and offset must lie inside it, else INVALID_ARGUMENT. Requires radicle_free_bytes. */
RADICLE_API radicle_status radicle_papyrus_completion_json(const uint8_t* text,
                                                           size_t size,
                                                           const char* file_path,
                                                           int32_t offset,
                                                           const char* imports,
                                                           const char* const* base_imports,
                                                           size_t base_count,
                                                           uint8_t** out_text,
                                                           size_t* out_size);

/* Invariant: text is the unsaved buffer and offset must lie inside it, else INVALID_ARGUMENT. Requires radicle_free_bytes. */
RADICLE_API radicle_status radicle_papyrus_signature_help_json(const uint8_t* text,
                                                               size_t size,
                                                               const char* file_path,
                                                               int32_t offset,
                                                               const char* imports,
                                                               const char* const* base_imports,
                                                               size_t base_count,
                                                               uint8_t** out_text,
                                                               size_t* out_size);

/* Invariant: text is the unsaved buffer and revision is echoed unchanged. Requires radicle_free_bytes. */
RADICLE_API radicle_status radicle_papyrus_check_text_json(const uint8_t* text,
                                                           size_t size,
                                                           const char* file_path,
                                                           int32_t revision,
                                                           const char* imports,
                                                           const char* const* base_imports,
                                                           size_t base_count,
                                                           uint8_t** out_text,
                                                           size_t* out_size);

/* Invariant: text is the unsaved buffer and offset must lie inside it, else INVALID_ARGUMENT. Requires radicle_free_bytes. */
RADICLE_API radicle_status radicle_papyrus_references_json(const uint8_t* text,
                                                           size_t size,
                                                           const char* file_path,
                                                           int32_t offset,
                                                           const char* imports,
                                                           const char* const* base_imports,
                                                           size_t base_count,
                                                           uint8_t** out_text,
                                                           size_t* out_size);

/* Invariant: new_name is required; a refused rename is a {"ok":false} JSON object with status OK and nothing is written. Requires radicle_free_bytes. */
RADICLE_API radicle_status radicle_papyrus_rename_json(const uint8_t* text,
                                                       size_t size,
                                                       const char* file_path,
                                                       int32_t offset,
                                                       const char* new_name,
                                                       const char* imports,
                                                       const char* const* base_imports,
                                                       size_t base_count,
                                                       uint8_t** out_text,
                                                       size_t* out_size);

/* Invariant: query is required; a limit of zero or less uses the default and a larger limit is capped. Requires radicle_free_bytes. */
RADICLE_API radicle_status radicle_papyrus_workspace_symbols_json(const char* query,
                                                                  int32_t limit,
                                                                  const char* imports,
                                                                  const char* const* base_imports,
                                                                  size_t base_count,
                                                                  uint8_t** out_text,
                                                                  size_t* out_size);

typedef struct radicle_papyrus_workspace_symbol_query {
  const char* query;
  const char* kind;
  const char* container;
  int32_t limit;
  const char* imports;
  const char* const* base_imports;
  size_t base_count;
} radicle_papyrus_workspace_symbol_query;

/* Invariant: request and request->query are required; a NULL or empty kind or container matches everything, both compare case-insensitively and filter before the limit. Requires radicle_free_bytes. */
RADICLE_API radicle_status radicle_papyrus_workspace_symbols_filtered_json(
    const radicle_papyrus_workspace_symbol_query* request,
    uint8_t** out_text,
    size_t* out_size);

/* Invariant: a NULL or empty output_path writes to the source's folder; a nonzero release drops DebugOnly and BetaOnly code. Requires radicle_free_bytes. */
RADICLE_API radicle_status radicle_papyrus_compile_path(const char* source,
                                                        const char* output_path,
                                                        const char* imports,
                                                        int32_t release,
                                                        int32_t no_debug_info,
                                                        const char* flag_file,
                                                        const char* const* base_imports,
                                                        size_t base_count,
                                                        uint8_t** out_text,
                                                        size_t* out_size);

/* Invariant: out_failed is the number of scripts that failed to compile, or -1 when nothing was compiled (no source, bad path, no .psc files); source is required, options may be NULL and its fields match the radicle_papyrus_compile_path arguments. Requires radicle_free_bytes. */
typedef struct radicle_papyrus_compile_path_options {
  const char* output_path;
  const char* imports;
  const char* flag_file;
  int32_t release;
  int32_t no_debug_info;
} radicle_papyrus_compile_path_options;

RADICLE_API radicle_status radicle_papyrus_compile_path_counted(const char* source,
                                                                const radicle_papyrus_compile_path_options* options,
                                                                const char* const* base_imports,
                                                                size_t base_count,
                                                                int32_t* out_failed,
                                                                uint8_t** out_text,
                                                                size_t* out_size);

/* Requires radicle_free_string_array. */
RADICLE_API radicle_status radicle_papyrus_natural_roots(const char* folder,
                                                         char*** out_roots,
                                                         size_t* out_count);

/* Invariant: one server serves one client and must stay single threaded. */
typedef struct radicle_papyrus_lsp radicle_papyrus_lsp;

/* Invariant: imports is a semicolon-separated root list and may be NULL. Requires radicle_papyrus_lsp_destroy. */
RADICLE_API radicle_status radicle_papyrus_lsp_create(const char* imports,
                                                      const char* const* base_imports,
                                                      size_t base_count,
                                                      radicle_papyrus_lsp** out_server);
RADICLE_API void radicle_papyrus_lsp_destroy(radicle_papyrus_lsp* server);

/* Invariant: message is one unframed JSON-RPC message; out_text is a JSON array of the messages to send and out_exit_code stays -1 until the client sends exit. Requires radicle_free_bytes. */
RADICLE_API radicle_status radicle_papyrus_lsp_handle(radicle_papyrus_lsp* server,
                                                      const uint8_t* message,
                                                      size_t size,
                                                      uint8_t** out_text,
                                                      size_t* out_size,
                                                      int32_t* out_exit_code);

#ifdef __cplusplus
}
#endif
