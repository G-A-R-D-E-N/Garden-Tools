#include "hknp_decode_internal.hpp"
#include "fo4/core/error.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"

#include <cstring>
#include <string_view>

// --- hknp_decode_system.cpp ---
namespace fo4::nif::hknp_detail {
namespace {

constexpr std::size_t k_body_cinfo_stride = 0x60;
constexpr std::size_t k_body_prop_stride = 0x50;
constexpr std::size_t k_dyn_motion_stride = 0x40;
constexpr std::size_t k_dyn_inertia_stride = 0x70;
constexpr std::uint32_t k_static_motion_index = 0x7fffffffU;
constexpr float k_inverse_mass_floor = 1.0e-12f;

float truncated_float16(const HknpPackObject& object, std::size_t offset) {
  const std::uint32_t bits = std::uint32_t{u16_at(object, offset)} << 16;
  float value{};
  std::memcpy(&value, &bits, sizeof value);
  return value;
}

float inverse_to_mass(float inverse) {
  return inverse > k_inverse_mass_floor ? 1.0f / inverse : 0.0f;
}

void decode_motions(const HknpPackObject& root, HknpSystem& sys) {
  if (const auto motions = array_at(root, 0x20)) {
    for (std::uint32_t i = 0; i < motions->count; ++i) {
      const std::size_t m = motions->offset + k_dyn_motion_stride * i;
      HknpDynMotion motion;
      motion.gravity_factor = f32_at(root, m + 0x08);
      motion.max_linear_velocity = f32_at(root, m + 0x10);
      motion.max_angular_velocity = f32_at(root, m + 0x14);
      motion.linear_damping = f32_at(root, m + 0x18);
      motion.angular_damping = f32_at(root, m + 0x1c);
      sys.motions.push_back(motion);
    }
  }
  if (const auto inertias = array_at(root, 0x30)) {
    for (std::uint32_t i = 0; i < inertias->count; ++i) {
      const std::size_t n = inertias->offset + k_dyn_inertia_stride * i;
      HknpDynInertia inertia;
      inertia.inverse_mass = f32_at(root, n + 0x04);
      inertia.mass = inverse_to_mass(inertia.inverse_mass);
      inertia.density = f32_at(root, n + 0x08);
      inertia.motion_properties_id = u16_at(root, n);
      inertia.inverse_inertia = vec3_at(root, n + 0x20);
      inertia.inverse_inertia_w = f32_at(root, n + 0x2c);
      inertia.center = vec3_at(root, n + 0x30);
      inertia.center_w = f32_at(root, n + 0x3c);
      inertia.orientation = vec4_at(root, n + 0x40);
      sys.inertias.push_back(inertia);
    }
  }
}

void decode_bodies(DecodeContext& ctx, const HknpPackObject& root) {
  const auto cinfos = array_at(root, 0x40);
  if (!cinfos) {
    return;
  }
  const auto props = array_at(root, 0x10);
  for (std::uint32_t i = 0; i < cinfos->count; ++i) {
    const std::size_t c = cinfos->offset + k_body_cinfo_stride * i;
    HknpBody body;
    body.cinfo_offset = c;
    if (const auto shape_object = global_target(ctx.pack, root, c)) {
      body.shape_object = *shape_object;
      body.shape = decode_shape(ctx, *shape_object);
    }
    body.quality = u8_at(root, c + 0x10);
    body.material_slot = u16_at(root, c + 0x12);
    if (body.shape >= 0) {
      body.resolved_material_crc = ctx.sys.shapes[static_cast<std::size_t>(body.shape)].material_crc;
    }
    body.packed_filter = u32_at(root, c + 0x14);
    body.flags = u32_at(root, c + 0x18);
    body.motion_index = u32_at(root, c + 0x0c);
    body.dynamic = body.motion_index != k_static_motion_index;
    body.position = vec3_at(root, c + 0x30);
    body.position_w = f32_at(root, c + 0x3c);
    body.orientation = vec4_at(root, c + 0x40);
    if (props && static_cast<std::uint32_t>(body.material_slot) < props->count) {
      const std::size_t p = props->offset + k_body_prop_stride * static_cast<std::size_t>(body.material_slot);
      body.friction = truncated_float16(root, p + 0x12);
      body.static_friction = truncated_float16(root, p + 0x14);
      body.restitution = truncated_float16(root, p + 0x16);
      body.material_flags = u32_at(root, p + 0x0c);
      body.trigger_type = u8_at(root, p + 0x10);
      body.trigger_manifold_tolerance = u8_at(root, p + 0x11);
      body.friction_combine_policy = u8_at(root, p + 0x18);
      body.restitution_combine_policy = u8_at(root, p + 0x19);
      body.welding_tolerance = truncated_float16(root, p + 0x1a);
      body.max_contact_impulse = f32_at(root, p + 0x1c);
      body.fraction_of_clipped_impulse_to_apply = f32_at(root, p + 0x20);
      body.mass_changer_category = u8_at(root, p + 0x24);
      body.mass_changer_heavy_object_factor = truncated_float16(root, p + 0x26);
      body.soft_contact_force_factor = truncated_float16(root, p + 0x28);
      body.soft_contact_damp_factor = truncated_float16(root, p + 0x2a);
      body.soft_contact_separation_velocity = u8_at(root, p + 0x2c);
      if (const auto sv = global_target(ctx.pack, root, p + 0x30)) {
        body.surface_velocity_object = *sv;
      }
      body.disabling_collisions_between_cvx_cvx_dynamic_objects_distance = truncated_float16(root, p + 0x38);
    }
    ctx.sys.bodies.push_back(body);
  }
}

void decode_skeleton(const HknpPackfile& pack, HknpSystem& sys) {
  const HknpPackObject* skeleton = nullptr;
  for (std::size_t index = 0; index < pack.objects.size(); ++index) {
    if (pack.objects[index].class_name == "hkaSkeleton") {
      skeleton = &pack.objects[index];
      sys.skeleton_object = index;
      break;
    }
  }
  if (skeleton == nullptr) {
    return;
  }
  const auto parents = array_at(*skeleton, 0x18);
  if (!parents) {
    return;
  }
  const auto locks = array_at(*skeleton, 0x28);
  const std::uint32_t count = u32_at(*skeleton, 0x20);
  const auto poses = array_at(*skeleton, 0x38);
  for (std::uint32_t i = 0; i < count; ++i) {
    HknpBone bone;
    bone.parent = static_cast<std::int16_t>(u16_at(*skeleton, parents->offset + std::size_t{2} * i));
    if (locks) {
      bone.lock_translation = u8_at(*skeleton, locks->offset + std::size_t{16} * i + 8) != 0;
    }
    if (poses) {
      const std::size_t e = poses->offset + std::size_t{48} * i;
      bone.translation = vec3_at(*skeleton, e);
      bone.translation_w = f32_at(*skeleton, e + 0x0c);
      bone.rotation = vec4_at(*skeleton, e + 0x10);
      bone.scale = vec3_at(*skeleton, e + 0x20);
      bone.scale_w = f32_at(*skeleton, e + 0x2c);
    }
    sys.bones.push_back(bone);
  }
}

void decode_root_lists(const HknpPackfile& pack, const HknpPackObject& root, HknpSystem& sys) {
  if (const auto referenced = array_at(root, 0x60)) {
    for (std::uint32_t i = 0; i < referenced->count; ++i) {
      const auto target = global_target(pack, root, referenced->offset + std::size_t{8} * i);
      sys.referenced_objects.push_back(target ? *target : k_no_object);
    }
  }
  if (root.class_name != "hknpRagdollData") {
    return;
  }
  if (const auto map = array_at(root, 0x80)) {
    for (std::uint32_t i = 0; i < map->count; ++i) {
      sys.bone_to_body.push_back(static_cast<std::int32_t>(u32_at(root, map->offset + std::size_t{4} * i)));
    }
  }
}

}
}

namespace fo4::nif {

HknpSystem decode_hknp_system(HknpPackfile pack) {
  HknpSystem sys;
  sys.packfile = std::move(pack);
  if (sys.packfile.objects.empty()) {
    throw fo4::parse_error(0, "packfile has no root object");
  }
  const HknpPackObject& root = sys.packfile.objects.front();
  if (root.class_name != "hknpPhysicsSystemData" && root.class_name != "hknpRagdollData") {
    throw fo4::parse_error(0, "packfile root is not a physics system or a ragdoll");
  }
  sys.root_class = root.class_name;
  hknp_detail::DecodeContext ctx{sys.packfile, sys,
                                 std::vector<int>(sys.packfile.objects.size(), hknp_detail::k_shape_unvisited), 0};
  hknp_detail::decode_motions(root, sys);
  hknp_detail::decode_bodies(ctx, root);
  hknp_detail::decode_constraints(sys.packfile, root, sys);
  hknp_detail::decode_skeleton(sys.packfile, sys);
  hknp_detail::decode_root_lists(sys.packfile, root, sys);
  return sys;
}

}

// --- hknp_decode_constraints.cpp ---
namespace fo4::nif::hknp_detail {
namespace {

constexpr std::size_t k_constraint_binding_stride = 0x18;
constexpr std::size_t k_atom_start = 0x20;
constexpr std::size_t k_atom_header = 16;

enum AtomType : std::uint16_t {
  atom_bridge = 0x01,
  atom_set_local_transforms = 0x02,
  atom_set_local_translations = 0x03,
  atom_set_local_rotations = 0x04,
  atom_ball_socket = 0x05,
  atom_stiff_spring = 0x06,
  atom_lin = 0x07,
  atom_lin_soft = 0x08,
  atom_lin_limit = 0x09,
  atom_lin_friction = 0x0a,
  atom_lin_motor = 0x0b,
  atom_two_d_ang = 0x0c,
  atom_ang = 0x0d,
  atom_ang_limit = 0x0e,
  atom_twist_limit = 0x0f,
  atom_cone_limit = 0x10,
  atom_ang_friction = 0x11,
  atom_ang_motor = 0x12,
  atom_ragdoll_motor = 0x13,
  atom_pulley = 0x14,
  atom_rack_and_pinion = 0x15,
  atom_cog_wheel = 0x16,
  atom_setup_stabilization = 0x17,
  atom_three_d_ang = 0x18,
  atom_deformable_lin = 0x19,
  atom_deformable_ang = 0x1a,
  atom_overwrite_pivot = 0x1b,
  atom_wheel_friction = 0x1c,
};

std::size_t atom_length(std::uint16_t type) {
  switch (type) {
    case atom_bridge:
    case atom_twist_limit:
    case atom_cone_limit:
      return 32;
    case atom_set_local_transforms:
      return 144;
    case atom_set_local_translations:
    case atom_wheel_friction:
      return 48;
    case atom_set_local_rotations:
      return 112;
    case atom_stiff_spring:
      return 12;
    case atom_lin_motor:
      return 24;
    case atom_pulley:
      return 64;
    case atom_ang_motor:
      return 40;
    case atom_ragdoll_motor:
    case atom_deformable_lin:
    case atom_deformable_ang:
      return 96;
    case atom_ball_socket:
    case atom_lin:
    case atom_lin_soft:
    case atom_lin_limit:
    case atom_lin_friction:
    case atom_two_d_ang:
    case atom_ang:
    case atom_ang_limit:
    case atom_ang_friction:
    case atom_rack_and_pinion:
    case atom_cog_wheel:
    case atom_setup_stabilization:
    case atom_three_d_ang:
    case atom_overwrite_pivot:
      return 16;
    default:
      return 0;
  }
}

bool has_prefix(const std::string& text, std::string_view prefix) {
  return text.compare(0, prefix.size(), prefix) == 0;
}

bool has_suffix(const std::string& text, std::string_view suffix) {
  return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

HknpAngularLimit limit_at(const HknpPackObject& object, std::size_t atom, std::size_t field) {
  return HknpAngularLimit{true, f32_at(object, atom + field), f32_at(object, atom + field + 4),
                          f32_at(object, atom + field + 8)};
}

void read_frames(const HknpPackObject& object, std::size_t atom, HknpConstraint& constraint) {
  for (std::size_t k = 0; k < 3; ++k) {
    constraint.rotation_a[k] = vec3_at(object, atom + 0x10 + 16 * k);
    constraint.rotation_b[k] = vec3_at(object, atom + 0x50 + 16 * k);
    constraint.frame_a[k] = vec4_at(object, atom + 0x10 + 16 * k);
    constraint.frame_b[k] = vec4_at(object, atom + 0x50 + 16 * k);
  }
  constraint.pivot_a = vec3_at(object, atom + 0x10 + 48);
  constraint.pivot_b = vec3_at(object, atom + 0x50 + 48);
  constraint.frame_a[3] = vec4_at(object, atom + 0x10 + 48);
  constraint.frame_b[3] = vec4_at(object, atom + 0x50 + 48);
  constraint.has_frames = true;
}

void decode_atoms(const HknpPackObject& object, HknpConstraint& constraint) {
  const std::size_t size = object.bytes.size();
  int cones = 0;
  for (std::size_t a = k_atom_start; a + k_atom_header <= size;) {
    const std::uint16_t type = u16_at(object, a);
    const std::size_t length = atom_length(type);
    if (type == 0) {
      break;
    }
    if (length == 0) {
      constraint.unread_atom = type;
      break;
    }
    if (a + length > size) {
      throw fo4::parse_error(a, "constraint atom runs past its object");
    }
    constraint.atom_types.push_back(type);
    switch (type) {
      case atom_set_local_transforms:
        read_frames(object, a, constraint);
        break;
      case atom_set_local_translations:
        constraint.translation_a = vec4_at(object, a + 0x10);
        constraint.translation_b = vec4_at(object, a + 0x20);
        break;
      case atom_twist_limit:
        constraint.twist = limit_at(object, a, 0x08);
        break;
      case atom_cone_limit:
        if (cones++ == 0) {
          constraint.cone = limit_at(object, a, 0x08);
        } else {
          constraint.plane = limit_at(object, a, 0x08);
        }
        break;
      case atom_ang_limit:
        constraint.hinge = limit_at(object, a, 0x04);
        break;
      case atom_lin_limit:
        constraint.linear_limit = HknpLinearLimit{true, f32_at(object, a + 0x04), f32_at(object, a + 0x08), 0.0f};
        break;
      case atom_ang_friction:
        constraint.friction = f32_at(object, a + 0x08);
        break;
      case atom_ang_motor:
      case atom_ragdoll_motor:
        constraint.motor_enabled = u8_at(object, a + 0x02) != 0;
        break;
      case atom_lin_motor:
        constraint.linear_motor_enabled = u8_at(object, a + 0x02) != 0;
        break;
      case atom_setup_stabilization:
        constraint.setup_stabilization = u8_at(object, a + 0x02) != 0;
        break;
      case atom_ball_socket:
        constraint.ball_socket_method = u8_at(object, a + 0x02);
        break;
      default:
        break;
    }
    a += length;
  }
}

void unwrap_breakable(const HknpPackfile& pack, HknpConstraint& constraint) {
  const HknpPackObject& wrapper = pack.objects[constraint.object];
  for (const auto& fixup : wrapper.global) {
    if (fixup.object >= pack.objects.size()) {
      throw fo4::parse_error(fixup.source, "global fixup names no object in the packfile");
    }
    const std::string& name = pack.objects[fixup.object].class_name;
    if (has_prefix(name, "hkp") && has_suffix(name, "ConstraintData")) {
      constraint.breakable = true;
      constraint.break_threshold = f32_at(wrapper, 0x20);
      constraint.object = fixup.object;
      constraint.kind = name;
      return;
    }
  }
}

}

void decode_constraints(const HknpPackfile& pack, const HknpPackObject& root, HknpSystem& sys) {
  const auto bindings = array_at(root, 0x50);
  if (!bindings) {
    return;
  }
  for (std::uint32_t i = 0; i < bindings->count; ++i) {
    const std::size_t e = bindings->offset + k_constraint_binding_stride * i;
    HknpConstraint constraint;
    constraint.child_body = static_cast<int>(u32_at(root, e + 0x08));
    constraint.parent_body = static_cast<int>(u32_at(root, e + 0x0c));
    if (const auto data = global_target(pack, root, e)) {
      constraint.object = *data;
      constraint.binding_object = *data;
      constraint.kind = pack.objects[*data].class_name;
      if (has_prefix(constraint.kind, "hknp")) {
        unwrap_breakable(pack, constraint);
      }
      if (has_prefix(constraint.kind, "hkp")) {
        decode_atoms(pack.objects[constraint.object], constraint);
      }
    }
    sys.constraints.push_back(constraint);
  }
}

}

// --- hcl_cloth.cpp ---
namespace fo4::nif {
namespace {

using hknp_detail::array_at;
using hknp_detail::f32_at;
using hknp_detail::global_target;
using hknp_detail::local_target;
using hknp_detail::u16_at;
using hknp_detail::u32_at;
using hknp_detail::u8_at;
using hknp_detail::vec3_at;
using hknp_detail::vec4_at;

constexpr std::size_t k_collidable_size = 144;
constexpr std::size_t k_collidable_name = 16;
constexpr std::size_t k_collidable_transform = 32;
constexpr std::size_t k_collidable_pinch_radius = 132;
constexpr std::size_t k_collidable_shape = 136;
constexpr std::size_t k_capsule_size = 96;
constexpr std::size_t k_tapered_size = 176;
constexpr std::size_t k_skeleton_bones = 0x28;
constexpr std::size_t k_bone_size = 16;
constexpr std::size_t k_sim_cloth_size = 384;
constexpr std::size_t k_buffer_def_size = 72;

void require_size(const HknpPackObject& object, std::size_t size) {
  if (object.bytes.size() < size) {
    throw fo4::parse_error(0, "cloth object is shorter than its class");
  }
}

std::string string_at(const HknpPackObject& object, std::size_t at) {
  std::string text;
  for (std::size_t i = at; i < object.bytes.size(); ++i) {
    const char ch = std::to_integer<char>(object.bytes[i]);
    if (ch == '\0') return text;
    text.push_back(ch);
  }
  throw fo4::parse_error(at, "string runs past its object");
}

HclCollidable read_collidable(const HknpPackfile& pack, std::size_t index) {
  const auto& object = pack.objects[index];
  require_size(object, k_collidable_size);
  HclCollidable collidable;
  collidable.object = index;
  if (const auto name = local_target(object, k_collidable_name)) {
    collidable.name = string_at(object, *name);
  }
  for (std::size_t row = 0; row < collidable.transform.size(); ++row) {
    collidable.transform[row] = vec4_at(object, k_collidable_transform + 16 * row);
  }
  collidable.pinch_detection_radius = f32_at(object, k_collidable_pinch_radius);
  if (const auto shape = global_target(pack, object, k_collidable_shape)) {
    collidable.shape_object = *shape;
  }
  return collidable;
}

HclCapsuleShape read_capsule(const HknpPackObject& object, std::size_t index) {
  require_size(object, k_capsule_size);
  HclCapsuleShape capsule;
  capsule.object = index;
  capsule.start = vec3_at(object, 32);
  capsule.end = vec3_at(object, 48);
  capsule.dir = vec3_at(object, 64);
  capsule.radius = f32_at(object, 80);
  capsule.cap_len_sqr_inv = f32_at(object, 84);
  return capsule;
}

HclTaperedCapsuleShape read_tapered(const HknpPackObject& object, std::size_t index) {
  require_size(object, k_tapered_size);
  HclTaperedCapsuleShape tapered;
  tapered.object = index;
  tapered.small_radius = f32_at(object, 144);
  tapered.big_radius = f32_at(object, 148);
  tapered.length = f32_at(object, 152);
  tapered.depth = f32_at(object, 156);
  return tapered;
}

void read_bone_names(const HknpPackObject& skeleton, HclCloth& cloth) {
  const auto bones = array_at(skeleton, k_skeleton_bones);
  if (!bones) return;
  for (std::uint32_t i = 0; i < bones->count; ++i) {
    const std::size_t bone = bones->offset + k_bone_size * i;
    if (bone + k_bone_size > skeleton.bytes.size()) {
      throw fo4::parse_error(bone, "skeleton bone runs past its object");
    }
    const auto name = local_target(skeleton, bone);
    cloth.bone_names.push_back(name ? string_at(skeleton, *name) : std::string{});
  }
}

std::vector<std::uint16_t> read_u16_array(const HknpPackObject& object, std::size_t field) {
  const auto arr = array_at(object, field);
  if (!arr || arr->count == 0) return {};
  if (arr->offset > object.bytes.size() || static_cast<std::size_t>(arr->count) * 2 > object.bytes.size() - arr->offset) {
    throw fo4::parse_error(arr->offset, "cloth u16 array runs past its object");
  }
  std::vector<std::uint16_t> values;
  values.reserve(arr->count);
  for (std::uint32_t i = 0; i < arr->count; ++i) {
    values.push_back(u16_at(object, arr->offset + static_cast<std::size_t>(i) * 2));
  }
  return values;
}

HclSimClothMeta read_sim_cloth(const HknpPackObject& object, std::size_t index) {
  require_size(object, k_sim_cloth_size);
  HclSimClothMeta sim;
  sim.object = index;
  sim.gravity = vec3_at(object, 16);
  sim.global_damping_per_second = f32_at(object, 32);
  sim.collision_tolerance = f32_at(object, 36);
  sim.sub_steps = u32_at(object, 40);
  sim.pinch_detection_enabled = u8_at(object, 44) != 0;
  sim.landscape_collision_enabled = u8_at(object, 45) != 0;
  sim.transfer_motion_enabled = u8_at(object, 46) != 0;
  if (const auto name = local_target(object, 48)) {
    sim.name = string_at(object, *name);
  }
  sim.particle_count = u32_at(object, 64);
  sim.fixed_particles = read_u16_array(object, 72);
  sim.triangle_indices = read_u16_array(object, 88);
  sim.total_mass = f32_at(object, 120);
  sim.max_collision_pairs = u32_at(object, 300);
  sim.max_particle_radius = f32_at(object, 304);
  sim.do_normals = u8_at(object, 332) != 0;
  return sim;
}

bool is_buffer_definition_class(const std::string& name) {
  return name == "hclBufferDefinition" || name == "hclScratchBufferDefinition" ||
         name == "hclShadowBufferDefinition" || name == "hclStaticShadowBufferDefinition";
}

HclBufferMeta read_buffer_meta(const HknpPackObject& object, std::size_t index) {
  require_size(object, k_buffer_def_size);
  HclBufferMeta buf;
  buf.object = index;
  buf.class_name = object.class_name;
  if (const auto name = local_target(object, 16)) {
    buf.name = string_at(object, *name);
  }
  buf.type = static_cast<std::int32_t>(u32_at(object, 24));
  buf.sub_type = static_cast<std::int32_t>(u32_at(object, 28));
  buf.num_vertices = u32_at(object, 32);
  buf.num_triangles = u32_at(object, 36);
  return buf;
}

}

HclCloth decode_hcl_cloth(const HknpPackfile& pack) {
  HclCloth cloth;
  bool skeleton_read = false;
  for (std::size_t index = 0; index < pack.objects.size(); ++index) {
    const auto& object = pack.objects[index];
    if (object.class_name == "hclCollidable") {
      cloth.collidables.push_back(read_collidable(pack, index));
    } else if (object.class_name == "hclCapsuleShape") {
      cloth.capsules.push_back(read_capsule(object, index));
    } else if (object.class_name == "hclTaperedCapsuleShape") {
      cloth.tapered_capsules.push_back(read_tapered(object, index));
    } else if (object.class_name == "hkaSkeleton" && !skeleton_read) {
      read_bone_names(object, cloth);
      skeleton_read = true;
    } else if (object.class_name == "hclSimClothData") {
      cloth.sim_cloths.push_back(read_sim_cloth(object, index));
    } else if (is_buffer_definition_class(object.class_name)) {
      cloth.buffers.push_back(read_buffer_meta(object, index));
    }
  }
  return cloth;
}

}
