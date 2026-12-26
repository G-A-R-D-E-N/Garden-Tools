#include "fo4/c_api_sound.h"
#include "fo4/c_api_nif_mesh.h"
#include "fo4/c_api_nif.h"

#include "../core/c_api_env_internal.hpp"
#include "c_api_nif_internal.hpp"

#include "fo4/environment/world.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/schema/scalar.hpp"
#include "fo4/nif/structure.hpp"
#include "fo4/io/binary_file.hpp"
#include "fo4/nif/nif_write.hpp"

// --- c_api_sound.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

struct DescriptorHolder {
  radicle_sound_descriptor view{};
  std::vector<radicle_form_key> descriptors;
  std::vector<radicle_sound_file> files;
  std::vector<radicle_sound_rate_file> rates;
};

struct MusicHolder {
  radicle_music_type view{};
  std::vector<radicle_form_key> tracks;
};

struct FootstepSetHolder {
  radicle_footstep_set view{};
  std::vector<radicle_form_key> steps;
};

struct FileListHolder {
  radicle_sound_file_list view{};
  std::vector<radicle_sound_file> files;
};

}

namespace {

radicle_status sound_structure_status(fo4::SoundDescriptorMutationStatus status, const char* target) {
  const auto message = [&](const char* tail) { return std::string(target) + tail; };
  switch (status) {
    case fo4::SoundDescriptorMutationStatus::updated:
    case fo4::SoundDescriptorMutationStatus::unchanged:
      return RADICLE_STATUS_OK;
    case fo4::SoundDescriptorMutationStatus::record_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
    case fo4::SoundDescriptorMutationStatus::record_mismatch: {
      const auto text = message(" is not an SNDR record");
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, text.c_str());
    }
    case fo4::SoundDescriptorMutationStatus::discriminator_unproven: {
      const auto text = message(" has no proven AutoWeapon discriminator for the BNAM base link");
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, text.c_str());
    }
    case fo4::SoundDescriptorMutationStatus::already_present: {
      const auto text = message(" is already present and a second copy is refused");
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, text.c_str());
    }
    case fo4::SoundDescriptorMutationStatus::subrecord_missing: {
      const auto text = message(" has no such subrecord");
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, text.c_str());
    }
    case fo4::SoundDescriptorMutationStatus::index_out_of_range: {
      const auto text = message(" index is out of range");
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, text.c_str());
    }
    case fo4::SoundDescriptorMutationStatus::payload_unproven: {
      const auto text = message(" payload does not match the proven BNAM arm");
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, text.c_str());
    }
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown sound structure status");
}

template <class Mutate>
radicle_status sound_structure_edit(radicle_plugin* plugin, radicle_form_key key, const char* target,
                                    Mutate mutate) {
  clear_error();
  const auto record_key = to_form_key(key);
  if (plugin == nullptr || !record_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and a valid record key are required");
  return guarded("unknown exception while editing a sound descriptor", [&] {
    try {
      return sound_structure_status(mutate(*record_key), target);
    } catch (const fo4::schema::ScalarError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

void require_file_name(const char* file, const char* what) {
  if (file == nullptr || file[0] == '\0') throw fo4::schema::ScalarError(std::string(what) + " is required");
  if (!fo4::text::is_valid_utf8(file)) throw fo4::schema::ScalarError(std::string(what) + " must be valid UTF-8");
}

}

extern "C" {

radicle_status radicle_sound_descriptor_decode(const radicle_env* env, const radicle_record* record,
                                               const radicle_sound_descriptor** out_descriptor) {
  if (out_descriptor) *out_descriptor = nullptr;
  return guarded(env, record, out_descriptor, "unknown exception while decoding SNDR", [&](DescriptorHolder& holder) {
    const auto data = fo4::env::decode_sound_descriptor(env->value, *to_ref(record));
    auto& v = holder.view;
    set_optional(data.kind, v.has_kind, v.kind);
    v.category = to_c_key(*env, data.category);
    v.alternate = to_c_key(*env, data.alternate);
    v.output_model = to_c_key(*env, data.output_model);
    v.base_descriptor = to_c_key(*env, data.base_descriptor);
    for (const auto& key : data.descriptors) holder.descriptors.push_back(to_c_key(*env, key));
    for (const auto file : data.files) holder.files.push_back({stored_text(*env, file)});
    for (const auto& rate : data.rate_files) holder.rates.push_back({rate.rpm, stored_text(*env, rate.file)});
    v.descriptors = holder.descriptors.data();
    v.descriptor_count = holder.descriptors.size();
    v.files = holder.files.data();
    v.file_count = holder.files.size();
    v.rate_files = holder.rates.data();
    v.rate_file_count = holder.rates.size();
    if (data.controls) {
      v.has_controls = 1;
      std::copy(data.controls->begin(), data.controls->end(), v.controls);
    }
    if (data.playback) {
      v.has_playback = 1;
      const auto& p = *data.playback;
      v.playback = {p.frequency_shift, p.frequency_variance, p.priority, p.db_variance, p.attenuation_hundredths};
    }
  }, "env, record and output are required");
}

void radicle_sound_descriptor_free(const radicle_sound_descriptor* descriptor) {
  free_holder<DescriptorHolder>(descriptor);
}

radicle_status radicle_sound_marker_get_info(const radicle_env* env, const radicle_record* record,
                                             radicle_sound_marker_info* out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding SOUN", [&](radicle_sound_marker_info& v) {
    const auto data = fo4::env::decode_sound_marker(env->value, *to_ref(record));
    v.descriptor = to_c_key(*env, data.descriptor);
    if (data.repeat) {
      v.has_repeat = 1;
      v.min_time = data.repeat->min_time;
      v.max_time = data.repeat->max_time;
      set_optional(data.repeat->stackable, v.has_stackable, v.stackable);
    }
  }, "env, record and output are required");
}

radicle_status radicle_music_type_decode(const radicle_env* env, const radicle_record* record,
                                         const radicle_music_type** out_music) {
  if (out_music) *out_music = nullptr;
  return guarded(env, record, out_music, "unknown exception while decoding MUSC", [&](MusicHolder& holder) {
    const auto data = fo4::env::decode_music_type(env->value, *to_ref(record));
    auto& v = holder.view;
    set_optional(data.flags, v.has_flags, v.flags);
    set_optional(data.priority, v.has_priority, v.priority);
    v.ducking_hundredths = data.ducking_hundredths.value_or(0);
    set_optional(data.fade_duration, v.has_fade_duration, v.fade_duration);
    for (const auto& key : data.tracks) holder.tracks.push_back(to_c_key(*env, key));
    v.tracks = holder.tracks.data();
    v.track_count = holder.tracks.size();
  }, "env, record and output are required");
}

void radicle_music_type_free(const radicle_music_type* music) {
  free_holder<MusicHolder>(music);
}

radicle_status radicle_footstep_get_info(const radicle_env* env, const radicle_record* record,
                                         radicle_footstep_info* out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding FSTP", [&](radicle_footstep_info& out) {
    const auto data = fo4::env::decode_footstep(env->value, *to_ref(record));
    out = {to_c_key(*env, data.impact_set), stored_text(*env, data.tag)};
  }, "env, record and output are required");
}

radicle_status radicle_footstep_set_decode(const radicle_env* env, const radicle_record* record,
                                           const radicle_footstep_set** out_set) {
  if (out_set) *out_set = nullptr;
  return guarded(env, record, out_set, "unknown exception while decoding FSTS", [&](FootstepSetHolder& holder) {
    const auto data = fo4::env::decode_footstep_set(env->value, *to_ref(record));
    auto& v = holder.view;
    for (std::size_t i = 0; i < data.categories.size(); ++i) {
      v.counts[i] = static_cast<std::uint32_t>(data.categories[i].size());
      for (const auto& key : data.categories[i]) holder.steps.push_back(to_c_key(*env, key));
    }
    v.steps = holder.steps.data();
    v.step_count = holder.steps.size();
  }, "env, record and output are required");
}

void radicle_footstep_set_free(const radicle_footstep_set* set) {
  free_holder<FootstepSetHolder>(set);
}

radicle_status radicle_sound_resolve_files(const radicle_env* env, const radicle_record* record,
                                           const radicle_sound_file_list** out_list) {
  return guarded(env, record, out_list, "unknown exception while resolving sound files", [&](FileListHolder& holder) {
    for (const auto path : fo4::env::resolve_sound_files(env->value, *to_ref(record))) {
      holder.files.push_back({stored_text(*env, path)});
    }
    holder.view.files = holder.files.data();
    holder.view.file_count = holder.files.size();
  }, "env, record and output are required");
}

void radicle_sound_file_list_free(const radicle_sound_file_list* list) {
  free_holder<FileListHolder>(list);
}

radicle_status radicle_sound_select_rate_file(const radicle_sound_rate_file* rate_files,  size_t rate_file_count, 
    uint32_t rpm,  int32_t* out_has_index,  size_t* out_index) {
  clear_error();
  radicle_c_detail::zero_outs(out_has_index, out_index);
  if ((!rate_files && rate_file_count != 0) || !out_has_index || !out_index) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "rate_files, out_has_index and out_index are required");
  }
  return guarded("unknown exception while selecting a rate file", [&] {
    std::vector<fo4::env::SoundRateFile> entries;
    for (size_t i = 0; i < rate_file_count; ++i) entries.push_back({rate_files[i].rpm, {}});
    const auto index = fo4::env::select_rate_file_index(entries, rpm);
    if (index) {
      *out_has_index = 1;
      *out_index = *index;
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_sound_select_standard_file(size_t count,  size_t draw_index,  int32_t has_previous, 
    size_t previous_index,  size_t* out_index) {
  clear_error();
  if (out_index) *out_index = 0;
  if (!out_index) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_index is required");
  if (draw_index >= count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "draw_index must be below count");
  return guarded("unknown exception while selecting a standard file", [&] {
    const std::optional<size_t> previous = has_previous ? std::optional<size_t>{previous_index} : std::nullopt;
    *out_index = fo4::env::select_standard_file_index(count, draw_index, previous);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_sound_frequency_factor(int8_t frequency_shift, double* out_factor) {
  clear_error();
  if (!out_factor) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_factor is required");
  *out_factor = fo4::env::sound_frequency_factor(frequency_shift);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_sound_is_looping(uint8_t loop_control, int32_t* out_looping) {
  clear_error();
  if (!out_looping) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_looping is required");
  *out_looping = fo4::env::sound_is_looping(loop_control) ? 1 : 0;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_sound_sidechain_send(uint8_t sidechain_control, double* out_send) {
  clear_error();
  if (!out_send) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_send is required");
  *out_send = fo4::env::sound_sidechain_send(sidechain_control);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_sound_small_rumble_send(uint8_t rumble_control, double* out_send) {
  clear_error();
  if (!out_send) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_send is required");
  *out_send = fo4::env::sound_small_rumble_send(rumble_control);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_sound_big_rumble_send(uint8_t rumble_control, double* out_send) {
  clear_error();
  if (!out_send) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_send is required");
  *out_send = fo4::env::sound_big_rumble_send(rumble_control);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_plugin_add_sound_file(radicle_plugin* plugin,  radicle_form_key key,  const char* file, 
    size_t* out_file_index) {
  if (out_file_index != nullptr) *out_file_index = 0;
  return sound_structure_edit(plugin, key, "SNDR file", [&](const fo4::FormKey& record) {
    require_file_name(file, "SNDR file name");
    std::size_t added = 0;
    const auto status = fo4::add_sound_descriptor_file(plugin->value, record, file, &added);
    if (status == fo4::SoundDescriptorMutationStatus::updated && out_file_index != nullptr) *out_file_index = added;
    return status;
  });
}

radicle_status radicle_plugin_remove_sound_file(radicle_plugin* plugin, radicle_form_key key, size_t file_index) {
  return sound_structure_edit(plugin, key, "SNDR file", [&](const fo4::FormKey& record) {
    return fo4::remove_sound_descriptor_file(plugin->value, record, file_index);
  });
}

radicle_status radicle_plugin_set_sound_file(radicle_plugin* plugin,  radicle_form_key key,  size_t file_index, 
    const char* file) {
  return sound_structure_edit(plugin, key, "SNDR file", [&](const fo4::FormKey& record) {
    require_file_name(file, "SNDR file name");
    return fo4::set_sound_descriptor_file(plugin->value, record, file_index, file);
  });
}

radicle_status radicle_plugin_add_sound_base_link(radicle_plugin* plugin,  radicle_form_key key, 
    radicle_form_key target) {
  return sound_structure_edit(plugin, key, "SNDR base link", [&](const fo4::FormKey& record) {
    const auto form_key = to_form_key(target);
    if (!form_key) throw fo4::schema::ScalarError("invalid SNDR base link target");
    return fo4::add_sound_descriptor_base(plugin->value, record, *form_key);
  });
}

radicle_status radicle_plugin_remove_sound_base_link(radicle_plugin* plugin, radicle_form_key key) {
  return sound_structure_edit(plugin, key, "SNDR base link", [&](const fo4::FormKey& record) {
    return fo4::remove_sound_descriptor_base(plugin->value, record);
  });
}

radicle_status radicle_plugin_create_sound_record(radicle_plugin* plugin,  const char* signature, 
    const char* editor_id_utf8,  radicle_form_key* out_key) {
  clear_error();
  if (out_key != nullptr) *out_key = {nullptr, 0};
  if (!radicle_c_detail::all_present(plugin, signature, editor_id_utf8, out_key))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, signature, editor ID and out_key are required");
  if (editor_id_utf8[0] == '\0') return fail(RADICLE_STATUS_INVALID_ARGUMENT, "editor ID is required");
  const std::string_view name(signature);
  if (name != "SOUN" && name != "FSTS") {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "only SOUN and FSTS records are created by this export");
  }
  return guarded("unknown exception while creating a sound record", [&] {
    using Status = fo4::RecordCreateStatus;
    const auto stored = fo4::text::utf8_to_windows1252(editor_id_utf8);
    if (!stored) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "editor ID is not valid UTF-8 representable in Windows-1252");
    const auto result = fo4::create_record(plugin->value, fo4::Signature::from_string(name), *stored);
    switch (result.status) {
      case Status::created:
        *out_key = {plugin->value.key.filename().data(), result.key.local().value()};
        return RADICLE_STATUS_OK;
      case Status::not_authorable:
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record type has no authoring schema");
      case Status::no_default:
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a required subrecord has no registered default payload");
      case Status::invalid_editor_id:
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "editor ID cannot be stored for this record type");
      case Status::preflight_failed:
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the default record failed authoring preflight");
    }
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown record create status");
  });
}
}

// --- c_api_nif_mesh.cpp ---
namespace {

struct MeshHolder {
  radicle_mesh view{};
  fo4::nif::PlainMesh data;
  std::vector<radicle_mesh_part> parts;
  std::vector<radicle_mesh_material> materials;
  std::vector<radicle_mesh_skin> skins;
  std::vector<std::vector<const char*>> bone_names;
  std::vector<std::vector<radicle_mesh_transform>> binds;
};

radicle_mesh_transform to_c(const fo4::nif::PlainTransform& value) {
  radicle_mesh_transform out{};
  std::copy_n(value.basis, 9, out.basis);
  std::copy_n(value.origin, 3, out.origin);
  return out;
}

void fill_skin(MeshHolder& holder, std::size_t index, const fo4::nif::PlainSkin& skin) {
  auto& names = holder.bone_names[index];
  for (const auto& name : skin.bone_names) names.push_back(name.c_str());
  auto& binds = holder.binds[index];
  for (const auto& bind : skin.inverse_binds) binds.push_back(to_c(bind));
  auto& out = holder.skins[index];
  out.bone_count = skin.bone_names.size();
  out.bone_names = data_or_null(names);
  out.inverse_binds = data_or_null(binds);
  out.bone_indices = data_or_null(skin.bone_indices);
  out.bone_weights = data_or_null(skin.bone_weights);
}

radicle_mesh_part to_c(const fo4::nif::PlainPart& part) {
  radicle_mesh_part out{};
  out.name = part.name.c_str();
  out.block = part.block;
  out.vertex_count = part.positions.size() / 3;
  out.index_count = part.indices.size();
  out.positions = data_or_null(part.positions);
  out.normals = data_or_null(part.normals);
  out.tangents = data_or_null(part.tangents);
  out.uv0 = data_or_null(part.uv0);
  out.uv1 = data_or_null(part.uv1);
  out.colors = data_or_null(part.colors);
  out.indices = data_or_null(part.indices);
  std::copy_n(part.bounds_min, 3, out.bounds_min);
  std::copy_n(part.bounds_max, 3, out.bounds_max);
  std::copy_n(part.bounds_center, 3, out.bounds_center);
  out.bounds_radius = part.bounds_radius;
  out.material = part.material;
  out.warning = part.warning.c_str();
  return out;
}

radicle_mesh_material to_c(const fo4::nif::PlainMaterial& material) {
  radicle_mesh_material out{};
  out.key = material.key.c_str();
  out.shader_kind = material.shader_kind.c_str();
  out.kind = static_cast<std::uint8_t>(material.kind);
  out.alpha_mode = static_cast<std::uint8_t>(material.alpha_mode);
  out.alpha_cutoff = material.alpha_cutoff;
  out.diffuse = material.diffuse.c_str();
  out.normal = material.normal.c_str();
  out.glow = material.glow.c_str();
  out.greyscale = material.greyscale.c_str();
  out.cubemap = material.cubemap.c_str();
  out.env_mask = material.env_mask.c_str();
  out.smooth_spec = material.smooth_spec.c_str();
  std::copy_n(material.uv_offset, 2, out.uv_offset);
  std::copy_n(material.uv_scale, 2, out.uv_scale);
  out.has_skin_tint = material.has_skin_tint ? 1 : 0;
  std::copy_n(material.skin_tint, 3, out.skin_tint);
  const auto& flags = material.flags;
  out.two_sided = flags.two_sided ? 1 : 0;
  out.vertex_colors = flags.vertex_colors ? 1 : 0;
  out.vertex_alpha = flags.vertex_alpha ? 1 : 0;
  out.z_write = flags.z_write ? 1 : 0;
  out.cast_shadows = flags.cast_shadows ? 1 : 0;
  out.model_space_normals = flags.model_space_normals ? 1 : 0;
  out.decal = flags.decal ? 1 : 0;
  out.specular = flags.specular ? 1 : 0;
  out.environment_mapping = flags.environment_mapping ? 1 : 0;
  out.own_emit = flags.own_emit ? 1 : 0;
  out.glow_map = flags.glow_map ? 1 : 0;
  out.palette_color = flags.palette_color ? 1 : 0;
  out.hair = flags.hair ? 1 : 0;
  out.root_material = material.root_material.c_str();
  out.shader_type = material.shader_type;
  out.shader_flags1 = material.shader_flags1;
  out.shader_flags2 = material.shader_flags2;
  out.texture_clamp = material.texture_clamp;
  std::copy_n(material.emissive_color, 3, out.emissive_color);
  out.emissive_multiple = material.emissive_multiple;
  out.env_map_scale = material.env_map_scale;
  out.has_env_map = material.has_env_map ? 1 : 0;
  const auto& lighting = material.lighting;
  out.glossiness = lighting.glossiness;
  std::copy_n(lighting.specular_color, 3, out.specular_color);
  out.specular_strength = lighting.specular_strength;
  out.alpha = lighting.alpha;
  out.fresnel_power = lighting.fresnel_power;
  out.subsurface_rolloff = lighting.subsurface_rolloff;
  out.rimlight_power = lighting.rimlight_power;
  out.backlight_power = lighting.backlight_power;
  out.grayscale_to_palette_scale = lighting.grayscale_to_palette_scale;
  out.has_backlight = lighting.has_backlight ? 1 : 0;
  out.has_grayscale_to_palette_scale = lighting.has_grayscale_to_palette_scale ? 1 : 0;
  const auto& effect = material.effect;
  std::copy_n(effect.base_color, 4, out.effect_base_color);
  out.effect_base_color_scale = effect.base_color_scale;
  out.effect_falloff_start_angle = effect.falloff_start_angle;
  out.effect_falloff_stop_angle = effect.falloff_stop_angle;
  out.effect_falloff_start_opacity = effect.falloff_start_opacity;
  out.effect_falloff_stop_opacity = effect.falloff_stop_opacity;
  out.effect_soft_falloff_depth = effect.soft_falloff_depth;
  const auto& blend = material.alpha_property;
  out.has_alpha_property = blend.present ? 1 : 0;
  out.alpha_source_blend = blend.source_blend;
  out.alpha_destination_blend = blend.destination_blend;
  out.alpha_threshold = blend.threshold;
  return out;
}

std::unique_ptr<MeshHolder> build_holder(fo4::nif::PlainMesh&& mesh) {
  auto holder = std::make_unique<MeshHolder>();
  holder->data = std::move(mesh);
  const auto count = holder->data.parts.size();
  holder->skins.resize(count);
  holder->bone_names.resize(count);
  holder->binds.resize(count);
  for (std::size_t i = 0; i < count; ++i) {
    const auto& part = holder->data.parts[i];
    auto item = to_c(part);
    if (part.skin) {
      fill_skin(*holder, i, *part.skin);
      item.skin = &holder->skins[i];
    }
    holder->parts.push_back(item);
  }
  for (const auto& material : holder->data.materials) holder->materials.push_back(to_c(material));
  holder->view.parts = data_or_null(holder->parts);
  holder->view.part_count = holder->parts.size();
  holder->view.materials = data_or_null(holder->materials);
  holder->view.material_count = holder->materials.size();
  holder->view.internal = holder.get();
  return holder;
}

}  // namespace

struct radicle_tri {
  fo4::nif::TriFile file;
};

extern "C" {

radicle_status radicle_nif_mesh_read(const radicle_nif* nif,  const radicle_mesh_options* options, 
    radicle_mesh** out_mesh) {
  clear_error();
  if (out_mesh) *out_mesh = nullptr;
  if (!nif || !out_mesh) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif and out_mesh are required");
  fo4::nif::PlainMeshOptions settings;
  if (options) {
    if ((options->flags & ~static_cast<std::uint32_t>(RADICLE_MESH_FLIP_WINDING)) != 0) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unknown radicle_mesh_options flag bits");
    }
    settings.units_per_metre = options->units_per_metre;
    settings.flip_winding = (options->flags & RADICLE_MESH_FLIP_WINDING) != 0;
  }
  return guard_exceptions("unknown exception while reading a plain NIF mesh", [&] {
    auto holder = build_holder(fo4::nif::read_plain_mesh(nif->file, nif->shapes, settings));
    *out_mesh = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_nif_mesh_free(radicle_mesh* mesh) {
  free_holder<MeshHolder>(mesh);
}

radicle_status radicle_nif_mesh_material_skin_tint_alpha(const radicle_mesh* mesh,  size_t material_index, 
    float* out_alpha) {
  clear_error();
  if (out_alpha) *out_alpha = 0.0f;
  if (!mesh || !mesh->internal || !out_alpha) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "mesh and out_alpha are required");
  const auto* holder = static_cast<const MeshHolder*>(mesh->internal);
  if (material_index >= holder->data.materials.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "material_index is out of range");
  *out_alpha = holder->data.materials[material_index].skin_tint_alpha;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_tri_read(const uint8_t* bytes, size_t size, radicle_tri** out_tri) {
  clear_error();
  if (out_tri) *out_tri = nullptr;
  if (!bytes || size == 0 || !out_tri) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and out_tri are required");
  return guard_exceptions("unknown exception while reading a tri file", [&] {
    auto tri = std::make_unique<radicle_tri>();
    tri->file = fo4::nif::parse_tri(radicle_c_detail::as_bytes(bytes, size));
    *out_tri = tri.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_tri_free(radicle_tri* tri) {
  clear_error();
  delete tri;
}

radicle_status radicle_tri_counts(const radicle_tri* tri,  uint32_t* out_vertex_count,  uint32_t* out_triangle_count, 
    uint32_t* out_morph_count) {
  clear_error();
  radicle_c_detail::zero_outs(out_vertex_count, out_triangle_count, out_morph_count);
  if (!radicle_c_detail::all_present(tri, out_vertex_count, out_triangle_count, out_morph_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "tri and every output are required");
  *out_vertex_count = tri->file.vertex_count;
  *out_triangle_count = tri->file.triangle_count;
  *out_morph_count = static_cast<uint32_t>(tri->file.morphs.size());
  return RADICLE_STATUS_OK;
}

radicle_status radicle_tri_morph_name(const radicle_tri* tri, uint32_t index, const char** out_name) {
  clear_error();
  if (out_name) *out_name = nullptr;
  if (!tri || !out_name) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "tri and out_name are required");
  if (index >= tri->file.morphs.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "tri morph index is out of range");
  *out_name = tri->file.morphs[index].name.c_str();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_tri_positions(const radicle_tri* tri, float units_per_metre, float** out_values, size_t* out_count) {
  clear_error();
  radicle_c_detail::zero_outs(out_values, out_count);
  if (!tri || !out_values || !out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "tri and every output are required");
  return guard_exceptions("unknown exception while reading tri positions", [&] {
    const auto values = fo4::nif::tri_to_engine_frame(tri->file.positions, units_per_metre);
    return copy_out(values, out_values, out_count, {"tri and every output are required", "failed to allocate the tri positions"});
  });
}

radicle_status radicle_tri_morph_deltas(const radicle_tri* tri,  uint32_t index,  float units_per_metre, 
    float** out_values,  size_t* out_count) {
  clear_error();
  radicle_c_detail::zero_outs(out_values, out_count);
  if (!tri || !out_values || !out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "tri and every output are required");
  if (index >= tri->file.morphs.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "tri morph index is out of range");
  return guard_exceptions("unknown exception while reading tri morph deltas", [&] {
    const auto values = fo4::nif::tri_to_engine_frame(fo4::nif::tri_morph_deltas(tri->file.morphs[index]), units_per_metre);
    return copy_out(values, out_values, out_count, {"tri and every output are required", "failed to allocate the tri morph deltas"});
  });
}

radicle_status radicle_tri_apply_morphs(const radicle_tri* tri,  const radicle_tri_morph_weight* weights, 
    size_t weight_count,  float units_per_metre,  float** out_values,  size_t* out_count) {
  clear_error();
  radicle_c_detail::zero_outs(out_values, out_count);
  if (!tri || !out_values || !out_count || (weight_count > 0 && !weights)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "tri, weights when non-empty, and every output are required");
  }
  return guard_exceptions("unknown exception while applying tri morphs", [&] {
    std::vector<fo4::nif::TriMorphWeight> entries;
    entries.reserve(weight_count);
    for (size_t i = 0; i < weight_count; ++i) {
      entries.push_back(fo4::nif::TriMorphWeight{
          weights[i].name != nullptr ? std::string_view(weights[i].name) : std::string_view{},
          weights[i].weight,
      });
    }
    const auto values = fo4::nif::evaluate_tri_morphs(tri->file, entries, units_per_metre);
    return copy_out(values, out_values, out_count, {"tri and every output are required", "failed to allocate the morphed tri positions"});
  });
}

}  // extern "C"

// --- c_api_nif_file_ops.cpp ---
namespace {

constexpr CopyMessages k_nif_text{"out_bytes and out_size are required", "failed to allocate NIF output bytes"};

}

extern "C" {

RADICLE_API radicle_status radicle_nif_read_file(const char* path, radicle_nif** out_nif) {
  return guard_io_exceptions("radicle_nif_read_file failed", [&]() -> radicle_status {
    clear_error();
    if (!path || !*path || !out_nif) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path and out_nif are required");
    *out_nif = nullptr;
    const auto bytes = fo4::io::read_binary_file(utf8_path(path));
    return radicle_nif_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), out_nif);
  });
}

RADICLE_API radicle_status radicle_nif_file_sha256(const char* path, uint8_t** out_bytes, size_t* out_size) {
  return guard_io_exceptions("radicle_nif_file_sha256 failed", [&]() -> radicle_status {
    clear_error();
    if (!path || !*path) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path is required");
    const auto digest = fo4::nif::nif_file_sha256(utf8_path(path));
    return radicle_c_detail::copy_out_bytes(digest, out_bytes, out_size, k_nif_text);
  });
}

RADICLE_API radicle_status radicle_nif_verify_file_text(const char* path,
                                                        uint8_t** out_bytes,
                                                        size_t* out_size,
                                                        size_t* out_failed_count) {
  return guard_io_exceptions("radicle_nif_verify_file_text failed", [&]() -> radicle_status {
    clear_error();
    if (!path || !*path || !out_bytes || !out_size) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path, out_bytes and out_size are required");
    }
    const auto report = fo4::nif::verify_nif_file(utf8_path(path));
    if (out_failed_count) *out_failed_count = report.failed();
    const auto text = fo4::nif::format_verify_report(report);
    return radicle_c_detail::copy_out_bytes(text, out_bytes, out_size, k_nif_text);
  });
}

RADICLE_API radicle_status radicle_nif_import_obj_file(const char* obj_path,
                                                       const char* material,
                                                       int32_t from_blender,
                                                       uint8_t** out_bytes,
                                                       size_t* out_size) {
  return guard_io_exceptions("radicle_nif_import_obj_file failed", [&]() -> radicle_status {
    clear_error();
    if (!obj_path || !*obj_path || !out_bytes || !out_size) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "obj_path, out_bytes and out_size are required");
    }
    fo4::nif::ImportOptions options;
    if (material && *material) options.material = material;
    options.from_blender = from_blender != 0;
    const auto bytes = fo4::nif::import_obj_file(utf8_path(obj_path), options);
    return radicle_c_detail::copy_out_bytes(bytes, out_bytes, out_size, k_nif_text);
  });
}

}
