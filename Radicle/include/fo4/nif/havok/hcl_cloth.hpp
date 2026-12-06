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

struct HclCloth {
  std::vector<HclCollidable> collidables;
  std::vector<HclCapsuleShape> capsules;
  std::vector<HclTaperedCapsuleShape> tapered_capsules;
  std::vector<std::string> bone_names;
};

HclCloth decode_hcl_cloth(const HknpPackfile& pack);

}
