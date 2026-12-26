#pragma once

#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

RADICLE_API radicle_status radicle_plugin_create_placed_actor(radicle_plugin* plugin,
                                                              radicle_form_key cell,
                                                              radicle_form_key base,
                                                              const float position[3],
                                                              const float rotation[3],
                                                              int32_t persistent,
                                                              int32_t initially_disabled,
                                                              radicle_form_key* out_key);

/* Constraint: a NULL cell.plugin names the CELL by worldspace and grid_x/grid_y; has_scale 0 writes no XSCL. */
typedef struct radicle_place_asset_request {
  radicle_form_key base;
  radicle_form_key cell;
  radicle_form_key worldspace;
  int32_t grid_x;
  int32_t grid_y;
  float position[3];
  float rotation[3];
  int32_t has_scale;
  float scale;
  int32_t persistent;
} radicle_place_asset_request;

/* env is a disk snapshot read for the base and for a CELL owned by another plugin; a foreign CELL is copied into patch as an override first. */
/* A grid names a CELL in patch first, then in env; a refusal must leave patch unchanged. */
/* An unknown base or CELL must give NOT_FOUND; a base type that cannot be placed and a non-finite position, rotation or scale must give INVALID_ARGUMENT. */
RADICLE_API radicle_status radicle_plugin_place_asset(radicle_plugin* patch,
                                                      const radicle_env* env,
                                                      const radicle_place_asset_request* request,
                                                      radicle_form_key* out_key);

#ifdef __cplusplus
}
#endif