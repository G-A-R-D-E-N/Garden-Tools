#pragma once

#include "fo4/c_api.h"
#include "fo4/c_api_nif.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct radicle_collision_plain radicle_collision_plain;

typedef enum radicle_collision_shape_kind {
  RADICLE_COLLISION_SHAPE_BOX = 1,
  RADICLE_COLLISION_SHAPE_SPHERE = 2,
  RADICLE_COLLISION_SHAPE_CAPSULE = 3,
  RADICLE_COLLISION_SHAPE_CONVEX_HULL = 4,
  RADICLE_COLLISION_SHAPE_TRIANGLE_MESH = 5
} radicle_collision_shape_kind;

/* Invariant: positions are engine axes (Havok x, y, z become x, z, -y) in metres; basis is row-major. */
typedef struct radicle_collision_plain_body {
  uint32_t collision_index;
  uint32_t body;
  uint32_t layer;
  uint8_t dynamic;
  uint8_t trigger_type;
  uint8_t has_mass;
  float mass;
  uint8_t has_center_of_mass;
  float center_of_mass[3];
  float origin[3];
  float basis[9];
  size_t first_shape;
  size_t shape_count;
  uint32_t skipped_shapes;
} radicle_collision_plain_body;

/* Constraint: origin and basis place the shape in its body's frame; a sphere's centre is already in origin (from point_a), so a host must not add the body origin to it again; box half_extents run along the basis columns; radius of a sphere or capsule is the whole rounding. */
typedef struct radicle_collision_plain_shape {
  uint32_t collision_index;
  uint32_t body;
  uint32_t kind;
  uint32_t material;
  float origin[3];
  float basis[9];
  float half_extents[3];
  float radius;
  float point_a[3];
  float point_b[3];
  float margin;
  size_t point_count;
  size_t triangle_count;
} radicle_collision_plain_shape;

/* Requires a radicle_nif; a system that does not decode is counted, not fatal. system is the index of radicle_nif_collision_*, body the Body ID of radicle_nif_collision_body_id. */
RADICLE_API radicle_status radicle_nif_collision_plain(const radicle_nif* nif, radicle_collision_plain** out_plain);
RADICLE_API void radicle_collision_plain_destroy(radicle_collision_plain* plain);

RADICLE_API radicle_status radicle_collision_plain_body_count(const radicle_collision_plain* plain, size_t* out_count);
RADICLE_API radicle_status radicle_collision_plain_read_body(const radicle_collision_plain* plain,
                                                             size_t index,
                                                             radicle_collision_plain_body* out_body);
RADICLE_API radicle_status radicle_collision_plain_shape_count(const radicle_collision_plain* plain, size_t* out_count);
RADICLE_API radicle_status radicle_collision_plain_read_shape(const radicle_collision_plain* plain,
                                                              size_t index,
                                                              radicle_collision_plain_shape* out_shape);
/* Invariant: a hull or mesh answers 3 * point_count floats; every other kind answers none. Release with radicle_free_floats. */
RADICLE_API radicle_status radicle_collision_plain_shape_points(const radicle_collision_plain* plain,
                                                                size_t index,
                                                                float** out_values,
                                                                size_t* out_count);
/* Invariant: a mesh answers 3 * triangle_count corners; every other kind answers none. Release with radicle_free_node_refs. */
RADICLE_API radicle_status radicle_collision_plain_shape_indices(const radicle_collision_plain* plain,
                                                                 size_t index,
                                                                 uint32_t** out_values,
                                                                 size_t* out_count);
/* Invariant: a mesh answers one material per triangle; every other kind answers none. Release with radicle_free_node_refs. */
RADICLE_API radicle_status radicle_collision_plain_shape_triangle_materials(const radicle_collision_plain* plain,
                                                                            size_t index,
                                                                            uint32_t** out_values,
                                                                            size_t* out_count);
/* Invariant: the first bhkNPCollisionObject (block order) naming the body's system and Body ID; out_owner_block is its block, or -1 with identity outputs when none names the body (the body is still listed). out_target_node is the owner's target node index (-1 for a target that is not a node), the transform is radicle_nif_collision_owner_transform of that node: engine axes, metres, column-vector row-major rotation, scale separate. */
RADICLE_API radicle_status radicle_collision_plain_body_owner(const radicle_collision_plain* plain,
                                                              size_t index,
                                                              int32_t* out_owner_block,
                                                              int32_t* out_target_node,
                                                              float* out_translation,
                                                              float* out_rotation,
                                                              float* out_scale);
/* Constraint: skipped counts shapes the plain kinds cannot hold; undecodable counts systems that did not decode. */
RADICLE_API radicle_status radicle_collision_plain_counts(const radicle_collision_plain* plain,
                                                          uint32_t* out_skipped_shapes,
                                                          uint32_t* out_undecodable_systems);

typedef struct radicle_cloth radicle_cloth;
typedef struct radicle_cloth_profile radicle_cloth_profile;

typedef struct radicle_cloth_summary {
  size_t collidable_count;
  size_t capsule_count;
  size_t tapered_capsule_count;
  size_t bone_count;
  size_t sim_mesh_count;
  size_t buffer_count;
} radicle_cloth_summary;

/* Invariant: shape_object is -1 when the collidable has no linked shape; transform is 4 rows of 4 floats. */
typedef struct radicle_cloth_collidable_info {
  size_t object;
  float transform[16];
  float pinch_detection_radius;
  int64_t shape_object;
} radicle_cloth_collidable_info;

typedef struct radicle_cloth_capsule_info {
  size_t object;
  float start[3];
  float end[3];
  float dir[3];
  float radius;
  float cap_len_sqr_inv;
} radicle_cloth_capsule_info;

typedef struct radicle_cloth_tapered_capsule_info {
  size_t object;
  float small_radius;
  float big_radius;
  float length;
  float depth;
} radicle_cloth_tapered_capsule_info;

typedef struct radicle_cloth_sim_mesh_info {
  size_t object;
  float gravity[3];
  float global_damping_per_second;
  float collision_tolerance;
  uint32_t sub_steps;
  int32_t pinch_detection_enabled;
  int32_t landscape_collision_enabled;
  int32_t transfer_motion_enabled;
  uint32_t particle_count;
  size_t fixed_particle_count;
  size_t triangle_index_count;
  float total_mass;
  uint32_t max_collision_pairs;
  float max_particle_radius;
  int32_t do_normals;
} radicle_cloth_sim_mesh_info;

typedef struct radicle_cloth_buffer_info {
  size_t object;
  int32_t type;
  int32_t sub_type;
  uint32_t num_vertices;
  uint32_t num_triangles;
} radicle_cloth_buffer_info;

typedef struct radicle_cloth_profile_bone_info {
  double scale_x;
  double scale_y;
  double scale_z;
} radicle_cloth_profile_bone_info;

RADICLE_API radicle_status radicle_nif_cloth_block_count(const radicle_nif* nif, size_t* out_count);
RADICLE_API radicle_status radicle_nif_cloth_block_at(const radicle_nif* nif, size_t index, uint32_t* out_block);

RADICLE_API radicle_status radicle_cloth_read_packfile(const uint8_t* bytes,
                                                       size_t size,
                                                       radicle_cloth** out_cloth);
RADICLE_API radicle_status radicle_cloth_read_from_nif(const radicle_nif* nif,
                                                       uint32_t block,
                                                       radicle_cloth** out_cloth);
RADICLE_API void radicle_cloth_destroy(radicle_cloth* cloth);

RADICLE_API radicle_status radicle_cloth_read_summary(const radicle_cloth* cloth,
                                                      radicle_cloth_summary* out_summary);
RADICLE_API radicle_status radicle_cloth_collidable_read(const radicle_cloth* cloth,
                                                         size_t index,
                                                         radicle_cloth_collidable_info* out_info);
RADICLE_API radicle_status radicle_cloth_collidable_name(const radicle_cloth* cloth,
                                                         size_t index,
                                                         uint8_t** out_bytes,
                                                         size_t* out_size);
RADICLE_API radicle_status radicle_cloth_capsule_read(const radicle_cloth* cloth,
                                                      size_t index,
                                                      radicle_cloth_capsule_info* out_info);
RADICLE_API radicle_status radicle_cloth_tapered_capsule_read(const radicle_cloth* cloth,
                                                              size_t index,
                                                              radicle_cloth_tapered_capsule_info* out_info);
RADICLE_API radicle_status radicle_cloth_bone_name(const radicle_cloth* cloth,
                                                   size_t index,
                                                   uint8_t** out_bytes,
                                                   size_t* out_size);
RADICLE_API radicle_status radicle_cloth_sim_mesh_read(const radicle_cloth* cloth,
                                                       size_t index,
                                                       radicle_cloth_sim_mesh_info* out_info);
RADICLE_API radicle_status radicle_cloth_sim_mesh_name(const radicle_cloth* cloth,
                                                       size_t index,
                                                       uint8_t** out_bytes,
                                                       size_t* out_size);
/* Requires radicle_free_triangles for non-empty out_values. */
RADICLE_API radicle_status radicle_cloth_sim_mesh_fixed_particles(const radicle_cloth* cloth,
                                                                  size_t index,
                                                                  uint16_t** out_values,
                                                                  size_t* out_count);
RADICLE_API radicle_status radicle_cloth_sim_mesh_triangle_indices(const radicle_cloth* cloth,
                                                                   size_t index,
                                                                   uint16_t** out_values,
                                                                   size_t* out_count);
RADICLE_API radicle_status radicle_cloth_buffer_read(const radicle_cloth* cloth,
                                                     size_t index,
                                                     radicle_cloth_buffer_info* out_info);
RADICLE_API radicle_status radicle_cloth_buffer_name(const radicle_cloth* cloth,
                                                     size_t index,
                                                     uint8_t** out_bytes,
                                                     size_t* out_size);
RADICLE_API radicle_status radicle_cloth_buffer_class_name(const radicle_cloth* cloth,
                                                           size_t index,
                                                           uint8_t** out_bytes,
                                                           size_t* out_size);

RADICLE_API radicle_status radicle_cloth_profile_path(const char* outfit_nif,
                                                      uint8_t** out_bytes,
                                                      size_t* out_size);
RADICLE_API radicle_status radicle_cloth_profile_parse(const char* json,
                                                       radicle_cloth_profile** out_profile);
RADICLE_API void radicle_cloth_profile_destroy(radicle_cloth_profile* profile);
RADICLE_API radicle_status radicle_cloth_profile_bone_count(const radicle_cloth_profile* profile,
                                                            size_t* out_count);
RADICLE_API radicle_status radicle_cloth_profile_bone_read(const radicle_cloth_profile* profile,
                                                           size_t index,
                                                           radicle_cloth_profile_bone_info* out_info);
RADICLE_API radicle_status radicle_cloth_profile_bone_name(const radicle_cloth_profile* profile,
                                                           size_t index,
                                                           uint8_t** out_bytes,
                                                           size_t* out_size);
RADICLE_API radicle_status radicle_cloth_profile_serialize(const radicle_cloth_profile* profile,
                                                           uint8_t** out_bytes,
                                                           size_t* out_size);

#ifdef __cplusplus
}
#endif
