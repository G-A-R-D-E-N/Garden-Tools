#pragma once

#include "fo4/c_api.h"
#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct radicle_collision_names radicle_collision_names;

/* Constraint: layers come from winning COLL Index and Name, materials from winning MATT editor IDs hashed with the material CRC; the table copies them and does not keep env. */
RADICLE_API radicle_status radicle_collision_names_build(const radicle_env* env, radicle_collision_names** out_names);
RADICLE_API void radicle_collision_names_destroy(radicle_collision_names* names);

/* Invariant: an id with no name is OK with *out_name NULL; a name stays valid until radicle_collision_names_destroy. */
RADICLE_API radicle_status radicle_collision_names_layer(const radicle_collision_names* names,
                                                         uint32_t layer,
                                                         const char** out_name);
RADICLE_API radicle_status radicle_collision_names_material(const radicle_collision_names* names,
                                                            uint32_t material,
                                                            const char** out_name);
/* Invariant: index below the materials count yields that material's id (a CRC, not an index) and name in ascending id order; an index past the count is OK with *out_id 0 and *out_name NULL. */
RADICLE_API radicle_status radicle_collision_names_material_at(const radicle_collision_names* names,
                                                               size_t index,
                                                               uint32_t* out_id,
                                                               const char** out_name);
/* Invariant: *out_buoyancy is the winning MATT record's BNAM float (0.0 when absent or truncated) and *out_found is 1; an unknown material CRC is OK with *out_buoyancy 0.0 and *out_found 0. */
RADICLE_API radicle_status radicle_collision_names_material_buoyancy(const radicle_collision_names* names,
                                                                     uint32_t material,
                                                                     float* out_buoyancy,
                                                                     int32_t* out_found);
/* Invariant: *out_flags is the winning COLL record's GNAM u32 flags (bit 0: Trigger Volume, bit 1: Sensor, bit 2: Navmesh Obstacle; 0 when absent or truncated) and *out_found is 1; an unnamed or out-of-range layer is OK with 0 and *out_found 0. */
RADICLE_API radicle_status radicle_collision_names_layer_flags(const radicle_collision_names* names,
                                                               uint32_t layer,
                                                               uint32_t* out_flags,
                                                               int32_t* out_found);
/* Invariant: *out_flags is the winning MATT record's FNAM u32 flags (0 when absent or truncated) and *out_found is 1; an unknown material CRC is OK with 0 and *out_found 0. */
RADICLE_API radicle_status radicle_collision_names_material_flags(const radicle_collision_names* names,
                                                                  uint32_t material,
                                                                  uint32_t* out_flags,
                                                                  int32_t* out_found);
/* Invariant: *out_form_id is the winning MATT record's raw PNAM u32 form ID (0 when absent or truncated) and *out_found is 1; an unknown material CRC is OK with 0 and *out_found 0. */
RADICLE_API radicle_status radicle_collision_names_material_parent_form_id(const radicle_collision_names* names,
                                                                           uint32_t material,
                                                                           uint32_t* out_form_id,
                                                                           int32_t* out_found);
/* Invariant: *out_form_id is the winning MATT record's raw HNAM u32 form ID (0 when absent or truncated) and *out_found is 1; an unknown material CRC is OK with 0 and *out_found 0. */
RADICLE_API radicle_status radicle_collision_names_material_havok_impact_dataset_form_id(
    const radicle_collision_names* names,
    uint32_t material,
    uint32_t* out_form_id,
    int32_t* out_found);

/* Invariant: *out_flag is 1 when the layer's winning COLL\CollidesWith list is empty (absent or zero length) and no other named winning COLL lists that layer, 0 otherwise; a gap, an unnamed layer and an index past the table are OK with 0. The flag is data-defined: on Fallout4.esm only L_NAVCUT (49) is flagged, so it is not a set of layers a host designs as geometry-free. */
RADICLE_API radicle_status radicle_collision_names_layer_collides_with_nothing(const radicle_collision_names* names,
                                                                               uint32_t layer,
                                                                               int32_t* out_flag);

/* Invariant: *out_layers is the layer's winning COLL\CollidesWith list resolved to the indexes of the named winning COLL records, ascending and unique, with *out_count entries owned by the table until radicle_collision_names_destroy; a layer with an empty, absent or unreadable list, a gap, an unnamed layer and an index past the table are OK with *out_layers NULL and *out_count 0, and a list entry naming no named winning COLL record is dropped. The list is symmetric on Fallout4.esm, and it does not give the engine's frozen no-collide layers: only L_NAVCUT (49) has an empty list there. */
RADICLE_API radicle_status radicle_collision_names_layer_collides_with(const radicle_collision_names* names,
                                                                       uint32_t layer,
                                                                       const uint32_t** out_layers,
                                                                       size_t* out_count);

/* Invariant: layers is one past the highest named layer index, so layer ids below it may still be unnamed. */
RADICLE_API radicle_status radicle_collision_names_counts(const radicle_collision_names* names,
                                                          size_t* out_layers,
                                                          size_t* out_materials);

#ifdef __cplusplus
}
#endif
