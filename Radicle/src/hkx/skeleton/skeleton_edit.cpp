#include "fo4/hkx/skeleton.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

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

  while (at >= 0 && static_cast<std::size_t>(at) < parents.size() && steps <= parents.size()) {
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
    while (at >= 0 && static_cast<std::size_t>(at) < parents.size() && steps <= parents.size()) {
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
  std::vector<std::int16_t> parents(skeleton.bone_names.size(), static_cast<std::int16_t>(-1));
  std::copy_n(skeleton.parent_indices.begin(), std::min(skeleton.parent_indices.size(), parents.size()), parents.begin());
  refresh_depth_and_children(document, parents);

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
  if (std::any_of(parents.begin(), parents.end(),
                  [&](std::int16_t parent) { return parent >= 0 && static_cast<std::size_t>(parent) >= parents.size(); })) {
    document.diagnostics.push_back("a parent index points past the last bone");
  }
  if (!skeleton.reference_pose.empty() && skeleton.reference_pose.size() != skeleton.bone_names.size()) {
    document.diagnostics.push_back("reference pose count does not match the bone count");
  }
  return document;
}

namespace {

std::string rename_bone(HkxSkeleton& next, const HkxSkeletonEdit& edit) {
  const std::string trimmed = edit.name;
  if (trimmed.empty()) {
    return "a bone name cannot be empty";
  }
  if (std::any_of(trimmed.begin(), trimmed.end(), is_control)) {
    return "a bone name cannot hold control characters";
  }
  if (trimmed.size() > kMaxBoneName) {
    return "a bone name cannot be longer than 255 bytes";
  }
  for (std::size_t index = 0; index < next.bone_names.size(); ++index) {
    if (index != edit.bone && lower_of(next.bone_names[index]) == lower_of(trimmed)) {
      return "another bone is already named " + trimmed;
    }
  }
  next.bone_names[edit.bone] = trimmed;
  return {};
}

std::string reparent_bone(HkxSkeleton& next, const HkxSkeletonEdit& edit) {
  if (next.parent_indices.size() != next.bone_names.size()) {
    return "this skeleton does not hold one parent index per bone";
  }
  if (std::any_of(next.parent_indices.begin(), next.parent_indices.end(), [&](std::int16_t parent) {
        return parent >= 0 && static_cast<std::size_t>(parent) >= next.parent_indices.size();
      })) {
    return "a parent index in this skeleton points past the last bone";
  }
  if (edit.parent < -1 || (edit.parent >= 0 && static_cast<std::size_t>(edit.parent) >= next.parent_indices.size())) {
    return "parent index is out of range for this skeleton";
  }
  if (edit.parent >= 0 && static_cast<std::size_t>(edit.parent) == edit.bone) {
    return "a bone cannot parent itself";
  }
  if (edit.parent >= 0 && is_descendant(next.parent_indices, edit.bone, static_cast<std::size_t>(edit.parent))) {
    return "the chosen parent is a child of this bone";
  }

  if (edit.parent > 0 && static_cast<std::size_t>(edit.parent) > edit.bone) {
    return "a parent must come before its child in the bone order";
  }
  next.parent_indices[edit.bone] = edit.parent;
  return {};
}

std::string set_bone_pose(HkxSkeleton& next, const HkxSkeletonEdit& edit) {
  if (next.reference_pose.size() != next.bone_names.size()) {
    return "this skeleton does not hold one reference pose per bone";
  }
  const auto finite = [](float value) { return std::isfinite(value); };
  if (!std::all_of(edit.pose.translation.begin(), edit.pose.translation.end(), finite) ||
      !std::all_of(edit.pose.rotation.begin(), edit.pose.rotation.end(), finite) ||
      !std::all_of(edit.pose.scale.begin(), edit.pose.scale.end(), finite)) {
    return "a reference pose value must be a finite number";
  }
  double squared = 0.0;
  for (const float lane : edit.pose.rotation) squared += static_cast<double>(lane) * lane;
  const double length = std::sqrt(squared);

  const bool resent = edit.pose.rotation == next.reference_pose[edit.bone].rotation;
  if (length == 0.0 || (std::abs(length - 1.0) > kUnitRotationTolerance && !resent)) {
    return "a reference pose rotation must be a unit quaternion";
  }
  next.reference_pose[edit.bone] = edit.pose;
  return {};
}

std::string set_bone_lock(HkxSkeleton& next, const HkxSkeletonEdit& edit) {
  if (next.lock_translation.size() != next.bone_names.size()) {
    return "this skeleton does not hold one translation lock per bone";
  }
  next.lock_translation[edit.bone] = edit.locked;
  return {};
}

void erase_bone_parent(std::vector<std::int16_t>& parents, std::size_t removed) {
  parents.erase(parents.begin() + static_cast<std::ptrdiff_t>(removed));
  for (std::int16_t& parent : parents) {
    if (parent >= 0 && static_cast<std::size_t>(parent) > removed) parent = static_cast<std::int16_t>(parent - 1);
  }
}

void erase_bone_frames(std::vector<HkxSkeletonLocalFrame>& frames, std::size_t removed) {
  std::erase_if(frames, [removed](const HkxSkeletonLocalFrame& frame) {
    return frame.bone_index >= 0 && static_cast<std::size_t>(frame.bone_index) == removed;
  });
  for (auto& frame : frames) {
    if (frame.bone_index >= 0 && static_cast<std::size_t>(frame.bone_index) > removed) --frame.bone_index;
  }
}

void erase_bone_partitions(std::vector<HkxSkeletonPartition>& partitions, std::size_t removed) {
  for (auto& partition : partitions) {
    if (partition.start_bone < 0) continue;
    const auto start = static_cast<std::size_t>(partition.start_bone);
    if (start > removed) {
      --partition.start_bone;
    } else if (partition.num_bones > 0 && removed - start < static_cast<std::size_t>(partition.num_bones)) {
      --partition.num_bones;
    }
  }
}

std::string remove_bone(HkxSkeleton& next, const HkxSkeletonEdit& edit) {
  const std::size_t removed = edit.bone;
  if (!next.parent_indices.empty()) {
    if (next.parent_indices.size() != next.bone_names.size()) {
      return "this skeleton does not hold one parent index per bone";
    }
    const auto child = std::find_if(next.parent_indices.begin(), next.parent_indices.end(),
                                    [&](std::int16_t parent) { return parent >= 0 && static_cast<std::size_t>(parent) == removed; });
    if (child != next.parent_indices.end()) {
      return "remove the children of this bone first";
    }
    erase_bone_parent(next.parent_indices, removed);
  }
  next.bone_names.erase(next.bone_names.begin() + static_cast<std::ptrdiff_t>(removed));
  if (removed < next.lock_translation.size()) {
    next.lock_translation.erase(next.lock_translation.begin() + static_cast<std::ptrdiff_t>(removed));
  }
  if (removed < next.reference_pose.size()) {
    next.reference_pose.erase(next.reference_pose.begin() + static_cast<std::ptrdiff_t>(removed));
  }
  erase_bone_frames(next.local_frames, removed);
  erase_bone_partitions(next.partitions, removed);
  return {};
}

std::string edit_bone(HkxSkeleton& next, const HkxSkeletonEdit& edit) {
  switch (edit.kind) {
    case HkxSkeletonEditKind::Rename:
      return rename_bone(next, edit);
    case HkxSkeletonEditKind::Reparent:
      return reparent_bone(next, edit);
    case HkxSkeletonEditKind::SetPose:
      return set_bone_pose(next, edit);
    case HkxSkeletonEditKind::SetLock:
      return set_bone_lock(next, edit);
    case HkxSkeletonEditKind::Remove:
      return remove_bone(next, edit);
  }
  return "unknown skeleton edit kind";
}

}

HkxSkeletonEditReport apply_skeleton_edit(const HkxSkeleton& skeleton, const HkxSkeletonEdit& edit,
                                          HkxSkeleton& out) {
  HkxSkeletonEditReport report;
  if (edit.bone >= skeleton.bone_names.size()) {
    report.refusal = "bone index is out of range for this skeleton";
    return report;
  }
  HkxSkeleton next = skeleton;
  report.refusal = edit_bone(next, edit);
  if (!report.refusal.empty()) return report;
  out = std::move(next);
  report.changed = true;
  return report;
}

}
