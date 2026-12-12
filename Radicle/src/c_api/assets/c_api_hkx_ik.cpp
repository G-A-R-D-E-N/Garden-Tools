#include "fo4/c_api_hkx_behavior.h"

#include "c_api_hkx_internal.hpp"
#include "../core/c_api_internal.hpp"
#include "fo4/hkx/ik.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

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
  const std::vector<Row>& rows = model->*table;
  if (index >= rows.size()) {
    std::string message = std::string(what) + " index is out of range";
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, message.c_str());
    return nullptr;
  }
  return &rows[index];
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

template <typename Row, typename Pick>
radicle_status read_text(const radicle_hkx* hkx,
                         std::vector<Row> HkxIkModel::*table,
                         size_t index,
                         const char* what,
                         uint8_t** out_bytes,
                         size_t* out_size,
                         Pick pick) {
  return guard_exceptions("unknown exception while reading HKX IK string", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const Row* row = row_of(hkx, table, index, what, status);
    if (!row) return status;
    return copy_out(pick(*row), out_bytes, out_size, k_string);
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

radicle_status radicle_hkx_foot_ik_driver_read(const radicle_hkx* hkx,
                                               size_t index,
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

radicle_status radicle_hkx_foot_ik_driver_name(const radicle_hkx* hkx,
                                               size_t index,
                                               uint8_t** out_bytes,
                                               size_t* out_size) {
  return read_text(hkx, &HkxIkModel::foot_ik_drivers, index, "foot IK driver", out_bytes, out_size,
                   [](const auto& row) -> const std::string& { return row.name; });
}

radicle_status radicle_hkx_foot_ik_leg_read(const radicle_hkx* hkx,
                                            size_t index,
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

radicle_status radicle_hkx_foot_ik_controls_read(const radicle_hkx* hkx,
                                                 size_t index,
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

radicle_status radicle_hkx_foot_ik_controls_name(const radicle_hkx* hkx,
                                                 size_t index,
                                                 uint8_t** out_bytes,
                                                 size_t* out_size) {
  return read_text(hkx, &HkxIkModel::foot_ik_controls, index, "foot IK controls", out_bytes, out_size,
                   [](const auto& row) -> const std::string& { return row.name; });
}

radicle_status radicle_hkx_foot_ik_control_leg_read(const radicle_hkx* hkx,
                                                    size_t index,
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

radicle_status radicle_hkx_look_at_read(const radicle_hkx* hkx,
                                        size_t index,
                                        radicle_hkx_look_at_info* out_info) {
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

radicle_status radicle_hkx_look_at_name(const radicle_hkx* hkx,
                                        size_t index,
                                        uint8_t** out_bytes,
                                        size_t* out_size) {
  return read_text(hkx, &HkxIkModel::look_at_modifiers, index, "look-at modifier", out_bytes, out_size,
                   [](const auto& row) -> const std::string& { return row.name; });
}

radicle_status radicle_hkx_bs_look_at_read(const radicle_hkx* hkx,
                                           size_t index,
                                           radicle_hkx_bs_look_at_info* out_info) {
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

radicle_status radicle_hkx_bs_look_at_name(const radicle_hkx* hkx,
                                           size_t index,
                                           uint8_t** out_bytes,
                                           size_t* out_size) {
  return read_text(hkx, &HkxIkModel::bs_look_at_modifiers, index, "BSLookAtModifier", out_bytes, out_size,
                   [](const auto& row) -> const std::string& { return row.name; });
}

radicle_status radicle_hkx_bs_look_at_bone_read(const radicle_hkx* hkx,
                                                size_t index,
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

radicle_status radicle_hkx_hand_ik_driver_read(const radicle_hkx* hkx,
                                               size_t index,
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

radicle_status radicle_hkx_hand_ik_driver_name(const radicle_hkx* hkx,
                                               size_t index,
                                               uint8_t** out_bytes,
                                               size_t* out_size) {
  return read_text(hkx, &HkxIkModel::hand_ik_drivers, index, "hand IK driver", out_bytes, out_size,
                   [](const auto& row) -> const std::string& { return row.name; });
}

radicle_status radicle_hkx_hand_ik_hand_read(const radicle_hkx* hkx,
                                             size_t index,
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

radicle_status radicle_hkx_hand_ik_hand_local_frame_name(const radicle_hkx* hkx,
                                                         size_t index,
                                                         uint8_t** out_bytes,
                                                         size_t* out_size) {
  return read_text(hkx, &HkxIkModel::hand_ik_hands, index, "hand IK hand", out_bytes, out_size,
                   [](const auto& row) -> const std::string& { return row.local_frame_name; });
}

radicle_status radicle_hkx_hand_ik_controls_read(const radicle_hkx* hkx,
                                                 size_t index,
                                                 radicle_hkx_hand_ik_controls_info* out_info) {
  return read_row(hkx, &HkxIkModel::hand_ik_controls, index, "hand IK controls", out_info,
                  [](const auto& src, radicle_hkx_hand_ik_controls_info& dst) {
                    dst.object = src.object;
                    dst.enable = src.enable ? 1 : 0;
                    dst.first_hand = src.first_hand;
                    dst.hand_count = src.hand_count;
                  });
}

radicle_status radicle_hkx_hand_ik_controls_name(const radicle_hkx* hkx,
                                                 size_t index,
                                                 uint8_t** out_bytes,
                                                 size_t* out_size) {
  return read_text(hkx, &HkxIkModel::hand_ik_controls, index, "hand IK controls", out_bytes, out_size,
                   [](const auto& row) -> const std::string& { return row.name; });
}

radicle_status radicle_hkx_hand_ik_control_hand_read(const radicle_hkx* hkx,
                                                     size_t index,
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
