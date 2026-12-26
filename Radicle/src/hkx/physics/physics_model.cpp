#include "fo4/hkx/physics.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include "fo4/hkx/packfile.hpp"
#include "fo4/binary/raw.hpp"
#include <array>
#include <cstring>

namespace fo4::hkx {
namespace {

constexpr float kRotationNormTolerance = 1.0e-3f;
constexpr float kRotationNormEpsilon = 1.0e-4f;
constexpr float kScaleTolerance = 1.0e-4f;

float quat_length_squared(const HkxQuat& q) { return q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]; }

HkxQuat quat_normalize(const HkxQuat& q) {
  const float length = std::sqrt(quat_length_squared(q));
  return {q[0] / length, q[1] / length, q[2] / length, q[3] / length};
}

HkxQuat quat_multiply(const HkxQuat& a, const HkxQuat& b) {
  return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
          a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}

HkxQuat quat_inverse(const HkxQuat& q) {
  const float length_squared = quat_length_squared(q);
  if (length_squared <= 0.0f) return q;
  return {-q[0] / length_squared, -q[1] / length_squared, -q[2] / length_squared, q[3] / length_squared};
}

HkxVec3 quat_rotate(const HkxQuat& q, const HkxVec3& v) {
  const float tx = 2.0f * (q[1] * v[2] - q[2] * v[1]);
  const float ty = 2.0f * (q[2] * v[0] - q[0] * v[2]);
  const float tz = 2.0f * (q[0] * v[1] - q[1] * v[0]);
  return {v[0] + q[3] * tx + (q[1] * tz - q[2] * ty), v[1] + q[3] * ty + (q[2] * tx - q[0] * tz),
          v[2] + q[3] * tz + (q[0] * ty - q[1] * tx)};
}

HkxVec3 add(const HkxVec3& a, const HkxVec3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }

HkxVec3 subtract(const HkxVec3& a, const HkxVec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }

bool finite(float value) { return std::isfinite(value); }

bool finite(const HkxVec3& value) { return finite(value[0]) && finite(value[1]) && finite(value[2]); }

bool finite(const HkxQuat& value) {
  return finite(value[0]) && finite(value[1]) && finite(value[2]) && finite(value[3]);
}

std::string number(float value) {
  char buffer[32];
  for (int digits = 1; digits <= 9; ++digits) {
    std::snprintf(buffer, sizeof buffer, "%.*g", digits, static_cast<double>(value));
    if (std::strtof(buffer, nullptr) == value) break;
  }
  return buffer;
}

std::string short_number(float value) {
  char buffer[32];
  std::snprintf(buffer, sizeof buffer, "%.4f", static_cast<double>(value));
  std::string text = buffer;
  while (!text.empty() && text.back() == '0') text.pop_back();
  if (!text.empty() && text.back() == '.') text.pop_back();
  return text;
}

HkxPhysicsValidationFinding error(std::string where, std::string message) {
  return {HkxPhysicsValidationLevel::Error, std::move(where), std::move(message)};
}

HkxPhysicsValidationFinding warning(std::string where, std::string message) {
  return {HkxPhysicsValidationLevel::Warning, std::move(where), std::move(message)};
}

void check_finite_non_negative(float value, const std::string& where, const char* field,
                               std::vector<HkxPhysicsValidationFinding>& findings) {
  if (!finite(value) || value < 0.0f) {
    findings.push_back(error(where, std::string(field) + " must be a finite non-negative value"));
  }
}

void check_unique_ids(const std::vector<std::int32_t>& ids, const char* kind,
                      std::vector<HkxPhysicsValidationFinding>& findings) {
  std::unordered_map<std::int32_t, int> seen;
  for (const std::int32_t id : ids) ++seen[id];
  std::unordered_set<std::int32_t> reported;
  for (const std::int32_t id : ids) {
    if (seen[id] > 1 && reported.insert(id).second) {
      findings.push_back(error(std::string(kind) + " " + std::to_string(id), std::string("duplicate ") + kind + " id"));
    }
  }
}

void check_frame(const std::optional<std::vector<float>>& frame, const std::string& where, const char* label,
                 std::vector<HkxPhysicsValidationFinding>& findings) {
  if (!frame) return;
  if (frame->size() != 16) {
    findings.push_back(error(where, std::string(label) + " must hold sixteen floats"));
    return;
  }
  if (std::any_of(frame->begin(), frame->end(), [](float value) { return !finite(value); })) {
    findings.push_back(error(where, std::string(label) + " must contain only finite values"));
  }
}

void check_axis_index(std::int32_t axis, const std::optional<std::vector<float>>& frame, const std::string& where,
                      const char* label, std::vector<HkxPhysicsValidationFinding>& findings) {
  if (!frame) return;
  if (axis < 0 || axis > 2) {
    findings.push_back(
        error(where, std::string(label) + " " + std::to_string(axis) + " is outside a three-column frame"));
  }
}

void check_shape_cycles(const std::vector<const HkxPhysicsShape*>& ordered,
                        const std::unordered_map<std::int32_t, const HkxPhysicsShape*>& shapes,
                        std::vector<HkxPhysicsValidationFinding>& findings) {
  constexpr int kVisiting = 1;
  constexpr int kDone = 2;
  std::unordered_map<std::int32_t, int> state;
  std::unordered_set<std::int32_t> reported;
  std::vector<std::int32_t> path;

  const std::function<void(std::int32_t)> visit = [&](std::int32_t id) {
    const int current = state.contains(id) ? state[id] : 0;
    if (current == kDone) return;
    if (current == kVisiting) {
      const auto last = std::find(path.rbegin(), path.rend(), id);
      std::vector<std::int32_t> loop;
      if (last != path.rend()) {
        loop.assign(path.begin() + (path.rend() - last - 1), path.end());
      } else {
        loop = path;
      }
      loop.push_back(id);
      if (reported.insert(id).second) {
        std::string text;
        for (std::size_t i = 0; i < loop.size(); ++i) {
          if (i > 0) text += " -> ";
          text += std::to_string(loop[i]);
        }
        findings.push_back(error("shape " + std::to_string(id), "is part of a containment cycle (" + text + ")"));
      }
      return;
    }
    const auto found = shapes.find(id);
    if (found == shapes.end()) return;
    state[id] = kVisiting;
    path.push_back(id);
    for (const std::int32_t child : found->second->children) visit(child);
    path.pop_back();
    state[id] = kDone;
  };

  for (const HkxPhysicsShape* shape : ordered) visit(shape->id);
}

}

void bind_body_bones(HkxRagdollModel& model) {
  for (HkxRigidBody& body : model.bodies) {
    const auto bound = std::find_if(model.bone_bindings.begin(), model.bone_bindings.end(),
                                    [&](const HkxRagdollBoneBinding& binding) { return binding.body_id == body.id; });
    body.bone_index = bound == model.bone_bindings.end() ? -1 : bound->bone_index;
  }
}

HkxVec3 posed_center_of_mass(const HkxRigidBody& body, const HkxVec3& posed_position, const HkxQuat& posed_rotation) {
  if (body.center_of_mass == HkxVec3{}) return {};
  const HkxQuat identity{0.0f, 0.0f, 0.0f, 1.0f};
  const HkxQuat reference = quat_length_squared(body.rotation) > 1.0e-10f ? quat_normalize(body.rotation) : identity;
  const HkxQuat target = quat_length_squared(posed_rotation) > 1.0e-10f ? quat_normalize(posed_rotation) : identity;
  const HkxVec3 local = quat_rotate(quat_inverse(reference), subtract(body.center_of_mass, body.position));
  return add(posed_position, quat_rotate(target, local));
}

std::optional<HkxConstraintFrame> constraint_frame(const std::optional<std::vector<float>>& frame, const HkxRigidBody& body) {
  if (!frame || frame->size() != 16) return std::nullopt;
  if (!std::all_of(frame->begin(), frame->end(), [](float value) { return std::isfinite(value); })) return std::nullopt;
  const std::vector<float>& f = *frame;
  const HkxQuat identity{0.0f, 0.0f, 0.0f, 1.0f};
  const HkxQuat rotation = quat_length_squared(body.rotation) > 1.0e-10f ? quat_normalize(body.rotation) : identity;
  HkxConstraintFrame out;
  for (std::size_t i = 0; i < 3; ++i) {
    out.axes[i] = {f[4 * i], f[4 * i + 1], f[4 * i + 2]};
    out.world_axes[i] = quat_rotate(rotation, out.axes[i]);
  }
  out.pivot = {f[12], f[13], f[14]};
  out.world_pivot = add(body.position, quat_rotate(rotation, out.pivot));
  return out;
}

std::vector<HkxBoneFrame> world_reference_frames(const HkxSkeleton& skeleton) {
  const std::size_t count = skeleton.reference_pose.size();
  std::vector<HkxBoneFrame> frames(count);
  for (std::size_t i = 0; i < count; ++i) {
    const HkxQsTransform& pose = skeleton.reference_pose[i];
    const bool has_parent = i > 0 && skeleton.parent_indices.size() > i && skeleton.parent_indices[i] >= 0 &&
                            static_cast<std::size_t>(skeleton.parent_indices[i]) < i;
    if (!has_parent) {
      frames[i] = {pose.translation, quat_normalize(pose.rotation)};
    } else {
      const HkxBoneFrame& parent = frames[static_cast<std::size_t>(skeleton.parent_indices[i])];
      frames[i] = {add(parent.position, quat_rotate(parent.rotation, pose.translation)),
                   quat_normalize(quat_multiply(parent.rotation, pose.rotation))};
    }
  }
  return frames;
}

bool map_pose(const HkxRagdollModel& model, std::span<const HkxBoneFrame> animation_world,
              std::vector<HkxBoneFrame>& out) {
  out.clear();
  if (model.mappings.empty() || !model.skeleton) return false;
  const HkxSkeleton& animated = model.animation_skeleton ? *model.animation_skeleton : *model.skeleton;
  if (animation_world.size() != animated.reference_pose.size()) return false;

  const std::vector<HkxBoneFrame> reference = world_reference_frames(*model.skeleton);
  std::vector<HkxBoneFrame> frames(reference.size());
  std::vector<bool> covered(reference.size(), false);

  for (const HkxRagdollMapping& mapping : model.mappings) {
    if (mapping.bone_a < 0 || static_cast<std::size_t>(mapping.bone_a) >= animation_world.size()) return false;
    if (mapping.bone_b < 0 || static_cast<std::size_t>(mapping.bone_b) >= frames.size()) return false;
    const HkxBoneFrame& a = animation_world[static_cast<std::size_t>(mapping.bone_a)];
    const auto b = static_cast<std::size_t>(mapping.bone_b);
    frames[b] = {add(a.position, quat_rotate(a.rotation, mapping.a_from_b_translation)),
                 quat_normalize(quat_multiply(a.rotation, mapping.a_from_b_rotation))};
    covered[b] = true;
  }
  for (std::size_t i = 0; i < reference.size(); ++i) {
    if (!covered[i]) frames[i] = reference[i];
  }
  out = std::move(frames);
  return true;
}

std::vector<HkxPhysicsValidationFinding> check_physics_model(const HkxRagdollModel& model,
                                                             std::optional<std::int32_t> skeleton_bone_count) {
  std::vector<HkxPhysicsValidationFinding> findings;

  std::vector<std::int32_t> ids;
  for (const HkxPhysicsShape& shape : model.shapes) ids.push_back(shape.id);
  check_unique_ids(ids, "shape", findings);
  ids.clear();
  for (const HkxRigidBody& body : model.bodies) ids.push_back(body.id);
  check_unique_ids(ids, "body", findings);
  ids.clear();
  for (const HkxPhysicsConstraint& constraint : model.constraints) ids.push_back(constraint.id);
  check_unique_ids(ids, "constraint", findings);

  std::unordered_map<std::int32_t, const HkxPhysicsShape*> shapes;
  std::vector<const HkxPhysicsShape*> ordered_shapes;
  for (const HkxPhysicsShape& shape : model.shapes) {
    if (shapes.emplace(shape.id, &shape).second) ordered_shapes.push_back(&shape);
  }
  std::unordered_set<std::int32_t> bodies;
  for (const HkxRigidBody& body : model.bodies) bodies.insert(body.id);

  for (const HkxPhysicsShape& shape : model.shapes) {
    const std::string where = "shape " + std::to_string(shape.id);
    if (shape.id < 0) findings.push_back(error(where, "shape ids must be non-negative"));
    check_finite_non_negative(shape.radius, where, "radius", findings);
    check_finite_non_negative(shape.half_extents[0], where, "half extent X", findings);
    check_finite_non_negative(shape.half_extents[1], where, "half extent Y", findings);
    check_finite_non_negative(shape.half_extents[2], where, "half extent Z", findings);

    for (const HkxVec3& vertex : shape.vertices) {
      if (!finite(vertex)) findings.push_back(error(where, "polytope vertices must contain only finite values"));
    }
    const auto vertex_count = static_cast<std::int64_t>(shape.vertices.size());
    for (const auto& ring : shape.face_rings) {
      for (const std::int32_t index : ring) {
        if (index < 0 || index >= vertex_count) {
          findings.push_back(warning(where, "face references missing polytope vertex " + std::to_string(index)));
        }
      }
    }
    for (const std::int32_t child : shape.children) {
      if (!shapes.contains(child)) {
        findings.push_back(error(where, "references missing child shape " + std::to_string(child)));
      }
    }
  }

  check_shape_cycles(ordered_shapes, shapes, findings);

  for (const HkxRigidBody& body : model.bodies) {
    const std::string where = "body " + std::to_string(body.id);
    if (body.id < 0) findings.push_back(error(where, "body ids must be non-negative"));
    if (!shapes.contains(body.shape_id)) {
      findings.push_back(error(where, "references missing shape " + std::to_string(body.shape_id)));
    }
    check_finite_non_negative(body.mass, where, "mass", findings);
    if (!finite(body.center_of_mass)) findings.push_back(error(where, "center of mass must contain only finite values"));
    if (!finite(body.position)) findings.push_back(error(where, "position must contain only finite values"));
    if (!finite(body.rotation)) {
      findings.push_back(error(where, "rotation must contain only finite values"));
    } else {
      const float norm = std::sqrt(quat_length_squared(body.rotation));
      if (norm < kRotationNormEpsilon) {
        findings.push_back(error(where, "rotation is degenerate (its length is effectively zero)"));
      } else if (std::fabs(norm - 1.0f) > kRotationNormTolerance) {
        findings.push_back(error(
            where, "rotation is not a unit quaternion (length " + short_number(norm) + "); normalise it before use"));
      }
    }
    if (body.bone_index < -1) findings.push_back(error(where, "bone index cannot be below -1"));
    if (skeleton_bone_count && body.bone_index >= *skeleton_bone_count) {
      findings.push_back(error(where, "bone index " + std::to_string(body.bone_index) + " is outside a " +
                                          std::to_string(*skeleton_bone_count) + "-bone skeleton"));
    }
  }

  for (const HkxPhysicsConstraint& constraint : model.constraints) {
    const std::string where = "constraint " + std::to_string(constraint.id);
    if (constraint.id < 0) findings.push_back(error(where, "constraint ids must be non-negative"));
    if (!bodies.contains(constraint.body_a)) {
      findings.push_back(error(where, "references missing body " + std::to_string(constraint.body_a)));
    }
    if (!bodies.contains(constraint.body_b)) {
      findings.push_back(error(where, "references missing body " + std::to_string(constraint.body_b)));
    }
    if (constraint.body_a == constraint.body_b) findings.push_back(error(where, "cannot constrain a body to itself"));
    if (!finite(constraint.min_angle) || !finite(constraint.max_angle)) {
      findings.push_back(error(where, "angle limits must be finite"));
    } else if (constraint.min_angle > constraint.max_angle) {
      findings.push_back(error(where, "minimum angle is greater than maximum angle"));
    }

    check_frame(constraint.frame_a, where, "frame A", findings);
    check_frame(constraint.frame_b, where, "frame B", findings);

    if (constraint.twist_min_angle && constraint.twist_max_angle) {
      const float twist_min = *constraint.twist_min_angle;
      const float twist_max = *constraint.twist_max_angle;
      if (!finite(twist_min) || !finite(twist_max)) {
        findings.push_back(error(where, "twist angle limits must be finite"));
      } else if (twist_min > twist_max) {
        findings.push_back(error(where, "minimum twist angle is greater than maximum twist angle"));
      }
    }
    if (constraint.cone_max_angle) {
      const float cone_max = *constraint.cone_max_angle;
      if (!finite(cone_max) || cone_max < 0.0f) {
        findings.push_back(error(where, "cone half-angle must be a finite non-negative value"));
      }
    }

    check_axis_index(constraint.twist_axis, constraint.frame_a, where, "twist axis", findings);
    check_axis_index(constraint.twist_ref_axis, constraint.frame_a, where, "twist reference axis", findings);
    check_axis_index(constraint.cone_twist_axis, constraint.frame_a, where, "cone twist axis", findings);
    check_axis_index(constraint.cone_ref_axis, constraint.frame_b, where, "cone reference axis", findings);
    check_axis_index(constraint.limit_axis, constraint.frame_a, where, "limit axis", findings);
  }

  std::unordered_set<std::int32_t> bound_bones;
  std::unordered_set<std::int32_t> bound_bodies;
  for (const HkxRagdollBoneBinding& binding : model.bone_bindings) {
    const std::string where = "bone " + std::to_string(binding.bone_index);
    if (!bodies.contains(binding.body_id)) {
      findings.push_back(error(where, "references missing body " + std::to_string(binding.body_id)));
    }
    if (binding.bone_index < 0) findings.push_back(error(where, "bone index must be non-negative"));
    if (skeleton_bone_count && binding.bone_index >= *skeleton_bone_count) {
      findings.push_back(error(where, "is outside a " + std::to_string(*skeleton_bone_count) + "-bone skeleton"));
    }
    if (model.skeleton && binding.bone_index >= 0 &&
        static_cast<std::size_t>(binding.bone_index) >= model.skeleton->bone_names.size()) {
      findings.push_back(error(where, "is outside the " + std::to_string(model.skeleton->bone_names.size()) +
                                          "-bone physics skeleton"));
    }
    if (!bound_bones.insert(binding.bone_index).second) {
      findings.push_back(error(where, "is mapped to more than one rigid body"));
    }
    if (!bound_bodies.insert(binding.body_id).second) {
      findings.push_back(
          warning("body " + std::to_string(binding.body_id), "is mapped to more than one skeleton bone"));
    }
  }

  if (model.skeleton) {
    const HkxSkeleton& skeleton = *model.skeleton;
    const std::size_t bone_count = skeleton.bone_names.size();
    if (skeleton.parent_indices.size() != bone_count) {
      findings.push_back(error("skeleton", "has " + std::to_string(bone_count) + " bone names but " +
                                               std::to_string(skeleton.parent_indices.size()) + " parent indices"));
    }
    if (skeleton.reference_pose.size() != bone_count) {
      findings.push_back(error("skeleton", "has " + std::to_string(bone_count) + " bone names but " +
                                               std::to_string(skeleton.reference_pose.size()) + " reference poses"));
    }
    for (std::size_t i = 0; i < skeleton.parent_indices.size(); ++i) {
      const std::int32_t parent = skeleton.parent_indices[i];
      if (parent < -1 || static_cast<std::int64_t>(parent) >= static_cast<std::int64_t>(bone_count)) {
        findings.push_back(
            error("bone " + std::to_string(i), "parent index " + std::to_string(parent) + " is outside the skeleton"));
      }
    }
    for (std::size_t i = 0; i < skeleton.reference_pose.size(); ++i) {
      const HkxQsTransform& pose = skeleton.reference_pose[i];
      const std::string where = "bone " + std::to_string(i);
      if (!finite(pose.translation) || !finite(pose.rotation)) {
        findings.push_back(error(where, "reference pose must contain only finite values"));
      }
      const float dx = pose.scale[0] - 1.0f;
      const float dy = pose.scale[1] - 1.0f;
      const float dz = pose.scale[2] - 1.0f;
      if (std::sqrt(dx * dx + dy * dy + dz * dz) > kScaleTolerance) {
        findings.push_back(warning(where, "reference pose scale (<" + number(pose.scale[0]) + ", " +
                                              number(pose.scale[1]) + ", " + number(pose.scale[2]) +
                                              ">) is not identity and is not applied"));
      }
    }
  }

  if (model.animation_skeleton) {
    const HkxSkeleton& animation = *model.animation_skeleton;
    const std::size_t bone_count = animation.bone_names.size();
    if (animation.parent_indices.size() != bone_count) {
      findings.push_back(error("animation skeleton", "has " + std::to_string(bone_count) + " bone names but " +
                                                         std::to_string(animation.parent_indices.size()) +
                                                         " parent indices"));
    }
    if (animation.reference_pose.size() != bone_count) {
      findings.push_back(error("animation skeleton", "has " + std::to_string(bone_count) + " bone names but " +
                                                         std::to_string(animation.reference_pose.size()) +
                                                         " reference poses"));
    }
  }

  std::unordered_set<std::int32_t> mapped_physics_bones;
  for (std::size_t i = 0; i < model.mappings.size(); ++i) {
    const HkxRagdollMapping& mapping = model.mappings[i];
    const std::string where = "mapping " + std::to_string(i);
    if (mapping.bone_a < 0 || (model.animation_skeleton &&
                               static_cast<std::size_t>(mapping.bone_a) >= model.animation_skeleton->bone_names.size())) {
      findings.push_back(
          error(where, "animation bone " + std::to_string(mapping.bone_a) + " is outside the animation skeleton"));
    }
    if (mapping.bone_b < 0 ||
        (model.skeleton && static_cast<std::size_t>(mapping.bone_b) >= model.skeleton->bone_names.size())) {
      findings.push_back(
          error(where, "physics bone " + std::to_string(mapping.bone_b) + " is outside the physics skeleton"));
    }
    if (!finite(mapping.a_from_b_translation)) {
      findings.push_back(error(where, "aFromB translation must contain only finite values"));
    }
    if (!finite(mapping.a_from_b_rotation)) {
      findings.push_back(error(where, "aFromB rotation must contain only finite values"));
    } else if (std::sqrt(quat_length_squared(mapping.a_from_b_rotation)) < kRotationNormEpsilon) {
      findings.push_back(error(where, "aFromB rotation is degenerate (its length is effectively zero)"));
    }
    if (!mapped_physics_bones.insert(mapping.bone_b).second) {
      findings.push_back(error(where, "physics bone " + std::to_string(mapping.bone_b) + " is mapped more than once"));
    }
  }

  if (!model.mappings.empty() && model.skeleton && model.animation_skeleton) {
    for (std::size_t bone = 0; bone < model.skeleton->bone_names.size(); ++bone) {
      if (!mapped_physics_bones.contains(static_cast<std::int32_t>(bone))) {
        findings.push_back(warning("bone " + std::to_string(bone),
                                   "is not covered by any animation mapping and stays at its reference frame"));
      }
    }
  }

  return findings;
}

}

namespace fo4::hkx {
namespace {

using fo4::binary::raw::read_u16;
using fo4::binary::raw::read_u32;

constexpr std::uint32_t kMagic0 = 0x57E0E057u;
constexpr std::uint32_t kMagic1 = 0x10C0C010u;
constexpr std::int32_t kFileVersion = 11;
constexpr std::array<std::uint8_t, 4> kLayoutRules{8, 1, 0, 1};
constexpr std::uint64_t kPointerSize = 8;
constexpr std::size_t kHeaderSize = 0x40;
constexpr std::size_t kSectionHeaderSize = 0x40;
constexpr std::size_t kTagSize = 20;
constexpr std::size_t kLocalEntrySize = 8;
constexpr std::size_t kRemoteEntrySize = 12;
constexpr std::uint32_t kFiller = 0xFFFFFFFFu;
constexpr std::size_t kClassNamePrefix = 5;
constexpr std::int32_t kMaxSectionCount = 16;
constexpr std::size_t kMaxCStringScan = 256;

struct SectionRange {
  std::size_t begin{0};
  std::size_t end{0};
};

std::int32_t read_i32(std::span<const std::byte> bytes, std::size_t at) {
  return static_cast<std::int32_t>(read_u32(bytes, at));
}

std::string read_tag(std::span<const std::byte> bytes, std::size_t at) {
  std::string tag;
  for (std::size_t i = 0; i < kTagSize; ++i) {
    const auto ch = std::to_integer<unsigned char>(bytes[at + i]);
    if (ch == 0) break;
    tag.push_back(static_cast<char>(ch));
  }
  return tag;
}

// Requires the header size and magic to be checked: names the first layout rule or version read_packfile refuses.
std::string layout_refusal(std::span<const std::byte> bytes) {
  const auto rule = [&bytes](std::size_t i) { return static_cast<int>(std::to_integer<std::uint8_t>(bytes[0x10 + i])); };
  if (rule(1) != kLayoutRules[1]) {
    return "endianness byte " + std::to_string(rule(1)) + " is not little-endian; only little-endian packfiles are read";
  }
  if (rule(0) != kLayoutRules[0]) {
    return "pointer size " + std::to_string(rule(0)) + " bytes; only 8-byte pointers are read";
  }
  if (rule(2) != kLayoutRules[2]) {
    return "layout rule reuse-padding is " + std::to_string(rule(2)) + "; only 0 is read";
  }
  if (rule(3) != kLayoutRules[3]) {
    return "layout rule empty-base-class is " + std::to_string(rule(3)) + "; only 1 is read";
  }
  const std::int32_t version = read_i32(bytes, 0x0C);
  if (version != kFileVersion) {
    return "packfile version " + std::to_string(version) + "; only version " + std::to_string(kFileVersion) + " is read";
  }
  return {};
}

HkxStatus read_local_table(std::span<const std::byte> table, std::vector<HkxLocalFixup>& out) {
  if (table.size() % kLocalEntrySize != 0) return HkxStatus::BadSection;
  for (std::size_t at = 0; at < table.size(); at += kLocalEntrySize) {
    const std::uint32_t source = read_u32(table, at);
    if (source == kFiller) continue;
    out.push_back({source, read_u32(table, at + 4)});
  }
  return HkxStatus::Ok;
}

// Requires whole entries then only filler, because a vanilla table may stop inside its last filler entry.
HkxStatus read_remote_table(std::span<const std::byte> table, std::vector<HkxRemoteFixup>& out) {
  const std::size_t whole = table.size() - table.size() % kRemoteEntrySize;
  for (std::size_t at = whole; at < table.size(); ++at) {
    if (table[at] != std::byte{0xFF}) return HkxStatus::BadSection;
  }
  for (std::size_t at = 0; at < whole; at += kRemoteEntrySize) {
    const std::uint32_t source = read_u32(table, at);
    if (source == kFiller) continue;
    out.push_back({source, read_u32(table, at + 4), read_u32(table, at + 8)});
  }
  return HkxStatus::Ok;
}

HkxStatus read_section(std::span<const std::byte> bytes, std::size_t header, std::vector<SectionRange>& ranges,
                       HkxSection& section) {
  const std::int32_t start = read_i32(bytes, header + 0x14);
  std::array<std::int32_t, 6> marks{};
  for (std::size_t i = 0; i < marks.size(); ++i) marks[i] = read_i32(bytes, header + 0x18 + 4 * i);
  if (start < 0 || marks[0] < 0) return HkxStatus::BadSection;
  if (!std::is_sorted(marks.begin(), marks.end())) return HkxStatus::BadSection;

  const auto base = static_cast<std::size_t>(start);
  const auto mark = [&](std::size_t i) { return static_cast<std::size_t>(marks[i]); };
  if (base > bytes.size() || mark(5) > bytes.size() - base) return HkxStatus::Truncated;

  const SectionRange range{base, base + mark(5)};
  for (const SectionRange& other : ranges) {
    if (std::max(range.begin, other.begin) < std::min(range.end, other.end)) return HkxStatus::BadSection;
  }
  ranges.push_back(range);

  section.tag = read_tag(bytes, header);
  section.file_offset = base;
  const auto data = bytes.subspan(base, mark(0));
  section.data.assign(data.begin(), data.end());
  if (const auto status = read_local_table(bytes.subspan(base + mark(0), mark(1) - mark(0)), section.local_fixups);
      status != HkxStatus::Ok) {
    return status;
  }
  if (const auto status = read_remote_table(bytes.subspan(base + mark(1), mark(2) - mark(1)), section.global_fixups);
      status != HkxStatus::Ok) {
    return status;
  }
  const auto status = read_remote_table(bytes.subspan(base + mark(2), mark(3) - mark(2)), section.virtual_fixups);
  section.virtual_fixups_ascending =
      std::is_sorted(section.virtual_fixups.begin(), section.virtual_fixups.end(),
                     [](const HkxRemoteFixup& a, const HkxRemoteFixup& b) { return a.source < b.source; });
  return status;
}

std::optional<std::size_t> find_section(const std::vector<HkxSection>& sections, std::string_view tag) {
  for (std::size_t i = 0; i < sections.size(); ++i) {
    if (sections[i].tag == tag) return i;
  }
  return std::nullopt;
}

HkxStatus validate_fixups(HkxPackfile& packfile) {
  for (HkxSection& section : packfile.sections) {
    const auto size = static_cast<std::uint64_t>(section.data.size());
    std::sort(section.local_fixups.begin(), section.local_fixups.end(),
              [](const HkxLocalFixup& a, const HkxLocalFixup& b) { return a.source < b.source; });
    for (std::size_t i = 0; i < section.local_fixups.size(); ++i) {
      const HkxLocalFixup& fixup = section.local_fixups[i];
      if (static_cast<std::uint64_t>(fixup.source) + kPointerSize > size || fixup.destination >= size) {
        return HkxStatus::FixupOutOfRange;
      }
      if (i > 0 && section.local_fixups[i - 1].source == fixup.source) return HkxStatus::DuplicateFixup;
    }
    std::vector<std::uint32_t> global_sources;
    global_sources.reserve(section.global_fixups.size());
    for (const HkxRemoteFixup& fixup : section.global_fixups) {
      if (static_cast<std::uint64_t>(fixup.source) + kPointerSize > size) return HkxStatus::FixupOutOfRange;
      if (fixup.section >= packfile.sections.size()) return HkxStatus::FixupOutOfRange;
      if (fixup.destination >= packfile.sections[fixup.section].data.size()) return HkxStatus::FixupOutOfRange;
      global_sources.push_back(fixup.source);
    }
    std::sort(global_sources.begin(), global_sources.end());
    if (std::adjacent_find(global_sources.begin(), global_sources.end()) != global_sources.end()) {
      return HkxStatus::DuplicateFixup;
    }
    for (const HkxLocalFixup& fixup : section.local_fixups) {
      if (std::binary_search(global_sources.begin(), global_sources.end(), fixup.source)) {
        return HkxStatus::DuplicateFixup;
      }
    }
  }
  return HkxStatus::Ok;
}

HkxStatus build_objects(HkxPackfile& packfile) {
  const HkxSection& names = packfile.sections[packfile.class_names_section];
  HkxSection& data = packfile.sections[packfile.data_section];
  auto& virtuals = data.virtual_fixups;
  std::sort(virtuals.begin(), virtuals.end(),
            [](const HkxRemoteFixup& a, const HkxRemoteFixup& b) { return a.source < b.source; });

  std::vector<HkxObjectView> objects;
  objects.reserve(virtuals.size());
  for (std::size_t i = 0; i < virtuals.size(); ++i) {
    const HkxRemoteFixup& fixup = virtuals[i];
    if (fixup.section != packfile.class_names_section || fixup.source >= data.data.size()) {
      return HkxStatus::FixupOutOfRange;
    }
    if (i > 0 && virtuals[i - 1].source == fixup.source) return HkxStatus::DuplicateFixup;
    if (fixup.destination >= names.data.size()) return HkxStatus::FixupOutOfRange;
    if (fixup.destination < kClassNamePrefix) return HkxStatus::BadClassName;
    const auto name = cstring_at(names.data, fixup.destination);
    if (!name || name->empty()) return HkxStatus::BadClassName;
    objects.push_back({fixup.source, read_u32(names.data, fixup.destination - kClassNamePrefix), *name, {}});
  }

  for (std::size_t i = 0; i < objects.size(); ++i) {
    const std::size_t begin = objects[i].offset;
    const std::size_t end = i + 1 < objects.size() ? objects[i + 1].offset : data.data.size();
    objects[i].data = std::span<const std::byte>(data.data).subspan(begin, end - begin);
  }
  packfile.objects = std::move(objects);
  return HkxStatus::Ok;
}

}  // namespace

HkxStatus read_packfile(std::span<const std::byte> bytes, HkxPackfile& out) {
  out = HkxPackfile{};
  if (bytes.size() < kHeaderSize) return HkxStatus::Truncated;
  if (read_u32(bytes, 0) != kMagic0 || read_u32(bytes, 4) != kMagic1) return HkxStatus::BadMagic;
  if (!layout_refusal(bytes).empty()) return HkxStatus::UnsupportedLayout;
  const std::int32_t file_version = read_i32(bytes, 0x0C);

  const std::int32_t section_count = read_i32(bytes, 0x14);
  if (section_count < 0 || section_count > kMaxSectionCount) return HkxStatus::BadSection;
  const auto count = static_cast<std::size_t>(section_count);
  const std::size_t table_at = kHeaderSize + read_u16(bytes, 0x3E);
  if (table_at > bytes.size() || (bytes.size() - table_at) / kSectionHeaderSize < count) {
    return HkxStatus::Truncated;
  }

  out.user_tag = read_i32(bytes, 0x08);
  out.file_version = file_version;
  out.pointer_size = static_cast<std::uint8_t>(kPointerSize);
  out.contents_section = read_u32(bytes, 0x18);
  out.contents_offset = read_u32(bytes, 0x1C);
  std::vector<SectionRange> ranges;
  for (std::size_t i = 0; i < count; ++i) {
    HkxSection section;
    if (const auto status = read_section(bytes, table_at + i * kSectionHeaderSize, ranges, section);
        status != HkxStatus::Ok) {
      return status;
    }
    out.sections.push_back(std::move(section));
  }

  const auto class_names = find_section(out.sections, "__classnames__");
  const auto data = find_section(out.sections, "__data__");
  if (!class_names || !data) return HkxStatus::MissingSection;
  out.class_names_section = *class_names;
  out.data_section = *data;

  if (const auto status = validate_fixups(out); status != HkxStatus::Ok) return status;
  return build_objects(out);
}

std::string describe_packfile_refusal(std::span<const std::byte> bytes) {
  constexpr std::size_t kTagfileMagicAt = 4;
  constexpr std::string_view kTagfileMagic = "TAG0";
  if (bytes.size() >= kTagfileMagicAt + kTagfileMagic.size() &&
      std::memcmp(bytes.data() + kTagfileMagicAt, kTagfileMagic.data(), kTagfileMagic.size()) == 0) {
    return "Havok tagfile (TAG0) container; only binary packfiles are read";
  }
  if (bytes.size() < kHeaderSize) return {};
  if (read_u32(bytes, 0) != kMagic0 || read_u32(bytes, 4) != kMagic1) return {};
  return layout_refusal(bytes);
}

std::optional<std::string_view> cstring_at(std::span<const std::byte> bytes, std::size_t at) {
  const std::size_t limit = std::min(bytes.size(), at + kMaxCStringScan);
  for (std::size_t end = at; end < limit; ++end) {
    if (bytes[end] == std::byte{0}) {
      return std::string_view(reinterpret_cast<const char*>(bytes.data() + at), end - at);
    }
  }
  return std::nullopt;
}

}  // namespace fo4::hkx
