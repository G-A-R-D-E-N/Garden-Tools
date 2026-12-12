#pragma once

#include "fo4/environment/world.hpp"
#include "fo4/schema/ctda.hpp"
#include "fo4/schema/localized_fields.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fo4::env {

struct ImageSpaceHdr {
  float eye_adapt_speed{0.0f};
  float tonemap_e{0.0f};
  float bloom_threshold{0.0f};
  float bloom_scale{0.0f};
  float auto_exposure_max{0.0f};
  float auto_exposure_min{0.0f};
  float sunlight_scale{0.0f};
  float sky_scale{0.0f};
  float middle_gray{0.0f};
};

struct ImageSpaceCinematic {
  float saturation{1.0f};
  float brightness{1.0f};
  float contrast{1.0f};
};

struct ImageSpaceTint {
  float amount{0.0f};
  float r{0.0f};
  float g{0.0f};
  float b{0.0f};
};

struct ImageSpaceDof {
  float strength{0.0f};
  float distance{0.0f};
  float range{0.0f};
  std::uint16_t sky_blur_radius{0};
  float vignette_radius{0.0f};
  float vignette_strength{0.0f};
};

struct ImageSpaceData {
  std::optional<ImageSpaceHdr> hdr;
  std::optional<ImageSpaceCinematic> cinematic;
  std::optional<ImageSpaceTint> tint;
  std::optional<ImageSpaceDof> dof;
  std::optional<std::string> lut;
};

struct BookData {
  std::optional<schema::LocalizedString> full_name;
  std::optional<schema::LocalizedString> description;
  std::optional<schema::LocalizedString> short_description;
  std::optional<std::uint32_t> value;
  std::optional<float> weight;
  std::optional<std::uint8_t> flags;
  std::optional<std::uint32_t> teaches_raw;
  std::optional<FormKey> teaches_form;
  std::uint32_t text_offset_x{0};
  std::uint32_t text_offset_y{0};
  std::optional<std::string> model;
  std::optional<FormKey> inventory_art;
  std::optional<FormKey> featured_item_message;
  std::optional<FormKey> pickup_sound;
  std::optional<FormKey> putdown_sound;
  std::optional<std::string> icon;
  std::optional<std::string> message_icon;
};

struct LoadingScreenData {
  std::optional<schema::LocalizedString> description;
  std::optional<FormKey> loading_screen_nif;
  std::optional<FormKey> transform;
  std::optional<std::array<std::int16_t, 2>> rotation_limits;
  std::optional<std::array<float, 2>> zoom_limits;
  std::optional<std::string> camera_path;
  std::optional<std::array<float, 3>> rotation;
  std::optional<std::array<float, 3>> offset;
  std::optional<float> scale;
  std::vector<CtdaCondition> conditions;
};

struct MessageButtonData {
  std::optional<schema::LocalizedString> text;
  std::vector<CtdaCondition> conditions;
};

struct MessageData {
  std::optional<schema::LocalizedString> full_name;
  std::optional<schema::LocalizedString> description;
  std::optional<schema::LocalizedString> short_title;
  std::optional<std::uint32_t> icon_index;
  std::optional<FormKey> owner_quest;
  std::optional<std::uint32_t> flags;
  std::optional<std::uint32_t> display_time;
  std::optional<std::string> swf;
  std::vector<MessageButtonData> buttons;
};

struct SoundCategoryData {
  std::optional<schema::LocalizedString> full_name;
  std::optional<std::uint32_t> flags;
  std::optional<FormKey> parent_category;
  std::optional<FormKey> menu_slider_category;
  std::optional<std::uint16_t> static_volume_raw;
  std::optional<std::uint16_t> default_menu_value_raw;
  std::optional<float> min_frequency_multiplier;
  std::optional<float> sidechain_target_multiplier;
};

struct MusicTrackLoop {
  float begins{0.0f};
  float ends{0.0f};
  std::uint32_t count{0};
};

struct MusicTrackData {
  std::optional<std::uint32_t> track_type;
  std::optional<float> duration;
  std::optional<float> fade_out;
  std::optional<std::string> track_file;
  std::optional<std::string> finale_file;
  std::optional<MusicTrackLoop> loop;
  std::vector<float> cue_points;
  std::vector<FormKey> subtracks;
  std::vector<CtdaCondition> conditions;
};

struct ReverbData {
  bool has_data{false};
  std::uint16_t decay_time{0};
  std::uint16_t hf_reference{0};
  std::int8_t room_filter{0};
  std::int8_t room_hf_filter{0};
  std::int8_t reflections{0};
  std::int8_t reverb_amp{0};
  std::uint8_t decay_hf_ratio{0};
  std::uint8_t reflect_delay{0};
  std::uint8_t reverb_delay{0};
  std::uint8_t diffusion{0};
  std::uint8_t density{0};
  std::uint8_t unknown{0};
  std::optional<std::uint32_t> reverb_class;
};

struct AcousticSpaceData {
  std::optional<FormKey> looping_sound;
  std::optional<FormKey> region_sound;
  std::optional<FormKey> reverb;
  std::optional<std::uint8_t> is_interior;
  std::optional<std::uint16_t> weather_attenuation;
};

struct WeaponSoundsData {
  std::optional<std::uint32_t> sound_level;
  std::optional<FormKey> attack_3d;
  std::optional<FormKey> attack_2d;
  std::optional<FormKey> attack_loop;
  std::optional<FormKey> attack_fail;
  std::optional<FormKey> idle;
  std::optional<FormKey> equip;
  std::optional<FormKey> unequip;
  std::optional<FormKey> fast_equip;
  std::optional<FormKey> pickup;
  std::optional<FormKey> putdown;
  std::optional<FormKey> animation_sound;
};

struct CameraShotData {
  std::optional<std::string> model;
  std::optional<FormKey> image_space_modifier;
  bool has_data{false};
  std::uint32_t action{0};
  std::uint32_t location{0};
  std::uint32_t target{0};
  std::uint32_t flags{0};
  float player_time_multiplier{0.0f};
  float target_time_multiplier{0.0f};
  float global_time_multiplier{0.0f};
  float max_time{0.0f};
  float min_time{0.0f};
  float target_percent_between_actors{0.0f};
  float near_target_distance{0.0f};
  float location_spring{0.0f};
  float target_spring{0.0f};
  std::array<float, 3> rotation_offset{};
  std::vector<CtdaCondition> conditions;
};

struct CameraPathData {
  std::optional<FormKey> parent;
  std::optional<FormKey> previous;
  std::optional<std::uint8_t> flags;
  std::vector<FormKey> camera_shots;
  std::vector<CtdaCondition> conditions;
};

ImageSpaceData decode_image_space(const Environment& env, const RecordRef& ref);
BookData decode_book(const Environment& env, const RecordRef& ref);
LoadingScreenData decode_loading_screen(const Environment& env, const RecordRef& ref);
MessageData decode_message(const Environment& env, const RecordRef& ref);
SoundCategoryData decode_sound_category(const Environment& env, const RecordRef& ref);
MusicTrackData decode_music_track(const Environment& env, const RecordRef& ref);
ReverbData decode_reverb(const Environment& env, const RecordRef& ref);
AcousticSpaceData decode_acoustic_space(const Environment& env, const RecordRef& ref);
WeaponSoundsData decode_weapon_sounds(const Environment& env, const RecordRef& ref);
CameraShotData decode_camera_shot(const Environment& env, const RecordRef& ref);
CameraPathData decode_camera_path(const Environment& env, const RecordRef& ref);

}  // namespace fo4::env
