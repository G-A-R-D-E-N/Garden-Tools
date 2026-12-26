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

/* Invariant: friction, static_friction and restitution are the raw Havok material values; damping is per second as stored; the motion fields are zero unless has_motion is 1, which only a dynamic body with a decoded motion has. */
typedef struct radicle_collision_plain_physics {
  float friction;
  float static_friction;
  float restitution;
  uint8_t has_motion;
  float gravity_factor;
  float linear_damping;
  float angular_damping;
  float max_linear_velocity;
  float max_angular_velocity;
} radicle_collision_plain_physics;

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
RADICLE_API radicle_status radicle_collision_plain_body_physics(const radicle_collision_plain* plain,
                                                                size_t index,
                                                                radicle_collision_plain_physics* out_physics);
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

/* Invariant: raw Havok body metadata and decoded packed_filter bits; layer is the low 7 bits (0..127). */
typedef struct radicle_collision_plain_body_details {
  uint32_t packed_filter;
  uint32_t layer;
  uint8_t biped_part;
  uint8_t no_collide_cc;
  uint16_t system_group;
  uint32_t flags;
  uint8_t quality;
  uint16_t material_slot;
  uint32_t material_flags;
  uint32_t resolved_material_crc;
} radicle_collision_plain_body_details;

/* Invariant: raw Havok dynamic inertia fields as stored in the packfile; values are zero unless has_inertia is 1. */
typedef struct radicle_collision_plain_inertia {
  uint8_t has_inertia;
  float inverse_mass;
  float mass;
  float density;
  float inverse_inertia[3];
  float inertia_orientation[4];
  uint16_t motion_properties_id;
} radicle_collision_plain_inertia;

/* Invariant: one matching bhkNPCollisionObject naming a body's system and Body ID; transform is engine axes, metres, column-vector row-major rotation, scale separate. */
typedef struct radicle_collision_plain_owner_info {
  int32_t owner_block;
  int32_t target_node;
  uint16_t flags;
  float translation[3];
  float rotation[9];
  float scale;
} radicle_collision_plain_owner_info;

typedef struct radicle_collision_plain_angular_limit {
  uint8_t present;
  float min;
  float max;
  float tau;
} radicle_collision_plain_angular_limit;

typedef struct radicle_collision_plain_linear_limit {
  uint8_t present;
  float min;
  float max;
  float tau;
} radicle_collision_plain_linear_limit;

/* Invariant: raw Havok constraint fields as decoded from the system packfile; rotations are row-major. */
typedef struct radicle_collision_plain_constraint {
  uint32_t collision_index;
  int32_t child_body;
  int32_t parent_body;
  uint8_t breakable;
  float break_threshold;
  uint8_t has_frames;
  float pivot_a[3];
  float pivot_b[3];
  float rotation_a[9];
  float rotation_b[9];
  radicle_collision_plain_angular_limit twist;
  radicle_collision_plain_angular_limit cone;
  radicle_collision_plain_angular_limit plane;
  radicle_collision_plain_angular_limit hinge;
  float friction;
  uint8_t motor_enabled;
  radicle_collision_plain_linear_limit linear_limit;
  uint8_t linear_motor_enabled;
  uint8_t setup_stabilization;
  uint8_t ball_socket_method;
  uint16_t unread_atom;
} radicle_collision_plain_constraint;

/* Invariant: raw Havok skeleton bone fields as decoded from the system packfile. */
typedef struct radicle_collision_plain_bone {
  uint32_t collision_index;
  int32_t parent;
  float translation[3];
  float translation_w;
  float rotation[4];
  float scale[3];
  float scale_w;
  uint8_t lock_translation;
} radicle_collision_plain_bone;

RADICLE_API radicle_status radicle_collision_plain_body_details_read(const radicle_collision_plain* plain,
                                                                     size_t index,
                                                                     radicle_collision_plain_body_details* out_details);
RADICLE_API radicle_status radicle_collision_plain_body_inertia(const radicle_collision_plain* plain,
                                                                size_t index,
                                                                radicle_collision_plain_inertia* out_inertia);
RADICLE_API radicle_status radicle_collision_plain_body_owner_count(const radicle_collision_plain* plain,
                                                                    size_t index,
                                                                    size_t* out_count);
RADICLE_API radicle_status radicle_collision_plain_body_owner_read(const radicle_collision_plain* plain,
                                                                   size_t body_index,
                                                                   size_t owner_index,
                                                                   radicle_collision_plain_owner_info* out_owner);
RADICLE_API radicle_status radicle_collision_plain_constraint_count(const radicle_collision_plain* plain,
                                                                    size_t* out_count);
RADICLE_API radicle_status radicle_collision_plain_read_constraint(const radicle_collision_plain* plain,
                                                                   size_t index,
                                                                   radicle_collision_plain_constraint* out_constraint);
/* Invariant: UTF-8 constraint class name without trailing NUL; release with radicle_free_bytes. */
RADICLE_API radicle_status radicle_collision_plain_constraint_kind(const radicle_collision_plain* plain,
                                                                   size_t index,
                                                                   uint8_t** out_bytes,
                                                                   size_t* out_size);
RADICLE_API radicle_status radicle_collision_plain_bone_count(const radicle_collision_plain* plain,
                                                              size_t* out_count);
RADICLE_API radicle_status radicle_collision_plain_read_bone(const radicle_collision_plain* plain,
                                                             size_t index,
                                                             radicle_collision_plain_bone* out_bone);
/* Invariant: raw Havok hknpMaterial fields not present in radicle_collision_plain_physics or body_details; surface_velocity_object is -1 when absent. */
typedef struct radicle_collision_plain_material {
  uint8_t trigger_manifold_tolerance;
  uint8_t friction_combine_policy;
  uint8_t restitution_combine_policy;
  float welding_tolerance;
  float max_contact_impulse;
  float fraction_of_clipped_impulse_to_apply;
  uint8_t mass_changer_category;
  float mass_changer_heavy_object_factor;
  float soft_contact_force_factor;
  float soft_contact_damp_factor;
  uint8_t soft_contact_separation_velocity;
  int64_t surface_velocity_object;
  float disabling_collisions_between_cvx_cvx_dynamic_objects_distance;
} radicle_collision_plain_material;

RADICLE_API radicle_status radicle_collision_plain_body_material(const radicle_collision_plain* plain,
                                                                 size_t index,
                                                                 radicle_collision_plain_material* out_material);
RADICLE_API radicle_status radicle_collision_plain_shape_flags(const radicle_collision_plain* plain,
                                                               size_t index,
                                                               uint32_t* out_flags);
RADICLE_API radicle_status radicle_collision_plain_unsupported_shape_count(const radicle_collision_plain* plain,
                                                                           size_t* out_count);
/* Invariant: UTF-8 class name without trailing NUL; release with radicle_free_bytes. */
RADICLE_API radicle_status radicle_collision_plain_unsupported_shape_at(const radicle_collision_plain* plain,
                                                                        size_t index,
                                                                        uint32_t* out_collision_index,
                                                                        size_t* out_object,
                                                                        uint8_t** out_class_bytes,
                                                                        size_t* out_class_size);

RADICLE_API radicle_status radicle_collision_plain_system_bone_to_body_count(const radicle_collision_plain* plain,
                                                                             uint32_t collision_index,
                                                                             size_t* out_count);
RADICLE_API radicle_status radicle_collision_plain_system_bone_to_body_at(const radicle_collision_plain* plain,
                                                                          uint32_t collision_index,
                                                                          size_t index,
                                                                          int32_t* out_body);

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
/* Invariant: cloth_index counts BSClothExtraData blocks in block order; ops_json is {"ops":[...]} applied in order, all or nothing. Release results with radicle_free_bytes. describe answers JSON of the edited cloth, edit answers the whole NIF. */
RADICLE_API radicle_status radicle_nif_cloth_describe(const radicle_nif* nif,
                                                      size_t cloth_index,
                                                      const char* ops_json,
                                                      uint8_t** out_bytes,
                                                      size_t* out_size);
RADICLE_API radicle_status radicle_nif_cloth_edit(const radicle_nif* nif,
                                                  size_t cloth_index,
                                                  const char* ops_json,
                                                  uint8_t** out_bytes,
                                                  size_t* out_size);
/* Constraint: copies the donor's cloth blocks onto a NIF without cloth that has the same cloth bone nodes; answers the NIF. */
RADICLE_API radicle_status radicle_nif_cloth_attach(const radicle_nif* nif,
                                                    const radicle_nif* donor,
                                                    uint8_t** out_bytes,
                                                    size_t* out_size);
/* Constraint: builds new cloth on the NIF from mesh's simulation shape and donor's cloth settings; options_json is {"pinFraction":f} plus optional meshBlock, renderBlocks, anchor, maxDistance; answers the NIF. */
RADICLE_API radicle_status radicle_nif_cloth_generate(const radicle_nif* nif,
                                                      const radicle_nif* donor,
                                                      const radicle_nif* mesh,
                                                      const char* options_json,
                                                      uint8_t** out_bytes,
                                                      size_t* out_size);
/* Constraint: an approximate offline preview of the edited cloth, not the game solver; answers JSON frames. */
RADICLE_API radicle_status radicle_nif_cloth_simulate(const radicle_nif* nif,
                                                      size_t cloth_index,
                                                      const char* ops_json,
                                                      const char* options_json,
                                                      uint8_t** out_bytes,
                                                      size_t* out_size);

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
