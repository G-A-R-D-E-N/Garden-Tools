#include "fo4/c_api_hkx_behavior.h"
#include "fo4/c_api_nif_anim.h"

#include "c_api_hkx_internal.hpp"
#include "../core/c_api_internal.hpp"

#include "fo4/hkx/skeleton.hpp"
#include "fo4/nif/anim.hpp"
#include "fo4/nif/nif.hpp"

#include <map>
#include <memory>
#include <mutex>

// --- c_api_hkx_ik.cpp ---
namespace {

using namespace radicle_c_detail;
using fo4::hkx::HkxFootIkGains;
using fo4::hkx::HkxIkModel;
using radicle_hkx_detail::need;

constexpr CopyMessages k_string{"out_bytes and out_size are required", "failed to allocate an HKX IK string"};

const HkxIkModel* ik_of(const radicle_hkx* hkx, radicle_status& status) {
  return need(hkx, &radicle_hkx::ik, "IK model", status);
}

void copy_vec4(const std::array<float, 4>& src, float (&dst)[4]) {
  std::memcpy(dst, src.data(), sizeof dst);
}

radicle_hkx_foot_ik_gains to_c_gains(const HkxFootIkGains& g) {
  radicle_hkx_foot_ik_gains out{};
  out.on_off_gain = g.on_off_gain;
  out.ground_ascending_gain = g.ground_ascending_gain;
  out.ground_descending_gain = g.ground_descending_gain;
  out.foot_planted_gain = g.foot_planted_gain;
  out.foot_raised_gain = g.foot_raised_gain;
  out.foot_locking_gain = g.foot_locking_gain;
  out.world_from_model_feedback_gain = g.world_from_model_feedback_gain;
  out.error_up_down_bias = g.error_up_down_bias;
  out.align_world_from_model_gain = g.align_world_from_model_gain;
  out.hip_orientation_gain = g.hip_orientation_gain;
  out.max_knee_angle_difference = g.max_knee_angle_difference;
  out.ankle_orientation_gain = g.ankle_orientation_gain;
  return out;
}

template <typename Row>
const Row* row_of(const radicle_hkx* hkx,
                  std::vector<Row> HkxIkModel::*table,
                  size_t index,
                  const char* what,
                  radicle_status& status) {
  const HkxIkModel* model = ik_of(hkx, status);
  if (!model) return nullptr;
  return checked_at(model->*table, index, what, status);
}

template <typename Row, typename Info, typename Fill>
radicle_status read_row(const radicle_hkx* hkx,
                        std::vector<Row> HkxIkModel::*table,
                        size_t index,
                        const char* what,
                        Info* out_info,
                        Fill fill) {
  return guard_exceptions("unknown exception while reading HKX IK data", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const Row* row = row_of(hkx, table, index, what, status);
    if (!row) return status;
    if (!out_info) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info is required");
    Info info{};
    fill(*row, info);
    *out_info = info;
    return RADICLE_STATUS_OK;
  });
}

template <typename Row>
radicle_status read_text(const radicle_hkx* hkx,
                         std::vector<Row> HkxIkModel::*table,
                         size_t index,
                         const char* what,
                         std::string Row::*field,
                         uint8_t** out_bytes,
                         size_t* out_size) {
  return guard_exceptions("unknown exception while reading HKX IK string", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const Row* row = row_of(hkx, table, index, what, status);
    if (!row) return status;
    return copy_out_bytes(row->*field, out_bytes, out_size, k_string);
  });
}

}  // namespace

extern "C" {

radicle_status radicle_hkx_ik_read_summary(const radicle_hkx* hkx, radicle_hkx_ik_summary* out_summary) {
  return guard_exceptions("unknown exception while reading HKX IK summary", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const HkxIkModel* model = ik_of(hkx, status);
    if (!model) return status;
    if (!out_summary) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_summary is required");
    radicle_hkx_ik_summary out{};
    out.foot_ik_driver_count = model->foot_ik_drivers.size();
    out.foot_ik_leg_count = model->foot_ik_legs.size();
    out.foot_ik_controls_count = model->foot_ik_controls.size();
    out.foot_ik_control_leg_count = model->foot_ik_control_legs.size();
    out.look_at_count = model->look_at_modifiers.size();
    out.bs_look_at_count = model->bs_look_at_modifiers.size();
    out.bs_look_at_bone_count = model->bs_look_at_bones.size();
    out.hand_ik_driver_count = model->hand_ik_drivers.size();
    out.hand_ik_hand_count = model->hand_ik_hands.size();
    out.hand_ik_controls_count = model->hand_ik_controls.size();
    out.hand_ik_control_hand_count = model->hand_ik_control_hands.size();
    *out_summary = out;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_hkx_foot_ik_driver_read(const radicle_hkx* hkx,  size_t index, 
    radicle_hkx_foot_ik_driver_info* out_info) {
  return read_row(hkx, &HkxIkModel::foot_ik_drivers, index, "foot IK driver", out_info,
                  [](const auto& src, radicle_hkx_foot_ik_driver_info& dst) {
                    dst.object = src.object;
                    dst.kind = static_cast<int32_t>(src.kind);
                    dst.enable = src.enable ? 1 : 0;
                    dst.has_gains = src.has_gains ? 1 : 0;
                    dst.gains = to_c_gains(src.gains);
                    dst.raycast_distance_up = src.raycast_distance_up;
                    dst.raycast_distance_down = src.raycast_distance_down;
                    dst.original_ground_height_ms = src.original_ground_height_ms;
                    dst.vertical_offset = src.vertical_offset;
                    dst.collision_filter_info = src.collision_filter_info;
                    dst.forward_align_fraction = src.forward_align_fraction;
                    dst.sideways_align_fraction = src.sideways_align_fraction;
                    dst.sideways_sample_width = src.sideways_sample_width;
                    dst.lock_feet_when_planted = src.lock_feet_when_planted ? 1 : 0;
                    dst.use_character_up_vector = src.use_character_up_vector ? 1 : 0;
                    dst.is_quadruped_narrow = src.is_quadruped_narrow ? 1 : 0;
                    dst.keep_source_foot_end_above_ground = src.keep_source_foot_end_above_ground ? 1 : 0;
                    dst.align_mode = src.align_mode;
                    dst.first_leg = src.first_leg;
                    dst.leg_count = src.leg_count;
                  });
}

radicle_status radicle_hkx_foot_ik_driver_name(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_text(hkx, &HkxIkModel::foot_ik_drivers, index, "foot IK driver", &fo4::hkx::HkxFootIkDriver::name, out_bytes, out_size);
}

radicle_status radicle_hkx_foot_ik_leg_read(const radicle_hkx* hkx,  size_t index, 
    radicle_hkx_foot_ik_leg_info* out_info) {
  return read_row(hkx, &HkxIkModel::foot_ik_legs, index, "foot IK leg", out_info,
                  [](const auto& src, radicle_hkx_foot_ik_leg_info& dst) {
                    dst.driver = src.driver;
                    copy_vec4(src.knee_axis_ls, dst.knee_axis_ls);
                    copy_vec4(src.foot_end_ls, dst.foot_end_ls);
                    dst.foot_planted_ankle_height_ms = src.foot_planted_ankle_height_ms;
                    dst.foot_raised_ankle_height_ms = src.foot_raised_ankle_height_ms;
                    dst.max_ankle_height_ms = src.max_ankle_height_ms;
                    dst.min_ankle_height_ms = src.min_ankle_height_ms;
                    dst.max_knee_angle_degrees = src.max_knee_angle_degrees;
                    dst.min_knee_angle_degrees = src.min_knee_angle_degrees;
                    dst.max_ankle_angle_degrees = src.max_ankle_angle_degrees;
                    dst.hip_index = src.hip_index;
                    dst.hip_sibling_index = src.hip_sibling_index;
                    dst.knee_index = src.knee_index;
                    dst.knee_sibling_index = src.knee_sibling_index;
                    dst.ankle_index = src.ankle_index;
                  });
}

radicle_status radicle_hkx_foot_ik_controls_read(const radicle_hkx* hkx,  size_t index, 
    radicle_hkx_foot_ik_controls_info* out_info) {
  return read_row(hkx, &HkxIkModel::foot_ik_controls, index, "foot IK controls", out_info,
                  [](const auto& src, radicle_hkx_foot_ik_controls_info& dst) {
                    dst.object = src.object;
                    dst.enable = src.enable ? 1 : 0;
                    dst.gains = to_c_gains(src.gains);
                    copy_vec4(src.error_out_translation, dst.error_out_translation);
                    copy_vec4(src.align_with_ground_rotation, dst.align_with_ground_rotation);
                    dst.first_leg = src.first_leg;
                    dst.leg_count = src.leg_count;
                  });
}

radicle_status radicle_hkx_foot_ik_controls_name(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_text(hkx, &HkxIkModel::foot_ik_controls, index, "foot IK controls", &fo4::hkx::HkxFootIkControls::name, out_bytes, out_size);
}

radicle_status radicle_hkx_foot_ik_control_leg_read(const radicle_hkx* hkx,  size_t index, 
    radicle_hkx_foot_ik_control_leg_info* out_info) {
  return read_row(hkx, &HkxIkModel::foot_ik_control_legs, index, "foot IK control leg", out_info,
                  [](const auto& src, radicle_hkx_foot_ik_control_leg_info& dst) {
                    dst.controls = src.controls;
                    copy_vec4(src.ground_position, dst.ground_position);
                    dst.vertical_error = src.vertical_error;
                    dst.hit_something = src.hit_something ? 1 : 0;
                    dst.is_planted_ms = src.is_planted_ms ? 1 : 0;
                    dst.enabled = src.enabled ? 1 : 0;
                  });
}

radicle_status radicle_hkx_look_at_read(const radicle_hkx* hkx, size_t index, radicle_hkx_look_at_info* out_info) {
  return read_row(hkx, &HkxIkModel::look_at_modifiers, index, "look-at modifier", out_info,
                  [](const auto& src, radicle_hkx_look_at_info& dst) {
                    dst.object = src.object;
                    dst.enable = src.enable ? 1 : 0;
                    copy_vec4(src.target_ws, dst.target_ws);
                    copy_vec4(src.head_forward_ls, dst.head_forward_ls);
                    copy_vec4(src.neck_forward_ls, dst.neck_forward_ls);
                    copy_vec4(src.neck_right_ls, dst.neck_right_ls);
                    copy_vec4(src.eye_position_hs, dst.eye_position_hs);
                    dst.new_target_gain = src.new_target_gain;
                    dst.on_gain = src.on_gain;
                    dst.off_gain = src.off_gain;
                    dst.limit_angle_degrees = src.limit_angle_degrees;
                    dst.limit_angle_left = src.limit_angle_left;
                    dst.limit_angle_right = src.limit_angle_right;
                    dst.limit_angle_up = src.limit_angle_up;
                    dst.limit_angle_down = src.limit_angle_down;
                    dst.head_index = src.head_index;
                    dst.neck_index = src.neck_index;
                    dst.is_on = src.is_on ? 1 : 0;
                    dst.individual_limits_on = src.individual_limits_on ? 1 : 0;
                    dst.is_target_inside_limit_cone = src.is_target_inside_limit_cone ? 1 : 0;
                  });
}

radicle_status radicle_hkx_look_at_name(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes, size_t* out_size) {
  return read_text(hkx, &HkxIkModel::look_at_modifiers, index, "look-at modifier", &fo4::hkx::HkxLookAtModifier::name, out_bytes, out_size);
}

radicle_status radicle_hkx_bs_look_at_read(const radicle_hkx* hkx,  size_t index,  radicle_hkx_bs_look_at_info* out_info
    ) {
  return read_row(hkx, &HkxIkModel::bs_look_at_modifiers, index, "BSLookAtModifier", out_info,
                  [](const auto& src, radicle_hkx_bs_look_at_info& dst) {
                    dst.object = src.object;
                    dst.enable = src.enable ? 1 : 0;
                    dst.additive = src.additive ? 1 : 0;
                    dst.clamp_additive = src.clamp_additive ? 1 : 0;
                    dst.target_mode = src.target_mode;
                    dst.character_type = src.character_type;
                    dst.use_individual_limit_angles = src.use_individual_limit_angles ? 1 : 0;
                    dst.limit_angle_threshold_degrees = src.limit_angle_threshold_degrees;
                    dst.continue_look_outside_of_limit = src.continue_look_outside_of_limit ? 1 : 0;
                    dst.on_gain = src.on_gain;
                    dst.off_gain = src.off_gain;
                    dst.on_lead_in = src.on_lead_in;
                    dst.off_lead_in = src.off_lead_in;
                    dst.use_bone_gains = src.use_bone_gains ? 1 : 0;
                    dst.ref_pose_blend_gain = src.ref_pose_blend_gain;
                    copy_vec4(src.target_location, dst.target_location);
                    dst.first_bone = src.first_bone;
                    dst.bone_count = src.bone_count;
                  });
}

radicle_status radicle_hkx_bs_look_at_name(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_text(hkx, &HkxIkModel::bs_look_at_modifiers, index, "BSLookAtModifier", &fo4::hkx::HkxBsLookAtModifier::name, out_bytes, out_size);
}

radicle_status radicle_hkx_bs_look_at_bone_read(const radicle_hkx* hkx,  size_t index, 
    radicle_hkx_bs_look_at_bone_info* out_info) {
  return read_row(hkx, &HkxIkModel::bs_look_at_bones, index, "BSLookAtModifier bone", out_info,
                  [](const auto& src, radicle_hkx_bs_look_at_bone_info& dst) {
                    dst.modifier = src.modifier;
                    dst.role = static_cast<int32_t>(src.role);
                    dst.bone_index = src.bone_index;
                    copy_vec4(src.fwd_axis_ls, dst.fwd_axis_ls);
                    copy_vec4(src.up_axis_ls, dst.up_axis_ls);
                    dst.limit_angle_degrees = src.limit_angle_degrees;
                    dst.limit_angle_left = src.limit_angle_left;
                    dst.limit_angle_right = src.limit_angle_right;
                    dst.limit_angle_up = src.limit_angle_up;
                    dst.limit_angle_down = src.limit_angle_down;
                    dst.on_gain = src.on_gain;
                    dst.off_gain = src.off_gain;
                    dst.on_lead_in = src.on_lead_in;
                    dst.off_lead_in = src.off_lead_in;
                    dst.enabled = src.enabled ? 1 : 0;
                  });
}

radicle_status radicle_hkx_hand_ik_driver_read(const radicle_hkx* hkx,  size_t index, 
    radicle_hkx_hand_ik_driver_info* out_info) {
  return read_row(hkx, &HkxIkModel::hand_ik_drivers, index, "hand IK driver", out_info,
                  [](const auto& src, radicle_hkx_hand_ik_driver_info& dst) {
                    dst.object = src.object;
                    dst.kind = static_cast<int32_t>(src.kind);
                    dst.enable = src.enable ? 1 : 0;
                    dst.fade_in_out_curve = src.fade_in_out_curve;
                    dst.first_hand = src.first_hand;
                    dst.hand_count = src.hand_count;
                  });
}

radicle_status radicle_hkx_hand_ik_driver_name(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_text(hkx, &HkxIkModel::hand_ik_drivers, index, "hand IK driver", &fo4::hkx::HkxHandIkDriver::name, out_bytes, out_size);
}

radicle_status radicle_hkx_hand_ik_hand_read(const radicle_hkx* hkx,  size_t index, 
    radicle_hkx_hand_ik_hand_info* out_info) {
  return read_row(hkx, &HkxIkModel::hand_ik_hands, index, "hand IK hand", out_info,
                  [](const auto& src, radicle_hkx_hand_ik_hand_info& dst) {
                    dst.driver = src.driver;
                    copy_vec4(src.elbow_axis_ls, dst.elbow_axis_ls);
                    copy_vec4(src.back_hand_normal_ls, dst.back_hand_normal_ls);
                    copy_vec4(src.hand_offset_ls, dst.hand_offset_ls);
                    copy_vec4(src.hand_orientation_offset_ls, dst.hand_orientation_offset_ls);
                    dst.max_elbow_angle_degrees = src.max_elbow_angle_degrees;
                    dst.min_elbow_angle_degrees = src.min_elbow_angle_degrees;
                    dst.shoulder_index = src.shoulder_index;
                    dst.shoulder_sibling_index = src.shoulder_sibling_index;
                    dst.elbow_index = src.elbow_index;
                    dst.elbow_sibling_index = src.elbow_sibling_index;
                    dst.wrist_index = src.wrist_index;
                    dst.enforce_end_position = src.enforce_end_position ? 1 : 0;
                    dst.enforce_end_rotation = src.enforce_end_rotation ? 1 : 0;
                  });
}

radicle_status radicle_hkx_hand_ik_hand_local_frame_name(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_text(hkx, &HkxIkModel::hand_ik_hands, index, "hand IK hand", &fo4::hkx::HkxHandIkHand::local_frame_name, out_bytes, out_size);
}

radicle_status radicle_hkx_hand_ik_controls_read(const radicle_hkx* hkx,  size_t index, 
    radicle_hkx_hand_ik_controls_info* out_info) {
  return read_row(hkx, &HkxIkModel::hand_ik_controls, index, "hand IK controls", out_info,
                  [](const auto& src, radicle_hkx_hand_ik_controls_info& dst) {
                    dst.object = src.object;
                    dst.enable = src.enable ? 1 : 0;
                    dst.first_hand = src.first_hand;
                    dst.hand_count = src.hand_count;
                  });
}

radicle_status radicle_hkx_hand_ik_controls_name(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_text(hkx, &HkxIkModel::hand_ik_controls, index, "hand IK controls", &fo4::hkx::HkxHandIkControls::name, out_bytes, out_size);
}

radicle_status radicle_hkx_hand_ik_control_hand_read(const radicle_hkx* hkx,  size_t index, 
    radicle_hkx_hand_ik_control_hand_info* out_info) {
  return read_row(hkx, &HkxIkModel::hand_ik_control_hands, index, "hand IK control hand", out_info,
                  [](const auto& src, radicle_hkx_hand_ik_control_hand_info& dst) {
                    dst.controls = src.controls;
                    copy_vec4(src.target_position, dst.target_position);
                    copy_vec4(src.target_rotation, dst.target_rotation);
                    copy_vec4(src.target_normal, dst.target_normal);
                    dst.transform_on_fraction = src.transform_on_fraction;
                    dst.normal_on_fraction = src.normal_on_fraction;
                    dst.fade_in_duration = src.fade_in_duration;
                    dst.fade_out_duration = src.fade_out_duration;
                    dst.extrapolation_time_step = src.extrapolation_time_step;
                    dst.handle_change_speed = src.handle_change_speed;
                    dst.handle_change_mode = src.handle_change_mode;
                    dst.fix_up = src.fix_up ? 1 : 0;
                    dst.hand_index = src.hand_index;
                    dst.enable = src.enable ? 1 : 0;
                  });
}

}  // extern "C"

// --- c_api_nif_anim.cpp ---
namespace {

constexpr CopyMessages k_copy_messages{"out_bytes and out_size are required", "failed to allocate a NIF string"};

}  // namespace

struct radicle_nif_anim {
  fo4::nif::NifFile file;
  std::vector<fo4::nif::AnimSequence> sequences;
  std::vector<fo4::nif::AnimManager> managers;
  std::vector<fo4::nif::AnimBehaviourGraph> graphs;
  mutable std::mutex decode_mutex;
  // Invariant: one entry each; interpolators may share one key block, and text-key blocks are unbounded in number,
  // so retaining every decode would grow without bound until handle destruction.
  mutable std::pair<std::uint32_t, std::shared_ptr<const std::vector<fo4::nif::AnimTextKey>>> text_keys;
  mutable std::pair<std::uint32_t, std::shared_ptr<const fo4::nif::ValueKeys>> value_keys;
};

namespace {

template <typename Row>
const Row* find_anim_row(const radicle_nif_anim* anim,
                         std::vector<Row> radicle_nif_anim::*member,
                         size_t index,
                         const char* what,
                         radicle_status& status) {
  if (!anim) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "anim is required");
    return nullptr;
  }
  return checked_at(anim->*member, index, what, status);
}

const fo4::nif::AnimSequence* find_sequence(const radicle_nif_anim* anim, size_t index, radicle_status& status) {
  return find_anim_row(anim, &radicle_nif_anim::sequences, index, "sequence", status);
}

const fo4::nif::AnimManager* find_manager(const radicle_nif_anim* anim, size_t index, radicle_status& status) {
  return find_anim_row(anim, &radicle_nif_anim::managers, index, "manager", status);
}

std::shared_ptr<const std::vector<fo4::nif::AnimTextKey>> text_keys_of(const radicle_nif_anim& anim, uint32_t block) {
  const std::lock_guard lock(anim.decode_mutex);
  auto& [cached, keys] = anim.text_keys;
  if (!keys || cached != block) {
    keys = std::make_shared<const std::vector<fo4::nif::AnimTextKey>>(fo4::nif::read_text_keys(anim.file, block));
    cached = block;
  }
  return keys;
}

std::shared_ptr<const fo4::nif::ValueKeys> value_keys_of(const radicle_nif_anim& anim, uint32_t block) {
  const std::lock_guard lock(anim.decode_mutex);
  auto& [cached, keys] = anim.value_keys;
  if (!keys || cached != block) {
    keys = std::make_shared<const fo4::nif::ValueKeys>(fo4::nif::read_value_keys(anim.file, block));
    cached = block;
  }
  return keys;
}

radicle_status read_controlled_text(const radicle_nif_anim* anim,
                                    size_t index,
                                    size_t slot,
                                    std::string fo4::nif::AnimControlledBlock::*field,
                                    const char* what,
                                    uint8_t** out_bytes,
                                    size_t* out_size) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* seq = find_sequence(anim, index, status);
  if (!seq) return status;
  if (slot >= seq->controlled.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "slot is out of range");
  return guard_exceptions(what, [&] {
    return copy_out_bytes(seq->controlled[slot].*field, out_bytes, out_size, k_copy_messages);
  });
}

}  // namespace

extern "C" {

radicle_status radicle_nif_anim_read(const uint8_t* bytes, size_t size, radicle_nif_anim** out_anim) {
  clear_error();
  if (out_anim) *out_anim = nullptr;
  if (!bytes || size == 0 || !out_anim) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and out_anim are required");
  return guard_exceptions("unknown exception while reading NIF animation", [&] {
    auto file = fo4::nif::read_nif(radicle_c_detail::as_bytes(bytes, size));
    auto handle = std::make_unique<radicle_nif_anim>();
    handle->file = std::move(file);
    handle->sequences = fo4::nif::read_anim_sequences(handle->file);
    handle->managers = fo4::nif::read_anim_managers(handle->file);
    for (std::uint32_t i = 0; i < handle->file.blocks().size(); ++i) {
      if (handle->file.blocks()[i].type == "BSBehaviorGraphExtraData") {
        handle->graphs.push_back(fo4::nif::read_behaviour_graph(handle->file, i));
      }
    }
    *out_anim = handle.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_nif_anim_destroy(radicle_nif_anim* anim) {
  clear_error();
  delete anim;
}

radicle_status radicle_nif_anim_manager_count(const radicle_nif_anim* anim, size_t* out_count) {
  clear_error();
  if (!anim) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "anim is required");
  if (!out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_count is required");
  *out_count = anim->managers.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_nif_anim_read_manager(const radicle_nif_anim* anim,  size_t index, 
    radicle_nif_anim_manager* out_manager) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* manager = find_manager(anim, index, status);
  if (!manager) return status;
  if (!out_manager) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_manager is required");
  radicle_nif_anim_manager out{};
  out.block = manager->block;
  out.cumulative = manager->cumulative ? 1 : 0;
  out.sequences = manager->sequences.empty() ? nullptr : manager->sequences.data();
  out.sequence_count = manager->sequences.size();
  *out_manager = out;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_nif_anim_sequence_count(const radicle_nif_anim* anim, size_t* out_count) {
  clear_error();
  if (!anim) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "anim is required");
  if (!out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_count is required");
  *out_count = anim->sequences.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_nif_anim_sequence_name(const radicle_nif_anim* anim,  size_t index,  uint8_t** out_bytes, 
    size_t* out_size) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* seq = find_sequence(anim, index, status);
  if (!seq) return status;
  return guard_exceptions("unknown exception while reading a sequence name", [&] { return radicle_c_detail::copy_out_bytes(seq->name, out_bytes, out_size, k_copy_messages); });
}

radicle_status radicle_nif_anim_read_sequence(const radicle_nif_anim* anim,  size_t index, 
    radicle_nif_anim_sequence* out_sequence) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* seq = find_sequence(anim, index, status);
  if (!seq) return status;
  if (!out_sequence) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_sequence is required");
  radicle_nif_anim_sequence out{};
  out.block = seq->block;
  out.weight = seq->weight;
  out.text_keys_ref = seq->text_keys_ref;
  out.cycle = static_cast<uint32_t>(seq->cycle);
  out.frequency = seq->frequency;
  out.start_time = seq->start_time;
  out.stop_time = seq->stop_time;
  out.manager_ref = seq->manager_ref;
  out.controlled_count = seq->controlled.size();
  out.anim_note_count = seq->anim_note_refs.size();
  *out_sequence = out;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_nif_anim_sequence_accum_root(const radicle_nif_anim* anim,  size_t index,  uint8_t** out_bytes, 
    size_t* out_size) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* seq = find_sequence(anim, index, status);
  if (!seq) return status;
  return guard_exceptions("unknown exception while reading accum root", [&] { return radicle_c_detail::copy_out_bytes(seq->accum_root_name, out_bytes, out_size, k_copy_messages); });
}

radicle_status radicle_nif_anim_controlled_count(const radicle_nif_anim* anim, size_t index, size_t* out_count) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* seq = find_sequence(anim, index, status);
  if (!seq) return status;
  if (!out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_count is required");
  *out_count = seq->controlled.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_nif_anim_read_controlled(const radicle_nif_anim* anim,  size_t index,  size_t slot, 
    radicle_nif_anim_controlled* out_controlled) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* seq = find_sequence(anim, index, status);
  if (!seq) return status;
  if (slot >= seq->controlled.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "slot is out of range");
  if (!out_controlled) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_controlled is required");
  radicle_nif_anim_controlled out{};
  out.interpolator_ref = seq->controlled[slot].interpolator_ref;
  out.controller_ref = seq->controlled[slot].controller_ref;
  out.priority = seq->controlled[slot].priority;
  *out_controlled = out;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_nif_anim_controlled_node(const radicle_nif_anim* anim, size_t index, size_t slot,
    uint8_t** out_bytes, size_t* out_size) {
  return read_controlled_text(anim, index, slot, &fo4::nif::AnimControlledBlock::node_name,
                              "unknown exception while reading a controlled node", out_bytes, out_size);
}

radicle_status radicle_nif_anim_controlled_controller_type(const radicle_nif_anim* anim, size_t index, size_t slot,
    uint8_t** out_bytes, size_t* out_size) {
  return read_controlled_text(anim, index, slot, &fo4::nif::AnimControlledBlock::controller_type,
                              "unknown exception while reading a controller type", out_bytes, out_size);
}

radicle_status radicle_nif_anim_controlled_variable(const radicle_nif_anim* anim, size_t index, size_t slot,
    int32_t* out_variable) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* seq = find_sequence(anim, index, status);
  if (!seq) return status;
  if (slot >= seq->controlled.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "slot is out of range");
  if (!out_variable) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_variable is required");
  return guard_exceptions("unknown exception while reading a controlled variable", [&] {
    *out_variable = fo4::nif::read_controlled_variable(anim->file, seq->controlled[slot].controller_ref);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_nif_anim_controlled_interpolator_id(const radicle_nif_anim* anim, size_t index, size_t slot,
    uint8_t** out_bytes, size_t* out_size) {
  return read_controlled_text(anim, index, slot, &fo4::nif::AnimControlledBlock::interpolator_id,
                              "unknown exception while reading an interpolator id", out_bytes, out_size);
}

radicle_status radicle_nif_anim_text_key_count(const radicle_nif_anim* anim, uint32_t block, size_t* out_count) {
  clear_error();
  if (!anim) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "anim is required");
  if (!out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_count is required");
  return guard_exceptions("unknown exception while counting text keys", [&] {
    *out_count = text_keys_of(*anim, block)->size();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_nif_anim_read_text_key(const radicle_nif_anim* anim,  uint32_t block,  size_t index, 
    radicle_nif_anim_text_key* out_key) {
  clear_error();
  if (!anim) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "anim is required");
  if (!out_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_key is required");
  return guard_exceptions("unknown exception while reading a text key", [&] {
    const auto holder = text_keys_of(*anim, block);
    const auto& keys = *holder;
    if (index >= keys.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "index is out of range");
    out_key->time = keys[index].time;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_nif_anim_text_key_text(const radicle_nif_anim* anim,  uint32_t block,  size_t index, 
    uint8_t** out_bytes,  size_t* out_size) {
  clear_error();
  if (!anim) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "anim is required");
  return guard_exceptions("unknown exception while reading text key text", [&] {
    const auto holder = text_keys_of(*anim, block);
    const auto& keys = *holder;
    if (index >= keys.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "index is out of range");
    return radicle_c_detail::copy_out_bytes(keys[index].text, out_bytes, out_size, k_copy_messages);
  });
}

radicle_status radicle_nif_anim_graph_count(const radicle_nif_anim* anim, size_t* out_count) {
  clear_error();
  if (!anim) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "anim is required");
  if (!out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_count is required");
  *out_count = anim->graphs.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_nif_anim_read_graph(const radicle_nif_anim* anim, size_t index, radicle_nif_anim_graph* out_graph) {
  clear_error();
  if (!anim) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "anim is required");
  if (index >= anim->graphs.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "index is out of range");
  if (!out_graph) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_graph is required");
  out_graph->block = anim->graphs[index].block;
  out_graph->controls_base_skeleton = anim->graphs[index].controls_base_skeleton ? 1 : 0;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_nif_anim_graph_file(const radicle_nif_anim* anim,  size_t index,  uint8_t** out_bytes, 
    size_t* out_size) {
  clear_error();
  if (!anim) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "anim is required");
  if (index >= anim->graphs.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "index is out of range");
  return guard_exceptions("unknown exception while reading a graph file", [&] {
    return radicle_c_detail::copy_out_bytes(anim->graphs[index].graph_file, out_bytes, out_size, k_copy_messages);
  });
}

radicle_status radicle_nif_anim_read_value_keys(const radicle_nif_anim* anim,  uint32_t interpolator_block, 
    radicle_nif_anim_value_key_info* out_info) {
  clear_error();
  if (!anim) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "anim is required");
  if (!out_info) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info is required");
  return guard_exceptions("unknown exception while reading value keys", [&] {
    const auto held = value_keys_of(*anim, interpolator_block);
    const auto& keys = *held;
    radicle_nif_anim_value_key_info out{};
    out.components = keys.components;
    out.interpolation = keys.interpolation;
    out.data_ref = keys.data_ref;
    std::memcpy(out.pose, keys.pose, sizeof out.pose);
    out.key_count = keys.keys.size();
    *out_info = out;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_nif_anim_read_value_key(const radicle_nif_anim* anim,  uint32_t interpolator_block, 
    size_t index,  radicle_nif_anim_value_key* out_key) {
  clear_error();
  if (!anim) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "anim is required");
  if (!out_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_key is required");
  return guard_exceptions("unknown exception while reading a value key", [&] {
    const auto held = value_keys_of(*anim, interpolator_block);
    const auto& keys = *held;
    if (index >= keys.keys.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "index is out of range");
    const auto& key = keys.keys[index];
    radicle_nif_anim_value_key out{};
    out.time = key.time;
    std::memcpy(out.value, key.value, sizeof out.value);
    std::memcpy(out.forward, key.forward, sizeof out.forward);
    std::memcpy(out.backward, key.backward, sizeof out.backward);
    std::memcpy(out.tbc, key.tbc, sizeof out.tbc);
    *out_key = out;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_nif_anim_evaluate_count(const radicle_nif_anim* anim,  uint32_t sequence_block,  float time, 
    size_t* out_count) {
  clear_error();
  if (!anim) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "anim is required");
  if (!out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_count is required");
  return guard_exceptions("unknown exception while evaluating", [&] {
    *out_count = fo4::nif::evaluate_sequence(anim->file, sequence_block, time).size();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_nif_anim_evaluate_node(const radicle_nif_anim* anim,  uint32_t sequence_block,  float time, 
    size_t index,  uint8_t** out_bytes,  size_t* out_size) {
  clear_error();
  if (!anim) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "anim is required");
  return guard_exceptions("unknown exception while evaluating a node name", [&] {
    const auto poses = fo4::nif::evaluate_sequence(anim->file, sequence_block, time);
    if (index >= poses.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "index is out of range");
    return radicle_c_detail::copy_out_bytes(poses[index].node_name, out_bytes, out_size, k_copy_messages);
  });
}

radicle_status radicle_nif_anim_evaluate_pose(const radicle_nif_anim* anim,  uint32_t sequence_block,  float time, 
    size_t index,  radicle_nif_anim_pose* out_pose) {
  clear_error();
  if (!anim) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "anim is required");
  if (!out_pose) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_pose is required");
  return guard_exceptions("unknown exception while evaluating a pose", [&] {
    const auto poses = fo4::nif::evaluate_sequence(anim->file, sequence_block, time);
    if (index >= poses.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "index is out of range");
    radicle_nif_anim_pose out{};
    out.translation[0] = poses[index].pose.translation[0];
    out.translation[1] = poses[index].pose.translation[1];
    out.translation[2] = poses[index].pose.translation[2];
    out.rotation[0] = poses[index].pose.rotation[0];
    out.rotation[1] = poses[index].pose.rotation[1];
    out.rotation[2] = poses[index].pose.rotation[2];
    out.rotation[3] = poses[index].pose.rotation[3];
    out.scale = poses[index].pose.scale;
    *out_pose = out;
    return RADICLE_STATUS_OK;
  });
}

}
