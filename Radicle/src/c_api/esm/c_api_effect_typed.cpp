#include "fo4/c_api_effect_records.h"

#include "../core/c_api_env_internal.hpp"
#include "fo4/environment/base_records.hpp"
#include "fo4/environment/weather_params.hpp"
#include "fo4/forms/effect_visuals.hpp"
#include "fo4/forms/impact_records.hpp"
#include "fo4/forms/volumetric_lighting.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <vector>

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

template <class OutPtr>
radicle_status require_env_record(const radicle_env* env, const radicle_record* record, OutPtr** out_info) {
  if (out_info != nullptr) *out_info = nullptr;
  if (env == nullptr || record == nullptr || out_info == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, record and out_info are required");
  }
  if (!belongs_to_env(env, to_ref(record))) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record does not belong to this environment");
  }
  return RADICLE_STATUS_OK;
}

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
  v.internal = holder.get();
  *out_info = &holder.release()->view;
  return RADICLE_STATUS_OK;
}

}  // namespace

extern "C" {

radicle_status radicle_impact_decode(const radicle_env* env, const radicle_record* record,
                                     radicle_impact_info** out_info) {
  clear_error();
  if (const auto status = require_env_record(env, record, out_info); status != RADICLE_STATUS_OK) return status;
  return guarded("unknown exception while decoding IPCT", [&] {
    const auto& ref = *to_ref(record);
    forms::Impact decoded;
    try {
      decoded = forms::decode_impact(env->value.plugin(ref.plugin), ref.record->form_key);
    } catch (const forms::ImpactRecordError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }

    auto holder = std::make_unique<ImpactHolder>();
    holder->editor_id = to_utf8(decoded.editor_id);
    if (decoded.model) holder->model = to_utf8(*decoded.model);

    auto& v = holder->view;
    v.editor_id = holder->editor_id.c_str();
    v.model = holder->model ? holder->model->c_str() : nullptr;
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
    v.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_impact_free(radicle_impact_info* info) {
  clear_error();
  if (info != nullptr) delete static_cast<ImpactHolder*>(info->internal);
}

radicle_status radicle_impact_data_set_decode(const radicle_env* env, const radicle_record* record,
                                              radicle_impact_data_set_info** out_info) {
  clear_error();
  if (const auto status = require_env_record(env, record, out_info); status != RADICLE_STATUS_OK) return status;
  return guarded("unknown exception while decoding IPDS", [&] {
    const auto& ref = *to_ref(record);
    forms::ImpactDataSet decoded;
    try {
      decoded = forms::decode_impact_data_set(env->value.plugin(ref.plugin), ref.record->form_key);
    } catch (const forms::ImpactRecordError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }

    auto holder = std::make_unique<ImpactDataSetHolder>();
    holder->editor_id = to_utf8(decoded.editor_id);
    holder->entries.reserve(decoded.impacts.size());
    for (const auto& [material_type, impact] : decoded.impacts) {
      holder->entries.push_back({to_c_key(*env, std::optional<fo4::FormKey>{material_type}),
                                 to_c_key(*env, std::optional<fo4::FormKey>{impact})});
    }

    auto& v = holder->view;
    v.editor_id = holder->editor_id.c_str();
    v.entries = holder->entries.empty() ? nullptr : holder->entries.data();
    v.entry_count = holder->entries.size();
    v.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_impact_data_set_free(radicle_impact_data_set_info* info) {
  clear_error();
  if (info != nullptr) delete static_cast<ImpactDataSetHolder*>(info->internal);
}

radicle_status radicle_impact_data_set_find_impact(const radicle_impact_data_set_info* data_set,
                                                   radicle_form_key material_type,
                                                   radicle_form_key* out_impact) {
  clear_error();
  if (out_impact != nullptr) *out_impact = {nullptr, 0};
  if (data_set == nullptr || out_impact == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "data_set and out_impact are required");
  }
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
  clear_error();
  if (const auto status = require_env_record(env, record, out_info); status != RADICLE_STATUS_OK) return status;
  return guarded("unknown exception while decoding ARTO", [&] {
    const auto& ref = *to_ref(record);
    forms::ArtObjectRecord decoded;
    try {
      decoded = forms::decode_art_object(env->value.plugin(ref.plugin), ref.record->form_key);
    } catch (const forms::EffectVisualsError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }

    auto holder = std::make_unique<ArtObjectHolder>();
    holder->editor_id = to_utf8(decoded.editor_id);
    holder->model = to_utf8(decoded.model);

    auto& v = holder->view;
    v.editor_id = holder->editor_id.c_str();
    std::copy(decoded.bounds.begin(), decoded.bounds.end(), v.bounds);
    v.model = holder->model.c_str();
    v.has_art_type = decoded.has_art_type ? 1 : 0;
    v.art_type = decoded.art_type_raw;
    set_optional(decoded.color_remapping, v.has_color_remapping, v.color_remapping);
    v.material_swap = to_c_key(*env, std::optional<fo4::FormKey>{decoded.material_swap});
    v.preview_transform = to_c_key(*env, std::optional<fo4::FormKey>{decoded.preview_transform});
    v.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_art_object_free(radicle_art_object_info* info) {
  clear_error();
  if (info != nullptr) delete static_cast<ArtObjectHolder*>(info->internal);
}

radicle_status radicle_effect_shader_decode(const radicle_env* env, const radicle_record* record,
                                            radicle_effect_shader_info** out_info) {
  clear_error();
  if (const auto status = require_env_record(env, record, out_info); status != RADICLE_STATUS_OK) return status;
  return guarded("unknown exception while decoding EFSH", [&] {
    const auto& ref = *to_ref(record);
    forms::EffectShaderRecord decoded;
    try {
      decoded = forms::decode_effect_shader(env->value.plugin(ref.plugin), ref.record->form_key);
    } catch (const forms::EffectVisualsError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }

    auto holder = std::make_unique<EffectShaderHolder>();
    holder->editor_id = to_utf8(decoded.editor_id);
    holder->fill_texture = to_utf8(decoded.fill_texture);
    holder->particle_shader_texture = to_utf8(decoded.particle_shader_texture);
    holder->holes_texture = to_utf8(decoded.holes_texture);
    holder->membrane_palette_texture = to_utf8(decoded.membrane_palette_texture);
    holder->particle_palette_texture = to_utf8(decoded.particle_palette_texture);
    holder->model = to_utf8(decoded.model);

    auto& v = holder->view;
    const auto& d = decoded.data;
    v.editor_id = holder->editor_id.c_str();
    v.fill_texture = holder->fill_texture.c_str();
    v.particle_shader_texture = holder->particle_shader_texture.c_str();
    v.holes_texture = holder->holes_texture.c_str();
    v.membrane_palette_texture = holder->membrane_palette_texture.c_str();
    v.particle_palette_texture = holder->particle_palette_texture.c_str();
    v.model = holder->model.c_str();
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
    v.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_effect_shader_free(radicle_effect_shader_info* info) {
  clear_error();
  if (info != nullptr) delete static_cast<EffectShaderHolder*>(info->internal);
}

radicle_status radicle_god_rays_decode(const radicle_env* env, const radicle_record* record,
                                       radicle_god_rays_info** out_info) {
  clear_error();
  if (const auto status = require_env_record(env, record, out_info); status != RADICLE_STATUS_OK) return status;
  return guarded("unknown exception while decoding GDRY", [&] {
    const auto& ref = *to_ref(record);
    return build_god_rays(env->value.plugin(ref.plugin), ref.record->form_key, out_info);
  });
}

void radicle_god_rays_free(radicle_god_rays_info* info) {
  clear_error();
  if (info != nullptr) delete static_cast<GodRaysHolder*>(info->internal);
}

radicle_status radicle_weather_god_rays_decode(const radicle_env* env, const radicle_record* weather_record,
                                               size_t time_slot, radicle_god_rays_info** out_info) {
  clear_error();
  if (const auto status = require_env_record(env, weather_record, out_info); status != RADICLE_STATUS_OK) {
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
    if (target == nullptr) {
      return fail(RADICLE_STATUS_NOT_FOUND, "linked GDRY record not found in environment");
    }
    return build_god_rays(env->value.plugin(target->plugin), target->record->form_key, out_info);
  });
}

radicle_status radicle_volumetric_lighting_decode(const radicle_env* env, const radicle_record* record,
                                                  radicle_volumetric_lighting_info** out_info) {
  clear_error();
  if (const auto status = require_env_record(env, record, out_info); status != RADICLE_STATUS_OK) return status;
  return guarded("unknown exception while decoding VOLI", [&] {
    const auto& ref = *to_ref(record);
    forms::VolumetricLightingRecord decoded;
    try {
      decoded = forms::decode_volumetric_lighting(env->value.plugin(ref.plugin), ref.record->form_key);
    } catch (const forms::VolumetricLightingError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }

    auto holder = std::make_unique<VolumetricLightingHolder>();
    holder->editor_id = to_utf8(decoded.editor_id);

    auto& v = holder->view;
    v.editor_id = holder->editor_id.c_str();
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
    v.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_volumetric_lighting_free(radicle_volumetric_lighting_info* info) {
  clear_error();
  if (info != nullptr) delete static_cast<VolumetricLightingHolder*>(info->internal);
}

}  // extern "C"
