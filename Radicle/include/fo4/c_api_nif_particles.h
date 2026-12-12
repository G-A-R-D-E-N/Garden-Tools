#pragma once

#include "fo4/c_api.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct radicle_nif_particles radicle_nif_particles;

/* Invariant: strings and fields stay valid until radicle_nif_particles_destroy; missing names are empty. */
typedef struct radicle_nif_particle_block {
  uint32_t block;
  const char* type;
  const char* name;
  const char* text;
  size_t field_count;
} radicle_nif_particle_block;

/* Invariant: values holds count doubles; refs use -1 for none, bools 0/1, vectors/matrices flatten in file order. */
typedef struct radicle_nif_particle_field {
  const char* name;
  const double* values;
  size_t count;
} radicle_nif_particle_field;

/* Constraint: refuses malformed particle blocks; non-particle blocks are skipped and indices preserve NIF order. */
RADICLE_API radicle_status radicle_nif_particles_read(const uint8_t* bytes, size_t size,
                                                      radicle_nif_particles** out_particles);
RADICLE_API void radicle_nif_particles_destroy(radicle_nif_particles* particles);
RADICLE_API radicle_status radicle_nif_particles_count(const radicle_nif_particles* particles, size_t* out_count);
RADICLE_API radicle_status radicle_nif_particles_block(const radicle_nif_particles* particles, size_t index,
                                                       radicle_nif_particle_block* out_block);
RADICLE_API radicle_status radicle_nif_particles_field(const radicle_nif_particles* particles, size_t index,
                                                       size_t field_index, radicle_nif_particle_field* out_field);

typedef enum radicle_nif_particle_emitter_kind {
  RADICLE_NIF_EMITTER_BOX = 0,
  RADICLE_NIF_EMITTER_CYLINDER = 1,
  RADICLE_NIF_EMITTER_SPHERE = 2,
  RADICLE_NIF_EMITTER_MESH = 3
} radicle_nif_particle_emitter_kind;

/* Invariant: name stays valid until radicle_nif_particles_destroy; emitter_object is -1 when unused or absent. */
typedef struct radicle_nif_particle_emitter_info {
  radicle_nif_particle_emitter_kind kind;
  uint32_t block;
  const char* name;
  uint32_t order;
  int32_t target;
  int32_t active;
  float speed;
  float speed_variation;
  float declination;
  float declination_variation;
  float planar_angle;
  float planar_angle_variation;
  float initial_color[4];
  float initial_radius;
  float radius_variation;
  float life_span;
  float life_span_variation;
  int32_t emitter_object;
  float width;
  float height;
  float depth;
  float radius;
  uint32_t initial_velocity_type;
  uint32_t emission_type;
  float emission_axis[3];
  size_t emitter_mesh_count;
} radicle_nif_particle_emitter_info;

RADICLE_API radicle_status radicle_nif_particles_emitter_count(const radicle_nif_particles* particles,
                                                               size_t* out_count);
RADICLE_API radicle_status radicle_nif_particles_emitter(const radicle_nif_particles* particles, size_t emitter_index,
                                                         radicle_nif_particle_emitter_info* out_info);
RADICLE_API radicle_status radicle_nif_particles_emitter_mesh(const radicle_nif_particles* particles,
                                                              size_t emitter_index, size_t mesh_index,
                                                              int32_t* out_block);

#ifdef __cplusplus
}
#endif
