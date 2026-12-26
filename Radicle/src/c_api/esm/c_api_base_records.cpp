#include "../core/c_api_env_internal.hpp"
#include "fo4/c_api_records.h"
#include "fo4/environment/base_records.hpp"

#include <array>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

struct ClimateHolder {
  radicle_climate view{};
  fo4::env::ClimateData data;
  std::vector<radicle_climate_weather> weathers;
};

struct WeatherHolder {
  radicle_weather_info view{};
  fo4::env::WeatherData data;
  std::vector<const char*> cloud_textures;
  std::vector<radicle_weather_ambient> ambient;
  std::vector<radicle_weather_sound> sounds;
  std::vector<radicle_form_key> sky_statics;
  std::vector<radicle_form_key> image_spaces;
  std::vector<radicle_form_key> god_rays;
};

struct CollectionHolder {
  radicle_static_collection view{};
  std::vector<fo4::env::StaticCollectionPart> data;
  std::vector<std::vector<radicle_static_placement>> placements;
  std::vector<radicle_static_part> parts;
};

struct LocationRefTypesHolder {
  radicle_location_ref_types view{};
  fo4::env::LocationRefTypesData data;
  std::vector<radicle_location_special_ref> special_refs;
  std::vector<radicle_form_key> removed_refs;
};

struct ImadHolder {
  radicle_image_space_modifier view{};
  std::vector<radicle_imad_color_key> tint_keys;
  std::vector<radicle_imad_color_key> fade_keys;
  std::vector<std::vector<radicle_imad_scalar_key>> scalar_key_storage;
  std::vector<radicle_imad_scalar_curve_data> scalar_curves;
};

std::optional<fo4::FormKey> optional_link(radicle_form_key key) {
  if (key.plugin == nullptr && key.local_id == 0) return fo4::FormKey{};
  return to_form_key(key);
}

template <class Fn>
radicle_status edit_plugin_key(radicle_form_key key,
                               const char* key_msg,
                               const char* what,
                               Fn&& fn) {
  return guarded(what, [&] {
    const auto form_key = to_form_key(key);
    if (!form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, key_msg);
    return fn(*form_key);
  });
}

}  // namespace

extern "C" {

radicle_status radicle_env_plugin_records(const radicle_env* env,
                                          size_t plugin_index,
                                          const radicle_record*** out_records,
                                          size_t* out_count) {
  clear_error();
  if (env == nullptr || out_records == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_records and out_count are required");
  }
  *out_records = nullptr;
  *out_count = 0;
  if (plugin_index >= env->value.plugins().size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin index is out of range");
  }
  return guarded("unknown exception while listing plugin records",
                 [&] { return copy_records(env->value.plugin_records(plugin_index), out_records, out_count); });
}

radicle_status radicle_light_get_info(const radicle_env* env, const radicle_record* record, radicle_light_info* out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding LIGH", [&](radicle_light_info& info) {
    const auto data = fo4::env::decode_light(env->value, *to_ref(record));
    if (data.data) {
      const auto& d = *data.data;
      info.has_data = 1;
      info.time = d.time;
      info.radius = d.radius;
      info.color = to_c_color(d.color);
      info.flags = d.flags;
      info.falloff_exponent = d.falloff_exponent;
      info.fov = d.fov;
      info.near_clip = d.near_clip;
      info.flicker_period = d.flicker_period;
      info.flicker_intensity_amplitude = d.flicker_intensity_amplitude;
      info.flicker_movement_amplitude = d.flicker_movement_amplitude;
      info.constant = d.constant;
      info.scalar = d.scalar;
      set_optional(d.exponent, info.has_exponent, info.exponent);
      set_optional(d.god_rays_near_clip, info.has_god_rays_near_clip, info.god_rays_near_clip);
      set_optional(d.value, info.has_value, info.value);
      set_optional(d.weight, info.has_weight, info.weight);
    }
    set_optional(data.fade, info.has_fade, info.fade);
    info.gobo = stored_text(*env, data.gobo);
    info.lens = to_c_key(*env, data.lens);
    info.god_rays = to_c_key(*env, data.god_rays);
  });
}

radicle_status radicle_light_describe_flags(uint32_t flags, radicle_light_flag_info* out_info) {
  clear_error();
  if (out_info == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info is required");
  const auto f = fo4::env::describe_light_flags(flags);
  *out_info = {f.can_be_carried,     f.flicker,          f.off_by_default,         f.pulse,
               f.shadow_spotlight,   f.shadow_hemisphere, f.shadow_omnidirectional, f.nonshadow_spotlight,
               f.non_specular,       f.attenuation_only, f.nonshadow_box,          f.ignore_roughness,
               f.no_rim_lighting,    f.ambient_only,     f.is_spot,                f.casts_shadows};
  return RADICLE_STATUS_OK;
}

radicle_status radicle_record_get_magic_effects(const radicle_env* env,
                                                const radicle_record* record,
                                                radicle_magic_effect** out_effects,
                                                size_t* out_count) {
  clear_error();
  if (env == nullptr || record == nullptr || out_effects == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, record, out_effects and out_count are required");
  }
  *out_effects = nullptr;
  *out_count = 0;
  if (!belongs_to_env(env, to_ref(record))) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record does not belong to this environment");
  }
  return guarded("unknown exception while decoding magic effects", [&] {
    std::vector<radicle_magic_effect> rows;
    for (const auto& row : fo4::env::decode_magic_effects(env->value, *to_ref(record))) {
      rows.push_back({to_c_key(*env, std::optional<fo4::FormKey>{row.effect}), row.magnitude, row.area, row.duration,
                      row.conditional ? 1 : 0});
    }
    return copy_out(rows, out_effects, out_count,
                    {"env, record, out_effects and out_count are required", "failed to allocate magic effect array"});
  });
}

void radicle_free_magic_effects(radicle_magic_effect* effects) {
  clear_error();
  std::free(static_cast<void*>(effects));
}

radicle_status radicle_add_on_node_get_info(const radicle_env* env,
                                            const radicle_record* record,
                                            radicle_add_on_node_info* out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding ADDN", [&](radicle_add_on_node_info& info) {
    const auto data = fo4::env::decode_add_on_node(env->value, *to_ref(record));
    set_optional(data.node_index, info.has_node_index, info.node_index);
    info.light = to_c_key(*env, data.light);
    info.model = stored_text(*env, data.model);
    if (data.master_particle_cap.has_value() && data.flags.has_value()) {
      info.has_dnam = 1;
      info.master_particle_cap = *data.master_particle_cap;
      info.flags = *data.flags;
    }
  });
}

radicle_status radicle_bendable_spline_get_info(const radicle_env* env,
                                                const radicle_record* record,
                                                radicle_bendable_spline_info* out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding BNDS", [&](radicle_bendable_spline_info& info) {
    const auto data = fo4::env::decode_bendable_spline(env->value, *to_ref(record));
    set_optional(data.default_tiles, info.has_default_tiles, info.default_tiles);
    set_optional(data.default_slices, info.has_default_slices, info.default_slices);
    if (data.tiles_relative_to_length) {
      info.has_tiles_relative_to_length = 1;
      info.tiles_relative_to_length = *data.tiles_relative_to_length ? 1 : 0;
    }
    if (data.default_color) {
      info.has_default_color = 1;
      for (std::size_t i = 0; i < 3; ++i) info.default_color[i] = (*data.default_color)[i];
    }
    set_optional(data.wind_sensibility, info.has_wind_sensibility, info.wind_sensibility);
    set_optional(data.wind_flexibility, info.has_wind_flexibility, info.wind_flexibility);
    info.texture = to_c_key(*env, data.texture);
  });
}

radicle_status radicle_layer_get_parent(const radicle_env* env, const radicle_record* record, radicle_form_key* out_parent) {
  return guarded(env, record, out_parent, "unknown exception while decoding LAYR", [&](radicle_form_key& out) {
    out = to_c_key(*env, fo4::env::decode_layer_parent(env->value, *to_ref(record)));
  });
}

radicle_status radicle_lighting_template_get_info(const radicle_env* env,
                                                  const radicle_record* record,
                                                  radicle_lighting_template_info* out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding LGTM",
                 [&](radicle_lighting_template_info& info) {
    const auto data = fo4::env::decode_lighting_template(env->value, *to_ref(record));
    if (data.lighting) {
      info.has_lighting = 1;
      info.lighting = to_c_lighting(*data.lighting);
    }
    info.god_rays = to_c_key(*env, data.god_rays);
  });
}

radicle_status radicle_climate_decode(const radicle_env* env, const radicle_record* record, radicle_climate** out_climate) {
  return guarded(env, record, out_climate, "unknown exception while decoding CLMT", [&](ClimateHolder& h) {
    h.data = fo4::env::decode_climate(env->value, *to_ref(record));
    for (const auto& weather : h.data.weathers) {
      h.weathers.push_back({to_c_key(*env, weather.weather), weather.chance, to_c_key(*env, weather.global)});
    }
    auto& v = h.view;
    v.weathers = data_or_null(h.weathers);
    v.weather_count = h.weathers.size();
    v.sun_texture = stored_text(*env, h.data.sun_texture);
    v.sun_glare_texture = stored_text(*env, h.data.sun_glare_texture);
    if (const auto& t = h.data.timing) {
      v.has_timing = 1;
      v.timing = {t->sunrise_begin, t->sunrise_end, t->sunset_begin, t->sunset_end,
                  t->volatility, t->moons_phase_length,
                  t->sunrise_begin_hours(), t->sunrise_end_hours(), t->sunset_begin_hours(), t->sunset_end_hours(),
                  t->days_per_phase(), t->uses_secunda() ? 1 : 0, t->uses_masser() ? 1 : 0};
    }
  });
}

void radicle_climate_free(radicle_climate* climate) {
  clear_error();
  free_holder<ClimateHolder>(climate);
}

radicle_status radicle_plugin_set_climate_timing(radicle_plugin* plugin,
                                                 radicle_form_key key,
                                                 const radicle_climate_timing_edit* timing) {
  clear_error();
  if (plugin == nullptr || timing == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and timing are required");
  return edit_plugin_key(key, "a valid climate key is required", "unknown exception while editing CLMT timing",
                         [&](const fo4::FormKey& form_key) {
    const fo4::env::ClimateTiming value{timing->sunrise_begin, timing->sunrise_end,
                                        timing->sunset_begin, timing->sunset_end,
                                        timing->volatility, timing->moons_phase_length};
    return fo4::env::set_climate_timing(plugin->value, form_key, value) ? RADICLE_STATUS_OK : RADICLE_STATUS_NOT_FOUND;
  });
}

radicle_status radicle_plugin_set_climate_weathers(radicle_plugin* plugin,
                                                   radicle_form_key key,
                                                   const radicle_climate_weather* weathers,
                                                   size_t weather_count) {
  clear_error();
  if (plugin == nullptr || (weathers == nullptr && weather_count != 0)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and weathers are required");
  }
  return edit_plugin_key(key, "a valid climate key is required", "unknown exception while editing CLMT weathers",
                         [&](const fo4::FormKey& form_key) {
    std::vector<fo4::env::ClimateWeather> values;
    for (size_t i = 0; i < weather_count; ++i) {
      const auto weather = optional_link(weathers[i].weather);
      const auto global = optional_link(weathers[i].global);
      if (!weather || !global) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "weather links must be null or valid");
      values.push_back({*weather, weathers[i].chance, *global});
    }
    return fo4::env::set_climate_weathers(plugin->value, form_key, values) ? RADICLE_STATUS_OK : RADICLE_STATUS_NOT_FOUND;
  });
}

radicle_status radicle_plugin_set_weather_colors(radicle_plugin* plugin,
                                                 radicle_form_key key,
                                                 uint8_t group,
                                                 const radicle_byte_color* times,
                                                 size_t time_count) {
  clear_error();
  if (plugin == nullptr || (times == nullptr && time_count != 0)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and times are required");
  }
  return edit_plugin_key(key, "a valid weather key is required", "unknown exception while editing WTHR colors",
                         [&](const fo4::FormKey& form_key) {
    std::vector<fo4::env::ByteColor> values;
    for (size_t i = 0; i < time_count; ++i) values.push_back({times[i].red, times[i].green, times[i].blue});
    return fo4::env::set_weather_colors(plugin->value, form_key, static_cast<fo4::env::WeatherColorGroup>(group), values)
               ? RADICLE_STATUS_OK : RADICLE_STATUS_NOT_FOUND;
  });
}

radicle_status radicle_plugin_set_weather_fog(radicle_plugin* plugin,
                                              radicle_form_key key,
                                              const float* distances,
                                              size_t distance_count) {
  clear_error();
  if (plugin == nullptr || (distances == nullptr && distance_count != 0)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and distances are required");
  }
  return edit_plugin_key(key, "a valid weather key is required", "unknown exception while editing WTHR fog",
                         [&](const fo4::FormKey& form_key) {
    return fo4::env::set_weather_fog(plugin->value, form_key, std::span<const float>(distances, distance_count))
               ? RADICLE_STATUS_OK : RADICLE_STATUS_NOT_FOUND;
  });
}

radicle_status radicle_plugin_set_weather_transition(radicle_plugin* plugin,
                                                     radicle_form_key key,
                                                     uint8_t transition_delta) {
  clear_error();
  if (plugin == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin is required");
  return edit_plugin_key(key, "a valid weather key is required", "unknown exception while editing WTHR transition",
                         [&](const fo4::FormKey& form_key) {
    return fo4::env::set_weather_transition(plugin->value, form_key, transition_delta)
               ? RADICLE_STATUS_OK : RADICLE_STATUS_NOT_FOUND;
  });
}

radicle_status radicle_climate_moon_phase(uint8_t moons_phase_length,
                                          uint32_t days_passed,
                                          int32_t* out_has_phase,
                                          uint8_t* out_phase) {
  clear_error();
  if (out_has_phase == nullptr || out_phase == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_has_phase and out_phase are required");
  }
  const auto phase = fo4::env::ClimateTiming{.moons_phase_length = moons_phase_length}.moon_phase(days_passed);
  *out_has_phase = phase ? 1 : 0;
  *out_phase = phase.value_or(0);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_climate_volatility_hold_hours(uint8_t volatility,
                                                     float multiplier,
                                                     float duration_min,
                                                     float duration_max,
                                                     float* out_hours) {
  clear_error();
  if (out_hours == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_hours is required");
  *out_hours = fo4::env::ClimateTiming{.volatility = volatility}.volatility_hold_hours(multiplier, duration_min, duration_max);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_weather_transition_hours(uint8_t transition_delta,
                                                float min_hours,
                                                float max_hours,
                                                float* out_hours) {
  clear_error();
  if (out_hours == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_hours is required");
  *out_hours = fo4::env::transition_hours(transition_delta, min_hours, max_hours);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_weather_decode(const radicle_env* env,
                                      const radicle_record* record,
                                      radicle_weather_info** out_weather) {
  return guarded(env, record, out_weather, "unknown exception while decoding WTHR", [&](WeatherHolder& h) {
    h.data = fo4::env::decode_weather(env->value, *to_ref(record));
    auto& v = h.view;
    if (const auto& colors = h.data.colors) {
      v.colors = reinterpret_cast<const uint8_t*>(colors->raw.data());
      v.color_groups = colors->groups;
      v.color_times = colors->times;
    }
    v.fog_distances = data_or_null(h.data.fog_distances);
    v.fog_distance_count = h.data.fog_distances.size();
    if (const auto& p = h.data.parameters) {
      v.has_parameters = 1;
      v.parameters = {p->wind_speed, p->transition_delta, p->sun_glare, p->sun_damage,
                      p->precipitation_begin, p->precipitation_end, p->lightning_begin, p->lightning_end,
                      p->lightning_frequency, p->flags, to_c_color(p->lightning_color),
                      p->visual_effect_begin, p->visual_effect_end, p->wind_direction, p->wind_direction_range,
                      p->wind_turbulence.has_value() ? 1 : 0, p->wind_turbulence.value_or(0)};
    }
    const auto& d = h.data;
    for (const auto& texture : d.cloud_textures) h.cloud_textures.push_back(stored_text(*env, texture));
    v.cloud_textures = h.cloud_textures.data();
    v.cloud_texture_count = h.cloud_textures.size();
    if (d.cloud_speed_x) {
      v.has_cloud_speed_x = 1;
      std::copy(d.cloud_speed_x->begin(), d.cloud_speed_x->end(), v.cloud_speed_x);
    }
    if (d.cloud_speed_y) {
      v.has_cloud_speed_y = 1;
      std::copy(d.cloud_speed_y->begin(), d.cloud_speed_y->end(), v.cloud_speed_y);
    }
    v.cloud_color_layers = d.cloud_color_layers;
    v.cloud_color_times = d.cloud_color_times;
    v.cloud_colors = reinterpret_cast<const uint8_t*>(d.cloud_colors.data());
    v.cloud_alphas = data_or_null(d.cloud_alphas);
    v.cloud_alpha_count = d.cloud_alphas.size();
    set_optional(d.disabled_cloud_layers, v.has_disabled_cloud_layers, v.disabled_cloud_layers);
    v.precipitation = to_c_key(*env, d.precipitation);
    for (const auto& in : d.ambient) {
      radicle_weather_ambient out{};
      for (std::size_t i = 0; i < in.directional.size(); ++i) {
        out.directional[i * 3] = in.directional[i].red;
        out.directional[i * 3 + 1] = in.directional[i].green;
        out.directional[i * 3 + 2] = in.directional[i].blue;
      }
      if (in.specular) {
        out.has_specular = 1;
        out.specular = to_c_color(*in.specular);
      }
      set_optional(in.fresnel, out.has_fresnel, out.fresnel);
      h.ambient.push_back(out);
    }
    v.ambient = data_or_null(h.ambient);
    v.ambient_count = h.ambient.size();
    set_optional(d.max_cloud_layers, v.has_max_cloud_layers, v.max_cloud_layers);
    v.visual_effect = to_c_key(*env, d.visual_effect);
    v.nam4 = data_or_null(d.nam4);
    v.nam4_count = d.nam4.size();
    for (const auto& row : d.sounds) h.sounds.push_back({to_c_key(*env, row.sound), row.type});
    v.sounds = data_or_null(h.sounds);
    v.sound_count = h.sounds.size();
    const auto keys = [&](const std::vector<fo4::FormKey>& in, std::vector<radicle_form_key>& out) {
      for (const auto& key : in) out.push_back(to_c_key(*env, key));
    };
    keys(d.sky_statics, h.sky_statics);
    keys(d.image_spaces, h.image_spaces);
    keys(d.god_rays, h.god_rays);
    v.sky_statics = data_or_null(h.sky_statics);
    v.sky_static_count = h.sky_statics.size();
    v.image_spaces = data_or_null(h.image_spaces);
    v.image_space_count = h.image_spaces.size();
    v.god_rays = data_or_null(h.god_rays);
    v.god_ray_count = h.god_rays.size();
    v.sun_glare_lens = to_c_key(*env, d.sun_glare_lens);
    v.aurora_model = stored_text(*env, d.aurora_model);
    if (d.magic) {
      const auto slot = [&](const fo4::env::WeatherMagicSlot& in) {
        return radicle_weather_magic_slot{to_c_key(*env, in.spell), in.threshold.has_value() ? 1 : 0,
                                          in.threshold.value_or(0.0f)};
      };
      v.has_magic = 1;
      v.lightning_strike = slot(d.magic->lightning_strike);
      v.weather_activate = slot(d.magic->weather_activate);
    }
    set_optional(d.volatility_mult, v.has_volatility_mult, v.volatility_mult);
    set_optional(d.visibility_mult, v.has_visibility_mult, v.visibility_mult);
  });
}

void radicle_weather_free(radicle_weather_info* weather) {
  clear_error();
  free_holder<WeatherHolder>(weather);
}

radicle_status radicle_static_collection_decode(const radicle_env* env,
                                                const radicle_record* record,
                                                radicle_static_collection** out_collection) {
  return guarded(env, record, out_collection, "unknown exception while decoding SCOL", [&](CollectionHolder& h) {
    h.data = fo4::env::decode_static_collection(env->value, *to_ref(record));
    h.placements.reserve(h.data.size());
    for (const auto& part : h.data) {
      auto& placements = h.placements.emplace_back();
      for (const auto& p : part.placements) {
        placements.push_back({{p.position[0], p.position[1], p.position[2]},
                              {p.rotation[0], p.rotation[1], p.rotation[2]},
                              p.scale});
      }
      h.parts.push_back({to_c_key(*env, part.static_record), data_or_null(placements), placements.size()});
    }
    h.view.parts = data_or_null(h.parts);
    h.view.part_count = h.parts.size();
  });
}

void radicle_static_collection_free(radicle_static_collection* collection) {
  clear_error();
  free_holder<CollectionHolder>(collection);
}

radicle_status radicle_static_get_distant_lod(const radicle_env* env,
                                              const radicle_record* record,
                                              radicle_static_distant_lod* out_lod) {
  return guarded(env, record, out_lod, "unknown exception while decoding STAT MNAM",
                 [&](radicle_static_distant_lod& lod) {
    const auto data = fo4::env::decode_static_distant_lod(env->value, *to_ref(record));
    lod.level_count = data.levels;
    for (std::size_t i = 0; i < data.meshes.size(); ++i) lod.meshes[i] = stored_text(*env, data.meshes[i]);
  });
}

radicle_status radicle_activator_get_water_type(const radicle_env* env,
                                                const radicle_record* record,
                                                radicle_form_key* out_water) {
  return guarded(env, record, out_water, "unknown exception while decoding ACTI", [&](radicle_form_key& out) {
    out = to_c_key(*env, fo4::env::decode_activator_water_type(env->value, *to_ref(record)));
  });
}

radicle_status radicle_water_get_info(const radicle_env* env, const radicle_record* record, radicle_water_info* out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding WATR", [&](radicle_water_info& info) {
    const auto data = fo4::env::decode_water(env->value, *to_ref(record));
    set_optional(data.flags, info.has_flags, info.flags);
    if (data.visual) {
      const auto& v = *data.visual;
      info.has_visual = 1;
      info.fog_depth_amount = v.fog_depth_amount;
      info.fog_shallow_color = to_c_color(v.fog_shallow_color);
      info.fog_deep_color = to_c_color(v.fog_deep_color);
      info.fog_color_shallow_range = v.fog_color_shallow_range;
      info.fog_color_deep_range = v.fog_color_deep_range;
      info.fog_shallow_alpha = v.fog_shallow_alpha;
      info.fog_deep_alpha = v.fog_deep_alpha;
      info.fog_alpha_shallow_range = v.fog_alpha_shallow_range;
      info.fog_alpha_deep_range = v.fog_alpha_deep_range;
      info.fog_underwater_color = to_c_color(v.fog_underwater_color);
      info.fog_underwater_amount = v.fog_underwater_amount;
      info.fog_underwater_near = v.fog_underwater_near;
      info.fog_underwater_far = v.fog_underwater_far;
      info.normal_magnitude = v.normal_magnitude;
      info.shallow_normal_falloff = v.shallow_normal_falloff;
      info.deep_normal_falloff = v.deep_normal_falloff;
      info.reflectivity_amount = v.reflectivity_amount;
      info.fresnel_amount = v.fresnel_amount;
      info.surface_effect_falloff = v.surface_effect_falloff;
      info.displacement_force = v.displacement_force;
      info.displacement_velocity = v.displacement_velocity;
      info.displacement_falloff = v.displacement_falloff;
      info.displacement_dampener = v.displacement_dampener;
      info.displacement_starting_size = v.displacement_starting_size;
      info.reflection_color = to_c_color(v.reflection_color);
      info.sun_specular_power = v.sun_specular_power;
      info.sun_specular_magnitude = v.sun_specular_magnitude;
      info.sun_sparkle_power = v.sun_sparkle_power;
      info.sun_sparkle_magnitude = v.sun_sparkle_magnitude;
      info.interior_specular_radius = v.interior_specular_radius;
      info.interior_specular_brightness = v.interior_specular_brightness;
      info.interior_specular_power = v.interior_specular_power;
      for (std::size_t i = 0; i < 3; ++i) {
        info.noise_wind_direction[i] = v.noise[i].wind_direction;
        info.noise_wind_speed[i] = v.noise[i].wind_speed;
        info.noise_amplitude_scale[i] = v.noise[i].amplitude_scale;
        info.noise_uv_scale[i] = v.noise[i].uv_scale;
        info.noise_falloff[i] = v.noise[i].noise_falloff;
      }
      set_optional(v.silt_amount, info.has_silt_amount, info.silt_amount);
      if (v.silt_light_color) {
        info.has_silt_light_color = 1;
        info.silt_light_color = to_c_color(*v.silt_light_color);
      }
      if (v.silt_dark_color) {
        info.has_silt_dark_color = 1;
        info.silt_dark_color = to_c_color(*v.silt_dark_color);
      }
      if (v.screen_space_reflections) {
        info.has_screen_space_reflections = 1;
        info.screen_space_reflections = *v.screen_space_reflections ? 1 : 0;
      }
    }
    for (std::size_t i = 0; i < 3; ++i) info.noise_textures[i] = stored_text(*env, data.noise_textures[i]);
    if (data.linear_velocity) {
      info.has_linear_velocity = 1;
      for (std::size_t i = 0; i < 3; ++i) info.linear_velocity[i] = (*data.linear_velocity)[i];
    }
    if (data.angular_velocity) {
      info.has_angular_velocity = 1;
      for (std::size_t i = 0; i < 3; ++i) info.angular_velocity[i] = (*data.angular_velocity)[i];
    }
  });
}

radicle_status radicle_location_ref_types_decode(const radicle_env* env,
                                                 const radicle_record* record,
                                                 const radicle_location_ref_types** out_refs) {
  return guarded(env, record, out_refs, "unknown exception while decoding LCTN special references",
                 [&](LocationRefTypesHolder& h) {
    h.data = fo4::env::decode_location_ref_types(env->value, *to_ref(record));
    h.special_refs.reserve(h.data.special_refs.size());
    for (const auto& entry : h.data.special_refs) {
      h.special_refs.push_back({
          to_c_key(*env, entry.ref_type),
          to_c_key(*env, entry.reference),
          to_c_key(*env, entry.location),
          entry.grid_x,
          entry.grid_y,
          static_cast<uint8_t>(entry.added ? 1 : 0),
          static_cast<uint8_t>(entry.removed ? 1 : 0),
      });
    }
    h.removed_refs.reserve(h.data.removed_refs.size());
    for (const auto& key : h.data.removed_refs) {
      h.removed_refs.push_back(to_c_key(*env, key));
    }
    auto& v = h.view;
    v.special_refs = data_or_null(h.special_refs);
    v.special_ref_count = h.special_refs.size();
    v.removed_refs = data_or_null(h.removed_refs);
    v.removed_ref_count = h.removed_refs.size();
  });
}

void radicle_location_ref_types_free(const radicle_location_ref_types* refs) {
  clear_error();
  free_holder<LocationRefTypesHolder>(refs);
}

radicle_status radicle_image_space_modifier_decode(
    const radicle_env* env,
    const radicle_record* record,
    radicle_image_space_modifier** out_modifier) {
  return guarded(env, record, out_modifier, "unknown exception while decoding IMAD", [&](ImadHolder& h) {
    const auto decoded = fo4::env::decode_image_space_modifier(env->value, *to_ref(record));
    auto& v = h.view;
    if (const auto& d = decoded.data) {
      v.has_data = 1;
      v.animatable_flags = d->animatable_flags;
      v.animatable = d->animatable() ? 1 : 0;
      v.duration = d->duration;
      v.radial_blur_use_target = d->radial_blur_use_target;
      v.radial_blur_center[0] = d->radial_blur_center[0];
      v.radial_blur_center[1] = d->radial_blur_center[1];
      v.dof_use_target = d->dof_use_target;
      v.dof_flags = d->dof_flags;
    }
    h.tint_keys.reserve(decoded.tint_keys.size());
    for (const auto& k : decoded.tint_keys) h.tint_keys.push_back({k.time, k.r, k.g, k.b, k.a});
    v.tint_keys = data_or_null(h.tint_keys);
    v.tint_key_count = h.tint_keys.size();

    h.fade_keys.reserve(decoded.fade_keys.size());
    for (const auto& k : decoded.fade_keys) h.fade_keys.push_back({k.time, k.r, k.g, k.b, k.a});
    v.fade_keys = data_or_null(h.fade_keys);
    v.fade_key_count = h.fade_keys.size();

    std::size_t non_empty = 0;
    for (const auto& curve : decoded.scalar_curves) {
      if (!curve.empty()) ++non_empty;
    }
    h.scalar_key_storage.reserve(non_empty);
    h.scalar_curves.reserve(non_empty);
    for (std::size_t i = 0; i < fo4::env::k_imad_scalar_curve_count; ++i) {
      const auto& src = decoded.scalar_curves[i];
      if (src.empty()) continue;
      auto& dst = h.scalar_key_storage.emplace_back();
      dst.reserve(src.size());
      for (const auto& k : src) dst.push_back({k.time, k.value});
      h.scalar_curves.push_back({static_cast<radicle_imad_scalar_curve>(i), dst.data(), dst.size()});
    }
    v.scalar_curves = data_or_null(h.scalar_curves);
    v.scalar_curve_count = h.scalar_curves.size();
  });
}

void radicle_image_space_modifier_free(radicle_image_space_modifier* modifier) {
  clear_error();
  free_holder<ImadHolder>(modifier);
}

radicle_status radicle_imad_eval_scalar(
    const radicle_imad_scalar_key* keys,
    size_t key_count,
    float time,
    float default_value,
    float* out_value) {
  clear_error();
  if (out_value == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_value is required");
  if (key_count > 0 && keys == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "keys is required when key_count > 0");
  }
  constexpr size_t k_inline_cap = 64;
  if (key_count <= k_inline_cap) {
    std::array<fo4::env::ImadScalarKey, k_inline_cap> stack{};
    for (size_t i = 0; i < key_count; ++i) stack[i] = {keys[i].time, keys[i].value};
    *out_value = fo4::env::evaluate_imad_scalar(std::span<const fo4::env::ImadScalarKey>{stack.data(), key_count}, time,
                                                default_value);
    return RADICLE_STATUS_OK;
  }
  std::vector<fo4::env::ImadScalarKey> copied;
  copied.reserve(key_count);
  for (size_t i = 0; i < key_count; ++i) copied.push_back({keys[i].time, keys[i].value});
  *out_value = fo4::env::evaluate_imad_scalar(copied, time, default_value);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_imad_eval_color(
    const radicle_imad_color_key* keys,
    size_t key_count,
    float time,
    radicle_imad_color_sample default_color,
    radicle_imad_color_sample* out_color) {
  clear_error();
  if (out_color == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_color is required");
  if (key_count > 0 && keys == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "keys is required when key_count > 0");
  }
  const fo4::env::ImadColorSample fallback{default_color.r, default_color.g, default_color.b, default_color.a};
  constexpr size_t k_inline_cap = 64;
  fo4::env::ImadColorSample result{};
  if (key_count <= k_inline_cap) {
    std::array<fo4::env::ImadColorKey, k_inline_cap> stack{};
    for (size_t i = 0; i < key_count; ++i) {
      stack[i] = {keys[i].time, keys[i].r, keys[i].g, keys[i].b, keys[i].a};
    }
    result = fo4::env::evaluate_imad_color(std::span<const fo4::env::ImadColorKey>{stack.data(), key_count}, time,
                                           fallback);
  } else {
    std::vector<fo4::env::ImadColorKey> copied;
    copied.reserve(key_count);
    for (size_t i = 0; i < key_count; ++i) {
      copied.push_back({keys[i].time, keys[i].r, keys[i].g, keys[i].b, keys[i].a});
    }
    result = fo4::env::evaluate_imad_color(copied, time, fallback);
  }
  *out_color = {result.r, result.g, result.b, result.a};
  return RADICLE_STATUS_OK;
}

}  // extern "C"
