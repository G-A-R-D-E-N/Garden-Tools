#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/nif/havok/hknp_packfile.hpp"
#include "fo4/nif/nif.hpp"

namespace fo4::nif {

inline constexpr std::string_view k_physics_system_type = "bhkPhysicsSystem";
inline constexpr std::string_view k_ragdoll_system_type = "bhkRagdollSystem";

inline bool is_collision_system_type(std::string_view type) {
  return type == k_physics_system_type || type == k_ragdoll_system_type;
}

struct CollisionOwner {
  std::int32_t owner{-1};
  std::uint16_t flags{0};
  std::int32_t system_ref{-1};
  std::uint32_t body_id{0};
  std::int32_t target{-1};
  std::int32_t target_node{-1};
};

struct CollisionBlob {
  std::uint32_t block{0};
  std::string type;
  std::vector<std::byte> bytes;
  std::int32_t owner{-1};
  std::uint16_t flags{0};
  std::int32_t system_ref{-1};
  std::uint32_t body_id{0};
  std::int32_t target{-1};
  std::int32_t target_node{-1};
  std::vector<CollisionOwner> owners;
};

struct CollisionObject {
  std::uint32_t block{0};
  std::int32_t target{-1};
  std::uint16_t flags{0};
  std::int32_t system{-1};
  std::uint32_t body_id{0};
};

std::vector<CollisionBlob> read_collision_blobs(const NifFile& nif);
CollisionObject read_collision_object(const NifFile& nif, std::uint32_t block);

}

namespace fo4::nif {

std::vector<std::byte> set_node_collision(const NifFile& nif, std::string_view node_name,
                                          std::span<const std::byte> packfile, std::uint32_t body_id);
std::vector<std::byte> remove_node_collision(const NifFile& nif, std::string_view node_name);
// Invariant: sets the Havok BSX flag only when the file has collision and lacks it.
std::vector<std::byte> ensure_havok_flag(std::vector<std::byte> bytes);
// Invariant: kind is box, hull or mesh, built from the visible non-marker shapes under the node in node space; mass 0 is static.
std::vector<std::byte> generate_node_collision(const NifFile& nif, std::string_view node_name, std::string_view kind,
                                               float mass_kg);
std::vector<std::byte> copy_cloth_extra_data(const NifFile& nif, std::string_view node_name, const NifFile& donor);
std::vector<std::byte> set_havok_flag(const NifFile& nif, bool enabled);

}

namespace fo4::nif {

inline constexpr std::uint32_t k_convex_shape_flags = 0x01000143U;

struct MeshHull {
  HknpShape shape;
  std::vector<std::uint16_t> face_indices;
  float nearest_face_distance_metres{0.0f};
  float volume_metres3{0.0f};
  std::size_t triangles_considered{0};
  std::size_t distinct_positions{0};
};

MeshHull build_convex_hull_from_mesh(std::span<const float> verts, std::span<const std::uint16_t> tris,
                                    std::uint32_t material_crc, float tolerance_nif_units = 1e-3f,
                                    float game_units_per_metre = k_hknp_game_units_per_metre);

std::vector<std::byte> encode_collision_payload(std::span<const float> verts, std::span<const std::uint16_t> tris,
                                               std::uint32_t material_crc, const HknpStaticBody& body,
                                               float tolerance_nif_units = 1e-3f,
                                               float game_units_per_metre = k_hknp_game_units_per_metre);

std::vector<std::byte> replace_collision_blob(const NifFile& nif, std::uint32_t block, std::span<const std::byte> payload);
}

namespace fo4::nif {

enum class CollisionIssue : std::uint8_t {
  dangling_object,
  system_without_object,
  body_out_of_range,
  layer_zero,
  bsx_mismatch,
  one_child_compound,
  unsupported_shape,
  unread_atom,
  undecodable_system,
};

struct CollisionFinding {
  CollisionIssue issue{CollisionIssue::dangling_object};
  std::uint32_t block{0};
};

std::vector<CollisionFinding> lint_collision(const NifFile& nif);

}

namespace fo4::nif {

struct PhysicsMeshInput {
  std::vector<float> positions;
  std::vector<std::uint16_t> indices;
};

std::vector<std::byte> build_physics_nif(std::string_view node_name, std::span<const PhysicsMeshInput> meshes);

}

namespace fo4::nif {

enum class PlainShapeKind : std::uint8_t { box = 1, sphere = 2, capsule = 3, convex_hull = 4, triangle_mesh = 5 };

inline constexpr float k_degenerate_capsule_metres = 1.0e-5f;

struct PlainShape {
  PlainShapeKind kind{PlainShapeKind::box};
  std::uint32_t system{0};
  std::uint32_t body{0};
  std::uint32_t material{0};
  std::uint32_t shape_flags{0};
  std::array<float, 3> origin{};
  std::array<float, 9> basis{1, 0, 0, 0, 1, 0, 0, 0, 1};
  std::array<float, 3> half_extents{};
  float radius{0.0f};
  std::array<float, 3> point_a{};
  std::array<float, 3> point_b{};
  float margin{0.0f};
  std::vector<float> points;
  std::vector<std::uint32_t> indices;
  std::vector<std::uint32_t> triangle_materials;
};

struct PlainCollisionTransform {
  std::array<float, 3> translation{};
  std::array<float, 9> rotation{1, 0, 0, 0, 1, 0, 0, 0, 1};
  float scale{1.0f};
};

struct PlainOwner {
  std::int32_t owner_block{-1};
  std::int32_t target_node{-1};
  std::uint16_t flags{0};
  PlainCollisionTransform transform;
};

struct PlainConstraint {
  std::uint32_t system{0};
  std::int32_t child_body{-1};
  std::int32_t parent_body{-1};
  std::string kind;
  bool breakable{false};
  float break_threshold{0.0f};
  bool has_frames{false};
  std::array<float, 3> pivot_a{};
  std::array<float, 3> pivot_b{};
  std::array<float, 9> rotation_a{};
  std::array<float, 9> rotation_b{};
  HknpAngularLimit twist;
  HknpAngularLimit cone;
  HknpAngularLimit plane;
  HknpAngularLimit hinge;
  float friction{0.0f};
  bool motor_enabled{false};
  HknpLinearLimit linear_limit;
  bool linear_motor_enabled{false};
  bool setup_stabilization{false};
  std::uint8_t ball_socket_method{1};
  std::uint16_t unread_atom{0};
};

struct PlainBone {
  std::uint32_t system{0};
  std::int32_t parent{-1};
  std::array<float, 3> translation{};
  float translation_w{0.0f};
  std::array<float, 4> rotation{0, 0, 0, 1};
  std::array<float, 3> scale{1, 1, 1};
  float scale_w{1.0f};
  bool lock_translation{false};
};

struct PlainBody {
  std::uint32_t system{0};
  std::uint32_t body{0};
  std::uint32_t packed_filter{0};
  std::uint32_t layer{0};
  std::uint8_t biped_part{0};
  bool no_collide_cc{false};
  std::uint16_t system_group{0};
  std::uint32_t flags{0};
  std::uint8_t quality{0};
  std::uint16_t material_slot{0};
  std::uint32_t material_flags{0};
  std::uint32_t resolved_material_crc{0};
  bool dynamic{false};
  std::uint8_t trigger_type{0};
  std::uint8_t trigger_manifold_tolerance{0};
  std::uint8_t friction_combine_policy{0};
  std::uint8_t restitution_combine_policy{0};
  float welding_tolerance{0.0f};
  float max_contact_impulse{0.0f};
  float fraction_of_clipped_impulse_to_apply{0.0f};
  std::uint8_t mass_changer_category{0};
  float mass_changer_heavy_object_factor{0.0f};
  float soft_contact_force_factor{0.0f};
  float soft_contact_damp_factor{0.0f};
  std::uint8_t soft_contact_separation_velocity{0};
  std::size_t surface_velocity_object{k_no_object};
  float disabling_collisions_between_cvx_cvx_dynamic_objects_distance{0.0f};
  bool has_mass{false};
  float mass{0.0f};
  bool has_center_of_mass{false};
  std::array<float, 3> center_of_mass{};
  bool has_inertia{false};
  float inverse_mass{0.0f};
  float inertia_mass{0.0f};
  float density{0.0f};
  std::array<float, 3> inverse_inertia{};
  std::array<float, 4> inertia_orientation{0, 0, 0, 1};
  std::uint16_t motion_properties_id{0};
  std::array<float, 3> origin{};
  std::array<float, 9> basis{1, 0, 0, 0, 1, 0, 0, 0, 1};
  std::size_t first_shape{0};
  std::size_t shape_count{0};
  std::uint32_t skipped_shapes{0};
  float friction{0.0f};
  float static_friction{0.0f};
  float restitution{0.0f};
  bool has_motion{false};
  float gravity_factor{0.0f};
  float linear_damping{0.0f};
  float angular_damping{0.0f};
  float max_linear_velocity{0.0f};
  float max_angular_velocity{0.0f};
  bool has_owner{false};
  std::int32_t owner_block{-1};
  std::int32_t owner_target_node{-1};
  PlainCollisionTransform owner_transform;
  std::vector<PlainOwner> owners;
};

struct PlainUnsupportedShape {
  std::uint32_t system{0};
  std::string class_name;
  std::size_t object{0};
};

struct PlainCollision {
  std::vector<PlainBody> bodies;
  std::vector<PlainShape> shapes;
  std::vector<PlainConstraint> constraints;
  std::vector<PlainBone> bones;
  std::vector<std::vector<std::int32_t>> bone_to_body;
  std::vector<PlainUnsupportedShape> unsupported_shapes;
  std::uint32_t skipped_shapes{0};
  std::uint32_t undecodable_systems{0};
};

void append_plain_collision(const HknpSystem& system, std::uint32_t system_index, PlainCollision& out);

PlainCollisionTransform plain_node_transform(const NifFile& nif, std::int32_t node);

void attach_collision_owners(PlainCollision& plain, const NifFile& nif, std::span<const CollisionBlob> blobs);

PlainCollision build_plain_collision(std::span<const CollisionBlob> blobs);

}
