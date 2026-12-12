#include "fo4/hkx/skeleton.hpp"
#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/layout.hpp"
#include "../hkx_read_internal.hpp"
#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include "fo4/hkx/skeleton_document.hpp"
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include "fo4/hkx/track_names.hpp"
#include "fo4/io/path_text.hpp"
#include <fstream>
#include <system_error>

namespace fo4::hkx {
namespace {

constexpr std::size_t kQsTransformSize = 48;
constexpr std::size_t kQsRotationOffset = 16;
constexpr std::size_t kQsScaleOffset = 32;
constexpr std::size_t kFloatSize = 4;
constexpr std::size_t kParentIndexSize = 2;
constexpr std::size_t kIndexSize = 2;
constexpr std::size_t kLockSize = 1;

using detail::Elements;
using detail::elements_at;
using detail::in_section;
using detail::local_target;
using detail::read_string;
using detail::value_at;

HkxStatus check_skeleton(const HkxSkeleton& skeleton) {
  const std::size_t count = skeleton.bone_names.size();
  if (skeleton.parent_indices.size() != count || skeleton.reference_pose.size() != count ||
      skeleton.lock_translation.size() != count) {
    return HkxStatus::BadSection;
  }
  for (std::size_t i = 0; i < count; ++i) {
    const std::int16_t parent = skeleton.parent_indices[i];
    if (parent < -1 || (parent >= 0 && static_cast<std::size_t>(parent) >= i)) return HkxStatus::BadSection;
  }
  for (const HkxQsTransform& transform : skeleton.reference_pose) {
    if (!detail::transform_is_finite(transform)) return HkxStatus::BadSection;
  }
  return HkxStatus::Ok;
}

HkxStatus decode_skeleton(const HkxPackfile& packfile, const HkxObjectView& object, HkxSkeleton& out) {
  const HkxClassLayout* layout = find_layout(object.class_name, object.signature);
  if (layout == nullptr) return HkxStatus::UnsupportedLayout;
  if (!detail::holds_layout(object, *layout)) return HkxStatus::Truncated;
  const HkxSection& section = packfile.sections[packfile.data_section];
  const std::size_t pointer = packfile.pointer_size;
  const auto field = [&](std::string_view member) -> std::optional<std::size_t> {
    const auto offset = find_member_offset(*layout, member);
    if (!offset) return std::nullopt;
    return object.offset + static_cast<std::size_t>(*offset);
  };

  const auto name_at = field("name");
  const auto parents_at = field("parentIndices");
  const auto bones_at = field("bones");
  const auto pose_at = field("referencePose");
  const HkxClassLayout* bone = find_layout("hkaBone");
  const auto bone_name = bone == nullptr ? std::nullopt : find_member_offset(*bone, "name");
  if (!name_at || !parents_at || !bones_at || !pose_at || !bone_name) {
    return HkxStatus::UnsupportedLayout;
  }

  if (const auto target = local_target(section, *name_at)) {
    if (const auto status = read_string(section, *target, out.name); status != HkxStatus::Ok) return status;
  }

  Elements parents;
  if (const auto status = elements_at(section, *parents_at, pointer, kParentIndexSize, parents);
      status != HkxStatus::Ok) {
    return status;
  }
  for (std::size_t i = 0; i < parents.count; ++i) {
    out.parent_indices.push_back(value_at<std::int16_t>(section.data, parents.first + i * kParentIndexSize));
  }

  Elements bones;
  if (const auto status = elements_at(section, *bones_at, pointer, bone->size, bones); status != HkxStatus::Ok) {
    return status;
  }
  const auto bone_lock = find_member_offset(*bone, "lockTranslation");
  for (std::size_t i = 0; i < bones.count; ++i) {
    const std::size_t element = bones.first + i * bone->size;
    const auto target = local_target(section, element + *bone_name);
    if (!target) return HkxStatus::FixupOutOfRange;
    std::string text;
    if (const auto status = read_string(section, *target, text); status != HkxStatus::Ok) return status;
    out.bone_names.push_back(std::move(text));

    bool locked = false;
    if (bone_lock) {
      const std::size_t lock_at = element + *bone_lock;
      locked = in_section(section, lock_at, kLockSize) && value_at<std::uint8_t>(section.data, lock_at) != 0;
    }
    out.lock_translation.push_back(locked);
  }

  Elements pose;
  if (const auto status = elements_at(section, *pose_at, pointer, kQsTransformSize, pose);
      status != HkxStatus::Ok) {
    return status;
  }
  for (std::size_t i = 0; i < pose.count; ++i) {
    const std::size_t at = pose.first + i * kQsTransformSize;
    HkxQsTransform transform;
    for (std::size_t k = 0; k < 3; ++k) {
      transform.translation[k] = value_at<float>(section.data, at + k * kFloatSize);
      transform.scale[k] = value_at<float>(section.data, at + kQsScaleOffset + k * kFloatSize);
    }
    for (std::size_t k = 0; k < 4; ++k) {
      transform.rotation[k] = value_at<float>(section.data, at + kQsRotationOffset + k * kFloatSize);
    }
    out.reference_pose.push_back(transform);
  }

  if (const auto floats_at = field("referenceFloats")) {
    Elements floats;
    if (const auto status = elements_at(section, *floats_at, pointer, kFloatSize, floats); status != HkxStatus::Ok) {
      return status;
    }
    for (std::size_t i = 0; i < floats.count; ++i) {
      out.reference_floats.push_back(value_at<float>(section.data, floats.first + i * kFloatSize));
    }
  }

  if (const auto slots_at = field("floatSlots")) {
    Elements slots;
    if (const auto status = elements_at(section, *slots_at, pointer, pointer, slots); status != HkxStatus::Ok) {
      return status;
    }
    for (std::size_t i = 0; i < slots.count; ++i) {
      HkxSkeletonFloatSlot slot;
      const auto target = local_target(section, slots.first + i * pointer);
      if (target) {
        if (const auto status = read_string(section, *target, slot.name); status != HkxStatus::Ok) return status;
        slot.named = true;
      }
      out.float_slots.push_back(std::move(slot));
    }
  }

  const HkxClassLayout* frame_layout = find_layout("hkaSkeletonLocalFrameOnBone");
  if (const auto frames_at = field("localFrames"); frames_at && frame_layout != nullptr) {
    const auto frame_bone = find_member_offset(*frame_layout, "boneIndex");
    const auto frame_ref = find_member_offset(*frame_layout, "localFrame");
    Elements frames;
    if (const auto status = elements_at(section, *frames_at, pointer, frame_layout->size, frames);
        status != HkxStatus::Ok) {
      return status;
    }
    for (std::size_t i = 0; i < frames.count; ++i) {
      const std::size_t element = frames.first + i * frame_layout->size;
      HkxSkeletonLocalFrame frame;
      if (frame_bone && in_section(section, element + *frame_bone, kIndexSize)) {
        frame.bone_index = value_at<std::int16_t>(section.data, element + *frame_bone);
      }
      if (frame_ref) {
        if (const auto target = local_target(section, element + *frame_ref)) {
          frame.has_frame = true;
          frame.frame_offset = *target;
        }
      }
      out.local_frames.push_back(frame);
    }
  }

  const HkxClassLayout* partition_layout = find_layout("hkaSkeletonPartition");
  if (const auto parts_at = field("partitions"); parts_at && partition_layout != nullptr) {
    const auto part_name = find_member_offset(*partition_layout, "name");
    const auto part_start = find_member_offset(*partition_layout, "startBoneIndex");
    const auto part_count = find_member_offset(*partition_layout, "numBones");
    Elements parts;
    if (const auto status = elements_at(section, *parts_at, pointer, partition_layout->size, parts);
        status != HkxStatus::Ok) {
      return status;
    }
    for (std::size_t i = 0; i < parts.count; ++i) {
      const std::size_t element = parts.first + i * partition_layout->size;
      HkxSkeletonPartition partition;
      if (part_name) {
        if (const auto target = local_target(section, element + *part_name)) {
          if (const auto status = read_string(section, *target, partition.name); status != HkxStatus::Ok) {
            return status;
          }
          partition.named = true;
        }
      }
      if (part_start && in_section(section, element + *part_start, kIndexSize)) {
        partition.start_bone = value_at<std::int16_t>(section.data, element + *part_start);
      }
      if (part_count && in_section(section, element + *part_count, kIndexSize)) {
        partition.num_bones = value_at<std::int16_t>(section.data, element + *part_count);
      }
      out.partitions.push_back(partition);
    }
  }
  return check_skeleton(out);
}

}

HkxStatus read_skeleton_object(const HkxPackfile& packfile, const HkxObjectView& object, HkxSkeleton& out) {
  out = HkxSkeleton{};
  if (object.class_name != "hkaSkeleton") return HkxStatus::MissingObject;
  return decode_skeleton(packfile, object, out);
}

HkxStatus read_skeleton(const HkxPackfile& packfile, HkxSkeleton& out) {
  out = HkxSkeleton{};
  std::vector<HkxSkeleton> rigs;
  for (const HkxObjectView& object : packfile.objects) {
    if (object.class_name != "hkaSkeleton") continue;
    HkxSkeleton candidate;
    if (const auto status = decode_skeleton(packfile, object, candidate); status != HkxStatus::Ok) return status;
    if (!candidate.bone_names.empty()) rigs.push_back(std::move(candidate));
  }
  if (rigs.empty()) return HkxStatus::MissingObject;

  HkxAnimationBinding binding;
  const HkxStatus bound = read_binding(packfile, binding);
  if (bound != HkxStatus::Ok && bound != HkxStatus::MissingObject) return bound;
  if (bound == HkxStatus::Ok && !binding.original_skeleton_name.empty()) {
    HkxSkeleton* named = nullptr;
    for (HkxSkeleton& rig : rigs) {
      if (rig.name != binding.original_skeleton_name) continue;
      if (named != nullptr) return HkxStatus::UnsupportedLayout;
      named = &rig;
    }
    if (named == nullptr) return HkxStatus::UnsupportedLayout;
    out = std::move(*named);
    return HkxStatus::Ok;
  }


  std::size_t most = 0;
  for (const HkxSkeleton& rig : rigs) most = std::max(most, rig.bone_names.size());
  std::size_t chosen = 0;
  std::size_t at_most = 0;
  for (std::size_t i = 0; i < rigs.size(); ++i) {
    if (rigs[i].bone_names.size() != most) continue;
    chosen = i;
    ++at_most;
  }
  if (at_most > 1) return HkxStatus::UnsupportedLayout;
  out = std::move(rigs[chosen]);
  return HkxStatus::Ok;
}

}

namespace fo4::hkx {
namespace {

std::string lower_of(const std::string& text) {
  std::string lowered;
  lowered.reserve(text.size());
  for (char ch : text) lowered.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
  return lowered;
}

constexpr std::size_t kMaxBoneName = 255;
constexpr double kUnitRotationTolerance = 1e-3;

bool is_control(char ch) {
  return static_cast<unsigned char>(ch) < 0x20 || ch == 0x7F;
}


std::string opposite_name(const std::string& name) {
  for (std::size_t at = 0; at < name.size(); ++at) {
    const char ch = name[at];
    const bool starts_word = at == 0 || name[at - 1] == '_' || std::isupper(static_cast<unsigned char>(name[at - 1]));
    if (!starts_word) continue;
    const char swapped = ch == 'L' ? 'R' : ch == 'R' ? 'L' : ch;
    if (swapped == ch) continue;
    std::string opposite = name;
    opposite[at] = swapped;
    return opposite;
  }
  return {};
}

bool is_descendant(const std::vector<std::int16_t>& parents, std::size_t bone, std::size_t candidate) {
  std::int16_t at = parents[candidate];
  std::size_t steps = 0;

  while (at >= 0 && steps <= parents.size()) {
    if (static_cast<std::size_t>(at) == bone) return true;
    at = parents[static_cast<std::size_t>(at)];
    ++steps;
  }
  return false;
}

void refresh_depth_and_children(HkxSkeletonDocument& document, const std::vector<std::int16_t>& parents) {
  for (HkxBoneInfo& bone : document.bones) bone.children.clear();
  for (std::size_t index = 0; index < document.bones.size(); ++index) {
    const std::int16_t parent = parents[index];
    if (parent >= 0 && static_cast<std::size_t>(parent) < document.bones.size()) {
      document.bones[static_cast<std::size_t>(parent)].children.push_back(index);
    }
  }
  for (std::size_t index = 0; index < document.bones.size(); ++index) {
    std::size_t depth = 0;
    std::int16_t at = parents[index];
    std::size_t steps = 0;
    while (at >= 0 && steps <= parents.size()) {
      ++depth;
      at = parents[static_cast<std::size_t>(at)];
      ++steps;
    }
    document.bones[index].depth = depth;
  }
  document.roots.clear();
  for (std::size_t index = 0; index < document.bones.size(); ++index) {
    if (parents[index] < 0) document.roots.push_back(document.bones[index].name);
  }
}

}

HkxSkeletonDocument skeleton_document(const HkxSkeleton& skeleton) {
  HkxSkeletonDocument document;
  document.name = skeleton.name;
  document.has_reference_pose = skeleton.reference_pose.size() == skeleton.bone_names.size() &&
                                !skeleton.bone_names.empty();
  document.bones.reserve(skeleton.bone_names.size());
  for (std::size_t index = 0; index < skeleton.bone_names.size(); ++index) {
    HkxBoneInfo bone;
    bone.index = index;
    bone.name = skeleton.bone_names[index];
    bone.parent = index < skeleton.parent_indices.size() ? skeleton.parent_indices[index] : -1;
    document.bones.push_back(std::move(bone));
  }
  refresh_depth_and_children(document, skeleton.parent_indices);

  for (std::size_t index = 0; index < document.bones.size(); ++index) {
    const auto wanted = opposite_name(document.bones[index].name);
    if (wanted.empty()) continue;
    for (const HkxBoneInfo& other : document.bones) {
      if (other.index != index && lower_of(other.name) == lower_of(wanted)) {
        document.bones[index].opposite = other.name;
        break;
      }
    }
  }
  if (!skeleton.parent_indices.empty() && skeleton.parent_indices.size() != skeleton.bone_names.size()) {
    document.diagnostics.push_back("parent index count does not match the bone count");
  }
  if (!skeleton.reference_pose.empty() && skeleton.reference_pose.size() != skeleton.bone_names.size()) {
    document.diagnostics.push_back("reference pose count does not match the bone count");
  }
  return document;
}

HkxSkeletonEditReport apply_skeleton_edit(const HkxSkeleton& skeleton, const HkxSkeletonEdit& edit,
                                          HkxSkeleton& out) {
  HkxSkeletonEditReport report;
  if (edit.bone >= skeleton.bone_names.size()) {
    report.refusal = "bone index is out of range for this skeleton";
    return report;
  }
  HkxSkeleton next = skeleton;

  if (edit.kind == HkxSkeletonEditKind::Rename) {
    const std::string trimmed = edit.name;
    if (trimmed.empty()) {
      report.refusal = "a bone name cannot be empty";
      return report;
    }
    if (std::any_of(trimmed.begin(), trimmed.end(), is_control)) {
      report.refusal = "a bone name cannot hold control characters";
      return report;
    }
    if (trimmed.size() > kMaxBoneName) {
      report.refusal = "a bone name cannot be longer than 255 bytes";
      return report;
    }
    for (std::size_t index = 0; index < next.bone_names.size(); ++index) {
      if (index != edit.bone && lower_of(next.bone_names[index]) == lower_of(trimmed)) {
        report.refusal = "another bone is already named " + trimmed;
        return report;
      }
    }
    next.bone_names[edit.bone] = trimmed;
  } else if (edit.kind == HkxSkeletonEditKind::Reparent) {
    if (edit.parent < -1 || (edit.parent >= 0 && static_cast<std::size_t>(edit.parent) >= next.parent_indices.size())) {
      report.refusal = "parent index is out of range for this skeleton";
      return report;
    }
    if (edit.parent >= 0 && static_cast<std::size_t>(edit.parent) == edit.bone) {
      report.refusal = "a bone cannot parent itself";
      return report;
    }
    if (edit.parent >= 0 && is_descendant(next.parent_indices, edit.bone, static_cast<std::size_t>(edit.parent))) {
      report.refusal = "the chosen parent is a child of this bone";
      return report;
    }

    if (edit.parent > 0 && static_cast<std::size_t>(edit.parent) > edit.bone) {
      report.refusal = "a parent must come before its child in the bone order";
      return report;
    }
    next.parent_indices[edit.bone] = edit.parent;
  } else if (edit.kind == HkxSkeletonEditKind::SetPose) {
    if (next.reference_pose.size() != next.bone_names.size()) {
      report.refusal = "this skeleton does not hold one reference pose per bone";
      return report;
    }
    const auto finite = [](float value) { return std::isfinite(value); };
    if (!std::all_of(edit.pose.translation.begin(), edit.pose.translation.end(), finite) ||
        !std::all_of(edit.pose.rotation.begin(), edit.pose.rotation.end(), finite) ||
        !std::all_of(edit.pose.scale.begin(), edit.pose.scale.end(), finite)) {
      report.refusal = "a reference pose value must be a finite number";
      return report;
    }
    double squared = 0.0;
    for (const float lane : edit.pose.rotation) squared += static_cast<double>(lane) * lane;
    const double length = std::sqrt(squared);

    const bool resent = edit.pose.rotation == next.reference_pose[edit.bone].rotation;
    if (length == 0.0 || (std::abs(length - 1.0) > kUnitRotationTolerance && !resent)) {
      report.refusal = "a reference pose rotation must be a unit quaternion";
      return report;
    }
    next.reference_pose[edit.bone] = edit.pose;
  } else if (edit.kind == HkxSkeletonEditKind::SetLock) {
    if (next.lock_translation.size() != next.bone_names.size()) {
      report.refusal = "this skeleton does not hold one translation lock per bone";
      return report;
    }
    next.lock_translation[edit.bone] = edit.locked;
  } else {
    if (!next.parent_indices.empty()) {
      const auto child = std::find_if(next.parent_indices.begin(), next.parent_indices.end(),
                                      [&](std::int16_t parent) { return parent == static_cast<std::int16_t>(edit.bone); });
      if (child != next.parent_indices.end()) {
        report.refusal = "remove the children of this bone first";
        return report;
      }
    }
    next.bone_names.erase(next.bone_names.begin() + static_cast<std::ptrdiff_t>(edit.bone));
    if (edit.bone < next.lock_translation.size()) {
      next.lock_translation.erase(next.lock_translation.begin() + static_cast<std::ptrdiff_t>(edit.bone));
    }
    if (!next.parent_indices.empty()) {
      next.parent_indices.erase(next.parent_indices.begin() + static_cast<std::ptrdiff_t>(edit.bone));
      for (std::int16_t& parent : next.parent_indices) {
        if (parent > static_cast<std::int16_t>(edit.bone)) parent = static_cast<std::int16_t>(parent - 1);
      }
    }
    if (!next.reference_pose.empty() && edit.bone < next.reference_pose.size()) {
      next.reference_pose.erase(next.reference_pose.begin() + static_cast<std::ptrdiff_t>(edit.bone));
    }
    const auto removed = static_cast<std::int16_t>(edit.bone);
    std::erase_if(next.local_frames, [removed](const HkxSkeletonLocalFrame& frame) {
      return frame.bone_index == removed;
    });
    for (auto& frame : next.local_frames) {
      if (frame.bone_index > removed) --frame.bone_index;
    }
    for (auto& partition : next.partitions) {
      if (partition.start_bone > removed) {
        --partition.start_bone;
      } else if (partition.start_bone >= 0 && partition.num_bones > 0 &&
                 static_cast<int>(removed) - partition.start_bone < partition.num_bones) {
        --partition.num_bones;
      }
    }
  }

  out = std::move(next);
  report.changed = true;
  return report;
}

}

namespace fo4::hkx {
namespace {

using detail::elements_at;
using detail::Elements;
using detail::in_section;
using detail::local_target;
using detail::pointer_target;
using detail::read_string;
using detail::value_at;

constexpr std::size_t kInt16Size = 2;

HkxStatus read_track_map(const HkxSection& section, std::size_t field, std::size_t pointer_size,
                         std::vector<std::int16_t>& out) {
  Elements elements;
  if (const auto status = elements_at(section, field, pointer_size, kInt16Size, elements); status != HkxStatus::Ok) {
    return status;
  }
  out.clear();
  out.reserve(elements.count);
  for (std::size_t i = 0; i < elements.count; ++i) {
    out.push_back(value_at<std::int16_t>(section.data, elements.first + i * kInt16Size));
  }
  return HkxStatus::Ok;
}

HkxStatus decode_binding(const HkxPackfile& packfile, const HkxObjectView& object, const HkxClassLayout& layout,
                         HkxAnimationBinding& out) {
  if (!detail::holds_layout(object, layout)) return HkxStatus::Truncated;
  const HkxSection& section = packfile.sections[packfile.data_section];
  const auto name_at = find_member_offset(layout, "originalSkeletonName");
  const auto animation_at = find_member_offset(layout, "animation");
  const auto transforms_at = find_member_offset(layout, "transformTrackToBoneIndices");
  const auto floats_at = find_member_offset(layout, "floatTrackToFloatSlotIndices");
  const auto partitions_at = find_member_offset(layout, "partitionIndices");
  const auto blend_at = find_member_offset(layout, "blendHint");
  if (!name_at || !transforms_at || !floats_at || !partitions_at || !blend_at) return HkxStatus::UnsupportedLayout;

  const std::size_t name_field = object.offset + static_cast<std::size_t>(*name_at);
  if (!in_section(section, name_field, packfile.pointer_size)) return HkxStatus::FixupOutOfRange;
  if (const auto target = local_target(section, name_field)) {
    if (const auto status = read_string(section, *target, out.original_skeleton_name); status != HkxStatus::Ok) {
      return status;
    }
  }

  if (const auto animation_field = animation_at ? std::optional<std::size_t>(object.offset + *animation_at)
                                                : std::nullopt;
      animation_field && in_section(section, *animation_field, packfile.pointer_size)) {
    out.animation_offset = pointer_target(packfile, section, *animation_field);
  }

  const std::size_t blend_field = object.offset + static_cast<std::size_t>(*blend_at);
  if (!in_section(section, blend_field, 1)) return HkxStatus::FixupOutOfRange;
  out.blend_hint = value_at<std::int8_t>(section.data, blend_field);

  if (const auto status = read_track_map(section, object.offset + *transforms_at, packfile.pointer_size,
                                        out.transform_track_to_bone_indices);
      status != HkxStatus::Ok) {
    return status;
  }
  if (const auto status = read_track_map(section, object.offset + *floats_at, packfile.pointer_size,
                                        out.float_track_to_float_slot_indices);
      status != HkxStatus::Ok) {
    return status;
  }
  return read_track_map(section, object.offset + *partitions_at, packfile.pointer_size, out.partition_indices);
}

}

HkxStatus read_binding(const HkxPackfile& packfile, HkxAnimationBinding& out) {
  out = HkxAnimationBinding{};
  const HkxObjectView* binding = nullptr;
  for (const HkxObjectView& object : packfile.objects) {
    if (object.class_name != "hkaAnimationBinding") continue;

    if (binding != nullptr) return HkxStatus::UnsupportedLayout;
    binding = &object;
  }
  if (binding == nullptr) return HkxStatus::MissingObject;
  const HkxClassLayout* layout = find_layout(binding->class_name, binding->signature);
  if (layout == nullptr) return HkxStatus::UnsupportedLayout;
  return decode_binding(packfile, *binding, *layout, out);
}

}

namespace fo4::hkx {
namespace {

constexpr std::uintmax_t kMaxSkeletonFileBytes = 64ull * 1024 * 1024;
constexpr std::uintmax_t kMaxSiblingFileBytes = 16ull * 1024 * 1024;
constexpr std::size_t kMaxSiblingCandidates = 32;

struct Sibling {
  std::filesystem::path path;
  HkxSkeleton skeleton;
};

bool equal_ignore_case(const std::string& a, const char* b) {
  const std::string text = b;
  if (a.size() != text.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(text[i]))) return false;
  }
  return true;
}

std::optional<HkxSkeleton> read_skeleton_file(const std::filesystem::path& path, std::uintmax_t max_bytes) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec) || ec) return std::nullopt;
  const auto size = std::filesystem::file_size(path, ec);
  if (ec || size == 0 || size > max_bytes) return std::nullopt;
  std::ifstream in(path, std::ios::binary);
  if (!in) return std::nullopt;
  std::vector<std::byte> bytes(static_cast<std::size_t>(size));
  in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  if (static_cast<std::size_t>(in.gcount()) != bytes.size()) return std::nullopt;
  HkxPackfile packfile;
  if (read_packfile(bytes, packfile) != HkxStatus::Ok) return std::nullopt;
  HkxSkeleton skeleton;
  if (read_skeleton(packfile, skeleton) != HkxStatus::Ok) return std::nullopt;
  return skeleton;
}

std::vector<std::filesystem::path> hkx_files_in(const std::filesystem::path& folder) {
  std::vector<std::filesystem::path> files;
  std::error_code ec;
  for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code type_ec;
    if (!it->is_regular_file(type_ec) || type_ec) continue;
    const std::string extension = io::utf8(it->path().extension());
    if (equal_ignore_case(extension, ".hkx")) files.push_back(it->path());
  }
  std::sort(files.begin(), files.end(), [](const std::filesystem::path& a, const std::filesystem::path& b) {
    return io::utf8(a.filename()) < io::utf8(b.filename());
  });
  return files;
}

std::filesystem::path character_assets_of(const std::filesystem::path& animation_path) {
  std::error_code ec;
  std::filesystem::path dir = std::filesystem::absolute(animation_path, ec).parent_path();
  if (ec) return {};
  while (!dir.empty()) {
    if (equal_ignore_case(io::utf8(dir.filename()), "Animations")) {
      const std::filesystem::path assets = dir.parent_path() / "CharacterAssets";
      return std::filesystem::is_directory(assets, ec) && !ec ? assets : std::filesystem::path{};
    }
    const std::filesystem::path up = dir.parent_path();
    if (up == dir) break;
    dir = up;
  }
  return {};
}

bool stays_inside(const std::filesystem::path& file, const std::filesystem::path& base) {
  std::error_code ec;
  const std::filesystem::path real = std::filesystem::canonical(file, ec);
  if (ec) return false;
  const std::filesystem::path root = std::filesystem::canonical(base, ec);
  if (ec) return false;
  for (std::filesystem::path dir = real.parent_path();; dir = dir.parent_path()) {
    if (dir == root) return true;
    if (dir.empty() || dir == dir.parent_path()) return false;
  }
}

bool fits_binding(const HkxSkeleton& skeleton, const HkxAnimationBinding* binding) {
  if (binding == nullptr) return true;
  if (!binding->original_skeleton_name.empty() && !skeleton.name.empty() &&
      !equal_ignore_case(binding->original_skeleton_name, skeleton.name.c_str())) {
    return false;
  }
  for (const std::int16_t bone : binding->transform_track_to_bone_indices) {
    if (bone >= 0 && static_cast<std::size_t>(bone) >= skeleton.bone_names.size()) return false;
  }
  return true;
}

std::optional<Sibling> first_skeleton_in(const std::filesystem::path& folder, const std::filesystem::path& base,
                                         const std::filesystem::path& animation_path, const HkxAnimationBinding* binding,
                                         const HkxReadFilter& allowed) {
  std::size_t tried = 0;
  for (const auto& file : hkx_files_in(folder)) {
    std::error_code ec;
    if (std::filesystem::is_symlink(std::filesystem::symlink_status(file, ec)) || ec) continue;
    if (!stays_inside(file, base)) continue;
    std::error_code same_ec;
    if (std::filesystem::equivalent(file, animation_path, same_ec) && !same_ec) continue;
    if (++tried > kMaxSiblingCandidates) break;
    if (allowed && !allowed(file)) continue;
    auto skeleton = read_skeleton_file(file, kMaxSiblingFileBytes);
    if (skeleton && fits_binding(*skeleton, binding)) return Sibling{file, std::move(*skeleton)};
  }
  return std::nullopt;
}

std::optional<Sibling> find_sibling(const std::filesystem::path& animation_path, const HkxAnimationBinding* binding,
                                    const HkxReadFilter& allowed) {
  const std::filesystem::path assets = character_assets_of(animation_path);
  if (!assets.empty()) {
    if (auto found = first_skeleton_in(assets, assets.parent_path(), animation_path, binding, allowed)) return found;
  }
  std::error_code ec;
  const std::filesystem::path folder = std::filesystem::absolute(animation_path, ec).parent_path();
  if (ec || !std::filesystem::is_directory(folder, ec) || ec) return std::nullopt;
  return first_skeleton_in(folder, folder, animation_path, binding, allowed);
}

}

const char* hkx_track_name_source_name(HkxTrackNameSource source) {
  switch (source) {
    case HkxTrackNameSource::None: return "none";
    case HkxTrackNameSource::Explicit: return "explicit";
    case HkxTrackNameSource::Sibling: return "sibling";
    case HkxTrackNameSource::Embedded: return "embedded";
  }
  return "none";
}

std::string track_name(const HkxAnimationBinding& binding, const HkxSkeleton* skeleton, std::size_t track) {
  if (skeleton != nullptr && track < binding.transform_track_to_bone_indices.size()) {
    const std::int16_t bone = binding.transform_track_to_bone_indices[track];
    if (bone >= 0 && static_cast<std::size_t>(bone) < skeleton->bone_names.size()) {
      return skeleton->bone_names[static_cast<std::size_t>(bone)];
    }
  }
  return "track " + std::to_string(track);
}

std::optional<std::filesystem::path> find_sibling_skeleton(const std::filesystem::path& animation_path, const HkxAnimationBinding* binding,
                                                           const HkxReadFilter& allowed) {
  if (auto found = find_sibling(animation_path, binding, allowed)) return std::move(found->path);
  return std::nullopt;
}

namespace {

std::string slashed_path(std::string_view text) {
  std::string flat(text);
  std::replace(flat.begin(), flat.end(), '\\', '/');
  return flat;
}

bool has_suffix_folded(std::string_view text, std::string_view suffix) {
  if (text.size() < suffix.size()) return false;
  const std::string_view tail = text.substr(text.size() - suffix.size());
  for (std::size_t i = 0; i < suffix.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(tail[i])) != std::tolower(static_cast<unsigned char>(suffix[i]))) return false;
  }
  return true;
}

bool has_prefix_folded(std::string_view text, std::string_view prefix) {
  if (text.size() < prefix.size()) return false;
  for (std::size_t i = 0; i < prefix.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(text[i])) != std::tolower(static_cast<unsigned char>(prefix[i]))) return false;
  }
  return true;
}

std::string_view trim_spaces(std::string_view text) {
  const auto blank = [](char ch) { return std::isspace(static_cast<unsigned char>(ch)) != 0; };
  while (!text.empty() && blank(text.front())) text.remove_prefix(1);
  while (!text.empty() && blank(text.back())) text.remove_suffix(1);
  return text;
}

}

bool is_skeleton_entry(std::string_view entry_name) {
  const std::string flat = slashed_path(trim_spaces(entry_name));
  if (!has_suffix_folded(flat, ".hkx")) return false;
  const std::size_t slash = flat.rfind('/');
  const std::string_view name = slash == std::string::npos ? std::string_view(flat) : std::string_view(flat).substr(slash + 1);
  if (has_prefix_folded(name, "skeleton")) return true;
  std::size_t begin = 0;
  while (begin < flat.size()) {
    const std::size_t end = flat.find('/', begin);
    if (end == std::string::npos) break;
    const std::string_view part = std::string_view(flat).substr(begin, end - begin);
    if (part.size() == 15 && has_prefix_folded(part, "CharacterAssets")) return true;
    begin = end + 1;
  }
  return false;
}

std::optional<std::string> skeleton_entry_name(std::string_view animation_entry, std::span<const std::string> entry_names) {
  if (trim_spaces(animation_entry).empty()) return std::nullopt;
  const std::string flat = slashed_path(animation_entry);
  const std::size_t animations = flat.rfind("/Animations/");
  if (animations == std::string::npos) return std::nullopt;
  const std::string assets = flat.substr(0, animations) + "/CharacterAssets/";
  for (const std::string& entry : entry_names) {
    if (has_prefix_folded(slashed_path(entry), assets) && is_skeleton_entry(entry)) return entry;
  }
  return std::nullopt;
}

bool is_safe_virtual_path(std::string_view virtual_path) {
  if (trim_spaces(virtual_path).empty()) return false;
  const std::string flat = slashed_path(virtual_path);
  if (flat.find(':') != std::string::npos || flat.front() == '/') return false;
  std::size_t begin = 0;
  while (true) {
    const std::size_t end = flat.find('/', begin);
    if (std::string_view(flat).substr(begin, end == std::string::npos ? std::string::npos : end - begin) == "..") return false;
    if (end == std::string::npos) break;
    begin = end + 1;
  }
  return has_suffix_folded(flat, ".hkx") || has_suffix_folded(flat, ".hkt");
}

std::optional<std::string> packed_animation_key(const std::optional<std::string>& data_relative, std::string_view hint) {
  if (!is_safe_virtual_path(hint)) return data_relative;
  std::string key = slashed_path(hint);
  key.erase(0, key.find_first_not_of('/'));
  return key;
}

HkxTrackNames name_tracks(const std::filesystem::path& animation_path, const HkxPackfile& animation, const HkxAnimationBinding& binding,
                          std::size_t track_count, const std::filesystem::path& explicit_skeleton,
                          const HkxReadFilter& allowed) {
  HkxTrackNames out;
  std::optional<HkxSkeleton> skeleton;
  if (!explicit_skeleton.empty()) {
    skeleton = read_skeleton_file(explicit_skeleton, kMaxSkeletonFileBytes);
    if (skeleton) {
      out.source = HkxTrackNameSource::Explicit;
      out.skeleton = explicit_skeleton;
    }
  }
  if (!skeleton) {
    if (auto sibling = find_sibling(animation_path, &binding, allowed)) {
      skeleton = std::move(sibling->skeleton);
      out.source = HkxTrackNameSource::Sibling;
      out.skeleton = std::move(sibling->path);
    }
  }
  if (!skeleton) {
    HkxSkeleton embedded;
    if (read_skeleton(animation, embedded) == HkxStatus::Ok) {
      skeleton = std::move(embedded);
      out.source = HkxTrackNameSource::Embedded;
    }
  }
  out.names.reserve(track_count);
  for (std::size_t track = 0; track < track_count; ++track) {
    out.names.push_back(track_name(binding, skeleton ? &*skeleton : nullptr, track));
  }
  return out;
}

}
