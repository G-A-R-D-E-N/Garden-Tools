#include "fo4/hkx/animation.hpp"

#include "fo4/hkx/character_workspace.hpp"
#include "fo4/nif/skin/skin.hpp"

#include "animation_internal.hpp"
#include "gltf_animation_math.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace fo4::hkx {
namespace {

using gltf_math::Quat;
using gltf_math::Vec3;

constexpr double kHeldPosition = 1e-3;
constexpr double kHeldRotation = 1e-3;
constexpr double kHeldScale = 1e-3;
constexpr double kMinScale = 1e-6;
constexpr double kLeanSlack = 0.0087;

constexpr HkxQsTransform kUnplaced{{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}};

Quat rotation_of(const HkxQsTransform& transform) {
  return gltf_math::normalised(
      {transform.rotation[0], transform.rotation[1], transform.rotation[2], transform.rotation[3]});
}

bool usable(const HkxQsTransform& transform) {
  for (std::size_t c = 0; c < 3; ++c) {
    if (!std::isfinite(transform.translation[c]) || !std::isfinite(transform.scale[c]))
      return false;
  }
  return gltf_math::usable_rotation(
      {transform.rotation[0], transform.rotation[1], transform.rotation[2], transform.rotation[3]});
}

Quat reflected(const Quat& q, std::size_t lane) {
  Quat out = gltf_math::conjugate(q);
  out[lane] = q[lane];
  return out;
}

bool differs(const HkxQsTransform& left, const HkxQsTransform& right) {
  for (std::size_t c = 0; c < 3; ++c) {
    if (std::abs(static_cast<double>(left.translation[c]) - right.translation[c]) > kHeldPosition)
      return true;
    if (std::abs(static_cast<double>(left.scale[c]) - right.scale[c]) > kHeldScale)
      return true;
  }
  const double cosine = std::abs(gltf_math::dot(rotation_of(left), rotation_of(right)));
  return 2.0 * std::acos(std::fmin(1.0, cosine)) > kHeldRotation;
}

bool ordered_rig(const HkxSkeleton& skeleton) {
  const std::size_t bones = skeleton.bone_names.size();
  if (bones == 0 || skeleton.parent_indices.size() != bones || skeleton.reference_pose.size() != bones)
    return false;
  for (std::size_t bone = 0; bone < bones; ++bone) {
    const std::int16_t parent = skeleton.parent_indices[bone];
    if (parent < -1 || (parent >= 0 && static_cast<std::size_t>(parent) >= bone))
      return false;
  }
  return true;
}

bool map_tracks(const HkxAnimation& animation, const HkxAnimationBinding& binding,
                std::vector<std::ptrdiff_t>& track_of) {
  if (binding.transform_track_to_bone_indices.size() != animation.tracks.size())
    return false;
  for (std::size_t track = 0; track < animation.tracks.size(); ++track) {
    const std::int16_t bone = binding.transform_track_to_bone_indices[track];
    if (bone < 0 || static_cast<std::size_t>(bone) >= track_of.size() ||
        track_of[static_cast<std::size_t>(bone)] >= 0) {
      return false;
    }
    const HkxAnimationTrack& samples = animation.tracks[track];
    if (samples.translations.size() != animation.frame_count || samples.rotations.size() != animation.frame_count ||
        samples.scales.size() != animation.frame_count) {
      return false;
    }
    track_of[static_cast<std::size_t>(bone)] = static_cast<std::ptrdiff_t>(track);
  }
  return true;
}

HkxQsTransform unit_rotated(const HkxQsTransform& transform) {
  HkxQsTransform out = transform;
  const Quat q = rotation_of(transform);
  for (std::size_t c = 0; c < 4; ++c)
    out.rotation[c] = static_cast<float>(q[c]);
  return out;
}

bool mirrors(const Quat& left, const Quat& right, std::size_t lane) {
  const Quat between = gltf_math::multiply(gltf_math::conjugate(reflected(left, lane)), right);
  return std::any_of(between.begin(), between.end(),
                     [](double part) { return std::abs(part) >= std::cos(0.5 * kLeanSlack); });
}

// Constraint: a turned pair's rotations fail to mirror as they stand and mirror once its lean toward `toward` is
// undone.
bool turn_explains(const HkxQsTransform& left, const HkxQsTransform& right, std::size_t lane, std::size_t toward,
                   double lean) {
  if (mirrors(rotation_of(left), rotation_of(right), lane))
    return false;
  Quat back{0.0, 0.0, 0.0, std::cos(0.5 * lean)};
  back[3 - lane - toward] = (toward == (lane + 1) % 3 ? -1.0 : 1.0) * std::sin(0.5 * lean);
  return mirrors(gltf_math::multiply(back, rotation_of(left)), gltf_math::multiply(back, rotation_of(right)), lane);
}

// Constraint: the reflection runs along a model axis, so a rig was turned if its pairs share one lean off it, or if
// undoing one pair's lean is what makes that pair's rest rotations mirror.
bool leans_off_axis(const std::vector<HkxQsTransform>& rest, const std::vector<std::int32_t>& partner,
                    std::size_t lane) {
  std::array<std::vector<double>, 3> leans;
  for (std::size_t bone = 0; bone < rest.size(); ++bone) {
    if (partner[bone] <= static_cast<std::int32_t>(bone))
      continue;
    const HkxQsTransform& other = rest[static_cast<std::size_t>(partner[bone])];
    const double along = static_cast<double>(other.translation[lane]) - rest[bone].translation[lane];
    for (std::size_t c = 0; c < 3; ++c) {
      const double off = static_cast<double>(other.translation[c]) - rest[bone].translation[c];
      const double signed_off = along < 0.0 ? -off : off;
      const double lean = std::abs(off) <= kHeldPosition ? 0.0 : std::atan2(signed_off, std::abs(along));
      if (c != lane && std::abs(lean) > kLeanSlack && turn_explains(rest[bone], other, lane, c, lean))
        return true;
      leans[c].push_back(lean);
    }
  }
  for (std::size_t c = 0; c < 3; ++c) {
    std::vector<double>& angles = leans[c];
    if (c == lane || angles.empty())
      continue;
    std::sort(angles.begin(), angles.end());
    const double middle = angles[angles.size() / 2];
    const auto agreeing = static_cast<std::size_t>(std::count_if(
        angles.begin(), angles.end(), [middle](double angle) { return std::abs(angle - middle) <= kLeanSlack; }));
    if (std::abs(middle) > kLeanSlack && agreeing >= 2 && agreeing * 2 > angles.size())
      return true;
  }
  return false;
}

Vec3 mirrored_position(const HkxQsTransform& posed, const HkxQsTransform& posed_rest, const HkxQsTransform& own_rest,
                       std::size_t lane) {
  Vec3 out{};
  for (std::size_t c = 0; c < 3; ++c) {
    const double moved = static_cast<double>(posed.translation[c]) - posed_rest.translation[c];
    out[c] = own_rest.translation[c] + (c == lane ? -moved : moved);
  }
  return out;
}

bool misses(const HkxQsTransform& placed, const Vec3& position) {
  for (std::size_t c = 0; c < 3; ++c) {
    if (std::abs(placed.translation[c] - position[c]) > kHeldPosition)
      return true;
  }
  return false;
}

bool flattened(const HkxQsTransform& parent) {
  for (const float scale : parent.scale) {
    if (std::abs(scale) <= kMinScale)
      return true;
  }
  return false;
}

HkxQsTransform mirrored_local(const HkxQsTransform& posed, const HkxQsTransform& posed_rest,
                              const HkxQsTransform& own_rest, const HkxQsTransform& parent,
                              const HkxQsTransform& source_local, std::size_t lane) {
  const Quat turn = gltf_math::multiply(rotation_of(posed), gltf_math::conjugate(rotation_of(posed_rest)));
  const Quat rotation = gltf_math::multiply(reflected(turn, lane), rotation_of(own_rest));
  const Vec3 target = mirrored_position(posed, posed_rest, own_rest, lane);
  std::array<float, 3> offset{};
  for (std::size_t c = 0; c < 3; ++c)
    offset[c] = static_cast<float>(target[c] - parent.translation[c]);
  const std::array<float, 4>& turned = parent.rotation;
  const std::array<float, 3> unturned = detail::rotate_vector({-turned[0], -turned[1], -turned[2], turned[3]}, offset);
  const Quat inverse = gltf_math::conjugate(rotation_of(parent));
  const Quat local = gltf_math::normalised(gltf_math::multiply(inverse, rotation));
  HkxQsTransform out = source_local;
  for (std::size_t c = 0; c < 3; ++c) {
    if (std::abs(parent.scale[c]) <= kMinScale)
      continue;
    out.translation[c] = static_cast<float>(unturned[c] / parent.scale[c]);
    if (std::abs(posed_rest.scale[c]) > kMinScale) {
      const double grown = static_cast<double>(posed.scale[c]) / posed_rest.scale[c];
      out.scale[c] = static_cast<float>(own_rest.scale[c] * grown / parent.scale[c]);
    }
  }
  for (std::size_t c = 0; c < 4; ++c)
    out.rotation[c] = static_cast<float>(local[c]);
  return out;
}

}  // namespace

HkxEditStatus mirror_pose(HkxClipEdit& clip, const HkxSkeleton& skeleton, const HkxAnimationBinding& binding,
                          std::size_t from_frame, std::size_t to_frame, HkxEditReport* report) {
  const HkxAnimation& animation = clip.animation;
  if (animation.kind == HkxAnimationKind::View || binding.blend_hint != 0)
    return HkxEditStatus::UnsupportedClip;
  if (from_frame >= animation.frame_count || to_frame >= animation.frame_count)
    return HkxEditStatus::BadRange;
  if (!ordered_rig(skeleton))
    return HkxEditStatus::BindingMismatch;
  if (detail::binding_names_other_skeleton(skeleton.name, binding.original_skeleton_name)) {
    return HkxEditStatus::BindingMismatch;
  }
  const std::size_t bones = skeleton.bone_names.size();
  std::vector<std::ptrdiff_t> track_of(bones, -1);
  if (!map_tracks(animation, binding, track_of))
    return HkxEditStatus::BindingMismatch;

  std::vector<HkxQsTransform> local = skeleton.reference_pose;
  for (std::size_t bone = 0; bone < bones; ++bone) {
    if (track_of[bone] < 0)
      continue;
    const HkxAnimationTrack& samples = animation.tracks[static_cast<std::size_t>(track_of[bone])];
    local[bone] = {samples.translations[from_frame], samples.rotations[from_frame], samples.scales[from_frame]};
  }
  std::vector<HkxQsTransform> reference = skeleton.reference_pose;
  for (std::size_t bone = 0; bone < bones; ++bone) {
    if (!usable(local[bone]) || !usable(reference[bone]))
      return HkxEditStatus::BadValue;
    local[bone] = unit_rotated(local[bone]);
    reference[bone] = unit_rotated(reference[bone]);
  }
  const SkeletonMirrorReport mirror = inspect_mirror_pairs(skeleton);
  if (mirror.pairs == 0 || mirror.lane < 0)
    return HkxEditStatus::NoMirrorPairs;
  const auto lane = static_cast<std::size_t>(mirror.lane);
  const nif::SkeletonPairs pairing = nif::skeleton_pairs(skeleton.bone_names);
  std::vector<HkxQsTransform> posed;
  std::vector<HkxQsTransform> rest;
  if (model_space_pose(skeleton, local, posed) != HkxStatus::Ok ||
      model_space_pose(skeleton, reference, rest) != HkxStatus::Ok) {
    return HkxEditStatus::BindingMismatch;
  }
  if (leans_off_axis(rest, pairing.partner, lane))
    return HkxEditStatus::UnalignedRig;

  std::vector<HkxQsTransform> placed(bones);
  std::vector<HkxQsTransform> written(bones);
  std::vector<std::string> unwritten;
  for (std::size_t bone = 0; bone < bones; ++bone) {
    const std::int16_t parent = skeleton.parent_indices[bone];
    const HkxQsTransform above = parent < 0 ? kUnplaced : placed[static_cast<std::size_t>(parent)];
    const std::int32_t partner = pairing.partner[bone];
    HkxQsTransform wanted = local[bone];
    if (partner >= 0) {
      const auto source = static_cast<std::size_t>(partner);
      wanted = mirrored_local(posed[source], rest[source], rest[bone], above, local[source], lane);
      if (!usable(wanted))
        return HkxEditStatus::BadValue;
    }
    bool lost = false;
    if (track_of[bone] < 0) {
      lost = differs(wanted, skeleton.reference_pose[bone]);
      wanted = skeleton.reference_pose[bone];
    }
    written[bone] = wanted;
    placed[bone] = detail::compose(above, wanted);
    if (partner >= 0 && flattened(above)) {
      const auto source = static_cast<std::size_t>(partner);
      lost = lost || misses(placed[bone], mirrored_position(posed[source], rest[source], rest[bone], lane));
    }
    if (lost)
      unwritten.push_back(skeleton.bone_names[bone]);
  }

  for (std::size_t bone = 0; bone < bones; ++bone) {
    if (track_of[bone] < 0)
      continue;
    HkxAnimationTrack& samples = clip.animation.tracks[static_cast<std::size_t>(track_of[bone])];
    std::array<float, 4> rotation = written[bone].rotation;
    float agreement = 0.0f;
    for (std::size_t c = 0; c < 4; ++c)
      agreement += rotation[c] * samples.rotations[to_frame][c];
    if (agreement < 0.0f) {
      for (float& value : rotation)
        value = -value;
    }
    samples.translations[to_frame] = written[bone].translation;
    samples.rotations[to_frame] = rotation;
    samples.scales[to_frame] = written[bone].scale;
  }
  if (report != nullptr) {
    report->mirrored_pairs = mirror.pairs;
    report->mirror_ambiguous = pairing.ambiguous;
    report->mirror_unwritten = std::move(unwritten);
  }
  return HkxEditStatus::Ok;
}

}  // namespace fo4::hkx
