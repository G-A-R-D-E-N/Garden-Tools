#include "c_api_forms_internal.hpp"
#include "fo4/c_api_dialogue.h"
#include "fo4/c_api_gameplay.h"
#include "fo4/c_api_sound.h"
#include "fo4/forms/combat_survival.hpp"
#include "fo4/forms/power_armor_dlc.hpp"
#include "fo4/forms/speech_surface.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <cstdint>
#include <optional>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using namespace radicle_c_forms_detail;

const fo4::Signature k_sig_mnam = fo4::Signature::from_string("MNAM");

radicle_status require_decodable_record(const fo4::Record& record) {
  try {
    fo4::require_decodable(record);
  } catch (const std::invalid_argument& error) {
    return fail(RADICLE_STATUS_PARSE_ERROR, error.what());
  }
  return RADICLE_STATUS_OK;
}

radicle_status require_signature(const radicle_record* record, const char* expected) {
  const auto& source = *to_ref(record)->record;
  if (source.header.signature != fo4::Signature::from_string(expected)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record has the wrong signature");
  }
  return require_decodable_record(source);
}

template <class Fn>
radicle_status parity_guarded(const char* what, Fn&& fn) {
  return guarded(what, [&]() -> radicle_status {
    try {
      return fn();
    } catch (const fo4::forms::CombatSurvivalError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    } catch (const fo4::forms::PowerArmorDlcError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    } catch (const fo4::forms::SpeechSurfaceError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    } catch (const fo4::env::EnvironmentError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

radicle_surface_impact_result to_c_impact_result(const radicle_env& env,
                                                 const fo4::forms::SurfaceImpactLookupResult& data) {
  radicle_surface_impact_result view{};
  view.found = static_cast<uint8_t>(data.found ? 1 : 0);
  view.matched_material = to_c_key(env, data.matched_material);
  view.parent_hops = data.parent_hops;
  view.impact_set = to_c_key(env, data.impact_set);
  view.impact = to_c_key(env, data.impact);
  view.has_sound1 = static_cast<uint8_t>(data.sound1 ? 1 : 0);
  view.sound1 = to_c_key(env, data.sound1);
  view.has_sound2 = static_cast<uint8_t>(data.sound2 ? 1 : 0);
  view.sound2 = to_c_key(env, data.sound2);
  view.has_hazard = static_cast<uint8_t>(data.hazard ? 1 : 0);
  view.hazard = to_c_key(env, data.hazard);
  view.has_explosion = static_cast<uint8_t>(data.explosion ? 1 : 0);
  view.explosion = to_c_key(env, data.explosion);
  view.has_texture_set = static_cast<uint8_t>(data.texture_set ? 1 : 0);
  view.texture_set = to_c_key(env, data.texture_set);
  view.sound_level = data.sound_level;
  return view;
}

}  // namespace

extern "C" {

radicle_status radicle_combat_sneak_tuning_decode(const radicle_env* env,
                                                  radicle_combat_sneak_tuning* out) {
  clear_error();
  if (env == nullptr || out == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out are required");
  }
  return parity_guarded("unknown exception while decoding combat sneak tuning", [&] {
    const auto data = fo4::forms::decode_combat_sneak_tuning(env->value);
    radicle_combat_sneak_tuning view{};
    view.sneak_attack_mult = data.sneak_attack_mult;
    view.sneak_ranged_attack_mult = data.sneak_ranged_attack_mult;
    view.sneak_melee_attack_mult = data.sneak_melee_attack_mult;
    view.sneak_unarmed_attack_mult = data.sneak_unarmed_attack_mult;
    view.sneak_critical_mult = data.sneak_critical_mult;
    view.sneak_distance_attenuation_exp = data.sneak_distance_attenuation_exp;
    view.bash_reach = data.bash_reach;
    view.bash_power_attack_mult = data.bash_power_attack_mult;
    view.block_h2h_mult = data.block_h2h_mult;
    view.block_max = data.block_max;
    view.block_skill_base = data.block_skill_base;
    view.stagger_attack_mult = data.stagger_attack_mult;
    view.stagger_block_mult = data.stagger_block_mult;
    view.stagger_max_duration = data.stagger_max_duration;
    view.present_mask = data.present_mask;
    view.gmst_found_count = data.gmst_found_count;
    *out = view;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_survival_tuning_decode(const radicle_env* env,
                                              radicle_survival_tuning* out) {
  clear_error();
  if (env == nullptr || out == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out are required");
  }
  return parity_guarded("unknown exception while decoding survival tuning", [&] {
    const auto data = fo4::forms::decode_survival_tuning(env->value);
    radicle_survival_tuning view{};
    view.player_damage_mult = data.player_damage_mult;
    view.enemy_damage_mult = data.enemy_damage_mult;
    view.no_fast_travel = data.no_fast_travel;
    view.ammo_weight_enabled = data.ammo_weight_enabled;
    view.disease_enabled = data.disease_enabled;
    view.sustenance_enabled = data.sustenance_enabled;
    view.hunger_level = data.hunger_level;
    view.thirst_level = data.thirst_level;
    view.fatigue_level = data.fatigue_level;
    view.adrenaline_kills = data.adrenaline_kills;
    view.adrenaline_max_rank = data.adrenaline_max_rank;
    view.hunger_check_hours = data.hunger_check_hours;
    view.thirst_check_hours = data.thirst_check_hours;
    view.fatigue_check_hours = data.fatigue_check_hours;
    view.present_mask = data.present_mask;
    view.globals_found_count = data.globals_found_count;
    *out = view;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_spell_disease_info_decode(const radicle_env* env,
                                                 const radicle_record* spell,
                                                 radicle_spell_disease_info* out) {
  clear_error();
  if (const auto status = require_env_record(env, spell, out); status != RADICLE_STATUS_OK) return status;
  if (const auto status = require_signature(spell, "SPEL"); status != RADICLE_STATUS_OK) return status;
  return parity_guarded("unknown exception while decoding SPEL disease info", [&] {
    const auto data = fo4::forms::decode_spell_disease_info(env->value, *to_ref(spell));
    radicle_spell_disease_info view{};
    view.spell = to_c_key(*env, data.spell);
    view.base_cost = data.base_cost;
    view.spit_flags = data.spit_flags;
    view.spell_type = data.spell_type;
    view.cast_type = data.cast_type;
    view.target_type = data.target_type;
    view.charge_time = data.charge_time;
    view.cast_duration = data.cast_duration;
    view.range = data.range;
    view.effect_count = data.effect_count;
    view.is_disease = static_cast<uint8_t>(data.is_disease ? 1 : 0);
    view.is_addiction = static_cast<uint8_t>(data.is_addiction ? 1 : 0);
    view.is_sustenance_effect = static_cast<uint8_t>(data.is_sustenance_effect ? 1 : 0);
    view.is_adrenaline = static_cast<uint8_t>(data.is_adrenaline ? 1 : 0);
    *out = view;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_consumable_survival_info_decode(const radicle_env* env,
                                                       const radicle_record* consumable,
                                                       radicle_consumable_survival_info* out) {
  clear_error();
  if (const auto status = require_env_record(env, consumable, out); status != RADICLE_STATUS_OK) return status;
  if (const auto status = require_signature(consumable, "ALCH"); status != RADICLE_STATUS_OK) return status;
  return parity_guarded("unknown exception while decoding ALCH survival info", [&] {
    const auto data = fo4::forms::decode_consumable_survival_info(env->value, *to_ref(consumable));
    radicle_consumable_survival_info view{};
    view.consumable = to_c_key(*env, data.consumable);
    view.value = data.value;
    view.weight = data.weight;
    view.enit_flags = data.enit_flags;
    view.addiction_chance = data.addiction_chance;
    view.has_addiction = static_cast<uint8_t>(data.addiction ? 1 : 0);
    view.addiction = to_c_key(*env, data.addiction);
    view.has_use_sound = static_cast<uint8_t>(data.use_sound ? 1 : 0);
    view.use_sound = to_c_key(*env, data.use_sound);
    view.effect_count = data.effect_count;
    view.is_food = static_cast<uint8_t>(data.is_food ? 1 : 0);
    view.is_drink = static_cast<uint8_t>(data.is_drink ? 1 : 0);
    view.is_medicine = static_cast<uint8_t>(data.is_medicine ? 1 : 0);
    view.is_poison = static_cast<uint8_t>(data.is_poison ? 1 : 0);
    view.is_caffeinated = static_cast<uint8_t>(data.is_caffeinated ? 1 : 0);
    view.is_disease_cure = static_cast<uint8_t>(data.is_disease_cure ? 1 : 0);
    view.is_herbal = static_cast<uint8_t>(data.is_herbal ? 1 : 0);
    *out = view;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_power_armor_race_decode(const radicle_env* env,
                                               const radicle_record* race,
                                               radicle_power_armor_race_info* out) {
  clear_error();
  if (const auto status = require_env_record(env, race, out); status != RADICLE_STATUS_OK) return status;
  if (const auto status = require_signature(race, "RACE"); status != RADICLE_STATUS_OK) return status;
  return parity_guarded("unknown exception while decoding power armor RACE", [&] {
    const auto data = fo4::forms::decode_power_armor_race(env->value, *to_ref(race));
    radicle_power_armor_race_info view{};
    view.race = to_c_key(*env, data.race);
    view.is_power_armor_race = static_cast<uint8_t>(data.is_power_armor_race ? 1 : 0);
    view.has_fusion_core_slot = static_cast<uint8_t>(data.has_fusion_core_slot ? 1 : 0);
    view.race_flags = data.race_flags;
    view.keyword_count = data.keyword_count;
    *out = view;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_power_armor_piece_decode(const radicle_env* env,
                                                const radicle_record* armor,
                                                radicle_power_armor_piece_info* out) {
  clear_error();
  if (const auto status = require_env_record(env, armor, out); status != RADICLE_STATUS_OK) return status;
  if (const auto status = require_signature(armor, "ARMO"); status != RADICLE_STATUS_OK) return status;
  return parity_guarded("unknown exception while decoding power armor ARMO", [&] {
    const auto data = fo4::forms::decode_power_armor_piece(env->value, *to_ref(armor));
    radicle_power_armor_piece_info view{};
    view.armor = to_c_key(*env, data.armor);
    view.is_power_armor = static_cast<uint8_t>(data.is_power_armor ? 1 : 0);
    view.is_frame = static_cast<uint8_t>(data.is_frame ? 1 : 0);
    view.slot = static_cast<radicle_power_armor_slot>(static_cast<int>(data.slot));
    view.biped_flags = data.biped_flags;
    view.health = data.health;
    view.armor_rating = data.armor_rating;
    view.value = data.value;
    view.weight = data.weight;
    view.has_race = static_cast<uint8_t>(data.race ? 1 : 0);
    view.race = to_c_key(*env, data.race);
    view.keyword_count = data.keyword_count;
    *out = view;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_dlc_settlement_classify(const radicle_env* env,
                                               const radicle_record* record,
                                               radicle_dlc_settlement_classification* out) {
  clear_error();
  if (const auto status = require_env_record(env, record, out); status != RADICLE_STATUS_OK) return status;
  const auto& source = *to_ref(record)->record;
  if (source.header.signature != fo4::Signature::from_string("COBJ") &&
      source.header.signature != fo4::Signature::from_string("ACTI")) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record must be COBJ or ACTI");
  }
  if (const auto status = require_decodable_record(source); status != RADICLE_STATUS_OK) return status;
  return parity_guarded("unknown exception while classifying DLC settlement record", [&] {
    const auto data = fo4::forms::classify_dlc_settlement_record(env->value, *to_ref(record));
    radicle_dlc_settlement_classification view{};
    view.record = to_c_key(*env, data.record);
    view.pack = static_cast<radicle_dlc_settlement_pack>(static_cast<int>(data.pack));
    view.category = static_cast<radicle_dlc_settlement_category>(static_cast<int>(data.category));
    view.has_workbench_keyword = static_cast<uint8_t>(data.workbench_keyword ? 1 : 0);
    view.workbench_keyword = to_c_key(*env, data.workbench_keyword);
    view.has_created_object = static_cast<uint8_t>(data.created_object ? 1 : 0);
    view.created_object = to_c_key(*env, data.created_object);
    view.created_count = data.created_count;
    view.component_count = data.component_count;
    view.keyword_count = data.keyword_count;
    view.is_powered = static_cast<uint8_t>(data.is_powered ? 1 : 0);
    *out = view;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_speech_check_curve_decode(const radicle_env* env,
                                                 radicle_speech_check_curve* out) {
  clear_error();
  if (env == nullptr || out == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out are required");
  }
  return parity_guarded("unknown exception while decoding speech check curve", [&] {
    const auto data = fo4::forms::decode_speech_check_curve(env->value);
    radicle_speech_check_curve view{};
    view.easy_chance = data.easy_chance;
    view.medium_chance = data.medium_chance;
    view.hard_chance = data.hard_chance;
    view.min_chance = data.min_chance;
    view.max_chance = data.max_chance;
    view.charisma_mult = data.charisma_mult;
    view.difficulty_easy = data.difficulty_easy;
    view.difficulty_medium = data.difficulty_medium;
    view.difficulty_hard = data.difficulty_hard;
    view.present_mask = data.present_mask;
    view.gmst_found_count = data.gmst_found_count;
    *out = view;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_dialogue_speech_check_decode(const radicle_env* env,
                                                    const radicle_record* record,
                                                    radicle_dialogue_speech_check_info* out) {
  clear_error();
  if (const auto status = require_env_record(env, record, out); status != RADICLE_STATUS_OK) return status;
  const auto& source = *to_ref(record)->record;
  if (source.header.signature != fo4::Signature::from_string("INFO") &&
      source.header.signature != fo4::Signature::from_string("DIAL")) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record must be INFO or DIAL");
  }
  if (const auto status = require_decodable_record(source); status != RADICLE_STATUS_OK) return status;
  return parity_guarded("unknown exception while decoding dialogue speech check", [&] {
    const auto data = fo4::forms::decode_dialogue_speech_check(env->value, *to_ref(record));
    radicle_dialogue_speech_check_info view{};
    view.record = to_c_key(*env, data.record);
    view.difficulty = static_cast<radicle_speech_challenge_difficulty>(static_cast<int>(data.difficulty));
    view.has_challenge = static_cast<uint8_t>(data.has_challenge ? 1 : 0);
    view.repeatable = static_cast<uint8_t>(data.repeatable ? 1 : 0);
    view.info_flags = data.info_flags;
    view.topic_category = data.topic_category;
    view.topic_subtype = data.topic_subtype;
    view.has_topic = static_cast<uint8_t>(data.topic ? 1 : 0);
    view.topic = to_c_key(*env, data.topic);
    *out = view;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_speech_check_evaluate(const radicle_speech_check_curve* curve,
                                             radicle_speech_challenge_difficulty difficulty,
                                             float charisma,
                                             float* out_chance) {
  clear_error();
  if (curve == nullptr || out_chance == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "curve and out_chance are required");
  }
  if (static_cast<int>(difficulty) < 0 || static_cast<int>(difficulty) > 7) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid speech challenge difficulty");
  }
  fo4::forms::SpeechCheckCurve cpp_curve{};
  cpp_curve.easy_chance = curve->easy_chance;
  cpp_curve.medium_chance = curve->medium_chance;
  cpp_curve.hard_chance = curve->hard_chance;
  cpp_curve.min_chance = curve->min_chance;
  cpp_curve.max_chance = curve->max_chance;
  cpp_curve.charisma_mult = curve->charisma_mult;
  cpp_curve.difficulty_easy = curve->difficulty_easy;
  cpp_curve.difficulty_medium = curve->difficulty_medium;
  cpp_curve.difficulty_hard = curve->difficulty_hard;
  *out_chance = fo4::forms::evaluate_speech_check_chance(
      cpp_curve, static_cast<fo4::forms::SpeechChallengeDifficulty>(static_cast<int>(difficulty)), charisma);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_surface_material_decode(const radicle_env* env,
                                               const radicle_record* material,
                                               radicle_surface_material_info* out) {
  clear_error();
  if (const auto status = require_env_record(env, material, out); status != RADICLE_STATUS_OK) return status;
  if (const auto status = require_signature(material, "MATT"); status != RADICLE_STATUS_OK) return status;
  return parity_guarded("unknown exception while decoding MATT surface material", [&] {
    const auto& ref = *to_ref(material);
    const auto data = fo4::forms::decode_surface_material(env->value, ref);
    radicle_surface_material_info view{};
    view.material = to_c_key(*env, data.material);
    view.has_parent_material = static_cast<uint8_t>(data.parent_material ? 1 : 0);
    view.parent_material = to_c_key(*env, data.parent_material);
    view.has_havok_impact_set = static_cast<uint8_t>(data.havok_impact_set ? 1 : 0);
    view.havok_impact_set = to_c_key(*env, data.havok_impact_set);
    view.buoyancy = data.buoyancy;
    view.flags = data.flags;
    if (const auto* mnam = fo4::find_subrecord(*ref.record, k_sig_mnam)) {
      view.material_name = stored_text(*env, fo4::zstring_view(*mnam));
    }
    *out = view;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_surface_impact_lookup(const radicle_env* env,
                                             radicle_form_key material,
                                             radicle_form_key impact_set,
                                             radicle_surface_impact_result* out) {
  clear_error();
  if (env == nullptr || out == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out are required");
  }
  const auto matt_key = to_form_key(material);
  if (!matt_key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid material key is required");
  }
  const auto ipds_key = to_form_key(impact_set).value_or(fo4::FormKey{});
  return parity_guarded("unknown exception while looking up surface impact", [&] {
    const auto data = fo4::forms::lookup_surface_impact(env->value, *matt_key, ipds_key);
    *out = to_c_impact_result(*env, data);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_surface_footstep_lookup(const radicle_env* env,
                                               radicle_form_key material,
                                               radicle_form_key footstep_set,
                                               radicle_footstep_move_kind move_kind,
                                               uint32_t step_index,
                                               radicle_surface_impact_result* out) {
  clear_error();
  if (env == nullptr || out == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out are required");
  }
  const auto matt_key = to_form_key(material);
  const auto fsts_key = to_form_key(footstep_set);
  if (!matt_key || !fsts_key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "valid material and footstep_set keys are required");
  }
  if (static_cast<int>(move_kind) < 0 || static_cast<int>(move_kind) > 4) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid footstep move kind");
  }
  return parity_guarded("unknown exception while looking up surface footstep", [&] {
    const auto data = fo4::forms::lookup_surface_footstep(
        env->value, *matt_key, *fsts_key,
        static_cast<fo4::forms::FootstepMoveKind>(static_cast<int>(move_kind)), step_index);
    *out = to_c_impact_result(*env, data);
    return RADICLE_STATUS_OK;
  });
}

}  // extern "C"
