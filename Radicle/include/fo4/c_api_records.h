#pragma once

#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct radicle_light_info {
  int32_t has_data;
  int32_t time;
  uint32_t radius;
  radicle_byte_color color;
  uint32_t flags;
  float falloff_exponent;
  float fov;
  float near_clip;
  float flicker_period;
  float flicker_intensity_amplitude;
  float flicker_movement_amplitude;
  float constant;
  float scalar;
  int32_t has_exponent;
  float exponent;
  int32_t has_god_rays_near_clip;
  float god_rays_near_clip;
  int32_t has_value;
  uint32_t value;
  int32_t has_weight;
  float weight;
  int32_t has_fade;
  float fade;
  const char* gobo;
  radicle_form_key lens;
  radicle_form_key god_rays;
} radicle_light_info;

typedef struct radicle_light_flag_info {
  int32_t can_be_carried;
  int32_t flicker;
  int32_t off_by_default;
  int32_t pulse;
  int32_t shadow_spotlight;
  int32_t shadow_hemisphere;
  int32_t shadow_omnidirectional;
  int32_t nonshadow_spotlight;
  int32_t non_specular;
  int32_t attenuation_only;
  int32_t nonshadow_box;
  int32_t ignore_roughness;
  int32_t no_rim_lighting;
  int32_t ambient_only;
  int32_t is_spot;
  int32_t casts_shadows;
} radicle_light_flag_info;

typedef struct radicle_magic_effect {
  radicle_form_key effect;
  float magnitude;
  uint32_t area;
  uint32_t duration;
  int32_t conditional;
} radicle_magic_effect;

typedef struct radicle_add_on_node_info {
  int32_t has_node_index;
  uint32_t node_index;
  radicle_form_key light;
  const char* model;
  int32_t has_dnam;
  uint16_t master_particle_cap;
  uint16_t flags;
} radicle_add_on_node_info;

typedef struct radicle_bendable_spline_info {
  int32_t has_default_tiles;
  float default_tiles;
  int32_t has_default_slices;
  uint16_t default_slices;
  int32_t has_tiles_relative_to_length;
  int32_t tiles_relative_to_length;
  int32_t has_default_color;
  float default_color[3];
  int32_t has_wind_sensibility;
  float wind_sensibility;
  int32_t has_wind_flexibility;
  float wind_flexibility;
  radicle_form_key texture;
} radicle_bendable_spline_info;

typedef struct radicle_climate_weather {
  radicle_form_key weather;
  int32_t chance;
  radicle_form_key global;
} radicle_climate_weather;

typedef struct radicle_climate_timing {
  uint8_t sunrise_begin;
  uint8_t sunrise_end;
  uint8_t sunset_begin;
  uint8_t sunset_end;
  uint8_t volatility;
  uint8_t moons_phase_length;
  float sunrise_begin_hours;
  float sunrise_end_hours;
  float sunset_begin_hours;
  float sunset_end_hours;
  uint8_t days_per_phase;
  int32_t uses_secunda;
  int32_t uses_masser;
} radicle_climate_timing;

typedef struct radicle_climate {
  const radicle_climate_weather* weathers;
  size_t weather_count;
  const char* sun_texture;
  const char* sun_glare_texture;
  int32_t has_timing;
  radicle_climate_timing timing;
  void* internal;
} radicle_climate;

typedef struct radicle_weather_parameters {
  uint8_t wind_speed;
  uint8_t transition_delta;
  uint8_t sun_glare;
  uint8_t sun_damage;
  uint8_t precipitation_begin;
  uint8_t precipitation_end;
  uint8_t lightning_begin;
  uint8_t lightning_end;
  uint8_t lightning_frequency;
  uint8_t flags;
  radicle_byte_color lightning_color;
  uint8_t visual_effect_begin;
  uint8_t visual_effect_end;
  uint8_t wind_direction;
  uint8_t wind_direction_range;
  int32_t has_wind_turbulence;
  uint8_t wind_turbulence;
} radicle_weather_parameters;

typedef struct radicle_weather_ambient {
  uint8_t directional[18];
  int32_t has_specular;
  radicle_byte_color specular;
  int32_t has_fresnel;
  float fresnel;
} radicle_weather_ambient;

typedef struct radicle_weather_sound {
  radicle_form_key sound;
  uint32_t type;
} radicle_weather_sound;

typedef struct radicle_weather_magic_slot {
  radicle_form_key spell;
  int32_t has_threshold;
  float threshold;
} radicle_weather_magic_slot;

typedef struct radicle_weather_info {
  const uint8_t* colors;
  size_t color_groups;
  size_t color_times;
  const float* fog_distances;
  size_t fog_distance_count;
  int32_t has_parameters;
  radicle_weather_parameters parameters;
  const char* const* cloud_textures;
  size_t cloud_texture_count;
  int32_t has_cloud_speed_x;
  uint8_t cloud_speed_x[32];
  int32_t has_cloud_speed_y;
  uint8_t cloud_speed_y[32];
  size_t cloud_color_layers;
  size_t cloud_color_times;
  const uint8_t* cloud_colors;
  const float* cloud_alphas;
  size_t cloud_alpha_count;
  int32_t has_disabled_cloud_layers;
  uint32_t disabled_cloud_layers;
  radicle_form_key precipitation;
  const radicle_weather_ambient* ambient;
  size_t ambient_count;
  void* internal;
  /* Invariant: the members below were appended in ABI 7.616 after internal so consumers built against 7.615 read every older member at the same offset. */
  int32_t has_max_cloud_layers;
  uint32_t max_cloud_layers;
  radicle_form_key visual_effect;
  const float* nam4;
  size_t nam4_count;
  const radicle_weather_sound* sounds;
  size_t sound_count;
  const radicle_form_key* sky_statics;
  size_t sky_static_count;
  const radicle_form_key* image_spaces;
  size_t image_space_count;
  const radicle_form_key* god_rays;
  size_t god_ray_count;
  radicle_form_key sun_glare_lens;
  const char* aurora_model;
  int32_t has_magic;
  radicle_weather_magic_slot lightning_strike;
  radicle_weather_magic_slot weather_activate;
  int32_t has_volatility_mult;
  float volatility_mult;
  int32_t has_visibility_mult;
  float visibility_mult;
} radicle_weather_info;

typedef struct radicle_static_part {
  radicle_form_key static_record;
  const radicle_static_placement* placements;
  size_t placement_count;
} radicle_static_part;

typedef struct radicle_static_collection {
  const radicle_static_part* parts;
  size_t part_count;
  void* internal;
} radicle_static_collection;

/* STAT MNAM; a slot is NULL when the record has fewer slots or the slot holds no mesh. */
typedef struct radicle_static_distant_lod {
  size_t level_count;
  const char* meshes[4];
} radicle_static_distant_lod;

typedef struct radicle_water_info {
  int32_t has_flags;
  uint8_t flags;
  int32_t has_visual;
  float fog_depth_amount;
  radicle_byte_color fog_shallow_color;
  radicle_byte_color fog_deep_color;
  float fog_color_shallow_range;
  float fog_color_deep_range;
  float fog_shallow_alpha;
  float fog_deep_alpha;
  float fog_alpha_shallow_range;
  float fog_alpha_deep_range;
  radicle_byte_color fog_underwater_color;
  float fog_underwater_amount;
  float fog_underwater_near;
  float fog_underwater_far;
  float normal_magnitude;
  float shallow_normal_falloff;
  float deep_normal_falloff;
  float reflectivity_amount;
  float fresnel_amount;
  float surface_effect_falloff;
  float displacement_force;
  float displacement_velocity;
  float displacement_falloff;
  float displacement_dampener;
  float displacement_starting_size;
  radicle_byte_color reflection_color;
  float sun_specular_power;
  float sun_specular_magnitude;
  float sun_sparkle_power;
  float sun_sparkle_magnitude;
  float interior_specular_radius;
  float interior_specular_brightness;
  float interior_specular_power;
  float noise_wind_direction[3];
  float noise_wind_speed[3];
  float noise_amplitude_scale[3];
  float noise_uv_scale[3];
  float noise_falloff[3];
  int32_t has_silt_amount;
  float silt_amount;
  int32_t has_silt_light_color;
  radicle_byte_color silt_light_color;
  int32_t has_silt_dark_color;
  radicle_byte_color silt_dark_color;
  int32_t has_screen_space_reflections;
  int32_t screen_space_reflections;
  const char* noise_textures[3];
  int32_t has_linear_velocity;
  float linear_velocity[3];
  int32_t has_angular_velocity;
  float angular_velocity[3];
} radicle_water_info;

typedef struct radicle_water_selection {
  radicle_form_key water;
  const radicle_record* record;
  int32_t uses_default_water;
  int32_t has_height;
  float height;
} radicle_water_selection;

typedef struct radicle_lighting_template_info {
  int32_t has_lighting;
  radicle_cell_lighting lighting;
  radicle_form_key god_rays;
} radicle_lighting_template_info;

RADICLE_API radicle_status radicle_light_get_info(const radicle_env* env,
                                                  const radicle_record* record,
                                                  radicle_light_info* out_info);
/* Constraint: flags must be the LIGH DATA flags word, and unnamed bits are ignored. */
RADICLE_API radicle_status radicle_light_describe_flags(uint32_t flags, radicle_light_flag_info* out_info);
/* Constraint: record must be an ALCH, ENCH, INGR or SPEL; rows are the effect block in stored order and the caller must free them with radicle_free_magic_effects. */
RADICLE_API radicle_status radicle_record_get_magic_effects(const radicle_env* env,
                                                            const radicle_record* record,
                                                            radicle_magic_effect** out_effects,
                                                            size_t* out_count);
RADICLE_API void radicle_free_magic_effects(radicle_magic_effect* effects);
RADICLE_API radicle_status radicle_add_on_node_get_info(const radicle_env* env,
                                                        const radicle_record* record,
                                                        radicle_add_on_node_info* out_info);
RADICLE_API radicle_status radicle_bendable_spline_get_info(const radicle_env* env,
                                                            const radicle_record* record,
                                                            radicle_bendable_spline_info* out_info);
RADICLE_API radicle_status radicle_layer_get_parent(const radicle_env* env,
                                                    const radicle_record* record,
                                                    radicle_form_key* out_parent);
RADICLE_API radicle_status radicle_lighting_template_get_info(const radicle_env* env,
                                                              const radicle_record* record,
                                                              radicle_lighting_template_info* out_info);
RADICLE_API radicle_status radicle_climate_decode(const radicle_env* env,
                                                  const radicle_record* record,
                                                  radicle_climate** out_climate);
RADICLE_API void radicle_climate_free(radicle_climate* climate);
typedef struct radicle_climate_timing_edit {
  uint8_t sunrise_begin;
  uint8_t sunrise_end;
  uint8_t sunset_begin;
  uint8_t sunset_end;
  uint8_t volatility;
  uint8_t moons_phase_length;
} radicle_climate_timing_edit;

RADICLE_API radicle_status radicle_plugin_set_climate_timing(radicle_plugin* plugin,
                                                             radicle_form_key key,
                                                             const radicle_climate_timing_edit* timing);
RADICLE_API radicle_status radicle_plugin_set_climate_weathers(radicle_plugin* plugin,
                                                               radicle_form_key key,
                                                               const radicle_climate_weather* weathers,
                                                               size_t weather_count);
RADICLE_API radicle_status radicle_plugin_set_weather_colors(radicle_plugin* plugin,
                                                             radicle_form_key key,
                                                             uint8_t group,
                                                             const radicle_byte_color* times,
                                                             size_t time_count);
RADICLE_API radicle_status radicle_plugin_set_weather_fog(radicle_plugin* plugin,
                                                          radicle_form_key key,
                                                          const float* distances,
                                                          size_t distance_count);
RADICLE_API radicle_status radicle_plugin_set_weather_transition(radicle_plugin* plugin,
                                                                 radicle_form_key key,
                                                                 uint8_t transition_delta);
RADICLE_API radicle_status radicle_climate_moon_phase(uint8_t moons_phase_length,
                                                      uint32_t days_passed,
                                                      int32_t* out_has_phase,
                                                      uint8_t* out_phase);
RADICLE_API radicle_status radicle_climate_volatility_hold_hours(uint8_t volatility,
                                                                 float multiplier,
                                                                 float duration_min,
                                                                 float duration_max,
                                                                 float* out_hours);
RADICLE_API radicle_status radicle_weather_transition_hours(uint8_t transition_delta,
                                                            float min_hours,
                                                            float max_hours,
                                                            float* out_hours);
RADICLE_API radicle_status radicle_weather_decode(const radicle_env* env,
                                                  const radicle_record* record,
                                                  radicle_weather_info** out_weather);
RADICLE_API void radicle_weather_free(radicle_weather_info* weather);
RADICLE_API radicle_status radicle_static_collection_decode(const radicle_env* env,
                                                            const radicle_record* record,
                                                            radicle_static_collection** out_collection);
RADICLE_API void radicle_static_collection_free(radicle_static_collection* collection);
RADICLE_API radicle_status radicle_static_get_distant_lod(const radicle_env* env,
                                                          const radicle_record* record,
                                                          radicle_static_distant_lod* out_lod);
RADICLE_API radicle_status radicle_activator_get_water_type(const radicle_env* env,
                                                            const radicle_record* record,
                                                            radicle_form_key* out_water);
RADICLE_API radicle_status radicle_water_get_info(const radicle_env* env,
                                                  const radicle_record* record,
                                                  radicle_water_info* out_info);
RADICLE_API radicle_status radicle_water_resolve(const radicle_env* env,
                                                 const radicle_record* record,
                                                 radicle_water_selection* out_selection);
/* Constraint: record must be a WRLD; out_climate is the winning CLMT of the worldspace's CNAM, following the parent chain while the parent-flags word has Use Climate Data (0x10), and NULL with RADICLE_STATUS_OK when none resolves. */
RADICLE_API radicle_status radicle_worldspace_resolve_climate(const radicle_env* env,
                                                              const radicle_record* record,
                                                              const radicle_record** out_climate);

RADICLE_API radicle_status radicle_record_payload_info(
    const radicle_env* env, const radicle_record* record,
    uint16_t* out_form_version, size_t* out_subrecord_count);
RADICLE_API radicle_status radicle_record_copy_subrecord(
    const radicle_env* env, const radicle_record* record, size_t index,
    uint8_t* out_signature, uint8_t** out_bytes, size_t* out_size,
    int32_t* out_extended_size);
RADICLE_API radicle_status radicle_record_resolve_form_id(
    const radicle_env* env, const radicle_record* record, uint32_t raw_form_id,
    radicle_form_key* out_key);
RADICLE_API radicle_status radicle_record_topic_children(
    const radicle_env* env, const radicle_record* record,
    const radicle_record*** out_records, size_t* out_count);
/* Requires a record of this environment and a scalar schema path of that record's type, such as "ALCH\Weight"; *out_text is nulled first and, on OK, is the text radicle_plugin_set_record_scalar_at accepts for the index-th occurrence of a numeric or bytes field, or the UTF-8 text radicle_plugin_set_record_string accepts for a string field, released with radicle_record_scalar_free. An unknown path, or an occurrence the record does not carry, returns NOT_FOUND with the detail in radicle_last_error; a field the payload cannot hold or a localized string returns INVALID_ARGUMENT. */
RADICLE_API radicle_status radicle_record_get_scalar(
    const radicle_env* env, const radicle_record* record, const char* path, size_t index,
    char** out_text);
RADICLE_API void radicle_record_scalar_free(char* text);
/* Constraint: top-level KWDA keys in stored order, null entries dropped here only; a QUST is INVALID_ARGUMENT because its alias blocks repeat KSIZ/KWDA; release with radicle_free_form_keys. */
typedef struct radicle_location_special_ref {
  radicle_form_key ref_type;
  radicle_form_key reference;
  radicle_form_key location;
  int16_t grid_x;
  int16_t grid_y;
  uint8_t is_added;
  uint8_t is_removed;
} radicle_location_special_ref;

typedef struct radicle_location_ref_types {
  const radicle_location_special_ref* special_refs;
  size_t special_ref_count;
  const radicle_form_key* removed_refs;
  size_t removed_ref_count;
  void* internal;
} radicle_location_ref_types;

RADICLE_API radicle_status radicle_record_keywords(const radicle_env* env, const radicle_record* record,
                                                   radicle_form_key** out_keys, size_t* out_count);
RADICLE_API radicle_status radicle_location_ref_types_decode(const radicle_env* env, const radicle_record* record,
                                                             const radicle_location_ref_types** out_refs);
RADICLE_API void radicle_location_ref_types_free(const radicle_location_ref_types* refs);

typedef enum radicle_imad_scalar_curve {
  RADICLE_IMAD_CURVE_BLUR_RADIUS = 0,
  RADICLE_IMAD_CURVE_DOUBLE_VISION_STRENGTH = 1,
  RADICLE_IMAD_CURVE_RADIAL_BLUR_STRENGTH = 2,
  RADICLE_IMAD_CURVE_RADIAL_BLUR_RAMP_UP = 3,
  RADICLE_IMAD_CURVE_RADIAL_BLUR_START = 4,
  RADICLE_IMAD_CURVE_RADIAL_BLUR_RAMP_DOWN = 5,
  RADICLE_IMAD_CURVE_RADIAL_BLUR_DOWN_START = 6,
  RADICLE_IMAD_CURVE_DOF_STRENGTH = 7,
  RADICLE_IMAD_CURVE_DOF_DISTANCE = 8,
  RADICLE_IMAD_CURVE_DOF_RANGE = 9,
  RADICLE_IMAD_CURVE_DOF_VIGNETTE_RADIUS = 10,
  RADICLE_IMAD_CURVE_DOF_VIGNETTE_STRENGTH = 11,
  RADICLE_IMAD_CURVE_MOTION_BLUR_STRENGTH = 12,
  RADICLE_IMAD_CURVE_HDR_EYE_ADAPT_SPEED_MULT = 13,
  RADICLE_IMAD_CURVE_HDR_EYE_ADAPT_SPEED_ADD = 14,
  RADICLE_IMAD_CURVE_HDR_BLOOM_BLUR_RADIUS_MULT = 15,
  RADICLE_IMAD_CURVE_HDR_BLOOM_BLUR_RADIUS_ADD = 16,
  RADICLE_IMAD_CURVE_HDR_BLOOM_THRESHOLD_MULT = 17,
  RADICLE_IMAD_CURVE_HDR_BLOOM_THRESHOLD_ADD = 18,
  RADICLE_IMAD_CURVE_HDR_BLOOM_SCALE_MULT = 19,
  RADICLE_IMAD_CURVE_HDR_BLOOM_SCALE_ADD = 20,
  RADICLE_IMAD_CURVE_HDR_TARGET_LUM_MIN_MULT = 21,
  RADICLE_IMAD_CURVE_HDR_TARGET_LUM_MIN_ADD = 22,
  RADICLE_IMAD_CURVE_HDR_TARGET_LUM_MAX_MULT = 23,
  RADICLE_IMAD_CURVE_HDR_TARGET_LUM_MAX_ADD = 24,
  RADICLE_IMAD_CURVE_HDR_SUNLIGHT_SCALE_MULT = 25,
  RADICLE_IMAD_CURVE_HDR_SUNLIGHT_SCALE_ADD = 26,
  RADICLE_IMAD_CURVE_HDR_SKY_SCALE_MULT = 27,
  RADICLE_IMAD_CURVE_HDR_SKY_SCALE_ADD = 28,
  RADICLE_IMAD_CURVE_HDR_UNUSED_8_MULT = 29,
  RADICLE_IMAD_CURVE_HDR_UNUSED_8_ADD = 30,
  RADICLE_IMAD_CURVE_HDR_UNUSED_9_MULT = 31,
  RADICLE_IMAD_CURVE_HDR_UNUSED_9_ADD = 32,
  RADICLE_IMAD_CURVE_HDR_UNUSED_10_MULT = 33,
  RADICLE_IMAD_CURVE_HDR_UNUSED_10_ADD = 34,
  RADICLE_IMAD_CURVE_HDR_UNUSED_11_MULT = 35,
  RADICLE_IMAD_CURVE_HDR_UNUSED_11_ADD = 36,
  RADICLE_IMAD_CURVE_HDR_UNUSED_12_MULT = 37,
  RADICLE_IMAD_CURVE_HDR_UNUSED_12_ADD = 38,
  RADICLE_IMAD_CURVE_HDR_UNUSED_13_MULT = 39,
  RADICLE_IMAD_CURVE_HDR_UNUSED_13_ADD = 40,
  RADICLE_IMAD_CURVE_HDR_UNUSED_14_MULT = 41,
  RADICLE_IMAD_CURVE_HDR_UNUSED_14_ADD = 42,
  RADICLE_IMAD_CURVE_HDR_UNUSED_15_MULT = 43,
  RADICLE_IMAD_CURVE_HDR_UNUSED_15_ADD = 44,
  RADICLE_IMAD_CURVE_HDR_UNUSED_16_MULT = 45,
  RADICLE_IMAD_CURVE_HDR_UNUSED_16_ADD = 46,
  RADICLE_IMAD_CURVE_CINEMATIC_SATURATION_MULT = 47,
  RADICLE_IMAD_CURVE_CINEMATIC_SATURATION_ADD = 48,
  RADICLE_IMAD_CURVE_CINEMATIC_BRIGHTNESS_MULT = 49,
  RADICLE_IMAD_CURVE_CINEMATIC_BRIGHTNESS_ADD = 50,
  RADICLE_IMAD_CURVE_CINEMATIC_CONTRAST_MULT = 51,
  RADICLE_IMAD_CURVE_CINEMATIC_CONTRAST_ADD = 52,
  RADICLE_IMAD_CURVE_CINEMATIC_UNUSED_MULT = 53,
  RADICLE_IMAD_CURVE_CINEMATIC_UNUSED_ADD = 54
} radicle_imad_scalar_curve;

typedef struct radicle_imad_scalar_key {
  float time;
  float value;
} radicle_imad_scalar_key;

typedef struct radicle_imad_color_key {
  float time;
  float r;
  float g;
  float b;
  float a;
} radicle_imad_color_key;

typedef struct radicle_imad_color_sample {
  float r;
  float g;
  float b;
  float a;
} radicle_imad_color_sample;

typedef struct radicle_imad_scalar_curve_data {
  radicle_imad_scalar_curve curve;
  const radicle_imad_scalar_key* keys;
  size_t key_count;
} radicle_imad_scalar_curve_data;

typedef struct radicle_image_space_modifier {
  int32_t has_data;
  uint32_t animatable_flags;
  int32_t animatable;
  float duration;
  uint32_t radial_blur_use_target;
  float radial_blur_center[2];
  uint8_t dof_use_target;
  uint8_t dof_flags;
  const radicle_imad_color_key* tint_keys;
  size_t tint_key_count;
  const radicle_imad_color_key* fade_keys;
  size_t fade_key_count;
  const radicle_imad_scalar_curve_data* scalar_curves;
  size_t scalar_curve_count;
  void* internal;
} radicle_image_space_modifier;

/* Constraint: record must be an IMAD; release with radicle_image_space_modifier_free. */
RADICLE_API radicle_status radicle_image_space_modifier_decode(
    const radicle_env* env,
    const radicle_record* record,
    radicle_image_space_modifier** out_modifier);
RADICLE_API void radicle_image_space_modifier_free(radicle_image_space_modifier* modifier);
RADICLE_API radicle_status radicle_imad_eval_scalar(
    const radicle_imad_scalar_key* keys,
    size_t key_count,
    float time,
    float default_value,
    float* out_value);
RADICLE_API radicle_status radicle_imad_eval_color(
    const radicle_imad_color_key* keys,
    size_t key_count,
    float time,
    radicle_imad_color_sample default_color,
    radicle_imad_color_sample* out_color);

typedef struct radicle_power_connection_link {
  radicle_form_key ref_a;
  radicle_form_key ref_b;
  radicle_form_key ref_c;
} radicle_power_connection_link;

typedef struct radicle_power_spline {
  radicle_form_key reference;
  radicle_form_key base;
  int32_t has_placement;
  float position[3];
  float rotation[3];
  float scale;
  int32_t has_spline;
  float slack;
  float thickness;
  float half_extents[3];
  int32_t has_wind_detached_end;
  int32_t wind_detached_end;
  int32_t has_endpoints;
  float start_point[3];
  float end_point[3];
  int32_t has_base_spline;
  radicle_bendable_spline_info base_spline;
  const radicle_linked_ref* linked_refs;
  size_t linked_ref_count;
  const radicle_power_connection_link* power_links;
  size_t power_link_count;
  void* internal;
} radicle_power_spline;

typedef struct radicle_workshop_bounds {
  radicle_form_key reference;
  radicle_form_key base;
  radicle_form_key location_reference;
  int32_t has_placement;
  float position[3];
  float rotation[3];
  float scale;
  int32_t has_primitive;
  float primitive_bounds[3];
  float primitive_color[4];
  uint32_t primitive_type;
  const radicle_linked_ref* linked_refs;
  size_t linked_ref_count;
  const radicle_form_key* xpri_refs;
  size_t xpri_ref_count;
  const radicle_power_connection_link* power_links;
  size_t power_link_count;
  int32_t has_linked_build_bounds;
  radicle_form_key linked_build_ref;
  float linked_build_position[3];
  float linked_build_rotation[3];
  float linked_build_bounds[3];
  uint32_t linked_build_primitive_type;
  void* internal;
} radicle_workshop_bounds;

typedef struct radicle_activator_property {
  radicle_form_key actor_value;
  float value;
} radicle_activator_property;

typedef struct radicle_activator_metadata {
  int32_t has_flags;
  uint16_t flags;
  int32_t has_marker_color;
  radicle_byte_color marker_color;
  radicle_form_key water_type;
  radicle_form_key looping_sound;
  radicle_form_key activate_sound;
  radicle_form_key keyword;
  const char* activate_text;
  const char* model;
  const radicle_form_key* keywords;
  size_t keyword_count;
  const radicle_activator_property* properties;
  size_t property_count;
  void* internal;
} radicle_activator_metadata;

/* Constraint: record must be a placed reference in env; returns RADICLE_STATUS_NOT_FOUND when no XBSD/XWPN/BNDS spline data is present. Release with radicle_power_spline_free. */
RADICLE_API radicle_status radicle_power_spline_decode(const radicle_env* env, const radicle_record* record, radicle_power_spline** out_spline);
RADICLE_API void radicle_power_spline_free(radicle_power_spline* spline);

/* Constraint: record must be a placed reference in env; release with radicle_workshop_bounds_free. */
RADICLE_API radicle_status radicle_workshop_bounds_decode(const radicle_env* env, const radicle_record* record, radicle_workshop_bounds** out_bounds);
RADICLE_API void radicle_workshop_bounds_free(radicle_workshop_bounds* bounds);

/* Constraint: record must be an ACTI in env; release with radicle_activator_metadata_free. */
RADICLE_API radicle_status radicle_activator_metadata_decode(const radicle_env* env, const radicle_record* record, radicle_activator_metadata** out_metadata);
RADICLE_API void radicle_activator_metadata_free(radicle_activator_metadata* metadata);

/* Constraint: record must be an IMGS; release with radicle_image_space_free. */
typedef struct radicle_image_space {
  int32_t has_hdr;
  float hdr_eye_adapt_speed;
  float hdr_tonemap_e;
  float hdr_bloom_threshold;
  float hdr_bloom_scale;
  float hdr_auto_exposure_max;
  float hdr_auto_exposure_min;
  float hdr_sunlight_scale;
  float hdr_sky_scale;
  float hdr_middle_gray;
  int32_t has_cinematic;
  float cinematic_saturation;
  float cinematic_brightness;
  float cinematic_contrast;
  int32_t has_tint;
  float tint_amount;
  float tint_r;
  float tint_g;
  float tint_b;
  int32_t has_dof;
  float dof_strength;
  float dof_distance;
  float dof_range;
  uint16_t dof_sky_blur_radius;
  float dof_vignette_radius;
  float dof_vignette_strength;
  const char* lut;
  void* internal;
} radicle_image_space;

RADICLE_API radicle_status radicle_image_space_decode(
    const radicle_env* env,
    const radicle_record* record,
    radicle_image_space** out_image_space);
RADICLE_API void radicle_image_space_free(radicle_image_space* image_space);

/* Constraint: record must be an MGEF; associated_item is resolved only when has_associated_item_form is 1; release with radicle_magic_effect_free. */
typedef struct radicle_magic_effect_info {
  radicle_form_key record;
  const char* editor_id;
  radicle_name_kind full_name_kind;
  const char* full_name;
  uint32_t full_name_string_id;
  radicle_name_kind description_kind;
  const char* description;
  uint32_t description_string_id;
  uint8_t has_data;
  uint32_t flags;
  float base_cost;
  uint32_t associated_item_raw;
  uint8_t has_associated_item_form;
  radicle_form_key associated_item;
  int32_t magic_skill;
  radicle_form_key resist_value;
  uint32_t counter_effect_count;
  radicle_form_key casting_light;
  float taper_weight;
  radicle_form_key hit_shader;
  radicle_form_key enchant_shader;
  uint32_t minimum_skill_level;
  uint32_t spellmaking_area;
  float spellmaking_casting_time;
  float taper_curve;
  float taper_duration;
  float second_av_weight;
  uint32_t archetype;
  radicle_form_key actor_value;
  radicle_form_key projectile;
  radicle_form_key explosion;
  uint32_t casting_type;
  uint32_t delivery;
  radicle_form_key second_actor_value;
  radicle_form_key casting_art;
  radicle_form_key hit_effect_art;
  radicle_form_key impact_data;
  float skill_usage_multiplier;
  radicle_form_key dual_casting_art;
  float dual_casting_scale;
  radicle_form_key enchant_art;
  radicle_form_key hit_visuals;
  radicle_form_key enchant_visuals;
  radicle_form_key equip_ability;
  radicle_form_key image_space_modifier;
  radicle_form_key perk_to_apply;
  uint32_t casting_sound_level;
  float script_effect_ai_score;
  float script_effect_ai_delay_time;
  const radicle_form_key* keywords;
  size_t keyword_count;
  void* internal;
} radicle_magic_effect_info;

RADICLE_API radicle_status radicle_magic_effect_decode(const radicle_env* env,
                                                       const radicle_record* record,
                                                       radicle_magic_effect_info** out_info);
RADICLE_API void radicle_magic_effect_free(radicle_magic_effect_info* info);

typedef struct radicle_armor_resistance_entry {
  radicle_form_key damage_type;
  uint32_t amount;
} radicle_armor_resistance_entry;

/* Constraint: record must be an ARMO; armor_rating is read from FNAM (or DNAM fallback); release with radicle_armor_resistance_free. */
typedef struct radicle_armor_resistance_info {
  radicle_form_key record;
  const char* editor_id;
  uint8_t has_data;
  int32_t value;
  float weight;
  uint32_t health;
  uint8_t has_armor_rating;
  uint32_t armor_rating;
  uint16_t base_addon_index;
  uint8_t stagger_rating;
  uint8_t has_biped_flags;
  uint32_t biped_slot_flags;
  uint8_t has_instance_naming;
  radicle_form_key instance_naming;
  const radicle_armor_resistance_entry* resistances;
  size_t resistance_count;
  const radicle_form_key* keywords;
  size_t keyword_count;
  void* internal;
} radicle_armor_resistance_info;

RADICLE_API radicle_status radicle_armor_resistance_decode(
    const radicle_env* env,
    const radicle_record* record,
    radicle_armor_resistance_info** out_info);
RADICLE_API void radicle_armor_resistance_free(radicle_armor_resistance_info* info);

typedef enum radicle_workshop_recipe_kind {
  RADICLE_WORKSHOP_RECIPE_UNKNOWN = 0,
  RADICLE_WORKSHOP_RECIPE_BUILD = 1,
  RADICLE_WORKSHOP_RECIPE_SCRAP = 2
} radicle_workshop_recipe_kind;

typedef struct radicle_workshop_component_cost {
  radicle_form_key component;
  uint32_t count;
} radicle_workshop_component_cost;

/* Constraint: record must be a COBJ; release with radicle_workshop_recipe_free. */
typedef struct radicle_workshop_recipe {
  radicle_form_key cobj;
  radicle_workshop_recipe_kind kind;
  radicle_form_key workbench_keyword;
  radicle_form_key created_object;
  int32_t has_created_count;
  uint16_t created_count;
  int32_t has_priority;
  uint16_t priority;
  radicle_name_kind description_kind;
  const char* description;
  uint32_t description_string_id;
  const radicle_form_key* category_keywords;
  size_t category_keyword_count;
  const radicle_workshop_component_cost* components;
  size_t component_count;
  size_t condition_count;
  void* internal;
} radicle_workshop_recipe;

/* Constraint: record must be a STAT; release with radicle_workshop_static_free. */
typedef struct radicle_workshop_static_info {
  radicle_form_key stat;
  int32_t has_bounds;
  int16_t bounds_min[3];
  int16_t bounds_max[3];
  const char* model;
  int32_t has_max_angle;
  float max_angle;
  radicle_form_key directional_material;
  radicle_form_key preview_transform;
  uint8_t can_scrap;
  uint8_t can_store;
  uint8_t can_move;
  uint8_t can_be_powered;
  uint8_t has_snap_behavior;
  const radicle_form_key* keywords;
  size_t keyword_count;
  const radicle_activator_property* properties;
  size_t property_count;
  void* internal;
} radicle_workshop_static_info;

/* Constraint: record must be a KYWD; release with radicle_workshop_keyword_free. */
typedef struct radicle_workshop_keyword_info {
  radicle_form_key kywd;
  const char* editor_id;
  radicle_name_kind full_name_kind;
  const char* full_name;
  uint32_t full_name_string_id;
  const char* notes;
  const char* legacy_display_name;
  int32_t has_color;
  uint8_t color_rgba[4];
  int32_t has_keyword_type;
  uint32_t keyword_type;
  void* internal;
} radicle_workshop_keyword_info;

/* Constraint: decoded from environment workshop budget GMSTs; plain struct, nothing to free. */
typedef struct radicle_workshop_budget {
  uint32_t max_triangles;
  uint32_t max_draws;
  uint32_t triangles_used;
  uint32_t draws_used;
  float percent_used;
  uint8_t over_budget;
  uint32_t gmst_override_mask;
} radicle_workshop_budget;

RADICLE_API radicle_status radicle_workshop_recipe_decode(
    const radicle_env* env,
    const radicle_record* record,
    const radicle_workshop_recipe** out_recipe);
RADICLE_API void radicle_workshop_recipe_free(const radicle_workshop_recipe* recipe);

RADICLE_API radicle_status radicle_workshop_static_decode(
    const radicle_env* env,
    const radicle_record* record,
    const radicle_workshop_static_info** out_info);
RADICLE_API void radicle_workshop_static_free(const radicle_workshop_static_info* info);

RADICLE_API radicle_status radicle_workshop_keyword_decode(
    const radicle_env* env,
    const radicle_record* record,
    const radicle_workshop_keyword_info** out_info);
RADICLE_API void radicle_workshop_keyword_free(const radicle_workshop_keyword_info* info);

RADICLE_API radicle_status radicle_workshop_budget_decode(
    const radicle_env* env,
    uint32_t triangles_used,
    uint32_t draws_used,
    radicle_workshop_budget* out_budget);

#ifdef __cplusplus
}
#endif
