#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <vector>

#include "fo4/hkx/packfile.hpp"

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
  bool specify_axes_by_color{false};
  std::int8_t forward_axis_color{0};
  std::int8_t up_axis_color{0};
  float limit_angle_degrees{0.0f};
  float limit_angle_left{0.0f};
  float limit_angle_right{0.0f};
  float limit_angle_up{0.0f};
  float limit_angle_down{0.0f};
  float on_gain{0.0f};
  float off_gain{0.0f};
  float on_lead_in{0.0f};
  float off_lead_in{0.0f};
  bool rotate_about_axes{true};
  bool enabled{false};
  bool draw_debug_info{false};
};

// Invariant: bones for one BSLookAtModifier (root, body bones, eye bones) are contiguous in HkxIkModel::bs_look_at_bones.
struct HkxBsLookAtModifier {
  std::size_t object{0};
  std::string name;
  bool enable{true};
  bool additive{false};
  bool clamp_additive{false};
  std::int8_t target_mode{0};
  bool head_tracking_on_1{true};
  bool head_tracking_on_2{true};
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
  std::int32_t restore_default_ref_pos_event_id{-1};
  std::array<float, 4> target_location{};
  bool target_outside_limits{false};
  std::int32_t target_out_of_limit_event_id{-1};
  std::int32_t snap_to_target_event_id{-1};
  bool look_active{false};
  bool modification_active{false};
  float look_at_camera_x{0.0f};
  float look_at_camera_y{0.0f};
  float look_at_camera_z{0.0f};
  bool draw_debug_info{false};
  std::size_t first_bone{0};
  std::size_t bone_count{0};
};

struct HkxBsDirectAtModifier {
  std::size_t object{0};
  std::string name;
  bool enable{true};
  bool direct_at_on{true};
  std::int8_t target{0};
  std::int8_t context{0};
  std::int16_t source_bone_index{-1};
  bool offsets_character_relative{true};
  std::int16_t start_bone_index{-1};
  std::int16_t end_bone_index{-1};
  float limit_heading_degrees_ccw{90.0f};
  float limit_heading_degrees_cw{90.0f};
  float limit_pitch_degrees_up{90.0f};
  float limit_pitch_degrees_down{90.0f};
  float on_gain{0.05f};
  float off_gain{0.05f};
  float on_lead_in{1.0f};
  float off_lead_in{1.0f};
  float initial_heading_offset{0.0f};
  float initial_pitch_offset{0.0f};
  float initial_gain{0.0f};
  bool allow_source_bone_pose_capture{true};
  float source_bone_pose_capture_blend_gain{0.05f};
  std::int32_t use_current_source_bone_pose_event_id{-1};
  bool counteract_source_bone_world_space_delta{false};
  std::int32_t snap_to_target_event_id{-1};
  float direct_at_camera_x{0.0f};
  float direct_at_camera_y{0.0f};
  float direct_at_camera_z{0.0f};
  bool draw_debug_info{false};
  bool active{false};
  float current_heading_offset{0.0f};
  float current_pitch_offset{0.0f};
  float current_gain{0.0f};
};

struct HkxBsLimbIkModifier {
  std::size_t object{0};
  std::string name;
  bool enable{true};
  float limit_angle_degrees{90.0f};
  std::int16_t start_bone_index{-1};
  std::int16_t end_bone_index{-1};
  float gain{0.5f};
  float bone_radius{0.8f};
  float cast_offset{3.0f};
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
  std::vector<HkxBsDirectAtModifier> bs_direct_at_modifiers;
  std::vector<HkxBsLimbIkModifier> bs_limb_ik_modifiers;
  std::vector<HkxHandIkDriver> hand_ik_drivers;
  std::vector<HkxHandIkHand> hand_ik_hands;
  std::vector<HkxHandIkControls> hand_ik_controls;
  std::vector<HkxHandIkControlHand> hand_ik_control_hands;

  bool empty() const noexcept {
    return foot_ik_drivers.empty() && foot_ik_controls.empty() && look_at_modifiers.empty() &&
           bs_look_at_modifiers.empty() && bs_direct_at_modifiers.empty() && bs_limb_ik_modifiers.empty() &&
           hand_ik_drivers.empty() && hand_ik_controls.empty();
  }
};

// Requires a 64-bit Havok packfile; returns MissingObject when none of the supported IK classes are present.
HkxStatus read_ik_model(const HkxPackfile& packfile, HkxIkModel& out);

}  // namespace fo4::hkx

namespace fo4::hkx {

struct HkxQsTransform {
  std::array<float, 3> translation{};
  std::array<float, 4> rotation{};
  std::array<float, 3> scale{};
};

// Requires the index to stay stable: an unnamed slot keeps its place so a binding's slot index still addresses it.
struct HkxSkeletonFloatSlot {
  std::string name;
  bool named{false};
};

// Invariant: has_frame records whether localFrame resolved, so a null frame is reported rather than dropped.
struct HkxSkeletonLocalFrame {
  std::int16_t bone_index{0};
  bool has_frame{false};
  std::size_t frame_offset{0};
};

struct HkxSkeletonPartition {
  std::string name;
  bool named{false};
  std::int16_t start_bone{0};
  std::int16_t num_bones{0};
};

struct HkxSkeleton {
  std::string name;
  std::vector<std::string> bone_names;
  std::vector<std::int16_t> parent_indices;
  std::vector<HkxQsTransform> reference_pose;
  // Invariant: one entry per bone, so a caller may index this by bone exactly like bone_names.
  std::vector<bool> lock_translation;
  std::vector<float> reference_floats;
  std::vector<HkxSkeletonFloatSlot> float_slots;
  std::vector<HkxSkeletonLocalFrame> local_frames;
  std::vector<HkxSkeletonPartition> partitions;
};

HkxStatus read_skeleton(const HkxPackfile& packfile, HkxSkeleton& out);

// Constraint: the object must be an hkaSkeleton view of this packfile; it is decoded alone, ignoring the animation binding.
HkxStatus read_skeleton_object(const HkxPackfile& packfile, const HkxObjectView& object, HkxSkeleton& out);

}  // namespace fo4::hkx

namespace fo4::hkx {

struct HkxBoneInfo {
  std::size_t index{0};
  std::string name;
  std::int16_t parent{-1};
  std::size_t depth{0};
  std::vector<std::size_t> children;
  // Constraint: the partner is another bone in this skeleton, never a name guessed from the left/right prefix alone.
  std::string opposite;
};

struct HkxSkeletonDocument {
  std::string name;
  std::vector<HkxBoneInfo> bones;
  std::vector<std::string> roots;
  bool has_reference_pose{false};
  std::vector<std::string> diagnostics;
};

HkxSkeletonDocument skeleton_document(const HkxSkeleton& skeleton);

enum class HkxSkeletonEditKind : std::uint8_t {
  Rename = 0,
  Reparent = 1,
  Remove = 2,
  SetPose = 3,
  SetLock = 4,
};

struct HkxSkeletonEdit {
  HkxSkeletonEditKind kind{HkxSkeletonEditKind::Rename};
  std::size_t bone{0};
  std::string name;
  std::int16_t parent{-1};
  HkxQsTransform pose{};
  bool locked{false};
};

struct HkxSkeletonEditReport {
  bool changed{false};
  std::string refusal;
};

// Requires the edit to keep names unique, every parent earlier than its child, and every removed bone childless.
// Invariant: a refused edit leaves `out` untouched, so a caller cannot save a half-applied skeleton.
HkxSkeletonEditReport apply_skeleton_edit(const HkxSkeleton& skeleton, const HkxSkeletonEdit& edit, HkxSkeleton& out);

}  // namespace fo4::hkx

namespace fo4::hkx {

// Constraint: lanes 3 and 11 are padding the file stores and the writer must keep, so equality compares every lane bit for bit.
struct HkxMapperTransform {
  static constexpr std::size_t kLaneCount = 12;
  std::array<float, kLaneCount> lanes{};

  static HkxMapperTransform identity() {
    HkxMapperTransform out;
    out.lanes[7] = 1.0f;
    out.lanes[8] = 1.0f;
    out.lanes[9] = 1.0f;
    out.lanes[10] = 1.0f;
    return out;
  }
  std::array<float, 3> translation() const { return {lanes[0], lanes[1], lanes[2]}; }
  std::array<float, 4> rotation() const { return {lanes[4], lanes[5], lanes[6], lanes[7]}; }
  std::array<float, 3> scale() const { return {lanes[8], lanes[9], lanes[10]}; }
};

inline bool operator==(const HkxMapperTransform& a, const HkxMapperTransform& b) {
  return std::memcmp(a.lanes.data(), b.lanes.data(), sizeof a.lanes) == 0;
}

struct HkxMapperSimpleRow {
  std::int16_t bone_a{0};
  std::int16_t bone_b{0};
  HkxMapperTransform a_from_b = HkxMapperTransform::identity();
  bool operator==(const HkxMapperSimpleRow&) const = default;
};

struct HkxMapperChainRow {
  std::int16_t start_bone_a{0};
  std::int16_t end_bone_a{0};
  std::int16_t start_bone_b{0};
  std::int16_t end_bone_b{0};
  HkxMapperTransform start_a_from_b = HkxMapperTransform::identity();
  HkxMapperTransform end_a_from_b = HkxMapperTransform::identity();
  bool operator==(const HkxMapperChainRow&) const = default;
};

struct HkxSkeletonMapper {
  // Constraint: the three indices are positions in the packfile's object order, so they must name the same objects on write.
  std::size_t object_index{0};
  std::size_t skeleton_a_object{0};
  std::size_t skeleton_b_object{0};
  HkxSkeleton skeleton_a;
  HkxSkeleton skeleton_b;
  std::int32_t mapping_type{0};
  bool keep_unmapped_local{false};
  std::vector<std::int16_t> unmapped_bones;
  HkxMapperTransform extracted_motion = HkxMapperTransform::identity();
  std::vector<HkxMapperSimpleRow> rows;
  std::vector<HkxMapperChainRow> chains;
};

// Constraint: every hkaSkeletonMapper must decode whole, so one unreadable member fails the read instead of being dropped.
// Constraint: a file with no mapper is MissingObject, so a caller never edits an empty list by accident.
HkxStatus read_skeleton_mappers(const HkxPackfile& packfile, std::vector<HkxSkeletonMapper>& out);

// Constraint: `edited` must be the list read from `source` with values changed: same count, order and skeleton pointers.
// Constraint: simple rows resize through a relocated run; chain rows, unmapped bones and extracted motion never resize or change.
// Constraint: a refusal must leave `out` untouched and, when `refusal` is given, fill it with the reason.
HkxStatus write_skeleton_mappers(std::span<const std::byte> source, const std::vector<HkxSkeletonMapper>& edited,
                                 std::vector<std::byte>& out, std::string* refusal = nullptr);

struct HkxMappingPair {
  std::int16_t bone_a{0};
  std::int16_t bone_b{0};
};

// Constraint: each authoring function returns an empty string on success and the refusal text otherwise.
// Constraint: a skeleton must have a finite unit-rotation reference pose, scale one and every parent before its child.
std::string check_mapping_pairs(const HkxSkeleton& skeleton_a, const HkxSkeleton& skeleton_b,
                                std::span<const HkxMappingPair> pairs);

// Constraint: a row must map A to B as inverse(world(A)) * world(B) in the reference pose, with scale one.
std::string build_skeleton_mapping(const HkxSkeleton& skeleton_a, const HkxSkeleton& skeleton_b,
                                   std::span<const HkxMappingPair> pairs, std::vector<HkxMapperSimpleRow>& out);

std::string reverse_mapping(std::span<const HkxMapperSimpleRow> rows, std::vector<HkxMapperSimpleRow>& out);

// Constraint: only the translation and rotation lanes of `transform` are replaced, so its scale and padding survive.
std::string recompute_mapping_row(const HkxSkeleton& skeleton_a, std::int16_t bone_a, const HkxSkeleton& skeleton_b,
                                  std::int16_t bone_b, HkxMapperTransform& transform);

enum class HkxMapperEditKind : std::uint8_t {
  SetRowBones = 0,
  SetRowTransform = 1,
  SetRowPose = 2,
  InsertRow = 3,
  InsertRowWithTransform = 4,
  RemoveRow = 5,
  SetChainBones = 6,
  SetChainTransforms = 7,
  SetMappingType = 8,
  SetKeepUnmappedLocal = 9,
  RecomputeRow = 10,
};

struct HkxMapperEdit {
  HkxMapperEditKind kind{HkxMapperEditKind::SetRowBones};
  std::size_t row{0};
  // Constraint: chain edits read bone_a/bone_b as the start bones and end_bone_a/end_bone_b as the end bones.
  std::int16_t bone_a{0};
  std::int16_t bone_b{0};
  std::int16_t end_bone_a{0};
  std::int16_t end_bone_b{0};
  // Constraint: SetRowPose requires only the translation and rotation lanes of `transform`; chain edits use both transforms.
  HkxMapperTransform transform = HkxMapperTransform::identity();
  HkxMapperTransform end_transform = HkxMapperTransform::identity();
  std::int32_t mapping_type{0};
  bool flag{false};
  bool allow_duplicate_pair{false};
};

struct HkxMapperEditReport {
  bool changed{false};
  std::string refusal;
};

// Constraint: the edit must keep bones in range, transforms finite with a unit rotation, and mapping types 0 or 1.
// Constraint: a new duplicate pairing is refused, measured against `mapper` as given, because no saved copy exists here.
// Constraint: a refused edit must leave `out` untouched.
HkxMapperEditReport apply_mapper_edit(const HkxSkeletonMapper& mapper, const HkxMapperEdit& edit,
                                      HkxSkeletonMapper& out);

}  // namespace fo4::hkx

namespace fo4::hkx {

struct HkxSkeletonWrite {
  std::vector<std::byte> bytes;
  bool changed{false};
  std::string refusal;
};

// Invariant: a refused list leaves `out` untouched and names the failing edit by its 1-based position.
HkxSkeletonEditReport apply_skeleton_edits(const HkxSkeleton& skeleton, std::span<const HkxSkeletonEdit> edits,
                                           HkxSkeleton& out, std::vector<std::size_t>* origin = nullptr);

// Invariant: any status other than Ok leaves out.bytes empty; Ok with changed false means the edits changed nothing.
HkxStatus write_skeleton(std::span<const std::byte> source, std::span<const HkxSkeletonEdit> edits,
                         HkxSkeletonWrite& out);

}  // namespace fo4::hkx
