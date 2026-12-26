#pragma once

#include "fo4/c_api.h"
#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct radicle_effect_record radicle_effect_record;

/* Invariant: strings stay valid until radicle_effect_record_free; links stay valid while env lives. */
typedef struct radicle_effect_record_info {
  const char* signature;
  const char* editor_id;
  size_t field_count;
  size_t link_count;
  size_t text_count;
} radicle_effect_record_info;

/* Invariant: values holds count doubles; scalars have count 1, vectors flatten in file order, absent optionals omit. */
typedef struct radicle_effect_field {
  const char* name;
  const double* values;
  size_t count;
} radicle_effect_field;

/* Invariant: key is null when the record stores a null FormID; a name repeats once per entry for list members. */
typedef struct radicle_effect_link {
  const char* name;
  radicle_form_key key;
} radicle_effect_link;

typedef struct radicle_effect_text {
  const char* name;
  const char* value;
} radicle_effect_text;

/* Constraint: record must be IPCT/IPDS/EXPL/PROJ/ARTO/EFSH/HAZD of env; invalid payload sizes return PARSE_ERROR. */
RADICLE_API radicle_status radicle_effect_record_decode(const radicle_env* env, const radicle_record* record,
                                                        radicle_effect_record** out_decoded);
RADICLE_API void radicle_effect_record_free(radicle_effect_record* decoded);
RADICLE_API radicle_status radicle_effect_record_info_get(const radicle_effect_record* decoded,
                                                          radicle_effect_record_info* out_info);
RADICLE_API radicle_status radicle_effect_record_field(const radicle_effect_record* decoded, size_t index,
                                                       radicle_effect_field* out_field);
RADICLE_API radicle_status radicle_effect_record_link(const radicle_effect_record* decoded, size_t index,
                                                      radicle_effect_link* out_link);
RADICLE_API radicle_status radicle_effect_record_text(const radicle_effect_record* decoded, size_t index,
                                                      radicle_effect_text* out_text);

/* Invariant: returned structs stay valid until the matching radicle_*_free; links stay valid while env lives. */
typedef struct radicle_impact_decal_info {
  float min_width;
  float max_width;
  float min_height;
  float max_height;
  float depth;
  float shininess;
  float parallax_scale;
  uint8_t parallax_passes;
  uint8_t flags;
  uint8_t color_red;
  uint8_t color_green;
  uint8_t color_blue;
  int32_t parallax;
  int32_t alpha_blending;
  int32_t alpha_testing;
  int32_t no_subtextures;
} radicle_impact_decal_info;

typedef struct radicle_impact_info {
  const char* editor_id;
  const char* model;
  int32_t has_model_color_remapping;
  float model_color_remapping;
  radicle_form_key material_swap;
  float effect_duration;
  uint32_t effect_orientation;
  float angle_threshold;
  float placement_radius;
  uint32_t sound_level;
  uint8_t flags;
  uint8_t impact_result;
  int32_t has_decal;
  radicle_impact_decal_info decal;
  radicle_form_key texture_set;
  radicle_form_key secondary_texture_set;
  radicle_form_key sound1;
  radicle_form_key sound2;
  radicle_form_key hazard;
  radicle_form_key footstep_explosion;
  int32_t has_footstep_particle_max_distance;
  float footstep_particle_max_distance;
  void* internal;
} radicle_impact_info;

typedef struct radicle_impact_data_set_entry {
  radicle_form_key material_type;
  radicle_form_key impact;
} radicle_impact_data_set_entry;

typedef struct radicle_impact_data_set_info {
  const char* editor_id;
  const radicle_impact_data_set_entry* entries;
  size_t entry_count;
  void* internal;
} radicle_impact_data_set_info;

typedef struct radicle_art_object_info {
  const char* editor_id;
  int16_t bounds[6];
  const char* model;
  int32_t has_art_type;
  uint32_t art_type;
  int32_t has_color_remapping;
  float color_remapping;
  radicle_form_key material_swap;
  radicle_form_key preview_transform;
  void* internal;
} radicle_art_object_info;

typedef struct radicle_effect_shader_info {
  const char* editor_id;
  const char* fill_texture;
  const char* particle_shader_texture;
  const char* holes_texture;
  const char* membrane_palette_texture;
  const char* particle_palette_texture;
  const char* model;
  uint32_t membrane_source_blend;
  uint32_t membrane_blend_op;
  uint32_t membrane_z_test;
  uint8_t fill_color_key1[3];
  float fill_alpha_fade_in;
  float fill_full_alpha_time;
  float fill_alpha_fade_out;
  float fill_persistent_alpha_ratio;
  float fill_alpha_pulse_amplitude;
  float fill_alpha_pulse_frequency;
  float fill_anim_speed_u;
  float fill_anim_speed_v;
  float edge_falloff;
  uint8_t edge_color[3];
  float edge_alpha_fade_in;
  float edge_full_alpha_time;
  float edge_alpha_fade_out;
  float edge_persistent_alpha_ratio;
  float edge_alpha_pulse_amplitude;
  float edge_alpha_pulse_frequency;
  float fill_full_alpha_ratio;
  float edge_full_alpha_ratio;
  uint32_t membrane_dest_blend;
  float holes_start_time;
  float holes_end_time;
  float holes_start_value;
  float holes_end_value;
  uint8_t fill_color_key2[3];
  uint8_t fill_color_key3[3];
  uint8_t unknown_byte;
  float fill_color_scale[3];
  float fill_color_time[3];
  uint32_t flags;
  float fill_texture_scale_u;
  float fill_texture_scale_v;
  void* internal;
} radicle_effect_shader_info;

typedef struct radicle_god_rays_info {
  const char* editor_id;
  float back_color[3];
  float forward_color[3];
  float intensity;
  float air_color_scale;
  float back_color_scale;
  float forward_color_scale;
  float back_phase;
  float air_color[3];
  float forward_phase;
  void* internal;
} radicle_god_rays_info;

typedef struct radicle_volumetric_lighting_info {
  const char* editor_id;
  int32_t has_intensity;
  float intensity;
  int32_t has_custom_color_contribution;
  float custom_color_contribution;
  int32_t has_color;
  float color[3];
  int32_t has_density_contribution;
  float density_contribution;
  int32_t has_density_size;
  float density_size;
  int32_t has_density_wind_speed;
  float density_wind_speed;
  int32_t has_density_falling_speed;
  float density_falling_speed;
  int32_t has_phase_contribution;
  float phase_contribution;
  int32_t has_phase_scattering;
  float phase_scattering;
  int32_t has_falloff_range_factor;
  float falloff_range_factor;
  int32_t has_noise_contribution;
  float noise_contribution;
  void* internal;
} radicle_volumetric_lighting_info;

RADICLE_API radicle_status radicle_impact_decode(const radicle_env* env, const radicle_record* record,
                                                 radicle_impact_info** out_info);
RADICLE_API void radicle_impact_free(radicle_impact_info* info);

RADICLE_API radicle_status radicle_impact_data_set_decode(const radicle_env* env, const radicle_record* record,
                                                          radicle_impact_data_set_info** out_info);
RADICLE_API void radicle_impact_data_set_free(radicle_impact_data_set_info* info);
/* Constraint: returns RADICLE_STATUS_NOT_FOUND when material_type is not mapped in data_set. */
RADICLE_API radicle_status radicle_impact_data_set_find_impact(const radicle_impact_data_set_info* data_set,
                                                               radicle_form_key material_type,
                                                               radicle_form_key* out_impact);

RADICLE_API radicle_status radicle_art_object_decode(const radicle_env* env, const radicle_record* record,
                                                     radicle_art_object_info** out_info);
RADICLE_API void radicle_art_object_free(radicle_art_object_info* info);

RADICLE_API radicle_status radicle_effect_shader_decode(const radicle_env* env, const radicle_record* record,
                                                        radicle_effect_shader_info** out_info);
RADICLE_API void radicle_effect_shader_free(radicle_effect_shader_info* info);

RADICLE_API radicle_status radicle_god_rays_decode(const radicle_env* env, const radicle_record* record,
                                                   radicle_god_rays_info** out_info);
RADICLE_API void radicle_god_rays_free(radicle_god_rays_info* info);

/* Constraint: time_slot must be 0..7; returns RADICLE_STATUS_NOT_FOUND when WGDR or target GDRY is absent. */
RADICLE_API radicle_status radicle_weather_god_rays_decode(const radicle_env* env, const radicle_record* weather_record,
                                                           size_t time_slot, radicle_god_rays_info** out_info);

RADICLE_API radicle_status radicle_volumetric_lighting_decode(const radicle_env* env, const radicle_record* record,
                                                              radicle_volumetric_lighting_info** out_info);
RADICLE_API void radicle_volumetric_lighting_free(radicle_volumetric_lighting_info* info);

/* Constraint: record must be a DMGT; first DNAM entry only; NOT_FOUND when it names no loaded AVIF (before form version 78 the index maps to the Fallout4.esm AVIF at 0x2BC + index); *out_key is written only on OK. */
RADICLE_API radicle_status radicle_damage_type_actor_value(const radicle_env* env, const radicle_record* record,
                                                           radicle_form_key* out_key);

#ifdef __cplusplus
}
#endif
