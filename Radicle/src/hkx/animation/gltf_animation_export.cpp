#include "fo4/hkx/animation_index.hpp"

#include "../../nif/gltf/gltf_internal.hpp"
#include "fo4/hkx/animation.hpp"
#include "animation_internal.hpp"
#include "gltf_animation_math.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fo4::hkx {
namespace {

using gltf_math::dot;
using gltf_math::negate;
using gltf_math::normalised;
using gltf_math::Quat;
using gltf_math::usable_rotation;
using nif::gltf::BinaryChunk;
using nif::gltf::k_float_component;
using nlohmann::json;

constexpr float k_closest_key = 1.0f / k_plain_max_rate;
constexpr float k_motion_position_slack = 0.01f;
constexpr float k_motion_turn_slack = 0.001f;
constexpr double k_rotation_slack = 0.0175;
constexpr double k_turn_step = 1.6;
constexpr double k_turn_limit = 2.8;

struct Refusal {
  HkxGltfExportStatus status;
  std::string message;
};

[[noreturn]] void refuse(HkxGltfExportStatus status, std::string message) {
  throw Refusal{status, std::move(message)};
}

std::size_t single_root(const HkxSkeleton& skeleton) {
  const std::size_t bones = skeleton.bone_names.size();
  if (bones == 0 || skeleton.parent_indices.size() != bones || skeleton.reference_pose.size() != bones) {
    refuse(HkxGltfExportStatus::InvalidSkeleton,
           "the skeleton needs bones, each with a parent index and a reference pose.");
  }
  std::unordered_set<std::string_view> names;
  for (std::size_t bone = 0; bone < bones; ++bone) {
    const std::string& name = skeleton.bone_names[bone];
    if (name.empty() || !names.insert(name).second) {
      refuse(HkxGltfExportStatus::InvalidSkeleton,
             "bone " + std::to_string(bone) + " has no name or shares one, so it could not be matched on import.");
    }
    const int parent = skeleton.parent_indices[bone];
    if (parent >= 0 && static_cast<std::size_t>(parent) >= bones) {
      refuse(HkxGltfExportStatus::InvalidSkeleton, "bone '" + name + "' names a parent the skeleton does not have.");
    }
  }
  const std::vector<std::size_t> roots = detail::root_bones(skeleton);
  if (roots.size() != 1) {
    refuse(HkxGltfExportStatus::UnsupportedRoot, "the skeleton has " + std::to_string(roots.size()) +
                                                     " root bone(s); exactly one is needed to carry root motion.");
  }
  for (std::size_t bone = 0; bone < bones; ++bone) {
    std::size_t steps = 0;
    for (int p = skeleton.parent_indices[bone]; p >= 0; p = skeleton.parent_indices[static_cast<std::size_t>(p)]) {
      if (++steps > bones)
        refuse(HkxGltfExportStatus::InvalidSkeleton, "the skeleton's bone hierarchy has a cycle.");
    }
  }
  return roots[0];
}

bool carries_motion(const HkxExtractedMotion& motion) {
  if (motion.kind == HkxMotionKind::None)
    return false;
  if (motion.kind != HkxMotionKind::Default) {
    refuse(HkxGltfExportStatus::UnsupportedMotion,
           "the clip's root motion is a " + motion.class_name + ", which is not read, so it would be lost.");
  }
  if (motion.samples.empty())
    return false;
  if (!motion_previewable(motion)) {
    refuse(HkxGltfExportStatus::UnsupportedMotion, "the clip's root motion is not finite or is out of range.");
  }
  return std::any_of(motion.samples.begin(), motion.samples.end(), [](const std::array<float, 4>& sample) {
    return sample != std::array<float, 4>{0.0f, 0.0f, 0.0f, 0.0f};
  });
}

bool strays_from_chord(const HkxExtractedMotion& motion, float from, float to, float at) {
  const HkxMotionPose a = detail::motion_at_time_unchecked(motion, from);
  const HkxMotionPose b = detail::motion_at_time_unchecked(motion, to);
  const HkxMotionPose want = detail::motion_at_time_unchecked(motion, at);
  const float along = (at - from) / (to - from);
  for (std::size_t c = 0; c < 3; ++c) {
    if (std::abs(want.position[c] - std::lerp(a.position[c], b.position[c], along)) > k_motion_position_slack)
      return true;
  }
  return std::abs(want.turn_radians - std::lerp(a.turn_radians, b.turn_radians, along)) > k_motion_turn_slack;
}

// Constraint: keys stop at the clip's end, so root motion that changes after it cannot be written.
void require_motion_inside(const HkxExtractedMotion& motion, float end) {
  const std::size_t samples = motion.samples.size();
  if (samples < 2 || !(motion.duration > end))
    return;
  const HkxMotionPose held = detail::motion_at_time_unchecked(motion, end);
  for (std::size_t i = 1; i < samples; ++i) {
    const float at = motion.duration * static_cast<float>(i) / static_cast<float>(samples - 1);
    if (at <= end)
      continue;
    const HkxMotionPose later = detail::motion_at_time_unchecked(motion, at);
    bool moved = std::abs(later.turn_radians - held.turn_radians) > k_motion_turn_slack;
    for (std::size_t c = 0; c < 3; ++c)
      moved = moved || std::abs(later.position[c] - held.position[c]) > k_motion_position_slack;
    if (moved) {
      refuse(HkxGltfExportStatus::UnsupportedMotion,
             "the clip's root motion runs past the end of the animation, so it would be lost.");
    }
  }
}

// Constraint: added keys stay this far apart, which keeps the importer's frame rate inside its frame budget.
float closest_spacing(float duration, std::size_t bones) {
  const std::size_t room = std::min(k_gltf_max_frames, k_gltf_max_frame_tracks / bones) - 1;
  return std::max(k_closest_key, duration / (0.95f * static_cast<float>(room)));
}

// Constraint: every frame time is kept; motion samples are added only between frames whose straight line loses one.
std::vector<float> key_times(const HkxAnimation& animation, const HkxExtractedMotion* motion, float closest) {
  const std::size_t frames = animation.frame_count;
  const std::size_t samples = motion != nullptr ? motion->samples.size() : 0;
  std::vector<float> times{0.0f};
  std::vector<float> between;
  std::size_t next = 1;
  for (std::size_t f = 1; f < frames; ++f) {
    const float from = times.back();
    const float to = animation.duration * static_cast<float>(f) / static_cast<float>(frames - 1);
    bool lost = false;
    between.clear();
    for (; next < samples; ++next) {
      const float at = motion->duration * static_cast<float>(next) / static_cast<float>(samples - 1);
      if (at >= to)
        break;
      if (at <= from)
        continue;
      lost = lost || strays_from_chord(*motion, from, to, at);
      if (at - (between.empty() ? from : between.back()) >= closest && to - at >= closest)
        between.push_back(at);
    }
    if (lost)
      times.insert(times.end(), between.begin(), between.end());
    times.push_back(to);
  }
  return times;
}

void require_readback(const HkxSkeleton& skeleton, std::span<const std::byte> bytes) {
  HkxGltfImport imported;
  const HkxGltfStatus status = import_gltf_animation(bytes, skeleton, {}, imported);
  if (status == HkxGltfStatus::Ok)
    return;
  HkxGltfExportStatus reason = HkxGltfExportStatus::BadValue;
  if (status == HkxGltfStatus::ClipTooLarge)
    reason = HkxGltfExportStatus::ClipTooLarge;
  if (status == HkxGltfStatus::UnsupportedRoot)
    reason = HkxGltfExportStatus::UnsupportedRoot;
  refuse(reason, "the export would not read back: " + imported.message);
}

Quat unit_rotation(const std::array<float, 4>& rotation, const std::string& bone) {
  const Quat q{rotation[0], rotation[1], rotation[2], rotation[3]};
  if (!usable_rotation(q))
    refuse(HkxGltfExportStatus::BadValue, "bone '" + bone + "' has a zero or non-finite rotation.");
  return normalised(q);
}

using Pose = std::vector<HkxQsTransform>;

struct Source {
  const HkxSkeleton& skeleton;
  const HkxAnimation& animation;
  const HkxAnimationBinding& binding;
  const HkxExtractedMotion* motion;
  std::size_t root;
  const std::vector<char>& driven;
};

Pose pose_at(const Source& source, float time) {
  Pose pose;
  if (sample_pose(source.skeleton, source.animation, source.binding, time, pose) != HkxStatus::Ok) {
    refuse(HkxGltfExportStatus::BadClip,
           "the clip does not sample onto this skeleton: each track needs its own bone and finite keys.");
  }
  if (source.motion != nullptr)
    pose[source.root] = detail::place_bone_unchecked(pose[source.root], *source.motion, time);
  return pose;
}

struct MotionSample {
  float time;
  float turn;
};

std::vector<MotionSample> samples_between(const HkxExtractedMotion* motion, float from, float to) {
  std::vector<MotionSample> between;
  if (motion == nullptr || motion->samples.size() < 2 || !(motion->duration > 0.0f))
    return between;
  const std::size_t samples = motion->samples.size();
  const float passed = std::clamp(from / motion->duration, 0.0f, 1.0f);
  for (auto i = static_cast<std::size_t>(passed * static_cast<float>(samples - 1)); i < samples; ++i) {
    const float at = motion->duration * static_cast<float>(i) / static_cast<float>(samples - 1);
    if (at >= to)
      break;
    if (at > from)
      between.push_back({at, motion->samples[i][3]});
  }
  return between;
}

double turn_travel(const HkxExtractedMotion* motion, float from, float to) {
  if (motion == nullptr)
    return 0.0;
  float previous = detail::motion_at_time_unchecked(*motion, from).turn_radians;
  double travel = 0.0;
  for (const MotionSample& sample : samples_between(motion, from, to)) {
    travel += std::abs(sample.turn - previous);
    previous = sample.turn;
  }
  return travel + std::abs(detail::motion_at_time_unchecked(*motion, to).turn_radians - previous);
}

bool matches(const HkxQsTransform& first, const HkxQsTransform& last, float along, const HkxQsTransform& want,
             const std::string& bone) {
  for (std::size_t c = 0; c < 3; ++c) {
    if (std::abs(std::lerp(first.translation[c], last.translation[c], along) - want.translation[c]) >
        k_motion_position_slack) {
      return false;
    }
  }
  const Quat got =
      normalised(gltf_math::slerp(unit_rotation(first.rotation, bone), unit_rotation(last.rotation, bone), along));
  const double cosine = std::abs(dot(got, unit_rotation(want.rotation, bone)));
  return 2.0 * std::acos(std::min(1.0, cosine)) <= k_rotation_slack;
}

// Invariant: probes the quarters, where the clip's nlerp and glTF's slerp differ, and every motion sample.
std::optional<std::size_t> strayed_bone(const Source& source, float from, const Pose& first, float to,
                                        const Pose& last) {
  std::vector<float> probes;
  for (const float along : {0.25f, 0.5f, 0.75f})
    probes.push_back(std::lerp(from, to, along));
  for (const MotionSample& sample : samples_between(source.motion, from, to))
    probes.push_back(sample.time);
  for (const float time : probes) {
    const Pose want = pose_at(source, time);
    const float along = (time - from) / (to - from);
    for (std::size_t bone = 0; bone < want.size(); ++bone) {
      if (source.driven[bone] != 0 &&
          !matches(first[bone], last[bone], along, want[bone], source.skeleton.bone_names[bone])) {
        return bone;
      }
    }
  }
  return std::nullopt;
}

void append_times(const Source& source, float closest, float from, const Pose& first, float to, const Pose& last,
                  std::vector<float>& times) {
  const float middle = std::lerp(from, to, 0.5f);
  const double travel = turn_travel(source.motion, from, to);
  const bool room = std::min(middle - from, to - middle) >= closest * 0.99f;
  std::optional<std::size_t> stray;
  if (!room || travel <= k_turn_step)
    stray = strayed_bone(source, from, first, to, last);
  if (room && (travel > k_turn_step || stray)) {
    const Pose half = pose_at(source, middle);
    append_times(source, closest, from, first, middle, half, times);
    append_times(source, closest, middle, half, to, last, times);
    return;
  }
  if (travel >= k_turn_limit) {
    refuse(HkxGltfExportStatus::UnsupportedMotion,
           "the clip's root motion turns too far between the closest keys that can be read back, so it would be lost.");
  }
  if (stray) {
    const bool carried = source.motion != nullptr && *stray == source.root;
    refuse(
        carried ? HkxGltfExportStatus::UnsupportedMotion : HkxGltfExportStatus::BadClip,
        "bone '" + source.skeleton.bone_names[*stray] +
            "' moves too sharply for the closest keys that can be read back, so the export would not match the clip.");
  }
  times.push_back(to);
}

std::vector<float> curve_times(const Source& source, float closest) {
  const std::vector<float> base = key_times(source.animation, source.motion, closest);
  std::vector<float> times{base.front()};
  Pose first = pose_at(source, base.front());
  for (std::size_t i = 1; i < base.size(); ++i) {
    Pose last = pose_at(source, base[i]);
    append_times(source, closest, base[i - 1], first, base[i], last, times);
    first = std::move(last);
  }
  return times;
}

std::array<float, 3> metres(const std::array<float, 3>& units, const std::string& bone) {
  std::array<float, 3> out{};
  for (std::size_t c = 0; c < 3; ++c) {
    if (!std::isfinite(units[c]))
      refuse(HkxGltfExportStatus::BadValue, "bone '" + bone + "' has a non-finite position.");
    out[c] = units[c] / k_plain_units_per_metre;
  }
  return out;
}

std::size_t float_accessor(BinaryChunk& bin, const std::vector<float>& values, std::size_t width, std::string_view type,
                           const json& bounds = json::object()) {
  const auto view = std::as_bytes(std::span<const float>(values));
  return bin.add_accessor({view.begin(), view.end()}, k_float_component, values.size() / width, type, bounds);
}

json annotation_list(const HkxAnimation& animation, HkxGltfExport& out) {
  std::vector<HkxAnimationAnnotation> notes;
  for (const HkxAnnotationTrack& track : animation.annotation_tracks) {
    for (const HkxAnimationAnnotation& note : track.annotations) {
      if (note.text.empty() || !std::isfinite(note.time)) {
        ++out.annotations_skipped;
        continue;
      }
      if (!detail::annotation_text_saves(note.text)) {
        refuse(HkxGltfExportStatus::BadValue,
               "an annotation is over 255 bytes or holds a NUL, so the re-imported clip could not be saved to HKX.");
      }
      notes.push_back({std::clamp(note.time, 0.0f, animation.duration), note.text});
    }
  }
  std::stable_sort(notes.begin(), notes.end(),
                   [](const HkxAnimationAnnotation& a, const HkxAnimationAnnotation& b) { return a.time < b.time; });
  out.annotations_written = notes.size();
  json list = json::array();
  for (const HkxAnimationAnnotation& note : notes)
    list.push_back({{"time", note.time}, {"text", note.text}});
  return list;
}

struct Curves {
  std::vector<float> translations;
  std::vector<float> rotations;
  std::vector<float> scales;
  std::optional<Quat> previous;
};

void append_key(Curves& curves, const HkxQsTransform& transform, const std::string& bone) {
  const auto position = metres(transform.translation, bone);
  Quat rotation = unit_rotation(transform.rotation, bone);
  if (curves.previous && dot(*curves.previous, rotation) < 0.0)
    rotation = negate(rotation);
  curves.previous = rotation;
  curves.translations.insert(curves.translations.end(), position.begin(), position.end());
  for (const double value : rotation)
    curves.rotations.push_back(static_cast<float>(value));
  for (const float value : transform.scale) {
    if (!std::isfinite(value))
      refuse(HkxGltfExportStatus::BadValue, "bone '" + bone + "' has a non-finite scale.");
    curves.scales.push_back(value);
  }
}

json skeleton_nodes(const HkxSkeleton& skeleton, std::size_t root) {
  const std::size_t bones = skeleton.bone_names.size();
  std::vector<std::vector<std::size_t>> children(bones);
  for (std::size_t bone = 0; bone < bones; ++bone) {
    const int parent = skeleton.parent_indices[bone];
    if (parent >= 0)
      children[static_cast<std::size_t>(parent)].push_back(bone);
  }
  json nodes = json::array();
  for (std::size_t bone = 0; bone < bones; ++bone) {
    const std::string& name = skeleton.bone_names[bone];
    const HkxQsTransform& rest = skeleton.reference_pose[bone];
    json node = {{"name", name},
                 {"translation", metres(rest.translation, name)},
                 {"rotation", unit_rotation(rest.rotation, name)},
                 {"scale", rest.scale}};
    if (!children[bone].empty())
      node["children"] = children[bone];
    nodes.push_back(std::move(node));
  }
  const double half = std::sqrt(0.5);
  // Invariant: this -90 degree X turn cancels the importer's +90, so bone locals stay Havok locals.
  nodes.push_back({{"name", "Armature"}, {"rotation", Quat{-half, 0.0, 0.0, half}}, {"children", json::array({root})}});
  return nodes;
}

void build(const HkxSkeleton& skeleton, const HkxAnimation& animation, const HkxAnimationBinding& binding,
           const HkxExtractedMotion& motion, const HkxGltfExportOptions& options, HkxGltfExport& out) {
  if (binding.blend_hint != 0) {
    refuse(HkxGltfExportStatus::AdditiveClip,
           "the clip is additive, so its keys are offsets from another pose and would not show as an animation.");
  }
  if (detail::binding_names_other_skeleton(skeleton.name, binding.original_skeleton_name)) {
    refuse(HkxGltfExportStatus::BadClip,
           "the clip is bound to skeleton '" + binding.original_skeleton_name + "', not '" + skeleton.name + "'.");
  }
  const std::size_t root = single_root(skeleton);
  const std::size_t bones = skeleton.bone_names.size();
  if (animation.kind == HkxAnimationKind::View) {
    refuse(HkxGltfExportStatus::BadClip, "the clip's class " + animation.class_name + " is not decoded.");
  }
  const std::size_t frames = animation.frame_count;
  if (frames < 2 || !(std::isfinite(animation.duration) && animation.duration > 0.0f)) {
    refuse(HkxGltfExportStatus::BadClip, "the clip needs at least two frames and a length above zero.");
  }
  if (frames > k_gltf_max_frames || frames * bones > k_gltf_max_frame_tracks) {
    refuse(HkxGltfExportStatus::ClipTooLarge, "the clip has " + std::to_string(frames) + " frame(s) over " +
                                                  std::to_string(bones) + " bone(s), more than can be read back.");
  }

  const bool moving = carries_motion(motion);
  if (moving) {
    const float last_key = animation.duration * static_cast<float>(frames - 1) / static_cast<float>(frames - 1);
    require_motion_inside(motion, last_key);
  }
  std::vector<char> driven(bones, 0);
  for (const std::int16_t bone : binding.transform_track_to_bone_indices) {
    if (bone >= 0 && static_cast<std::size_t>(bone) < bones)
      driven[static_cast<std::size_t>(bone)] = 1;
  }
  if (moving)
    driven[root] = 1;

  const Source source{skeleton, animation, binding, moving ? &motion : nullptr, root, driven};
  const std::vector<float> times = curve_times(source, closest_spacing(animation.duration, bones));
  std::vector<Curves> curves(bones);
  for (const float time : times) {
    const Pose pose = pose_at(source, time);
    for (std::size_t bone = 0; bone < bones; ++bone) {
      if (driven[bone] != 0)
        append_key(curves[bone], pose[bone], skeleton.bone_names[bone]);
    }
  }

  BinaryChunk bin;
  const auto input = float_accessor(bin, times, 1, "SCALAR",
                                    {{"min", json::array({times.front()})}, {"max", json::array({times.back()})}});
  json samplers = json::array();
  json channels = json::array();
  const auto add_channel = [&](std::size_t node, const char* path, std::size_t output) {
    channels.push_back({{"sampler", samplers.size()}, {"target", {{"node", node}, {"path", path}}}});
    samplers.push_back({{"input", input}, {"output", output}, {"interpolation", "LINEAR"}});
  };
  json joints = json::array();
  for (std::size_t bone = 0; bone < bones; ++bone) {
    joints.push_back(bone);
    if (driven[bone] == 0)
      continue;
    ++out.animated;
    add_channel(bone, "translation", float_accessor(bin, curves[bone].translations, 3, "VEC3"));
    add_channel(bone, "rotation", float_accessor(bin, curves[bone].rotations, 4, "VEC4"));
    add_channel(bone, "scale", float_accessor(bin, curves[bone].scales, 3, "VEC3"));
  }
  if (out.animated == 0) {
    refuse(HkxGltfExportStatus::NoBoneTrack,
           "the clip drives no bone of this skeleton, so there is nothing to export.");
  }

  json clip = {{"name", options.name.empty() ? std::string("animation") : options.name},
               {"samplers", std::move(samplers)},
               {"channels", std::move(channels)}};
  if (json notes = annotation_list(animation, out); !notes.empty())
    clip["extras"] = {{"annotations", std::move(notes)}};

  json document = {
      {"asset", {{"version", "2.0"}, {"generator", "Radicle"}}},
      {"scene", 0},
      {"scenes", json::array({{{"nodes", json::array({bones})}}})},
      {"nodes", skeleton_nodes(skeleton, root)},
      {"skins", json::array({{{"name", skeleton.name}, {"joints", std::move(joints)}, {"skeleton", root}}})},
      {"animations", json::array({std::move(clip)})}};
  bin.finish(document);
  out.bytes = nif::gltf::assemble_glb(document, bin.bytes());
  if (out.bytes.size() > k_gltf_max_file_bytes) {
    refuse(HkxGltfExportStatus::ClipTooLarge,
           "the .glb would be larger than 64 MiB, which import refuses; shorten the clip first.");
  }
  require_readback(skeleton, out.bytes);
  out.bones = bones;
  out.frames = frames;
  out.duration = animation.duration;
  out.frame_rate = static_cast<float>(frames - 1) / animation.duration;
  out.float_tracks = animation.float_track_count > 0 ? static_cast<std::size_t>(animation.float_track_count) : 0;
  out.root_motion = moving;
}

}  // namespace

const char* hkx_gltf_export_status_name(HkxGltfExportStatus status) {
  switch (status) {
  case HkxGltfExportStatus::Ok:
    return "Ok";
  case HkxGltfExportStatus::InvalidSkeleton:
    return "InvalidSkeleton";
  case HkxGltfExportStatus::UnsupportedRoot:
    return "UnsupportedRoot";
  case HkxGltfExportStatus::AdditiveClip:
    return "AdditiveClip";
  case HkxGltfExportStatus::UnsupportedMotion:
    return "UnsupportedMotion";
  case HkxGltfExportStatus::BadClip:
    return "BadClip";
  case HkxGltfExportStatus::NoBoneTrack:
    return "NoBoneTrack";
  case HkxGltfExportStatus::ClipTooLarge:
    return "ClipTooLarge";
  case HkxGltfExportStatus::BadValue:
    return "BadValue";
  }
  return "Unknown";
}

HkxGltfExportStatus export_gltf_animation(const HkxSkeleton& skeleton, const HkxAnimation& animation,
                                          const HkxAnimationBinding& binding, const HkxExtractedMotion& motion,
                                          const HkxGltfExportOptions& options, HkxGltfExport& out) {
  out = HkxGltfExport{};
  try {
    build(skeleton, animation, binding, motion, options, out);
    return HkxGltfExportStatus::Ok;
  } catch (const Refusal& refusal) {
    out = HkxGltfExport{};
    out.message = refusal.message;
    return refusal.status;
  } catch (const std::exception& error) {
    out = HkxGltfExport{};
    out.message = error.what();
    return HkxGltfExportStatus::BadValue;
  }
}

}  // namespace fo4::hkx
