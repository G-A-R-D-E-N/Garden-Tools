#include "fo4/c_api_effect_records.h"
#include "fo4/c_api_vegetation.h"

#include "../core/c_api_env_internal.hpp"

#include "fo4/environment/base_records.hpp"
#include "fo4/environment/weather_params.hpp"
#include "fo4/forms/effect_visuals.hpp"
#include "fo4/forms/impact_records.hpp"
#include "fo4/forms/volumetric_lighting.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/environment/world.hpp"

#include <cctype>
#include <initializer_list>

// --- c_api_effect_typed.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
namespace forms = fo4::forms;

std::string to_utf8(const std::string& text) {
  return fo4::text::windows1252_to_utf8(text);
}

bool ascii_iequals(const char* a, const char* b) {
  if (a == nullptr || b == nullptr) return false;
  while (*a != '\0' && *b != '\0') {
    const auto ca = static_cast<unsigned char>(*a++);
    const auto cb = static_cast<unsigned char>(*b++);
    if (std::tolower(ca) != std::tolower(cb)) return false;
  }
  return *a == '\0' && *b == '\0';
}

constexpr const char* k_env_rec_msg = "env, record and out_info are required";

struct ImpactHolder {
  radicle_impact_info view{};
  std::string editor_id;
  std::optional<std::string> model;
};

struct ImpactDataSetHolder {
  radicle_impact_data_set_info view{};
  std::string editor_id;
  std::vector<radicle_impact_data_set_entry> entries;
};

struct ArtObjectHolder {
  radicle_art_object_info view{};
  std::string editor_id;
  std::string model;
};

struct EffectShaderHolder {
  radicle_effect_shader_info view{};
  std::string editor_id;
  std::string fill_texture;
  std::string particle_shader_texture;
  std::string holes_texture;
  std::string membrane_palette_texture;
  std::string particle_palette_texture;
  std::string model;
};

struct GodRaysHolder {
  radicle_god_rays_info view{};
  std::string editor_id;
};

struct VolumetricLightingHolder {
  radicle_volumetric_lighting_info view{};
  std::string editor_id;
};

radicle_status build_god_rays(const fo4::Plugin& plugin, const fo4::FormKey& key, radicle_god_rays_info** out_info) {
  forms::GodRaysRecord decoded;
  try {
    decoded = forms::decode_god_rays(plugin, key);
  } catch (const forms::VolumetricLightingError& error) {
    return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
  }
  auto holder = std::make_unique<GodRaysHolder>();
  holder->editor_id = to_utf8(decoded.editor_id);
  auto& v = holder->view;
  v.editor_id = holder->editor_id.c_str();
  std::copy(decoded.back_color.begin(), decoded.back_color.end(), v.back_color);
  std::copy(decoded.forward_color.begin(), decoded.forward_color.end(), v.forward_color);
  v.intensity = decoded.intensity;
  v.air_color_scale = decoded.air_color_scale;
  v.back_color_scale = decoded.back_color_scale;
  v.forward_color_scale = decoded.forward_color_scale;
  v.back_phase = decoded.back_phase;
  std::copy(decoded.air_color.begin(), decoded.air_color.end(), v.air_color);
  v.forward_phase = decoded.forward_phase;
  return finish_holder(std::move(holder), out_info);
}

}  // namespace

extern "C" {

radicle_status radicle_impact_decode(const radicle_env* env, const radicle_record* record,
    radicle_impact_info** out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding IPCT", [&](ImpactHolder& h) -> radicle_status {
    const auto& ref = *to_ref(record);
    forms::Impact decoded;
    try {
      decoded = forms::decode_impact(env->value.plugin(ref.plugin), ref.record->form_key);
    } catch (const forms::ImpactRecordError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }

    h.editor_id = to_utf8(decoded.editor_id);
    if (decoded.model) h.model = to_utf8(*decoded.model);

    auto& v = h.view;
    v.editor_id = h.editor_id.c_str();
    v.model = h.model ? h.model->c_str() : nullptr;
    set_optional(decoded.model_color_remapping, v.has_model_color_remapping, v.model_color_remapping);
    v.material_swap = to_c_key(*env, decoded.material_swap);
    v.effect_duration = decoded.effect_duration;
    v.effect_orientation = decoded.effect_orientation;
    v.angle_threshold = decoded.angle_threshold;
    v.placement_radius = decoded.placement_radius;
    v.sound_level = decoded.sound_level;
    v.flags = decoded.flags;
    v.impact_result = decoded.impact_result;
    if (decoded.decal) {
      v.has_decal = 1;
      const auto& d = *decoded.decal;
      v.decal.min_width = d.min_width;
      v.decal.max_width = d.max_width;
      v.decal.min_height = d.min_height;
      v.decal.max_height = d.max_height;
      v.decal.depth = d.depth;
      v.decal.shininess = d.shininess;
      v.decal.parallax_scale = d.parallax_scale;
      v.decal.parallax_passes = d.parallax_passes;
      v.decal.flags = d.flags;
      v.decal.color_red = d.color_red;
      v.decal.color_green = d.color_green;
      v.decal.color_blue = d.color_blue;
      v.decal.parallax = (d.flags & 0x01u) != 0 ? 1 : 0;
      v.decal.alpha_blending = (d.flags & 0x02u) != 0 ? 1 : 0;
      v.decal.alpha_testing = (d.flags & 0x04u) != 0 ? 1 : 0;
      v.decal.no_subtextures = (d.flags & 0x08u) != 0 ? 1 : 0;
    }
    v.texture_set = to_c_key(*env, decoded.texture_set);
    v.secondary_texture_set = to_c_key(*env, decoded.secondary_texture_set);
    v.sound1 = to_c_key(*env, decoded.sound1);
    v.sound2 = to_c_key(*env, decoded.sound2);
    v.hazard = to_c_key(*env, decoded.hazard);
    v.footstep_explosion = to_c_key(*env, decoded.footstep_explosion);
    set_optional(decoded.footstep_particle_max_distance, v.has_footstep_particle_max_distance,
                 v.footstep_particle_max_distance);
    return RADICLE_STATUS_OK;
  }, k_env_rec_msg);
}

void radicle_impact_free(radicle_impact_info* info) {
  clear_error();
  free_holder<ImpactHolder>(info);
}

radicle_status radicle_impact_data_set_decode(const radicle_env* env, const radicle_record* record,
    radicle_impact_data_set_info** out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding IPDS",
                 [&](ImpactDataSetHolder& h) -> radicle_status {
    const auto& ref = *to_ref(record);
    forms::ImpactDataSet decoded;
    try {
      decoded = forms::decode_impact_data_set(env->value.plugin(ref.plugin), ref.record->form_key);
    } catch (const forms::ImpactRecordError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }

    h.editor_id = to_utf8(decoded.editor_id);
    h.entries.reserve(decoded.impacts.size());
    for (const auto& [material_type, impact] : decoded.impacts) {
      h.entries.push_back({to_c_key(*env, std::optional<fo4::FormKey>{material_type}),
                           to_c_key(*env, std::optional<fo4::FormKey>{impact})});
    }
    h.view.editor_id = h.editor_id.c_str();
    h.view.entries = data_or_null(h.entries);
    h.view.entry_count = h.entries.size();
    return RADICLE_STATUS_OK;
  }, k_env_rec_msg);
}

void radicle_impact_data_set_free(radicle_impact_data_set_info* info) {
  clear_error();
  free_holder<ImpactDataSetHolder>(info);
}

radicle_status radicle_impact_data_set_find_impact(const radicle_impact_data_set_info* data_set, 
    radicle_form_key material_type,  radicle_form_key* out_impact) {
  clear_error();
  if (out_impact != nullptr) *out_impact = {nullptr, 0};
  if (!radicle_c_detail::all_present(data_set, out_impact))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "data_set and out_impact are required");
  if (material_type.plugin == nullptr || *material_type.plugin == '\0') {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "material_type plugin is required");
  }
  for (size_t i = 0; i < data_set->entry_count; ++i) {
    const auto& entry = data_set->entries[i];
    if (entry.material_type.local_id == material_type.local_id &&
        ascii_iequals(entry.material_type.plugin, material_type.plugin)) {
      *out_impact = entry.impact;
      return RADICLE_STATUS_OK;
    }
  }
  return fail(RADICLE_STATUS_NOT_FOUND, "material type not mapped in IPDS");
}

radicle_status radicle_art_object_decode(const radicle_env* env, const radicle_record* record,
    radicle_art_object_info** out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding ARTO",
                 [&](ArtObjectHolder& h) -> radicle_status {
    const auto& ref = *to_ref(record);
    forms::ArtObjectRecord decoded;
    try {
      decoded = forms::decode_art_object(env->value.plugin(ref.plugin), ref.record->form_key);
    } catch (const forms::EffectVisualsError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }

    h.editor_id = to_utf8(decoded.editor_id);
    h.model = to_utf8(decoded.model);
    auto& v = h.view;
    v.editor_id = h.editor_id.c_str();
    std::copy(decoded.bounds.begin(), decoded.bounds.end(), v.bounds);
    v.model = h.model.c_str();
    v.has_art_type = decoded.has_art_type ? 1 : 0;
    v.art_type = decoded.art_type_raw;
    set_optional(decoded.color_remapping, v.has_color_remapping, v.color_remapping);
    v.material_swap = to_c_key(*env, std::optional<fo4::FormKey>{decoded.material_swap});
    v.preview_transform = to_c_key(*env, std::optional<fo4::FormKey>{decoded.preview_transform});
    return RADICLE_STATUS_OK;
  }, k_env_rec_msg);
}

void radicle_art_object_free(radicle_art_object_info* info) {
  clear_error();
  free_holder<ArtObjectHolder>(info);
}

radicle_status radicle_effect_shader_decode(const radicle_env* env, const radicle_record* record,
    radicle_effect_shader_info** out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding EFSH",
                 [&](EffectShaderHolder& h) -> radicle_status {
    const auto& ref = *to_ref(record);
    forms::EffectShaderRecord decoded;
    try {
      decoded = forms::decode_effect_shader(env->value.plugin(ref.plugin), ref.record->form_key);
    } catch (const forms::EffectVisualsError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }

    h.editor_id = to_utf8(decoded.editor_id);
    h.fill_texture = to_utf8(decoded.fill_texture);
    h.particle_shader_texture = to_utf8(decoded.particle_shader_texture);
    h.holes_texture = to_utf8(decoded.holes_texture);
    h.membrane_palette_texture = to_utf8(decoded.membrane_palette_texture);
    h.particle_palette_texture = to_utf8(decoded.particle_palette_texture);
    h.model = to_utf8(decoded.model);

    auto& v = h.view;
    const auto& d = decoded.data;
    v.editor_id = h.editor_id.c_str();
    v.fill_texture = h.fill_texture.c_str();
    v.particle_shader_texture = h.particle_shader_texture.c_str();
    v.holes_texture = h.holes_texture.c_str();
    v.membrane_palette_texture = h.membrane_palette_texture.c_str();
    v.particle_palette_texture = h.particle_palette_texture.c_str();
    v.model = h.model.c_str();
    v.membrane_source_blend = d.membrane_source_blend;
    v.membrane_blend_op = d.membrane_blend_op;
    v.membrane_z_test = d.membrane_z_test;
    v.fill_color_key1[0] = d.fill_color_key1.r;
    v.fill_color_key1[1] = d.fill_color_key1.g;
    v.fill_color_key1[2] = d.fill_color_key1.b;
    v.fill_alpha_fade_in = d.fill_alpha_fade_in;
    v.fill_full_alpha_time = d.fill_full_alpha_time;
    v.fill_alpha_fade_out = d.fill_alpha_fade_out;
    v.fill_persistent_alpha_ratio = d.fill_persistent_alpha_ratio;
    v.fill_alpha_pulse_amplitude = d.fill_alpha_pulse_amplitude;
    v.fill_alpha_pulse_frequency = d.fill_alpha_pulse_frequency;
    v.fill_anim_speed_u = d.fill_anim_speed_u;
    v.fill_anim_speed_v = d.fill_anim_speed_v;
    v.edge_falloff = d.edge_falloff;
    v.edge_color[0] = d.edge_color.r;
    v.edge_color[1] = d.edge_color.g;
    v.edge_color[2] = d.edge_color.b;
    v.edge_alpha_fade_in = d.edge_alpha_fade_in;
    v.edge_full_alpha_time = d.edge_full_alpha_time;
    v.edge_alpha_fade_out = d.edge_alpha_fade_out;
    v.edge_persistent_alpha_ratio = d.edge_persistent_alpha_ratio;
    v.edge_alpha_pulse_amplitude = d.edge_alpha_pulse_amplitude;
    v.edge_alpha_pulse_frequency = d.edge_alpha_pulse_frequency;
    v.fill_full_alpha_ratio = d.fill_full_alpha_ratio;
    v.edge_full_alpha_ratio = d.edge_full_alpha_ratio;
    v.membrane_dest_blend = d.membrane_dest_blend;
    v.holes_start_time = d.holes_start_time;
    v.holes_end_time = d.holes_end_time;
    v.holes_start_value = d.holes_start_value;
    v.holes_end_value = d.holes_end_value;
    v.fill_color_key2[0] = d.fill_color_key2.r;
    v.fill_color_key2[1] = d.fill_color_key2.g;
    v.fill_color_key2[2] = d.fill_color_key2.b;
    v.fill_color_key3[0] = d.fill_color_key3.r;
    v.fill_color_key3[1] = d.fill_color_key3.g;
    v.fill_color_key3[2] = d.fill_color_key3.b;
    v.unknown_byte = d.unknown_byte;
    std::copy(d.fill_color_scale.begin(), d.fill_color_scale.end(), v.fill_color_scale);
    std::copy(d.fill_color_time.begin(), d.fill_color_time.end(), v.fill_color_time);
    v.flags = d.flags;
    v.fill_texture_scale_u = d.fill_texture_scale_u;
    v.fill_texture_scale_v = d.fill_texture_scale_v;
    return RADICLE_STATUS_OK;
  }, k_env_rec_msg);
}

void radicle_effect_shader_free(radicle_effect_shader_info* info) {
  clear_error();
  free_holder<EffectShaderHolder>(info);
}

radicle_status radicle_god_rays_decode(const radicle_env* env, const radicle_record* record,
    radicle_god_rays_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = check_env_record(env, record, out_info, k_env_rec_msg); status != RADICLE_STATUS_OK) return status;
  return guarded("unknown exception while decoding GDRY", [&] {
    const auto& ref = *to_ref(record);
    return build_god_rays(env->value.plugin(ref.plugin), ref.record->form_key, out_info);
  });
}

void radicle_god_rays_free(radicle_god_rays_info* info) {
  clear_error();
  free_holder<GodRaysHolder>(info);
}

radicle_status radicle_weather_god_rays_decode(const radicle_env* env, const radicle_record* weather_record,
    size_t time_slot, radicle_god_rays_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = check_env_record(env, weather_record, out_info, k_env_rec_msg); status != RADICLE_STATUS_OK) {
    return status;
  }
  if (time_slot >= fo4::env::k_weather_god_ray_slots) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "weather god rays time_slot is out of range (expected 0..7)");
  }
  return guarded("unknown exception while resolving WTHR god rays", [&] {
    const auto weather = fo4::env::decode_weather(env->value, *to_ref(weather_record));
    if (time_slot >= weather.god_rays.size() || weather.god_rays[time_slot] == fo4::FormKey{}) {
      return fail(RADICLE_STATUS_NOT_FOUND, "weather record has no GDRY link at this time_slot");
    }
    const auto* target = env->value.winner(weather.god_rays[time_slot]);
    if (target == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "linked GDRY record not found in environment");
    return build_god_rays(env->value.plugin(target->plugin), target->record->form_key, out_info);
  });
}

radicle_status radicle_volumetric_lighting_decode(const radicle_env* env, const radicle_record* record,
    radicle_volumetric_lighting_info** out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding VOLI",
                 [&](VolumetricLightingHolder& h) -> radicle_status {
    const auto& ref = *to_ref(record);
    forms::VolumetricLightingRecord decoded;
    try {
      decoded = forms::decode_volumetric_lighting(env->value.plugin(ref.plugin), ref.record->form_key);
    } catch (const forms::VolumetricLightingError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }

    h.editor_id = to_utf8(decoded.editor_id);
    auto& v = h.view;
    v.editor_id = h.editor_id.c_str();
    set_optional(decoded.intensity, v.has_intensity, v.intensity);
    set_optional(decoded.custom_color_contribution, v.has_custom_color_contribution, v.custom_color_contribution);
    if (decoded.color_red || decoded.color_green || decoded.color_blue) {
      v.has_color = 1;
      v.color[0] = decoded.color_red.value_or(0.0F);
      v.color[1] = decoded.color_green.value_or(0.0F);
      v.color[2] = decoded.color_blue.value_or(0.0F);
    }
    set_optional(decoded.density_contribution, v.has_density_contribution, v.density_contribution);
    set_optional(decoded.density_size, v.has_density_size, v.density_size);
    set_optional(decoded.density_wind_speed, v.has_density_wind_speed, v.density_wind_speed);
    set_optional(decoded.density_falling_speed, v.has_density_falling_speed, v.density_falling_speed);
    set_optional(decoded.phase_contribution, v.has_phase_contribution, v.phase_contribution);
    set_optional(decoded.phase_scattering, v.has_phase_scattering, v.phase_scattering);
    set_optional(decoded.falloff_range_factor, v.has_falloff_range_factor, v.falloff_range_factor);
    set_optional(decoded.noise_contribution, v.has_noise_contribution, v.noise_contribution);
    return RADICLE_STATUS_OK;
  }, k_env_rec_msg);
}

void radicle_volumetric_lighting_free(radicle_volumetric_lighting_info* info) {
  clear_error();
  free_holder<VolumetricLightingHolder>(info);
}

}  // extern "C"

// --- c_api_ref_fields.cpp ---
namespace {

// A C key with plugin == NULL is "clear"; anything else must be a valid FormKey.
bool optional_key(radicle_form_key key, std::optional<fo4::FormKey>& out) {
  out.reset();
  if (key.plugin == nullptr) return true;
  out = to_form_key(key);
  return out.has_value();
}

fo4::Plugin with_masters(const fo4::Plugin& plugin,
                         const radicle_env& env,
                         const std::vector<std::optional<fo4::FormKey>>& keys) {
  std::vector<fo4::MasterDescriptor> masters;
  for (const auto& master : plugin.header.masters) masters.push_back({master.key, master.kind});
  bool added = false;
  const auto self = env.value.find_plugin(plugin.key.filename());
  for (const auto& key : keys) {
    if (!key || key->owner().empty() || key->owner() == plugin.key) continue;
    const auto& owner = key->owner();
    if (std::any_of(masters.begin(), masters.end(), [&](const auto& m) { return m.key == owner; })) continue;
    const auto index = env.value.find_plugin(owner.filename());
    if (!index) throw fo4::forms::PlacedReferenceError(std::string(owner.filename()) + " is not loaded in the environment");
    if (self && *index > *self) {
      throw fo4::forms::PlacedReferenceError(std::string(owner.filename()) + " loads after " +
                                             std::string(plugin.key.filename()));
    }
    masters.push_back({env.value.plugins()[*index].key, env.value.plugins()[*index].kind});
    added = true;
  }
  if (!added) return plugin;
  std::vector<fo4::PluginKey> order;
  for (const auto& info : env.value.plugins()) order.push_back(info.key);
  return fo4::sort_plugin_masters(fo4::remap_plugin_masters(plugin, std::move(masters)), order);
}

template <class Edit>
radicle_status run(radicle_plugin* plugin, const char* what, Edit&& edit) {
  return guarded(what, [&] {
    try {
      auto next = plugin->value;
      const auto status = edit(next);
      if (status == RADICLE_STATUS_OK) plugin->value = std::move(next);
      return status;
    } catch (const fo4::forms::PlacedReferenceError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

radicle_status found(bool present) {
  return present ? RADICLE_STATUS_OK : fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
}

radicle_status present(fo4::forms::PresentFieldEdit result) {
  switch (result) {
    case fo4::forms::PresentFieldEdit::updated:
      return RADICLE_STATUS_OK;
    case fo4::forms::PresentFieldEdit::field_absent:
      return fail(RADICLE_STATUS_NOT_FOUND, "the record does not have this field");
    case fo4::forms::PresentFieldEdit::record_missing:
      break;
  }
  return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
}

}  // namespace

extern "C" {

radicle_status radicle_plugin_set_placed_editor_id(radicle_plugin* plugin, radicle_form_key reference,
    const char* editor_id) {
  clear_error();
  if (plugin == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and a valid reference are required");
  return run(plugin, "unknown exception while setting EditorID", [&](fo4::Plugin& next) {
    const auto key = to_form_key(reference);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and a valid reference are required");
    const auto stored = fo4::text::utf8_to_windows1252(editor_id == nullptr ? "" : editor_id);
    if (!stored) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "EditorID is not valid UTF-8 text representable in Windows-1252");
    return found(fo4::forms::set_placed_reference_editor_id(next, *key, *stored));
  });
}

radicle_status radicle_plugin_set_placed_record_flags(radicle_plugin* plugin, radicle_form_key reference, uint32_t flags) {
  clear_error();
  if (plugin == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and a valid reference are required");
  return run(plugin, "unknown exception while setting record flags", [&](fo4::Plugin& next) {
    const auto key = to_form_key(reference);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and a valid reference are required");
    return found(fo4::forms::set_placed_reference_record_flags(next, *key, flags));
  });
}

radicle_status radicle_plugin_set_placed_comments(radicle_plugin* plugin, radicle_form_key reference, const char* comments) {
  clear_error();
  if (plugin == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and a valid reference are required");
  return run(plugin, "unknown exception while setting comments", [&](fo4::Plugin& next) {
    const auto key = to_form_key(reference);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and a valid reference are required");
    const auto stored = comments == nullptr ? std::nullopt : fo4::text::utf8_to_windows1252(comments);
    if (comments != nullptr && !stored) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "comments are not valid UTF-8 text representable in Windows-1252");
    }
    const auto value = stored ? std::optional<std::string_view>{*stored} : std::nullopt;
    return found(fo4::forms::set_placed_reference_comments(next, *key, value));
  });
}

radicle_status radicle_plugin_set_placed_location_reference(radicle_plugin* plugin, const radicle_env* env,
    radicle_form_key reference, radicle_form_key location) {
  clear_error();
  if (plugin == nullptr || env == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, env, a valid reference and a valid or cleared location are required");
  }
  return run(plugin, "unknown exception while setting location reference", [&](fo4::Plugin& next) {
    const auto key = to_form_key(reference);
    std::optional<fo4::FormKey> target;
    if (!key || !optional_key(location, target)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, env, a valid reference and a valid or cleared location are required");
    }
    next = with_masters(next, *env, {target});
    return found(fo4::forms::set_placed_reference_location_reference(next, *key, target));
  });
}

radicle_status radicle_plugin_set_placed_ownership(radicle_plugin* plugin, const radicle_env* env,
    radicle_form_key reference, radicle_form_key owner, int32_t no_crime, int32_t has_rank, int32_t faction_rank) {
  clear_error();
  if (plugin == nullptr || env == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, env, a valid reference and a valid or cleared owner are required");
  }
  return run(plugin, "unknown exception while setting ownership", [&](fo4::Plugin& next) {
    const auto key = to_form_key(reference);
    std::optional<fo4::FormKey> target;
    if (!key || !optional_key(owner, target)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, env, a valid reference and a valid or cleared owner are required");
    }
    next = with_masters(next, *env, {target});
    const auto rank = has_rank != 0 ? std::optional<std::int32_t>{faction_rank} : std::nullopt;
    return found(fo4::forms::set_placed_reference_ownership(next, *key, target, no_crime != 0, rank));
  });
}

radicle_status radicle_plugin_set_placed_enable_parent(radicle_plugin* plugin, const radicle_env* env,
    radicle_form_key reference, radicle_form_key parent, uint8_t flags) {
  clear_error();
  if (plugin == nullptr || env == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, env, a valid reference and a valid or cleared parent are required");
  }
  return run(plugin, "unknown exception while setting enable parent", [&](fo4::Plugin& next) {
    const auto key = to_form_key(reference);
    std::optional<fo4::FormKey> target;
    if (!key || !optional_key(parent, target)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, env, a valid reference and a valid or cleared parent are required");
    }
    next = with_masters(next, *env, {target});
    return found(fo4::forms::set_placed_reference_enable_parent(next, *key, target, flags));
  });
}

radicle_status radicle_plugin_set_placed_linked_refs(radicle_plugin* plugin, const radicle_env* env,
    radicle_form_key reference, const radicle_linked_ref* links, size_t link_count) {
  clear_error();
  const auto key = to_form_key(reference);
  if (plugin == nullptr || env == nullptr || !key || (links == nullptr && link_count != 0)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, env, a valid reference and links are required");
  }
  return run(plugin, "unknown exception while setting linked references", [&](fo4::Plugin& next) {
    std::vector<fo4::forms::LinkedReferenceEdit> edits;
    std::vector<std::optional<fo4::FormKey>> owners;
    for (size_t i = 0; i < link_count; ++i) {
      std::optional<fo4::FormKey> keyword;
      const auto target = to_form_key(links[i].reference);
      if (!optional_key(links[i].keyword, keyword) || !target) {
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "each link needs a valid reference and a valid or cleared keyword");
      }
      edits.push_back({keyword, *target});
      owners.push_back(keyword);
      owners.push_back(target);
    }
    next = with_masters(next, *env, owners);
    return found(fo4::forms::set_placed_reference_linked_references(next, *key, edits));
  });
}

radicle_status radicle_plugin_set_placed_teleport(radicle_plugin* plugin, const radicle_env* env,
    radicle_form_key reference, radicle_form_key door, const float position[3], const float rotation[3]) {
  clear_error();
  const auto key = to_form_key(reference);
  const auto target = to_form_key(door);
  if (plugin == nullptr || env == nullptr || !key || !target || position == nullptr || rotation == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, env, reference, door, position and rotation are required");
  }
  return run(plugin, "unknown exception while setting teleport", [&](fo4::Plugin& next) {
    next = with_masters(next, *env, {target});
    const fo4::forms::PositionRotation destination{position[0], position[1], position[2],
                                                   rotation[0], rotation[1], rotation[2]};
    return present(fo4::forms::set_placed_reference_teleport(next, *key, *target, destination));
  });
}

radicle_status radicle_plugin_set_placed_primitive(radicle_plugin* plugin, radicle_form_key reference,
    const float bounds[3], uint32_t type) {
  clear_error();
  const auto key = to_form_key(reference);
  if (plugin == nullptr || !key || bounds == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid reference and bounds are required");
  }
  return run(plugin, "unknown exception while setting primitive", [&](fo4::Plugin& next) {
    return present(fo4::forms::set_placed_reference_primitive(next, *key, {bounds[0], bounds[1], bounds[2]}, type));
  });
}

radicle_status radicle_plugin_set_placed_activate_parent_delay(radicle_plugin* plugin, radicle_form_key reference,
    size_t index, float delay) {
  clear_error();
  const auto key = to_form_key(reference);
  if (plugin == nullptr || !key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and a valid reference are required");
  return run(plugin, "unknown exception while setting activate parent delay", [&](fo4::Plugin& next) {
    return present(fo4::forms::set_placed_reference_activate_parent_delay(next, *key, index, delay));
  });
}

}  // extern "C"

// --- c_api_vegetation.cpp ---
namespace {

struct GrassHolder {
  radicle_grass_links view{};
  std::vector<radicle_form_key> keys;
};

radicle_harvest_info harvest(const radicle_env& env, const fo4::env::HarvestData& h) {
  radicle_harvest_info v{};
  v.ingredient = to_c_key(env, h.ingredient);
  v.sound = to_c_key(env, h.sound);
  if (h.seasons) {
    v.has_seasons = 1;
    std::copy(h.seasons->begin(), h.seasons->end(), v.seasons);
  }
  return v;
}

constexpr const char* k_veg_msg = "env, record and output required";

}

extern "C" {

radicle_status radicle_grass_get_info(const radicle_env* env, const radicle_record* record, radicle_grass_info* out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding GRAS", [&](radicle_grass_info& v) {
    const auto data = fo4::env::decode_grass(env->value, *to_ref(record));
    if (data) {
      v.has_data = 1;
      v.density = data->density;
      v.min_slope = data->min_slope;
      v.max_slope = data->max_slope;
      v.units_from_water = data->units_from_water;
      v.water_type = data->water_type;
      v.position_range = data->position_range;
      v.height_range = data->height_range;
      v.color_range = data->color_range;
      v.wave_period = data->wave_period;
      v.flags = data->flags;
    }
  }, k_veg_msg);
}

radicle_status radicle_tree_get_info(const radicle_env* env, const radicle_record* record, radicle_tree_info* out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding TREE", [&](radicle_tree_info& v) {
    const auto data = fo4::env::decode_tree(env->value, *to_ref(record));
    v.harvest = harvest(*env, data.harvest);
    if (data.wind) {
      v.has_wind = 1;
      std::copy(data.wind->begin(), data.wind->end(), v.wind);
    }
  }, k_veg_msg);
}

radicle_status radicle_flora_get_info(const radicle_env* env, const radicle_record* record, radicle_flora_info* out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding FLOR", [&](radicle_flora_info& v) {
    const auto data = fo4::env::decode_flora(env->value, *to_ref(record));
    v.harvest = harvest(*env, data.harvest);
    set_optional(data.flags, v.has_flags, v.flags);
  }, k_veg_msg);
}

radicle_status radicle_landscape_grasses_decode(const radicle_env* env, const radicle_record* record,
    const radicle_grass_links** out_links) {
  if (out_links) *out_links = nullptr;
  return guarded(env, record, out_links, "unknown exception while decoding LTEX grasses", [&](GrassHolder& h) {
    const auto data = fo4::env::decode_landscape_grasses(env->value, *to_ref(record));
    for (const auto& key : data) h.keys.push_back(to_c_key(*env, key));
    h.view.grasses = h.keys.data();
    h.view.grass_count = h.keys.size();
  }, k_veg_msg);
}

void radicle_landscape_grasses_free(const radicle_grass_links* links) {
  free_holder<GrassHolder>(links);
}

}
