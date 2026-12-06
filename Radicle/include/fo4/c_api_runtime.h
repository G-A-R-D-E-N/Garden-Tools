#pragma once

#include "fo4/c_api.h"
#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A runtime must own the interpreter and the movies it creates, so closing it must destroy them all. */
typedef struct radicle_runtime radicle_runtime;
#ifndef RADICLE_RUNTIME_HANDLES
#define RADICLE_RUNTIME_HANDLES
typedef struct radicle_movie radicle_movie;
typedef struct radicle_runtime_snapshot radicle_runtime_snapshot;
#endif

/* A host callback must return its buffer as malloc'd memory the runtime releases with
   radicle_free_bytes; RADICLE_STATUS_NOT_FOUND must mean the asset or key is simply absent. */
typedef struct radicle_runtime_host {
  void* user;
  radicle_status (*resolve_asset)(void* user, const char* path, uint8_t** out_bytes,
                                  size_t* out_size);
  radicle_status (*read_storage)(void* user, const char* name, uint8_t** out_bytes,
                                 size_t* out_size);
  radicle_status (*write_storage)(void* user, const char* name, const uint8_t* bytes, size_t size);
  /* The runtime must free *out_text with radicle_free_bytes after copying the answer. */
  radicle_status (*host_call)(void* user, const char* method, const char* const* arguments,
                              size_t argument_count, uint8_t** out_text, size_t* out_size);
} radicle_runtime_host;

typedef struct radicle_runtime_value_host {
  void* user;
  radicle_status (*host_call_json)(void* user, const char* method, const char* args_json,
                                   size_t args_json_size, uint8_t** out_result_json,
                                   size_t* out_result_json_size, uint8_t** out_mutated_args_json,
                                   size_t* out_mutated_args_json_size);
} radicle_runtime_value_host;

typedef struct radicle_runtime_matrix {
  double a;
  double b;
  double c;
  double d;
  double translate_x;
  double translate_y;
} radicle_runtime_matrix;

typedef struct radicle_runtime_glyph {
  uint16_t font_id;
  uint16_t glyph_id;
  double x;
  double advance;
} radicle_runtime_glyph;

typedef struct radicle_runtime_run {
  uint16_t font_id;
  double font_size;
  double x;
  double y;
  uint32_t color;
  size_t glyph_count;
  const radicle_runtime_glyph* glyphs; /* must stay valid until radicle_runtime_snapshot_destroy */
} radicle_runtime_run;

typedef struct radicle_runtime_entry {
  uint8_t kind; /* 0 display object, 1 shape, 2 bitmap, 3 text */
  uint32_t character_id;
  int32_t clip_depth;
  uint8_t blend_mode;
  uint8_t visible;
  double alpha;
  const char* path; /* must stay valid until the snapshot is destroyed */
  const char* name;
  radicle_runtime_matrix matrix;
  double colour[8]; /* red/green/blue/alpha multipliers then offsets */
  size_t run_count;
  const radicle_runtime_run* runs; /* must stay valid until the snapshot is destroyed */
  size_t filter_count;
  uint16_t ratio; /* invariant: 0 when the placement carries no morph ratio */
  uint8_t cache_as_bitmap;
} radicle_runtime_entry;

typedef struct radicle_runtime_sound {
  uint8_t kind; /* 0 play, 1 stop, 2 volume */
  uint16_t sound_id;
  double volume;
  uint32_t loops;
} radicle_runtime_sound;

typedef enum radicle_input_kind {
  RADICLE_INPUT_MOUSE_MOVE = 0,
  RADICLE_INPUT_MOUSE_DOWN = 1,
  RADICLE_INPUT_MOUSE_UP = 2,
  RADICLE_INPUT_KEY_DOWN = 3,
  RADICLE_INPUT_KEY_UP = 4,
  RADICLE_INPUT_CHAR = 5,
  RADICLE_INPUT_WHEEL = 6,
} radicle_input_kind;

/* A host replay must feed inputs in nondecreasing time_ms order so the run stays deterministic. */
typedef struct radicle_runtime_input {
  double time_ms;
  uint8_t kind; /* radicle_input_kind */
  double x;
  double y;
  int32_t button;
  uint32_t key_code;
  int32_t delta;
} radicle_runtime_input;

typedef enum radicle_call_arg_kind {
  RADICLE_CALL_ARG_NULL = 0,
  RADICLE_CALL_ARG_BOOLEAN = 1,
  RADICLE_CALL_ARG_NUMBER = 2,
  RADICLE_CALL_ARG_STRING = 3,
  RADICLE_CALL_ARG_JSON = 4,
} radicle_call_arg_kind;

/* Only the field named by kind is read; text must stay valid until radicle_movie_call returns. */
typedef struct radicle_call_arg {
  uint8_t kind; /* radicle_call_arg_kind */
  int32_t flag;
  double number;
  const char* text; /* UTF-8, NUL-terminated */
} radicle_call_arg;

RADICLE_API radicle_status radicle_runtime_open(const radicle_runtime_host* host,
                                                radicle_runtime** out_runtime);
RADICLE_API void radicle_runtime_close(radicle_runtime* runtime);
/* A nonzero bgs_host must install the BGSCodeObj host functions; zero must leave them absent. Every refusal must leave *out_movie NULL. */
RADICLE_API radicle_status radicle_runtime_open_movie_with_bgs(radicle_runtime* runtime,
                                                               const uint8_t* bytes, size_t size,
                                                               int bgs_host,
                                                               radicle_movie** out_movie);
/* A nonzero bgs_host must install the BGSCodeObj host functions, as radicle_runtime_open_movie_with_bgs does. */
RADICLE_API radicle_status radicle_runtime_open_movie_from_ba2_with_bgs(radicle_runtime* runtime,
                                                                        const radicle_ba2* ba2,
                                                                        const char* path,
                                                                        int bgs_host,
                                                                        radicle_movie** out_movie);
RADICLE_API void radicle_movie_close(radicle_movie* movie);
/* The host must advance with its own clock; equal dt sequences must give equal snapshots. */
RADICLE_API radicle_status radicle_movie_advance(radicle_movie* movie, double dt_seconds);
RADICLE_API radicle_status radicle_movie_input(radicle_movie* movie,
                                               const radicle_runtime_input* input);
RADICLE_API radicle_status radicle_movie_snapshot(radicle_movie* movie,
                                                  radicle_runtime_snapshot** out_snapshot);
RADICLE_API void radicle_runtime_snapshot_destroy(radicle_runtime_snapshot* snapshot);
RADICLE_API size_t radicle_runtime_snapshot_entry_count(const radicle_runtime_snapshot* snapshot);
RADICLE_API radicle_status radicle_runtime_snapshot_entry_at(
    const radicle_runtime_snapshot* snapshot, size_t index, radicle_runtime_entry* out_entry);
RADICLE_API size_t radicle_runtime_snapshot_sound_count(const radicle_runtime_snapshot* snapshot);
RADICLE_API radicle_status radicle_runtime_snapshot_sound_at(
    const radicle_runtime_snapshot* snapshot, size_t index, radicle_runtime_sound* out_sound);
RADICLE_API uint64_t radicle_runtime_snapshot_hash(const radicle_runtime_snapshot* snapshot);
/* The replay must apply per-frame inputs before advancing and must report the full frame count. */
RADICLE_API radicle_status radicle_movie_replay(radicle_movie* movie,
                                                const radicle_runtime_input* inputs,
                                                size_t input_count, double frame_dt_seconds,
                                                size_t frame_count, uint64_t* out_hashes,
                                                size_t hash_capacity, size_t* out_hash_count);
/* The member must be a public method of the root clip; the result text is released with radicle_free_bytes, and undefined or null returns NULL with size 0. */
RADICLE_API radicle_status radicle_movie_call(radicle_movie* movie, const char* member_name,
                                              const radicle_call_arg* arguments,
                                              size_t argument_count, uint8_t** out_text,
                                              size_t* out_size);
/* Requires a movie; the text is the last frame script error since the movie opened, released with radicle_free_bytes, and NULL with size 0 while no frame has failed. */
RADICLE_API radicle_status radicle_movie_frame_error(radicle_movie* movie, uint8_t** out_text,
                                                     size_t* out_size);
/* Requires a movie; label must name a frame label of the root timeline, else NOT_FOUND and nothing moves. The jump places the frame and runs its script before returning, and a failing script returns INTERNAL_ERROR with the playhead already moved, never NOT_FOUND. A nonzero play keeps the root playing from there, zero stops it there. */
RADICLE_API radicle_status radicle_movie_goto(radicle_movie* movie, const char* label, int32_t play);
/* Requires a movie and all four outputs, which are zeroed first. frame is 1-based and total is the root frame count; playing is nonzero only while advance would step the root playhead. *label is the root label on the current frame, "" when it has none, never NULL on success, and valid until the next radicle_movie_root_state call on this movie or radicle_movie_close; the caller must not free it. */
RADICLE_API radicle_status radicle_movie_root_state(radicle_movie* movie, uint32_t* out_frame,
                                                    uint32_t* out_total, int32_t* out_playing,
                                                    const char** out_label);
RADICLE_API radicle_status radicle_runtime_set_value_host(radicle_runtime* runtime,
                                                          const radicle_runtime_value_host* host);
RADICLE_API radicle_status radicle_movie_install_bgs_code_object(radicle_movie* movie,
                                                                 const char* target_path);
RADICLE_API radicle_status radicle_movie_call_json(radicle_movie* movie, const char* member_path,
                                                   const radicle_call_arg* arguments,
                                                   size_t argument_count, uint8_t** out_json,
                                                   size_t* out_size);
RADICLE_API radicle_status radicle_movie_get_property_json(radicle_movie* movie,
                                                           const char* property_path,
                                                           uint8_t** out_json, size_t* out_size);
RADICLE_API radicle_status radicle_movie_set_property(radicle_movie* movie,
                                                      const char* property_path,
                                                      const radicle_call_arg* value);

#ifdef __cplusplus
}
#endif
