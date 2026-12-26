#include "retarget_limbs.hpp"

#include <unordered_map>

namespace fo4::hkx {
namespace {

using namespace retargeting;

constexpr float kShortBoneShare = 0.01f;
constexpr std::int8_t kNormalBlend = 0;
constexpr std::int8_t kDeltaBeforeBase = 1;

using Pose = std::vector<HkxQsTransform>;

std::vector<Quat> model_turns(const HkxSkeleton& skeleton, std::span<const HkxQsTransform> local) {
  std::vector<Quat> out(skeleton.bone_names.size());
  for (std::size_t i = 0; i < out.size(); ++i) {
    const std::int16_t parent = skeleton.parent_indices[i];
    const Quat turn = normalised(local[i].rotation);
    out[i] = parent < 0 ? turn : product(out[static_cast<std::size_t>(parent)], turn);
  }
  return out;
}

float divided(float value, float by, float otherwise) { return std::fabs(by) > kTinyLength ? value / by : otherwise; }

// Invariant: hint 2 applies the delta after the base (base * delta); hint 1 is Havok's deprecated order (delta * base).
HkxQsTransform layered(const HkxQsTransform& base, const HkxQsTransform& delta, std::int8_t hint) {
  const bool before = hint == kDeltaBeforeBase;
  const HkxQsTransform& outer = before ? delta : base;
  const HkxQsTransform& inner = before ? base : delta;
  HkxQsTransform out{};
  out.rotation = product(normalised(outer.rotation), normalised(inner.rotation));
  out.translation = add(outer.translation, rotate(normalised(outer.rotation), inner.translation));
  for (std::size_t axis = 0; axis < 3; ++axis) out.scale[axis] = outer.scale[axis] * inner.scale[axis];
  return out;
}

HkxQsTransform delta_between(const HkxQsTransform& base, const HkxQsTransform& full, std::int8_t hint) {
  const Quat base_turn = normalised(base.rotation);
  const Quat full_turn = normalised(full.rotation);
  HkxQsTransform out{};
  if (hint == kDeltaBeforeBase) {
    out.rotation = product(full_turn, conjugate(base_turn));
    out.translation = subtract(full.translation, rotate(out.rotation, base.translation));
  } else {
    out.rotation = product(conjugate(base_turn), full_turn);
    out.translation = rotate(conjugate(base_turn), subtract(full.translation, base.translation));
  }
  for (std::size_t axis = 0; axis < 3; ++axis) out.scale[axis] = divided(full.scale[axis], base.scale[axis], 1.0f);
  return out;
}

struct Transfer {
  const HkxSkeleton& source;
  const HkxSkeleton& target;
  const HkxRetargetMap& map;
  std::span<const HkxQsTransform> source_base;
  std::span<const HkxQsTransform> target_base;
  std::span<const char> above_legs;
  float length_scale{1.0f};
  float leg_scale{1.0f};
  float short_bone{0.0f};
  std::vector<Quat> source_rest;
  std::vector<Quat> target_rest;

  void operator()(std::span<const HkxQsTransform> pose, Pose& out) const {
    const auto source_now = model_turns(source, pose);
    std::vector<Quat> target_now(target.bone_names.size());
    out.assign(target.reference_pose.begin(), target.reference_pose.end());
    for (std::size_t bone = 0; bone < target.bone_names.size(); ++bone) {
      const std::int16_t parent = target.parent_indices[bone];
      const Quat above = parent < 0 ? kIdentity : target_now[static_cast<std::size_t>(parent)];
      if (map.source_of[bone] < 0) {
        target_now[bone] = product(above, normalised(target.reference_pose[bone].rotation));
        continue;
      }
      const auto from = static_cast<std::size_t>(map.source_of[bone]);
      const HkxQsTransform& was = source_base[from];
      const HkxQsTransform& is = pose[from];
      const HkxQsTransform& rest = target_base[bone];
      target_now[bone] = product(product(source_now[from], conjugate(source_rest[from])), target_rest[bone]);

      const std::int16_t from_parent = source.parent_indices[from];
      const Quat source_frame = from_parent < 0 ? kIdentity : source_rest[static_cast<std::size_t>(from_parent)];
      const Quat target_frame = parent < 0 ? kIdentity : target_rest[static_cast<std::size_t>(parent)];
      const Vec moved =
          rotate(conjugate(target_frame), rotate(source_frame, subtract(is.translation, was.translation)));
      const float source_bone = length_of(source.reference_pose[from].translation);
      const float target_bone = length_of(target.reference_pose[bone].translation);
      float ratio = source_bone > short_bone && target_bone > short_bone * length_scale ? target_bone / source_bone
                                                                                       : length_scale;
      if (!above_legs.empty() && above_legs[bone] != 0) ratio = leg_scale;

      HkxQsTransform& into = out[bone];
      into.rotation = product(conjugate(above), target_now[bone]);
      into.translation = add(rest.translation, scaled(moved, ratio));
      for (std::size_t axis = 0; axis < 3; ++axis) {
        into.scale[axis] = divided(rest.scale[axis] * is.scale[axis], was.scale[axis], rest.scale[axis]);
      }
    }
  }
};

}  // namespace

HkxRetargetStatus map_retarget_bones(const HkxSkeleton& source, const HkxSkeleton& target, const HkxRetargetOptions& options,
                                     HkxRetargetMap& out, std::string& message) {
  out = HkxRetargetMap{};
  if (!ordered(source) || !ordered(target)) {
    message = "a skeleton is empty or lists a bone before its parent";
    return HkxRetargetStatus::BadSkeleton;
  }
  out.source_of.assign(target.bone_names.size(), -1);
  if (options.match_names) {
    std::unordered_map<std::string, std::size_t> by_name;
    for (std::size_t i = 0; i < source.bone_names.size(); ++i) by_name.emplace(lower(source.bone_names[i]), i);
    for (std::size_t i = 0; i < target.bone_names.size(); ++i) {
      const auto found = by_name.find(lower(target.bone_names[i]));
      if (found != by_name.end()) out.source_of[i] = static_cast<std::int32_t>(found->second);
    }
  }
  std::vector<char> chosen(target.bone_names.size(), 0);
  for (const HkxBonePair& pair : options.bone_map) {
    const auto to = bone_named(target, pair.target);
    if (!to) {
      message = "the target skeleton has no bone '" + pair.target + "'";
      return HkxRetargetStatus::BadBoneMap;
    }
    if (chosen[*to] != 0) {
      message = "the bone map names target bone '" + pair.target + "' twice";
      return HkxRetargetStatus::BadBoneMap;
    }
    chosen[*to] = 1;
    if (pair.source.empty()) {
      out.source_of[*to] = -1;
      continue;
    }
    const auto from = bone_named(source, pair.source);
    if (!from) {
      message = "the source skeleton has no bone '" + pair.source + "'";
      return HkxRetargetStatus::BadBoneMap;
    }
    out.source_of[*to] = static_cast<std::int32_t>(*from);
  }
  std::vector<char> used(source.bone_names.size(), 0);
  for (std::size_t i = 0; i < out.source_of.size(); ++i) {
    if (out.source_of[i] < 0) {
      out.unmatched_target.push_back(target.bone_names[i]);
      continue;
    }
    const auto from = static_cast<std::size_t>(out.source_of[i]);
    used[from] = 1;
    out.mapped.push_back({source.bone_names[from], target.bone_names[i]});
  }
  for (std::size_t i = 0; i < used.size(); ++i) {
    if (used[i] == 0) out.unmatched_source.push_back(source.bone_names[i]);
  }
  if (out.mapped.empty()) {
    message = "no bone of the target skeleton is mapped";
    return HkxRetargetStatus::BadBoneMap;
  }
  return HkxRetargetStatus::Ok;
}

HkxRetargetStatus retarget_samples(const HkxSkeleton& source, const HkxSkeleton& target, const HkxRetargetOptions& options,
                                   const HkxRetargetMap& map, std::span<const HkxQsTransform> source_local, std::size_t frames,
                                   std::int8_t blend_hint, HkxInterleavedAnimation& out, HkxRetargetReport& report) {
  out = HkxInterleavedAnimation{};
  if (!ordered(source) || !ordered(target) || map.source_of.size() != target.bone_names.size()) {
    report.message = "a skeleton is empty or lists a bone before its parent";
    return HkxRetargetStatus::BadSkeleton;
  }
  const std::size_t source_bones = source.bone_names.size();
  const std::size_t target_bones = target.bone_names.size();
  if (frames == 0 || frames > kMaxSamples / std::max(source_bones, target_bones) ||
      source_local.size() != frames * source_bones) {
    report.message = "the samples do not fit the source skeleton";
    return HkxRetargetStatus::BadClip;
  }
  const bool calibrated = !options.source_pose.empty() || !options.target_pose.empty();
  if (calibrated && (options.source_pose.size() != source_bones || options.target_pose.size() != target_bones)) {
    report.message = "calibration needs a pose for both skeletons, one transform per bone";
    return HkxRetargetStatus::BadPose;
  }

  float source_length = 0.0f;
  float target_length = 0.0f;
  std::size_t measured = 0;
  std::size_t tracks = 0;
  for (std::size_t bone = 0; bone < target_bones; ++bone) {
    const std::int32_t from = map.source_of[bone];
    if (from < 0) continue;
    if (static_cast<std::size_t>(from) >= source_bones) return HkxRetargetStatus::BadBoneMap;
    ++tracks;
    if (target.parent_indices[bone] < 0 || source.parent_indices[static_cast<std::size_t>(from)] < 0) continue;
    source_length += length_of(source.reference_pose[static_cast<std::size_t>(from)].translation);
    target_length += length_of(target.reference_pose[bone].translation);
    ++measured;
  }
  if (tracks == 0) {
    report.message = "no bone of the target skeleton is mapped";
    return HkxRetargetStatus::BadBoneMap;
  }

  const std::span<const HkxQsTransform> source_base = calibrated ? options.source_pose : source.reference_pose;
  const std::span<const HkxQsTransform> target_base = calibrated ? options.target_pose : target.reference_pose;
  LimbPlan plan;
  if (const auto status = plan_limbs(source, target, options, map, source_base, target_base, plan, report.message);
      status != HkxRetargetStatus::Ok) {
    return status;
  }
  const bool additive = blend_hint != kNormalBlend;
  report.additive = report.additive || additive;
  report.limbs_skipped = report.limbs_skipped || (additive && !plan.empty());

  const float length_scale =
      source_length > kTinyLength && target_length > kTinyLength ? target_length / source_length : 1.0f;
  const bool pinned = !additive && !plan.feet.empty();
  report.scale = pinned ? plan.leg_scale : length_scale;
  const Transfer transfer{
      source,
      target,
      map,
      source_base,
      target_base,
      pinned ? std::span<const char>(plan.above_legs) : std::span<const char>(),
      length_scale,
      plan.leg_scale,
      measured == 0 ? kTinyLength : kShortBoneShare * source_length / static_cast<float>(measured),
      model_turns(source, source_base),
      model_turns(target, target_base),
  };

  Pose resting;
  if (additive) transfer(source_base, resting);
  Pose full(source_bones);
  Pose moved;
  std::vector<Quat> previous(target_bones, kIdentity);
  out.frame_count = frames;
  out.track_count = tracks;
  for (std::size_t frame = 0; frame < frames; ++frame) {
    const auto given = source_local.subspan(frame * source_bones, source_bones);
    for (std::size_t bone = 0; bone < source_bones; ++bone) {
      full[bone] = additive ? layered(source_base[bone], given[bone], blend_hint) : given[bone];
    }
    transfer(full, moved);
    if (!additive && !plan.empty()) {
      report.unreached += apply_limbs(plan, source, target, map, {full, source_base, target_base}, moved);
    }
    for (std::size_t bone = 0; bone < target_bones; ++bone) {
      if (map.source_of[bone] < 0) continue;
      HkxQsTransform sample = additive ? delta_between(resting[bone], moved[bone], blend_hint) : moved[bone];
      Quat& last = previous[bone];
      Quat turn = sample.rotation;
      if (frame != 0 && last[0] * turn[0] + last[1] * turn[1] + last[2] * turn[2] + last[3] * turn[3] < 0.0f) {
        turn = {-turn[0], -turn[1], -turn[2], -turn[3]};
      }
      last = turn;
      out.translations.push_back(sample.translation);
      out.rotations.push_back(turn);
      out.scales.push_back(sample.scale);
    }
  }
  return HkxRetargetStatus::Ok;
}

}  // namespace fo4::hkx
