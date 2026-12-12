#include "c_api_forms_internal.hpp"
#include "fo4/c_api_gameplay.h"
#include "fo4/c_api_ui_records.h"
#include "fo4/environment/ui_hud_barter_decoders.hpp"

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

struct CompassMarkerHolder {
  radicle_compass_marker_info view{};
  TextStore text;
};

struct HolotapeHolder {
  radicle_holotape_info view{};
  TextStore text;
};

struct QuickLootHolder {
  radicle_quickloot_preview view{};
  TextStore text;
  std::vector<radicle_quickloot_item> items;
};

struct TerminalHackingHolder {
  radicle_terminal_hacking_info view{};
  TextStore text;
  std::vector<radicle_form_key> sub_terminals;
  std::vector<radicle_form_key> holotapes;
};

struct CraftingRecipeHolder {
  radicle_crafting_recipe_resolved view{};
  TextStore text;
  std::vector<radicle_crafting_category_entry> categories;
  std::vector<radicle_crafting_ingredient> ingredients;
  std::vector<radicle_crafting_perk_gate> perk_gates;
};

struct CraftingCategoryHolder {
  radicle_crafting_category_metadata view{};
  TextStore text;
};

}  // namespace

extern "C" {

radicle_status radicle_hud_stealth_config_read(const radicle_env* env,
                                               radicle_hud_stealth_config* out_config) {
  clear_error();
  if (out_config != nullptr) *out_config = {};
  if (env == nullptr || out_config == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_config are required");
  }
  return guarded("unknown exception while reading HUD/stealth config", [&] {
    const auto cfg = fo4::env::decode_hud_stealth_config(env->value);
    out_config->compass_max_visible_distance = cfg.compass_max_visible_distance;
    out_config->compass_min_visible_distance = cfg.compass_min_visible_distance;
    out_config->compass_icon_max_scale = cfg.compass_icon_max_scale;
    out_config->compass_icon_min_scale = cfg.compass_icon_min_scale;
    out_config->sneak_max_distance = cfg.sneak_max_distance;
    out_config->sneak_running_mult = cfg.sneak_running_mult;
    out_config->sneak_light_mult = cfg.sneak_light_mult;
    out_config->sneak_equipped_weight_base = cfg.sneak_equipped_weight_base;
    out_config->sneak_equipped_weight_mult = cfg.sneak_equipped_weight_mult;
    out_config->sneak_action_mult = cfg.sneak_action_mult;
    out_config->detection_level_caution = cfg.detection_level_caution;
    out_config->detection_level_danger = cfg.detection_level_danger;
    out_config->activate_pick_length = cfg.activate_pick_length;
    out_config->activate_pick_radius = cfg.activate_pick_radius;
    out_config->power_armor_battery_drain_rate = cfg.power_armor_battery_drain_rate;
    out_config->power_armor_low_battery_threshold = cfg.power_armor_low_battery_threshold;
    out_config->power_armor_sprint_drain_mult = cfg.power_armor_sprint_drain_mult;
    out_config->overridden_count = cfg.overridden_count;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_compass_marker_resolve(const radicle_env* env,
                                              const radicle_record* record,
                                              float viewer_x,
                                              float viewer_y,
                                              float viewer_z,
                                              float viewer_yaw_deg,
                                              radicle_compass_marker_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while resolving compass marker", [&] {
    const auto decoded = fo4::env::resolve_compass_marker(
        env->value, *to_ref(record), viewer_x, viewer_y, viewer_z, viewer_yaw_deg);
    auto holder = std::make_unique<CompassMarkerHolder>();
    auto& v = holder->view;
    v.record = to_c_key(*env, decoded.record);
    v.marker_ref = to_c_key(*env, decoded.marker_ref);
    v.location = to_c_key(*env, decoded.location);
    fill_text(holder->text, decoded.full_name, v.full_name);
    v.has_map_marker = decoded.has_map_marker ? 1 : 0;
    v.marker_type = decoded.marker_type;
    v.marker_flags = decoded.marker_flags;
    v.has_position = decoded.has_position ? 1 : 0;
    v.world_pos[0] = decoded.world_pos[0];
    v.world_pos[1] = decoded.world_pos[1];
    v.world_pos[2] = decoded.world_pos[2];
    v.distance_2d = decoded.distance_2d;
    v.distance_3d = decoded.distance_3d;
    v.delta_z = decoded.delta_z;
    v.bearing_deg = decoded.bearing_deg;
    v.within_visible_range = decoded.within_visible_range ? 1 : 0;
    v.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_compass_marker_free(radicle_compass_marker_info* info) {
  if (info != nullptr) delete static_cast<CompassMarkerHolder*>(info->internal);
}

radicle_status radicle_holotape_decode(const radicle_env* env,
                                       const radicle_record* record,
                                       radicle_holotape_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding holotape NOTE", [&] {
    const auto decoded = fo4::env::decode_holotape_info(env->value, *to_ref(record));
    auto holder = std::make_unique<HolotapeHolder>();
    auto& v = holder->view;
    v.record = to_c_key(*env, decoded.record);
    fill_text(holder->text, decoded.full_name, v.full_name);
    if (decoded.note_type) {
      v.has_note_type = 1;
      v.note_type = *decoded.note_type;
    }
    v.program_swf = holder->text.keep(decoded.program_swf);
    v.target_form = to_c_key(*env, decoded.target_form);
    v.model = holder->text.keep(decoded.model);
    v.pickup_sound = to_c_key(*env, decoded.pickup_sound);
    v.putdown_sound = to_c_key(*env, decoded.putdown_sound);
    if (decoded.value && decoded.weight) {
      v.has_data = 1;
      v.value = *decoded.value;
      v.weight = *decoded.weight;
    }
    v.is_minigame = decoded.is_minigame ? 1 : 0;
    v.has_terminal = decoded.has_terminal ? 1 : 0;
    v.has_voice_or_sound = decoded.has_voice_or_sound ? 1 : 0;
    v.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_holotape_free(radicle_holotape_info* info) {
  if (info != nullptr) delete static_cast<HolotapeHolder*>(info->internal);
}

radicle_status radicle_pipboy_classify_record(const radicle_env* env,
                                              const radicle_record* record,
                                              radicle_pipboy_category_info* out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = {};
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while classifying Pip-Boy record", [&] {
    const auto decoded = fo4::env::classify_pipboy_record(env->value, *to_ref(record));
    out_info->record = to_c_key(*env, decoded.record);
    out_info->tab = static_cast<radicle_pipboy_tab>(decoded.tab);
    out_info->subtab = static_cast<radicle_pipboy_subtab>(decoded.subtab);
    out_info->is_junk = decoded.is_junk ? 1 : 0;
    out_info->is_mod = decoded.is_mod ? 1 : 0;
    out_info->is_holotape = decoded.is_holotape ? 1 : 0;
    out_info->is_magazine_or_book = decoded.is_magazine_or_book ? 1 : 0;
    out_info->is_quest_item = decoded.is_quest_item ? 1 : 0;
    out_info->has_value_weight = decoded.has_value_weight ? 1 : 0;
    out_info->value = decoded.value;
    out_info->weight = decoded.weight;
    out_info->keyword_count = decoded.keyword_count;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_favorites_vats_dialogue_ui_config_read(
    const radicle_env* env,
    radicle_favorites_vats_dialogue_ui_config* out_config) {
  clear_error();
  if (out_config != nullptr) *out_config = {};
  if (env == nullptr || out_config == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_config are required");
  }
  return guarded("unknown exception while reading favorites/VATS/dialogue UI config", [&] {
    const auto cfg = fo4::env::decode_favorites_vats_dialogue_ui_config(env->value);
    out_config->favorites_cross_slots = cfg.favorites_cross_slots;
    out_config->favorites_arm_depth = cfg.favorites_arm_depth;
    out_config->vats_max_engage_distance = cfg.vats_max_engage_distance;
    out_config->vats_hit_chance_mult = cfg.vats_hit_chance_mult;
    out_config->vats_action_points_base = cfg.vats_action_points_base;
    out_config->vats_critical_charge_base = cfg.vats_critical_charge_base;
    out_config->vats_player_damage_mult = cfg.vats_player_damage_mult;
    out_config->vats_time_scale = cfg.vats_time_scale;
    out_config->dialogue_camera_max_distance = cfg.dialogue_camera_max_distance;
    out_config->dialogue_subtitle_max_distance = cfg.dialogue_subtitle_max_distance;
    out_config->speech_challenge_easy_chance = cfg.speech_challenge_easy_chance;
    out_config->speech_challenge_medium_chance = cfg.speech_challenge_medium_chance;
    out_config->speech_challenge_hard_chance = cfg.speech_challenge_hard_chance;
    out_config->overridden_count = cfg.overridden_count;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ui_binding_metadata_decode(const radicle_env* env,
                                                  const radicle_record* record,
                                                  radicle_ui_binding_metadata* out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = {};
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding UI binding metadata", [&] {
    const auto decoded = fo4::env::decode_ui_binding_metadata(env->value, *to_ref(record));
    out_info->record = to_c_key(*env, decoded.record);
    out_info->can_favorite = decoded.can_favorite ? 1 : 0;
    out_info->default_slot_group = decoded.default_slot_group;
    out_info->has_vats_data = decoded.has_vats_data ? 1 : 0;
    out_info->vats_ap_cost = decoded.vats_ap_cost;
    out_info->vats_body_part_count = decoded.vats_body_part_count;
    out_info->dialogue_response_slot = decoded.dialogue_response_slot;
    out_info->speech_challenge_level = decoded.speech_challenge_level;
    out_info->camera_target_form = to_c_key(*env, decoded.camera_target_form);
    out_info->equip_type = to_c_key(*env, decoded.equip_type);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_barter_curve_config_read(const radicle_env* env,
                                                radicle_barter_curve_config* out_config) {
  clear_error();
  if (out_config != nullptr) *out_config = {};
  if (env == nullptr || out_config == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_config are required");
  }
  return guarded("unknown exception while reading barter curve config", [&] {
    const auto cfg = fo4::env::decode_barter_curve_config(env->value);
    out_config->barter_max = cfg.barter_max;
    out_config->barter_min = cfg.barter_min;
    out_config->barter_buy_min = cfg.barter_buy_min;
    out_config->barter_sell_max = cfg.barter_sell_max;
    out_config->charisma_slope = cfg.charisma_slope;
    out_config->overridden_count = cfg.overridden_count;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_barter_evaluate_prices(const radicle_barter_curve_config* config,
                                              float base_value,
                                              float charisma,
                                              float buy_perk_mult,
                                              float sell_perk_mult,
                                              radicle_barter_price_quote* out_quote) {
  clear_error();
  if (out_quote != nullptr) *out_quote = {};
  if (config == nullptr || out_quote == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "config and out_quote are required");
  }
  fo4::env::BarterCurveConfig cfg;
  cfg.barter_max = config->barter_max;
  cfg.barter_min = config->barter_min;
  cfg.barter_buy_min = config->barter_buy_min;
  cfg.barter_sell_max = config->barter_sell_max;
  cfg.charisma_slope = config->charisma_slope;
  const auto quote = fo4::env::evaluate_barter_prices(cfg, base_value, charisma, buy_perk_mult, sell_perk_mult);
  out_quote->buy_multiplier = quote.buy_multiplier;
  out_quote->sell_multiplier = quote.sell_multiplier;
  out_quote->buy_price = quote.buy_price;
  out_quote->sell_price = quote.sell_price;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_vendor_info_decode(const radicle_env* env,
                                          const radicle_record* record,
                                          radicle_vendor_info* out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = {};
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding vendor info", [&] {
    const auto decoded = fo4::env::decode_vendor_info(env->value, *to_ref(record));
    out_info->source_record = to_c_key(*env, decoded.source_record);
    out_info->has_vendor_faction = decoded.vendor_faction ? 1 : 0;
    out_info->vendor_faction = to_c_key(*env, decoded.vendor_faction);
    out_info->is_vendor = decoded.is_vendor ? 1 : 0;
    out_info->buy_sell_list = to_c_key(*env, decoded.buy_sell_list);
    out_info->merchant_container_ref = to_c_key(*env, decoded.merchant_container_ref);
    out_info->merchant_container_base = to_c_key(*env, decoded.merchant_container_base);
    out_info->has_hours = decoded.has_hours ? 1 : 0;
    out_info->start_hour = decoded.start_hour;
    out_info->end_hour = decoded.end_hour;
    out_info->radius = decoded.radius;
    out_info->only_buys_stolen = decoded.only_buys_stolen ? 1 : 0;
    out_info->not_buy_sell = decoded.not_buy_sell ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_quickloot_preview_resolve(const radicle_env* env,
                                                 const radicle_record* record,
                                                 radicle_quickloot_preview** out_preview) {
  clear_error();
  if (out_preview != nullptr) *out_preview = nullptr;
  if (const auto status = require_env_record(env, record, out_preview);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while resolving QuickLoot preview", [&] {
    const auto decoded = fo4::env::resolve_quickloot_preview(env->value, *to_ref(record));
    auto holder = std::make_unique<QuickLootHolder>();
    auto& v = holder->view;
    v.source_record = to_c_key(*env, decoded.source_record);
    v.base_record = to_c_key(*env, decoded.base_record);
    fill_text(holder->text, decoded.display_name, v.display_name);
    v.is_locked = decoded.is_locked ? 1 : 0;
    v.lock_level = decoded.lock_level;
    v.is_owned = decoded.is_owned ? 1 : 0;
    v.owner = to_c_key(*env, decoded.owner);
    v.is_empty = decoded.is_empty ? 1 : 0;
    v.total_item_count = decoded.total_item_count;
    v.total_value = decoded.total_value;
    v.total_weight = decoded.total_weight;
    holder->items.reserve(decoded.items.size());
    for (const auto& entry : decoded.items) {
      radicle_quickloot_item row{};
      row.item = to_c_key(*env, entry.item);
      row.count = entry.count;
      row.has_stats = entry.has_stats ? 1 : 0;
      row.unit_value = entry.unit_value;
      row.unit_weight = entry.unit_weight;
      holder->items.push_back(row);
    }
    v.items = holder->items.empty() ? nullptr : holder->items.data();
    v.item_count = holder->items.size();
    v.internal = holder.get();
    *out_preview = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_quickloot_preview_free(radicle_quickloot_preview* preview) {
  if (preview != nullptr) delete static_cast<QuickLootHolder*>(preview->internal);
}

radicle_status radicle_lockpick_curve_config_read(const radicle_env* env,
                                                  radicle_lockpick_curve_config* out_config) {
  clear_error();
  if (out_config != nullptr) *out_config = {};
  if (env == nullptr || out_config == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_config are required");
  }
  return guarded("unknown exception while reading lockpick curve config", [&] {
    const auto cfg = fo4::env::decode_lockpick_curve_config(env->value);
    out_config->sweet_spot_base_deg = cfg.sweet_spot_base_deg;
    out_config->sweet_spot_level_mult = cfg.sweet_spot_level_mult;
    out_config->partial_pick_base_deg = cfg.partial_pick_base_deg;
    out_config->partial_pick_level_mult = cfg.partial_pick_level_mult;
    out_config->pick_break_base = cfg.pick_break_base;
    out_config->pick_break_level_mult = cfg.pick_break_level_mult;
    out_config->max_level_novice = cfg.max_level_novice;
    out_config->max_level_advanced = cfg.max_level_advanced;
    out_config->max_level_expert = cfg.max_level_expert;
    out_config->max_level_master = cfg.max_level_master;
    out_config->overridden_count = cfg.overridden_count;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_lockpick_evaluate_difficulty(
    const radicle_lockpick_curve_config* config,
    uint8_t lock_level,
    float perk_sweet_spot_mult,
    radicle_lockpick_difficulty_profile* out_profile) {
  clear_error();
  if (out_profile != nullptr) *out_profile = {};
  if (config == nullptr || out_profile == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "config and out_profile are required");
  }
  fo4::env::LockpickCurveConfig cfg;
  cfg.sweet_spot_base_deg = config->sweet_spot_base_deg;
  cfg.sweet_spot_level_mult = config->sweet_spot_level_mult;
  cfg.partial_pick_base_deg = config->partial_pick_base_deg;
  cfg.partial_pick_level_mult = config->partial_pick_level_mult;
  cfg.pick_break_base = config->pick_break_base;
  cfg.pick_break_level_mult = config->pick_break_level_mult;
  cfg.max_level_novice = config->max_level_novice;
  cfg.max_level_advanced = config->max_level_advanced;
  cfg.max_level_expert = config->max_level_expert;
  cfg.max_level_master = config->max_level_master;
  const auto prof = fo4::env::evaluate_lockpick_difficulty(cfg, lock_level, perk_sweet_spot_mult);
  out_profile->tier = prof.tier;
  out_profile->sweet_spot_angle_deg = prof.sweet_spot_angle_deg;
  out_profile->partial_angle_deg = prof.partial_angle_deg;
  out_profile->pick_break_rate = prof.pick_break_rate;
  out_profile->required_perk_rank = prof.required_perk_rank;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_terminal_hacking_decode(const radicle_env* env,
                                               const radicle_record* record,
                                               radicle_terminal_hacking_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding terminal hacking info", [&] {
    const auto decoded = fo4::env::decode_terminal_hacking_info(env->value, *to_ref(record));
    auto holder = std::make_unique<TerminalHackingHolder>();
    auto& v = holder->view;
    v.terminal = to_c_key(*env, decoded.terminal);
    v.source_ref = to_c_key(*env, decoded.source_ref);
    fill_text(holder->text, decoded.full_name, v.full_name);
    fill_text(holder->text, decoded.header_text, v.header_text);
    fill_text(holder->text, decoded.welcome_text, v.welcome_text);
    v.has_lock_level = decoded.has_lock_level ? 1 : 0;
    v.lock_level = decoded.lock_level;
    v.hacking_difficulty_tier = decoded.hacking_difficulty_tier;
    v.word_length = decoded.word_length;
    v.word_count = decoded.word_count;
    v.max_attempts = decoded.max_attempts;
    v.lockout_seconds = decoded.lockout_seconds;
    v.required_perk_rank = decoded.required_perk_rank;
    v.body_text_count = decoded.body_text_count;
    v.menu_item_count = decoded.menu_item_count;
    holder->sub_terminals.reserve(decoded.sub_terminals.size());
    for (const auto& st : decoded.sub_terminals) {
      holder->sub_terminals.push_back(to_c_key(*env, st));
    }
    v.sub_terminals = holder->sub_terminals.empty() ? nullptr : holder->sub_terminals.data();
    v.sub_terminal_count = holder->sub_terminals.size();
    holder->holotapes.reserve(decoded.holotapes.size());
    for (const auto& ht : decoded.holotapes) {
      holder->holotapes.push_back(to_c_key(*env, ht));
    }
    v.holotapes = holder->holotapes.empty() ? nullptr : holder->holotapes.data();
    v.holotape_count = holder->holotapes.size();
    v.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_terminal_hacking_free(radicle_terminal_hacking_info* info) {
  if (info != nullptr) delete static_cast<TerminalHackingHolder*>(info->internal);
}

radicle_status radicle_crafting_recipe_resolve(const radicle_env* env,
                                               const radicle_record* record,
                                               radicle_crafting_recipe_resolved** out_recipe) {
  clear_error();
  if (out_recipe != nullptr) *out_recipe = nullptr;
  if (const auto status = require_env_record(env, record, out_recipe);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while resolving crafting recipe", [&] {
    const auto decoded = fo4::env::resolve_crafting_recipe(env->value, *to_ref(record));
    auto holder = std::make_unique<CraftingRecipeHolder>();
    auto& v = holder->view;
    v.recipe = to_c_key(*env, decoded.recipe);
    v.workbench_keyword = to_c_key(*env, decoded.workbench_keyword);
    v.created_object = to_c_key(*env, decoded.created_object);
    v.created_count = decoded.created_count;
    v.priority = decoded.priority;
    fill_text(holder->text, decoded.description, v.description);
    v.preview_model = holder->text.keep(decoded.preview_model);
    v.preview_transform = to_c_key(*env, decoded.preview_transform);
    if (decoded.has_preview_bounds) {
      v.has_preview_bounds = 1;
      v.preview_bounds.min_x = decoded.preview_bounds_min[0];
      v.preview_bounds.min_y = decoded.preview_bounds_min[1];
      v.preview_bounds.min_z = decoded.preview_bounds_min[2];
      v.preview_bounds.max_x = decoded.preview_bounds_max[0];
      v.preview_bounds.max_y = decoded.preview_bounds_max[1];
      v.preview_bounds.max_z = decoded.preview_bounds_max[2];
    }
    holder->categories.reserve(decoded.categories.size());
    for (const auto& cat : decoded.categories) {
      radicle_crafting_category_entry row{};
      row.keyword = to_c_key(*env, cat.keyword);
      row.editor_id = holder->text.keep(cat.editor_id);
      fill_text(holder->text, cat.full_name, row.full_name);
      holder->categories.push_back(row);
    }
    v.categories = holder->categories.empty() ? nullptr : holder->categories.data();
    v.category_count = holder->categories.size();

    holder->ingredients.reserve(decoded.ingredients.size());
    for (const auto& ing : decoded.ingredients) {
      radicle_crafting_ingredient row{};
      row.form = to_c_key(*env, ing.form);
      row.count = ing.count;
      row.is_component = ing.is_component ? 1 : 0;
      holder->ingredients.push_back(row);
    }
    v.ingredients = holder->ingredients.empty() ? nullptr : holder->ingredients.data();
    v.ingredient_count = holder->ingredients.size();

    holder->perk_gates.reserve(decoded.perk_gates.size());
    for (const auto& gate : decoded.perk_gates) {
      radicle_crafting_perk_gate row{};
      row.perk = to_c_key(*env, gate.perk);
      row.required_rank = gate.required_rank;
      holder->perk_gates.push_back(row);
    }
    v.perk_gates = holder->perk_gates.empty() ? nullptr : holder->perk_gates.data();
    v.perk_gate_count = holder->perk_gates.size();
    v.internal = holder.get();
    *out_recipe = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_crafting_recipe_resolved_free(radicle_crafting_recipe_resolved* recipe) {
  if (recipe != nullptr) delete static_cast<CraftingRecipeHolder*>(recipe->internal);
}

radicle_status radicle_crafting_category_decode(const radicle_env* env,
                                                const radicle_record* record,
                                                radicle_crafting_category_metadata** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding crafting category", [&] {
    const auto decoded = fo4::env::decode_crafting_category(env->value, *to_ref(record));
    auto holder = std::make_unique<CraftingCategoryHolder>();
    auto& v = holder->view;
    v.record = to_c_key(*env, decoded.record);
    v.editor_id = holder->text.keep(decoded.editor_id);
    fill_text(holder->text, decoded.full_name, v.full_name);
    if (decoded.has_color) {
      v.has_color = 1;
      v.color_rgba[0] = decoded.color_rgba[0];
      v.color_rgba[1] = decoded.color_rgba[1];
      v.color_rgba[2] = decoded.color_rgba[2];
      v.color_rgba[3] = decoded.color_rgba[3];
    }
    if (decoded.keyword_type) {
      v.has_keyword_type = 1;
      v.keyword_type = *decoded.keyword_type;
    }
    v.display_model = holder->text.keep(decoded.display_model);
    if (decoded.workbench_type) {
      v.has_workbench_type = 1;
      v.workbench_type = *decoded.workbench_type;
    }
    v.associated_form = to_c_key(*env, decoded.associated_form);
    v.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_crafting_category_metadata_free(radicle_crafting_category_metadata* info) {
  if (info != nullptr) delete static_cast<CraftingCategoryHolder*>(info->internal);
}

}  // extern "C"
