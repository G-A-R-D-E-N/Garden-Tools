#include "fo4/c_api_hkx_plain.h"

#include "../core/c_api_internal.hpp"
#include "c_api_hkx_internal.hpp"
#include "../../hkx/animation/animation_internal.hpp"

#include "fo4/hkx/animation.hpp"

#include <array>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

namespace {

using namespace radicle_c_detail;
using fo4::hkx::HkxQsTransform;
using radicle_hkx_detail::need;
using radicle_hkx_detail::part_status;

constexpr CopyMessages k_values{"out_values and out_count are required", "failed to allocate HKX values"};

bool valid_time(float time) { return std::isfinite(time) && time >= 0.0f; }

void append_transform(std::vector<float>& values, const HkxQsTransform& bone) {
  values.insert(values.end(), bone.translation.begin(), bone.translation.end());
  values.insert(values.end(), bone.rotation.begin(), bone.rotation.end());
  values.insert(values.end(), bone.scale.begin(), bone.scale.end());
}

void append_pose(std::vector<float>& values, const fo4::hkx::HkxMotionPose& pose) {
  values.insert(values.end(), pose.position.begin(), pose.position.end());
  values.push_back(pose.turn_radians);
}

void copy_pose(float (&out)[4], const fo4::hkx::HkxMotionPose& pose) {
  std::memcpy(out, pose.position.data(), sizeof(float) * 3);
  out[3] = pose.turn_radians;
}

}  // namespace

extern "C" {

radicle_status radicle_hkx_clip_pose_at(const radicle_hkx* skeleton, const radicle_hkx* clip, float time, int32_t space,
                                        float** out_values, size_t* out_count, radicle_hkx_clip_pose_info* out_info) {
  clear_error();
  if (out_values) *out_values = nullptr;
  if (out_count) *out_count = 0;
  if (!out_values || !out_count || !out_info) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_values, out_count and out_info are required");
  }
  if (!valid_time(time)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "time must be finite and at least 0");
  if (space != 0 && space != 1) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "space must be 0 (local) or 1 (model)");
  radicle_status status = RADICLE_STATUS_OK;
  const auto* rig = need(skeleton, &radicle_hkx::skeleton, "skeleton", status);
  if (!rig) return status;
  const auto* animation = need(clip, &radicle_hkx::animation, "animation", status);
  if (!animation) return status;
  const auto* binding = need(clip, &radicle_hkx::binding, "animation binding", status);
  if (!binding) return status;
  return guard_exceptions("unknown exception while sampling an HKX pose", [&] {
    std::vector<HkxQsTransform> pose;
    auto sampled = fo4::hkx::sample_pose(*rig, *animation, *binding, time, pose);
    if (sampled != fo4::hkx::HkxStatus::Ok) return part_status(sampled, "sampled pose");
    if (space == 1) {
      std::vector<HkxQsTransform> model;
      sampled = fo4::hkx::model_space_pose(*rig, pose, model);
      if (sampled != fo4::hkx::HkxStatus::Ok) return part_status(sampled, "model-space pose");
      pose = std::move(model);
    }
    std::vector<float> values;
    values.reserve(pose.size() * 10);
    for (const auto& bone : pose) append_transform(values, bone);
    const auto copied = copy_out(values, out_values, out_count, k_values);
    if (copied != RADICLE_STATUS_OK) return copied;
    out_info->duration = animation->duration;
    out_info->frame_count = animation->frame_count;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_hkx_clip_skeleton_match(const radicle_hkx* skeleton, const radicle_hkx* clip, int32_t* out_match) {
  clear_error();
  if (!out_match) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_match is required");
  radicle_status status = RADICLE_STATUS_OK;
  const auto* rig = need(skeleton, &radicle_hkx::skeleton, "skeleton", status);
  if (!rig) return status;
  const auto* binding = need(clip, &radicle_hkx::binding, "animation binding", status);
  if (!binding) return status;
  return guard_exceptions("unknown exception while matching a clip to a skeleton", [&] {
    const auto& original = binding->original_skeleton_name;
    *out_match =
        rig->name.empty() || original.empty() ? 0 : (fo4::hkx::detail::equal_ignore_case(rig->name, original) ? 1 : 2);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_hkx_bone_motion_read(const radicle_hkx* skeleton, const radicle_hkx* clip, int32_t bone,
                                            size_t sample_limit, radicle_hkx_bone_motion_info* out_info,
                                            float** out_samples, size_t* out_sample_count) {
  clear_error();
  if (out_samples) *out_samples = nullptr;
  if (out_sample_count) *out_sample_count = 0;
  if (!out_info || !out_samples || !out_sample_count) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info, out_samples and out_sample_count are required");
  }
  radicle_status status = RADICLE_STATUS_OK;
  const auto* rig = need(skeleton, &radicle_hkx::skeleton, "skeleton", status);
  if (!rig) return status;
  const auto* animation = need(clip, &radicle_hkx::animation, "animation", status);
  if (!animation) return status;
  const auto* binding = need(clip, &radicle_hkx::binding, "animation binding", status);
  if (!binding) return status;
  if (bone < 0 || static_cast<size_t>(bone) >= rig->bone_names.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bone is out of range for this skeleton");
  }
  return guard_exceptions("unknown exception while reading HKX bone motion", [&] {
    fo4::hkx::HkxRootMotion motion;
    const auto read = fo4::hkx::read_root_motion(*animation, *binding, bone, sample_limit, motion);
    if (read == fo4::hkx::HkxStatus::MissingObject) {
      return fail(RADICLE_STATUS_NOT_FOUND, "the clip animates no translation for that bone");
    }
    if (read != fo4::hkx::HkxStatus::Ok) return part_status(read, "bone motion");
    std::vector<float> samples;
    samples.reserve(motion.samples.size() * 7);
    for (const auto& sample : motion.samples) {
      samples.push_back(sample.time);
      samples.insert(samples.end(), sample.translation.begin(), sample.translation.end());
      samples.insert(samples.end(), sample.delta.begin(), sample.delta.end());
    }
    const auto copied = copy_out(samples, out_samples, out_sample_count, k_values);
    if (copied != RADICLE_STATUS_OK) return copied;
    radicle_hkx_bone_motion_info info{};
    info.bone = motion.bone;
    info.track = motion.track;
    info.frame_count = motion.frame_count;
    info.duration = motion.duration;
    info.frame_duration = motion.frame_duration;
    std::memcpy(info.total, motion.total.data(), sizeof info.total);
    info.distance = motion.distance;
    info.yaw_degrees = motion.yaw_degrees;
    std::memcpy(info.velocity, motion.velocity.data(), sizeof info.velocity);
    info.loops = motion.loops ? 1 : 0;
    info.loop_gap = motion.loop_gap;
    *out_info = info;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_hkx_motion_query(const radicle_hkx* hkx, float time, int32_t loop,
                                        radicle_hkx_motion_query_info* out_info) {
  clear_error();
  if (!out_info) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info is required");
  if (!valid_time(time)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "time must be finite and at least 0");
  if (loop != 0 && loop != 1) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "loop must be 0 or 1");
  radicle_status status = RADICLE_STATUS_OK;
  const auto* motion = need(hkx, &radicle_hkx::motion, "extracted motion", status);
  if (!motion) return status;
  return guard_exceptions("unknown exception while querying HKX extracted motion", [&] {
    radicle_hkx_motion_query_info info{};
    info.kind = static_cast<int32_t>(motion->kind);
    info.duration = motion->duration;
    std::memcpy(info.up, motion->up.data(), sizeof info.up);
    std::memcpy(info.forward, motion->forward.data(), sizeof info.forward);
    info.sample_count = motion->samples.size();
    if (fo4::hkx::motion_previewable(*motion)) {
      info.previewable = 1;
      copy_pose(info.origin, fo4::hkx::motion_at_fraction(*motion, 0.0f));
      copy_pose(info.at, fo4::hkx::motion_at_time(*motion, time, loop == 1));
      const auto summary = fo4::hkx::summarize_motion(*motion);
      std::memcpy(info.net_translation, summary.net_translation.data(), sizeof info.net_translation);
      const auto finite_or_zero = [](float value) { return std::isfinite(value) ? value : 0.0f; };
      info.net_turn_radians = finite_or_zero(summary.net_turn_radians);
      info.mean_planar_speed = finite_or_zero(summary.mean_planar_speed);
      info.mean_turn_rate = finite_or_zero(summary.mean_turn_rate);
    }
    *out_info = info;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_hkx_motion_path_points(const radicle_hkx* hkx, size_t max_points, float** out_values,
                                              size_t* out_count) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* motion = need(hkx, &radicle_hkx::motion, "extracted motion", status);
  if (!motion) return status;
  return guard_exceptions("unknown exception while sampling an HKX motion path", [&] {
    std::vector<float> values;
    for (const auto& pose : fo4::hkx::motion_path_points(*motion, max_points)) append_pose(values, pose);
    return copy_out(values, out_values, out_count, k_values);
  });
}

radicle_status radicle_hkx_motion_second_marks(const radicle_hkx* hkx, float** out_values, size_t* out_count) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* motion = need(hkx, &radicle_hkx::motion, "extracted motion", status);
  if (!motion) return status;
  return guard_exceptions("unknown exception while sampling HKX motion marks", [&] {
    std::vector<float> values;
    for (const auto& pose : fo4::hkx::motion_second_marks(*motion)) append_pose(values, pose);
    return copy_out(values, out_values, out_count, k_values);
  });
}

}
