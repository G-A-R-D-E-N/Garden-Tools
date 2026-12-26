#include "fo4/hkx/skeleton.hpp"
#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/layout.hpp"
#include "fo4/hkx/physics.hpp"
#include "../animation/animation_internal.hpp"
#include "../hkx_read_internal.hpp"
#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include "fo4/hkx/animation_index.hpp"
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

namespace {

struct Rig {
  std::size_t offset;
  HkxSkeleton skeleton;
};

HkxStatus collect_rigs(const HkxPackfile& packfile, std::vector<Rig>& rigs, std::size_t& most) {
  for (const HkxObjectView& object : packfile.objects) {
    if (object.class_name != "hkaSkeleton") continue;
    HkxSkeleton candidate;
    if (const auto status = decode_skeleton(packfile, object, candidate); status != HkxStatus::Ok) return status;
    if (candidate.bone_names.empty()) continue;
    most = std::max(most, candidate.bone_names.size());
    rigs.push_back({object.offset, std::move(candidate)});
  }
  return rigs.empty() ? HkxStatus::MissingObject : HkxStatus::Ok;
}

HkxStatus pick_bound_rig(std::vector<Rig>& rigs, const std::string& name, HkxSkeleton& out) {
  HkxSkeleton* named = nullptr;
  for (Rig& rig : rigs) {
    if (rig.skeleton.name != name) continue;
    if (named != nullptr) return HkxStatus::UnsupportedLayout;
    named = &rig.skeleton;
  }
  if (named == nullptr) return HkxStatus::UnsupportedLayout;
  out = std::move(*named);
  return HkxStatus::Ok;
}

HkxStatus ragdoll_skeleton_offset(const HkxPackfile& packfile, std::optional<std::size_t>& ragdoll) {
  const auto& section = packfile.sections[packfile.data_section];
  for (const auto& object : packfile.objects) {
    if (object.class_name != kPhysicsRagdollClass) continue;
    const auto* layout = find_layout(object.class_name, object.signature);
    if (ragdoll || !layout) return HkxStatus::UnsupportedLayout;
    const auto field = detail::member_field(section, *layout, object, "skeleton");
    if (!field) return HkxStatus::UnsupportedLayout;
    ragdoll = detail::pointer_target(packfile, section, *field);
    if (!ragdoll) return HkxStatus::UnsupportedLayout;
  }
  return HkxStatus::Ok;
}

}

HkxStatus read_skeleton(const HkxPackfile& packfile, HkxSkeleton& out) {
  out = HkxSkeleton{};
  std::vector<Rig> rigs;
  std::size_t most = 0;
  if (const auto status = collect_rigs(packfile, rigs, most); status != HkxStatus::Ok) return status;

  HkxAnimationBinding binding;
  const HkxStatus bound = read_binding(packfile, binding);
  if (bound != HkxStatus::Ok && bound != HkxStatus::MissingObject) return bound;
  if (bound == HkxStatus::Ok && !binding.original_skeleton_name.empty()) {
    return pick_bound_rig(rigs, binding.original_skeleton_name, out);
  }

  std::erase_if(rigs, [most](const Rig& rig) { return rig.skeleton.bone_names.size() != most; });
  if (rigs.size() == 2) {
    std::optional<std::size_t> ragdoll;
    if (const auto status = ragdoll_skeleton_offset(packfile, ragdoll); status != HkxStatus::Ok) return status;
    std::erase_if(rigs, [ragdoll](const Rig& rig) { return rig.offset == ragdoll; });
  }
  if (rigs.size() != 1) return HkxStatus::UnsupportedLayout;
  out = std::move(rigs.front().skeleton);
  return HkxStatus::Ok;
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
  return read_binding(packfile, static_cast<std::size_t>(binding - packfile.objects.data()), out);
}

HkxStatus read_binding(const HkxPackfile& packfile, std::size_t object_index, HkxAnimationBinding& out) {
  out = HkxAnimationBinding{};
  if (object_index >= packfile.objects.size() || packfile.objects[object_index].class_name != "hkaAnimationBinding") {
    return HkxStatus::MissingObject;
  }
  const HkxObjectView& binding = packfile.objects[object_index];
  const HkxClassLayout* layout = find_layout(binding.class_name, binding.signature);
  if (layout == nullptr) return HkxStatus::UnsupportedLayout;
  const HkxStatus status = decode_binding(packfile, binding, *layout, out);
  if (status != HkxStatus::Ok) out = HkxAnimationBinding{};
  return status;
}

}

namespace fo4::hkx {
namespace {

using detail::equal_ignore_case;

constexpr std::uintmax_t kMaxSkeletonFileBytes = 64ull * 1024 * 1024;
constexpr std::uintmax_t kMaxSiblingFileBytes = 16ull * 1024 * 1024;
constexpr std::size_t kMaxSiblingCandidates = 32;

struct Sibling {
  std::filesystem::path path;
  HkxSkeleton skeleton;
};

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
  if (detail::binding_names_other_skeleton(skeleton.name, binding->original_skeleton_name))
    return false;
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
