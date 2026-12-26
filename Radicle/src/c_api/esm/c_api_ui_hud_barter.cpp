#include "fo4/c_api_gameplay.h"
#include "fo4/c_api_ui_records.h"

#include "c_api_forms_internal.hpp"

#include "fo4/environment/ui_hud_barter_decoders.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/placed_reference.hpp"

// --- c_api_ui_hud_barter.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using namespace radicle_c_forms_detail;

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

}  // namespace

extern "C" {

radicle_status radicle_hud_stealth_config_read(const radicle_env* env, radicle_hud_stealth_config* out_config) {
  return guarded(env, out_config, "unknown exception while reading HUD/stealth config",
                 [&](radicle_hud_stealth_config& out) {
    const auto cfg = fo4::env::decode_hud_stealth_config(env->value);
    out.compass_max_visible_distance = cfg.compass_max_visible_distance;
    out.compass_min_visible_distance = cfg.compass_min_visible_distance;
    out.compass_icon_max_scale = cfg.compass_icon_max_scale;
    out.compass_icon_min_scale = cfg.compass_icon_min_scale;
    out.sneak_max_distance = cfg.sneak_max_distance;
    out.sneak_running_mult = cfg.sneak_running_mult;
    out.sneak_light_mult = cfg.sneak_light_mult;
    out.sneak_equipped_weight_base = cfg.sneak_equipped_weight_base;
    out.sneak_equipped_weight_mult = cfg.sneak_equipped_weight_mult;
    out.sneak_action_mult = cfg.sneak_action_mult;
    out.detection_level_caution = cfg.detection_level_caution;
    out.detection_level_danger = cfg.detection_level_danger;
    out.activate_pick_length = cfg.activate_pick_length;
    out.activate_pick_radius = cfg.activate_pick_radius;
    out.power_armor_battery_drain_rate = cfg.power_armor_battery_drain_rate;
    out.power_armor_low_battery_threshold = cfg.power_armor_low_battery_threshold;
    out.power_armor_sprint_drain_mult = cfg.power_armor_sprint_drain_mult;
    out.overridden_count = cfg.overridden_count;
  }, "env and out_config are required");
}

radicle_status radicle_compass_marker_resolve(const radicle_env* env, const radicle_record* record, float viewer_x,
    float viewer_y, float viewer_z, float viewer_yaw_deg, radicle_compass_marker_info** out_info) {
  return guarded(env, record, out_info, "unknown exception while resolving compass marker",
                 [&](TextHolder<radicle_compass_marker_info>& h) {
    const auto decoded = fo4::env::resolve_compass_marker(
        env->value, *to_ref(record), viewer_x, viewer_y, viewer_z, viewer_yaw_deg);
    auto& v = h.view;
    v.record = to_c_key(*env, decoded.record);
    v.marker_ref = to_c_key(*env, decoded.marker_ref);
    v.location = to_c_key(*env, decoded.location);
    fill_text(h.text, decoded.full_name, v.full_name);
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
  });
}

void radicle_compass_marker_free(radicle_compass_marker_info* info) {
  free_holder<TextHolder<radicle_compass_marker_info>>(info);
}

radicle_status radicle_holotape_decode(const radicle_env* env, const radicle_record* record,
    radicle_holotape_info** out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding holotape NOTE",
                 [&](TextHolder<radicle_holotape_info>& h) {
    const auto decoded = fo4::env::decode_holotape_info(env->value, *to_ref(record));
    auto& v = h.view;
    v.record = to_c_key(*env, decoded.record);
    fill_text(h.text, decoded.full_name, v.full_name);
    if (decoded.note_type) {
      v.has_note_type = 1;
      v.note_type = *decoded.note_type;
    }
    v.program_swf = h.text.keep(decoded.program_swf);
    v.target_form = to_c_key(*env, decoded.target_form);
    v.model = h.text.keep(decoded.model);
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
  });
}

void radicle_holotape_free(radicle_holotape_info* info) {
  free_holder<TextHolder<radicle_holotape_info>>(info);
}

radicle_status radicle_pipboy_classify_record(const radicle_env* env, const radicle_record* record,
    radicle_pipboy_category_info* out_info) {
  if (out_info) *out_info = {};
  return guarded(env, record, out_info, "unknown exception while classifying Pip-Boy record",
                 [&](radicle_pipboy_category_info& out) {
    const auto decoded = fo4::env::classify_pipboy_record(env->value, *to_ref(record));
    out.record = to_c_key(*env, decoded.record);
    out.tab = static_cast<radicle_pipboy_tab>(decoded.tab);
    out.subtab = static_cast<radicle_pipboy_subtab>(decoded.subtab);
    out.is_junk = decoded.is_junk ? 1 : 0;
    out.is_mod = decoded.is_mod ? 1 : 0;
    out.is_holotape = decoded.is_holotape ? 1 : 0;
    out.is_magazine_or_book = decoded.is_magazine_or_book ? 1 : 0;
    out.is_quest_item = decoded.is_quest_item ? 1 : 0;
    out.has_value_weight = decoded.has_value_weight ? 1 : 0;
    out.value = decoded.value;
    out.weight = decoded.weight;
    out.keyword_count = decoded.keyword_count;
  });
}

radicle_status radicle_favorites_vats_dialogue_ui_config_read(const radicle_env* env,
    radicle_favorites_vats_dialogue_ui_config* out_config) {
  return guarded(env, out_config, "unknown exception while reading favorites/VATS/dialogue UI config",
                 [&](radicle_favorites_vats_dialogue_ui_config& out) {
    const auto cfg = fo4::env::decode_favorites_vats_dialogue_ui_config(env->value);
    out.favorites_cross_slots = cfg.favorites_cross_slots;
    out.favorites_arm_depth = cfg.favorites_arm_depth;
    out.vats_max_engage_distance = cfg.vats_max_engage_distance;
    out.vats_hit_chance_mult = cfg.vats_hit_chance_mult;
    out.vats_action_points_base = cfg.vats_action_points_base;
    out.vats_critical_charge_base = cfg.vats_critical_charge_base;
    out.vats_player_damage_mult = cfg.vats_player_damage_mult;
    out.vats_time_scale = cfg.vats_time_scale;
    out.dialogue_camera_max_distance = cfg.dialogue_camera_max_distance;
    out.dialogue_subtitle_max_distance = cfg.dialogue_subtitle_max_distance;
    out.speech_challenge_easy_chance = cfg.speech_challenge_easy_chance;
    out.speech_challenge_medium_chance = cfg.speech_challenge_medium_chance;
    out.speech_challenge_hard_chance = cfg.speech_challenge_hard_chance;
    out.overridden_count = cfg.overridden_count;
  }, "env and out_config are required");
}

radicle_status radicle_ui_binding_metadata_decode(const radicle_env* env, const radicle_record* record,
    radicle_ui_binding_metadata* out_info) {
  if (out_info) *out_info = {};
  return guarded(env, record, out_info, "unknown exception while decoding UI binding metadata",
                 [&](radicle_ui_binding_metadata& out) {
    const auto decoded = fo4::env::decode_ui_binding_metadata(env->value, *to_ref(record));
    out.record = to_c_key(*env, decoded.record);
    out.can_favorite = decoded.can_favorite ? 1 : 0;
    out.default_slot_group = decoded.default_slot_group;
    out.has_vats_data = decoded.has_vats_data ? 1 : 0;
    out.vats_ap_cost = decoded.vats_ap_cost;
    out.vats_body_part_count = decoded.vats_body_part_count;
    out.dialogue_response_slot = decoded.dialogue_response_slot;
    out.speech_challenge_level = decoded.speech_challenge_level;
    out.camera_target_form = to_c_key(*env, decoded.camera_target_form);
    out.equip_type = to_c_key(*env, decoded.equip_type);
  });
}

radicle_status radicle_barter_curve_config_read(const radicle_env* env, radicle_barter_curve_config* out_config) {
  return guarded(env, out_config, "unknown exception while reading barter curve config",
                 [&](radicle_barter_curve_config& out) {
    const auto cfg = fo4::env::decode_barter_curve_config(env->value);
    out.barter_max = cfg.barter_max;
    out.barter_min = cfg.barter_min;
    out.barter_buy_min = cfg.barter_buy_min;
    out.barter_sell_max = cfg.barter_sell_max;
    out.charisma_slope = cfg.charisma_slope;
    out.overridden_count = cfg.overridden_count;
  }, "env and out_config are required");
}

radicle_status radicle_barter_evaluate_prices(const radicle_barter_curve_config* config,  float base_value, 
    float charisma,  float buy_perk_mult,  float sell_perk_mult,  radicle_barter_price_quote* out_quote) {
  clear_error();
  if (out_quote != nullptr) *out_quote = {};
  if (!radicle_c_detail::all_present(config, out_quote)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "config and out_quote are required");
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

radicle_status radicle_vendor_info_decode(const radicle_env* env, const radicle_record* record,
    radicle_vendor_info* out_info) {
  if (out_info) *out_info = {};
  return guarded(env, record, out_info, "unknown exception while decoding vendor info",
                 [&](radicle_vendor_info& out) {
    const auto decoded = fo4::env::decode_vendor_info(env->value, *to_ref(record));
    out.source_record = to_c_key(*env, decoded.source_record);
    out.has_vendor_faction = decoded.vendor_faction ? 1 : 0;
    out.vendor_faction = to_c_key(*env, decoded.vendor_faction);
    out.is_vendor = decoded.is_vendor ? 1 : 0;
    out.buy_sell_list = to_c_key(*env, decoded.buy_sell_list);
    out.merchant_container_ref = to_c_key(*env, decoded.merchant_container_ref);
    out.merchant_container_base = to_c_key(*env, decoded.merchant_container_base);
    out.has_hours = decoded.has_hours ? 1 : 0;
    out.start_hour = decoded.start_hour;
    out.end_hour = decoded.end_hour;
    out.radius = decoded.radius;
    out.only_buys_stolen = decoded.only_buys_stolen ? 1 : 0;
    out.not_buy_sell = decoded.not_buy_sell ? 1 : 0;
  });
}

radicle_status radicle_quickloot_preview_resolve(const radicle_env* env, const radicle_record* record,
    radicle_quickloot_preview** out_preview) {
  return guarded(env, record, out_preview, "unknown exception while resolving QuickLoot preview",
                 [&](QuickLootHolder& h) {
    const auto decoded = fo4::env::resolve_quickloot_preview(env->value, *to_ref(record));
    auto& v = h.view;
    v.source_record = to_c_key(*env, decoded.source_record);
    v.base_record = to_c_key(*env, decoded.base_record);
    fill_text(h.text, decoded.display_name, v.display_name);
    v.is_locked = decoded.is_locked ? 1 : 0;
    v.lock_level = decoded.lock_level;
    v.is_owned = decoded.is_owned ? 1 : 0;
    v.owner = to_c_key(*env, decoded.owner);
    v.is_empty = decoded.is_empty ? 1 : 0;
    v.total_item_count = decoded.total_item_count;
    v.total_value = decoded.total_value;
    v.total_weight = decoded.total_weight;
    h.items.reserve(decoded.items.size());
    for (const auto& entry : decoded.items) {
      radicle_quickloot_item row{};
      row.item = to_c_key(*env, entry.item);
      row.count = entry.count;
      row.has_stats = entry.has_stats ? 1 : 0;
      row.unit_value = entry.unit_value;
      row.unit_weight = entry.unit_weight;
      h.items.push_back(row);
    }
    v.items = data_or_null(h.items);
    v.item_count = h.items.size();
  });
}

void radicle_quickloot_preview_free(radicle_quickloot_preview* preview) {
  free_holder<QuickLootHolder>(preview);
}

radicle_status radicle_lockpick_curve_config_read(const radicle_env* env, radicle_lockpick_curve_config* out_config) {
  return guarded(env, out_config, "unknown exception while reading lockpick curve config",
                 [&](radicle_lockpick_curve_config& out) {
    const auto cfg = fo4::env::decode_lockpick_curve_config(env->value);
    out.sweet_spot_base_deg = cfg.sweet_spot_base_deg;
    out.sweet_spot_level_mult = cfg.sweet_spot_level_mult;
    out.partial_pick_base_deg = cfg.partial_pick_base_deg;
    out.partial_pick_level_mult = cfg.partial_pick_level_mult;
    out.pick_break_base = cfg.pick_break_base;
    out.pick_break_level_mult = cfg.pick_break_level_mult;
    out.max_level_novice = cfg.max_level_novice;
    out.max_level_advanced = cfg.max_level_advanced;
    out.max_level_expert = cfg.max_level_expert;
    out.max_level_master = cfg.max_level_master;
    out.overridden_count = cfg.overridden_count;
  }, "env and out_config are required");
}

radicle_status radicle_lockpick_evaluate_difficulty(const radicle_lockpick_curve_config* config,  uint8_t lock_level, 
    float perk_sweet_spot_mult,  radicle_lockpick_difficulty_profile* out_profile) {
  clear_error();
  if (out_profile != nullptr) *out_profile = {};
  if (!radicle_c_detail::all_present(config, out_profile))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "config and out_profile are required");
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

radicle_status radicle_terminal_hacking_decode(const radicle_env* env, const radicle_record* record,
    radicle_terminal_hacking_info** out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding terminal hacking info",
                 [&](TerminalHackingHolder& h) {
    const auto decoded = fo4::env::decode_terminal_hacking_info(env->value, *to_ref(record));
    auto& v = h.view;
    v.terminal = to_c_key(*env, decoded.terminal);
    v.source_ref = to_c_key(*env, decoded.source_ref);
    fill_text(h.text, decoded.full_name, v.full_name);
    fill_text(h.text, decoded.header_text, v.header_text);
    fill_text(h.text, decoded.welcome_text, v.welcome_text);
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
    h.sub_terminals.reserve(decoded.sub_terminals.size());
    for (const auto& st : decoded.sub_terminals) {
      h.sub_terminals.push_back(to_c_key(*env, st));
    }
    v.sub_terminals = data_or_null(h.sub_terminals);
    v.sub_terminal_count = h.sub_terminals.size();
    h.holotapes.reserve(decoded.holotapes.size());
    for (const auto& ht : decoded.holotapes) {
      h.holotapes.push_back(to_c_key(*env, ht));
    }
    v.holotapes = data_or_null(h.holotapes);
    v.holotape_count = h.holotapes.size();
  });
}

void radicle_terminal_hacking_free(radicle_terminal_hacking_info* info) {
  free_holder<TerminalHackingHolder>(info);
}

radicle_status radicle_crafting_recipe_resolve(const radicle_env* env, const radicle_record* record,
    radicle_crafting_recipe_resolved** out_recipe) {
  return guarded(env, record, out_recipe, "unknown exception while resolving crafting recipe",
                 [&](CraftingRecipeHolder& h) {
    const auto decoded = fo4::env::resolve_crafting_recipe(env->value, *to_ref(record));
    auto& v = h.view;
    v.recipe = to_c_key(*env, decoded.recipe);
    v.workbench_keyword = to_c_key(*env, decoded.workbench_keyword);
    v.created_object = to_c_key(*env, decoded.created_object);
    v.created_count = decoded.created_count;
    v.priority = decoded.priority;
    fill_text(h.text, decoded.description, v.description);
    v.preview_model = h.text.keep(decoded.preview_model);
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
    h.categories.reserve(decoded.categories.size());
    for (const auto& cat : decoded.categories) {
      radicle_crafting_category_entry row{};
      row.keyword = to_c_key(*env, cat.keyword);
      row.editor_id = h.text.keep(cat.editor_id);
      fill_text(h.text, cat.full_name, row.full_name);
      h.categories.push_back(row);
    }
    v.categories = data_or_null(h.categories);
    v.category_count = h.categories.size();

    h.ingredients.reserve(decoded.ingredients.size());
    for (const auto& ing : decoded.ingredients) {
      radicle_crafting_ingredient row{};
      row.form = to_c_key(*env, ing.form);
      row.count = ing.count;
      row.is_component = ing.is_component ? 1 : 0;
      h.ingredients.push_back(row);
    }
    v.ingredients = data_or_null(h.ingredients);
    v.ingredient_count = h.ingredients.size();

    h.perk_gates.reserve(decoded.perk_gates.size());
    for (const auto& gate : decoded.perk_gates) {
      radicle_crafting_perk_gate row{};
      row.perk = to_c_key(*env, gate.perk);
      row.required_rank = gate.required_rank;
      h.perk_gates.push_back(row);
    }
    v.perk_gates = data_or_null(h.perk_gates);
    v.perk_gate_count = h.perk_gates.size();
  });
}

void radicle_crafting_recipe_resolved_free(radicle_crafting_recipe_resolved* recipe) {
  free_holder<CraftingRecipeHolder>(recipe);
}

radicle_status radicle_crafting_category_decode(const radicle_env* env, const radicle_record* record,
    radicle_crafting_category_metadata** out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding crafting category",
                 [&](TextHolder<radicle_crafting_category_metadata>& h) {
    const auto decoded = fo4::env::decode_crafting_category(env->value, *to_ref(record));
    auto& v = h.view;
    v.record = to_c_key(*env, decoded.record);
    v.editor_id = h.text.keep(decoded.editor_id);
    fill_text(h.text, decoded.full_name, v.full_name);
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
    v.display_model = h.text.keep(decoded.display_model);
    if (decoded.workbench_type) {
      v.has_workbench_type = 1;
      v.workbench_type = *decoded.workbench_type;
    }
    v.associated_form = to_c_key(*env, decoded.associated_form);
  });
}

void radicle_crafting_category_metadata_free(radicle_crafting_category_metadata* info) {
  free_holder<TextHolder<radicle_crafting_category_metadata>>(info);
}

}  // extern "C"

// --- c_api_cell.cpp ---
namespace {

template <typename Fn>
radicle_status create_cell_guarded(radicle_plugin* plugin,
                                   radicle_form_key* out_key,
                                   const char* what,
                                   Fn&& fn) {
  return guarded(what, [&] {
    try {
      const auto key = fn();
      *out_key = {plugin->value.key.filename().data(), key.local().value()};
      return RADICLE_STATUS_OK;
    } catch (const fo4::forms::CellError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

const fo4::env::RecordRef* ref_for(const radicle_env& env,
                                   const fo4::FormKey& key,
                                   const fo4::Record* record) {
  for (const auto& version : env.value.versions(key)) {
    if (version.record == record) return &version;
  }
  return nullptr;
}

radicle_status find_cell(const radicle_env* env,
                         radicle_form_key worldspace,
                         int32_t x,
                         int32_t y,
                         bool persistent,
                         const radicle_record** out_record) {
  if (env == nullptr || out_record == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_record are required");
  *out_record = nullptr;
  const auto key = to_form_key(worldspace);
  if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid worldspace key is required");
  if (!persistent && (!fo4::forms::exterior_cell_coordinate_valid(x) ||
                      !fo4::forms::exterior_cell_coordinate_valid(y))) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                "exterior CELL coordinates must be within -110..110");
  }
  return guarded("unknown exception while finding an exterior cell", [&] {
    const auto index = env->value.find_plugin(key->owner().filename());
    if (!index) return fail(RADICLE_STATUS_NOT_FOUND, "the worldspace plugin is not loaded");
    try {
      const auto& plugin = env->value.plugin(*index);
      const auto* record = persistent ? fo4::forms::find_persistent_exterior_cell(plugin, *key)
                                      : fo4::forms::find_exterior_cell(plugin, *key, x, y);
      if (record == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "no matching exterior cell");
      const auto* ref = ref_for(*env, record->form_key, record);
      if (ref == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "cell is not indexed by the environment");
      *out_record = to_handle(ref);
      return RADICLE_STATUS_OK;
    } catch (const fo4::forms::CellError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

}  // namespace

extern "C" {

radicle_status radicle_exterior_cell_layout_for(int32_t x, int32_t y, radicle_exterior_cell_layout* out_layout) {
  clear_error();
  if (out_layout == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_layout is required");
  return guarded("unknown exception while computing an exterior cell layout", [&] {
    try {
      const auto layout = fo4::forms::exterior_cell_grid_layout(x, y);
      out_layout->cell_x = layout.cell_x;
      out_layout->cell_y = layout.cell_y;
      out_layout->block_x = layout.block_x;
      out_layout->block_y = layout.block_y;
      out_layout->subblock_x = layout.subblock_x;
      out_layout->subblock_y = layout.subblock_y;
      return RADICLE_STATUS_OK;
    } catch (const fo4::forms::CellError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

radicle_status radicle_exterior_cell_coordinate_valid(int32_t coordinate, int32_t* out_valid) {
  clear_error();
  if (out_valid == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_valid is required");
  *out_valid = fo4::forms::exterior_cell_coordinate_valid(coordinate) ? 1 : 0;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_plugin_create_exterior_cell(radicle_plugin* plugin, 
    const radicle_exterior_cell_creation* creation,  radicle_form_key* out_key) {
  clear_error();
  if (out_key != nullptr) *out_key = {nullptr, 0};
  if (!radicle_c_detail::all_present(plugin, creation, out_key))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, creation and out_key are required");
  const auto worldspace = to_form_key(creation->worldspace);
  if (!worldspace) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid worldspace key is required");
  if (!text_representable(creation->editor_id)) return bad_text();
  return create_cell_guarded(plugin, out_key, "unknown exception while creating an exterior cell", [&] {
    fo4::forms::ExteriorCellCreation input;
    input.worldspace = *worldspace;
    input.x = creation->x;
    input.y = creation->y;
    input.editor_id = optional_view(creation->editor_id);
    input.flags = creation->flags;
    return fo4::forms::create_exterior_cell(plugin->value, input);
  });
}

radicle_status radicle_plugin_create_interior_cell(radicle_plugin* plugin, const char* editor_id,
    radicle_form_key* out_key) {
  clear_error();
  if (out_key != nullptr) *out_key = {nullptr, 0};
  if (!radicle_c_detail::all_present(plugin, editor_id, out_key))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, editor ID and out_key are required");
  if (!text_representable(editor_id)) return bad_text();
  return create_cell_guarded(plugin, out_key, "unknown exception while creating an interior cell", [&] {
    return fo4::forms::create_interior_cell(plugin->value, editor_id);
  });
}

radicle_status radicle_plugin_create_worldspace_persistent_cell(radicle_plugin* plugin, radicle_form_key worldspace,
    uint16_t flags, radicle_form_key* out_key) {
  clear_error();
  if (out_key != nullptr) *out_key = {nullptr, 0};
  const auto world = to_form_key(worldspace);
  if (plugin == nullptr || out_key == nullptr || !world) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid worldspace key and out_key are required");
  }
  return create_cell_guarded(plugin, out_key, "unknown exception while creating a persistent cell", [&] {
    return fo4::forms::create_worldspace_persistent_cell(plugin->value, *world, flags);
  });
}

radicle_status radicle_plugin_create_raw_cell_child(radicle_plugin* plugin,  radicle_form_key cell, 
    const char* signature,  int32_t persistent,  uint32_t local_id,  uint16_t form_version,  radicle_form_key* out_key
    ) {
  clear_error();
  if (out_key != nullptr) *out_key = {nullptr, 0};
  const auto cell_key = to_form_key(cell);
  const auto parsed = to_signature(signature);
  if (plugin == nullptr || out_key == nullptr || !cell_key || !parsed) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                "plugin, a valid cell key, a four-character signature and out_key are required");
  }
  return guarded("unknown exception while creating a raw cell child", [&] {
    fo4::forms::RawCellChildCreation creation;
    creation.cell = *cell_key;
    creation.signature = *parsed;
    creation.persistent = persistent != 0;
    creation.local_id = local_id;
    creation.form_version = form_version;
    try {
      const auto result = fo4::forms::create_raw_cell_child(plugin->value, creation);
      switch (result.status) {
        case fo4::forms::RawCellChildStatus::created:
          *out_key = {plugin->value.key.filename().data(), result.key.local().value()};
          return RADICLE_STATUS_OK;
        case fo4::forms::RawCellChildStatus::cell_missing:
          return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such CELL record");
        case fo4::forms::RawCellChildStatus::not_a_cell:
          return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the parent record is not a CELL");
        case fo4::forms::RawCellChildStatus::not_a_cell_child_type:
          return fail(RADICLE_STATUS_INVALID_ARGUMENT, "signature is not a placed reference type or LAND");
        case fo4::forms::RawCellChildStatus::persistent_land:
          return fail(RADICLE_STATUS_INVALID_ARGUMENT, "LAND cannot be placed in the persistent group");
        case fo4::forms::RawCellChildStatus::id_out_of_range:
          return fail(RADICLE_STATUS_INVALID_ARGUMENT, "local id is outside this plugin's local FormID range");
        case fo4::forms::RawCellChildStatus::id_taken:
          return fail(RADICLE_STATUS_INVALID_ARGUMENT, "local id is already used by a record in this plugin");
      }
      return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown raw cell child status");
    } catch (const fo4::forms::PlacedReferenceError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

radicle_status radicle_env_find_exterior_cell(const radicle_env* env,  radicle_form_key worldspace,  int32_t x, 
    int32_t y,  const radicle_record** out_record) {
  clear_error();
  return find_cell(env, worldspace, x, y, false, out_record);
}

radicle_status radicle_env_find_persistent_exterior_cell(const radicle_env* env,  radicle_form_key worldspace, 
    const radicle_record** out_record) {
  clear_error();
  return find_cell(env, worldspace, 0, 0, true, out_record);
}

}  // extern "C"
