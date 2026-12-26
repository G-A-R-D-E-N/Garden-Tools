#pragma once

#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RADICLE_LAND_GRID_SIZE 33

typedef struct radicle_land_heights {
  int32_t has_heights;
  float base;
  /* Constraint: the length is RADICLE_LAND_GRID_SIZE squared, kept literal for the bindings generator. */
  float heights[1089];
} radicle_land_heights;

typedef struct radicle_land_blend_layer {
  radicle_form_key texture;
  const float* weights;
} radicle_land_blend_layer;

typedef struct radicle_land_blend {
  radicle_form_key base[4];
  const radicle_land_blend_layer* layers;
  size_t layer_count;
  void* internal;
} radicle_land_blend;

typedef struct radicle_land_layer_alpha {
  int32_t is_base;
  radicle_form_key texture;
  uint8_t quadrant;
  uint16_t layer;
  const float* alpha;
} radicle_land_layer_alpha;

typedef struct radicle_land_layers {
  const radicle_land_layer_alpha* layers;
  size_t layer_count;
  void* internal;
} radicle_land_layers;

RADICLE_API radicle_status radicle_landscape_heights(const radicle_env* env,
                                                     const radicle_record* record,
                                                     radicle_land_heights* out_heights);
RADICLE_API radicle_status radicle_land_height_at(const radicle_land_heights* heights,
                                                  int32_t row,
                                                  int32_t column,
                                                  float* out_height);
RADICLE_API radicle_status radicle_landscape_blend(const radicle_env* env,
                                                   const radicle_record* record,
                                                   radicle_land_blend** out_blend);
RADICLE_API radicle_status radicle_land_blend_weight_at(const radicle_land_blend_layer* layer,
                                                         int32_t row,
                                                         int32_t column,
                                                         float* out_weight);
RADICLE_API void radicle_landscape_blend_free(radicle_land_blend* blend);
RADICLE_API radicle_status radicle_landscape_layers(const radicle_env* env,
                                                    const radicle_record* record,
                                                    radicle_land_layers** out_layers);
RADICLE_API void radicle_landscape_layers_free(radicle_land_layers* layers);

/* Constraint: alpha is the 17 x 17 grid of a non-base layer in row order and NULL with alpha_count 0 for a base layer or one without alpha; texture.plugin is NULL for no texture. */
typedef struct radicle_land_paint_layer {
  int32_t is_base;
  radicle_form_key texture;
  uint8_t quadrant;
  uint16_t layer;
  const float* alpha;
  size_t alpha_count;
} radicle_land_paint_layer;

/* colors is the VCLR bytes (red, green, blue per vertex of the 33 x 33 grid) and NULL with color_count 0 when the LAND has none. */
typedef struct radicle_land_paint {
  int32_t has_flags;
  uint32_t flags;
  const uint8_t* colors;
  size_t color_count;
  const radicle_land_paint_layer* layers;
  size_t layer_count;
  void* internal;
} radicle_land_paint;

/* RADICLE_STATUS_PARSE_ERROR for a non-LAND record or a malformed present subrecord; free with radicle_landscape_paint_free. */
RADICLE_API radicle_status radicle_landscape_paint(const radicle_env* env,
                                                   const radicle_record* record,
                                                   radicle_land_paint** out_paint);
RADICLE_API void radicle_landscape_paint_free(radicle_land_paint* paint);

typedef enum radicle_land_mutation_status {
  RADICLE_LAND_MUTATION_UPDATED = 0,
  RADICLE_LAND_MUTATION_UNCHANGED = 1,
  RADICLE_LAND_MUTATION_RECORD_MISSING = 2,
  RADICLE_LAND_MUTATION_RECORD_MISMATCH = 3,
  RADICLE_LAND_MUTATION_SUBRECORD_MISSING = 4,
  RADICLE_LAND_MUTATION_SIZE_MISMATCH = 5,
  RADICLE_LAND_MUTATION_VALUE_INVALID = 6,
  RADICLE_LAND_MUTATION_HEIGHT_UNREPRESENTABLE = 7,
  RADICLE_LAND_MUTATION_HEIGHT_OUT_OF_RANGE = 8,
  RADICLE_LAND_MUTATION_TEXTURE_MISSING = 9,
  RADICLE_LAND_MUTATION_TEXTURE_MISMATCH = 10,
  RADICLE_LAND_MUTATION_QUADRANT_INVALID = 11,
  RADICLE_LAND_MUTATION_INDEX_OUT_OF_RANGE = 12,
  RADICLE_LAND_MUTATION_LAYER_INVALID = 13,
  RADICLE_LAND_MUTATION_LAYER_EXISTS = 14
} radicle_land_mutation_status;

RADICLE_API radicle_status radicle_plugin_set_land_heights(radicle_plugin* plugin, radicle_form_key key,
                                                           const float* heights, size_t count,
                                                           radicle_land_mutation_status* out_status);
RADICLE_API radicle_status radicle_plugin_set_land_normals(radicle_plugin* plugin, radicle_form_key key,
                                                           const uint8_t* normals, size_t count,
                                                           radicle_land_mutation_status* out_status);
RADICLE_API radicle_status radicle_plugin_set_land_vertex_colors(radicle_plugin* plugin, radicle_form_key key,
                                                                 const uint8_t* colors, size_t count,
                                                                 radicle_land_mutation_status* out_status);
RADICLE_API radicle_status radicle_plugin_set_land_base_texture(radicle_plugin* plugin, radicle_form_key key,
                                                                uint8_t quadrant, radicle_form_key texture,
                                                                uint16_t layer,
                                                                radicle_land_mutation_status* out_status);
RADICLE_API radicle_status radicle_plugin_add_land_alpha_layer(radicle_plugin* plugin, radicle_form_key key,
                                                               uint8_t quadrant, radicle_form_key texture,
                                                               uint16_t layer, const float* alpha,
                                                               size_t count, size_t* out_index,
                                                               radicle_land_mutation_status* out_status);
RADICLE_API radicle_status radicle_plugin_remove_land_alpha_layer(radicle_plugin* plugin, radicle_form_key key,
                                                                  size_t index,
                                                                  radicle_land_mutation_status* out_status);

typedef enum radicle_heightmap_format {
  RADICLE_HEIGHTMAP_FORMAT_AUTO = 0,
  RADICLE_HEIGHTMAP_FORMAT_RAW = 1,
  RADICLE_HEIGHTMAP_FORMAT_PNG = 2
} radicle_heightmap_format;

/* A has_ flag of zero leaves that setting to its default, or to the settings file beside the image on import. */
typedef struct radicle_heightmap_options {
  int32_t has_min_x;
  int32_t min_x;
  int32_t has_min_y;
  int32_t min_y;
  int32_t has_max_x;
  int32_t max_x;
  int32_t has_max_y;
  int32_t max_y;
  int32_t has_offset;
  float offset;
  int32_t has_scale;
  float scale;
  int32_t format;
  uint32_t raw_width;
} radicle_heightmap_options;

/* Writes a 16-bit height image of the worldspace cells and a "<path>.heightmap.json" settings file beside it; a NULL options means the worldspace bounds and the format of the path extension. */
/* The range is all four of min and max or none; a range of no landscape cells, a bad range or an unknown format is INVALID_ARGUMENT and nothing is written. */
/* out_report_json is {worldspace, path, settingsPath, format, width, height, range, offset, scale, cellsWithLand, cellsWithoutLand, malformedCells, clippedSamples, lowest, highest}; free it with radicle_free_text. */
RADICLE_API radicle_status radicle_env_export_world_heightmap(const radicle_env* env,
                                                              radicle_form_key world,
                                                              const char* path,
                                                              const radicle_heightmap_options* options,
                                                              char** out_report_json);

/* Reads the image and plans the cells whose heights moved by more than half a step; a nonzero apply writes them into patch through the land height edit and a zero apply is a dry run. */
/* The offset must come from options or the settings file beside the image; a settings file naming another worldspace is refused, and a refused or dry-run import leaves patch unchanged. */
/* Cells the land edit refuses are listed under "skipped" and do not stop the others; out_report_json is {worldspace, plugin, path, format, usedSettingsFile, range, offset, scale, changedCells, unchangedCells, cellsWithoutLand, malformedCells, largestChange, cells, applied, editedCells, neighboursUpdated, skipped}, free it with radicle_free_text. */
RADICLE_API radicle_status radicle_plugin_import_world_heightmap(radicle_plugin* patch,
                                                                 const radicle_env* env,
                                                                 radicle_form_key world,
                                                                 const char* path,
                                                                 const radicle_heightmap_options* options,
                                                                 int32_t apply,
                                                                 char** out_report_json);

typedef enum radicle_cell_land_status {
  RADICLE_CELL_LAND_EDITED = 0,
  RADICLE_CELL_LAND_CELL_MISSING = 1,
  RADICLE_CELL_LAND_CELL_DELETED = 2,
  RADICLE_CELL_LAND_NOT_A_CELL = 3,
  RADICLE_CELL_LAND_LAND_MISSING = 4,
  RADICLE_CELL_LAND_MALFORMED = 5,
  RADICLE_CELL_LAND_INVALID_VALUE = 6,
  RADICLE_CELL_LAND_TEXTURE_INVALID = 7,
  RADICLE_CELL_LAND_TEXTURE_LIMIT = 8
} radicle_cell_land_status;

/* Copies the CELL and its winning LAND into the patch with their masters. out_status is meaningful only when it is not -1; any status but EDITED returns RADICLE_STATUS_INVALID_ARGUMENT and leaves the patch unchanged. */
/* heights is the 33 x 33 grid of absolute world heights; changed shared edges are also written into neighbour LANDs. */
RADICLE_API radicle_status radicle_plugin_set_cell_land_heights(radicle_plugin* patch,
                                                                const radicle_env* env,
                                                                radicle_form_key cell,
                                                                const float* heights,
                                                                size_t count,
                                                                int32_t* out_status);
/* NULL colors or NULL layers leaves that part unchanged; a non-NULL layers with layer_count 0 removes every texture layer. has_flags, flags and internal are ignored. */
RADICLE_API radicle_status radicle_plugin_set_cell_land_paint(radicle_plugin* patch,
                                                              const radicle_env* env,
                                                              radicle_form_key cell,
                                                              const radicle_land_paint* paint,
                                                              int32_t* out_status);

/* The CELL's LAND as the patch itself holds it, so unsaved and undone edits are visible. */
typedef struct radicle_patch_land {
  radicle_form_key land;
  radicle_land_heights heights;
  radicle_land_paint paint;
  radicle_land_blend blend;
  void* internal;
} radicle_patch_land;

/* RADICLE_STATUS_NOT_FOUND when the patch holds no LAND for the cell. Free with radicle_patch_land_free; the nested paint and blend are not freed on their own. */
RADICLE_API radicle_status radicle_plugin_cell_land(radicle_plugin* patch,
                                                    const radicle_env* env,
                                                    radicle_form_key cell,
                                                    radicle_patch_land** out_land);
RADICLE_API void radicle_patch_land_free(radicle_patch_land* land);

#ifdef __cplusplus
}
#endif
