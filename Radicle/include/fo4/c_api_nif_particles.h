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

#ifdef __cplusplus
}
#endif
