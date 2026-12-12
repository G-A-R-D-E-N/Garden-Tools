#pragma once

#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct radicle_sound_playback {
  int8_t frequency_shift;
  int8_t frequency_variance;
  uint8_t priority;
  uint8_t db_variance;
  uint16_t attenuation_hundredths;
} radicle_sound_playback;

typedef struct radicle_sound_file {
  const char* path;
} radicle_sound_file;

typedef struct radicle_sound_rate_file {
  uint32_t rpm;
  const char* path;
} radicle_sound_rate_file;

typedef struct radicle_sound_descriptor {
  int32_t has_kind;
  uint32_t kind;
  radicle_form_key category;
  radicle_form_key alternate;
  radicle_form_key output_model;
  radicle_form_key base_descriptor;
  const radicle_form_key* descriptors;
  size_t descriptor_count;
  const radicle_sound_file* files;
  size_t file_count;
  int32_t has_controls;
  uint8_t controls[4];
  int32_t has_playback;
  radicle_sound_playback playback;
  const radicle_sound_rate_file* rate_files;
  size_t rate_file_count;
  void* internal;
} radicle_sound_descriptor;

typedef struct radicle_sound_marker_info {
  radicle_form_key descriptor;
  int32_t has_repeat;
  float min_time;
  float max_time;
  int32_t has_stackable;
  uint8_t stackable;
} radicle_sound_marker_info;

typedef struct radicle_music_type {
  int32_t has_flags;
  uint32_t flags;
  int32_t has_priority;
  uint16_t priority;
  uint16_t ducking_hundredths;
  int32_t has_fade_duration;
  float fade_duration;
  const radicle_form_key* tracks;
  size_t track_count;
  void* internal;
} radicle_music_type;

typedef struct radicle_footstep_info {
  radicle_form_key impact_set;
  const char* tag;
} radicle_footstep_info;

typedef struct radicle_footstep_set {
  uint32_t counts[5];
  const radicle_form_key* steps;
  size_t step_count;
  void* internal;
} radicle_footstep_set;

typedef struct radicle_sound_file_list {
  const radicle_sound_file* files;
  size_t file_count;
  void* internal;
} radicle_sound_file_list;

RADICLE_API radicle_status radicle_sound_descriptor_decode(const radicle_env* env, const radicle_record* record,
                                                           const radicle_sound_descriptor** out_descriptor);
RADICLE_API void radicle_sound_descriptor_free(const radicle_sound_descriptor* descriptor);
RADICLE_API radicle_status radicle_sound_marker_get_info(const radicle_env* env, const radicle_record* record,
                                                        radicle_sound_marker_info* out_info);
RADICLE_API radicle_status radicle_music_type_decode(const radicle_env* env, const radicle_record* record,
                                                     const radicle_music_type** out_music);
RADICLE_API void radicle_music_type_free(const radicle_music_type* music);
RADICLE_API radicle_status radicle_footstep_get_info(const radicle_env* env, const radicle_record* record,
                                                   radicle_footstep_info* out_info);
RADICLE_API radicle_status radicle_footstep_set_decode(const radicle_env* env, const radicle_record* record,
                                                      const radicle_footstep_set** out_set);
RADICLE_API void radicle_footstep_set_free(const radicle_footstep_set* set);
RADICLE_API radicle_status radicle_sound_resolve_files(const radicle_env* env, const radicle_record* record,
                                                      const radicle_sound_file_list** out_list);
RADICLE_API void radicle_sound_file_list_free(const radicle_sound_file_list* list);
RADICLE_API radicle_status radicle_sound_select_rate_file(const radicle_sound_rate_file* rate_files,
                                                          size_t rate_file_count, uint32_t rpm,
                                                          int32_t* out_has_index, size_t* out_index);
RADICLE_API radicle_status radicle_sound_select_standard_file(size_t count, size_t draw_index, int32_t has_previous,
                                                              size_t previous_index, size_t* out_index);
RADICLE_API radicle_status radicle_sound_frequency_factor(int8_t frequency_shift, double* out_factor);
RADICLE_API radicle_status radicle_sound_is_looping(uint8_t loop_control, int32_t* out_looping);
RADICLE_API radicle_status radicle_sound_sidechain_send(uint8_t sidechain_control, double* out_send);
RADICLE_API radicle_status radicle_sound_small_rumble_send(uint8_t rumble_control, double* out_send);
RADICLE_API radicle_status radicle_sound_big_rumble_send(uint8_t rumble_control, double* out_send);

/* out_pcm is malloc'd and the caller must release it with radicle_free_bytes. */
RADICLE_API radicle_status radicle_audio_decode_xwma(const uint8_t* bytes,
                                                     size_t size,
                                                     uint8_t** out_pcm,
                                                     size_t* out_pcm_size,
                                                     uint32_t* out_sample_rate,
                                                     uint16_t* out_channels,
                                                     size_t* out_bad_packets);

/* Invariant: samples are 8-bit unsigned or 16-bit signed little-endian in whole frames and container is 0 WAV, 1 xWMA, 2 FUZ; out_pcm and out_path are malloc'd and released with radicle_free_bytes; read_sound answers NOT_FOUND when no tried path resolves. */
RADICLE_API radicle_status radicle_audio_decode_sound(const uint8_t* bytes,
                                                      size_t size,
                                                      uint8_t** out_pcm,
                                                      size_t* out_pcm_size,
                                                      uint32_t* out_sample_rate,
                                                      uint16_t* out_channels,
                                                      uint16_t* out_bits_per_sample,
                                                      int32_t* out_container,
                                                      size_t* out_bad_packets);

RADICLE_API radicle_status radicle_assets_read_sound(const radicle_assets* assets,
                                                     const char* name,
                                                     uint8_t** out_path,
                                                     size_t* out_path_size,
                                                     uint8_t** out_pcm,
                                                     size_t* out_pcm_size,
                                                     uint32_t* out_sample_rate,
                                                     uint16_t* out_channels,
                                                     uint16_t* out_bits_per_sample,
                                                     int32_t* out_container,
                                                     size_t* out_bad_packets);

/* Invariant: out_weights is frame-major, frame_count * (phoneme_count + modifier_count) floats, released with radicle_free_floats. */
RADICLE_API radicle_status radicle_audio_decode_lip(const uint8_t* bytes,
                                                    size_t size,
                                                    uint32_t* out_frame_count,
                                                    int32_t* out_preroll_frames,
                                                    uint32_t* out_phoneme_count,
                                                    uint32_t* out_modifier_count,
                                                    float** out_weights,
                                                    size_t* out_weight_count);

/* Invariant: a TOM3 block, bare or in a FUZE, answers frame_count * morph_count frame-major floats in [0, 1] for radicle_lip_face_morph_name; any other block answers OK with zero counts and NULL weights. Requires radicle_free_floats on out_weights. */
RADICLE_API radicle_status radicle_audio_decode_face_lip(const uint8_t* bytes,
                                                         size_t size,
                                                         uint32_t* out_frame_count,
                                                         uint32_t* out_morph_count,
                                                         float** out_weights,
                                                         size_t* out_weight_count);

/* Invariant: slots 0 to 48 are the head .tri morph names in TOM3 column order; the name is static NUL-terminated text that is never freed. */
RADICLE_API radicle_status radicle_lip_face_morph_name(uint32_t slot, const char** out_name);

/* Invariant: slots 0 to 42 are the LIP phonemes in file order, slot 40 is SIL; the name is static NUL-terminated text that is never freed. */
RADICLE_API radicle_status radicle_lip_phoneme_name(uint32_t slot, const char** out_name);

/* Constraint: a slot maps to head .tri morphs through the RACE phoneme weight table and an authored viseme recipe; slots with an all-zero PHWT row answer a count of 0. */
RADICLE_API radicle_status radicle_lip_slot_morph_count(uint32_t slot, size_t* out_count);

/* Invariant: the morph name is static NUL-terminated text, the weight is in [0, 1], and index is below radicle_lip_slot_morph_count. */
RADICLE_API radicle_status radicle_lip_slot_morph(uint32_t slot,
                                                  size_t index,
                                                  const char** out_morph,
                                                  float* out_weight);

/* Requires radicle_free_bytes on out_path; NULL or empty language, variant and extension take the defaults. */
RADICLE_API radicle_status radicle_audio_format_voice_path(const char* plugin,
                                                           const char* voice_type,
                                                           uint32_t info_form_id,
                                                           uint32_t response_index,
                                                           const char* language,
                                                           const char* variant,
                                                           const char* extension,
                                                           uint8_t** out_path,
                                                           size_t* out_size);

RADICLE_API radicle_status radicle_plugin_add_sound_file(radicle_plugin* plugin, radicle_form_key key,
                                                         const char* file, size_t* out_file_index);
RADICLE_API radicle_status radicle_plugin_remove_sound_file(radicle_plugin* plugin, radicle_form_key key,
                                                            size_t file_index);
RADICLE_API radicle_status radicle_plugin_set_sound_file(radicle_plugin* plugin, radicle_form_key key,
                                                         size_t file_index, const char* file);
RADICLE_API radicle_status radicle_plugin_add_sound_base_link(radicle_plugin* plugin, radicle_form_key key,
                                                              radicle_form_key target);
RADICLE_API radicle_status radicle_plugin_remove_sound_base_link(radicle_plugin* plugin, radicle_form_key key);
RADICLE_API radicle_status radicle_plugin_create_sound_record(radicle_plugin* plugin, const char* signature,
                                                              const char* editor_id_utf8,
                                                              radicle_form_key* out_key);

/* Constraint: record must be an SNCT; release with radicle_sound_category_free. */
typedef struct radicle_sound_category_info {
  radicle_name_kind full_name_kind;
  const char* full_name;
  uint32_t full_name_string_id;
  int32_t has_flags;
  uint32_t flags;
  radicle_form_key parent_category;
  radicle_form_key menu_slider_category;
  int32_t has_static_volume;
  uint16_t static_volume_raw;
  float static_volume_multiplier;
  int32_t has_default_menu_value;
  uint16_t default_menu_value_raw;
  float default_menu_value;
  int32_t has_min_frequency_multiplier;
  float min_frequency_multiplier;
  int32_t has_sidechain_target_multiplier;
  float sidechain_target_multiplier;
  void* internal;
} radicle_sound_category_info;

RADICLE_API radicle_status radicle_sound_category_decode(
    const radicle_env* env,
    const radicle_record* record,
    const radicle_sound_category_info** out_info);
RADICLE_API void radicle_sound_category_free(const radicle_sound_category_info* info);

/* Constraint: record must be a MUST; release with radicle_music_track_free. */
typedef struct radicle_music_track_info {
  int32_t has_track_type;
  uint32_t track_type;
  int32_t has_duration;
  float duration;
  int32_t has_fade_out;
  float fade_out;
  const char* track_file;
  const char* finale_file;
  int32_t has_loop;
  float loop_begins;
  float loop_ends;
  uint32_t loop_count;
  const float* cue_points;
  size_t cue_point_count;
  const radicle_form_key* subtracks;
  size_t subtrack_count;
  size_t condition_count;
  void* internal;
} radicle_music_track_info;

RADICLE_API radicle_status radicle_music_track_decode(
    const radicle_env* env,
    const radicle_record* record,
    const radicle_music_track_info** out_info);
RADICLE_API void radicle_music_track_free(const radicle_music_track_info* info);

typedef struct radicle_reverb_info {
  int32_t has_data;
  uint16_t decay_time;
  uint16_t hf_reference;
  int8_t room_filter;
  int8_t room_hf_filter;
  int8_t reflections;
  int8_t reverb_amp;
  uint8_t decay_hf_ratio;
  uint8_t reflect_delay;
  uint8_t reverb_delay;
  uint8_t diffusion;
  uint8_t density;
  uint8_t unknown;
  int32_t has_reverb_class;
  uint32_t reverb_class;
} radicle_reverb_info;

RADICLE_API radicle_status radicle_reverb_decode(const radicle_env* env,
                                                 const radicle_record* record,
                                                 radicle_reverb_info* out_info);

typedef struct radicle_acoustic_space_info {
  radicle_form_key looping_sound;
  radicle_form_key region_sound;
  radicle_form_key reverb;
  int32_t has_is_interior;
  uint8_t is_interior;
  int32_t has_weather_attenuation;
  uint16_t weather_attenuation;
} radicle_acoustic_space_info;

RADICLE_API radicle_status radicle_acoustic_space_decode(
    const radicle_env* env,
    const radicle_record* record,
    radicle_acoustic_space_info* out_info);

typedef struct radicle_weapon_sounds_info {
  int32_t has_sound_level;
  uint32_t sound_level;
  radicle_form_key attack_3d;
  radicle_form_key attack_2d;
  radicle_form_key attack_loop;
  radicle_form_key attack_fail;
  radicle_form_key idle;
  radicle_form_key equip;
  radicle_form_key unequip;
  radicle_form_key fast_equip;
  radicle_form_key pickup;
  radicle_form_key putdown;
  radicle_form_key animation_sound;
} radicle_weapon_sounds_info;

RADICLE_API radicle_status radicle_weapon_sounds_decode(
    const radicle_env* env,
    const radicle_record* record,
    radicle_weapon_sounds_info* out_info);

/* Constraint: record must be an ACTI or REFR; release with radicle_radio_receiver_free. */
typedef struct radicle_radio_receiver_info {
  radicle_form_key form_key;
  radicle_form_key base_activator;
  radicle_name_kind full_name_kind;
  const char* full_name;
  uint32_t full_name_string_id;
  const char* model;
  uint8_t has_xrdo;
  float frequency;
  float min_weak_distance;
  float max_weak_distance;
  uint32_t radio_flags;
  uint8_t ignores_distance_checks;
  int32_t has_activator_flags;
  uint16_t activator_flags;
  uint8_t is_radio_activator;
  radicle_form_key radio_receiver_sound;
  radicle_form_key looping_sound;
  radicle_form_key activate_sound;
  radicle_form_key interaction_keyword;
  uint8_t has_placement;
  float position[3];
  float rotation[3];
  float scale;
  void* internal;
} radicle_radio_receiver_info;

typedef struct radicle_radio_broadcast_entry {
  radicle_form_key topic;
  radicle_form_key info;
  radicle_form_key speaker;
  radicle_form_key sound;
  radicle_form_key shared_info;
  radicle_form_key start_scene;
  uint16_t info_flags;
  uint8_t has_reset_hours;
  double reset_hours;
  size_t response_count;
  size_t condition_count;
  uint8_t is_dj_commentary;
  uint8_t is_music_track;
  const char* first_response_text;
} radicle_radio_broadcast_entry;

/* Constraint: record must be a QUST; release with radicle_radio_station_free. */
typedef struct radicle_radio_station_info {
  radicle_form_key quest;
  radicle_name_kind full_name_kind;
  const char* full_name;
  uint32_t full_name_string_id;
  int32_t has_quest_data;
  uint16_t quest_flags;
  uint8_t quest_priority;
  uint8_t quest_type;
  size_t topic_count;
  size_t radio_scene_count;
  const radicle_radio_broadcast_entry* entries;
  size_t entry_count;
  void* internal;
} radicle_radio_station_info;

RADICLE_API radicle_status radicle_radio_receiver_decode(
    const radicle_env* env,
    const radicle_record* record,
    const radicle_radio_receiver_info** out_info);
RADICLE_API void radicle_radio_receiver_free(const radicle_radio_receiver_info* info);

RADICLE_API radicle_status radicle_radio_signal_strength(
    const radicle_radio_receiver_info* receiver,
    float distance,
    float* out_strength);

RADICLE_API radicle_status radicle_radio_station_decode(
    const radicle_env* env,
    const radicle_record* quest,
    const radicle_radio_station_info** out_station);
RADICLE_API void radicle_radio_station_free(const radicle_radio_station_info* station);
typedef enum radicle_footstep_move_kind {
  RADICLE_FOOTSTEP_MOVE_WALK = 0,
  RADICLE_FOOTSTEP_MOVE_RUN = 1,
  RADICLE_FOOTSTEP_MOVE_SPRINT = 2,
  RADICLE_FOOTSTEP_MOVE_SNEAK = 3,
  RADICLE_FOOTSTEP_MOVE_SWIM = 4
} radicle_footstep_move_kind;

typedef struct radicle_surface_material_info {
  radicle_form_key material;
  uint8_t has_parent_material;
  radicle_form_key parent_material;
  uint8_t has_havok_impact_set;
  radicle_form_key havok_impact_set;
  float buoyancy;
  uint32_t flags;
  const char* material_name;
} radicle_surface_material_info;

typedef struct radicle_surface_impact_result {
  uint8_t found;
  radicle_form_key matched_material;
  uint32_t parent_hops;
  radicle_form_key impact_set;
  radicle_form_key impact;
  uint8_t has_sound1;
  radicle_form_key sound1;
  uint8_t has_sound2;
  radicle_form_key sound2;
  uint8_t has_hazard;
  radicle_form_key hazard;
  uint8_t has_explosion;
  radicle_form_key explosion;
  uint8_t has_texture_set;
  radicle_form_key texture_set;
  uint32_t sound_level;
} radicle_surface_impact_result;

RADICLE_API radicle_status radicle_surface_material_decode(const radicle_env* env,
                                                           const radicle_record* material,
                                                           radicle_surface_material_info* out);
RADICLE_API radicle_status radicle_surface_impact_lookup(const radicle_env* env,
                                                         radicle_form_key material,
                                                         radicle_form_key impact_set,
                                                         radicle_surface_impact_result* out);
RADICLE_API radicle_status radicle_surface_footstep_lookup(const radicle_env* env,
                                                           radicle_form_key material,
                                                           radicle_form_key footstep_set,
                                                           radicle_footstep_move_kind move_kind,
                                                           uint32_t step_index,
                                                           radicle_surface_impact_result* out);

#ifdef __cplusplus
}
#endif
