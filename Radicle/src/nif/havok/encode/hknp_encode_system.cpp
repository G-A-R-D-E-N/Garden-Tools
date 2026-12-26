#include "hknp_encode_internal.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"

#include <algorithm>
#include <cstring>
#include <optional>
#include <utility>

// --- hknp_encode_system.cpp ---
namespace fo4::nif {
namespace {

using namespace hknp_detail;

constexpr std::size_t k_root_array_base = 0x80;
constexpr std::size_t k_body_prop_stride = 0x50;
constexpr std::size_t k_body_motion_stride = 0x40;
constexpr std::size_t k_body_inertia_stride = 0x70;
constexpr std::size_t k_body_cinfo_stride = 0x60;
constexpr std::size_t k_body_shape_ref_stride = 8;
constexpr std::size_t k_max_system_bodies = 255;
constexpr std::uint32_t k_dynamic_body_flags = 0x80000000U;

template <std::size_t N>
bool all_finite(const std::array<float, N>& values) {
  return std::all_of(values.begin(), values.end(), [](float value) { return std::isfinite(value); });
}

constexpr double k_min_quaternion_length = 1.0e-6;
constexpr double k_unit_quaternion_tolerance = 1.0e-5;

HknpVec4 unit_quaternion(const HknpVec4& quaternion) {
  if (!all_finite(quaternion)) throw std::invalid_argument("an orientation must be finite");
  double squared = 0.0;
  for (const float component : quaternion) squared += static_cast<double>(component) * component;
  const double length = std::sqrt(squared);
  if (!(length > k_min_quaternion_length)) throw std::invalid_argument("an orientation must not be zero");
  if (std::fabs(length - 1.0) <= k_unit_quaternion_tolerance) return quaternion;
  HknpVec4 unit{};
  for (std::size_t k = 0; k < 4; ++k) unit[k] = static_cast<float>(quaternion[k] / length);
  return unit;
}

struct RootBody {
  std::uint32_t shape_object{0};
  HknpVec3 position{};
  HknpVec4 orientation{{0, 0, 0, 1}};
  std::uint32_t packed_filter{1};
  int motion{-1};
  HknpMassProperties mass{};
  float body_mass{0.0f};
  HknpVec4 inertia_orientation{{0, 0, 0, 1}};
};

void put_body_properties(HknpPackObject& root, std::size_t at) {
  put_u16(root, at + 0x10, 0xff00);
  put_u16(root, at + 0x12, 0x3f00);
  put_u16(root, at + 0x14, 0x3f00);
  put_u16(root, at + 0x16, 0x3ecd);
  put_u32(root, at + 0x18, 0x3d4c0201U);
  put_u32(root, at + 0x1c, 0x7f7fffeeU);
  put_f32(root, at + 0x20, 1.0f);
  put_f32(root, at + 0x24, 1.0f);
  put_u32(root, at + 0x38, 0x000040a0U);
}

std::uint32_t offset_of(std::size_t value) { return static_cast<std::uint32_t>(value); }

HknpVec3 rotated(const HknpVec4& quaternion, const HknpVec3& vector) {
  const float x = quaternion[0];
  const float y = quaternion[1];
  const float z = quaternion[2];
  const float w = quaternion[3];
  const float tx = 2.0f * (y * vector[2] - z * vector[1]);
  const float ty = 2.0f * (z * vector[0] - x * vector[2]);
  const float tz = 2.0f * (x * vector[1] - y * vector[0]);
  return {vector[0] + w * tx + (y * tz - z * ty), vector[1] + w * ty + (z * tx - x * tz),
          vector[2] + w * tz + (x * ty - y * tx)};
}

HknpPackObject make_system_root(const std::vector<RootBody>& bodies) {
  const std::size_t count = bodies.size();
  std::size_t dynamic = 0;
  for (const RootBody& body : bodies) {
    dynamic += body.motion >= 0 ? 1 : 0;
  }
  const std::size_t props_at = k_root_array_base;
  const std::size_t motions_at = props_at + k_body_prop_stride * count;
  const std::size_t inertias_at = motions_at + k_body_motion_stride * dynamic;
  const std::size_t cinfos_at = inertias_at + k_body_inertia_stride * dynamic;
  const std::size_t shapes_at = cinfos_at + k_body_cinfo_stride * count;
  HknpPackObject root =
      make_object("hknpPhysicsSystemData", align16(shapes_at + k_body_shape_ref_stride * count));
  const std::array<std::array<std::size_t, 3>, 5> arrays{{
      {{0x10, props_at, count}},
      {{0x20, motions_at, dynamic}},
      {{0x30, inertias_at, dynamic}},
      {{0x40, cinfos_at, count}},
      {{0x60, shapes_at, count}},
  }};
  for (const auto& array : arrays) {
    const auto fields = static_cast<std::uint32_t>(array[2]);
    put_array_descriptor(root, array[0], fields, k_array_capacity_bit | fields);
    if (array[2] > 0) add_local(root, offset_of(array[0]), offset_of(array[1]));
  }
  put_array_descriptor(root, 0x50, 0, k_array_capacity_bit);

  for (std::size_t i = 0; i < count; ++i) put_body_properties(root, props_at + k_body_prop_stride * i);
  for (const RootBody& body : bodies) {
    if (body.motion < 0) continue;
    const std::size_t at = motions_at + k_body_motion_stride * static_cast<std::size_t>(body.motion);
    for (std::size_t k = 0; k < k_measured_motion.size(); ++k) put_u8(root, at + k, k_measured_motion[k]);
  }
  for (const RootBody& body : bodies) {
    if (body.motion < 0) continue;
    const float density = body.body_mass / body.mass.volume;
    const std::size_t at = inertias_at + k_body_inertia_stride * static_cast<std::size_t>(body.motion);
    put_u16(root, at, static_cast<std::uint16_t>(body.motion));
    put_u16(root, at + 2, 1);
    put_f32(root, at + 4, 1.0f / body.body_mass);
    put_f32(root, at + 8, density);
    put_u32(root, at + 0x0c, k_inertia_stamp);
    put_u32(root, at + 0x10, k_inertia_stamp);
    for (std::size_t k = 0; k < 3; ++k) {
      put_f32(root, at + 0x20 + 4 * k, 1.0f / (body.mass.inertia_raw[k] * density));
    }
    const HknpVec3 world = rotated(body.orientation, body.mass.center);
    put_vec3(root, at + 0x30, HknpVec3{world[0] + body.position[0], world[1] + body.position[1],
                                      world[2] + body.position[2]});
    put_f32(root, at + 0x2c, 1.0f);
    put_vec4(root, at + 0x40, body.inertia_orientation);
  }
  for (std::size_t i = 0; i < count; ++i) {
    add_global(root, offset_of(cinfos_at + k_body_cinfo_stride * i), bodies[i].shape_object);
  }
  for (std::size_t i = 0; i < count; ++i) {
    add_global(root, offset_of(shapes_at + k_body_shape_ref_stride * i), bodies[i].shape_object);
  }
  for (std::size_t i = 0; i < count; ++i) {
    const RootBody& body = bodies[i];
    const std::size_t cinfo = cinfos_at + k_body_cinfo_stride * i;
    put_u32(root, cinfo + 0x08, k_static_motion_index);
    put_u32(root, cinfo + 0x0c,
            body.motion >= 0 ? static_cast<std::uint32_t>(body.motion) : k_static_motion_index);
    put_u8(root, cinfo + 0x10, 0xff);
    put_u8(root, cinfo + 0x12, static_cast<std::uint8_t>(i));
    put_u32(root, cinfo + 0x14, body.packed_filter);
    put_u32(root, cinfo + 0x18, body.motion >= 0 ? k_dynamic_body_flags : 0);
    put_vec3(root, cinfo + 0x30, body.position);
    put_vec4(root, cinfo + 0x40, body.orientation);
  }
  return root;
}

void check_dynamic_mass(const HknpMassProperties& mass, float body_mass) {
  if (!(mass.volume > 0.0f) || !std::isfinite(mass.volume)) {
    throw std::invalid_argument("a dynamic body needs a positive volume in its mass properties");
  }
  if (!all_finite(mass.center)) throw std::invalid_argument("a dynamic body needs a finite mass centre");
  const float density = body_mass / mass.volume;
  if (!(density > 0.0f) || !std::isfinite(density)) {
    throw std::invalid_argument("a dynamic body's mass and volume give no finite density");
  }
  if (!std::isfinite(1.0f / body_mass)) {
    throw std::invalid_argument("a dynamic body's mass has no finite inverse");
  }
  for (const float inertia : mass.inertia_raw) {
    if (!(inertia > 0.0f) || !std::isfinite(inertia)) {
      throw std::invalid_argument("a dynamic body needs a positive inertia on every axis");
    }
    const float scaled = inertia * density;
    if (!(scaled > 0.0f) || !std::isfinite(scaled)) {
      throw std::invalid_argument("a dynamic body's inertia times its density must not underflow");
    }
    if (!std::isfinite(1.0f / scaled)) {
      throw std::invalid_argument("a dynamic body's inertia times its density has no finite inverse");
    }
  }
}

}

HknpPackfile author_hknp_system(const std::vector<HknpSystemBody>& bodies) {
  if (bodies.empty()) throw std::invalid_argument("a physics system needs at least one body");
  if (bodies.size() > k_max_system_bodies) {
    throw std::invalid_argument("a physics system holds at most 255 bodies");
  }
  HknpPackfile pack;
  pack.objects.push_back(make_object("hknpPhysicsSystemData", 0));
  std::vector<RootBody> roots;
  roots.reserve(bodies.size());
  std::size_t dynamic = 0;
  for (const HknpSystemBody& body : bodies) {
    if (!all_finite(body.position)) {
      throw std::invalid_argument("a body placement must be finite");
    }
    if (!std::isfinite(body.mass) || body.mass < 0.0f) {
      throw std::invalid_argument("a body mass must be finite and not negative");
    }
    RootBody root;
    root.position = body.position;
    root.orientation = unit_quaternion(body.orientation);
    root.packed_filter = body.packed_filter;
    root.inertia_orientation = unit_quaternion(body.inertia_orientation);
    if (body.children.empty()) {
      if (!hknp_detail::shape_is_finite(body.shape)) {
        throw std::invalid_argument("non-finite geometry cannot be authored");
      }
      root.shape_object = hknp_detail::append_shape(pack, body.shape);
    } else {
      for (const HknpCompoundChild& child : body.children) {
        if (!hknp_detail::shape_is_finite(child.shape)) {
          throw std::invalid_argument("non-finite geometry cannot be authored");
        }
      }
      root.shape_object = hknp_detail::append_compound_shape(pack, body.children);
    }
    if (body.mass > 0.0f) {
      const HknpMassProperties& mass =
          body.mass_properties.volume > 0.0f ? body.mass_properties : body.shape.mass_properties;
      check_dynamic_mass(mass, body.mass);
      root.motion = static_cast<int>(dynamic);
      root.mass = mass;
      root.body_mass = body.mass;
      ++dynamic;
    }
    roots.push_back(root);
  }
  pack.objects.front() = make_system_root(roots);
  for (const char* name : {"hkClass", "hkClassMember", "hkClassEnum", "hkClassEnumItem"}) {
    add_pack_class(pack, name);
  }
  for (const auto& object : pack.objects) add_pack_class(pack, object.class_name);
  return pack;
}

HknpPackfile author_hknp_static_body(const HknpShape& shape, const HknpStaticBody& body) {
  HknpSystemBody spec;
  spec.shape = shape;
  spec.position = body.position;
  spec.orientation = body.orientation;
  spec.packed_filter = body.packed_filter;
  return author_hknp_system({std::move(spec)});
}

HknpPackfile author_hknp_compound_body(const std::vector<HknpCompoundChild>& children, const HknpStaticBody& body) {
  HknpSystemBody spec;
  spec.children = children;
  spec.position = body.position;
  spec.orientation = body.orientation;
  spec.packed_filter = body.packed_filter;
  return author_hknp_system({std::move(spec)});
}
}

// --- hknp_encode_ragdoll.cpp ---
namespace fo4::nif {
namespace {

using namespace hknp_detail;

constexpr std::size_t k_root_header = 0x90;
constexpr std::size_t k_skeleton_header = 0x88;
constexpr std::size_t k_material_stride = 0x50;
constexpr std::size_t k_motion_stride = 0x40;
constexpr std::size_t k_inertia_stride = 0x70;
constexpr std::size_t k_cinfo_stride = 0x60;
constexpr std::size_t k_binding_stride = 0x18;
constexpr std::size_t k_shape_ref_stride = 8;
constexpr std::size_t k_link_stride = 4;
constexpr std::size_t k_bone_stride = 16;
constexpr std::size_t k_pose_stride = 48;
constexpr std::array<std::size_t, 4> k_empty_skeleton_arrays{{0x48, 0x58, 0x68, 0x78}};

std::uint32_t to_u32(std::size_t value) {
  if (value > 0xFFFFFFFFU) throw std::invalid_argument("packfile offset or index does not fit in 32 bits");
  return static_cast<std::uint32_t>(value);
}

std::uint16_t bfloat16_bits(float value) {
  std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
  bits += 0x7fffU + ((bits >> 16) & 1U);
  return static_cast<std::uint16_t>(bits >> 16);
}

void put_material(HknpPackObject& root, std::size_t at, const HknpBody& body) {
  put_u32(root, at + 0x0c, body.material_flags);
  put_u8(root, at + 0x10, body.trigger_type);
  put_u8(root, at + 0x11, 0xff);
  put_u16(root, at + 0x12, bfloat16_bits(body.friction));
  put_u16(root, at + 0x14, bfloat16_bits(body.static_friction));
  put_u16(root, at + 0x16, bfloat16_bits(body.restitution));
  put_u8(root, at + 0x18, 1);
  put_u8(root, at + 0x19, 2);
  put_u16(root, at + 0x1a, 0x3d4c);
  put_u32(root, at + 0x1c, 0x7f7fffeeU);
  put_f32(root, at + 0x20, 1.0f);
  put_u16(root, at + 0x26, 0x3f80);
  put_u16(root, at + 0x38, 0x40a0);
}

void put_motion(HknpPackObject& root, std::size_t at, const HknpDynMotion& motion) {
  for (std::size_t k = 0; k < k_measured_motion.size(); ++k) put_u8(root, at + k, k_measured_motion[k]);
  put_f32(root, at + 0x08, motion.gravity_factor);
  put_f32(root, at + 0x10, motion.max_linear_velocity);
  put_f32(root, at + 0x14, motion.max_angular_velocity);
  put_f32(root, at + 0x18, motion.linear_damping);
  put_f32(root, at + 0x1c, motion.angular_damping);
}

void put_inertia(HknpPackObject& root, std::size_t at, const HknpDynInertia& inertia) {
  put_u16(root, at, inertia.motion_properties_id);
  put_u8(root, at + 0x02, 1);
  put_f32(root, at + 0x04, inertia.inverse_mass);
  put_f32(root, at + 0x08, inertia.density);
  put_u32(root, at + 0x0c, k_inertia_stamp);
  put_u32(root, at + 0x10, k_inertia_stamp);
  put_vec3(root, at + 0x20, inertia.inverse_inertia);
  put_f32(root, at + 0x2c, inertia.inverse_inertia_w);
  put_vec3(root, at + 0x30, inertia.center);
  put_f32(root, at + 0x3c, inertia.center_w);
  put_vec4(root, at + 0x40, inertia.orientation);
}

void put_cinfo(HknpPackObject& root, std::size_t at, const HknpBody& body) {
  put_u32(root, at + 0x08, k_static_motion_index);
  put_u32(root, at + 0x0c, body.motion_index);
  put_u16(root, at + 0x10, body.quality);
  put_u16(root, at + 0x12, body.material_slot);
  put_u32(root, at + 0x14, body.packed_filter);
  put_u32(root, at + 0x18, body.flags);
  put_vec3(root, at + 0x30, body.position);
  put_f32(root, at + 0x3c, body.position_w);
  put_vec4(root, at + 0x40, body.orientation);
}

void put_binding(HknpPackObject& root, std::size_t at, const HknpConstraint& constraint) {
  put_u32(root, at + 0x08, static_cast<std::uint32_t>(constraint.child_body));
  put_u32(root, at + 0x0c, static_cast<std::uint32_t>(constraint.parent_body));
}

HknpPackObject make_skeleton(const HknpSystem& sys) {
  const std::size_t bones = sys.bones.size();
  const std::size_t parents_at = align16(k_skeleton_header);
  const std::size_t bones_at = align16(parents_at + 2 * bones);
  const std::size_t poses_at = align16(bones_at + k_bone_stride * bones);
  HknpPackObject skeleton = make_object("hkaSkeleton", align16(poses_at + k_pose_stride * bones));
  const auto count = to_u32(bones);
  put_array_descriptor(skeleton, 0x18, count, k_array_capacity_bit | count);
  put_array_descriptor(skeleton, 0x28, count, k_array_capacity_bit | count);
  put_array_descriptor(skeleton, 0x38, count, k_array_capacity_bit | count);
  add_local(skeleton, 0x18, to_u32(parents_at));
  add_local(skeleton, 0x28, to_u32(bones_at));
  add_local(skeleton, 0x38, to_u32(poses_at));
  for (const std::size_t field : k_empty_skeleton_arrays) {
    put_array_descriptor(skeleton, field, 0, k_array_capacity_bit);
  }
  for (std::size_t i = 0; i < bones; ++i) {
    const HknpBone& bone = sys.bones[i];
    put_u16(skeleton, parents_at + 2 * i, static_cast<std::uint16_t>(static_cast<std::int16_t>(bone.parent)));
    put_u8(skeleton, bones_at + k_bone_stride * i + 8, static_cast<std::uint8_t>(bone.lock_translation ? 1 : 0));
    const std::size_t pose = poses_at + k_pose_stride * i;
    put_vec3(skeleton, pose, bone.translation);
    put_f32(skeleton, pose + 0x0c, bone.translation_w);
    put_vec4(skeleton, pose + 0x10, bone.rotation);
    put_vec3(skeleton, pose + 0x20, bone.scale);
    put_f32(skeleton, pose + 0x2c, bone.scale_w);
  }
  return skeleton;
}

HknpPackObject make_root(const HknpSystem& sys) {
  const std::size_t bodies = sys.bodies.size();
  constexpr std::array<std::size_t, 7> fields{{0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x80}};
  const std::array<std::size_t, 7> strides{
      {k_material_stride, k_motion_stride, k_inertia_stride, k_cinfo_stride, k_binding_stride, k_shape_ref_stride,
       k_link_stride}};
  const std::array<std::size_t, 7> counts{{bodies, sys.motions.size(), sys.inertias.size(), bodies,
                                           sys.constraints.size(), sys.referenced_objects.size(),
                                           sys.bone_to_body.size()}};
  std::array<std::size_t, 7> payloads{};
  std::size_t end = k_root_header;
  for (std::size_t k = 0; k < fields.size(); ++k) {
    payloads[k] = align16(end);
    end = payloads[k] + strides[k] * counts[k];
  }
  HknpPackObject root = make_object("hknpRagdollData", align16(end));
  for (std::size_t k = 0; k < fields.size(); ++k) {
    const auto count = to_u32(counts[k]);
    put_array_descriptor(root, fields[k], count, k_array_capacity_bit | count);
    if (counts[k] > 0) add_local(root, to_u32(fields[k]), to_u32(payloads[k]));
  }

  for (const HknpBody& body : sys.bodies) {
    put_material(root, payloads[0] + k_material_stride * static_cast<std::size_t>(body.material_slot), body);
  }
  for (std::size_t k = 0; k < sys.motions.size(); ++k) {
    put_motion(root, payloads[1] + k_motion_stride * k, sys.motions[k]);
  }
  for (std::size_t k = 0; k < sys.inertias.size(); ++k) {
    put_inertia(root, payloads[2] + k_inertia_stride * k, sys.inertias[k]);
  }
  for (std::size_t i = 0; i < bodies; ++i) put_cinfo(root, payloads[3] + k_cinfo_stride * i, sys.bodies[i]);
  for (std::size_t k = 0; k < sys.constraints.size(); ++k) {
    put_binding(root, payloads[4] + k_binding_stride * k, sys.constraints[k]);
  }
  for (std::size_t k = 0; k < sys.bone_to_body.size(); ++k) {
    put_u32(root, payloads[6] + k_link_stride * k, static_cast<std::uint32_t>(sys.bone_to_body[k]));
  }

  for (std::size_t i = 0; i < bodies; ++i) {
    add_global(root, to_u32(payloads[3] + k_cinfo_stride * i), to_u32(sys.bodies[i].shape_object));
  }
  for (std::size_t k = 0; k < sys.constraints.size(); ++k) {
    add_global(root, to_u32(payloads[4] + k_binding_stride * k), to_u32(sys.constraints[k].binding_object));
  }
  for (std::size_t k = 0; k < sys.referenced_objects.size(); ++k) {
    add_global(root, to_u32(payloads[5] + k_shape_ref_stride * k), to_u32(sys.referenced_objects[k]));
  }
  add_global(root, 0x78, to_u32(sys.skeleton_object));
  return root;
}

void check_ragdoll_bones(const HknpSystem& sys) {
  const std::size_t bodies = sys.bodies.size();
  const std::size_t bones = sys.bones.size();
  if (bones == 0) throw std::invalid_argument("a ragdoll needs at least one bone");
  if (sys.bone_to_body.size() != bones) throw std::invalid_argument("a ragdoll needs one body index per bone");
  for (const auto body_index : sys.bone_to_body) {
    if (body_index < 0 || static_cast<std::size_t>(body_index) >= bodies) {
      throw std::invalid_argument("a bone names a body outside the ragdoll");
    }
  }
  for (const auto& bone : sys.bones) {
    if (bone.parent < -1 || bone.parent >= static_cast<int>(bones)) {
      throw std::invalid_argument("a bone's parent is outside the skeleton");
    }
  }
}

void check_ragdoll_bodies_and_refs(const HknpSystem& sys) {
  const auto& objects = sys.packfile.objects;
  const std::size_t bodies = sys.bodies.size();
  std::vector<bool> material_used(bodies, false);
  for (const auto& body : sys.bodies) {
    const auto slot = static_cast<std::size_t>(body.material_slot);
    if (slot >= bodies || material_used[slot]) {
      throw std::invalid_argument("material ids must be a permutation of the bodies");
    }
    material_used[slot] = true;
    if (body.shape_object >= objects.size()) throw std::invalid_argument("a body names a shape outside the packfile");
    if (!std::isfinite(body.friction) || !std::isfinite(body.static_friction) || !std::isfinite(body.restitution)) {
      throw std::invalid_argument("a body's friction and restitution must be finite");
    }
  }
  for (const auto object : sys.referenced_objects) {
    if (object >= objects.size()) throw std::invalid_argument("a referenced object lies outside the packfile");
  }
  for (const auto& constraint : sys.constraints) {
    if (constraint.object >= objects.size() || constraint.binding_object >= objects.size()) {
      throw std::invalid_argument("a constraint names an object outside the packfile");
    }
  }
}

void check_ragdoll(const HknpSystem& sys) {
  const auto& objects = sys.packfile.objects;
  if (objects.empty() || objects.front().class_name != "hknpRagdollData") {
    throw std::invalid_argument("a ragdoll writer needs a hknpRagdollData root at object 0");
  }
  check_ragdoll_bones(sys);
  if (sys.skeleton_object >= objects.size() || objects[sys.skeleton_object].class_name != "hkaSkeleton") {
    throw std::invalid_argument("a ragdoll needs an hkaSkeleton object");
  }
  check_ragdoll_bodies_and_refs(sys);
}

std::optional<std::vector<std::byte>> encoded_constraint(const HknpConstraint& constraint) {
  if (constraint.kind == "hkpRagdollConstraintData") return encode_ragdoll_constraint(constraint);
  if (constraint.kind == "hkpLimitedHingeConstraintData") return encode_limited_hinge_constraint(constraint);
  if (constraint.kind == "hkpBallAndSocketConstraintData") return encode_ball_and_socket_constraint(constraint);
  if (constraint.kind == "hkpPrismaticConstraintData") return encode_prismatic_constraint(constraint);
  return std::nullopt;
}

}

HknpPackfile encode_hknp_ragdoll(const HknpSystem& sys) {
  check_ragdoll(sys);
  HknpPackfile out = sys.packfile;
  for (const auto& constraint : sys.constraints) {
    if (auto bytes = encoded_constraint(constraint)) out.objects[constraint.object].bytes = std::move(*bytes);
    if (constraint.breakable) {
      out.objects[constraint.binding_object].bytes = encode_breakable_constraint(constraint);
    }
  }
  out.objects.front() = make_root(sys);
  out.objects[sys.skeleton_object] = make_skeleton(sys);
  return out;
}

}

// --- hknp_encode_constraints.cpp ---
namespace fo4::nif {
namespace {

constexpr std::array<std::uint8_t, 416> k_ragdoll_template{{
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x7F, 0x3F, 0x00, 0x0A, 0x51, 0x3F, 0x00, 0x00, 0x1C, 0xBF, 0x00, 0x00, 0x00, 0x3F,
    0x00, 0x00, 0x7F, 0x3F, 0x00, 0x00, 0x7F, 0x3F, 0x00, 0xFF, 0x7C, 0x3F, 0x00, 0x00, 0x00, 0x3F,
    0x00, 0xFF, 0x7F, 0x3F, 0x00, 0x00, 0x7F, 0x3F, 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x3E, 0x1F, 0x16, 0x6A, 0x3D, 0x1F, 0x16, 0xEA, 0x3E, 0x00, 0x00, 0x00, 0x00,
    0x17, 0x00, 0x01, 0x00, 0xEE, 0xFF, 0x7F, 0x7F, 0xEE, 0xFF, 0x7F, 0x7F, 0xF0, 0xFF, 0x7F, 0x5F,
    0x13, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x11, 0x00, 0x01, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 0x41, 0x00, 0x00, 0x00, 0x00,
    0x0F, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0xC2, 0xB8, 0xB2, 0xBE, 0xC2, 0xB8, 0xB2, 0x3E,
    0xCD, 0xCC, 0x4C, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x10, 0x00, 0x01, 0x00, 0x00, 0x00, 0x38, 0x00, 0x00, 0x00, 0xC8, 0xC2, 0xC2, 0xB8, 0xB2, 0x3F,
    0xCD, 0xCC, 0x4C, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x10, 0x00, 0x01, 0x00, 0x01, 0x01, 0x00, 0x00, 0x75, 0x0A, 0x06, 0xBF, 0x75, 0x0A, 0x06, 0x3F,
    0xCD, 0xCC, 0x4C, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x05, 0x00, 0x00, 0x00, 0x30, 0x00, 0x00, 0x00, 0xEE, 0xFF, 0x7F, 0x7F, 0x00, 0x00, 0x00, 0x00,
}};

constexpr std::array<std::uint8_t, 304> k_limited_hinge_template{{
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x34, 0x00, 0x00, 0x80, 0x33, 0xFE, 0xFF, 0x7F, 0x3F, 0xFE, 0xFF, 0x7F, 0x3F,
    0xFE, 0xFF, 0x7F, 0x3F, 0x00, 0x00, 0x80, 0x33, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x33,
    0x00, 0x00, 0x80, 0x33, 0xFE, 0xFF, 0x7F, 0x3F, 0x00, 0x00, 0x80, 0x33, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x80, 0x34, 0x00, 0x00, 0x00, 0x3F, 0xFE, 0xFF, 0x7F, 0x3F, 0x00, 0x00, 0x00, 0x3F,
    0xFE, 0xFF, 0x7F, 0x3F, 0x00, 0x00, 0x7F, 0x3F, 0x00, 0x00, 0x00, 0xBD, 0x00, 0x00, 0x00, 0xBF,
    0x00, 0x00, 0x7F, 0xBF, 0xFE, 0xFF, 0x7F, 0x3F, 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x00, 0x00,
    0x1F, 0x74, 0x00, 0x3E, 0x1F, 0x16, 0xEA, 0xB3, 0x1F, 0x16, 0xEA, 0x3E, 0x00, 0x00, 0x00, 0x00,
    0x17, 0x00, 0x01, 0x00, 0xEE, 0xFF, 0x7F, 0x7F, 0xEE, 0xFF, 0x7F, 0x7F, 0xF0, 0xFF, 0x7F, 0x5F,
    0x12, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x23, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x0E, 0x00, 0x01, 0x00, 0x92, 0x0A, 0x06, 0xBF,
    0xDB, 0x0F, 0xC9, 0x3F, 0x00, 0x00, 0x80, 0x3F, 0x0C, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x30, 0x00, 0x00, 0x00,
    0xEE, 0xFF, 0x7F, 0x7F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
}};

constexpr std::array<std::uint8_t, 112> k_ball_and_socket_template{{
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3F, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x36, 0x88, 0x8C, 0x3F, 0x00, 0x00, 0x00, 0x00,
    0x17, 0x00, 0x01, 0x00, 0xEE, 0xFF, 0x7F, 0x7F, 0xEE, 0xFF, 0x7F, 0x7F, 0xF0, 0xFF, 0x7F, 0x5F,
    0x05, 0x00, 0x00, 0x00, 0x30, 0x00, 0x00, 0x00, 0xEE, 0xFF, 0x7F, 0x7F, 0x00, 0x00, 0x00, 0x00,
}};

constexpr std::array<std::uint8_t, 288> k_prismatic_template{{
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x7F, 0x3F, 0x00, 0x00, 0x00, 0x00,
    0xFF, 0xFF, 0x7F, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0xFE, 0xFF, 0x7F, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x96, 0x90, 0x2F, 0xBD, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xE7, 0x3E, 0x00, 0x00, 0x80, 0x3F,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x7F, 0x3F, 0x00, 0x00, 0x00, 0x00,
    0xFF, 0xFF, 0x7F, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0xFE, 0xFF, 0x7F, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x64, 0x3A, 0x76, 0x3B, 0x64, 0xB0, 0x22, 0xBB, 0x40, 0xC5, 0xC7, 0x3C, 0x00, 0x00, 0x00, 0x00,
    0x0B, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0D, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00, 0xD2, 0x4D, 0x12, 0xBE,
    0xBB, 0x74, 0xDB, 0x3E, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
}};

constexpr std::array<std::uint8_t, 48> k_breakable_template{{
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x43, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
}};

constexpr std::array<std::uint8_t, 48> k_position_motor_template{{
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x24, 0x74, 0xC9, 0x00, 0x00, 0xC8, 0x42,
    0xCD, 0xCC, 0x4C, 0x3F, 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0xA0, 0x40, 0xCD, 0xCC, 0x4C, 0x3E,
}};

template <std::size_t N>
std::vector<std::byte> from_template(const std::array<std::uint8_t, N>& templ) {
  std::vector<std::byte> out(N);
  for (std::size_t i = 0; i < N; ++i) out[i] = std::byte{templ[i]};
  return out;
}

void put_u8(std::vector<std::byte>& out, std::size_t at, std::uint8_t value) {
  out[at] = std::byte{value};
}

void put_flag(std::vector<std::byte>& out, std::size_t at, bool value) {
  put_u8(out, at, static_cast<std::uint8_t>(value ? 1 : 0));
}

void put_f32(std::vector<std::byte>& out, std::size_t at, float value) {
  std::uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof bits);
  for (std::size_t i = 0; i < 4; ++i) out[at + i] = static_cast<std::byte>((bits >> (8 * i)) & 0xFFu);
}

void put_vec4(std::vector<std::byte>& out, std::size_t at, const HknpVec4& value) {
  for (std::size_t k = 0; k < 4; ++k) put_f32(out, at + 4 * k, value[k]);
}

void put_frames(std::vector<std::byte>& out, const HknpConstraint& constraint) {
  for (std::size_t k = 0; k < 3; ++k) {
    put_vec4(out, 0x30 + 16 * k, constraint.frame_a[k]);
    put_vec4(out, 0x70 + 16 * k, constraint.frame_b[k]);
  }
  put_vec4(out, 0x60, constraint.frame_a[3]);
  put_vec4(out, 0xA0, constraint.frame_b[3]);
}

void put_limit(std::vector<std::byte>& out, std::size_t min_at, std::size_t max_at, std::size_t tau_at,
               const HknpAngularLimit& limit) {
  put_f32(out, min_at, limit.min);
  put_f32(out, max_at, limit.max);
  put_f32(out, tau_at, limit.tau);
}

}

std::vector<std::byte> encode_ragdoll_constraint(const HknpConstraint& constraint) {
  auto out = from_template(k_ragdoll_template);
  put_frames(out, constraint);
  put_flag(out, 0xB2, constraint.setup_stabilization);
  put_flag(out, 0xC2, constraint.motor_enabled);
  put_f32(out, 0x128, constraint.friction);
  put_limit(out, 0x138, 0x13C, 0x140, constraint.twist);
  put_limit(out, 0x158, 0x15C, 0x160, constraint.cone);
  put_limit(out, 0x178, 0x17C, 0x180, constraint.plane);
  put_u8(out, 0x192, constraint.ball_socket_method);
  return out;
}

std::vector<std::byte> encode_limited_hinge_constraint(const HknpConstraint& constraint) {
  auto out = from_template(k_limited_hinge_template);
  put_frames(out, constraint);
  put_flag(out, 0xB2, constraint.setup_stabilization);
  put_flag(out, 0xC2, constraint.motor_enabled);
  put_f32(out, 0xF0, constraint.friction);
  put_limit(out, 0xFC, 0x100, 0x104, constraint.hinge);
  put_u8(out, 0x11A, constraint.ball_socket_method);
  return out;
}

std::vector<std::byte> encode_ball_and_socket_constraint(const HknpConstraint& constraint) {
  auto out = from_template(k_ball_and_socket_template);
  put_vec4(out, 0x30, constraint.translation_a);
  put_vec4(out, 0x40, constraint.translation_b);
  put_flag(out, 0x52, constraint.setup_stabilization);
  put_u8(out, 0x62, constraint.ball_socket_method);
  return out;
}

std::vector<std::byte> encode_prismatic_constraint(const HknpConstraint& constraint) {
  auto out = from_template(k_prismatic_template);
  put_frames(out, constraint);
  put_flag(out, 0xB2, constraint.linear_motor_enabled);
  put_f32(out, 0x10C, constraint.linear_limit.min);
  put_f32(out, 0x110, constraint.linear_limit.max);
  return out;
}

std::vector<std::byte> encode_breakable_constraint(const HknpConstraint& constraint) {
  auto out = from_template(k_breakable_template);
  put_f32(out, 0x20, constraint.break_threshold);
  return out;
}

std::vector<std::byte> encode_position_motor(const HknpPositionMotor& motor) {
  auto out = from_template(k_position_motor_template);
  put_f32(out, 32, motor.tau);
  put_f32(out, 36, motor.damping);
  put_f32(out, 40, motor.proportional_recovery_velocity);
  put_f32(out, 44, motor.constant_recovery_velocity);
  return out;
}

}
