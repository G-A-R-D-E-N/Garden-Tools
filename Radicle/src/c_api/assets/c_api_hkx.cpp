#include "fo4/c_api_hkx.h"
#include "fo4/c_api_sound.h"

#include "../core/c_api_env_internal.hpp"
#include "c_api_hkx_internal.hpp"

#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/packfile.hpp"
#include "fo4/hkx/character_workspace.hpp"
#include "fo4/hkx/skeleton.hpp"
#include "fo4/audio/sound_container.hpp"
#include "fo4/audio/lip_file.hpp"

#include <cstdio>

// --- c_api_hkx.cpp ---
struct radicle_hkx_project_chain {
  fo4::hkx::HkxProjectChain value;
};

namespace {

using namespace radicle_c_detail;
using fo4::hkx::HkxStatus;

constexpr CopyMessages k_string{"out_bytes and out_size are required", "failed to allocate an HKX string"};
constexpr CopyMessages k_values{"out_values and out_count are required", "failed to allocate HKX values"};

using radicle_hkx_detail::need;

template <size_t N>
std::vector<float> flatten(const std::vector<std::array<float, N>>& frames) {
  std::vector<float> values;
  values.reserve(frames.size() * N);
  for (const auto& frame : frames) values.insert(values.end(), frame.begin(), frame.end());
  return values;
}

template <typename Container>
const typename Container::value_type* pick(const Container& items,
                                           size_t index,
                                           const char* message,
                                           radicle_status& status) {
  if (index < items.size()) return &items[index];
  status = fail(RADICLE_STATUS_INVALID_ARGUMENT, message);
  return nullptr;
}

const fo4::hkx::HkxAnimationTrack* find_track(const radicle_hkx* hkx, size_t track, radicle_status& status) {
  const auto* animation = need(hkx, &radicle_hkx::animation, "animation", status);
  return animation ? pick(animation->tracks, track, "track index is out of range", status) : nullptr;
}

const fo4::hkx::HkxAnnotationTrack* find_annotation_track(const radicle_hkx* hkx,
                                                          size_t track,
                                                          radicle_status& status) {
  const auto* animation = need(hkx, &radicle_hkx::animation, "animation", status);
  return animation ? pick(animation->annotation_tracks, track, "annotation track index is out of range", status)
                   : nullptr;
}

const fo4::hkx::HkxAnimationAnnotation* find_annotation(const radicle_hkx* hkx,
                                                        size_t track,
                                                        size_t index,
                                                        radicle_status& status) {
  const auto* annotations = find_annotation_track(hkx, track, status);
  return annotations ? pick(annotations->annotations, index, "annotation index is out of range", status) : nullptr;
}

const fo4::hkx::HkxSkeleton* find_bone(const radicle_hkx* hkx, size_t index, radicle_status& status) {
  const auto* skeleton = need(hkx, &radicle_hkx::skeleton, "skeleton", status);
  return skeleton && pick(skeleton->bone_names, index, "bone index is out of range", status) ? skeleton : nullptr;
}

radicle_status chain_link_info(const radicle_hkx_project_chain* chain,
                               const std::vector<fo4::hkx::HkxChainLink> fo4::hkx::HkxProjectChain::*member,
                               size_t index,
                               const char* message,
                               radicle_hkx_chain_link_info* out_info) {
  clear_error();
  if (!chain) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "chain is required");
  if (!out_info) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info is required");
  radicle_status status = RADICLE_STATUS_OK;
  const auto* link = pick(chain->value.*member, index, message, status);
  if (!link) return status;
  radicle_hkx_chain_link_info info{};
  info.exists = link->exists ? 1 : 0;
  info.blocked = link->blocked ? 1 : 0;
  *out_info = info;
  return RADICLE_STATUS_OK;
}

radicle_status chain_link_text(const radicle_hkx_project_chain* chain,
                               const std::vector<fo4::hkx::HkxChainLink> fo4::hkx::HkxProjectChain::*member,
                               size_t index,
                               int32_t which,
                               const char* message,
                               uint8_t** out_bytes,
                               size_t* out_size) {
  clear_error();
  if (!chain) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "chain is required");
  radicle_status status = RADICLE_STATUS_OK;
  const auto* link = pick(chain->value.*member, index, message, status);
  if (!link) return status;
  switch (which) {
    case 0: return copy_out_bytes(link->role, out_bytes, out_size, k_string);
    case 1: return copy_out_bytes(link->declared, out_bytes, out_size, k_string);
    case 2: return copy_out_bytes(link->resolved, out_bytes, out_size, k_string);
    case 3: return copy_out_bytes(link->source, out_bytes, out_size, k_string);
    case 4: return copy_out_bytes(link->note, out_bytes, out_size, k_string);
    default: return fail(RADICLE_STATUS_INVALID_ARGUMENT, "which must be 0 to 4");
  }
}

template <typename Slot, typename Fn>
radicle_status hkx_with(const radicle_hkx* hkx, Slot radicle_hkx::*slot, const char* label, Fn&& fn) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* section = need(hkx, slot, label, status);
  if (!section) return status;
  return fn(*section);
}

template <typename Slot, typename Fn>
radicle_status hkx_count(const radicle_hkx* hkx, Slot radicle_hkx::*slot, const char* label, size_t* out_count, Fn&& fn) {
  return hkx_with(hkx, slot, label, [&](const auto& section) {
    if (!out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_count is required");
    *out_count = fn(section);
    return RADICLE_STATUS_OK;
  });
}

template <typename Slot, typename Fn>
radicle_status hkx_str(const radicle_hkx* hkx,
                       Slot radicle_hkx::*slot,
                       const char* label,
                       uint8_t** out_bytes,
                       size_t* out_size,
                       Fn&& fn) {
  return hkx_with(hkx, slot, label, [&](const auto& section) {
    return copy_out_bytes(fn(section), out_bytes, out_size, k_string);
  });
}

template <typename Slot, typename T, typename Fn>
radicle_status hkx_vals(const radicle_hkx* hkx,
                        Slot radicle_hkx::*slot,
                        const char* label,
                        T** out_values,
                        size_t* out_count,
                        Fn&& fn) {
  return hkx_with(hkx, slot, label, [&](const auto& section) {
    return copy_out(fn(section), out_values, out_count, k_values);
  });
}

template <typename Fn>
radicle_status hkx_bone(const radicle_hkx* hkx, size_t index, Fn&& fn) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* skeleton = find_bone(hkx, index, status);
  if (!skeleton) return status;
  return fn(*skeleton);
}

template <typename Member>
radicle_status hkx_track_flat(const radicle_hkx* hkx,
                              size_t track,
                              float** out_values,
                              size_t* out_count,
                              const char* what,
                              Member member) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* found = find_track(hkx, track, status);
  if (!found) return status;
  return guard_exceptions(what, [&] {
    return copy_out(flatten(found->*member), out_values, out_count, k_values);
  });
}

template <typename Member>
radicle_status chain_count(const radicle_hkx_project_chain* chain, size_t* out_count, Member member) {
  clear_error();
  if (!chain || !out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "chain and out_count are required");
  return guard_exceptions("unknown exception while reading chain count", [&] {
    *out_count = (chain->value.*member).size();
    return RADICLE_STATUS_OK;
  });
}

template <typename Member>
radicle_status chain_item_str(const radicle_hkx_project_chain* chain,
                              size_t index,
                              Member member,
                              const char* message,
                              uint8_t** out_bytes,
                              size_t* out_size) {
  clear_error();
  if (!chain) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "chain is required");
  radicle_status status = RADICLE_STATUS_OK;
  const auto* item = pick(chain->value.*member, index, message, status);
  if (!item) return status;
  return copy_out_bytes(*item, out_bytes, out_size, k_string);
}

}  // namespace

extern "C" {

radicle_status radicle_hkx_terrain_collision_read(const uint8_t* bytes,  size_t size,  float** out_heights, 
    size_t* out_height_count,  uint32_t** out_materials,  size_t* out_material_count) {
  clear_error();
  radicle_c_detail::zero_outs(out_heights, out_height_count, out_materials, out_material_count);
  if (!bytes || size == 0 || !out_heights || !out_height_count || !out_materials || !out_material_count) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and the four outputs are required");
  }
  return guard_exceptions("unknown exception while reading terrain collision", [&] {
    const auto terrain =
        fo4::hkx::read_terrain_collision(radicle_c_detail::as_bytes(bytes, size));
    constexpr CopyMessages messages{"the outputs are required", "failed to allocate terrain collision"};
    const auto status = copy_out(terrain.materials, out_materials, out_material_count, messages);
    if (status != RADICLE_STATUS_OK) return status;
    const auto heights = copy_out(terrain.heights, out_heights, out_height_count, messages);
    if (heights != RADICLE_STATUS_OK) {
      std::free(*out_materials);
      radicle_c_detail::zero_outs(out_materials, out_material_count);
    }
    return heights;
  });
}

radicle_status radicle_hkx_read(const uint8_t* bytes, size_t size, radicle_hkx** out_hkx) {
  clear_error();
  if (out_hkx) *out_hkx = nullptr;
  if (!bytes || size == 0 || !out_hkx) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and out_hkx are required");
  return guard_exceptions("unknown exception while reading an HKX packfile", [&] {
    fo4::hkx::HkxPackfile packfile;
    const auto status =
        fo4::hkx::read_packfile(radicle_c_detail::as_bytes(bytes, size), packfile);
    if (status != HkxStatus::Ok) {
      char message[96];
      std::snprintf(message, sizeof message, "the packfile could not be read, HkxStatus %d", static_cast<int>(status));
      return fail(RADICLE_STATUS_PARSE_ERROR, message);
    }
    auto handle = std::make_unique<radicle_hkx>();
    handle->skeleton.status = fo4::hkx::read_skeleton(packfile, handle->skeleton.value);
    handle->animation.status = fo4::hkx::read_animation(packfile, handle->animation.value);
    handle->binding.status = fo4::hkx::read_binding(packfile, handle->binding.value);
    handle->motion.status = fo4::hkx::read_extracted_motion(packfile, handle->motion.value);
    handle->clips.status = fo4::hkx::read_behavior_clips(packfile, handle->clips.value);
    handle->graph.status = fo4::hkx::read_behavior_model(packfile, handle->graph.value);
    handle->behavior_detail.status =
        handle->graph.status != HkxStatus::Ok
            ? handle->graph.status
            : fo4::hkx::read_behavior_detail(packfile, handle->graph.value, handle->behavior_detail.value);
    handle->project_characters.status = fo4::hkx::read_project_characters(packfile, handle->project_characters.value);
    handle->character_links.status = fo4::hkx::read_character_links(packfile, handle->character_links.value);
    handle->ik.status = fo4::hkx::read_ik_model(packfile, handle->ik.value);
    *out_hkx = handle.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_hkx_destroy(radicle_hkx* hkx) {
  clear_error();
  delete hkx;
}

radicle_status radicle_hkx_skeleton_name(const radicle_hkx* hkx, uint8_t** out_bytes, size_t* out_size) {
  return hkx_str(hkx, &radicle_hkx::skeleton, "skeleton", out_bytes, out_size, [](const auto& s) {
    return std::string_view(s.name);
  });
}

radicle_status radicle_hkx_skeleton_bone_count(const radicle_hkx* hkx, size_t* out_count) {
  return hkx_count(hkx, &radicle_hkx::skeleton, "skeleton", out_count, [](const auto& s) {
    return s.bone_names.size();
  });
}

radicle_status radicle_hkx_skeleton_bone_name(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes, size_t* out_size) {
  return hkx_bone(hkx, index, [&](const auto& s) {
    return copy_out_bytes(s.bone_names[index], out_bytes, out_size, k_string);
  });
}

radicle_status radicle_hkx_skeleton_bone_parent(const radicle_hkx* hkx, size_t index, int16_t* out_parent) {
  return hkx_bone(hkx, index, [&](const auto& s) {
    if (!out_parent) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_parent is required");
    *out_parent = s.parent_indices[index];
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_hkx_skeleton_bone_pose(const radicle_hkx* hkx, size_t index, radicle_hkx_qs_transform* out_pose) {
  return hkx_bone(hkx, index, [&](const auto& s) {
    if (!out_pose) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_pose is required");
    const auto& pose = s.reference_pose[index];
    std::memcpy(out_pose->translation, pose.translation.data(), sizeof out_pose->translation);
    std::memcpy(out_pose->rotation, pose.rotation.data(), sizeof out_pose->rotation);
    std::memcpy(out_pose->scale, pose.scale.data(), sizeof out_pose->scale);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_hkx_skeleton_bone_lock_translation(const radicle_hkx* hkx, size_t index, int32_t* out_locked) {
  return hkx_bone(hkx, index, [&](const auto& s) {
    if (!out_locked) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_locked is required");
    *out_locked = s.lock_translation[index] ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_hkx_skeleton_reference_floats(const radicle_hkx* hkx, float** out_values, size_t* out_count) {
  return hkx_vals(hkx, &radicle_hkx::skeleton, "skeleton", out_values, out_count, [](const auto& s) -> const auto& {
    return s.reference_floats;
  });
}

radicle_status radicle_hkx_skeleton_float_slot_count(const radicle_hkx* hkx, size_t* out_count) {
  return hkx_count(hkx, &radicle_hkx::skeleton, "skeleton", out_count, [](const auto& s) {
    return s.float_slots.size();
  });
}

radicle_status radicle_hkx_skeleton_float_slot(const radicle_hkx* hkx, size_t index, int32_t* out_named,
                                               uint8_t** out_bytes, size_t* out_size) {
  return hkx_with(hkx, &radicle_hkx::skeleton, "skeleton", [&](const auto& s) {
    radicle_status status = RADICLE_STATUS_OK;
    const auto* slot = pick(s.float_slots, index, "float slot index is out of range", status);
    if (!slot) return status;
    if (!all_present(out_named, out_bytes, out_size)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_named, out_bytes and out_size are required");
    }
    *out_named = slot->named ? 1 : 0;
    if (!slot->named) {
      zero_outs(out_bytes, out_size);
      return RADICLE_STATUS_OK;
    }
    return copy_out_bytes(slot->name, out_bytes, out_size, k_string);
  });
}

radicle_status radicle_hkx_skeleton_local_frame_count(const radicle_hkx* hkx, size_t* out_count) {
  return hkx_count(hkx, &radicle_hkx::skeleton, "skeleton", out_count, [](const auto& s) {
    return s.local_frames.size();
  });
}

radicle_status radicle_hkx_skeleton_local_frame(const radicle_hkx* hkx, size_t index, int16_t* out_bone_index,
                                                int32_t* out_has_frame) {
  return hkx_with(hkx, &radicle_hkx::skeleton, "skeleton", [&](const auto& s) {
    radicle_status status = RADICLE_STATUS_OK;
    const auto* frame = pick(s.local_frames, index, "local frame index is out of range", status);
    if (!frame) return status;
    if (!all_present(out_bone_index, out_has_frame)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_bone_index and out_has_frame are required");
    }
    *out_bone_index = frame->bone_index;
    *out_has_frame = frame->has_frame ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_hkx_skeleton_partition_count(const radicle_hkx* hkx, size_t* out_count) {
  return hkx_count(hkx, &radicle_hkx::skeleton, "skeleton", out_count, [](const auto& s) {
    return s.partitions.size();
  });
}

radicle_status radicle_hkx_skeleton_partition(const radicle_hkx* hkx, size_t index, int32_t* out_named,
                                              uint8_t** out_bytes, size_t* out_size, int16_t* out_start_bone_index,
                                              int16_t* out_bone_count) {
  return hkx_with(hkx, &radicle_hkx::skeleton, "skeleton", [&](const auto& s) {
    radicle_status status = RADICLE_STATUS_OK;
    const auto* partition = pick(s.partitions, index, "partition index is out of range", status);
    if (!partition) return status;
    if (!all_present(out_named, out_bytes, out_size, out_start_bone_index, out_bone_count)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "out_named, out_bytes, out_size, out_start_bone_index and out_bone_count are required");
    }
    *out_named = partition->named ? 1 : 0;
    *out_start_bone_index = partition->start_bone;
    *out_bone_count = partition->num_bones;
    if (!partition->named) {
      zero_outs(out_bytes, out_size);
      return RADICLE_STATUS_OK;
    }
    return copy_out_bytes(partition->name, out_bytes, out_size, k_string);
  });
}

radicle_status radicle_hkx_read_animation_header(const radicle_hkx* hkx, radicle_hkx_animation_header* out_header) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* animation = need(hkx, &radicle_hkx::animation, "animation", status);
  if (!animation) return status;
  if (!out_header) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_header is required");
  radicle_hkx_animation_header out{};
  out.kind = static_cast<int32_t>(animation->kind);
  out.type = animation->type;
  out.duration = animation->duration;
  out.frame_count = animation->frame_count;
  out.frame_duration = animation->frame_duration;
  out.float_track_count = animation->float_track_count;
  out.block_count = animation->blocks.count;
  out.block_max_frames_per_block = animation->blocks.max_frames_per_block;
  out.block_duration = animation->blocks.block_duration;
  out.track_count = animation->tracks.size();
  out.annotation_track_count = animation->annotation_tracks.size();
  *out_header = out;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_hkx_animation_class_name(const radicle_hkx* hkx, uint8_t** out_bytes, size_t* out_size) {
  return hkx_str(hkx, &radicle_hkx::animation, "animation", out_bytes, out_size, [](const auto& a) {
    return std::string_view(a.class_name);
  });
}

radicle_status radicle_hkx_animation_track_translations(const radicle_hkx* hkx, size_t track, float** out_values,
                                                      size_t* out_count) {
  return hkx_track_flat(hkx, track, out_values, out_count, "unknown exception while copying HKX translations",
                        &fo4::hkx::HkxAnimationTrack::translations);
}

radicle_status radicle_hkx_animation_track_rotations(const radicle_hkx* hkx, size_t track, float** out_values,
                                                   size_t* out_count) {
  return hkx_track_flat(hkx, track, out_values, out_count, "unknown exception while copying HKX rotations",
                        &fo4::hkx::HkxAnimationTrack::rotations);
}

radicle_status radicle_hkx_animation_track_scales(const radicle_hkx* hkx, size_t track, float** out_values,
                                                size_t* out_count) {
  return hkx_track_flat(hkx, track, out_values, out_count, "unknown exception while copying HKX scales",
                        &fo4::hkx::HkxAnimationTrack::scales);
}

radicle_status radicle_hkx_animation_track_flags(const radicle_hkx* hkx,  size_t track, 
    radicle_hkx_track_flags* out_flags) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* found = find_track(hkx, track, status);
  if (!found) return status;
  if (!out_flags) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_flags is required");
  radicle_hkx_track_flags out{};
  for (size_t axis = 0; axis < 3; ++axis) {
    out.translation_animated[axis] = found->translation_animated[axis] ? 1 : 0;
    out.scale_animated[axis] = found->scale_animated[axis] ? 1 : 0;
  }
  out.rotation_animated = found->rotation_animated ? 1 : 0;
  *out_flags = out;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_hkx_animation_annotation_track_name(const radicle_hkx* hkx,  size_t track,  uint8_t** out_bytes, 
    size_t* out_size) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* found = find_annotation_track(hkx, track, status);
  if (!found) return status;
  return radicle_c_detail::copy_out_bytes(found->name, out_bytes, out_size, k_string);
}

radicle_status radicle_hkx_animation_annotation_count(const radicle_hkx* hkx, size_t track, size_t* out_count) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* found = find_annotation_track(hkx, track, status);
  if (!found) return status;
  if (!out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_count is required");
  *out_count = found->annotations.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_hkx_animation_annotation_time(const radicle_hkx* hkx,  size_t track,  size_t index, 
    float* out_time) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* found = find_annotation(hkx, track, index, status);
  if (!found) return status;
  if (!out_time) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_time is required");
  *out_time = found->time;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_hkx_animation_annotation_text(const radicle_hkx* hkx,  size_t track,  size_t index, 
    uint8_t** out_bytes,  size_t* out_size) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* found = find_annotation(hkx, track, index, status);
  if (!found) return status;
  return radicle_c_detail::copy_out_bytes(found->text, out_bytes, out_size, k_string);
}

radicle_status radicle_hkx_animation_float_tracks(const radicle_hkx* hkx, float** out_values, size_t* out_count) {
  return hkx_vals(hkx, &radicle_hkx::animation, "animation", out_values, out_count, [](const auto& a) -> const auto& {
    return a.float_tracks;
  });
}

radicle_status radicle_hkx_read_motion_header(const radicle_hkx* hkx, radicle_hkx_motion_header* out_header) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* motion = need(hkx, &radicle_hkx::motion, "extracted motion", status);
  if (!motion) return status;
  if (!out_header) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_header is required");
  const auto summary = fo4::hkx::summarize_motion(*motion);
  radicle_hkx_motion_header out{};
  out.kind = static_cast<int32_t>(motion->kind);
  out.duration = motion->duration;
  std::memcpy(out.up, motion->up.data(), sizeof out.up);
  std::memcpy(out.forward, motion->forward.data(), sizeof out.forward);
  out.sample_count = motion->samples.size();
  std::memcpy(out.net_translation, summary.net_translation.data(), sizeof out.net_translation);
  out.net_turn_radians = summary.net_turn_radians;
  out.mean_planar_speed = summary.mean_planar_speed;
  out.mean_turn_rate = summary.mean_turn_rate;
  *out_header = out;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_hkx_motion_samples(const radicle_hkx* hkx, float** out_values, size_t* out_count) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* motion = need(hkx, &radicle_hkx::motion, "extracted motion", status);
  if (!motion) return status;
  return guard_exceptions("unknown exception while copying HKX motion samples",
                          [&] { return copy_out(flatten(motion->samples), out_values, out_count, k_values); });
}

radicle_status radicle_hkx_read_binding_header(const radicle_hkx* hkx, radicle_hkx_binding_header* out_header) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* binding = need(hkx, &radicle_hkx::binding, "animation binding", status);
  if (!binding) return status;
  if (!out_header) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_header is required");
  radicle_hkx_binding_header out{};
  out.has_animation_offset = binding->animation_offset.has_value() ? 1 : 0;
  out.animation_offset = binding->animation_offset.value_or(0);
  out.blend_hint = binding->blend_hint;
  *out_header = out;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_hkx_binding_original_skeleton_name(const radicle_hkx* hkx, uint8_t** out_bytes,
                                                          size_t* out_size) {
  return hkx_str(hkx, &radicle_hkx::binding, "animation binding", out_bytes, out_size, [](const auto& b) {
    return std::string_view(b.original_skeleton_name);
  });
}

radicle_status radicle_hkx_binding_transform_track_to_bone(const radicle_hkx* hkx, int16_t** out_values,
                                                           size_t* out_count) {
  return hkx_vals(hkx, &radicle_hkx::binding, "animation binding", out_values, out_count,
                  [](const auto& b) -> const auto& {
                    return b.transform_track_to_bone_indices;
                  });
}

radicle_status radicle_hkx_binding_float_track_to_float_slot(const radicle_hkx* hkx, int16_t** out_values,
                                                             size_t* out_count) {
  return hkx_vals(hkx, &radicle_hkx::binding, "animation binding", out_values, out_count,
                  [](const auto& b) -> const auto& {
                    return b.float_track_to_float_slot_indices;
                  });
}

radicle_status radicle_hkx_binding_partitions(const radicle_hkx* hkx, int16_t** out_values, size_t* out_count) {
  return hkx_vals(hkx, &radicle_hkx::binding, "animation binding", out_values, out_count,
                  [](const auto& b) -> const auto& {
                    return b.partition_indices;
                  });
}

void radicle_hkx_free_indices(int16_t* values) {
  clear_error();
  std::free(values);
}

radicle_status radicle_hkx_project_character_count(const radicle_hkx* hkx, size_t* out_count) {
  return hkx_count(hkx, &radicle_hkx::project_characters, "project string data", out_count, [](const auto& c) {
    return c.size();
  });
}

radicle_status radicle_hkx_project_character_name(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
                                                  size_t* out_size) {
  return hkx_with(hkx, &radicle_hkx::project_characters, "project string data", [&](const auto& c) {
    radicle_status status = RADICLE_STATUS_OK;
    const auto* name = pick(c, index, "project character index is out of range", status);
    return name ? copy_out_bytes(*name, out_bytes, out_size, k_string) : status;
  });
}

radicle_status radicle_hkx_character_behavior_name(const radicle_hkx* hkx, uint8_t** out_bytes, size_t* out_size) {
  return hkx_str(hkx, &radicle_hkx::character_links, "character string data", out_bytes, out_size, [](const auto& l) {
    return std::string_view(l.behavior);
  });
}

radicle_status radicle_hkx_character_rig_name(const radicle_hkx* hkx, uint8_t** out_bytes, size_t* out_size) {
  return hkx_str(hkx, &radicle_hkx::character_links, "character string data", out_bytes, out_size, [](const auto& l) {
    return std::string_view(l.rig);
  });
}

radicle_status radicle_hkx_character_animation_count(const radicle_hkx* hkx, size_t* out_count) {
  return hkx_count(hkx, &radicle_hkx::character_links, "character string data", out_count, [](const auto& l) {
    return l.animations.size();
  });
}

radicle_status radicle_hkx_character_animation_name(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
                                                    size_t* out_size) {
  return hkx_with(hkx, &radicle_hkx::character_links, "character string data", [&](const auto& l) {
    radicle_status status = RADICLE_STATUS_OK;
    const auto* name = pick(l.animations, index, "character animation index is out of range", status);
    return name ? copy_out_bytes(*name, out_bytes, out_size, k_string) : status;
  });
}

radicle_status radicle_hkx_project_chain_resolve(const radicle_assets* assets,  const char* project_hkx, 
    radicle_hkx_project_chain** out_chain) {
  clear_error();
  if (out_chain) *out_chain = nullptr;
  if (!assets || !project_hkx || project_hkx[0] == '\0' || !out_chain) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "assets, project_hkx and out_chain are required");
  }
  return guard_exceptions("unknown exception while resolving an HKX project chain", [&] {
    auto chain = std::make_unique<radicle_hkx_project_chain>(
        radicle_hkx_project_chain{fo4::hkx::resolve_project_chain(assets->value, project_hkx)});
    *out_chain = chain.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_hkx_project_chain_destroy(radicle_hkx_project_chain* chain) {
  clear_error();
  delete chain;
}

radicle_status radicle_hkx_project_chain_root(const radicle_hkx_project_chain* chain,  uint8_t** out_bytes, 
    size_t* out_size) {
  clear_error();
  if (!chain) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "chain is required");
  return radicle_c_detail::copy_out_bytes(chain->value.root, out_bytes, out_size, k_string);
}

radicle_status radicle_hkx_project_chain_animation_root(const radicle_hkx_project_chain* chain, uint8_t** out_bytes,
                                                        size_t* out_size) {
  clear_error();
  if (!chain) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "chain is required");
  return guard_exceptions("unknown exception while reading the chain animation root", [&] {
    return radicle_c_detail::copy_out_bytes(chain->value.animation_root, out_bytes, out_size, k_string);
  });
}

radicle_status radicle_hkx_project_chain_link_count(const radicle_hkx_project_chain* chain, size_t* out_count) {
  return chain_count(chain, out_count, &fo4::hkx::HkxProjectChain::links);
}

radicle_status radicle_hkx_project_chain_link_read_info(const radicle_hkx_project_chain* chain, size_t index,
                                                        radicle_hkx_chain_link_info* out_info) {
  return chain_link_info(chain, &fo4::hkx::HkxProjectChain::links, index, "chain link index is out of range", out_info);
}

radicle_status radicle_hkx_project_chain_link_text(const radicle_hkx_project_chain* chain, size_t index, int32_t which,
                                                   uint8_t** out_bytes, size_t* out_size) {
  return chain_link_text(chain, &fo4::hkx::HkxProjectChain::links, index, which, "chain link index is out of range",
                         out_bytes, out_size);
}

radicle_status radicle_hkx_project_chain_animation_count(const radicle_hkx_project_chain* chain, size_t* out_count) {
  return chain_count(chain, out_count, &fo4::hkx::HkxProjectChain::animations);
}

radicle_status radicle_hkx_project_chain_animation_read_info(const radicle_hkx_project_chain* chain, size_t index,
                                                             radicle_hkx_chain_link_info* out_info) {
  return chain_link_info(chain, &fo4::hkx::HkxProjectChain::animations, index, "chain animation index is out of range",
                         out_info);
}

radicle_status radicle_hkx_project_chain_animation_text(const radicle_hkx_project_chain* chain, size_t index,
                                                        int32_t which, uint8_t** out_bytes, size_t* out_size) {
  return chain_link_text(chain, &fo4::hkx::HkxProjectChain::animations, index, which,
                         "chain animation index is out of range", out_bytes, out_size);
}

radicle_status radicle_hkx_project_chain_problem_count(const radicle_hkx_project_chain* chain, size_t* out_count) {
  return chain_count(chain, out_count, &fo4::hkx::HkxProjectChain::problems);
}

radicle_status radicle_hkx_project_chain_problem(const radicle_hkx_project_chain* chain, size_t index,
                                                 uint8_t** out_bytes, size_t* out_size) {
  return chain_item_str(chain, index, &fo4::hkx::HkxProjectChain::problems, "chain problem index is out of range",
                        out_bytes, out_size);
}

radicle_status radicle_hkx_project_chain_warning_count(const radicle_hkx_project_chain* chain, size_t* out_count) {
  return chain_count(chain, out_count, &fo4::hkx::HkxProjectChain::warnings);
}

radicle_status radicle_hkx_project_chain_warning(const radicle_hkx_project_chain* chain, size_t index,
                                                 uint8_t** out_bytes, size_t* out_size) {
  return chain_item_str(chain, index, &fo4::hkx::HkxProjectChain::warnings, "chain warning index is out of range",
                        out_bytes, out_size);
}

// --- c_api_audio_ops.cpp ---

radicle_status radicle_audio_is_pcm_wav(const uint8_t* bytes, size_t size, int32_t* out_is_pcm) {
  clear_error();
  if (out_is_pcm) *out_is_pcm = 0;
  if ((!bytes && size != 0) || !out_is_pcm) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes and out_is_pcm are required");
  return guard_exceptions("unknown exception while inspecting WAV header", [&] {
    *out_is_pcm = fo4::audio::is_pcm_wav_bytes(as_bytes(bytes, size)) ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_audio_pack_fuz(const uint8_t* lip_bytes,  size_t lip_size,  const uint8_t* xwm_bytes, 
    size_t xwm_size,  uint8_t** out_fuz,  size_t* out_fuz_size) {
  clear_error();
  radicle_c_detail::zero_outs(out_fuz, out_fuz_size);
  if ((!lip_bytes && lip_size != 0) || (!xwm_bytes && xwm_size != 0) || !out_fuz || !out_fuz_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "buffers and outputs are required");
  }
  return guard_exceptions("unknown exception while packing FUZ", [&] {
    const auto packed = fo4::audio::pack_fuz(as_bytes(lip_bytes, lip_size), as_bytes(xwm_bytes, xwm_size));
    constexpr CopyMessages k_copy{"out_fuz and out_fuz_size are required", "failed to allocate FUZ bytes"};
    return radicle_c_detail::copy_out_bytes(packed, out_fuz, out_fuz_size, k_copy);
  });
}

radicle_status radicle_audio_unpack_fuz(const uint8_t* fuz_bytes,  size_t fuz_size,  uint8_t** out_lip, 
    size_t* out_lip_size,  uint8_t** out_xwm,  size_t* out_xwm_size) {
  clear_error();
  radicle_c_detail::zero_outs(out_lip, out_lip_size, out_xwm, out_xwm_size);
  if (!fuz_bytes || fuz_size == 0 || !out_lip || !out_lip_size || !out_xwm || !out_xwm_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "fuz_bytes and outputs are required");
  }
  return guard_exceptions("unknown exception while unpacking FUZ", [&] {
    const auto parts = fo4::audio::unpack_fuz(as_bytes(fuz_bytes, fuz_size));
    constexpr CopyMessages k_copy{"outputs are required", "failed to allocate unpacked FUZ bytes"};
    const auto lip_status = radicle_c_detail::copy_out_bytes(parts.lip, out_lip, out_lip_size, k_copy);
    if (lip_status != RADICLE_STATUS_OK) return lip_status;
    const auto xwm_status = radicle_c_detail::copy_out_bytes(parts.audio, out_xwm, out_xwm_size, k_copy);
    if (xwm_status != RADICLE_STATUS_OK) {
      std::free(*out_lip);
      radicle_c_detail::zero_outs(out_lip, out_lip_size);
      return xwm_status;
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_audio_generate_lip(const uint8_t* wav_bytes,  size_t wav_size,  const char* text_utf8, 
    uint8_t** out_lip,  size_t* out_lip_size,  uint32_t* out_frame_count) {
  clear_error();
  radicle_c_detail::zero_outs(out_lip, out_lip_size, out_frame_count);
  if (!wav_bytes || wav_size == 0 || !text_utf8 || !out_lip || !out_lip_size || !out_frame_count) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "wav_bytes, text_utf8 and outputs are required");
  }
  return guard_exceptions("unknown exception while generating LIP", [&] {
    auto generated = fo4::audio::generate_lip(as_bytes(wav_bytes, wav_size), text_utf8);
    if (!generated) return fail(RADICLE_STATUS_INVALID_ARGUMENT, generated.error().c_str());
    const auto bytes = fo4::audio::write_lip(*generated);
    constexpr CopyMessages k_copy{"out_lip and out_lip_size are required", "failed to allocate LIP bytes"};
    const auto status = radicle_c_detail::copy_out_bytes(bytes, out_lip, out_lip_size, k_copy);
    if (status != RADICLE_STATUS_OK) return status;
    *out_frame_count = generated->frame_count;
    return RADICLE_STATUS_OK;
  });
}

}  // extern "C"
