#include "c_api_forms_internal.hpp"
#include "fo4/c_api_dialogue.h"
#include "fo4/c_api_records.h"
#include "fo4/c_api_sound.h"
#include "fo4/c_api_ui_records.h"
#include "fo4/environment/typed_ui_audio_decoders.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using namespace radicle_c_forms_detail;

void fill_text(TextStore& store,
               const std::optional<fo4::schema::LocalizedString>& value,
               radicle_ui_text& out) {
  store.keep(value, out.kind, out.text, out.string_id);
}

struct ImageSpaceHolder {
  radicle_image_space view{};
  TextStore text;
};

struct BookHolder {
  radicle_book_info view{};
  TextStore text;
};

struct LoadingScreenHolder {
  radicle_loading_screen_info view{};
  TextStore text;
};

struct MessageHolder {
  radicle_message_info view{};
  TextStore text;
  std::vector<radicle_message_button_info> buttons;
};

struct SoundCategoryHolder {
  radicle_sound_category_info view{};
  TextStore text;
};

struct MusicTrackHolder {
  radicle_music_track_info view{};
  TextStore text;
  std::vector<float> cue_points;
  std::vector<radicle_form_key> subtracks;
};

struct CameraShotHolder {
  radicle_camera_shot_info view{};
  TextStore text;
};

struct CameraPathHolder {
  radicle_camera_path_info view{};
  std::vector<radicle_form_key> shots;
};

}  // namespace

extern "C" {

radicle_status radicle_image_space_decode(const radicle_env* env,
                                          const radicle_record* record,
                                          radicle_image_space** out_image_space) {
  clear_error();
  if (out_image_space != nullptr) *out_image_space = nullptr;
  if (const auto status = require_env_record(env, record, out_image_space);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding IMGS", [&] {
    const auto decoded = fo4::env::decode_image_space(env->value, *to_ref(record));
    auto holder = std::make_unique<ImageSpaceHolder>();
    auto& v = holder->view;
    if (decoded.hdr) {
      v.has_hdr = 1;
      v.hdr_eye_adapt_speed = decoded.hdr->eye_adapt_speed;
      v.hdr_tonemap_e = decoded.hdr->tonemap_e;
      v.hdr_bloom_threshold = decoded.hdr->bloom_threshold;
      v.hdr_bloom_scale = decoded.hdr->bloom_scale;
      v.hdr_auto_exposure_max = decoded.hdr->auto_exposure_max;
      v.hdr_auto_exposure_min = decoded.hdr->auto_exposure_min;
      v.hdr_sunlight_scale = decoded.hdr->sunlight_scale;
      v.hdr_sky_scale = decoded.hdr->sky_scale;
      v.hdr_middle_gray = decoded.hdr->middle_gray;
    }
    if (decoded.cinematic) {
      v.has_cinematic = 1;
      v.cinematic_saturation = decoded.cinematic->saturation;
      v.cinematic_brightness = decoded.cinematic->brightness;
      v.cinematic_contrast = decoded.cinematic->contrast;
    }
    if (decoded.tint) {
      v.has_tint = 1;
      v.tint_amount = decoded.tint->amount;
      v.tint_r = decoded.tint->r;
      v.tint_g = decoded.tint->g;
      v.tint_b = decoded.tint->b;
    }
    if (decoded.dof) {
      v.has_dof = 1;
      v.dof_strength = decoded.dof->strength;
      v.dof_distance = decoded.dof->distance;
      v.dof_range = decoded.dof->range;
      v.dof_sky_blur_radius = decoded.dof->sky_blur_radius;
      v.dof_vignette_radius = decoded.dof->vignette_radius;
      v.dof_vignette_strength = decoded.dof->vignette_strength;
    }
    v.lut = holder->text.keep(decoded.lut);
    v.internal = holder.get();
    *out_image_space = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_image_space_free(radicle_image_space* image_space) {
  if (image_space != nullptr) delete static_cast<ImageSpaceHolder*>(image_space->internal);
}

radicle_status radicle_book_decode(const radicle_env* env,
                                   const radicle_record* record,
                                   radicle_book_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding BOOK", [&] {
    const auto* ref = to_ref(record);
    const auto decoded = fo4::env::decode_book(env->value, *ref);
    auto holder = std::make_unique<BookHolder>();
    auto& v = holder->view;
    v.record = to_c_key(*env, ref->record->form_key);
    fill_text(holder->text, decoded.full_name, v.full_name);
    fill_text(holder->text, decoded.description, v.description);
    fill_text(holder->text, decoded.short_description, v.short_description);
    if (decoded.value && decoded.weight) {
      v.has_data = 1;
      v.value = *decoded.value;
      v.weight = *decoded.weight;
    }
    if (decoded.flags) {
      v.has_dnam = 1;
      v.flags = *decoded.flags;
      v.teaches_raw = decoded.teaches_raw.value_or(0);
      v.teaches_form = to_c_key(*env, decoded.teaches_form);
      v.text_offset_x = decoded.text_offset_x;
      v.text_offset_y = decoded.text_offset_y;
    }
    v.model = holder->text.keep(decoded.model);
    v.inventory_art = to_c_key(*env, decoded.inventory_art);
    v.featured_item_message = to_c_key(*env, decoded.featured_item_message);
    v.pickup_sound = to_c_key(*env, decoded.pickup_sound);
    v.putdown_sound = to_c_key(*env, decoded.putdown_sound);
    v.icon = holder->text.keep(decoded.icon);
    v.message_icon = holder->text.keep(decoded.message_icon);
    v.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_book_free(radicle_book_info* info) {
  if (info != nullptr) delete static_cast<BookHolder*>(info->internal);
}

radicle_status radicle_loading_screen_decode(const radicle_env* env,
                                             const radicle_record* record,
                                             radicle_loading_screen_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding LSCR", [&] {
    const auto* ref = to_ref(record);
    const auto decoded = fo4::env::decode_loading_screen(env->value, *ref);
    auto holder = std::make_unique<LoadingScreenHolder>();
    auto& v = holder->view;
    v.record = to_c_key(*env, ref->record->form_key);
    fill_text(holder->text, decoded.description, v.description);
    v.loading_screen_nif = to_c_key(*env, decoded.loading_screen_nif);
    v.transform = to_c_key(*env, decoded.transform);
    if (decoded.rotation_limits) {
      v.has_rotation_limits = 1;
      v.rotation_min = (*decoded.rotation_limits)[0];
      v.rotation_max = (*decoded.rotation_limits)[1];
    }
    if (decoded.zoom_limits) {
      v.has_zoom_limits = 1;
      v.zoom_min = (*decoded.zoom_limits)[0];
      v.zoom_max = (*decoded.zoom_limits)[1];
    }
    v.camera_path = holder->text.keep(decoded.camera_path);
    if (decoded.rotation) {
      v.has_rotation = 1;
      v.rotation[0] = (*decoded.rotation)[0];
      v.rotation[1] = (*decoded.rotation)[1];
      v.rotation[2] = (*decoded.rotation)[2];
    }
    if (decoded.offset) {
      v.has_offset = 1;
      v.offset[0] = (*decoded.offset)[0];
      v.offset[1] = (*decoded.offset)[1];
      v.offset[2] = (*decoded.offset)[2];
    }
    if (decoded.scale) {
      v.has_scale = 1;
      v.scale = *decoded.scale;
    }
    v.condition_count = decoded.conditions.size();
    v.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_loading_screen_free(radicle_loading_screen_info* info) {
  if (info != nullptr) delete static_cast<LoadingScreenHolder*>(info->internal);
}

radicle_status radicle_message_decode(const radicle_env* env,
                                      const radicle_record* record,
                                      radicle_message_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding MESG", [&] {
    const auto* ref = to_ref(record);
    const auto decoded = fo4::env::decode_message(env->value, *ref);
    auto holder = std::make_unique<MessageHolder>();
    auto& v = holder->view;
    v.record = to_c_key(*env, ref->record->form_key);
    fill_text(holder->text, decoded.full_name, v.full_name);
    fill_text(holder->text, decoded.description, v.description);
    fill_text(holder->text, decoded.short_title, v.short_title);
    if (decoded.icon_index) {
      v.has_icon_index = 1;
      v.icon_index = *decoded.icon_index;
    }
    v.owner_quest = to_c_key(*env, decoded.owner_quest);
    if (decoded.flags) {
      v.has_flags = 1;
      v.flags = *decoded.flags;
    }
    if (decoded.display_time) {
      v.has_display_time = 1;
      v.display_time = *decoded.display_time;
    }
    v.swf = holder->text.keep(decoded.swf);
    holder->buttons.reserve(decoded.buttons.size());
    for (const auto& button : decoded.buttons) {
      radicle_message_button_info row{};
      fill_text(holder->text, button.text, row.text);
      row.condition_count = button.conditions.size();
      holder->buttons.push_back(row);
    }
    v.buttons = holder->buttons.empty() ? nullptr : holder->buttons.data();
    v.button_count = holder->buttons.size();
    v.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_message_free(radicle_message_info* info) {
  if (info != nullptr) delete static_cast<MessageHolder*>(info->internal);
}

radicle_status radicle_sound_category_decode(const radicle_env* env,
                                             const radicle_record* record,
                                             const radicle_sound_category_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding SNCT", [&] {
    const auto decoded = fo4::env::decode_sound_category(env->value, *to_ref(record));
    auto holder = std::make_unique<SoundCategoryHolder>();
    auto& v = holder->view;
    holder->text.keep(decoded.full_name, v.full_name_kind, v.full_name, v.full_name_string_id);
    if (decoded.flags) {
      v.has_flags = 1;
      v.flags = *decoded.flags;
    }
    v.parent_category = to_c_key(*env, decoded.parent_category);
    v.menu_slider_category = to_c_key(*env, decoded.menu_slider_category);
    if (decoded.static_volume_raw) {
      v.has_static_volume = 1;
      v.static_volume_raw = *decoded.static_volume_raw;
      v.static_volume_multiplier = static_cast<float>(*decoded.static_volume_raw) / 65535.0f;
    }
    if (decoded.default_menu_value_raw) {
      v.has_default_menu_value = 1;
      v.default_menu_value_raw = *decoded.default_menu_value_raw;
      v.default_menu_value = static_cast<float>(*decoded.default_menu_value_raw) / 65535.0f;
    }
    if (decoded.min_frequency_multiplier) {
      v.has_min_frequency_multiplier = 1;
      v.min_frequency_multiplier = *decoded.min_frequency_multiplier;
    }
    if (decoded.sidechain_target_multiplier) {
      v.has_sidechain_target_multiplier = 1;
      v.sidechain_target_multiplier = *decoded.sidechain_target_multiplier;
    }
    v.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_sound_category_free(const radicle_sound_category_info* info) {
  if (info != nullptr) delete static_cast<SoundCategoryHolder*>(info->internal);
}

radicle_status radicle_music_track_decode(const radicle_env* env,
                                          const radicle_record* record,
                                          const radicle_music_track_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding MUST", [&] {
    const auto decoded = fo4::env::decode_music_track(env->value, *to_ref(record));
    auto holder = std::make_unique<MusicTrackHolder>();
    auto& v = holder->view;
    if (decoded.track_type) {
      v.has_track_type = 1;
      v.track_type = *decoded.track_type;
    }
    if (decoded.duration) {
      v.has_duration = 1;
      v.duration = *decoded.duration;
    }
    if (decoded.fade_out) {
      v.has_fade_out = 1;
      v.fade_out = *decoded.fade_out;
    }
    v.track_file = holder->text.keep(decoded.track_file);
    v.finale_file = holder->text.keep(decoded.finale_file);
    if (decoded.loop) {
      v.has_loop = 1;
      v.loop_begins = decoded.loop->begins;
      v.loop_ends = decoded.loop->ends;
      v.loop_count = decoded.loop->count;
    }
    holder->cue_points = decoded.cue_points;
    v.cue_points = holder->cue_points.empty() ? nullptr : holder->cue_points.data();
    v.cue_point_count = holder->cue_points.size();
    holder->subtracks.reserve(decoded.subtracks.size());
    for (const auto& key : decoded.subtracks) holder->subtracks.push_back(to_c_key(*env, key));
    v.subtracks = holder->subtracks.empty() ? nullptr : holder->subtracks.data();
    v.subtrack_count = holder->subtracks.size();
    v.condition_count = decoded.conditions.size();
    v.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_music_track_free(const radicle_music_track_info* info) {
  if (info != nullptr) delete static_cast<MusicTrackHolder*>(info->internal);
}

radicle_status radicle_reverb_decode(const radicle_env* env,
                                     const radicle_record* record,
                                     radicle_reverb_info* out_info) {
  clear_error();
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding REVB", [&] {
    const auto decoded = fo4::env::decode_reverb(env->value, *to_ref(record));
    radicle_reverb_info v{};
    if (decoded.has_data) {
      v.has_data = 1;
      v.decay_time = decoded.decay_time;
      v.hf_reference = decoded.hf_reference;
      v.room_filter = decoded.room_filter;
      v.room_hf_filter = decoded.room_hf_filter;
      v.reflections = decoded.reflections;
      v.reverb_amp = decoded.reverb_amp;
      v.decay_hf_ratio = decoded.decay_hf_ratio;
      v.reflect_delay = decoded.reflect_delay;
      v.reverb_delay = decoded.reverb_delay;
      v.diffusion = decoded.diffusion;
      v.density = decoded.density;
      v.unknown = decoded.unknown;
    }
    if (decoded.reverb_class) {
      v.has_reverb_class = 1;
      v.reverb_class = *decoded.reverb_class;
    }
    *out_info = v;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_acoustic_space_decode(const radicle_env* env,
                                             const radicle_record* record,
                                             radicle_acoustic_space_info* out_info) {
  clear_error();
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding ASPC", [&] {
    const auto decoded = fo4::env::decode_acoustic_space(env->value, *to_ref(record));
    radicle_acoustic_space_info v{};
    v.looping_sound = to_c_key(*env, decoded.looping_sound);
    v.region_sound = to_c_key(*env, decoded.region_sound);
    v.reverb = to_c_key(*env, decoded.reverb);
    if (decoded.is_interior) {
      v.has_is_interior = 1;
      v.is_interior = *decoded.is_interior;
    }
    if (decoded.weather_attenuation) {
      v.has_weather_attenuation = 1;
      v.weather_attenuation = *decoded.weather_attenuation;
    }
    *out_info = v;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_weapon_sounds_decode(const radicle_env* env,
                                            const radicle_record* record,
                                            radicle_weapon_sounds_info* out_info) {
  clear_error();
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding WEAP sounds", [&] {
    const auto decoded = fo4::env::decode_weapon_sounds(env->value, *to_ref(record));
    radicle_weapon_sounds_info v{};
    if (decoded.sound_level) {
      v.has_sound_level = 1;
      v.sound_level = *decoded.sound_level;
    }
    v.attack_3d = to_c_key(*env, decoded.attack_3d);
    v.attack_2d = to_c_key(*env, decoded.attack_2d);
    v.attack_loop = to_c_key(*env, decoded.attack_loop);
    v.attack_fail = to_c_key(*env, decoded.attack_fail);
    v.idle = to_c_key(*env, decoded.idle);
    v.equip = to_c_key(*env, decoded.equip);
    v.unequip = to_c_key(*env, decoded.unequip);
    v.fast_equip = to_c_key(*env, decoded.fast_equip);
    v.pickup = to_c_key(*env, decoded.pickup);
    v.putdown = to_c_key(*env, decoded.putdown);
    v.animation_sound = to_c_key(*env, decoded.animation_sound);
    *out_info = v;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_camera_shot_decode(const radicle_env* env,
                                          const radicle_record* record,
                                          const radicle_camera_shot_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding CAMS", [&] {
    const auto decoded = fo4::env::decode_camera_shot(env->value, *to_ref(record));
    auto holder = std::make_unique<CameraShotHolder>();
    auto& v = holder->view;
    v.model = holder->text.keep(decoded.model);
    v.image_space_modifier = to_c_key(*env, decoded.image_space_modifier);
    if (decoded.has_data) {
      v.has_data = 1;
      v.action = decoded.action;
      v.location = decoded.location;
      v.target = decoded.target;
      v.flags = decoded.flags;
      v.player_time_multiplier = decoded.player_time_multiplier;
      v.target_time_multiplier = decoded.target_time_multiplier;
      v.global_time_multiplier = decoded.global_time_multiplier;
      v.max_time = decoded.max_time;
      v.min_time = decoded.min_time;
      v.target_percent_between_actors = decoded.target_percent_between_actors;
      v.near_target_distance = decoded.near_target_distance;
      v.location_spring = decoded.location_spring;
      v.target_spring = decoded.target_spring;
      v.rotation_offset[0] = decoded.rotation_offset[0];
      v.rotation_offset[1] = decoded.rotation_offset[1];
      v.rotation_offset[2] = decoded.rotation_offset[2];
    }
    v.condition_count = decoded.conditions.size();
    v.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_camera_shot_free(const radicle_camera_shot_info* info) {
  if (info != nullptr) delete static_cast<CameraShotHolder*>(info->internal);
}

radicle_status radicle_camera_path_decode(const radicle_env* env,
                                          const radicle_record* record,
                                          const radicle_camera_path_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding CPTH", [&] {
    const auto decoded = fo4::env::decode_camera_path(env->value, *to_ref(record));
    auto holder = std::make_unique<CameraPathHolder>();
    auto& v = holder->view;
    v.parent = to_c_key(*env, decoded.parent);
    v.previous = to_c_key(*env, decoded.previous);
    if (decoded.flags) {
      v.has_flags = 1;
      v.flags = *decoded.flags;
      v.zoom_mode = static_cast<uint8_t>(*decoded.flags & 0x03u);
    }
    holder->shots.reserve(decoded.camera_shots.size());
    for (const auto& key : decoded.camera_shots) holder->shots.push_back(to_c_key(*env, key));
    v.camera_shots = holder->shots.empty() ? nullptr : holder->shots.data();
    v.camera_shot_count = holder->shots.size();
    v.condition_count = decoded.conditions.size();
    v.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_camera_path_free(const radicle_camera_path_info* info) {
  if (info != nullptr) delete static_cast<CameraPathHolder*>(info->internal);
}

}  // extern "C"
