#include "fo4/c_api_dialogue.h"
#include "fo4/c_api_records.h"
#include "fo4/c_api_sound.h"
#include "fo4/c_api_ui_records.h"
#include "fo4/c_api_faction.h"

#include "c_api_forms_internal.hpp"

#include "fo4/environment/ui_hud_barter_decoders.hpp"
#include "fo4/forms/faction.hpp"

// --- c_api_typed_ui_audio.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using namespace radicle_c_forms_detail;

struct MessageHolder {
  radicle_message_info view{};
  TextStore text;
  std::vector<radicle_message_button_info> buttons;
};

struct MusicTrackHolder {
  radicle_music_track_info view{};
  TextStore text;
  std::vector<float> cue_points;
  std::vector<radicle_form_key> subtracks;
};

struct CameraPathHolder {
  radicle_camera_path_info view{};
  std::vector<radicle_form_key> shots;
};

}  // namespace

extern "C" {

radicle_status radicle_image_space_decode(const radicle_env* env, const radicle_record* record,
    radicle_image_space** out_image_space) {
  if (out_image_space) *out_image_space = nullptr;
  return guarded(env, record, out_image_space, "unknown exception while decoding IMGS",
                 [&](TextHolder<radicle_image_space>& h) {
    const auto decoded = fo4::env::decode_image_space(env->value, *to_ref(record));
    auto& v = h.view;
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
    v.lut = h.text.keep(decoded.lut);
  });
}

void radicle_image_space_free(radicle_image_space* image_space) {
  free_holder<TextHolder<radicle_image_space>>(image_space);
}

radicle_status radicle_book_decode(const radicle_env* env, const radicle_record* record, radicle_book_info** out_info) {
  if (out_info) *out_info = nullptr;
  return guarded(env, record, out_info, "unknown exception while decoding BOOK",
                 [&](TextHolder<radicle_book_info>& h) {
    const auto* ref = to_ref(record);
    const auto decoded = fo4::env::decode_book(env->value, *ref);
    auto& v = h.view;
    v.record = to_c_key(*env, ref->record->form_key);
    fill_text(h.text, decoded.full_name, v.full_name);
    fill_text(h.text, decoded.description, v.description);
    fill_text(h.text, decoded.short_description, v.short_description);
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
    v.model = h.text.keep(decoded.model);
    v.inventory_art = to_c_key(*env, decoded.inventory_art);
    v.featured_item_message = to_c_key(*env, decoded.featured_item_message);
    v.pickup_sound = to_c_key(*env, decoded.pickup_sound);
    v.putdown_sound = to_c_key(*env, decoded.putdown_sound);
    v.icon = h.text.keep(decoded.icon);
    v.message_icon = h.text.keep(decoded.message_icon);
  });
}

void radicle_book_free(radicle_book_info* info) {
  free_holder<TextHolder<radicle_book_info>>(info);
}

radicle_status radicle_loading_screen_decode(const radicle_env* env, const radicle_record* record,
    radicle_loading_screen_info** out_info) {
  if (out_info) *out_info = nullptr;
  return guarded(env, record, out_info, "unknown exception while decoding LSCR",
                 [&](TextHolder<radicle_loading_screen_info>& h) {
    const auto* ref = to_ref(record);
    const auto decoded = fo4::env::decode_loading_screen(env->value, *ref);
    auto& v = h.view;
    v.record = to_c_key(*env, ref->record->form_key);
    fill_text(h.text, decoded.description, v.description);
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
    v.camera_path = h.text.keep(decoded.camera_path);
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
    set_optional(decoded.scale, v.has_scale, v.scale);
    v.condition_count = decoded.conditions.size();
  });
}

void radicle_loading_screen_free(radicle_loading_screen_info* info) {
  free_holder<TextHolder<radicle_loading_screen_info>>(info);
}

radicle_status radicle_message_decode(const radicle_env* env, const radicle_record* record,
    radicle_message_info** out_info) {
  if (out_info) *out_info = nullptr;
  return guarded(env, record, out_info, "unknown exception while decoding MESG",
                 [&](MessageHolder& h) {
    const auto* ref = to_ref(record);
    const auto decoded = fo4::env::decode_message(env->value, *ref);
    auto& v = h.view;
    v.record = to_c_key(*env, ref->record->form_key);
    fill_text(h.text, decoded.full_name, v.full_name);
    fill_text(h.text, decoded.description, v.description);
    fill_text(h.text, decoded.short_title, v.short_title);
    set_optional(decoded.icon_index, v.has_icon_index, v.icon_index);
    v.owner_quest = to_c_key(*env, decoded.owner_quest);
    set_optional(decoded.flags, v.has_flags, v.flags);
    set_optional(decoded.display_time, v.has_display_time, v.display_time);
    v.swf = h.text.keep(decoded.swf);
    h.buttons.reserve(decoded.buttons.size());
    for (const auto& button : decoded.buttons) {
      radicle_message_button_info row{};
      fill_text(h.text, button.text, row.text);
      row.condition_count = button.conditions.size();
      h.buttons.push_back(row);
    }
    v.buttons = data_or_null(h.buttons);
    v.button_count = h.buttons.size();
  });
}

void radicle_message_free(radicle_message_info* info) {
  free_holder<MessageHolder>(info);
}

radicle_status radicle_sound_category_decode(const radicle_env* env, const radicle_record* record,
    const radicle_sound_category_info** out_info) {
  if (out_info) *out_info = nullptr;
  return guarded(env, record, out_info, "unknown exception while decoding SNCT",
                 [&](TextHolder<radicle_sound_category_info>& h) {
    const auto decoded = fo4::env::decode_sound_category(env->value, *to_ref(record));
    auto& v = h.view;
    h.text.keep(decoded.full_name, v.full_name_kind, v.full_name, v.full_name_string_id);
    set_optional(decoded.flags, v.has_flags, v.flags);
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
    set_optional(decoded.min_frequency_multiplier, v.has_min_frequency_multiplier, v.min_frequency_multiplier);
    set_optional(decoded.sidechain_target_multiplier, v.has_sidechain_target_multiplier, v.sidechain_target_multiplier);
  });
}

void radicle_sound_category_free(const radicle_sound_category_info* info) {
  free_holder<TextHolder<radicle_sound_category_info>>(info);
}

radicle_status radicle_music_track_decode(const radicle_env* env, const radicle_record* record,
    const radicle_music_track_info** out_info) {
  if (out_info) *out_info = nullptr;
  return guarded(env, record, out_info, "unknown exception while decoding MUST",
                 [&](MusicTrackHolder& h) {
    const auto decoded = fo4::env::decode_music_track(env->value, *to_ref(record));
    auto& v = h.view;
    set_optional(decoded.track_type, v.has_track_type, v.track_type);
    set_optional(decoded.duration, v.has_duration, v.duration);
    set_optional(decoded.fade_out, v.has_fade_out, v.fade_out);
    v.track_file = h.text.keep(decoded.track_file);
    v.finale_file = h.text.keep(decoded.finale_file);
    if (decoded.loop) {
      v.has_loop = 1;
      v.loop_begins = decoded.loop->begins;
      v.loop_ends = decoded.loop->ends;
      v.loop_count = decoded.loop->count;
    }
    h.cue_points = decoded.cue_points;
    v.cue_points = data_or_null(h.cue_points);
    v.cue_point_count = h.cue_points.size();
    h.subtracks.reserve(decoded.subtracks.size());
    for (const auto& key : decoded.subtracks) h.subtracks.push_back(to_c_key(*env, key));
    v.subtracks = data_or_null(h.subtracks);
    v.subtrack_count = h.subtracks.size();
    v.condition_count = decoded.conditions.size();
  });
}

void radicle_music_track_free(const radicle_music_track_info* info) {
  free_holder<MusicTrackHolder>(info);
}

radicle_status radicle_reverb_decode(const radicle_env* env, const radicle_record* record,
    radicle_reverb_info* out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding REVB",
                 [&](radicle_reverb_info& v) {
    const auto decoded = fo4::env::decode_reverb(env->value, *to_ref(record));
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
    set_optional(decoded.reverb_class, v.has_reverb_class, v.reverb_class);
  });
}

radicle_status radicle_acoustic_space_decode(const radicle_env* env, const radicle_record* record,
    radicle_acoustic_space_info* out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding ASPC",
                 [&](radicle_acoustic_space_info& v) {
    const auto decoded = fo4::env::decode_acoustic_space(env->value, *to_ref(record));
    v.looping_sound = to_c_key(*env, decoded.looping_sound);
    v.region_sound = to_c_key(*env, decoded.region_sound);
    v.reverb = to_c_key(*env, decoded.reverb);
    set_optional(decoded.is_interior, v.has_is_interior, v.is_interior);
    set_optional(decoded.weather_attenuation, v.has_weather_attenuation, v.weather_attenuation);
  });
}

radicle_status radicle_weapon_sounds_decode(const radicle_env* env, const radicle_record* record,
    radicle_weapon_sounds_info* out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding WEAP sounds",
                 [&](radicle_weapon_sounds_info& v) {
    const auto decoded = fo4::env::decode_weapon_sounds(env->value, *to_ref(record));
    set_optional(decoded.sound_level, v.has_sound_level, v.sound_level);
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
  });
}

radicle_status radicle_camera_shot_decode(const radicle_env* env, const radicle_record* record,
    const radicle_camera_shot_info** out_info) {
  if (out_info) *out_info = nullptr;
  return guarded(env, record, out_info, "unknown exception while decoding CAMS",
                 [&](TextHolder<radicle_camera_shot_info>& h) {
    const auto decoded = fo4::env::decode_camera_shot(env->value, *to_ref(record));
    auto& v = h.view;
    v.model = h.text.keep(decoded.model);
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
  });
}

void radicle_camera_shot_free(const radicle_camera_shot_info* info) {
  free_holder<TextHolder<radicle_camera_shot_info>>(info);
}

radicle_status radicle_camera_path_decode(const radicle_env* env, const radicle_record* record,
    const radicle_camera_path_info** out_info) {
  if (out_info) *out_info = nullptr;
  return guarded(env, record, out_info, "unknown exception while decoding CPTH",
                 [&](CameraPathHolder& h) {
    const auto decoded = fo4::env::decode_camera_path(env->value, *to_ref(record));
    auto& v = h.view;
    v.parent = to_c_key(*env, decoded.parent);
    v.previous = to_c_key(*env, decoded.previous);
    if (decoded.flags) {
      v.has_flags = 1;
      v.flags = *decoded.flags;
      v.zoom_mode = static_cast<uint8_t>(*decoded.flags & 0x03u);
    }
    h.shots.reserve(decoded.camera_shots.size());
    for (const auto& key : decoded.camera_shots) h.shots.push_back(to_c_key(*env, key));
    v.camera_shots = data_or_null(h.shots);
    v.camera_shot_count = h.shots.size();
    v.condition_count = decoded.conditions.size();
  });
}

void radicle_camera_path_free(const radicle_camera_path_info* info) {
  free_holder<CameraPathHolder>(info);
}

}  // extern "C"

// --- c_api_faction.cpp ---
namespace {

radicle_status to_title(radicle_name_kind kind,
                        const char* text,
                        uint32_t string_id,
                        std::optional<fo4::schema::LocalizedString>& out) {
  out.reset();
  switch (kind) {
    case RADICLE_NAME_ABSENT:
      return RADICLE_STATUS_OK;
    case RADICLE_NAME_INLINE: {
      if (text == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "an inline title requires text");
      if (!text_representable(text)) return bad_text();
      fo4::schema::LocalizedString value;
      value.text = fo4::text::utf8_to_windows1252(text);
      out = std::move(value);
      return RADICLE_STATUS_OK;
    }
    case RADICLE_NAME_STRING_ID: {
      fo4::schema::LocalizedString value;
      value.id = string_id;
      out = std::move(value);
      return RADICLE_STATUS_OK;
    }
    default:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "a title kind must be absent, inline text or a string ID");
  }
}

radicle_status to_rank(const radicle_faction_rank_input& input,
                       uint32_t number,
                       fo4::forms::FactionRank& out) {
  out.number = number;
  if (const auto status = to_title(input.male_title_kind, input.male_title_text,
                                   input.male_title_string_id, out.male_title);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  if (const auto status = to_title(input.female_title_kind, input.female_title_text,
                                   input.female_title_string_id, out.female_title);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  if (input.insignia != nullptr) {
    std::vector<std::byte> bytes;
    bytes.reserve(input.insignia_size);
    for (size_t index = 0; index < input.insignia_size; ++index) {
      bytes.push_back(std::byte{input.insignia[index]});
    }
    out.insignia = std::move(bytes);
  }
  return RADICLE_STATUS_OK;
}

fo4::forms::FactionRelation to_relation(const fo4::FormKey& faction, int32_t modifier,
                                        uint32_t reaction) {
  fo4::forms::FactionRelation relation;
  relation.faction = faction;
  relation.modifier = modifier;
  relation.reaction = static_cast<fo4::forms::FactionCombatReaction>(reaction);
  return relation;
}

radicle_status require_faction(radicle_form_key faction, fo4::FormKey& out) {
  const auto key = to_form_key(faction);
  if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid faction key is required");
  out = *key;
  return RADICLE_STATUS_OK;
}

template <typename Fn>
radicle_status faction_guarded(const char* what, Fn&& fn) {
  return guarded(what, [&] {
    try {
      fn();
      return RADICLE_STATUS_OK;
    } catch (const fo4::forms::FactionError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

}  // namespace

extern "C" {

radicle_status radicle_plugin_create_faction(radicle_plugin* plugin, const char* editor_id, const char* full_name,
    uint32_t flags, radicle_form_key* out_key) {
  clear_error();
  if (out_key != nullptr) *out_key = {nullptr, 0};
  if (!radicle_c_detail::all_present(plugin, out_key)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and out_key are required");
  if (!texts_representable({editor_id, full_name})) return bad_text();
  return faction_guarded("unknown exception while creating FACT", [&] {
    const auto key = fo4::forms::create_faction(plugin->value, optional_view(editor_id),
                                                optional_view(full_name), flags);
    *out_key = {plugin->value.key.filename().data(), key.local().value()};
  });
}

radicle_status radicle_plugin_add_faction_relation(radicle_plugin* plugin, radicle_form_key key,
    radicle_form_key faction, int32_t modifier, uint32_t reaction) {
  fo4::FormKey target;
  return guarded(plugin, key, "unknown exception while adding a FACT relation", [&](const fo4::FormKey& form_key) {
    if (const auto status = require_faction(faction, target); status != RADICLE_STATUS_OK) return status;
    return faction_guarded("unknown exception while adding a FACT relation", [&] {
      fo4::forms::add_faction_relation(plugin->value, form_key, to_relation(target, modifier, reaction));
    });
  });
}

radicle_status radicle_plugin_set_faction_relation(radicle_plugin* plugin, radicle_form_key key, size_t index,
    radicle_form_key faction, int32_t modifier, uint32_t reaction) {
  fo4::FormKey target;
  return guarded(plugin, key, "unknown exception while setting a FACT relation", [&](const fo4::FormKey& form_key) {
    if (const auto status = require_faction(faction, target); status != RADICLE_STATUS_OK) return status;
    return faction_guarded("unknown exception while setting a FACT relation", [&] {
      fo4::forms::set_faction_relation(plugin->value, form_key, index,
                                       to_relation(target, modifier, reaction));
    });
  });
}

radicle_status radicle_plugin_remove_faction_relation(radicle_plugin* plugin, radicle_form_key key, size_t index) {
  return guarded(plugin, key, "unknown exception while removing a FACT relation", [&](const fo4::FormKey& form_key) {
    return faction_guarded("unknown exception while removing a FACT relation", [&] {
      fo4::forms::remove_faction_relation(plugin->value, form_key, index);
    });
  });
}

radicle_status radicle_plugin_add_faction_rank(radicle_plugin* plugin, radicle_form_key key, uint32_t number,
    const radicle_faction_rank_input* titles) {
  clear_error();
  if (titles == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "titles are required");
  return guarded(plugin, key, "unknown exception while adding a FACT rank", [&](const fo4::FormKey& form_key) {
    fo4::forms::FactionRank rank;
    if (const auto status = to_rank(*titles, number, rank); status != RADICLE_STATUS_OK) return status;
    return faction_guarded("unknown exception while adding a FACT rank", [&] {
      fo4::forms::add_faction_rank(plugin->value, form_key, rank);
    });
  });
}

radicle_status radicle_plugin_set_faction_rank(radicle_plugin* plugin, radicle_form_key key, size_t index,
    uint32_t number, const radicle_faction_rank_input* titles) {
  clear_error();
  if (titles == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "titles are required");
  return guarded(plugin, key, "unknown exception while setting a FACT rank", [&](const fo4::FormKey& form_key) {
    fo4::forms::FactionRank rank;
    if (const auto status = to_rank(*titles, number, rank); status != RADICLE_STATUS_OK) return status;
    return faction_guarded("unknown exception while setting a FACT rank", [&] {
      fo4::forms::set_faction_rank(plugin->value, form_key, index, rank);
    });
  });
}

radicle_status radicle_plugin_remove_faction_rank(radicle_plugin* plugin, radicle_form_key key, size_t index) {
  return guarded(plugin, key, "unknown exception while removing a FACT rank", [&](const fo4::FormKey& form_key) {
    return faction_guarded("unknown exception while removing a FACT rank", [&] {
      fo4::forms::remove_faction_rank(plugin->value, form_key, index);
    });
  });
}

}  // extern "C"
