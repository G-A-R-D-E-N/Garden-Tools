#include "fo4/c_api_collision_plain.h"
#include "fo4/c_api_hkx.h"
#include "fo4/c_api_nif.h"

#include "../core/c_api_internal.hpp"
#include "c_api_nif_internal.hpp"

#include "fo4/nif/collision/collision.hpp"
#include "fo4/hkx/packfile.hpp"
#include "fo4/nif/nif.hpp"

#include <algorithm>

// --- c_api_collision_plain.cpp ---
struct radicle_collision_plain {
  fo4::nif::PlainCollision value;
};

namespace {

using namespace radicle_c_detail;

const fo4::nif::PlainShape* find_shape(const radicle_collision_plain* plain, size_t index, radicle_status& status) {
  if (!plain) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "plain collision is required");
    return nullptr;
  }
  if (index >= plain->value.shapes.size()) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "collision shape index is out of range");
    return nullptr;
  }
  status = RADICLE_STATUS_OK;
  return &plain->value.shapes[index];
}

constexpr CopyMessages k_float_messages{"out_values and out_count are required", "failed to allocate collision points"};
constexpr CopyMessages k_index_messages{"out_values and out_count are required",
                                        "failed to allocate collision indices"};

}

extern "C" {

radicle_status radicle_nif_collision_plain(const radicle_nif* nif, radicle_collision_plain** out_plain) {
  clear_error();
  if (out_plain) *out_plain = nullptr;
  if (!nif || !out_plain) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif and out_plain are required");
  return guard_exceptions("unknown exception while building plain collision", [&] {
    auto handle = std::make_unique<radicle_collision_plain>();
    handle->value = fo4::nif::build_plain_collision(nif->collisions);
    fo4::nif::attach_collision_owners(handle->value, nif->file, nif->collisions);
    *out_plain = handle.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_collision_plain_destroy(radicle_collision_plain* plain) {
  clear_error();
  delete plain;
}

radicle_status radicle_collision_plain_body_count(const radicle_collision_plain* plain, size_t* out_count) {
  clear_error();
  if (!plain || !out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plain collision and out_count are required");
  *out_count = plain->value.bodies.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_collision_plain_read_body(const radicle_collision_plain* plain,  size_t index, 
    radicle_collision_plain_body* out_body) {
  clear_error();
  if (!plain || !out_body) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plain collision and out_body are required");
  if (index >= plain->value.bodies.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "collision body index is out of range");
  const auto& body = plain->value.bodies[index];
  *out_body = radicle_collision_plain_body{};
  out_body->collision_index = body.system;
  out_body->body = body.body;
  out_body->layer = body.layer;
  out_body->dynamic = body.dynamic ? 1 : 0;
  out_body->trigger_type = body.trigger_type;
  out_body->has_mass = body.has_mass ? 1 : 0;
  out_body->mass = body.mass;
  out_body->has_center_of_mass = body.has_center_of_mass ? 1 : 0;
  std::copy(body.center_of_mass.begin(), body.center_of_mass.end(), out_body->center_of_mass);
  std::copy(body.origin.begin(), body.origin.end(), out_body->origin);
  std::copy(body.basis.begin(), body.basis.end(), out_body->basis);
  out_body->first_shape = body.first_shape;
  out_body->shape_count = body.shape_count;
  out_body->skipped_shapes = body.skipped_shapes;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_collision_plain_body_physics(const radicle_collision_plain* plain, size_t index,
    radicle_collision_plain_physics* out_physics) {
  clear_error();
  if (!plain || !out_physics) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plain collision and out_physics are required");
  if (index >= plain->value.bodies.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "collision body index is out of range");
  const auto& body = plain->value.bodies[index];
  *out_physics = radicle_collision_plain_physics{};
  out_physics->friction = body.friction;
  out_physics->static_friction = body.static_friction;
  out_physics->restitution = body.restitution;
  out_physics->has_motion = body.has_motion ? 1 : 0;
  out_physics->gravity_factor = body.gravity_factor;
  out_physics->linear_damping = body.linear_damping;
  out_physics->angular_damping = body.angular_damping;
  out_physics->max_linear_velocity = body.max_linear_velocity;
  out_physics->max_angular_velocity = body.max_angular_velocity;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_collision_plain_body_owner(const radicle_collision_plain* plain,  size_t index, 
    int32_t* out_owner_block,  int32_t* out_target_node,  float* out_translation,  float* out_rotation, 
    float* out_scale) {
  clear_error();
  if (!radicle_c_detail::all_present(plain, out_owner_block, out_target_node, out_translation, out_rotation, out_scale))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plain collision and every output are required");
  if (index >= plain->value.bodies.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "collision body index is out of range");
  const auto& body = plain->value.bodies[index];
  *out_owner_block = body.has_owner ? body.owner_block : -1;
  *out_target_node = body.has_owner ? body.owner_target_node : -1;
  std::copy(body.owner_transform.translation.begin(), body.owner_transform.translation.end(), out_translation);
  std::copy(body.owner_transform.rotation.begin(), body.owner_transform.rotation.end(), out_rotation);
  *out_scale = body.owner_transform.scale;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_collision_plain_shape_count(const radicle_collision_plain* plain, size_t* out_count) {
  clear_error();
  if (!plain || !out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plain collision and out_count are required");
  *out_count = plain->value.shapes.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_collision_plain_read_shape(const radicle_collision_plain* plain,  size_t index, 
    radicle_collision_plain_shape* out_shape) {
  clear_error();
  if (!out_shape) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_shape is required");
  radicle_status status = RADICLE_STATUS_OK;
  const auto* shape = find_shape(plain, index, status);
  if (!shape) return status;
  *out_shape = radicle_collision_plain_shape{};
  out_shape->collision_index = shape->system;
  out_shape->body = shape->body;
  out_shape->kind = static_cast<uint32_t>(shape->kind);
  out_shape->material = shape->material;
  std::copy(shape->origin.begin(), shape->origin.end(), out_shape->origin);
  std::copy(shape->basis.begin(), shape->basis.end(), out_shape->basis);
  std::copy(shape->half_extents.begin(), shape->half_extents.end(), out_shape->half_extents);
  out_shape->radius = shape->radius;
  std::copy(shape->point_a.begin(), shape->point_a.end(), out_shape->point_a);
  std::copy(shape->point_b.begin(), shape->point_b.end(), out_shape->point_b);
  out_shape->margin = shape->margin;
  out_shape->point_count = shape->points.size() / 3;
  out_shape->triangle_count = shape->indices.size() / 3;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_collision_plain_shape_points(const radicle_collision_plain* plain,  size_t index, 
    float** out_values,  size_t* out_count) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* shape = find_shape(plain, index, status);
  if (!shape) return status;
  return copy_out(shape->points, out_values, out_count, k_float_messages);
}

radicle_status radicle_collision_plain_shape_indices(const radicle_collision_plain* plain,  size_t index, 
    uint32_t** out_values,  size_t* out_count) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* shape = find_shape(plain, index, status);
  if (!shape) return status;
  return copy_out(shape->indices, out_values, out_count, k_index_messages);
}

radicle_status radicle_collision_plain_shape_triangle_materials(const radicle_collision_plain* plain,  size_t index, 
    uint32_t** out_values,  size_t* out_count) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* shape = find_shape(plain, index, status);
  if (!shape) return status;
  return copy_out(shape->triangle_materials, out_values, out_count, k_index_messages);
}

radicle_status radicle_collision_plain_counts(const radicle_collision_plain* plain,  uint32_t* out_skipped_shapes, 
    uint32_t* out_undecodable_systems) {
  clear_error();
  if (!radicle_c_detail::all_present(plain, out_skipped_shapes, out_undecodable_systems))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plain collision and both outputs are required");
  *out_skipped_shapes = plain->value.skipped_shapes;
  *out_undecodable_systems = plain->value.undecodable_systems;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_collision_plain_body_details_read(const radicle_collision_plain* plain, size_t index,
    radicle_collision_plain_body_details* out_details) {
  clear_error();
  if (!plain || !out_details) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plain collision and out_details are required");
  if (index >= plain->value.bodies.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "collision body index is out of range");
  const auto& body = plain->value.bodies[index];
  *out_details = radicle_collision_plain_body_details{};
  out_details->packed_filter = body.packed_filter;
  out_details->layer = body.layer;
  out_details->biped_part = body.biped_part;
  out_details->no_collide_cc = body.no_collide_cc ? 1 : 0;
  out_details->system_group = body.system_group;
  out_details->flags = body.flags;
  out_details->quality = body.quality;
  out_details->material_slot = body.material_slot;
  out_details->material_flags = body.material_flags;
  out_details->resolved_material_crc = body.resolved_material_crc;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_collision_plain_body_inertia(const radicle_collision_plain* plain, size_t index,
    radicle_collision_plain_inertia* out_inertia) {
  clear_error();
  if (!plain || !out_inertia) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plain collision and out_inertia are required");
  if (index >= plain->value.bodies.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "collision body index is out of range");
  return guard_exceptions("unknown exception while reading collision body inertia", [&] {
    const auto& body = plain->value.bodies[index];
    *out_inertia = radicle_collision_plain_inertia{};
    out_inertia->has_inertia = body.has_inertia ? 1 : 0;
    if (body.has_inertia) {
      out_inertia->inverse_mass = body.inverse_mass;
      out_inertia->mass = body.inertia_mass;
      out_inertia->density = body.density;
      std::copy(body.inverse_inertia.begin(), body.inverse_inertia.end(), out_inertia->inverse_inertia);
      std::copy(body.inertia_orientation.begin(), body.inertia_orientation.end(), out_inertia->inertia_orientation);
      out_inertia->motion_properties_id = body.motion_properties_id;
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_collision_plain_body_owner_count(const radicle_collision_plain* plain, size_t index,
    size_t* out_count) {
  clear_error();
  if (!plain || !out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plain collision and out_count are required");
  if (index >= plain->value.bodies.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "collision body index is out of range");
  *out_count = plain->value.bodies[index].owners.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_collision_plain_body_owner_read(const radicle_collision_plain* plain, size_t body_index,
    size_t owner_index, radicle_collision_plain_owner_info* out_owner) {
  clear_error();
  if (!plain || !out_owner) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plain collision and out_owner are required");
  if (body_index >= plain->value.bodies.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "collision body index is out of range");
  }
  const auto& owners = plain->value.bodies[body_index].owners;
  if (owner_index >= owners.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "collision owner index is out of range");
  }
  return guard_exceptions("unknown exception while reading collision body owner", [&] {
    const auto& owner = owners[owner_index];
    *out_owner = radicle_collision_plain_owner_info{};
    out_owner->owner_block = owner.owner_block;
    out_owner->target_node = owner.target_node;
    out_owner->flags = owner.flags;
    std::copy(owner.transform.translation.begin(), owner.transform.translation.end(), out_owner->translation);
    std::copy(owner.transform.rotation.begin(), owner.transform.rotation.end(), out_owner->rotation);
    out_owner->scale = owner.transform.scale;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_collision_plain_constraint_count(const radicle_collision_plain* plain, size_t* out_count) {
  clear_error();
  if (!plain || !out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plain collision and out_count are required");
  *out_count = plain->value.constraints.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_collision_plain_read_constraint(const radicle_collision_plain* plain, size_t index,
    radicle_collision_plain_constraint* out_constraint) {
  clear_error();
  if (!plain || !out_constraint) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plain collision and out_constraint are required");
  }
  if (index >= plain->value.constraints.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "collision constraint index is out of range");
  }
  return guard_exceptions("unknown exception while reading collision constraint", [&] {
    const auto& c = plain->value.constraints[index];
    *out_constraint = radicle_collision_plain_constraint{};
    out_constraint->collision_index = c.system;
    out_constraint->child_body = c.child_body;
    out_constraint->parent_body = c.parent_body;
    out_constraint->breakable = c.breakable ? 1 : 0;
    out_constraint->break_threshold = c.break_threshold;
    out_constraint->has_frames = c.has_frames ? 1 : 0;
    std::copy(c.pivot_a.begin(), c.pivot_a.end(), out_constraint->pivot_a);
    std::copy(c.pivot_b.begin(), c.pivot_b.end(), out_constraint->pivot_b);
    std::copy(c.rotation_a.begin(), c.rotation_a.end(), out_constraint->rotation_a);
    std::copy(c.rotation_b.begin(), c.rotation_b.end(), out_constraint->rotation_b);
    auto copy_ang = [](const fo4::nif::HknpAngularLimit& src) {
      return radicle_collision_plain_angular_limit{src.present ? uint8_t{1} : uint8_t{0}, src.min, src.max, src.tau};
    };
    out_constraint->twist = copy_ang(c.twist);
    out_constraint->cone = copy_ang(c.cone);
    out_constraint->plane = copy_ang(c.plane);
    out_constraint->hinge = copy_ang(c.hinge);
    out_constraint->friction = c.friction;
    out_constraint->motor_enabled = c.motor_enabled ? 1 : 0;
    out_constraint->linear_limit = radicle_collision_plain_linear_limit{
        c.linear_limit.present ? uint8_t{1} : uint8_t{0}, c.linear_limit.min, c.linear_limit.max, c.linear_limit.tau};
    out_constraint->linear_motor_enabled = c.linear_motor_enabled ? 1 : 0;
    out_constraint->setup_stabilization = c.setup_stabilization ? 1 : 0;
    out_constraint->ball_socket_method = c.ball_socket_method;
    out_constraint->unread_atom = c.unread_atom;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_collision_plain_constraint_kind(const radicle_collision_plain* plain, size_t index,
    uint8_t** out_bytes, size_t* out_size) {
  clear_error();
  radicle_c_detail::zero_outs(out_bytes, out_size);
  if (!plain || !out_bytes || !out_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plain collision, out_bytes and out_size are required");
  }
  if (index >= plain->value.constraints.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "collision constraint index is out of range");
  }
  return guard_exceptions("unknown exception while reading collision constraint kind", [&] {
    return copy_out_bytes(plain->value.constraints[index].kind, out_bytes, out_size,
                          {"out_bytes and out_size are required", "failed to allocate constraint kind"});
  });
}

radicle_status radicle_collision_plain_bone_count(const radicle_collision_plain* plain, size_t* out_count) {
  clear_error();
  if (!plain || !out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plain collision and out_count are required");
  *out_count = plain->value.bones.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_collision_plain_read_bone(const radicle_collision_plain* plain, size_t index,
    radicle_collision_plain_bone* out_bone) {
  clear_error();
  if (!plain || !out_bone) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plain collision and out_bone are required");
  if (index >= plain->value.bones.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "collision bone index is out of range");
  }
  return guard_exceptions("unknown exception while reading collision bone", [&] {
    const auto& b = plain->value.bones[index];
    *out_bone = radicle_collision_plain_bone{};
    out_bone->collision_index = b.system;
    out_bone->parent = b.parent;
    std::copy(b.translation.begin(), b.translation.end(), out_bone->translation);
    out_bone->translation_w = b.translation_w;
    std::copy(b.rotation.begin(), b.rotation.end(), out_bone->rotation);
    std::copy(b.scale.begin(), b.scale.end(), out_bone->scale);
    out_bone->scale_w = b.scale_w;
    out_bone->lock_translation = b.lock_translation ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_collision_plain_body_material(const radicle_collision_plain* plain, size_t index,
    radicle_collision_plain_material* out_material) {
  clear_error();
  if (!plain || !out_material) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plain collision and out_material are required");
  }
  if (index >= plain->value.bodies.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "collision body index is out of range");
  }
  return guard_exceptions("unknown exception while reading collision body material", [&] {
    const auto& body = plain->value.bodies[index];
    *out_material = radicle_collision_plain_material{};
    out_material->trigger_manifold_tolerance = body.trigger_manifold_tolerance;
    out_material->friction_combine_policy = body.friction_combine_policy;
    out_material->restitution_combine_policy = body.restitution_combine_policy;
    out_material->welding_tolerance = body.welding_tolerance;
    out_material->max_contact_impulse = body.max_contact_impulse;
    out_material->fraction_of_clipped_impulse_to_apply = body.fraction_of_clipped_impulse_to_apply;
    out_material->mass_changer_category = body.mass_changer_category;
    out_material->mass_changer_heavy_object_factor = body.mass_changer_heavy_object_factor;
    out_material->soft_contact_force_factor = body.soft_contact_force_factor;
    out_material->soft_contact_damp_factor = body.soft_contact_damp_factor;
    out_material->soft_contact_separation_velocity = body.soft_contact_separation_velocity;
    out_material->surface_velocity_object =
        body.surface_velocity_object == fo4::nif::k_no_object
            ? int64_t{-1}
            : static_cast<int64_t>(body.surface_velocity_object);
    out_material->disabling_collisions_between_cvx_cvx_dynamic_objects_distance =
        body.disabling_collisions_between_cvx_cvx_dynamic_objects_distance;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_collision_plain_shape_flags(const radicle_collision_plain* plain, size_t index,
    uint32_t* out_flags) {
  clear_error();
  if (!out_flags) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_flags is required");
  *out_flags = 0;
  return guard_exceptions("unknown exception while reading collision shape flags", [&] {
    radicle_status status = RADICLE_STATUS_OK;
    const auto* shape = find_shape(plain, index, status);
    if (!shape) return status;
    *out_flags = shape->shape_flags;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_collision_plain_unsupported_shape_count(const radicle_collision_plain* plain,
    size_t* out_count) {
  clear_error();
  if (!plain || !out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plain collision and out_count are required");
  return guard_exceptions("unknown exception while reading unsupported shape count", [&] {
    *out_count = plain->value.unsupported_shapes.size();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_collision_plain_unsupported_shape_at(const radicle_collision_plain* plain, size_t index,
    uint32_t* out_collision_index, size_t* out_object, uint8_t** out_class_bytes, size_t* out_class_size) {
  clear_error();
  radicle_c_detail::zero_outs(out_collision_index, out_object, out_class_bytes, out_class_size);
  if (!radicle_c_detail::all_present(plain, out_collision_index, out_object, out_class_bytes, out_class_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                "plain collision, out_collision_index, out_object, out_class_bytes and out_class_size are required");
  }
  if (index >= plain->value.unsupported_shapes.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unsupported shape index is out of range");
  }
  return guard_exceptions("unknown exception while reading unsupported collision shape", [&] {
    const auto& entry = plain->value.unsupported_shapes[index];
    *out_collision_index = entry.system;
    *out_object = entry.object;
    return copy_out_bytes(entry.class_name, out_class_bytes, out_class_size,
                          {"out_class_bytes and out_class_size are required", "failed to allocate unsupported shape class"});
  });
}

radicle_status radicle_collision_plain_system_bone_to_body_count(const radicle_collision_plain* plain,
    uint32_t collision_index, size_t* out_count) {
  clear_error();
  if (!plain || !out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plain collision and out_count are required");
  if (collision_index >= plain->value.bone_to_body.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "collision system index is out of range");
  }
  *out_count = plain->value.bone_to_body[collision_index].size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_collision_plain_system_bone_to_body_at(const radicle_collision_plain* plain,
    uint32_t collision_index, size_t index, int32_t* out_body) {
  clear_error();
  if (!plain || !out_body) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plain collision and out_body are required");
  if (collision_index >= plain->value.bone_to_body.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "collision system index is out of range");
  }
  const auto& map = plain->value.bone_to_body[collision_index];
  if (index >= map.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bone-to-body index is out of range");
  }
  *out_body = map[index];
  return RADICLE_STATUS_OK;
}

}

// --- c_api_hkx_scalar.cpp ---
struct radicle_hkx_scalar_list {
  std::vector<fo4::hkx::HkxScalarMember> rows;
};

namespace {

using namespace radicle_c_detail;
using fo4::hkx::HkxScalarStatus;

constexpr CopyMessages k_string{"out_bytes and out_size are required", "failed to allocate an HKX scalar string"};

radicle_status refuse(HkxScalarStatus status, const std::string& why) {
  radicle_status code = RADICLE_STATUS_INVALID_ARGUMENT;
  switch (status) {
    case HkxScalarStatus::Ok:
      return RADICLE_STATUS_OK;
    case HkxScalarStatus::BadPackfile:
      code = RADICLE_STATUS_PARSE_ERROR;
      break;
    case HkxScalarStatus::NoObject:
    case HkxScalarStatus::NoMember:
      code = RADICLE_STATUS_NOT_FOUND;
      break;
    case HkxScalarStatus::VerifyFailed:
      code = RADICLE_STATUS_INTERNAL_ERROR;
      break;
    default:
      break;
  }
  const std::string message = std::string(fo4::hkx::hkx_scalar_status_name(status)) + ": " + why;
  return fail(code, message.c_str());
}

const fo4::hkx::HkxScalarMember* row_at(const radicle_hkx_scalar_list* list, size_t index, radicle_status& status) {
  if (!list) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "list is required");
    return nullptr;
  }
  if (index >= list->rows.size()) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "scalar member index is out of range");
    return nullptr;
  }
  return &list->rows[index];
}

}  // namespace

extern "C" {

radicle_status radicle_hkx_scalar_list_read(const uint8_t* bytes,  size_t size,  size_t object_index, 
    radicle_hkx_scalar_list** out_list) {
  clear_error();
  if (out_list) *out_list = nullptr;
  if (!bytes || size == 0 || !out_list) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and out_list are required");
  return guard_exceptions("unknown exception while listing HKX scalar members", [&] {
    auto list = std::make_unique<radicle_hkx_scalar_list>();
    std::string why;
    const auto status = fo4::hkx::list_scalar_members(
        radicle_c_detail::as_bytes(bytes, size), object_index, list->rows, why);
    if (status != HkxScalarStatus::Ok) return refuse(status, why);
    *out_list = list.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_hkx_scalar_list_destroy(radicle_hkx_scalar_list* list) {
  clear_error();
  delete list;
}

radicle_status radicle_hkx_scalar_list_count(const radicle_hkx_scalar_list* list, size_t* out_count) {
  clear_error();
  if (out_count) *out_count = 0;
  if (!list || !out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "list and out_count are required");
  *out_count = list->rows.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_hkx_scalar_list_read_info(const radicle_hkx_scalar_list* list,  size_t index, 
    radicle_hkx_scalar_info* out_info) {
  clear_error();
  if (out_info) *out_info = radicle_hkx_scalar_info{};
  radicle_status status = RADICLE_STATUS_OK;
  const auto* row = row_at(list, index, status);
  if (!row) return status;
  if (!out_info) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info is required");
  radicle_hkx_scalar_info info{};
  info.kind = static_cast<int32_t>(row->kind);
  info.is_enum = row->is_enum ? 1 : 0;
  info.is_flags = row->is_flags ? 1 : 0;
  info.offset = row->offset;
  info.size = row->size;
  *out_info = info;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_hkx_scalar_list_text(const radicle_hkx_scalar_list* list,  size_t index,  int32_t which, 
    uint8_t** out_bytes,  size_t* out_size) {
  clear_error();
  radicle_c_detail::zero_outs(out_bytes, out_size);
  radicle_status status = RADICLE_STATUS_OK;
  const auto* row = row_at(list, index, status);
  if (!row) return status;
  const std::string* text = nullptr;
  switch (which) {
    case 0: text = &row->name; break;
    case 1: text = &row->type; break;
    case 2: text = &row->value; break;
    case 3: text = &row->enum_name; break;
    default: return fail(RADICLE_STATUS_INVALID_ARGUMENT, "which must be 0 to 3");
  }
  return radicle_c_detail::copy_out_bytes(*text, out_bytes, out_size, k_string);
}

radicle_status radicle_hkx_set_scalar(const uint8_t* bytes,  size_t size,  size_t object_index,  const char* member, 
    const char* value,  uint8_t** out_bytes,  size_t* out_size) {
  clear_error();
  radicle_c_detail::zero_outs(out_bytes, out_size);
  if (!bytes || size == 0 || !member || !value || !out_bytes || !out_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size, member, value, out_bytes and out_size are required");
  }
  return guard_exceptions("unknown exception while writing an HKX scalar member", [&] {
    std::vector<std::byte> produced;
    std::string why;
    const auto status = fo4::hkx::set_scalar_member(
        radicle_c_detail::as_bytes(bytes, size), object_index, member, value,
        produced, why);
    if (status != HkxScalarStatus::Ok) return refuse(status, why);
    return radicle_c_detail::copy_out_bytes(produced, out_bytes, out_size, k_string);
  });
}

}  // extern "C"

// --- c_api_nif_segments.cpp ---
namespace {

using namespace radicle_c_detail;

constexpr const char* k_segment_type = "BSSubIndexTriShape";
constexpr CopyMessages k_cut_offsets{"out_values and out_count are required", "failed to allocate segment cut offsets"};
constexpr CopyMessages k_ssf_file{"out_bytes and out_size are required", "failed to allocate a segment ssf path"};

// Invariant: a non-segment block is NOT_FOUND and a block past the file is INVALID_ARGUMENT, both before the reader runs.
template <typename Body>
radicle_status with_table(const radicle_nif* nif, uint32_t block, const char* what, Body body) {
  clear_error();
  if (!nif) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif is required");
  if (block >= nif->file.blocks().size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "block index is out of range");
  if (nif->file.blocks()[block].type != k_segment_type) return fail(RADICLE_STATUS_NOT_FOUND, "block is not a BSSubIndexTriShape");
  return guard_exceptions(what, [&] {
    const std::lock_guard lock(nif->segment_mutex);
    auto found = nif->segments.find(block);
    if (found == nif->segments.end()) found = nif->segments.emplace(block, fo4::nif::read_segments(nif->file, block)).first;
    return body(found->second);
  });
}

radicle_status invalid(const char* message) { return fail(RADICLE_STATUS_INVALID_ARGUMENT, message); }

}  // namespace

extern "C" {

radicle_status radicle_nif_read_segments(const radicle_nif* nif, uint32_t block, radicle_nif_segment_table* out_table) {
  if (!out_table) return invalid("out_table is required");
  *out_table = {};
  return with_table(nif, block, "unknown exception while reading a segment table", [&](const auto& table) {
    radicle_nif_segment_table out{};
    out.primitives = table.primitives;
    out.total_segments = table.total_segments;
    out.segment_count = table.segments.size();
    out.segment_start_count = table.segment_starts.size();
    out.user_data_count = table.user_data.size();
    *out_table = out;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_nif_read_segment(const radicle_nif* nif,  uint32_t block,  size_t segment, 
    radicle_nif_segment* out_segment) {
  if (!out_segment) return invalid("out_segment is required");
  *out_segment = {};
  return with_table(nif, block, "unknown exception while reading a segment", [&](const auto& table) {
    if (segment >= table.segments.size()) return invalid("segment index is out of range");
    const auto& source = table.segments[segment];
    radicle_nif_segment out{};
    out.start_index = source.start_index;
    out.primitives = source.primitives;
    out.parent_array_index = source.parent_array_index;
    out.sub_segment_count = source.sub_segments.size();
    *out_segment = out;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_nif_read_sub_segment(const radicle_nif* nif,  uint32_t block,  size_t segment, 
    size_t sub_segment,  radicle_nif_sub_segment* out_sub_segment) {
  if (!out_sub_segment) return invalid("out_sub_segment is required");
  *out_sub_segment = {};
  return with_table(nif, block, "unknown exception while reading a sub-segment", [&](const auto& table) {
    if (segment >= table.segments.size()) return invalid("segment index is out of range");
    const auto& subs = table.segments[segment].sub_segments;
    if (sub_segment >= subs.size()) return invalid("sub-segment index is out of range");
    radicle_nif_sub_segment out{};
    out.start_index = subs[sub_segment].start_index;
    out.primitives = subs[sub_segment].primitives;
    out.parent_array_index = subs[sub_segment].parent_array_index;
    out.unused = subs[sub_segment].unused;
    *out_sub_segment = out;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_nif_segment_start(const radicle_nif* nif, uint32_t block, size_t index, uint32_t* out_start) {
  if (!out_start) return invalid("out_start is required");
  *out_start = 0;
  return with_table(nif, block, "unknown exception while reading a segment start", [&](const auto& table) {
    if (index >= table.segment_starts.size()) return invalid("segment start index is out of range");
    *out_start = table.segment_starts[index];
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_nif_read_segment_user_data(const radicle_nif* nif,  uint32_t block,  size_t index, 
    radicle_nif_segment_user_data* out_user_data) {
  if (!out_user_data) return invalid("out_user_data is required");
  *out_user_data = {};
  return with_table(nif, block, "unknown exception while reading segment user data", [&](const auto& table) {
    if (index >= table.user_data.size()) return invalid("segment user data index is out of range");
    const auto& source = table.user_data[index];
    radicle_nif_segment_user_data out{};
    out.user_index = source.user_index;
    out.bone_id = source.bone_id;
    out.cut_offset_count = source.cut_offsets.size();
    *out_user_data = out;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_nif_segment_cut_offsets(const radicle_nif* nif,  uint32_t block,  size_t index, 
    float** out_values,  size_t* out_count) {
  if (!out_values || !out_count) return invalid("out_values and out_count are required");
  radicle_c_detail::zero_outs(out_values, out_count);
  return with_table(nif, block, "unknown exception while reading segment cut offsets", [&](const auto& table) {
    if (index >= table.user_data.size()) return invalid("segment user data index is out of range");
    return copy_out(table.user_data[index].cut_offsets, out_values, out_count, k_cut_offsets);
  });
}

radicle_status radicle_nif_segment_ssf_file(const radicle_nif* nif,  uint32_t block,  uint8_t** out_bytes, 
    size_t* out_size) {
  if (!out_bytes || !out_size) return invalid("out_bytes and out_size are required");
  radicle_c_detail::zero_outs(out_bytes, out_size);
  return with_table(nif, block, "unknown exception while reading a segment ssf file", [&](const auto& table) {
    return radicle_c_detail::copy_out_bytes(table.ssf_file, out_bytes, out_size, k_ssf_file);
  });
}

}
