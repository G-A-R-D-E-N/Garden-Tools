#include "fo4/c_api_hkx_plain.h"
#include "fo4/c_api_material_file.h"
#include "fo4/c_api_nif.h"

#include "c_api_hkx_internal.hpp"
#include "../core/c_api_internal.hpp"
#include "c_api_nif_internal.hpp"

#include "fo4/hkx/behavior_graph.hpp"
#include "fo4/hkx/animation.hpp"
#include "fo4/material/material_file.hpp"
#include "fo4/material/material_json.hpp"
#include "fo4/material/material_ops.hpp"
#include "fo4/nif/shader.hpp"

#include <cmath>

// --- c_api_hkx_plain.cpp ---
struct radicle_hkx_plain_clip {
  fo4::hkx::HkxPlainClip value;
};

struct radicle_hkx_clip_roles {
  std::vector<fo4::hkx::HkxClipRole> value;
};

namespace {

using namespace radicle_c_detail;
using fo4::hkx::HkxMotionKind;
using fo4::hkx::HkxStatus;
using radicle_hkx_detail::need;

constexpr CopyMessages k_string{"out_bytes and out_size are required", "failed to allocate an HKX string"};
constexpr CopyMessages k_values{"out_values and out_count are required", "failed to allocate HKX values"};

template <size_t N>
std::vector<float> flatten(const std::vector<std::array<float, N>>& items) {
  std::vector<float> values;
  values.reserve(items.size() * N);
  for (const auto& item : items) values.insert(values.end(), item.begin(), item.end());
  return values;
}

std::string text_or_empty(const char* text) {
  return text ? std::string(text) : std::string();
}

template <typename Handle, typename Member>
const auto* find_item(const Handle* handle, const char* handle_msg, Member member, size_t index,
                      const char* range_msg, radicle_status& status) {
  if (!handle) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, handle_msg);
    return static_cast<decltype(&(handle->value.*member)[0])>(nullptr);
  }
  const auto& items = handle->value.*member;
  if (index >= items.size()) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, range_msg);
    return static_cast<decltype(&items[0])>(nullptr);
  }
  return &items[index];
}

template <typename Member>
radicle_status plain_track_flat(const radicle_hkx_plain_clip* clip, size_t track, float** out_values, size_t* out_count,
                                const char* what, Member member) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* found =
      find_item(clip, "clip is required", &fo4::hkx::HkxPlainClip::tracks, track, "track index is out of range", status);
  if (!found) return status;
  return guard_exceptions(what, [&] {
    return copy_out(flatten(found->*member), out_values, out_count, k_values);
  });
}

const fo4::hkx::HkxClipRole* find_role(const radicle_hkx_clip_roles* roles, size_t index, radicle_status& status) {
  if (!roles) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "roles is required");
    return nullptr;
  }
  if (index >= roles->value.size()) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "role index is out of range");
    return nullptr;
  }
  return &roles->value[index];
}

template <typename Fn>
radicle_status role_str(const radicle_hkx_clip_roles* roles, size_t index, uint8_t** out_bytes, size_t* out_size, Fn&& fn) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* found = find_role(roles, index, status);
  if (!found) return status;
  return copy_out_bytes(fn(*found), out_bytes, out_size, k_string);
}

}  // namespace

extern "C" {

radicle_status radicle_hkx_plain_skeleton_rest(const radicle_hkx* skeleton, float** out_values, size_t* out_count) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* found = need(skeleton, &radicle_hkx::skeleton, "skeleton", status);
  if (!found) return status;
  return guard_exceptions("unknown exception while converting the HKX rest pose", [&] {
    std::vector<float> values;
    for (const auto& bone : fo4::hkx::plain_rest_pose(*found)) {
      values.insert(values.end(), bone.translation.begin(), bone.translation.end());
      values.insert(values.end(), bone.rotation.begin(), bone.rotation.end());
      values.insert(values.end(), bone.scale.begin(), bone.scale.end());
    }
    return copy_out(values, out_values, out_count, k_values);
  });
}

radicle_status radicle_hkx_plain_clip_sample(const radicle_hkx* skeleton,  const radicle_hkx* clip,  float rate, 
    int32_t loop,  radicle_hkx_plain_clip** out_clip) {
  clear_error();
  if (out_clip) *out_clip = nullptr;
  if (!out_clip) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_clip is required");
  if (!std::isfinite(rate) || rate < 0.0f || rate > fo4::hkx::k_plain_max_rate) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "rate must be 0 or finite and at most 240");
  }
  if (loop != 0 && loop != 1) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "loop must be 0 or 1");
  radicle_status status = RADICLE_STATUS_OK;
  const auto* rig = need(skeleton, &radicle_hkx::skeleton, "skeleton", status);
  if (!rig) return status;
  const auto* animation = need(clip, &radicle_hkx::animation, "animation", status);
  if (!animation) return status;
  const auto* binding = need(clip, &radicle_hkx::binding, "animation binding", status);
  if (!binding) return status;

  fo4::hkx::HkxExtractedMotion unsupported;
  unsupported.kind = HkxMotionKind::Unsupported;
  const fo4::hkx::HkxExtractedMotion* motion = nullptr;
  if (clip->motion.status == HkxStatus::Ok) {
    motion = &clip->motion.value;
  } else if (clip->motion.status != HkxStatus::MissingObject) {
    motion = &unsupported;
  }

  return guard_exceptions("unknown exception while sampling an HKX clip", [&] {
    auto handle = std::make_unique<radicle_hkx_plain_clip>();
    const auto sampled = fo4::hkx::sample_plain_clip(*rig, *animation, *binding, motion, rate, loop == 1, handle->value);
    if (sampled != HkxStatus::Ok) return radicle_hkx_detail::part_status(sampled, "sampled clip");
    *out_clip = handle.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_hkx_plain_clip_destroy(radicle_hkx_plain_clip* clip) {
  clear_error();
  delete clip;
}

radicle_status radicle_hkx_plain_clip_read_info(const radicle_hkx_plain_clip* clip, 
    radicle_hkx_plain_clip_info* out_info) {
  clear_error();
  if (!clip) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "clip is required");
  if (!out_info) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info is required");
  const auto& value = clip->value;
  radicle_hkx_plain_clip_info out{};
  out.length = value.length;
  out.rate = value.rate;
  out.loop = value.loop ? 1 : 0;
  out.key_count = value.key_count;
  out.track_count = value.tracks.size();
  out.event_count = value.events.size();
  out.root_motion_kind = static_cast<int32_t>(value.root_motion.kind);
  if (value.root_motion.kind == HkxMotionKind::Default) {
    for (size_t axis = 0; axis < 3; ++axis) out.root_net_translation[axis] = value.root_motion.net_translation[axis];
    out.root_net_yaw = value.root_motion.net_yaw;
    out.root_mean_planar_speed = value.root_motion.mean_planar_speed;
    out.root_mean_turn_rate = value.root_motion.mean_turn_rate;
  }
  *out_info = out;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_hkx_plain_clip_track_bone(const radicle_hkx_plain_clip* clip, size_t track, int32_t* out_bone) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* found =
      find_item(clip, "clip is required", &fo4::hkx::HkxPlainClip::tracks, track, "track index is out of range", status);
  if (!found) return status;
  if (!out_bone) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_bone is required");
  *out_bone = found->bone;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_hkx_plain_clip_track_translations(const radicle_hkx_plain_clip* clip, size_t track,
                                                         float** out_values, size_t* out_count) {
  return plain_track_flat(clip, track, out_values, out_count, "unknown exception while copying plain translations",
                          &fo4::hkx::HkxPlainTrack::translations);
}

radicle_status radicle_hkx_plain_clip_track_rotations(const radicle_hkx_plain_clip* clip, size_t track,
                                                      float** out_values, size_t* out_count) {
  return plain_track_flat(clip, track, out_values, out_count, "unknown exception while copying plain rotations",
                          &fo4::hkx::HkxPlainTrack::rotations);
}

radicle_status radicle_hkx_plain_clip_track_scales(const radicle_hkx_plain_clip* clip, size_t track,
                                                   float** out_values, size_t* out_count) {
  return plain_track_flat(clip, track, out_values, out_count, "unknown exception while copying plain scales",
                          &fo4::hkx::HkxPlainTrack::scales);
}

radicle_status radicle_hkx_plain_clip_event_time(const radicle_hkx_plain_clip* clip, size_t index, float* out_time) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* found =
      find_item(clip, "clip is required", &fo4::hkx::HkxPlainClip::events, index, "event index is out of range", status);
  if (!found) return status;
  if (!out_time) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_time is required");
  *out_time = found->time;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_hkx_plain_clip_event_name(const radicle_hkx_plain_clip* clip, size_t index,
                                                 uint8_t** out_bytes, size_t* out_size) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* found =
      find_item(clip, "clip is required", &fo4::hkx::HkxPlainClip::events, index, "event index is out of range", status);
  if (!found) return status;
  return copy_out_bytes(found->name, out_bytes, out_size, k_string);
}

radicle_status radicle_hkx_plain_clip_root_motion(const radicle_hkx_plain_clip* clip,  float** out_values, 
    size_t* out_count) {
  clear_error();
  if (!clip) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "clip is required");
  if (clip->value.root_motion.kind != HkxMotionKind::Default) return fail(RADICLE_STATUS_NOT_FOUND, "the clip has no root motion");
  return guard_exceptions("unknown exception while copying plain root motion", [&] {
    return copy_out(flatten(clip->value.root_motion.deltas), out_values, out_count, k_values);
  });
}

radicle_status radicle_hkx_clip_roles_read(const radicle_hkx* behavior,  const char* animation_root, 
    const char* directory,  radicle_hkx_clip_roles** out_roles) {
  clear_error();
  if (out_roles) *out_roles = nullptr;
  if (!out_roles) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_roles is required");
  radicle_status status = RADICLE_STATUS_OK;
  const auto* clips = need(behavior, &radicle_hkx::clips, "behavior clip generator", status);
  if (!clips) return status;
  return guard_exceptions("unknown exception while resolving HKX clip roles", [&] {
    auto handle = std::make_unique<radicle_hkx_clip_roles>();
    handle->value = fo4::hkx::resolve_clip_roles(*clips, text_or_empty(animation_root), text_or_empty(directory));
    *out_roles = handle.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_hkx_clip_roles_destroy(radicle_hkx_clip_roles* roles) {
  clear_error();
  delete roles;
}

radicle_status radicle_hkx_clip_roles_count(const radicle_hkx_clip_roles* roles, size_t* out_count) {
  clear_error();
  if (!roles) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "roles is required");
  if (!out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_count is required");
  *out_count = roles->value.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_hkx_clip_role_name(const radicle_hkx_clip_roles* roles, size_t index, uint8_t** out_bytes,
                                          size_t* out_size) {
  return role_str(roles, index, out_bytes, out_size, [](const auto& r) {
    return std::string_view(r.role);
  });
}

radicle_status radicle_hkx_clip_role_entry(const radicle_hkx_clip_roles* roles, size_t index, uint8_t** out_bytes,
                                           size_t* out_size) {
  return role_str(roles, index, out_bytes, out_size, [](const auto& r) {
    return std::string_view(r.entry);
  });
}

radicle_status radicle_hkx_clip_role_read_info(const radicle_hkx_clip_roles* roles,  size_t index, 
    radicle_hkx_clip_role_info* out_info) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const auto* found = find_role(roles, index, status);
  if (!found) return status;
  if (!out_info) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info is required");
  radicle_hkx_clip_role_info out{};
  out.loop = found->loop ? 1 : 0;
  out.playback_speed = found->playback_speed;
  *out_info = out;
  return RADICLE_STATUS_OK;
}

}

// --- c_api_material_file.cpp ---
struct radicle_material_file {
  fo4::material::MaterialFile value;
};

namespace {

constexpr CopyMessages k_copy_messages{"out_bytes and out_size are required", "failed to allocate material bytes"};

radicle_material_field_type c_field_type(fo4::material::FieldType type) {
  switch (type) {
    case fo4::material::FieldType::boolean: return RADICLE_MATERIAL_FIELD_BOOL;
    case fo4::material::FieldType::u8: return RADICLE_MATERIAL_FIELD_U8;
    case fo4::material::FieldType::u32: return RADICLE_MATERIAL_FIELD_U32;
    case fo4::material::FieldType::f32: return RADICLE_MATERIAL_FIELD_F32;
    case fo4::material::FieldType::color3: return RADICLE_MATERIAL_FIELD_COLOR3;
    case fo4::material::FieldType::string: break;
  }
  return RADICLE_MATERIAL_FIELD_STRING;
}

template <typename T, typename Out>
radicle_status get_scalar(const radicle_material_file* file, const char* name, Out* out_value) {
  clear_error();
  if (!file || !name || !out_value) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "file, name and out_value are required");
  if (!fo4::material::find_field(file->value, name)) return fail(RADICLE_STATUS_NOT_FOUND, "no material field has that name");
  const auto value = fo4::material::get_field<T>(file->value, name);
  if (!value) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the material field has a different type");
  *out_value = static_cast<Out>(*value);
  return RADICLE_STATUS_OK;
}

template <typename T>
radicle_status set_scalar(radicle_material_file* file, const char* name, T value) {
  clear_error();
  if (!file || !name) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "file and name are required");
  if (!fo4::material::find_field(file->value, name)) return fail(RADICLE_STATUS_NOT_FOUND, "no material field has that name");
  return guard_exceptions("unknown exception while setting a material field", [&] {
    if (!fo4::material::set_field(file->value, name, value)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the material field has a different type");
    }
    return RADICLE_STATUS_OK;
  });
}

}  // namespace

extern "C" {

radicle_status radicle_material_file_read(const uint8_t* bytes, size_t size, radicle_material_file** out_file) {
  clear_error();
  if ((!bytes && size != 0) || !out_file) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes and out_file are required");

  *out_file = nullptr;
  return guard_exceptions("unknown exception while reading a material file", [&] {
    auto handle = std::make_unique<radicle_material_file>();
    handle->value = fo4::material::read_material_file(
        radicle_c_detail::as_bytes(bytes, size));
    *out_file = handle.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_material_file_destroy(radicle_material_file* file) {
  clear_error();
  delete file;
}

radicle_status radicle_material_file_write(const radicle_material_file* file, uint8_t** out_bytes, size_t* out_size) {
  clear_error();
  if (!all_present(file, out_bytes, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "file, out_bytes and out_size are required");
  }
  zero_outs(out_bytes, out_size);
  return guard_exceptions("unknown exception while writing a material file", [&] {
    constexpr CopyMessages k_write{"out_bytes and out_size are required", "failed to allocate serialized material bytes"};
    return copy_out_bytes(fo4::material::write_material_file(file->value), out_bytes, out_size, k_write);
  });
}

radicle_status radicle_material_file_format(const radicle_material_file* file, radicle_material_format* out_format) {
  clear_error();
  if (!radicle_c_detail::all_present(file, out_format)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "file and out_format are required");
  *out_format = file->value.format == fo4::material::MaterialFormat::bgem ? RADICLE_MATERIAL_FORMAT_BGEM
                                                                          : RADICLE_MATERIAL_FORMAT_BGSM;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_material_file_version(const radicle_material_file* file, uint32_t* out_version) {
  clear_error();
  if (!radicle_c_detail::all_present(file, out_version)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "file and out_version are required");
  *out_version = file->value.version();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_material_file_field_count(const radicle_material_file* file, size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(file, out_count)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "file and out_count are required");
  *out_count = file->value.fields.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_material_file_field_name(const radicle_material_file* file,  size_t index,  uint8_t** out_bytes, 
    size_t* out_size) {
  clear_error();
  if (!radicle_c_detail::all_present(file, out_bytes, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "file, out_bytes and out_size are required");
  radicle_c_detail::zero_outs(out_bytes, out_size);
  if (index >= file->value.fields.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "field index is out of range");
  return guard_exceptions("unknown exception while reading a material field name", [&] {
    return radicle_c_detail::copy_out_bytes(file->value.fields[index].name, out_bytes, out_size, k_copy_messages);
  });
}

radicle_status radicle_material_file_field_type(const radicle_material_file* file,  size_t index, 
    radicle_material_field_type* out_type) {
  clear_error();
  if (!radicle_c_detail::all_present(file, out_type)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "file and out_type are required");
  if (index >= file->value.fields.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "field index is out of range");
  *out_type = c_field_type(file->value.fields[index].type());
  return RADICLE_STATUS_OK;
}

radicle_status radicle_material_file_get_bool(const radicle_material_file* file, const char* name, uint8_t* out_value) {
  return get_scalar<bool>(file, name, out_value);
}

radicle_status radicle_material_file_get_u8(const radicle_material_file* file, const char* name, uint8_t* out_value) {
  return get_scalar<uint8_t>(file, name, out_value);
}

radicle_status radicle_material_file_get_u32(const radicle_material_file* file, const char* name, uint32_t* out_value) {
  return get_scalar<uint32_t>(file, name, out_value);
}

radicle_status radicle_material_file_get_f32(const radicle_material_file* file, const char* name, float* out_value) {
  return get_scalar<float>(file, name, out_value);
}

radicle_status radicle_material_file_get_color3(const radicle_material_file* file,  const char* name, 
    radicle_material_color3* out_value) {
  clear_error();
  if (!radicle_c_detail::all_present(file, name, out_value))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "file, name and out_value are required");
  if (!fo4::material::find_field(file->value, name)) return fail(RADICLE_STATUS_NOT_FOUND, "no material field has that name");
  const auto value = fo4::material::get_field<fo4::material::Color3>(file->value, name);
  if (!value) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the material field has a different type");
  *out_value = radicle_material_color3{value->r, value->g, value->b};
  return RADICLE_STATUS_OK;
}

radicle_status radicle_material_file_get_string(const radicle_material_file* file,  const char* name, 
    uint8_t** out_bytes,  size_t* out_size) {
  clear_error();
  if (!radicle_c_detail::all_present(file, name, out_bytes, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "file, name, out_bytes and out_size are required");
  radicle_c_detail::zero_outs(out_bytes, out_size);
  if (!fo4::material::find_field(file->value, name)) return fail(RADICLE_STATUS_NOT_FOUND, "no material field has that name");
  return guard_exceptions("unknown exception while reading a material string", [&] {
    const auto value = fo4::material::get_field<std::string>(file->value, name);
    if (!value) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the material field has a different type");
    return radicle_c_detail::copy_out_bytes(fo4::material::text(*value), out_bytes, out_size, k_copy_messages);
  });
}

radicle_status radicle_material_file_set_bool(radicle_material_file* file, const char* name, uint8_t value) {
  return set_scalar(file, name, value != 0);
}

radicle_status radicle_material_file_set_u8(radicle_material_file* file, const char* name, uint8_t value) {
  return set_scalar(file, name, value);
}

radicle_status radicle_material_file_set_u32(radicle_material_file* file, const char* name, uint32_t value) {
  return set_scalar(file, name, value);
}

radicle_status radicle_material_file_set_f32(radicle_material_file* file, const char* name, float value) {
  return set_scalar(file, name, value);
}

radicle_status radicle_material_file_set_color3(radicle_material_file* file,  const char* name, 
    const radicle_material_color3* value) {
  clear_error();
  if (!value) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "value is required");
  return set_scalar(file, name, fo4::material::Color3{value->r, value->g, value->b});
}

radicle_status radicle_material_file_set_string(radicle_material_file* file,  const char* name,  const uint8_t* bytes, 
    size_t size) {
  clear_error();
  if (!file || !name || (!bytes && size != 0)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "file, name and bytes are required");
  if (!fo4::material::find_field(file->value, name)) return fail(RADICLE_STATUS_NOT_FOUND, "no material field has that name");
  return guard_exceptions("unknown exception while setting a material string", [&] {
    const std::string_view text(reinterpret_cast<const char*>(bytes), size);
    if (!fo4::material::set_text(file->value, name, text)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the material field has a different type");
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_material_file_to_json(const radicle_material_file* file, uint8_t** out_utf8, size_t* out_size) {
  clear_error();
  if (!radicle_c_detail::all_present(file, out_utf8, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "file, out_utf8 and out_size are required");
  radicle_c_detail::zero_outs(out_utf8, out_size);
  return guard_exceptions("unknown exception while converting a material file to JSON", [&] {
    const auto text = fo4::material::to_json(file->value);
    return radicle_c_detail::copy_out_bytes(text, out_utf8, out_size, k_copy_messages);
  });
}

radicle_status radicle_material_file_from_json(const uint8_t* utf8, size_t size, radicle_material_file** out_file) {
  clear_error();
  if ((!utf8 && size != 0) || !out_file) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "utf8 and out_file are required");
  *out_file = nullptr;
  return guard_exceptions("unknown exception while parsing material JSON", [&] {
    auto handle = std::make_unique<radicle_material_file>();
    handle->value = fo4::material::material_from_json(
        std::string_view(reinterpret_cast<const char*>(utf8), size));
    *out_file = handle.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_material_file_apply_field(radicle_material_file* file, const char* name, const char* value) {
  clear_error();
  if (!radicle_c_detail::all_present(file, name, value)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "file, name and value are required");
  return guard_exceptions("unknown exception while applying a material field", [&] {
    if (!fo4::material::apply_shown_field(file->value, name, std::string(value))) {
      return fail(RADICLE_STATUS_NOT_FOUND, "no material field has that name");
    }
    return RADICLE_STATUS_OK;
  });
}

}

// --- c_api_nif_shader.cpp ---
namespace {

constexpr size_t k_lighting_wetness_values = 6;
constexpr const char* k_lighting_type = "BSLightingShaderProperty";
constexpr const char* k_effect_type = "BSEffectShaderProperty";
constexpr const char* k_alpha_type = "NiAlphaProperty";

constexpr CopyMessages k_copy_messages_2{"out_bytes and out_size are required", "failed to allocate a NIF string"};

// Invariant: a shader accessor answers only for a block of its own type, so a caller cannot read defaults instead.
radicle_status require_shader_block(const radicle_nif* nif, uint32_t block, const char* type, radicle_status& status) {
  if (!nif) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif is required");
    return status;
  }
  if (block >= nif->file.blocks().size()) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "block index is out of range");
    return status;
  }
  if (nif->file.blocks()[block].type != type) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "block is not a shader property of the requested type");
    return status;
  }
  status = RADICLE_STATUS_OK;
  return status;
}

template <typename Fn>
radicle_status shader_str(const radicle_nif* nif, uint32_t block, const char* type, const char* what,
                          uint8_t** out_bytes, size_t* out_size, Fn&& fn) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  if (require_shader_block(nif, block, type, status) != RADICLE_STATUS_OK) return status;
  return guard_exceptions(what, [&] {
    return copy_out(fn(nif->file, block), out_bytes, out_size, k_copy_messages_2);
  });
}

}  // namespace

extern "C" {

radicle_status radicle_nif_read_lighting_shader(const radicle_nif* nif,  uint32_t block, 
    radicle_nif_lighting_shader* out_shader) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  if (require_shader_block(nif, block, k_lighting_type, status) != RADICLE_STATUS_OK) return status;
  if (!out_shader) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_shader is required");
  return guard_exceptions("unknown exception while reading a lighting shader", [&] {
    const auto shader = fo4::nif::read_lighting_shader(nif->file, block);
    radicle_nif_lighting_shader out{};
    out.block = shader.block;
    out.shader_type = shader.shader_type;
    out.flags1 = shader.flags.word1;
    out.flags2 = shader.flags.word2;
    std::memcpy(out.uv_offset, shader.uv_offset, sizeof out.uv_offset);
    std::memcpy(out.uv_scale, shader.uv_scale, sizeof out.uv_scale);
    out.texture_set_ref = shader.texture_set_ref;
    out.texture_count = shader.textures.size();
    std::memcpy(out.emissive_color, shader.emissive_color, sizeof out.emissive_color);
    out.emissive_multiple = shader.emissive_multiple;
    out.has_root_material = shader.has_root_material ? 1 : 0;
    out.texture_clamp = shader.texture_clamp;
    out.alpha = shader.alpha;
    out.refraction_strength = shader.refraction_strength;
    out.smoothness = shader.smoothness;
    std::memcpy(out.specular_color, shader.specular_color, sizeof out.specular_color);
    out.specular_strength = shader.specular_strength;
    out.subsurface_rolloff = shader.subsurface_rolloff;
    out.rimlight_power = shader.rimlight_power;
    out.has_backlight = shader.has_backlight ? 1 : 0;
    out.backlight_power = shader.backlight_power;
    out.has_grayscale_to_palette_scale = shader.has_grayscale_to_palette_scale ? 1 : 0;
    out.grayscale_to_palette_scale = shader.grayscale_to_palette_scale;
    out.fresnel_power = shader.fresnel_power;
    out.has_wetness = shader.has_wetness ? 1 : 0;
    const float wetness[k_lighting_wetness_values] = {
        shader.wetness.spec_scale, shader.wetness.spec_power, shader.wetness.min_var,
        shader.wetness.env_map_scale, shader.wetness.fresnel_power, shader.wetness.metalness};
    std::memcpy(out.wetness, wetness, sizeof wetness);
    out.has_env_map = shader.has_env_map ? 1 : 0;
    out.env_map_scale = shader.env_map_scale;
    out.env_map_ssr = shader.env_map_ssr;
    out.env_map_wetness_ssr = shader.env_map_wetness_ssr;
    out.has_skin_tint = shader.has_skin_tint ? 1 : 0;
    std::memcpy(out.skin_tint, shader.skin_tint, sizeof out.skin_tint);
    out.has_hair_tint = shader.has_hair_tint ? 1 : 0;
    std::memcpy(out.hair_tint, shader.hair_tint, sizeof out.hair_tint);
    out.has_snow = shader.has_snow ? 1 : 0;
    std::memcpy(out.snow, shader.snow, sizeof out.snow);
    out.has_parallax_occ = shader.has_parallax_occ ? 1 : 0;
    std::memcpy(out.parallax_occ, shader.parallax_occ, sizeof out.parallax_occ);
    out.has_multi_layer_parallax = shader.has_multi_layer_parallax ? 1 : 0;
    std::memcpy(out.multi_layer_parallax, shader.multi_layer_parallax, sizeof out.multi_layer_parallax);
    out.has_eye = shader.has_eye ? 1 : 0;
    out.eye_cubemap_scale = shader.eye_cubemap_scale;
    std::memcpy(out.eye_left, shader.eye_left, sizeof out.eye_left);
    std::memcpy(out.eye_right, shader.eye_right, sizeof out.eye_right);
    out.tail_bytes = shader.tail_bytes;
    *out_shader = out;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_nif_lighting_shader_name(const radicle_nif* nif, uint32_t block, uint8_t** out_bytes,
                                                size_t* out_size) {
  return shader_str(nif, block, k_lighting_type, "unknown exception while reading a shader name", out_bytes, out_size,
                    [](const auto& file, uint32_t b) {
                      return fo4::nif::read_lighting_shader(file, b).name;
                    });
}

radicle_status radicle_nif_lighting_shader_root_material(const radicle_nif* nif, uint32_t block, uint8_t** out_bytes,
                                                         size_t* out_size) {
  return shader_str(nif, block, k_lighting_type, "unknown exception while reading a root material", out_bytes, out_size,
                    [](const auto& file, uint32_t b) {
                      return fo4::nif::read_lighting_shader(file, b).root_material;
                    });
}

radicle_status radicle_nif_read_effect_shader(const radicle_nif* nif,  uint32_t block, 
    radicle_nif_effect_shader* out_shader) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  if (require_shader_block(nif, block, k_effect_type, status) != RADICLE_STATUS_OK) return status;
  if (!out_shader) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_shader is required");
  return guard_exceptions("unknown exception while reading an effect shader", [&] {
    const auto shader = fo4::nif::read_effect_shader(nif->file, block);
    radicle_nif_effect_shader out{};
    out.block = shader.block;
    out.flags1 = shader.flags.word1;
    out.flags2 = shader.flags.word2;
    std::memcpy(out.uv_offset, shader.uv_offset, sizeof out.uv_offset);
    std::memcpy(out.uv_scale, shader.uv_scale, sizeof out.uv_scale);
    out.texture_clamp = shader.texture_clamp;
    out.lighting_influence = shader.lighting_influence;
    out.env_map_min_lod = shader.env_map_min_lod;
    out.unused = shader.unused;
    out.falloff_start_angle = shader.falloff_start_angle;
    out.falloff_stop_angle = shader.falloff_stop_angle;
    out.falloff_start_opacity = shader.falloff_start_opacity;
    out.falloff_stop_opacity = shader.falloff_stop_opacity;
    std::memcpy(out.base_color, shader.base_color, sizeof out.base_color);
    out.base_color_scale = shader.base_color_scale;
    out.soft_falloff_depth = shader.soft_falloff_depth;
    out.texture_count = shader.textures.size();
    out.env_map_scale = shader.env_map_scale;
    *out_shader = out;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_nif_effect_shader_name(const radicle_nif* nif, uint32_t block, uint8_t** out_bytes,
                                              size_t* out_size) {
  return shader_str(nif, block, k_effect_type, "unknown exception while reading an effect shader name", out_bytes,
                    out_size, [](const auto& file, uint32_t b) {
                      return fo4::nif::read_effect_shader(file, b).name;
                    });
}

radicle_status radicle_nif_effect_shader_texture(const radicle_nif* nif,  uint32_t block,  size_t slot, 
    uint8_t** out_bytes,  size_t* out_size) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  if (require_shader_block(nif, block, k_effect_type, status) != RADICLE_STATUS_OK) return status;
  return guard_exceptions("unknown exception while reading an effect shader texture", [&] {
    const auto shader = fo4::nif::read_effect_shader(nif->file, block);
    if (slot >= shader.textures.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "texture slot is out of range");
    return radicle_c_detail::copy_out_bytes(shader.textures[slot], out_bytes, out_size, k_copy_messages_2);
  });
}

radicle_status radicle_nif_read_alpha_property(const radicle_nif* nif,  uint32_t block, 
    radicle_nif_alpha_property* out_alpha) {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  if (require_shader_block(nif, block, k_alpha_type, status) != RADICLE_STATUS_OK) return status;
  if (!out_alpha) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_alpha is required");
  return guard_exceptions("unknown exception while reading an alpha property", [&] {
    const auto alpha = fo4::nif::read_alpha(nif->file, block);
    out_alpha->block = alpha.block;
    out_alpha->flags = alpha.flags;
    out_alpha->threshold = alpha.threshold;
    out_alpha->blend_enabled = alpha.blend_enabled ? 1 : 0;
    out_alpha->source_blend = static_cast<uint8_t>(alpha.source_blend);
    out_alpha->destination_blend = static_cast<uint8_t>(alpha.destination_blend);
    out_alpha->test_enabled = alpha.test_enabled ? 1 : 0;
    out_alpha->test_function = static_cast<uint8_t>(alpha.test_function);
    return RADICLE_STATUS_OK;
  });
}

size_t radicle_nif_shader_flag_count(void) {
  clear_error();
  return fo4::nif::shader_flag_count();
}

radicle_status radicle_nif_shader_flag_name(uint32_t bit, uint8_t** out_bytes, size_t* out_size) {
  clear_error();
  if (!radicle_c_detail::all_present(out_bytes, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_bytes and out_size are required");
  radicle_c_detail::zero_outs(out_bytes, out_size);
  const auto* name = fo4::nif::shader_flag_name(bit);
  if (name == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "shader flag bit is past the 64-bit flag word");
  return radicle_c_detail::copy_out_bytes(std::string_view{name}, out_bytes, out_size, k_copy_messages_2);
}

}  // namespace
