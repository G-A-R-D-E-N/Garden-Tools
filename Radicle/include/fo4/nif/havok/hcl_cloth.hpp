#pragma once

#include "fo4/nif/havok/hknp_decode.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"

#include <array>
#include <cstddef>
#include <string>
#include <vector>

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
