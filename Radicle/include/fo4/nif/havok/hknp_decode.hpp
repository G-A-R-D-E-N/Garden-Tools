#pragma once

#include "fo4/nif/havok/hknp_packfile.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace fo4::nif {

using HknpVec3 = std::array<float, 3>;
using HknpVec4 = std::array<float, 4>;

inline constexpr std::size_t k_no_object = std::numeric_limits<std::size_t>::max();

enum class HknpShapeKind : std::uint8_t { convex, sphere, capsule, scaled_convex, compound, compressed_mesh };

struct HknpMassProperties {
  HknpVec3 center{};
  HknpVec3 inertia_raw{};
  float volume{0.0f};
  float mass{0.0f};
  std::uint64_t packed_orientation{0};
};

struct HknpInstance {
  std::array<HknpVec3, 3> rotation_rows{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
  HknpVec3 translation{};
  HknpVec3 scale{1, 1, 1};
  std::size_t child_object{k_no_object};
  int shape{-1};
};

struct HknpMeshTriangle {
  std::array<std::uint32_t, 4> indices{};
  bool quad{false};
  std::uint32_t material_crc{0};
};

struct HknpShape {
  HknpShapeKind kind{HknpShapeKind::convex};
  std::string class_name;
  std::size_t object{0};
  std::uint32_t shape_flags{0};
  float convex_radius{0.0f};
  std::uint32_t material_crc{0};
  std::vector<HknpVec3> vertices;
  std::vector<HknpVec4> planes;
  std::vector<std::vector<std::uint8_t>> faces;
  std::vector<std::uint8_t> face_min_half_angles;
  HknpVec3 point_a{};
  HknpVec3 point_b{};
  float radius{0.0f};
  HknpVec3 scale{1, 1, 1};
  HknpVec3 translation{};
  int child{-1};
  std::vector<HknpInstance> instances;
  bool has_mass_properties{false};
  HknpMassProperties mass_properties{};
  std::vector<HknpVec3> mesh_vertices;
  std::vector<HknpMeshTriangle> mesh_triangles;
  std::vector<std::uint32_t> mesh_material_table;
  std::vector<std::uint32_t> mesh_section_counts;
  std::size_t data_object{k_no_object};
  HknpVec3 aabb_min{};
  HknpVec3 aabb_max{};
  std::size_t raw_header_offset{0};
  std::size_t raw_header_size{0};
};

struct HknpBody {
  std::size_t cinfo_offset{0};
  std::size_t shape_object{k_no_object};
  int shape{-1};
  std::uint32_t packed_filter{0};
  std::uint32_t flags{0};
  std::uint32_t motion_index{0};
  bool dynamic{false};
  HknpVec3 position{};
  float position_w{0.0f};
  HknpVec4 orientation{{0, 0, 0, 1}};
  float friction{0.0f};
  float restitution{0.0f};
  float static_friction{0.0f};
  std::uint32_t material_flags{0};
  std::uint8_t trigger_type{0};
  std::uint8_t quality{0};
  std::uint16_t material_slot{0};
  std::uint32_t resolved_material_crc{0};
};

struct HknpDynMotion {
  float gravity_factor{0.0f};
  float max_linear_velocity{0.0f};
  float max_angular_velocity{0.0f};
  float linear_damping{0.0f};
  float angular_damping{0.0f};
};

struct HknpDynInertia {
  float inverse_mass{0.0f};
  float mass{0.0f};
  float density{0.0f};
  HknpVec3 inverse_inertia{};
  float inverse_inertia_w{1.0f};
  HknpVec3 center{};
  float center_w{0.0f};
  HknpVec4 orientation{{0, 0, 0, 1}};
  std::uint16_t motion_properties_id{0};
};

struct HknpAngularLimit {
  bool present{false};
  float min{0.0f};
  float max{0.0f};
  float tau{1.0f};
};

struct HknpLinearLimit {
  bool present{false};
  float min{0.0f};
  float max{0.0f};
  float tau{0.0f};
};

struct HknpConstraint {
  int child_body{-1};
  int parent_body{-1};
  std::size_t object{k_no_object};
  std::size_t binding_object{k_no_object};
  std::string kind;
  bool breakable{false};
  float break_threshold{0.0f};
  bool has_frames{false};
  std::array<HknpVec3, 3> rotation_a{};
  std::array<HknpVec3, 3> rotation_b{};
  HknpVec3 pivot_a{};
  HknpVec3 pivot_b{};
  std::array<HknpVec4, 4> frame_a{};
  std::array<HknpVec4, 4> frame_b{};
  HknpAngularLimit twist;
  HknpAngularLimit cone;
  HknpAngularLimit plane;
  HknpAngularLimit hinge;
  float friction{0.0f};
  bool motor_enabled{false};
  std::vector<std::uint16_t> atom_types;
  HknpVec4 translation_a{};
  HknpVec4 translation_b{};
  HknpLinearLimit linear_limit;
  bool linear_motor_enabled{false};
  bool setup_stabilization{false};
  std::uint8_t ball_socket_method{1};
  std::uint16_t unread_atom{0};
};

struct HknpBone {
  int parent{-1};
  HknpVec3 translation{};
  float translation_w{0.0f};
  HknpVec4 rotation{{0, 0, 0, 1}};
  HknpVec3 scale{1, 1, 1};
  float scale_w{1.0f};
  bool lock_translation{false};
};

struct HknpUnsupportedShape {
  std::string class_name;
  std::size_t object{0};
};

struct HknpSystem {
  HknpPackfile packfile;
  std::string root_class;
  std::vector<HknpShape> shapes;
  std::vector<HknpBody> bodies;
  std::vector<HknpDynMotion> motions;
  std::vector<HknpDynInertia> inertias;
  std::vector<HknpConstraint> constraints;
  std::vector<HknpBone> bones;
  std::vector<std::size_t> referenced_objects;
  std::vector<std::int32_t> bone_to_body;
  std::size_t skeleton_object{k_no_object};
  std::vector<HknpUnsupportedShape> unsupported;
};

HknpSystem decode_hknp_system(HknpPackfile pack);

}
