#pragma once

#include "fo4/hkx/packfile.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace fo4::hkx {

enum class HkxFootIkDriverKind : std::uint8_t {
  DriverInfo = 0,
  Modifier = 1,
};

enum class HkxHandIkDriverKind : std::uint8_t {
  DriverInfo = 0,
  Modifier = 1,
};

struct HkxFootIkGains {
  float on_off_gain{0.0f};
  float ground_ascending_gain{0.0f};
  float ground_descending_gain{0.0f};
  float foot_planted_gain{0.0f};
  float foot_raised_gain{0.0f};
  float foot_locking_gain{0.0f};
  float world_from_model_feedback_gain{0.0f};
  float error_up_down_bias{0.0f};
  float align_world_from_model_gain{0.0f};
  float hip_orientation_gain{0.0f};
  float max_knee_angle_difference{0.0f};
  float ankle_orientation_gain{0.0f};
};

struct HkxFootIkLeg {
  std::size_t driver{0};
  std::array<float, 4> knee_axis_ls{};
  std::array<float, 4> foot_end_ls{};
  float foot_planted_ankle_height_ms{0.0f};
  float foot_raised_ankle_height_ms{0.0f};
  float max_ankle_height_ms{0.0f};
  float min_ankle_height_ms{0.0f};
  float max_knee_angle_degrees{0.0f};
  float min_knee_angle_degrees{0.0f};
  float max_ankle_angle_degrees{0.0f};
  std::int16_t hip_index{-1};
  std::int16_t hip_sibling_index{-1};
  std::int16_t knee_index{-1};
  std::int16_t knee_sibling_index{-1};
  std::int16_t ankle_index{-1};
};

// Invariant: legs for one driver are the contiguous slice first_leg..first_leg + leg_count in HkxIkModel::foot_ik_legs.
struct HkxFootIkDriver {
  std::size_t object{0};
  HkxFootIkDriverKind kind{HkxFootIkDriverKind::DriverInfo};
  std::string name;
  bool enable{true};
  bool has_gains{false};
  HkxFootIkGains gains{};
  float raycast_distance_up{0.0f};
  float raycast_distance_down{0.0f};
  float original_ground_height_ms{0.0f};
  float vertical_offset{0.0f};
  std::uint32_t collision_filter_info{0};
  float forward_align_fraction{0.0f};
  float sideways_align_fraction{0.0f};
  float sideways_sample_width{0.0f};
  bool lock_feet_when_planted{false};
  bool use_character_up_vector{false};
  bool is_quadruped_narrow{false};
  bool keep_source_foot_end_above_ground{false};
  std::int8_t align_mode{0};
  std::size_t first_leg{0};
  std::size_t leg_count{0};
};

struct HkxFootIkControlLeg {
  std::size_t controls{0};
  std::array<float, 4> ground_position{};
  float vertical_error{0.0f};
  bool hit_something{false};
  bool is_planted_ms{false};
  bool enabled{false};
};

struct HkxFootIkControls {
  std::size_t object{0};
  std::string name;
  bool enable{true};
  HkxFootIkGains gains{};
  std::array<float, 4> error_out_translation{};
  std::array<float, 4> align_with_ground_rotation{};
  std::size_t first_leg{0};
  std::size_t leg_count{0};
};

struct HkxLookAtModifier {
  std::size_t object{0};
  std::string name;
  bool enable{true};
  std::array<float, 4> target_ws{};
  std::array<float, 4> head_forward_ls{};
  std::array<float, 4> neck_forward_ls{};
  std::array<float, 4> neck_right_ls{};
  std::array<float, 4> eye_position_hs{};
  float new_target_gain{0.0f};
  float on_gain{0.0f};
  float off_gain{0.0f};
  float limit_angle_degrees{0.0f};
  float limit_angle_left{0.0f};
  float limit_angle_right{0.0f};
  float limit_angle_up{0.0f};
  float limit_angle_down{0.0f};
  std::int16_t head_index{-1};
  std::int16_t neck_index{-1};
  bool is_on{false};
  bool individual_limits_on{false};
  bool is_target_inside_limit_cone{false};
};

enum class HkxBsLookAtBoneRole : std::uint8_t {
  Root = 0,
  Bone = 1,
  EyeBone = 2,
};

struct HkxBsLookAtBone {
  std::size_t modifier{0};
  HkxBsLookAtBoneRole role{HkxBsLookAtBoneRole::Bone};
  std::int16_t bone_index{-1};
  std::array<float, 4> fwd_axis_ls{};
  std::array<float, 4> up_axis_ls{};
  float limit_angle_degrees{0.0f};
  float limit_angle_left{0.0f};
  float limit_angle_right{0.0f};
  float limit_angle_up{0.0f};
  float limit_angle_down{0.0f};
  float on_gain{0.0f};
  float off_gain{0.0f};
  float on_lead_in{0.0f};
  float off_lead_in{0.0f};
  bool enabled{false};
};

// Invariant: bones for one BSLookAtModifier (root, body bones, eye bones) are contiguous in HkxIkModel::bs_look_at_bones.
struct HkxBsLookAtModifier {
  std::size_t object{0};
  std::string name;
  bool enable{true};
  bool additive{false};
  bool clamp_additive{false};
  std::int8_t target_mode{0};
  std::int8_t character_type{0};
  bool use_individual_limit_angles{false};
  float limit_angle_threshold_degrees{0.0f};
  bool continue_look_outside_of_limit{false};
  float on_gain{0.0f};
  float off_gain{0.0f};
  float on_lead_in{0.0f};
  float off_lead_in{0.0f};
  bool use_bone_gains{false};
  float ref_pose_blend_gain{0.0f};
  std::array<float, 4> target_location{};
  std::size_t first_bone{0};
  std::size_t bone_count{0};
};

struct HkxHandIkHand {
  std::size_t driver{0};
  std::array<float, 4> elbow_axis_ls{};
  std::array<float, 4> back_hand_normal_ls{};
  std::array<float, 4> hand_offset_ls{};
  std::array<float, 4> hand_orientation_offset_ls{};
  float max_elbow_angle_degrees{0.0f};
  float min_elbow_angle_degrees{0.0f};
  std::int16_t shoulder_index{-1};
  std::int16_t shoulder_sibling_index{-1};
  std::int16_t elbow_index{-1};
  std::int16_t elbow_sibling_index{-1};
  std::int16_t wrist_index{-1};
  bool enforce_end_position{false};
  bool enforce_end_rotation{false};
  std::string local_frame_name;
};

struct HkxHandIkDriver {
  std::size_t object{0};
  HkxHandIkDriverKind kind{HkxHandIkDriverKind::DriverInfo};
  std::string name;
  bool enable{true};
  std::int8_t fade_in_out_curve{0};
  std::size_t first_hand{0};
  std::size_t hand_count{0};
};

struct HkxHandIkControlHand {
  std::size_t controls{0};
  std::array<float, 4> target_position{};
  std::array<float, 4> target_rotation{};
  std::array<float, 4> target_normal{};
  float transform_on_fraction{0.0f};
  float normal_on_fraction{0.0f};
  float fade_in_duration{0.0f};
  float fade_out_duration{0.0f};
  float extrapolation_time_step{0.0f};
  float handle_change_speed{0.0f};
  std::int8_t handle_change_mode{0};
  bool fix_up{false};
  std::int32_t hand_index{-1};
  bool enable{false};
};

struct HkxHandIkControls {
  std::size_t object{0};
  std::string name;
  bool enable{true};
  std::size_t first_hand{0};
  std::size_t hand_count{0};
};

struct HkxIkModel {
  std::vector<HkxFootIkDriver> foot_ik_drivers;
  std::vector<HkxFootIkLeg> foot_ik_legs;
  std::vector<HkxFootIkControls> foot_ik_controls;
  std::vector<HkxFootIkControlLeg> foot_ik_control_legs;
  std::vector<HkxLookAtModifier> look_at_modifiers;
  std::vector<HkxBsLookAtModifier> bs_look_at_modifiers;
  std::vector<HkxBsLookAtBone> bs_look_at_bones;
  std::vector<HkxHandIkDriver> hand_ik_drivers;
  std::vector<HkxHandIkHand> hand_ik_hands;
  std::vector<HkxHandIkControls> hand_ik_controls;
  std::vector<HkxHandIkControlHand> hand_ik_control_hands;

  bool empty() const noexcept {
    return foot_ik_drivers.empty() && foot_ik_controls.empty() && look_at_modifiers.empty() &&
           bs_look_at_modifiers.empty() && hand_ik_drivers.empty() && hand_ik_controls.empty();
  }
};

// Requires a 64-bit Havok packfile; returns MissingObject when none of the supported IK classes are present.
HkxStatus read_ik_model(const HkxPackfile& packfile, HkxIkModel& out);

}  // namespace fo4::hkx
