#include "fo4/hkx/skeleton.hpp"

#include "fo4/hkx/layout.hpp"
#include "../hkx_read_internal.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace fo4::hkx {
namespace {

using detail::Elements;
using detail::elements_at;
using detail::in_section;
using detail::local_target;
using detail::value_at;

constexpr std::size_t k_pointer_size = 8;
constexpr std::size_t k_text_limit = 65536;

std::array<float, 4> vec4_at(const HkxSection& section, std::size_t at) {
  if (!in_section(section, at, 16)) return {};
  return {
      value_at<float>(section.data, at),
      value_at<float>(section.data, at + 4),
      value_at<float>(section.data, at + 8),
      value_at<float>(section.data, at + 12),
  };
}

template <typename T>
T scalar_at(const HkxSection& section, std::size_t at, T fallback = T{}) {
  if (!in_section(section, at, sizeof(T))) return fallback;
  return value_at<T>(section.data, at);
}

bool bool_at(const HkxSection& section, std::size_t at, bool fallback = false) {
  if (!in_section(section, at, 1)) return fallback;
  return value_at<std::uint8_t>(section.data, at) != 0;
}

std::string string_ptr_at(const HkxSection& section, std::size_t field) {
  const auto target = local_target(section, field);
  if (!target || *target >= section.data.size()) return {};
  std::string out;
  const std::size_t max_len = std::min(section.data.size() - *target, k_text_limit);
  for (std::size_t i = 0; i < max_len; ++i) {
    const char ch = std::to_integer<char>(section.data[*target + i]);
    if (ch == '\0') break;
    out.push_back(ch);
  }
  return out;
}

struct IkLayouts {
  bool ok{true};

  std::size_t member(std::string_view class_name, std::string_view name) {
    const HkxClassLayout* layout = find_layout(class_name);
    const auto offset = layout ? find_member_offset(*layout, name) : std::nullopt;
    if (!offset) {
      ok = false;
      return 0;
    }
    return *offset;
  }

  std::size_t size(std::string_view class_name) {
    const HkxClassLayout* layout = find_layout(class_name);
    if (layout == nullptr) {
      ok = false;
      return 0;
    }
    return layout->size;
  }

  std::size_t node_name{member("hkbNode", "name")};
  std::size_t mod_enable{member("hkbModifier", "enable")};

  std::size_t gains_on_off{member("hkbFootIkGains", "onOffGain")};
  std::size_t gains_asc{member("hkbFootIkGains", "groundAscendingGain")};
  std::size_t gains_desc{member("hkbFootIkGains", "groundDescendingGain")};
  std::size_t gains_planted{member("hkbFootIkGains", "footPlantedGain")};
  std::size_t gains_raised{member("hkbFootIkGains", "footRaisedGain")};
  std::size_t gains_locking{member("hkbFootIkGains", "footLockingGain")};
  std::size_t gains_wfm_fb{member("hkbFootIkGains", "worldFromModelFeedbackGain")};
  std::size_t gains_up_down{member("hkbFootIkGains", "errorUpDownBias")};
  std::size_t gains_align_wfm{member("hkbFootIkGains", "alignWorldFromModelGain")};
  std::size_t gains_hip_orient{member("hkbFootIkGains", "hipOrientationGain")};
  std::size_t gains_max_knee_diff{member("hkbFootIkGains", "maxKneeAngleDifference")};
  std::size_t gains_ankle_orient{member("hkbFootIkGains", "ankleOrientationGain")};

  std::size_t foot_drv_size{size("hkbFootIkDriverInfo")};
  std::size_t foot_drv_legs{member("hkbFootIkDriverInfo", "legs")};
  std::size_t foot_drv_ray_up{member("hkbFootIkDriverInfo", "raycastDistanceUp")};
  std::size_t foot_drv_ray_down{member("hkbFootIkDriverInfo", "raycastDistanceDown")};
  std::size_t foot_drv_ground_h{member("hkbFootIkDriverInfo", "originalGroundHeightMS")};
  std::size_t foot_drv_vert_off{member("hkbFootIkDriverInfo", "verticalOffset")};
  std::size_t foot_drv_col_filter{member("hkbFootIkDriverInfo", "collisionFilterInfo")};
  std::size_t foot_drv_fwd_align{member("hkbFootIkDriverInfo", "forwardAlignFraction")};
  std::size_t foot_drv_side_align{member("hkbFootIkDriverInfo", "sidewaysAlignFraction")};
  std::size_t foot_drv_side_width{member("hkbFootIkDriverInfo", "sidewaysSampleWidth")};
  std::size_t foot_drv_lock_feet{member("hkbFootIkDriverInfo", "lockFeetWhenPlanted")};
  std::size_t foot_drv_char_up{member("hkbFootIkDriverInfo", "useCharacterUpVector")};
  std::size_t foot_drv_quad{member("hkbFootIkDriverInfo", "isQuadrupedNarrow")};
  std::size_t foot_drv_keep_above{member("hkbFootIkDriverInfo", "keepSourceFootEndAboveGround")};

  std::size_t foot_drv_leg_size{size("hkbFootIkDriverInfoLeg")};
  std::size_t foot_drv_leg_knee_axis{member("hkbFootIkDriverInfoLeg", "kneeAxisLS")};
  std::size_t foot_drv_leg_foot_end{member("hkbFootIkDriverInfoLeg", "footEndLS")};
  std::size_t foot_drv_leg_planted_h{member("hkbFootIkDriverInfoLeg", "footPlantedAnkleHeightMS")};
  std::size_t foot_drv_leg_raised_h{member("hkbFootIkDriverInfoLeg", "footRaisedAnkleHeightMS")};
  std::size_t foot_drv_leg_max_h{member("hkbFootIkDriverInfoLeg", "maxAnkleHeightMS")};
  std::size_t foot_drv_leg_min_h{member("hkbFootIkDriverInfoLeg", "minAnkleHeightMS")};
  std::size_t foot_drv_leg_max_knee{member("hkbFootIkDriverInfoLeg", "maxKneeAngleDegrees")};
  std::size_t foot_drv_leg_min_knee{member("hkbFootIkDriverInfoLeg", "minKneeAngleDegrees")};
  std::size_t foot_drv_leg_max_ankle{member("hkbFootIkDriverInfoLeg", "maxAnkleAngleDegrees")};
  std::size_t foot_drv_leg_hip{member("hkbFootIkDriverInfoLeg", "hipIndex")};
  std::size_t foot_drv_leg_hip_sib{member("hkbFootIkDriverInfoLeg", "hipSiblingIndex")};
  std::size_t foot_drv_leg_knee{member("hkbFootIkDriverInfoLeg", "kneeIndex")};
  std::size_t foot_drv_leg_knee_sib{member("hkbFootIkDriverInfoLeg", "kneeSiblingIndex")};
  std::size_t foot_drv_leg_ankle{member("hkbFootIkDriverInfoLeg", "ankleIndex")};

  std::size_t foot_mod_size{size("hkbFootIkModifier")};
  std::size_t foot_mod_gains{member("hkbFootIkModifier", "gains")};
  std::size_t foot_mod_legs{member("hkbFootIkModifier", "legs")};
  std::size_t foot_mod_ray_up{member("hkbFootIkModifier", "raycastDistanceUp")};
  std::size_t foot_mod_ray_down{member("hkbFootIkModifier", "raycastDistanceDown")};
  std::size_t foot_mod_ground_h{member("hkbFootIkModifier", "originalGroundHeightMS")};
  std::size_t foot_mod_vert_off{member("hkbFootIkModifier", "verticalOffset")};
  std::size_t foot_mod_col_filter{member("hkbFootIkModifier", "collisionFilterInfo")};
  std::size_t foot_mod_fwd_align{member("hkbFootIkModifier", "forwardAlignFraction")};
  std::size_t foot_mod_side_align{member("hkbFootIkModifier", "sidewaysAlignFraction")};
  std::size_t foot_mod_side_width{member("hkbFootIkModifier", "sidewaysSampleWidth")};
  std::size_t foot_mod_lock_feet{member("hkbFootIkModifier", "lockFeetWhenPlanted")};
  std::size_t foot_mod_char_up{member("hkbFootIkModifier", "useCharacterUpVector")};
  std::size_t foot_mod_keep_above{member("hkbFootIkModifier", "keepSourceFootEndAboveGround")};
  std::size_t foot_mod_align_mode{member("hkbFootIkModifier", "alignMode")};

  std::size_t foot_mod_leg_size{size("hkbFootIkModifierLeg")};
  std::size_t foot_mod_leg_knee_axis{member("hkbFootIkModifierLeg", "kneeAxisLS")};
  std::size_t foot_mod_leg_foot_end{member("hkbFootIkModifierLeg", "footEndLS")};
  std::size_t foot_mod_leg_planted_h{member("hkbFootIkModifierLeg", "footPlantedAnkleHeightMS")};
  std::size_t foot_mod_leg_raised_h{member("hkbFootIkModifierLeg", "footRaisedAnkleHeightMS")};
  std::size_t foot_mod_leg_max_h{member("hkbFootIkModifierLeg", "maxAnkleHeightMS")};
  std::size_t foot_mod_leg_min_h{member("hkbFootIkModifierLeg", "minAnkleHeightMS")};
  std::size_t foot_mod_leg_max_knee{member("hkbFootIkModifierLeg", "maxKneeAngleDegrees")};
  std::size_t foot_mod_leg_min_knee{member("hkbFootIkModifierLeg", "minKneeAngleDegrees")};
  std::size_t foot_mod_leg_hip{member("hkbFootIkModifierLeg", "hipIndex")};
  std::size_t foot_mod_leg_knee{member("hkbFootIkModifierLeg", "kneeIndex")};
  std::size_t foot_mod_leg_ankle{member("hkbFootIkModifierLeg", "ankleIndex")};

  std::size_t foot_ctl_size{size("hkbFootIkControlsModifier")};
  std::size_t foot_ctl_data{member("hkbFootIkControlsModifier", "controlData")};
  std::size_t foot_ctl_data_gains{member("hkbFootIkControlData", "gains")};
  std::size_t foot_ctl_legs{member("hkbFootIkControlsModifier", "legs")};
  std::size_t foot_ctl_err_trans{member("hkbFootIkControlsModifier", "errorOutTranslation")};
  std::size_t foot_ctl_align_rot{member("hkbFootIkControlsModifier", "alignWithGroundRotation")};

  std::size_t foot_ctl_leg_size{size("hkbFootIkControlsModifierLeg")};
  std::size_t foot_ctl_leg_ground{member("hkbFootIkControlsModifierLeg", "groundPosition")};
  std::size_t foot_ctl_leg_verr{member("hkbFootIkControlsModifierLeg", "verticalError")};
  std::size_t foot_ctl_leg_hit{member("hkbFootIkControlsModifierLeg", "hitSomething")};
  std::size_t foot_ctl_leg_planted{member("hkbFootIkControlsModifierLeg", "isPlantedMS")};
  std::size_t foot_ctl_leg_enabled{member("hkbFootIkControlsModifierLeg", "enabled")};

  std::size_t look_size{size("hkbLookAtModifier")};
  std::size_t look_target_ws{member("hkbLookAtModifier", "targetWS")};
  std::size_t look_head_fwd{member("hkbLookAtModifier", "headForwardLS")};
  std::size_t look_neck_fwd{member("hkbLookAtModifier", "neckForwardLS")};
  std::size_t look_neck_right{member("hkbLookAtModifier", "neckRightLS")};
  std::size_t look_eye_pos{member("hkbLookAtModifier", "eyePositionHS")};
  std::size_t look_new_gain{member("hkbLookAtModifier", "newTargetGain")};
  std::size_t look_on_gain{member("hkbLookAtModifier", "onGain")};
  std::size_t look_off_gain{member("hkbLookAtModifier", "offGain")};
  std::size_t look_limit{member("hkbLookAtModifier", "limitAngleDegrees")};
  std::size_t look_limit_l{member("hkbLookAtModifier", "limitAngleLeft")};
  std::size_t look_limit_r{member("hkbLookAtModifier", "limitAngleRight")};
  std::size_t look_limit_u{member("hkbLookAtModifier", "limitAngleUp")};
  std::size_t look_limit_d{member("hkbLookAtModifier", "limitAngleDown")};
  std::size_t look_head_idx{member("hkbLookAtModifier", "headIndex")};
  std::size_t look_neck_idx{member("hkbLookAtModifier", "neckIndex")};
  std::size_t look_is_on{member("hkbLookAtModifier", "isOn")};
  std::size_t look_ind_limits{member("hkbLookAtModifier", "individualLimitsOn")};
  std::size_t look_in_cone{member("hkbLookAtModifier", "isTargetInsideLimitCone")};

  std::size_t bs_look_size{size("BSLookAtModifier")};
  std::size_t bs_look_additive{member("BSLookAtModifier", "additive")};
  std::size_t bs_look_clamp{member("BSLookAtModifier", "clampAdditive")};
  std::size_t bs_look_target{member("BSLookAtModifier", "target")};
  std::size_t bs_look_ht1{member("BSLookAtModifier", "HeadTrackingOn1")};
  std::size_t bs_look_ht2{member("BSLookAtModifier", "HeadTrackingOn2")};
  std::size_t bs_look_char_type{member("BSLookAtModifier", "characterType")};
  std::size_t bs_look_root_bone{member("BSLookAtModifier", "rootBone")};
  std::size_t bs_look_bones{member("BSLookAtModifier", "bones")};
  std::size_t bs_look_eye_bones{member("BSLookAtModifier", "eyeBones")};
  std::size_t bs_look_use_ind{member("BSLookAtModifier", "useIndividualLimitAngles")};
  std::size_t bs_look_thresh{member("BSLookAtModifier", "limitAngleThresholdDegrees")};
  std::size_t bs_look_cont{member("BSLookAtModifier", "continueLookOutsideOfLimit")};
  std::size_t bs_look_on_gain{member("BSLookAtModifier", "onGain")};
  std::size_t bs_look_off_gain{member("BSLookAtModifier", "offGain")};
  std::size_t bs_look_on_lead{member("BSLookAtModifier", "onLeadIn")};
  std::size_t bs_look_off_lead{member("BSLookAtModifier", "offLeadIn")};
  std::size_t bs_look_use_bone_g{member("BSLookAtModifier", "useBoneGains")};
  std::size_t bs_look_ref_gain{member("BSLookAtModifier", "refPoseBlendGain")};
  std::size_t bs_look_restore_evt{member("BSLookAtModifier", "restoreDefaultRefPosEventId")};
  std::size_t bs_look_target_loc{member("BSLookAtModifier", "targetLocation")};
  std::size_t bs_look_out_limits{member("BSLookAtModifier", "targetOutsideLimits")};
  std::size_t bs_look_out_evt{member("BSLookAtModifier", "targetOutOfLimitEvent")};
  std::size_t bs_look_snap_evt{member("BSLookAtModifier", "snapToTargetEventId")};
  std::size_t bs_look_active{member("BSLookAtModifier", "lookActive")};
  std::size_t bs_look_mod_active{member("BSLookAtModifier", "modificationActive")};
  std::size_t bs_look_cam_x{member("BSLookAtModifier", "lookAtCameraX")};
  std::size_t bs_look_cam_y{member("BSLookAtModifier", "lookAtCameraY")};
  std::size_t bs_look_cam_z{member("BSLookAtModifier", "lookAtCameraZ")};
  std::size_t bs_look_debug{member("BSLookAtModifier", "drawDebugInfo")};
  std::size_t event_base_id{member("hkbEventBase", "id")};

  std::size_t bs_bone_size{size("BSLookAtModifierBoneData")};
  std::size_t bs_bone_index{member("BSLookAtModifierBoneData", "index")};
  std::size_t bs_bone_fwd{member("BSLookAtModifierBoneData", "fwdAxisLS")};
  std::size_t bs_bone_up{member("BSLookAtModifierBoneData", "upAxisLS")};
  std::size_t bs_bone_spec_col{member("BSLookAtModifierBoneData", "specifyAxesByColor")};
  std::size_t bs_bone_fwd_col{member("BSLookAtModifierBoneData", "forwardAxisColor")};
  std::size_t bs_bone_up_col{member("BSLookAtModifierBoneData", "upAxisColor")};
  std::size_t bs_bone_limit{member("BSLookAtModifierBoneData", "limitAngleDegrees")};
  std::size_t bs_bone_limit_l{member("BSLookAtModifierBoneData", "limitAngleDegreesLeft")};
  std::size_t bs_bone_limit_r{member("BSLookAtModifierBoneData", "limitAngleDegreesRight")};
  std::size_t bs_bone_limit_u{member("BSLookAtModifierBoneData", "limitAngleDegreesUp")};
  std::size_t bs_bone_limit_d{member("BSLookAtModifierBoneData", "limitAngleDegreesDown")};
  std::size_t bs_bone_on_gain{member("BSLookAtModifierBoneData", "onGain")};
  std::size_t bs_bone_off_gain{member("BSLookAtModifierBoneData", "offGain")};
  std::size_t bs_bone_on_lead{member("BSLookAtModifierBoneData", "onLeadIn")};
  std::size_t bs_bone_off_lead{member("BSLookAtModifierBoneData", "offLeadIn")};
  std::size_t bs_bone_rot_axes{member("BSLookAtModifierBoneData", "rotateAboutAxes")};
  std::size_t bs_bone_enabled{member("BSLookAtModifierBoneData", "enabled")};
  std::size_t bs_bone_debug{member("BSLookAtModifierBoneData", "drawDebugInfo")};

  std::size_t bs_dir_size{size("BSDirectAtModifier")};
  std::size_t bs_dir_on{member("BSDirectAtModifier", "directAtOn")};
  std::size_t bs_dir_target{member("BSDirectAtModifier", "target")};
  std::size_t bs_dir_context{member("BSDirectAtModifier", "context")};
  std::size_t bs_dir_src_bone{member("BSDirectAtModifier", "sourceBoneIndex")};
  std::size_t bs_dir_char_rel{member("BSDirectAtModifier", "offsetsCharacterRelative")};
  std::size_t bs_dir_start_bone{member("BSDirectAtModifier", "startBoneIndex")};
  std::size_t bs_dir_end_bone{member("BSDirectAtModifier", "endBoneIndex")};
  std::size_t bs_dir_lim_ccw{member("BSDirectAtModifier", "limitHeadingDegreesCCW")};
  std::size_t bs_dir_lim_cw{member("BSDirectAtModifier", "limitHeadingDegreesCW")};
  std::size_t bs_dir_lim_up{member("BSDirectAtModifier", "limitPitchDegreesUp")};
  std::size_t bs_dir_lim_down{member("BSDirectAtModifier", "limitPitchDegreesDown")};
  std::size_t bs_dir_on_gain{member("BSDirectAtModifier", "onGain")};
  std::size_t bs_dir_off_gain{member("BSDirectAtModifier", "offGain")};
  std::size_t bs_dir_on_lead{member("BSDirectAtModifier", "onLeadIn")};
  std::size_t bs_dir_off_lead{member("BSDirectAtModifier", "offLeadIn")};
  std::size_t bs_dir_init_head{member("BSDirectAtModifier", "initialHeadingOffset")};
  std::size_t bs_dir_init_pitch{member("BSDirectAtModifier", "initialPitchOffset")};
  std::size_t bs_dir_init_gain{member("BSDirectAtModifier", "initialGain")};
  std::size_t bs_dir_allow_cap{member("BSDirectAtModifier", "allowSourceBonePoseCapture")};
  std::size_t bs_dir_cap_gain{member("BSDirectAtModifier", "sourceBonePoseCaptureBlendGain")};
  std::size_t bs_dir_use_pose_evt{member("BSDirectAtModifier", "useCurrentSourceBonePoseEventId")};
  std::size_t bs_dir_counteract{member("BSDirectAtModifier", "counteractSourceBoneWorldSpaceDelta")};
  std::size_t bs_dir_snap_evt{member("BSDirectAtModifier", "snapToTargetEventId")};
  std::size_t bs_dir_cam_x{member("BSDirectAtModifier", "directAtCameraX")};
  std::size_t bs_dir_cam_y{member("BSDirectAtModifier", "directAtCameraY")};
  std::size_t bs_dir_cam_z{member("BSDirectAtModifier", "directAtCameraZ")};
  std::size_t bs_dir_debug{member("BSDirectAtModifier", "drawDebugInfo")};
  std::size_t bs_dir_active{member("BSDirectAtModifier", "active")};
  std::size_t bs_dir_cur_head{member("BSDirectAtModifier", "currentHeadingOffset")};
  std::size_t bs_dir_cur_pitch{member("BSDirectAtModifier", "currentPitchOffset")};
  std::size_t bs_dir_cur_gain{member("BSDirectAtModifier", "currentGain")};

  std::size_t bs_limb_size{size("BSLimbIKModifier")};
  std::size_t bs_limb_limit{member("BSLimbIKModifier", "limitAngleDegrees")};
  std::size_t bs_limb_start{member("BSLimbIKModifier", "startBoneIndex")};
  std::size_t bs_limb_end{member("BSLimbIKModifier", "endBoneIndex")};
  std::size_t bs_limb_gain{member("BSLimbIKModifier", "gain")};
  std::size_t bs_limb_radius{member("BSLimbIKModifier", "boneRadius")};
  std::size_t bs_limb_cast{member("BSLimbIKModifier", "castOffset")};

  std::size_t hand_drv_size{size("hkbHandIkDriverInfo")};
  std::size_t hand_drv_hands{member("hkbHandIkDriverInfo", "hands")};
  std::size_t hand_drv_curve{member("hkbHandIkDriverInfo", "fadeInOutCurve")};

  std::size_t hand_mod_size{size("hkbHandIkModifier")};
  std::size_t hand_mod_hands{member("hkbHandIkModifier", "hands")};
  std::size_t hand_mod_curve{member("hkbHandIkModifier", "fadeInOutCurve")};

  std::size_t hand_entry_size{size("hkbHandIkDriverInfoHand")};
  std::size_t hand_entry_elbow_axis{member("hkbHandIkDriverInfoHand", "elbowAxisLS")};
  std::size_t hand_entry_back_norm{member("hkbHandIkDriverInfoHand", "backHandNormalLS")};
  std::size_t hand_entry_offset{member("hkbHandIkDriverInfoHand", "handOffsetLS")};
  std::size_t hand_entry_orient{member("hkbHandIkDriverInfoHand", "handOrienationOffsetLS")};
  std::size_t hand_entry_max_elbow{member("hkbHandIkDriverInfoHand", "maxElbowAngleDegrees")};
  std::size_t hand_entry_min_elbow{member("hkbHandIkDriverInfoHand", "minElbowAngleDegrees")};
  std::size_t hand_entry_shoulder{member("hkbHandIkDriverInfoHand", "shoulderIndex")};
  std::size_t hand_entry_shoulder_sib{member("hkbHandIkDriverInfoHand", "shoulderSiblingIndex")};
  std::size_t hand_entry_elbow{member("hkbHandIkDriverInfoHand", "elbowIndex")};
  std::size_t hand_entry_elbow_sib{member("hkbHandIkDriverInfoHand", "elbowSiblingIndex")};
  std::size_t hand_entry_wrist{member("hkbHandIkDriverInfoHand", "wristIndex")};
  std::size_t hand_entry_enf_pos{member("hkbHandIkDriverInfoHand", "enforceEndPosition")};
  std::size_t hand_entry_enf_rot{member("hkbHandIkDriverInfoHand", "enforceEndRotation")};
  std::size_t hand_entry_frame{member("hkbHandIkDriverInfoHand", "localFrameName")};

  std::size_t hand_ctl_size{size("hkbHandIkControlsModifier")};
  std::size_t hand_ctl_hands{member("hkbHandIkControlsModifier", "hands")};
  std::size_t hand_ctl_hand_size{size("hkbHandIkControlsModifierHand")};
  std::size_t hand_ctl_hand_data{member("hkbHandIkControlsModifierHand", "controlData")};
  std::size_t hand_ctl_hand_index{member("hkbHandIkControlsModifierHand", "handIndex")};
  std::size_t hand_ctl_hand_enable{member("hkbHandIkControlsModifierHand", "enable")};

  std::size_t hand_data_pos{member("hkbHandIkControlData", "targetPosition")};
  std::size_t hand_data_rot{member("hkbHandIkControlData", "targetRotation")};
  std::size_t hand_data_norm{member("hkbHandIkControlData", "targetNormal")};
  std::size_t hand_data_trans_frac{member("hkbHandIkControlData", "transformOnFraction")};
  std::size_t hand_data_norm_frac{member("hkbHandIkControlData", "normalOnFraction")};
  std::size_t hand_data_fade_in{member("hkbHandIkControlData", "fadeInDuration")};
  std::size_t hand_data_fade_out{member("hkbHandIkControlData", "fadeOutDuration")};
  std::size_t hand_data_extrap{member("hkbHandIkControlData", "extrapolationTimeStep")};
  std::size_t hand_data_chg_spd{member("hkbHandIkControlData", "handleChangeSpeed")};
  std::size_t hand_data_chg_mode{member("hkbHandIkControlData", "handleChangeMode")};
  std::size_t hand_data_fix_up{member("hkbHandIkControlData", "fixUp")};
};

HkxFootIkGains read_gains(const HkxSection& section, std::size_t base, const IkLayouts& L) {
  HkxFootIkGains g;
  g.on_off_gain = scalar_at<float>(section, base + L.gains_on_off);
  g.ground_ascending_gain = scalar_at<float>(section, base + L.gains_asc);
  g.ground_descending_gain = scalar_at<float>(section, base + L.gains_desc);
  g.foot_planted_gain = scalar_at<float>(section, base + L.gains_planted);
  g.foot_raised_gain = scalar_at<float>(section, base + L.gains_raised);
  g.foot_locking_gain = scalar_at<float>(section, base + L.gains_locking);
  g.world_from_model_feedback_gain = scalar_at<float>(section, base + L.gains_wfm_fb);
  g.error_up_down_bias = scalar_at<float>(section, base + L.gains_up_down);
  g.align_world_from_model_gain = scalar_at<float>(section, base + L.gains_align_wfm);
  g.hip_orientation_gain = scalar_at<float>(section, base + L.gains_hip_orient);
  g.max_knee_angle_difference = scalar_at<float>(section, base + L.gains_max_knee_diff);
  g.ankle_orientation_gain = scalar_at<float>(section, base + L.gains_ankle_orient);
  return g;
}

HkxBsLookAtBone read_bs_bone(const HkxSection& section,
                             std::size_t base,
                             std::size_t mod_index,
                             HkxBsLookAtBoneRole role,
                             const IkLayouts& L) {
  HkxBsLookAtBone b;
  b.modifier = mod_index;
  b.role = role;
  b.bone_index = scalar_at<std::int16_t>(section, base + L.bs_bone_index, -1);
  b.fwd_axis_ls = vec4_at(section, base + L.bs_bone_fwd);
  b.up_axis_ls = vec4_at(section, base + L.bs_bone_up);
  b.specify_axes_by_color = bool_at(section, base + L.bs_bone_spec_col);
  b.forward_axis_color = scalar_at<std::int8_t>(section, base + L.bs_bone_fwd_col);
  b.up_axis_color = scalar_at<std::int8_t>(section, base + L.bs_bone_up_col);
  b.limit_angle_degrees = scalar_at<float>(section, base + L.bs_bone_limit);
  b.limit_angle_left = scalar_at<float>(section, base + L.bs_bone_limit_l);
  b.limit_angle_right = scalar_at<float>(section, base + L.bs_bone_limit_r);
  b.limit_angle_up = scalar_at<float>(section, base + L.bs_bone_limit_u);
  b.limit_angle_down = scalar_at<float>(section, base + L.bs_bone_limit_d);
  b.on_gain = scalar_at<float>(section, base + L.bs_bone_on_gain);
  b.off_gain = scalar_at<float>(section, base + L.bs_bone_off_gain);
  b.on_lead_in = scalar_at<float>(section, base + L.bs_bone_on_lead);
  b.off_lead_in = scalar_at<float>(section, base + L.bs_bone_off_lead);
  b.rotate_about_axes = bool_at(section, base + L.bs_bone_rot_axes, true);
  b.enabled = bool_at(section, base + L.bs_bone_enabled);
  b.draw_debug_info = bool_at(section, base + L.bs_bone_debug);
  return b;
}

HkxStatus read_foot_driver_info(const HkxSection& section,
                                std::size_t object_index,
                                const HkxObjectView& object,
                                const IkLayouts& L,
                                HkxIkModel& out) {
  if (object.data.size() < L.foot_drv_size) return HkxStatus::Truncated;
  const std::size_t base = object.offset;
  HkxFootIkDriver drv;
  drv.object = object_index;
  drv.kind = HkxFootIkDriverKind::DriverInfo;
  drv.raycast_distance_up = scalar_at<float>(section, base + L.foot_drv_ray_up);
  drv.raycast_distance_down = scalar_at<float>(section, base + L.foot_drv_ray_down);
  drv.original_ground_height_ms = scalar_at<float>(section, base + L.foot_drv_ground_h);
  drv.vertical_offset = scalar_at<float>(section, base + L.foot_drv_vert_off);
  drv.collision_filter_info = scalar_at<std::uint32_t>(section, base + L.foot_drv_col_filter);
  drv.forward_align_fraction = scalar_at<float>(section, base + L.foot_drv_fwd_align);
  drv.sideways_align_fraction = scalar_at<float>(section, base + L.foot_drv_side_align);
  drv.sideways_sample_width = scalar_at<float>(section, base + L.foot_drv_side_width);
  drv.lock_feet_when_planted = bool_at(section, base + L.foot_drv_lock_feet);
  drv.use_character_up_vector = bool_at(section, base + L.foot_drv_char_up);
  drv.is_quadruped_narrow = bool_at(section, base + L.foot_drv_quad);
  drv.keep_source_foot_end_above_ground = bool_at(section, base + L.foot_drv_keep_above);

  Elements legs{};
  if (const HkxStatus st = elements_at(section, base + L.foot_drv_legs, k_pointer_size, L.foot_drv_leg_size, legs);
      st != HkxStatus::Ok) {
    return st;
  }
  const std::size_t drv_index = out.foot_ik_drivers.size();
  drv.first_leg = out.foot_ik_legs.size();
  drv.leg_count = legs.count;
  for (std::size_t i = 0; i < legs.count; ++i) {
    const std::size_t at = legs.first + i * L.foot_drv_leg_size;
    HkxFootIkLeg leg;
    leg.driver = drv_index;
    leg.knee_axis_ls = vec4_at(section, at + L.foot_drv_leg_knee_axis);
    leg.foot_end_ls = vec4_at(section, at + L.foot_drv_leg_foot_end);
    leg.foot_planted_ankle_height_ms = scalar_at<float>(section, at + L.foot_drv_leg_planted_h);
    leg.foot_raised_ankle_height_ms = scalar_at<float>(section, at + L.foot_drv_leg_raised_h);
    leg.max_ankle_height_ms = scalar_at<float>(section, at + L.foot_drv_leg_max_h);
    leg.min_ankle_height_ms = scalar_at<float>(section, at + L.foot_drv_leg_min_h);
    leg.max_knee_angle_degrees = scalar_at<float>(section, at + L.foot_drv_leg_max_knee);
    leg.min_knee_angle_degrees = scalar_at<float>(section, at + L.foot_drv_leg_min_knee);
    leg.max_ankle_angle_degrees = scalar_at<float>(section, at + L.foot_drv_leg_max_ankle);
    leg.hip_index = scalar_at<std::int16_t>(section, at + L.foot_drv_leg_hip, -1);
    leg.hip_sibling_index = scalar_at<std::int16_t>(section, at + L.foot_drv_leg_hip_sib, -1);
    leg.knee_index = scalar_at<std::int16_t>(section, at + L.foot_drv_leg_knee, -1);
    leg.knee_sibling_index = scalar_at<std::int16_t>(section, at + L.foot_drv_leg_knee_sib, -1);
    leg.ankle_index = scalar_at<std::int16_t>(section, at + L.foot_drv_leg_ankle, -1);
    out.foot_ik_legs.push_back(leg);
  }
  out.foot_ik_drivers.push_back(std::move(drv));
  return HkxStatus::Ok;
}

HkxStatus read_foot_modifier(const HkxSection& section,
                             std::size_t object_index,
                             const HkxObjectView& object,
                             const IkLayouts& L,
                             HkxIkModel& out) {
  if (object.data.size() < L.foot_mod_size) return HkxStatus::Truncated;
  const std::size_t base = object.offset;
  HkxFootIkDriver drv;
  drv.object = object_index;
  drv.kind = HkxFootIkDriverKind::Modifier;
  drv.name = string_ptr_at(section, base + L.node_name);
  drv.enable = bool_at(section, base + L.mod_enable, true);
  drv.has_gains = true;
  drv.gains = read_gains(section, base + L.foot_mod_gains, L);
  drv.raycast_distance_up = scalar_at<float>(section, base + L.foot_mod_ray_up);
  drv.raycast_distance_down = scalar_at<float>(section, base + L.foot_mod_ray_down);
  drv.original_ground_height_ms = scalar_at<float>(section, base + L.foot_mod_ground_h);
  drv.vertical_offset = scalar_at<float>(section, base + L.foot_mod_vert_off);
  drv.collision_filter_info = scalar_at<std::uint32_t>(section, base + L.foot_mod_col_filter);
  drv.forward_align_fraction = scalar_at<float>(section, base + L.foot_mod_fwd_align);
  drv.sideways_align_fraction = scalar_at<float>(section, base + L.foot_mod_side_align);
  drv.sideways_sample_width = scalar_at<float>(section, base + L.foot_mod_side_width);
  drv.lock_feet_when_planted = bool_at(section, base + L.foot_mod_lock_feet);
  drv.use_character_up_vector = bool_at(section, base + L.foot_mod_char_up);
  drv.keep_source_foot_end_above_ground = bool_at(section, base + L.foot_mod_keep_above);
  drv.align_mode = scalar_at<std::int8_t>(section, base + L.foot_mod_align_mode);

  Elements legs{};
  if (const HkxStatus st = elements_at(section, base + L.foot_mod_legs, k_pointer_size, L.foot_mod_leg_size, legs);
      st != HkxStatus::Ok) {
    return st;
  }
  const std::size_t drv_index = out.foot_ik_drivers.size();
  drv.first_leg = out.foot_ik_legs.size();
  drv.leg_count = legs.count;
  for (std::size_t i = 0; i < legs.count; ++i) {
    const std::size_t at = legs.first + i * L.foot_mod_leg_size;
    HkxFootIkLeg leg;
    leg.driver = drv_index;
    leg.knee_axis_ls = vec4_at(section, at + L.foot_mod_leg_knee_axis);
    leg.foot_end_ls = vec4_at(section, at + L.foot_mod_leg_foot_end);
    leg.foot_planted_ankle_height_ms = scalar_at<float>(section, at + L.foot_mod_leg_planted_h);
    leg.foot_raised_ankle_height_ms = scalar_at<float>(section, at + L.foot_mod_leg_raised_h);
    leg.max_ankle_height_ms = scalar_at<float>(section, at + L.foot_mod_leg_max_h);
    leg.min_ankle_height_ms = scalar_at<float>(section, at + L.foot_mod_leg_min_h);
    leg.max_knee_angle_degrees = scalar_at<float>(section, at + L.foot_mod_leg_max_knee);
    leg.min_knee_angle_degrees = scalar_at<float>(section, at + L.foot_mod_leg_min_knee);
    leg.hip_index = scalar_at<std::int16_t>(section, at + L.foot_mod_leg_hip, -1);
    leg.knee_index = scalar_at<std::int16_t>(section, at + L.foot_mod_leg_knee, -1);
    leg.ankle_index = scalar_at<std::int16_t>(section, at + L.foot_mod_leg_ankle, -1);
    out.foot_ik_legs.push_back(leg);
  }
  out.foot_ik_drivers.push_back(std::move(drv));
  return HkxStatus::Ok;
}

HkxStatus read_foot_controls(const HkxSection& section,
                             std::size_t object_index,
                             const HkxObjectView& object,
                             const IkLayouts& L,
                             HkxIkModel& out) {
  if (object.data.size() < L.foot_ctl_size) return HkxStatus::Truncated;
  const std::size_t base = object.offset;
  HkxFootIkControls ctl;
  ctl.object = object_index;
  ctl.name = string_ptr_at(section, base + L.node_name);
  ctl.enable = bool_at(section, base + L.mod_enable, true);
  ctl.gains = read_gains(section, base + L.foot_ctl_data + L.foot_ctl_data_gains, L);
  ctl.error_out_translation = vec4_at(section, base + L.foot_ctl_err_trans);
  ctl.align_with_ground_rotation = vec4_at(section, base + L.foot_ctl_align_rot);

  Elements legs{};
  if (const HkxStatus st = elements_at(section, base + L.foot_ctl_legs, k_pointer_size, L.foot_ctl_leg_size, legs);
      st != HkxStatus::Ok) {
    return st;
  }
  const std::size_t ctl_index = out.foot_ik_controls.size();
  ctl.first_leg = out.foot_ik_control_legs.size();
  ctl.leg_count = legs.count;
  for (std::size_t i = 0; i < legs.count; ++i) {
    const std::size_t at = legs.first + i * L.foot_ctl_leg_size;
    HkxFootIkControlLeg leg;
    leg.controls = ctl_index;
    leg.ground_position = vec4_at(section, at + L.foot_ctl_leg_ground);
    leg.vertical_error = scalar_at<float>(section, at + L.foot_ctl_leg_verr);
    leg.hit_something = bool_at(section, at + L.foot_ctl_leg_hit);
    leg.is_planted_ms = bool_at(section, at + L.foot_ctl_leg_planted);
    leg.enabled = bool_at(section, at + L.foot_ctl_leg_enabled);
    out.foot_ik_control_legs.push_back(leg);
  }
  out.foot_ik_controls.push_back(std::move(ctl));
  return HkxStatus::Ok;
}

HkxStatus read_look_at(const HkxSection& section,
                       std::size_t object_index,
                       const HkxObjectView& object,
                       const IkLayouts& L,
                       HkxIkModel& out) {
  if (object.data.size() < L.look_size) return HkxStatus::Truncated;
  const std::size_t base = object.offset;
  HkxLookAtModifier mod;
  mod.object = object_index;
  mod.name = string_ptr_at(section, base + L.node_name);
  mod.enable = bool_at(section, base + L.mod_enable, true);
  mod.target_ws = vec4_at(section, base + L.look_target_ws);
  mod.head_forward_ls = vec4_at(section, base + L.look_head_fwd);
  mod.neck_forward_ls = vec4_at(section, base + L.look_neck_fwd);
  mod.neck_right_ls = vec4_at(section, base + L.look_neck_right);
  mod.eye_position_hs = vec4_at(section, base + L.look_eye_pos);
  mod.new_target_gain = scalar_at<float>(section, base + L.look_new_gain);
  mod.on_gain = scalar_at<float>(section, base + L.look_on_gain);
  mod.off_gain = scalar_at<float>(section, base + L.look_off_gain);
  mod.limit_angle_degrees = scalar_at<float>(section, base + L.look_limit);
  mod.limit_angle_left = scalar_at<float>(section, base + L.look_limit_l);
  mod.limit_angle_right = scalar_at<float>(section, base + L.look_limit_r);
  mod.limit_angle_up = scalar_at<float>(section, base + L.look_limit_u);
  mod.limit_angle_down = scalar_at<float>(section, base + L.look_limit_d);
  mod.head_index = scalar_at<std::int16_t>(section, base + L.look_head_idx, -1);
  mod.neck_index = scalar_at<std::int16_t>(section, base + L.look_neck_idx, -1);
  mod.is_on = bool_at(section, base + L.look_is_on);
  mod.individual_limits_on = bool_at(section, base + L.look_ind_limits);
  mod.is_target_inside_limit_cone = bool_at(section, base + L.look_in_cone);
  out.look_at_modifiers.push_back(std::move(mod));
  return HkxStatus::Ok;
}

HkxStatus read_bs_look_at(const HkxSection& section,
                          std::size_t object_index,
                          const HkxObjectView& object,
                          const IkLayouts& L,
                          HkxIkModel& out) {
  if (object.data.size() < L.bs_look_size) return HkxStatus::Truncated;
  const std::size_t base = object.offset;
  HkxBsLookAtModifier mod;
  mod.object = object_index;
  mod.name = string_ptr_at(section, base + L.node_name);
  mod.enable = bool_at(section, base + L.mod_enable, true);
  mod.additive = bool_at(section, base + L.bs_look_additive);
  mod.clamp_additive = bool_at(section, base + L.bs_look_clamp);
  mod.target_mode = scalar_at<std::int8_t>(section, base + L.bs_look_target);
  mod.head_tracking_on_1 = bool_at(section, base + L.bs_look_ht1, true);
  mod.head_tracking_on_2 = bool_at(section, base + L.bs_look_ht2, true);
  mod.character_type = scalar_at<std::int8_t>(section, base + L.bs_look_char_type);
  mod.use_individual_limit_angles = bool_at(section, base + L.bs_look_use_ind);
  mod.limit_angle_threshold_degrees = scalar_at<float>(section, base + L.bs_look_thresh);
  mod.continue_look_outside_of_limit = bool_at(section, base + L.bs_look_cont);
  mod.on_gain = scalar_at<float>(section, base + L.bs_look_on_gain);
  mod.off_gain = scalar_at<float>(section, base + L.bs_look_off_gain);
  mod.on_lead_in = scalar_at<float>(section, base + L.bs_look_on_lead);
  mod.off_lead_in = scalar_at<float>(section, base + L.bs_look_off_lead);
  mod.use_bone_gains = bool_at(section, base + L.bs_look_use_bone_g);
  mod.ref_pose_blend_gain = scalar_at<float>(section, base + L.bs_look_ref_gain);
  mod.restore_default_ref_pos_event_id = scalar_at<std::int32_t>(section, base + L.bs_look_restore_evt, -1);
  mod.target_location = vec4_at(section, base + L.bs_look_target_loc);
  mod.target_outside_limits = bool_at(section, base + L.bs_look_out_limits);
  mod.target_out_of_limit_event_id = scalar_at<std::int32_t>(section, base + L.bs_look_out_evt + L.event_base_id, -1);
  mod.snap_to_target_event_id = scalar_at<std::int32_t>(section, base + L.bs_look_snap_evt, -1);
  mod.look_active = bool_at(section, base + L.bs_look_active);
  mod.modification_active = bool_at(section, base + L.bs_look_mod_active);
  mod.look_at_camera_x = scalar_at<float>(section, base + L.bs_look_cam_x);
  mod.look_at_camera_y = scalar_at<float>(section, base + L.bs_look_cam_y);
  mod.look_at_camera_z = scalar_at<float>(section, base + L.bs_look_cam_z);
  mod.draw_debug_info = bool_at(section, base + L.bs_look_debug);

  Elements bones{};
  if (const HkxStatus st = elements_at(section, base + L.bs_look_bones, k_pointer_size, L.bs_bone_size, bones);
      st != HkxStatus::Ok) {
    return st;
  }
  Elements eye_bones{};
  if (const HkxStatus st = elements_at(section, base + L.bs_look_eye_bones, k_pointer_size, L.bs_bone_size, eye_bones);
      st != HkxStatus::Ok) {
    return st;
  }

  const std::size_t mod_index = out.bs_look_at_modifiers.size();
  mod.first_bone = out.bs_look_at_bones.size();
  out.bs_look_at_bones.push_back(
      read_bs_bone(section, base + L.bs_look_root_bone, mod_index, HkxBsLookAtBoneRole::Root, L));
  for (std::size_t i = 0; i < bones.count; ++i) {
    out.bs_look_at_bones.push_back(
        read_bs_bone(section, bones.first + i * L.bs_bone_size, mod_index, HkxBsLookAtBoneRole::Bone, L));
  }
  for (std::size_t i = 0; i < eye_bones.count; ++i) {
    out.bs_look_at_bones.push_back(
        read_bs_bone(section, eye_bones.first + i * L.bs_bone_size, mod_index, HkxBsLookAtBoneRole::EyeBone, L));
  }
  mod.bone_count = out.bs_look_at_bones.size() - mod.first_bone;
  out.bs_look_at_modifiers.push_back(std::move(mod));
  return HkxStatus::Ok;
}

HkxStatus read_bs_direct_at(const HkxSection& section,
                            std::size_t object_index,
                            const HkxObjectView& object,
                            const IkLayouts& L,
                            HkxIkModel& out) {
  if (object.data.size() < L.bs_dir_size) return HkxStatus::Truncated;
  const std::size_t base = object.offset;
  HkxBsDirectAtModifier mod;
  mod.object = object_index;
  mod.name = string_ptr_at(section, base + L.node_name);
  mod.enable = bool_at(section, base + L.mod_enable, true);
  mod.direct_at_on = bool_at(section, base + L.bs_dir_on, true);
  mod.target = scalar_at<std::int8_t>(section, base + L.bs_dir_target);
  mod.context = scalar_at<std::int8_t>(section, base + L.bs_dir_context);
  mod.source_bone_index = scalar_at<std::int16_t>(section, base + L.bs_dir_src_bone, -1);
  mod.offsets_character_relative = bool_at(section, base + L.bs_dir_char_rel, true);
  mod.start_bone_index = scalar_at<std::int16_t>(section, base + L.bs_dir_start_bone, -1);
  mod.end_bone_index = scalar_at<std::int16_t>(section, base + L.bs_dir_end_bone, -1);
  mod.limit_heading_degrees_ccw = scalar_at<float>(section, base + L.bs_dir_lim_ccw, 90.0f);
  mod.limit_heading_degrees_cw = scalar_at<float>(section, base + L.bs_dir_lim_cw, 90.0f);
  mod.limit_pitch_degrees_up = scalar_at<float>(section, base + L.bs_dir_lim_up, 90.0f);
  mod.limit_pitch_degrees_down = scalar_at<float>(section, base + L.bs_dir_lim_down, 90.0f);
  mod.on_gain = scalar_at<float>(section, base + L.bs_dir_on_gain, 0.05f);
  mod.off_gain = scalar_at<float>(section, base + L.bs_dir_off_gain, 0.05f);
  mod.on_lead_in = scalar_at<float>(section, base + L.bs_dir_on_lead, 1.0f);
  mod.off_lead_in = scalar_at<float>(section, base + L.bs_dir_off_lead, 1.0f);
  mod.initial_heading_offset = scalar_at<float>(section, base + L.bs_dir_init_head);
  mod.initial_pitch_offset = scalar_at<float>(section, base + L.bs_dir_init_pitch);
  mod.initial_gain = scalar_at<float>(section, base + L.bs_dir_init_gain);
  mod.allow_source_bone_pose_capture = bool_at(section, base + L.bs_dir_allow_cap, true);
  mod.source_bone_pose_capture_blend_gain = scalar_at<float>(section, base + L.bs_dir_cap_gain, 0.05f);
  mod.use_current_source_bone_pose_event_id = scalar_at<std::int32_t>(section, base + L.bs_dir_use_pose_evt, -1);
  mod.counteract_source_bone_world_space_delta = bool_at(section, base + L.bs_dir_counteract);
  mod.snap_to_target_event_id = scalar_at<std::int32_t>(section, base + L.bs_dir_snap_evt, -1);
  mod.direct_at_camera_x = scalar_at<float>(section, base + L.bs_dir_cam_x);
  mod.direct_at_camera_y = scalar_at<float>(section, base + L.bs_dir_cam_y);
  mod.direct_at_camera_z = scalar_at<float>(section, base + L.bs_dir_cam_z);
  mod.draw_debug_info = bool_at(section, base + L.bs_dir_debug);
  mod.active = bool_at(section, base + L.bs_dir_active);
  mod.current_heading_offset = scalar_at<float>(section, base + L.bs_dir_cur_head);
  mod.current_pitch_offset = scalar_at<float>(section, base + L.bs_dir_cur_pitch);
  mod.current_gain = scalar_at<float>(section, base + L.bs_dir_cur_gain);
  out.bs_direct_at_modifiers.push_back(std::move(mod));
  return HkxStatus::Ok;
}

HkxStatus read_bs_limb_ik(const HkxSection& section,
                          std::size_t object_index,
                          const HkxObjectView& object,
                          const IkLayouts& L,
                          HkxIkModel& out) {
  if (object.data.size() < L.bs_limb_size) return HkxStatus::Truncated;
  const std::size_t base = object.offset;
  HkxBsLimbIkModifier mod;
  mod.object = object_index;
  mod.name = string_ptr_at(section, base + L.node_name);
  mod.enable = bool_at(section, base + L.mod_enable, true);
  mod.limit_angle_degrees = scalar_at<float>(section, base + L.bs_limb_limit, 90.0f);
  mod.start_bone_index = scalar_at<std::int16_t>(section, base + L.bs_limb_start, -1);
  mod.end_bone_index = scalar_at<std::int16_t>(section, base + L.bs_limb_end, -1);
  mod.gain = scalar_at<float>(section, base + L.bs_limb_gain, 0.5f);
  mod.bone_radius = scalar_at<float>(section, base + L.bs_limb_radius, 0.8f);
  mod.cast_offset = scalar_at<float>(section, base + L.bs_limb_cast, 3.0f);
  out.bs_limb_ik_modifiers.push_back(std::move(mod));
  return HkxStatus::Ok;
}

HkxStatus read_hand_driver(const HkxSection& section,
                           std::size_t object_index,
                           const HkxObjectView& object,
                           HkxHandIkDriverKind kind,
                           const IkLayouts& L,
                           HkxIkModel& out) {
  const std::size_t min_size = kind == HkxHandIkDriverKind::DriverInfo ? L.hand_drv_size : L.hand_mod_size;
  if (object.data.size() < min_size) return HkxStatus::Truncated;
  const std::size_t base = object.offset;
  HkxHandIkDriver drv;
  drv.object = object_index;
  drv.kind = kind;
  if (kind == HkxHandIkDriverKind::Modifier) {
    drv.name = string_ptr_at(section, base + L.node_name);
    drv.enable = bool_at(section, base + L.mod_enable, true);
  }
  const std::size_t hands_off = kind == HkxHandIkDriverKind::DriverInfo ? L.hand_drv_hands : L.hand_mod_hands;
  const std::size_t curve_off = kind == HkxHandIkDriverKind::DriverInfo ? L.hand_drv_curve : L.hand_mod_curve;
  drv.fade_in_out_curve = scalar_at<std::int8_t>(section, base + curve_off);

  Elements hands{};
  if (const HkxStatus st = elements_at(section, base + hands_off, k_pointer_size, L.hand_entry_size, hands);
      st != HkxStatus::Ok) {
    return st;
  }
  const std::size_t drv_index = out.hand_ik_drivers.size();
  drv.first_hand = out.hand_ik_hands.size();
  drv.hand_count = hands.count;
  for (std::size_t i = 0; i < hands.count; ++i) {
    const std::size_t at = hands.first + i * L.hand_entry_size;
    HkxHandIkHand h;
    h.driver = drv_index;
    h.elbow_axis_ls = vec4_at(section, at + L.hand_entry_elbow_axis);
    h.back_hand_normal_ls = vec4_at(section, at + L.hand_entry_back_norm);
    h.hand_offset_ls = vec4_at(section, at + L.hand_entry_offset);
    h.hand_orientation_offset_ls = vec4_at(section, at + L.hand_entry_orient);
    h.max_elbow_angle_degrees = scalar_at<float>(section, at + L.hand_entry_max_elbow);
    h.min_elbow_angle_degrees = scalar_at<float>(section, at + L.hand_entry_min_elbow);
    h.shoulder_index = scalar_at<std::int16_t>(section, at + L.hand_entry_shoulder, -1);
    h.shoulder_sibling_index = scalar_at<std::int16_t>(section, at + L.hand_entry_shoulder_sib, -1);
    h.elbow_index = scalar_at<std::int16_t>(section, at + L.hand_entry_elbow, -1);
    h.elbow_sibling_index = scalar_at<std::int16_t>(section, at + L.hand_entry_elbow_sib, -1);
    h.wrist_index = scalar_at<std::int16_t>(section, at + L.hand_entry_wrist, -1);
    h.enforce_end_position = bool_at(section, at + L.hand_entry_enf_pos);
    h.enforce_end_rotation = bool_at(section, at + L.hand_entry_enf_rot);
    h.local_frame_name = string_ptr_at(section, at + L.hand_entry_frame);
    out.hand_ik_hands.push_back(std::move(h));
  }
  out.hand_ik_drivers.push_back(std::move(drv));
  return HkxStatus::Ok;
}

HkxStatus read_hand_controls(const HkxSection& section,
                             std::size_t object_index,
                             const HkxObjectView& object,
                             const IkLayouts& L,
                             HkxIkModel& out) {
  if (object.data.size() < L.hand_ctl_size) return HkxStatus::Truncated;
  const std::size_t base = object.offset;
  HkxHandIkControls ctl;
  ctl.object = object_index;
  ctl.name = string_ptr_at(section, base + L.node_name);
  ctl.enable = bool_at(section, base + L.mod_enable, true);

  Elements hands{};
  if (const HkxStatus st = elements_at(section, base + L.hand_ctl_hands, k_pointer_size, L.hand_ctl_hand_size, hands);
      st != HkxStatus::Ok) {
    return st;
  }
  const std::size_t ctl_index = out.hand_ik_controls.size();
  ctl.first_hand = out.hand_ik_control_hands.size();
  ctl.hand_count = hands.count;
  for (std::size_t i = 0; i < hands.count; ++i) {
    const std::size_t at = hands.first + i * L.hand_ctl_hand_size;
    const std::size_t data_at = at + L.hand_ctl_hand_data;
    HkxHandIkControlHand h;
    h.controls = ctl_index;
    h.target_position = vec4_at(section, data_at + L.hand_data_pos);
    h.target_rotation = vec4_at(section, data_at + L.hand_data_rot);
    h.target_normal = vec4_at(section, data_at + L.hand_data_norm);
    h.transform_on_fraction = scalar_at<float>(section, data_at + L.hand_data_trans_frac);
    h.normal_on_fraction = scalar_at<float>(section, data_at + L.hand_data_norm_frac);
    h.fade_in_duration = scalar_at<float>(section, data_at + L.hand_data_fade_in);
    h.fade_out_duration = scalar_at<float>(section, data_at + L.hand_data_fade_out);
    h.extrapolation_time_step = scalar_at<float>(section, data_at + L.hand_data_extrap);
    h.handle_change_speed = scalar_at<float>(section, data_at + L.hand_data_chg_spd);
    h.handle_change_mode = scalar_at<std::int8_t>(section, data_at + L.hand_data_chg_mode);
    h.fix_up = bool_at(section, data_at + L.hand_data_fix_up);
    h.hand_index = scalar_at<std::int32_t>(section, at + L.hand_ctl_hand_index, -1);
    h.enable = bool_at(section, at + L.hand_ctl_hand_enable);
    out.hand_ik_control_hands.push_back(h);
  }
  out.hand_ik_controls.push_back(std::move(ctl));
  return HkxStatus::Ok;
}

}  // namespace

HkxStatus read_ik_model(const HkxPackfile& packfile, HkxIkModel& out) {
  out = {};
  if (packfile.pointer_size != k_pointer_size) return HkxStatus::UnsupportedLayout;
  if (packfile.data_section >= packfile.sections.size()) return HkxStatus::BadSection;
  const IkLayouts L;
  if (!L.ok) return HkxStatus::MissingObject;
  const HkxSection& section = packfile.sections[packfile.data_section];

  for (std::size_t i = 0; i < packfile.objects.size(); ++i) {
    const HkxObjectView& obj = packfile.objects[i];
    HkxStatus st = HkxStatus::Ok;
    if (obj.class_name == "hkbFootIkDriverInfo") {
      st = read_foot_driver_info(section, i, obj, L, out);
    } else if (obj.class_name == "hkbFootIkModifier") {
      st = read_foot_modifier(section, i, obj, L, out);
    } else if (obj.class_name == "hkbFootIkControlsModifier") {
      st = read_foot_controls(section, i, obj, L, out);
    } else if (obj.class_name == "hkbLookAtModifier") {
      st = read_look_at(section, i, obj, L, out);
    } else if (obj.class_name == "BSLookAtModifier") {
      st = read_bs_look_at(section, i, obj, L, out);
    } else if (obj.class_name == "BSDirectAtModifier") {
      st = read_bs_direct_at(section, i, obj, L, out);
    } else if (obj.class_name == "BSLimbIKModifier") {
      st = read_bs_limb_ik(section, i, obj, L, out);
    } else if (obj.class_name == "hkbHandIkDriverInfo") {
      st = read_hand_driver(section, i, obj, HkxHandIkDriverKind::DriverInfo, L, out);
    } else if (obj.class_name == "hkbHandIkModifier") {
      st = read_hand_driver(section, i, obj, HkxHandIkDriverKind::Modifier, L, out);
    } else if (obj.class_name == "hkbHandIkControlsModifier") {
      st = read_hand_controls(section, i, obj, L, out);
    }
    if (st != HkxStatus::Ok) {
      out = {};
      return st;
    }
  }
  return out.empty() ? HkxStatus::MissingObject : HkxStatus::Ok;
}

}  // namespace fo4::hkx
