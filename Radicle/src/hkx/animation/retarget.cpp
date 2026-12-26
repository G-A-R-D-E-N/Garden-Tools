#include "fo4/hkx/layout.hpp"
#include "fo4/hkx/packfile.hpp"
#include "fo4/hkx/platform_layout.hpp"
#include "retarget_math.hpp"

#include <cstring>
#include <exception>
#include <utility>

namespace fo4::hkx {
namespace {

using namespace retargeting;

constexpr std::uint32_t kArrayFlag = 0x80000000u;
constexpr double kMaxPositionError = 0.05;
constexpr double kMaxRotationError = 0.002;
constexpr std::int8_t kLastBlendHint = 2;

struct Refusal {
  HkxRetargetStatus status;
  std::string message;
};

[[noreturn]] void refuse(HkxRetargetStatus status, std::string message) { throw Refusal{status, std::move(message)}; }

bool is_clip_class(std::string_view name) {
  return name == "hkaSplineCompressedAnimation" || name == "hkaInterleavedUncompressedAnimation" ||
         name == "hkaLosslessCompressedAnimation" || name == "hkaPredictiveCompressedAnimation" ||
         name == "hkaQuantizedAnimation";
}

std::uint32_t member_at(std::string_view class_name, std::string_view member) {
  const HkxClassLayout* layout = find_layout(class_name);
  const auto offset = layout == nullptr ? std::nullopt : find_member_offset(*layout, member);
  if (!offset) refuse(HkxRetargetStatus::WriteFailed, "the layout table has no " + std::string(member) + " member");
  return static_cast<std::uint32_t>(*offset);
}

std::optional<std::uint32_t> pointer_from(const HkxPackfile& packfile, std::uint32_t source) {
  const HkxSection& data = packfile.sections[packfile.data_section];
  for (const HkxLocalFixup& fixup : data.local_fixups) {
    if (fixup.source == source) return fixup.destination;
  }
  for (const HkxRemoteFixup& fixup : data.global_fixups) {
    if (fixup.source == source && fixup.section == packfile.data_section) return fixup.destination;
  }
  return std::nullopt;
}

std::uint32_t read_count(const HkxSection& data, std::size_t at) {
  std::uint32_t value = 0;
  if (at + sizeof value > data.data.size()) refuse(HkxRetargetStatus::BadClip, "an array count leaves the data section");
  std::memcpy(&value, data.data.data() + at, sizeof value);
  return value;
}

// Invariant: the end of an object is the next virtual fixup above it, or the end of the data section.
std::uint32_t end_of(const HkxSection& data, std::uint32_t object) {
  auto end = static_cast<std::uint32_t>(data.data.size());
  for (const HkxRemoteFixup& fixup : data.virtual_fixups) {
    if (fixup.source > object && fixup.source < end) end = fixup.source;
  }
  return end;
}

std::vector<std::byte> pc_bytes(std::span<const std::byte> bytes, bool& converted) {
  converted = is_ps4_packfile(bytes);
  if (!converted) return {bytes.begin(), bytes.end()};
  HkxPackfileConversion out = convert_packfile_platform(bytes, HkxPlatform::Pc);
  if (out.status != HkxPackfileConvertStatus::Ok) {
    refuse(HkxRetargetStatus::BadClip, "the PS4 file could not be converted: " + out.reason);
  }
  return std::move(out.bytes);
}

HkxPackfile open_packfile(std::span<const std::byte> bytes) {
  HkxPackfile out;
  if (read_packfile(bytes, out) != HkxStatus::Ok || out.pointer_size != 8) {
    refuse(HkxRetargetStatus::BadClip, "the clip is not a readable PC or PS4 packfile");
  }
  return out;
}

struct ClipSlot {
  std::size_t binding{0};
  std::size_t animation{0};
};

// Invariant: binding order, which a rewrite keeps while it moves the clips.
std::vector<ClipSlot> list_clips(const HkxPackfile& packfile) {
  std::vector<std::size_t> clips;
  for (std::size_t i = 0; i < packfile.objects.size(); ++i) {
    if (is_clip_class(packfile.objects[i].class_name)) clips.push_back(i);
  }
  std::vector<char> taken(packfile.objects.size(), 0);
  std::vector<ClipSlot> out;
  for (std::size_t i = 0; i < packfile.objects.size(); ++i) {
    if (packfile.objects[i].class_name != "hkaAnimationBinding") continue;
    HkxAnimationBinding binding;
    if (read_binding(packfile, i, binding) != HkxStatus::Ok || !binding.animation_offset) {
      refuse(HkxRetargetStatus::BadClip, "a binding does not name a clip");
    }
    const auto found = std::find_if(clips.begin(), clips.end(), [&](std::size_t clip) {
      return packfile.objects[clip].offset == *binding.animation_offset && taken[clip] == 0;
    });
    if (found == clips.end()) refuse(HkxRetargetStatus::BadClip, "a binding does not name a clip of its own");
    taken[*found] = 1;
    out.push_back({i, *found});
  }
  if (out.empty() || out.size() != clips.size()) refuse(HkxRetargetStatus::BadClip, "every clip needs exactly one binding");
  return out;
}

struct BoundClip {
  HkxAnimation animation;
  HkxAnimationBinding binding;
  std::vector<std::size_t> track_bones;
};

BoundClip open_bound(const HkxPackfile& packfile, const ClipSlot& slot, const HkxSkeleton& source, std::size_t fewest_frames) {
  BoundClip clip;
  if (read_animation(packfile, slot.animation, clip.animation) != HkxStatus::Ok ||
      clip.animation.kind == HkxAnimationKind::View) {
    refuse(HkxRetargetStatus::BadClip, "the clip does not decode");
  }
  const HkxAnimation& animation = clip.animation;
  if (animation.tracks.empty() || animation.frame_count < fewest_frames ||
      (fewest_frames > 1 && (!(animation.duration > 0.0f) || !std::isfinite(animation.duration)))) {
    refuse(HkxRetargetStatus::UnsupportedClip, "the clip needs tracks, two frames and a duration");
  }
  for (const HkxAnimationTrack& track : animation.tracks) {
    if (track.translations.size() != animation.frame_count || track.rotations.size() != animation.frame_count ||
        track.scales.size() != animation.frame_count) {
      refuse(HkxRetargetStatus::BadClip, "a track does not cover every frame");
    }
  }
  if (read_binding(packfile, slot.binding, clip.binding) != HkxStatus::Ok) {
    refuse(HkxRetargetStatus::BadClip, "the binding does not decode");
  }
  if (animation.float_track_count != 0 || !animation.float_tracks.empty() ||
      !clip.binding.float_track_to_float_slot_indices.empty()) {
    refuse(HkxRetargetStatus::UnsupportedClip, "float tracks name slots of the source skeleton and cannot be moved");
  }
  if (!clip.binding.partition_indices.empty()) refuse(HkxRetargetStatus::UnsupportedClip, "the binding is partitioned");
  if (clip.binding.blend_hint < 0 || clip.binding.blend_hint > kLastBlendHint) {
    refuse(HkxRetargetStatus::UnsupportedClip, "the binding has an unknown blend hint");
  }
  if (!source.name.empty() && !clip.binding.original_skeleton_name.empty() &&
      source.name != clip.binding.original_skeleton_name) {
    refuse(HkxRetargetStatus::SkeletonMismatch, "the clip is bound to skeleton '" + clip.binding.original_skeleton_name +
                                                    "', not '" + source.name + "'");
  }

  const std::size_t bones = source.bone_names.size();
  const auto& indices = clip.binding.transform_track_to_bone_indices;
  if (indices.empty() ? animation.tracks.size() != bones : indices.size() != animation.tracks.size()) {
    refuse(HkxRetargetStatus::BadClip, "the binding's track map does not fit the clip and the source skeleton");
  }
  std::vector<char> used(bones, 0);
  for (std::size_t track = 0; track < animation.tracks.size(); ++track) {
    const std::size_t bone = indices.empty() ? track : static_cast<std::size_t>(indices[track]);
    if (bone >= bones || used[bone] != 0) {
      refuse(HkxRetargetStatus::BadClip, "the binding's track map does not fit the source skeleton");
    }
    used[bone] = 1;
    clip.track_bones.push_back(bone);
  }
  return clip;
}

void lay_frame(const BoundClip& clip, std::size_t frame, std::span<HkxQsTransform> pose) {
  for (std::size_t track = 0; track < clip.track_bones.size(); ++track) {
    HkxQsTransform& into = pose[clip.track_bones[track]];
    into.translation = clip.animation.tracks[track].translations[frame];
    into.rotation = clip.animation.tracks[track].rotations[frame];
    into.scale = clip.animation.tracks[track].scales[frame];
  }
}

struct Clip {
  HkxPackfile packfile;
  BoundClip bound;
  HkxExtractedMotion motion;
  std::uint32_t object{0};
  std::uint32_t binding_object{0};
  std::optional<std::uint32_t> frame;
  // Invariant: false when an earlier clip of this file already scaled the shared motion samples.
  bool scales_frame{true};
};

Clip open_clip(std::span<const std::byte> bytes, const HkxSkeleton& source, std::size_t which) {
  Clip clip;
  clip.packfile = open_packfile(bytes);
  const auto slots = list_clips(clip.packfile);
  if (which >= slots.size()) refuse(HkxRetargetStatus::WriteFailed, "a clip went missing while writing");
  const ClipSlot slot = slots[which];
  clip.bound = open_bound(clip.packfile, slot, source, 2);
  clip.object = clip.packfile.objects[slot.animation].offset;
  clip.binding_object = clip.packfile.objects[slot.binding].offset;

  if (read_extracted_motion(clip.packfile, slot.animation, clip.motion) != HkxStatus::Ok ||
      clip.motion.kind == HkxMotionKind::Unsupported) {
    refuse(HkxRetargetStatus::UnsupportedMotion, "the root motion of this clip cannot be read");
  }
  if (clip.motion.kind == HkxMotionKind::Default) {
    const std::uint32_t member = member_at("hkaAnimation", "extractedMotion");
    clip.frame = pointer_from(clip.packfile, clip.object + member);
    if (!clip.frame) refuse(HkxRetargetStatus::UnsupportedMotion, "the root motion pointer does not resolve");
    for (std::size_t earlier = 0; earlier < which; ++earlier) {
      if (pointer_from(clip.packfile, clip.packfile.objects[slots[earlier].animation].offset + member) == clip.frame) {
        clip.scales_frame = false;
      }
    }
  }
  return clip;
}

std::vector<HkxAnnotationTrack> carried_annotations(const Clip& clip, const HkxSkeleton& target,
                                                    const std::vector<std::int16_t>& bones) {
  const auto& old = clip.bound.animation.annotation_tracks;
  if (old.size() != clip.bound.animation.tracks.size()) return old;
  const bool named = std::any_of(old.begin(), old.end(), [](const HkxAnnotationTrack& track) { return !track.name.empty(); });
  std::vector<HkxAnnotationTrack> out(bones.size());
  for (std::size_t i = 0; named && i < bones.size(); ++i) out[i].name = target.bone_names[static_cast<std::size_t>(bones[i])];
  for (const HkxAnnotationTrack& track : old) {
    out.front().annotations.insert(out.front().annotations.end(), track.annotations.begin(), track.annotations.end());
  }
  std::stable_sort(out.front().annotations.begin(), out.front().annotations.end(),
                   [](const HkxAnimationAnnotation& a, const HkxAnimationAnnotation& b) { return a.time < b.time; });
  return out;
}

void scale_motion(HkxPackfile& packfile, std::uint32_t frame, float scale) {
  const std::uint32_t member = frame + member_at("hkaDefaultAnimatedReferenceFrame", "referenceFrameSamples");
  HkxSection& data = packfile.sections[packfile.data_section];
  const std::size_t count = read_count(data, member + 8);
  if (count == 0) return;
  const auto run = pointer_from(packfile, member);
  if (!run || *run > data.data.size() || count > (data.data.size() - *run) / 16) {
    refuse(HkxRetargetStatus::UnsupportedMotion, "the root motion samples leave the data section");
  }
  for (std::size_t i = 0; i < count; ++i) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      std::byte* at = data.data.data() + *run + i * 16 + axis * sizeof(float);
      float value = 0.0f;
      std::memcpy(&value, at, sizeof value);
      value *= scale;
      std::memcpy(at, &value, sizeof value);
    }
  }
}

void append_padded(std::vector<std::byte>& out, const void* from, std::size_t size) {
  const std::size_t at = out.size();
  out.resize(at + (size + 15) / 16 * 16, std::byte{0xFF});
  if (size != 0) std::memcpy(out.data() + at, from, size);
}

// Constraint: the new map and name go at the end of the binding's own span, so no later object owns them.
void rebind(HkxPackfile& packfile, std::uint32_t binding, const std::vector<std::int16_t>& bones, const std::string& name) {
  const std::uint32_t map_member = binding + member_at("hkaAnimationBinding", "transformTrackToBoneIndices");
  const std::uint32_t name_member = binding + member_at("hkaAnimationBinding", "originalSkeletonName");
  HkxSection& data = packfile.sections[packfile.data_section];
  const std::uint32_t at = end_of(data, binding);

  std::vector<std::byte> payload;
  append_padded(payload, bones.data(), bones.size() * sizeof(std::int16_t));
  const auto name_at = static_cast<std::uint32_t>(payload.size());
  append_padded(payload, name.c_str(), name.size() + 1);

  detail::shift_data(packfile, at, static_cast<std::uint32_t>(payload.size()));
  data.data.insert(data.data.begin() + at, payload.begin(), payload.end());

  const auto count = static_cast<std::uint32_t>(bones.size());
  const std::uint32_t capacity = kArrayFlag | count;
  std::memcpy(data.data.data() + map_member + 8, &count, sizeof count);
  std::memcpy(data.data.data() + map_member + 12, &capacity, sizeof capacity);
  std::erase_if(data.local_fixups, [&](const HkxLocalFixup& fixup) {
    return fixup.source == map_member || fixup.source == name_member;
  });
  data.local_fixups.push_back({map_member, at});
  data.local_fixups.push_back({name_member, at + name_at});
}

std::vector<std::byte> write_clip(std::span<const std::byte> bytes, const Clip& clip, const HkxSkeleton& target,
                                  const std::vector<std::int16_t>& bones, const HkxInterleavedAnimation& samples,
                                  float scale) {
  HkxAppend appended;
  if (append_spline_animation(bytes, samples, HkxSplineOptions{}, appended) != HkxStatus::Ok) {
    refuse(HkxRetargetStatus::WriteFailed, "the spline writer refused the retargeted samples");
  }
  std::vector<std::byte> current = std::move(appended.bytes);
  const auto notes = carried_annotations(clip, target, bones);
  if (!notes.empty()) {
    HkxAppend noted;
    if (set_animation_annotations(current, appended.object_index, notes, noted) != HkxStatus::Ok) {
      refuse(HkxRetargetStatus::WriteFailed, "the annotation writer refused the clip's events");
    }
    current = std::move(noted.bytes);
  }

  HkxPackfile edited;
  if (read_packfile(current, edited) != HkxStatus::Ok || edited.objects.size() != clip.packfile.objects.size() + 1 ||
      !is_clip_class(edited.objects.back().class_name)) {
    refuse(HkxRetargetStatus::WriteFailed, "the appended clip does not read back");
  }
  const auto data_index = static_cast<std::uint32_t>(edited.data_section);
  HkxSection& data = edited.sections[edited.data_section];
  const std::uint32_t old_at = clip.object;
  const std::uint32_t old_end = end_of(data, old_at);
  const std::uint32_t fresh_at = edited.objects.back().offset;

  for (HkxLocalFixup& fixup : data.local_fixups) {
    if (fixup.destination == old_at) fixup.destination = fresh_at;
  }
  for (HkxSection& section : edited.sections) {
    for (HkxRemoteFixup& fixup : section.global_fixups) {
      if (fixup.section == data_index && fixup.destination == old_at) fixup.destination = fresh_at;
    }
  }
  if (clip.frame) {
    data.global_fixups.push_back({fresh_at + member_at("hkaAnimation", "extractedMotion"), data_index, *clip.frame});
    if (clip.scales_frame) scale_motion(edited, *clip.frame, scale);
  }

  const auto inside = [&](std::uint32_t at) { return at >= old_at && at < old_end; };
  for (const HkxLocalFixup& fixup : data.local_fixups) {
    if (!inside(fixup.source) && inside(fixup.destination)) {
      refuse(HkxRetargetStatus::WriteFailed, "another object shares the old clip's data");
    }
  }
  for (std::size_t i = 0; i < edited.sections.size(); ++i) {
    for (const HkxRemoteFixup& fixup : edited.sections[i].global_fixups) {
      const bool from_clip = i == edited.data_section && inside(fixup.source);
      if (!from_clip && fixup.section == data_index && inside(fixup.destination)) {
        refuse(HkxRetargetStatus::WriteFailed, "another object shares the old clip's data");
      }
    }
  }
  detail::cut_data(edited, old_at, old_end);

  const std::uint32_t binding = clip.binding_object > old_at ? clip.binding_object - (old_end - old_at) : clip.binding_object;
  rebind(edited, binding, bones, target.name);

  std::sort(data.local_fixups.begin(), data.local_fixups.end(),
            [](const HkxLocalFixup& a, const HkxLocalFixup& b) { return a.source < b.source; });
  for (HkxSection& section : edited.sections) {
    std::sort(section.global_fixups.begin(), section.global_fixups.end(),
              [](const HkxRemoteFixup& a, const HkxRemoteFixup& b) { return a.source < b.source; });
  }
  std::vector<std::byte> finished;
  if (rewrite_packfile(current, edited, finished) != HkxStatus::Ok) {
    refuse(HkxRetargetStatus::WriteFailed, "the packfile could not be laid out again");
  }
  return finished;
}

void verify(std::span<const std::byte> finished, const Clip& clip, std::size_t which, const HkxSkeleton& target,
            const std::vector<std::int16_t>& bones, const HkxInterleavedAnimation& samples, HkxRetargetReport& report) {
  const HkxPackfile after = open_packfile(finished);
  const auto slots = list_clips(after);
  HkxAnimation decoded;
  HkxAnimationBinding binding;
  HkxExtractedMotion motion;
  if (which >= slots.size() || read_animation(after, slots[which].animation, decoded) != HkxStatus::Ok ||
      read_binding(after, slots[which].binding, binding) != HkxStatus::Ok ||
      read_extracted_motion(after, slots[which].animation, motion) != HkxStatus::Ok) {
    refuse(HkxRetargetStatus::WriteFailed, "the written file does not read back");
  }
  if (after.objects.size() != clip.packfile.objects.size() || decoded.frame_count != samples.frame_count ||
      decoded.tracks.size() != samples.track_count || binding.transform_track_to_bone_indices != bones ||
      binding.original_skeleton_name != target.name || binding.blend_hint != clip.bound.binding.blend_hint ||
      motion.kind != clip.motion.kind || motion.samples.size() != clip.motion.samples.size()) {
    refuse(HkxRetargetStatus::WriteFailed, "the written file does not hold the retargeted clip");
  }
  double widest = 0.0;
  double position = 0.0;
  double rotation = 0.0;
  for (std::size_t track = 0; track < samples.track_count; ++track) {
    Vec low = samples.translations[track];
    Vec high = low;
    for (std::size_t frame = 0; frame < samples.frame_count; ++frame) {
      const std::size_t at = frame * samples.track_count + track;
      const Vec& wanted = samples.translations[at];
      position = std::max<double>(position, length_of(subtract(wanted, decoded.tracks[track].translations[frame])));
      const Quat a = normalised(samples.rotations[at]);
      const Quat b = normalised(decoded.tracks[track].rotations[frame]);
      const double along = std::fabs(static_cast<double>(a[0]) * b[0] + static_cast<double>(a[1]) * b[1] +
                                     static_cast<double>(a[2]) * b[2] + static_cast<double>(a[3]) * b[3]);
      rotation = std::max(rotation, 2.0 * std::acos(std::min(1.0, along)));
      for (std::size_t axis = 0; axis < 3; ++axis) {
        low[axis] = std::min(low[axis], wanted[axis]);
        high[axis] = std::max(high[axis], wanted[axis]);
        widest = std::max<double>(widest, high[axis] - low[axis]);
      }
    }
  }
  report.readback_position = std::max(report.readback_position, static_cast<float>(position));
  report.readback_rotation = std::max(report.readback_rotation, static_cast<float>(rotation));
  if (!(position <= std::max(kMaxPositionError, widest / 65535.0)) || !(rotation <= kMaxRotationError)) {
    refuse(HkxRetargetStatus::WriteFailed, "the written clip drifts past the error budget");
  }
}

}  // namespace

const char* hkx_retarget_status_name(HkxRetargetStatus status) {
  switch (status) {
    case HkxRetargetStatus::Ok: return "Ok";
    case HkxRetargetStatus::BadClip: return "BadClip";
    case HkxRetargetStatus::BadSkeleton: return "BadSkeleton";
    case HkxRetargetStatus::BadBoneMap: return "BadBoneMap";
    case HkxRetargetStatus::SkeletonMismatch: return "SkeletonMismatch";
    case HkxRetargetStatus::UnsupportedClip: return "UnsupportedClip";
    case HkxRetargetStatus::UnsupportedMotion: return "UnsupportedMotion";
    case HkxRetargetStatus::WriteFailed: return "WriteFailed";
    case HkxRetargetStatus::BadLimb: return "BadLimb";
    case HkxRetargetStatus::BadPose: return "BadPose";
  }
  return "Unknown";
}

HkxRetargetStatus read_retarget_pose(std::span<const std::byte> bytes, const HkxSkeleton& skeleton,
                                     std::vector<HkxQsTransform>& out, std::string& message) {
  out.clear();
  if (!ordered(skeleton)) {
    message = "a skeleton is empty or lists a bone before its parent";
    return HkxRetargetStatus::BadSkeleton;
  }
  try {
    bool converted = false;
    const std::vector<std::byte> pc = pc_bytes(bytes, converted);
    const HkxPackfile packfile = open_packfile(pc);
    const auto slots = list_clips(packfile);
    if (slots.size() != 1) refuse(HkxRetargetStatus::BadPose, "a pose file needs exactly one clip");
    const BoundClip clip = open_bound(packfile, slots.front(), skeleton, 1);
    if (clip.binding.blend_hint != 0) refuse(HkxRetargetStatus::BadPose, "an additive clip is not a pose");
    std::vector<HkxQsTransform> pose = skeleton.reference_pose;
    lay_frame(clip, 0, pose);
    out = std::move(pose);
    return HkxRetargetStatus::Ok;
  } catch (const Refusal& refusal) {
    message = "calibration pose: " + refusal.message;
    return HkxRetargetStatus::BadPose;
  } catch (const std::exception& error) {
    message = error.what();
    return HkxRetargetStatus::BadPose;
  }
}

HkxRetargetStatus retarget_clip(std::span<const std::byte> bytes, const HkxSkeleton& source, const HkxSkeleton& target,
                                const HkxRetargetOptions& options, HkxRetarget& out) {
  out = HkxRetarget{};
  HkxRetargetReport& report = out.report;
  try {
    if (const auto status = map_retarget_bones(source, target, options, report.map, report.message);
        status != HkxRetargetStatus::Ok) {
      return status;
    }
    std::vector<std::byte> current = pc_bytes(bytes, report.converted_from_ps4);
    report.clips = list_clips(open_packfile(current)).size();

    std::vector<std::int16_t> bones;
    for (std::size_t bone = 0; bone < report.map.source_of.size(); ++bone) {
      if (report.map.source_of[bone] >= 0) {
        if (bone > static_cast<std::size_t>(INT16_MAX)) {
          refuse(HkxRetargetStatus::BadBoneMap, "a mapped target bone index exceeds the 16-bit binding limit");
        }
        bones.push_back(static_cast<std::int16_t>(bone));
      }
    }
    report.tracks = bones.size();

    const std::size_t source_bones = source.bone_names.size();
    for (std::size_t which = 0; which < report.clips; ++which) {
      const Clip clip = open_clip(current, source, which);
      const std::size_t frames = clip.bound.animation.frame_count;
      if (frames > kMaxSamples / source_bones) refuse(HkxRetargetStatus::UnsupportedClip, "the clip is too long");

      const std::vector<HkxQsTransform> untracked =
          clip.bound.binding.blend_hint == 0
              ? source.reference_pose
              : std::vector<HkxQsTransform>(source_bones, {{0.0f, 0.0f, 0.0f}, kIdentity, {1.0f, 1.0f, 1.0f}});
      std::vector<HkxQsTransform> local;
      local.reserve(frames * source_bones);
      for (std::size_t frame = 0; frame < frames; ++frame) {
        local.insert(local.end(), untracked.begin(), untracked.end());
        lay_frame(clip.bound, frame, std::span(local).last(source_bones));
      }

      HkxInterleavedAnimation samples;
      if (const auto status = retarget_samples(source, target, options, report.map, local, frames,
                                               clip.bound.binding.blend_hint, samples, report);
          status != HkxRetargetStatus::Ok) {
        refuse(status, report.message);
      }
      samples.duration = clip.bound.animation.duration;
      report.frames += frames;

      std::vector<std::byte> finished = write_clip(current, clip, target, bones, samples, report.scale);
      verify(finished, clip, which, target, bones, samples, report);
      current = std::move(finished);
    }
    out.bytes = std::move(current);
    return HkxRetargetStatus::Ok;
  } catch (const Refusal& refusal) {
    report.message = refusal.message;
    return refusal.status;
  } catch (const std::exception& error) {
    report.message = error.what();
    return HkxRetargetStatus::WriteFailed;
  }
}

}  // namespace fo4::hkx
