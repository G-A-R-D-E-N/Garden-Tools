#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::nif {

struct HavokLayerRow {
  std::uint32_t index{0};
  std::string name;
};

std::uint32_t havok_material_crc(std::string_view name);

std::vector<std::string> build_havok_layer_names(std::span<const HavokLayerRow> rows);

}

namespace fo4::nif {

struct HknpLocalFixup {
  std::uint32_t source{0};
  std::uint32_t target{0};
};

struct HknpGlobalFixup {
  std::uint32_t source{0};
  std::uint32_t object{0};
};

struct HknpPackObject {
  std::string class_name;
  std::vector<std::byte> bytes;
  std::vector<HknpLocalFixup> local;
  std::vector<HknpGlobalFixup> global;
};

struct HknpClassName {
  std::uint32_t hash{0};
  std::string name;
};

struct HknpPackfile {
  std::vector<HknpClassName> classes;
  std::vector<HknpPackObject> objects;
  std::uint32_t global_fixup_bytes{0};
  std::vector<std::byte> header_tail;
};

HknpPackfile read_hknp_packfile(std::span<const std::byte> bytes);

std::vector<std::byte> write_hknp_packfile(const HknpPackfile& pack);

}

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

namespace fo4::nif {

struct HclCollidable {
  std::size_t object{k_no_object};
  std::string name;
  std::array<HknpVec4, 4> transform{};
  float pinch_detection_radius{0.0f};
  std::size_t shape_object{k_no_object};
};

struct HclCapsuleShape {
  std::size_t object{k_no_object};
  HknpVec3 start{};
  HknpVec3 end{};
  HknpVec3 dir{};
  float radius{0.0f};
  float cap_len_sqr_inv{0.0f};
};

struct HclTaperedCapsuleShape {
  std::size_t object{k_no_object};
  float small_radius{0.0f};
  float big_radius{0.0f};
  float length{0.0f};
  float depth{0.0f};
};

struct HclSimClothMeta {
  std::size_t object{k_no_object};
  std::string name;
  HknpVec3 gravity{};
  float global_damping_per_second{0.0f};
  float collision_tolerance{0.0f};
  std::uint32_t sub_steps{0};
  bool pinch_detection_enabled{false};
  bool landscape_collision_enabled{false};
  bool transfer_motion_enabled{false};
  std::uint32_t particle_count{0};
  float total_mass{0.0f};
  std::uint32_t max_collision_pairs{0};
  float max_particle_radius{0.0f};
  bool do_normals{false};
  std::vector<std::uint16_t> fixed_particles;
  std::vector<std::uint16_t> triangle_indices;
};

struct HclBufferMeta {
  std::size_t object{k_no_object};
  std::string class_name;
  std::string name;
  std::int32_t type{0};
  std::int32_t sub_type{0};
  std::uint32_t num_vertices{0};
  std::uint32_t num_triangles{0};
};

struct HclCloth {
  std::vector<HclCollidable> collidables;
  std::vector<HclCapsuleShape> capsules;
  std::vector<HclTaperedCapsuleShape> tapered_capsules;
  std::vector<std::string> bone_names;
  std::vector<HclSimClothMeta> sim_cloths;
  std::vector<HclBufferMeta> buffers;
};

HclCloth decode_hcl_cloth(const HknpPackfile& pack);

}

namespace fo4::nif {

inline constexpr float k_hknp_game_units_per_metre = 69.99125f;

struct HknpStaticBody {
  HknpVec3 position{};
  HknpVec4 orientation{{0, 0, 0, 1}};
  std::uint32_t packed_filter{1};
};

HknpShape make_hknp_box(const HknpVec3& center, const HknpVec3& half_extents, std::uint32_t material_crc);

HknpPackfile author_hknp_static_body(const HknpShape& shape, const HknpStaticBody& body);

struct HknpCompoundChild {
  HknpShape shape;
  HknpInstance placement;
};

HknpPackfile author_hknp_compound_body(const std::vector<HknpCompoundChild>& children, const HknpStaticBody& body);

struct HknpSystemBody {
  HknpShape shape;
  std::vector<HknpCompoundChild> children;
  HknpVec3 position{};
  HknpVec4 orientation{{0, 0, 0, 1}};
  std::uint32_t packed_filter{1};
  float mass{0.0f};
  HknpMassProperties mass_properties{};
  HknpVec4 inertia_orientation{{0, 0, 0, 1}};
};

std::size_t hknp_section_count(const HknpShape& shape);

HknpPackfile author_hknp_system(const std::vector<HknpSystemBody>& bodies);

}

namespace fo4::nif {

struct HknpPositionMotor {
  float tau{0.8f};
  float damping{1.0f};
  float proportional_recovery_velocity{5.0f};
  float constant_recovery_velocity{0.2f};
};

std::vector<std::byte> encode_ragdoll_constraint(const HknpConstraint& constraint);
std::vector<std::byte> encode_limited_hinge_constraint(const HknpConstraint& constraint);
std::vector<std::byte> encode_ball_and_socket_constraint(const HknpConstraint& constraint);
std::vector<std::byte> encode_prismatic_constraint(const HknpConstraint& constraint);
std::vector<std::byte> encode_breakable_constraint(const HknpConstraint& constraint);
std::vector<std::byte> encode_position_motor(const HknpPositionMotor& motor);

}

namespace fo4::nif {

HknpPackfile encode_hknp_ragdoll(const HknpSystem& sys);

}

namespace fo4::nif {

using HknpTriangle = std::array<std::uint32_t, 3>;

class hull_limit_error : public std::invalid_argument {
public:
  explicit hull_limit_error(const std::string& reason) : std::invalid_argument(reason) {}
};

HknpShape make_hknp_hull(const std::vector<HknpVec3>& points, const std::vector<HknpTriangle>& triangles,
                         std::uint32_t material_crc, HknpVec4* inertia_orientation = nullptr);

}

namespace fo4::nif {

using HknpMat3 = std::array<HknpVec3, 3>;

inline constexpr float k_stored_inertia_factor = 1.5f;

struct HknpSolidMass {
  float volume{0.0f};
  HknpVec3 centre{};
  HknpMat3 inertia{};
};

struct HknpPrincipalAxes {
  HknpVec3 moments{};
  HknpMat3 axes{};
};

HknpSolidMass sphere_solid(const HknpVec3& centre, float radius);

HknpSolidMass capsule_solid(const HknpVec3& point_a, const HknpVec3& point_b, float radius);

HknpPrincipalAxes principal_axes(const HknpMat3& inertia);

HknpMassProperties compose_mass_properties(const HknpSolidMass& solid, float density, std::uint64_t packed_orientation);

HknpDynInertia compose_dyn_inertia(const HknpSolidMass& solid, float density, const HknpVec4& orientation);

}
