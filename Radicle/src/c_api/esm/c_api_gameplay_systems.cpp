#include "c_api_forms_internal.hpp"
#include "fo4/c_api_gameplay.h"
#include "fo4/c_api_records.h"
#include "fo4/c_api_sound.h"
#include "fo4/environment/gameplay_systems.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using namespace radicle_c_forms_detail;

struct ActorValueInfoHolder {
  radicle_actor_value_info view{};
  TextStore text;
  std::vector<const char*> enum_names;
};

struct NpcCompanionHolder {
  radicle_npc_companion_metadata view{};
  std::vector<radicle_form_key> packages;
  std::vector<radicle_form_key> keywords;
  std::vector<radicle_npc_faction_membership> factions;
  std::vector<radicle_companion_av_prop> properties;
};

struct VatsBodyPartListHolder {
  radicle_vats_body_part_list view{};
  TextStore text;
  std::vector<radicle_vats_body_part> parts;
};

struct WorkshopRecipeHolder {
  radicle_workshop_recipe view{};
  TextStore text;
  std::vector<radicle_form_key> category_keywords;
  std::vector<radicle_workshop_component_cost> components;
};

struct WorkshopStaticHolder {
  radicle_workshop_static_info view{};
  TextStore text;
  std::vector<radicle_form_key> keywords;
  std::vector<radicle_activator_property> properties;
};

struct WorkshopKeywordHolder {
  radicle_workshop_keyword_info view{};
  TextStore text;
};

struct RadioReceiverHolder {
  radicle_radio_receiver_info view{};
  TextStore text;
};

struct RadioStationHolder {
  radicle_radio_station_info view{};
  TextStore text;
  std::vector<radicle_radio_broadcast_entry> entries;
};

fo4::env::CompanionAffinityConfig from_c_affinity_config(
    const radicle_companion_affinity_config& in) {
  fo4::env::CompanionAffinityConfig out;
  out.threshold_hated = in.threshold_hated;
  out.threshold_disliked = in.threshold_disliked;
  out.threshold_neutral = in.threshold_neutral;
  out.threshold_liked = in.threshold_liked;
  out.threshold_admired = in.threshold_admired;
  out.threshold_idolized = in.threshold_idolized;
  out.threshold_infatuated = in.threshold_infatuated;
  out.event_size_small = in.event_size_small;
  out.event_size_medium = in.event_size_medium;
  out.event_size_large = in.event_size_large;
  out.event_size_huge = in.event_size_huge;
  out.event_cooldown_hours = in.event_cooldown_hours;
  out.command_max_distance = in.command_max_distance;
  out.gmst_override_mask = in.gmst_override_mask;
  return out;
}

fo4::env::VatsConfig from_c_vats_config(const radicle_vats_config& in) {
  fo4::env::VatsConfig out;
  out.min_chance = in.min_chance;
  out.max_chance = in.max_chance;
  out.target_select_cam_time = in.target_select_cam_time;
  out.cam_zoom_in_time = in.cam_zoom_in_time;
  out.menu_time_scale = in.menu_time_scale;
  out.playback_time_scale = in.playback_time_scale;
  out.max_engage_distance = in.max_engage_distance;
  out.base_ap_cost = in.base_ap_cost;
  out.melee_ap_mult = in.melee_ap_mult;
  out.distance_factor = in.distance_factor;
  out.perception_bonus = in.perception_bonus;
  out.crit_meter_max = in.crit_meter_max;
  out.crit_meter_fill_base = in.crit_meter_fill_base;
  out.crit_meter_fill_luck_mult = in.crit_meter_fill_luck_mult;
  out.crit_damage_mult = in.crit_damage_mult;
  out.vats_damage_mult = in.vats_damage_mult;
  out.player_damage_mult = in.player_damage_mult;
  out.stranger_chance = in.stranger_chance;
  out.gmst_override_mask = in.gmst_override_mask;
  return out;
}

}  // namespace

extern "C" {

radicle_status radicle_actor_value_info_decode(const radicle_env* env,
                                               const radicle_record* record,
                                               const radicle_actor_value_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding AVIF", [&] {
    const auto decoded = fo4::env::decode_actor_value_info(env->value, *to_ref(record));
    auto holder = std::make_unique<ActorValueInfoHolder>();
    auto& v = holder->view;
    v.form_key = to_c_key(*env, decoded.form_key);
    holder->text.keep(decoded.full_name, v.full_name_kind, v.full_name, v.full_name_string_id);
    holder->text.keep(decoded.description,
                      v.description_kind,
                      v.description,
                      v.description_string_id);
    v.abbreviation = holder->text.keep(decoded.abbreviation);
    set_optional(decoded.flags, v.has_flags, v.flags);
    set_optional(decoded.av_type, v.has_av_type, v.av_type);
    set_optional(decoded.default_value, v.has_default_value, v.default_value);
    holder->enum_names.reserve(decoded.enum_names.size());
    for (const auto& name : decoded.enum_names) {
      holder->enum_names.push_back(holder->text.keep(std::string_view(name)));
    }
    v.enum_names = holder->enum_names.empty() ? nullptr : holder->enum_names.data();
    v.enum_name_count = holder->enum_names.size();
    v.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_actor_value_info_free(const radicle_actor_value_info* info) {
  if (info == nullptr) return;
  delete static_cast<ActorValueInfoHolder*>(info->internal);
}

radicle_status radicle_companion_affinity_config_decode(
    const radicle_env* env,
    radicle_companion_affinity_config* out_config) {
  clear_error();
  if (env == nullptr || out_config == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_config are required");
  }
  return guarded("unknown exception while decoding companion affinity config", [&] {
    const auto cfg = fo4::env::decode_companion_affinity_config(env->value);
    out_config->threshold_hated = cfg.threshold_hated;
    out_config->threshold_disliked = cfg.threshold_disliked;
    out_config->threshold_neutral = cfg.threshold_neutral;
    out_config->threshold_liked = cfg.threshold_liked;
    out_config->threshold_admired = cfg.threshold_admired;
    out_config->threshold_idolized = cfg.threshold_idolized;
    out_config->threshold_infatuated = cfg.threshold_infatuated;
    out_config->event_size_small = cfg.event_size_small;
    out_config->event_size_medium = cfg.event_size_medium;
    out_config->event_size_large = cfg.event_size_large;
    out_config->event_size_huge = cfg.event_size_huge;
    out_config->event_cooldown_hours = cfg.event_cooldown_hours;
    out_config->command_max_distance = cfg.command_max_distance;
    out_config->gmst_override_mask = cfg.gmst_override_mask;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_companion_affinity_classify(
    float affinity,
    const radicle_companion_affinity_config* config,
    radicle_companion_affinity_tier* out_tier) {
  clear_error();
  if (config == nullptr || out_tier == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "config and out_tier are required");
  }
  const auto tier =
      fo4::env::classify_companion_affinity(affinity, from_c_affinity_config(*config));
  *out_tier = static_cast<radicle_companion_affinity_tier>(tier);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_npc_companion_metadata_decode(
    const radicle_env* env,
    const radicle_record* npc,
    const radicle_npc_companion_metadata** out_meta) {
  clear_error();
  if (out_meta != nullptr) *out_meta = nullptr;
  if (const auto status = require_env_record(env, npc, out_meta); status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding NPC_ companion metadata", [&] {
    const auto decoded = fo4::env::decode_npc_companion_metadata(env->value, *to_ref(npc));
    auto holder = std::make_unique<NpcCompanionHolder>();
    auto& v = holder->view;
    v.npc = to_c_key(*env, decoded.npc);
    v.acbs_flags = decoded.acbs_flags;
    v.disposition_base = decoded.disposition_base;
    v.bleedout_override = decoded.bleedout_override;
    v.essential = decoded.essential ? 1u : 0u;
    v.protected_actor = decoded.protected_actor ? 1u : 0u;
    v.unique = decoded.unique ? 1u : 0u;
    v.invulnerable = decoded.invulnerable ? 1u : 0u;
    v.doesnt_bleed = decoded.doesnt_bleed ? 1u : 0u;
    v.no_bleedout_recovery = decoded.no_bleedout_recovery ? 1u : 0u;
    v.is_ghost = decoded.is_ghost ? 1u : 0u;
    v.is_companion_candidate = decoded.is_companion_candidate ? 1u : 0u;
    v.voice_type = to_c_key(*env, decoded.voice_type);
    v.class_form = to_c_key(*env, decoded.class_form);
    v.default_outfit = to_c_key(*env, decoded.default_outfit);
    v.sleep_outfit = to_c_key(*env, decoded.sleep_outfit);
    v.spectator_override_list = to_c_key(*env, decoded.spectator_override_list);
    v.observe_dead_override_list = to_c_key(*env, decoded.observe_dead_override_list);
    v.guard_warn_override_list = to_c_key(*env, decoded.guard_warn_override_list);
    v.combat_override_list = to_c_key(*env, decoded.combat_override_list);

    holder->packages.reserve(decoded.packages.size());
    for (const auto& pk : decoded.packages) holder->packages.push_back(to_c_key(*env, pk));
    v.packages = holder->packages.empty() ? nullptr : holder->packages.data();
    v.package_count = holder->packages.size();

    holder->keywords.reserve(decoded.keywords.size());
    for (const auto& kw : decoded.keywords) holder->keywords.push_back(to_c_key(*env, kw));
    v.keywords = holder->keywords.empty() ? nullptr : holder->keywords.data();
    v.keyword_count = holder->keywords.size();

    holder->factions.reserve(decoded.factions.size());
    for (const auto& fac : decoded.factions) {
      holder->factions.push_back({to_c_key(*env, fac.faction), static_cast<int32_t>(fac.rank)});
    }
    v.factions = holder->factions.empty() ? nullptr : holder->factions.data();
    v.faction_count = holder->factions.size();

    holder->properties.reserve(decoded.properties.size());
    for (const auto& prop : decoded.properties) {
      holder->properties.push_back({to_c_key(*env, prop.actor_value), prop.value});
    }
    v.properties = holder->properties.empty() ? nullptr : holder->properties.data();
    v.property_count = holder->properties.size();

    v.internal = holder.get();
    *out_meta = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_npc_companion_metadata_free(const radicle_npc_companion_metadata* meta) {
  if (meta == nullptr) return;
  delete static_cast<NpcCompanionHolder*>(meta->internal);
}

radicle_status radicle_vats_config_decode(const radicle_env* env, radicle_vats_config* out_config) {
  clear_error();
  if (env == nullptr || out_config == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_config are required");
  }
  return guarded("unknown exception while decoding VATS config", [&] {
    const auto cfg = fo4::env::decode_vats_config(env->value);
    out_config->min_chance = cfg.min_chance;
    out_config->max_chance = cfg.max_chance;
    out_config->target_select_cam_time = cfg.target_select_cam_time;
    out_config->cam_zoom_in_time = cfg.cam_zoom_in_time;
    out_config->menu_time_scale = cfg.menu_time_scale;
    out_config->playback_time_scale = cfg.playback_time_scale;
    out_config->max_engage_distance = cfg.max_engage_distance;
    out_config->base_ap_cost = cfg.base_ap_cost;
    out_config->melee_ap_mult = cfg.melee_ap_mult;
    out_config->distance_factor = cfg.distance_factor;
    out_config->perception_bonus = cfg.perception_bonus;
    out_config->crit_meter_max = cfg.crit_meter_max;
    out_config->crit_meter_fill_base = cfg.crit_meter_fill_base;
    out_config->crit_meter_fill_luck_mult = cfg.crit_meter_fill_luck_mult;
    out_config->crit_damage_mult = cfg.crit_damage_mult;
    out_config->vats_damage_mult = cfg.vats_damage_mult;
    out_config->player_damage_mult = cfg.player_damage_mult;
    out_config->stranger_chance = cfg.stranger_chance;
    out_config->gmst_override_mask = cfg.gmst_override_mask;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_vats_compute_hit_chance(const radicle_vats_config* config,
                                               float weapon_range,
                                               float distance,
                                               float body_part_to_hit_percent,
                                               int32_t perception,
                                               float accuracy_mult,
                                               float* out_chance) {
  clear_error();
  if (config == nullptr || out_chance == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "config and out_chance are required");
  }
  *out_chance = fo4::env::vats_compute_hit_chance(from_c_vats_config(*config),
                                                  weapon_range,
                                                  distance,
                                                  body_part_to_hit_percent,
                                                  perception,
                                                  accuracy_mult);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_vats_compute_ap_cost(const radicle_vats_config* config,
                                            float weapon_ap_cost,
                                            float agility_mult,
                                            uint8_t is_melee,
                                            float* out_ap_cost) {
  clear_error();
  if (config == nullptr || out_ap_cost == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "config and out_ap_cost are required");
  }
  *out_ap_cost = fo4::env::vats_compute_ap_cost(
      from_c_vats_config(*config), weapon_ap_cost, agility_mult, is_melee != 0);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_vats_compute_crit_fill(const radicle_vats_config* config,
                                              int32_t luck,
                                              float crit_mult,
                                              float* out_crit_fill) {
  clear_error();
  if (config == nullptr || out_crit_fill == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "config and out_crit_fill are required");
  }
  *out_crit_fill =
      fo4::env::vats_compute_crit_fill(from_c_vats_config(*config), luck, crit_mult);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_vats_compute_limb_damage(const radicle_vats_config* config,
                                                float base_damage,
                                                float limb_damage_mult,
                                                uint8_t is_critical,
                                                float extra_crit_mult,
                                                float* out_damage) {
  clear_error();
  if (config == nullptr || out_damage == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "config and out_damage are required");
  }
  *out_damage = fo4::env::vats_compute_limb_damage(from_c_vats_config(*config),
                                                   base_damage,
                                                   limb_damage_mult,
                                                   is_critical != 0,
                                                   extra_crit_mult);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_vats_body_parts_decode(const radicle_env* env,
                                              const radicle_record* bptd,
                                              const radicle_vats_body_part_list** out_list) {
  clear_error();
  if (out_list != nullptr) *out_list = nullptr;
  if (const auto status = require_env_record(env, bptd, out_list); status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding BPTD VATS body parts", [&] {
    const auto decoded = fo4::env::decode_vats_body_parts(env->value, *to_ref(bptd));
    auto holder = std::make_unique<VatsBodyPartListHolder>();
    auto& v = holder->view;
    v.bptd = to_c_key(*env, decoded.bptd);
    holder->parts.reserve(decoded.parts.size());
    for (const auto& src : decoded.parts) {
      radicle_vats_body_part dst{};
      holder->text.keep(src.name, dst.name_kind, dst.name, dst.name_string_id);
      dst.part_node = holder->text.keep(src.part_node);
      dst.vats_target = holder->text.keep(src.vats_target);
      dst.has_data = src.has_data ? 1u : 0u;
      dst.damage_mult = src.damage_mult;
      dst.flags = src.flags;
      dst.part_type = src.part_type;
      dst.health_percent = src.health_percent;
      dst.to_hit_chance = src.to_hit_chance;
      dst.explodable_explosion_chance = src.explodable_explosion_chance;
      dst.non_lethal_dismemberment_chance = src.non_lethal_dismemberment_chance;
      dst.geometry_segment_index = src.geometry_segment_index;
      dst.severable = src.severable ? 1u : 0u;
      dst.hit_reaction = src.hit_reaction ? 1u : 0u;
      dst.explodable = src.explodable ? 1u : 0u;
      dst.on_cripple = src.on_cripple ? 1u : 0u;
      dst.is_vats_targetable = src.is_vats_targetable ? 1u : 0u;
      dst.actor_value = to_c_key(*env, src.actor_value);
      holder->parts.push_back(dst);
    }
    v.parts = holder->parts.empty() ? nullptr : holder->parts.data();
    v.part_count = holder->parts.size();
    v.internal = holder.get();
    *out_list = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_vats_body_parts_free(const radicle_vats_body_part_list* list) {
  if (list == nullptr) return;
  delete static_cast<VatsBodyPartListHolder*>(list->internal);
}

radicle_status radicle_workshop_recipe_decode(const radicle_env* env,
                                              const radicle_record* record,
                                              const radicle_workshop_recipe** out_recipe) {
  clear_error();
  if (out_recipe != nullptr) *out_recipe = nullptr;
  if (const auto status = require_env_record(env, record, out_recipe);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding workshop COBJ", [&] {
    const auto decoded = fo4::env::decode_workshop_recipe(env->value, *to_ref(record));
    auto holder = std::make_unique<WorkshopRecipeHolder>();
    auto& v = holder->view;
    v.cobj = to_c_key(*env, decoded.cobj);
    v.kind = static_cast<radicle_workshop_recipe_kind>(decoded.kind);
    v.workbench_keyword = to_c_key(*env, decoded.workbench_keyword);
    v.created_object = to_c_key(*env, decoded.created_object);
    set_optional(decoded.created_count, v.has_created_count, v.created_count);
    set_optional(decoded.priority, v.has_priority, v.priority);
    holder->text.keep(decoded.description,
                      v.description_kind,
                      v.description,
                      v.description_string_id);
    holder->category_keywords.reserve(decoded.category_keywords.size());
    for (const auto& kw : decoded.category_keywords) {
      holder->category_keywords.push_back(to_c_key(*env, kw));
    }
    v.category_keywords =
        holder->category_keywords.empty() ? nullptr : holder->category_keywords.data();
    v.category_keyword_count = holder->category_keywords.size();

    holder->components.reserve(decoded.components.size());
    for (const auto& comp : decoded.components) {
      holder->components.push_back({to_c_key(*env, comp.component), comp.count});
    }
    v.components = holder->components.empty() ? nullptr : holder->components.data();
    v.component_count = holder->components.size();
    v.condition_count = decoded.condition_count;
    v.internal = holder.get();
    *out_recipe = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_workshop_recipe_free(const radicle_workshop_recipe* recipe) {
  if (recipe == nullptr) return;
  delete static_cast<WorkshopRecipeHolder*>(recipe->internal);
}

radicle_status radicle_workshop_static_decode(const radicle_env* env,
                                              const radicle_record* record,
                                              const radicle_workshop_static_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding workshop STAT", [&] {
    const auto decoded = fo4::env::decode_workshop_static(env->value, *to_ref(record));
    auto holder = std::make_unique<WorkshopStaticHolder>();
    auto& v = holder->view;
    v.stat = to_c_key(*env, decoded.stat);
    if (decoded.bounds) {
      v.has_bounds = 1;
      for (std::size_t i = 0; i < 3; ++i) {
        v.bounds_min[i] = decoded.bounds->min[i];
        v.bounds_max[i] = decoded.bounds->max[i];
      }
    }
    v.model = holder->text.keep(decoded.model);
    set_optional(decoded.max_angle, v.has_max_angle, v.max_angle);
    v.directional_material = to_c_key(*env, decoded.directional_material);
    v.preview_transform = to_c_key(*env, decoded.preview_transform);
    v.can_scrap = decoded.can_scrap ? 1u : 0u;
    v.can_store = decoded.can_store ? 1u : 0u;
    v.can_move = decoded.can_move ? 1u : 0u;
    v.can_be_powered = decoded.can_be_powered ? 1u : 0u;
    v.has_snap_behavior = decoded.has_snap_behavior ? 1u : 0u;

    holder->keywords.reserve(decoded.keywords.size());
    for (const auto& kw : decoded.keywords) holder->keywords.push_back(to_c_key(*env, kw));
    v.keywords = holder->keywords.empty() ? nullptr : holder->keywords.data();
    v.keyword_count = holder->keywords.size();

    holder->properties.reserve(decoded.properties.size());
    for (const auto& prop : decoded.properties) {
      holder->properties.push_back({to_c_key(*env, prop.actor_value), prop.value});
    }
    v.properties = holder->properties.empty() ? nullptr : holder->properties.data();
    v.property_count = holder->properties.size();

    v.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_workshop_static_free(const radicle_workshop_static_info* info) {
  if (info == nullptr) return;
  delete static_cast<WorkshopStaticHolder*>(info->internal);
}

radicle_status radicle_workshop_keyword_decode(const radicle_env* env,
                                               const radicle_record* record,
                                               const radicle_workshop_keyword_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding workshop KYWD", [&] {
    const auto decoded = fo4::env::decode_workshop_keyword(env->value, *to_ref(record));
    auto holder = std::make_unique<WorkshopKeywordHolder>();
    auto& v = holder->view;
    v.kywd = to_c_key(*env, decoded.kywd);
    v.editor_id = holder->text.keep(decoded.editor_id);
    holder->text.keep(decoded.full_name, v.full_name_kind, v.full_name, v.full_name_string_id);
    v.notes = holder->text.keep(decoded.notes);
    v.legacy_display_name = holder->text.keep(decoded.legacy_display_name);
    if (decoded.color_rgba) {
      v.has_color = 1;
      for (std::size_t i = 0; i < 4; ++i) v.color_rgba[i] = (*decoded.color_rgba)[i];
    }
    set_optional(decoded.keyword_type, v.has_keyword_type, v.keyword_type);
    v.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_workshop_keyword_free(const radicle_workshop_keyword_info* info) {
  if (info == nullptr) return;
  delete static_cast<WorkshopKeywordHolder*>(info->internal);
}

radicle_status radicle_workshop_budget_decode(const radicle_env* env,
                                              uint32_t triangles_used,
                                              uint32_t draws_used,
                                              radicle_workshop_budget* out_budget) {
  clear_error();
  if (env == nullptr || out_budget == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_budget are required");
  }
  return guarded("unknown exception while decoding workshop budget", [&] {
    const auto decoded = fo4::env::decode_workshop_budget(env->value, triangles_used, draws_used);
    out_budget->max_triangles = decoded.max_triangles;
    out_budget->max_draws = decoded.max_draws;
    out_budget->triangles_used = decoded.triangles_used;
    out_budget->draws_used = decoded.draws_used;
    out_budget->percent_used = decoded.percent_used;
    out_budget->over_budget = decoded.over_budget ? 1u : 0u;
    out_budget->gmst_override_mask = decoded.gmst_override_mask;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_radio_receiver_decode(const radicle_env* env,
                                             const radicle_record* record,
                                             const radicle_radio_receiver_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = require_env_record(env, record, out_info);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding radio receiver", [&] {
    const auto decoded = fo4::env::decode_radio_receiver(env->value, *to_ref(record));
    auto holder = std::make_unique<RadioReceiverHolder>();
    auto& v = holder->view;
    v.form_key = to_c_key(*env, decoded.form_key);
    v.base_activator = to_c_key(*env, decoded.base_activator);
    holder->text.keep(decoded.full_name, v.full_name_kind, v.full_name, v.full_name_string_id);
    v.model = holder->text.keep(decoded.model);
    v.has_xrdo = decoded.has_xrdo ? 1u : 0u;
    v.frequency = decoded.frequency;
    v.min_weak_distance = decoded.min_weak_distance;
    v.max_weak_distance = decoded.max_weak_distance;
    v.radio_flags = decoded.radio_flags;
    v.ignores_distance_checks = decoded.ignores_distance_checks ? 1u : 0u;
    set_optional(decoded.activator_flags, v.has_activator_flags, v.activator_flags);
    v.is_radio_activator = decoded.is_radio_activator ? 1u : 0u;
    v.radio_receiver_sound = to_c_key(*env, decoded.radio_receiver_sound);
    v.looping_sound = to_c_key(*env, decoded.looping_sound);
    v.activate_sound = to_c_key(*env, decoded.activate_sound);
    v.interaction_keyword = to_c_key(*env, decoded.interaction_keyword);
    v.has_placement = decoded.has_placement ? 1u : 0u;
    for (std::size_t i = 0; i < 3; ++i) {
      v.position[i] = decoded.position[i];
      v.rotation[i] = decoded.rotation[i];
    }
    v.scale = decoded.scale;
    v.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_radio_receiver_free(const radicle_radio_receiver_info* info) {
  if (info == nullptr) return;
  delete static_cast<RadioReceiverHolder*>(info->internal);
}

radicle_status radicle_radio_signal_strength(const radicle_radio_receiver_info* receiver,
                                             float distance,
                                             float* out_strength) {
  clear_error();
  if (receiver == nullptr || out_strength == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "receiver and out_strength are required");
  }
  fo4::env::RadioReceiverData data;
  data.has_xrdo = receiver->has_xrdo != 0;
  data.frequency = receiver->frequency;
  data.min_weak_distance = receiver->min_weak_distance;
  data.max_weak_distance = receiver->max_weak_distance;
  data.radio_flags = receiver->radio_flags;
  data.ignores_distance_checks = receiver->ignores_distance_checks != 0;
  *out_strength = fo4::env::radio_compute_signal_strength(data, distance);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_radio_station_decode(const radicle_env* env,
                                            const radicle_record* quest,
                                            const radicle_radio_station_info** out_station) {
  clear_error();
  if (out_station != nullptr) *out_station = nullptr;
  if (const auto status = require_env_record(env, quest, out_station);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while decoding radio station QUST", [&] {
    const auto decoded = fo4::env::decode_radio_station(env->value, *to_ref(quest));
    auto holder = std::make_unique<RadioStationHolder>();
    auto& v = holder->view;
    v.quest = to_c_key(*env, decoded.quest);
    holder->text.keep(decoded.full_name, v.full_name_kind, v.full_name, v.full_name_string_id);
    if (decoded.quest_flags && decoded.quest_priority && decoded.quest_type) {
      v.has_quest_data = 1;
      v.quest_flags = *decoded.quest_flags;
      v.quest_priority = *decoded.quest_priority;
      v.quest_type = *decoded.quest_type;
    }
    v.topic_count = decoded.topic_count;
    v.radio_scene_count = decoded.radio_scene_count;

    holder->entries.reserve(decoded.entries.size());
    for (const auto& src : decoded.entries) {
      radicle_radio_broadcast_entry dst{};
      dst.topic = to_c_key(*env, src.topic);
      dst.info = to_c_key(*env, src.info);
      dst.speaker = to_c_key(*env, src.speaker);
      dst.sound = to_c_key(*env, src.sound);
      dst.shared_info = to_c_key(*env, src.shared_info);
      dst.start_scene = to_c_key(*env, src.start_scene);
      dst.info_flags = src.info_flags;
      dst.has_reset_hours = src.has_reset_hours ? 1u : 0u;
      dst.reset_hours = src.reset_hours;
      dst.response_count = src.response_count;
      dst.condition_count = src.condition_count;
      dst.is_dj_commentary = src.is_dj_commentary ? 1u : 0u;
      dst.is_music_track = src.is_music_track ? 1u : 0u;
      dst.first_response_text = holder->text.keep(src.first_response_text);
      holder->entries.push_back(dst);
    }
    v.entries = holder->entries.empty() ? nullptr : holder->entries.data();
    v.entry_count = holder->entries.size();
    v.internal = holder.get();
    *out_station = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_radio_station_free(const radicle_radio_station_info* station) {
  if (station == nullptr) return;
  delete static_cast<RadioStationHolder*>(station->internal);
}

}  // extern "C"
