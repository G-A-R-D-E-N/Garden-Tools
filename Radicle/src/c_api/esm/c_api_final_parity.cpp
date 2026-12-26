#include "fo4/c_api_dialogue.h"
#include "fo4/c_api_gameplay.h"
#include "fo4/c_api_sound.h"
#include "fo4/c_api_record_json.h"

#include "c_api_forms_internal.hpp"

#include "fo4/forms/combat_survival.hpp"
#include "fo4/forms/power_armor_dlc.hpp"
#include "fo4/forms/speech_surface.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/forms/dialogue.hpp"
#include "fo4/schema/record_flags.hpp"
#include "fo4/graph/record_search.hpp"

// --- c_api_final_parity.cpp ---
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

template <class Out, class Fn>
radicle_status decode_parity_env(const radicle_env* env, Out* out, const char* what, Fn&& fn) {
  clear_error();
  if (!all_present(env, out)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out are required");
  return parity_guarded(what, [&] {
    Out view{};
    fn(view);
    *out = view;
    return RADICLE_STATUS_OK;
  });
}

template <class Out, class Fn>
radicle_status decode_parity_rec(const radicle_env* env,
                                 const radicle_record* record,
                                 const char* expected,
                                 Out* out,
                                 const char* what,
                                 Fn&& fn) {
  clear_error();
  if (const auto status = require_env_record(env, record, out); status != RADICLE_STATUS_OK) return status;
  if (const auto status = require_signature(record, expected); status != RADICLE_STATUS_OK) return status;
  return parity_guarded(what, [&] {
    Out view{};
    fn(*to_ref(record), view);
    *out = view;
    return RADICLE_STATUS_OK;
  });
}

}  // namespace

extern "C" {

radicle_status radicle_combat_sneak_tuning_decode(const radicle_env* env, radicle_combat_sneak_tuning* out) {
  return decode_parity_env(env, out, "unknown exception while decoding combat sneak tuning",
                           [&](radicle_combat_sneak_tuning& view) {
    const auto data = fo4::forms::decode_combat_sneak_tuning(env->value);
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
  });
}

radicle_status radicle_survival_tuning_decode(const radicle_env* env, radicle_survival_tuning* out) {
  return decode_parity_env(env, out, "unknown exception while decoding survival tuning",
                           [&](radicle_survival_tuning& view) {
    const auto data = fo4::forms::decode_survival_tuning(env->value);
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
  });
}

radicle_status radicle_spell_disease_info_decode(const radicle_env* env, const radicle_record* spell,
    radicle_spell_disease_info* out) {
  return decode_parity_rec(env, spell, "SPEL", out, "unknown exception while decoding SPEL disease info",
                           [&](const fo4::env::RecordRef& ref, radicle_spell_disease_info& view) {
    const auto data = fo4::forms::decode_spell_disease_info(env->value, ref);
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
  });
}

radicle_status radicle_consumable_survival_info_decode(const radicle_env* env, const radicle_record* consumable,
    radicle_consumable_survival_info* out) {
  return decode_parity_rec(env, consumable, "ALCH", out, "unknown exception while decoding ALCH survival info",
                           [&](const fo4::env::RecordRef& ref, radicle_consumable_survival_info& view) {
    const auto data = fo4::forms::decode_consumable_survival_info(env->value, ref);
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
  });
}

radicle_status radicle_power_armor_race_decode(const radicle_env* env, const radicle_record* race,
    radicle_power_armor_race_info* out) {
  return decode_parity_rec(env, race, "RACE", out, "unknown exception while decoding power armor RACE",
                           [&](const fo4::env::RecordRef& ref, radicle_power_armor_race_info& view) {
    const auto data = fo4::forms::decode_power_armor_race(env->value, ref);
    view.race = to_c_key(*env, data.race);
    view.is_power_armor_race = static_cast<uint8_t>(data.is_power_armor_race ? 1 : 0);
    view.has_fusion_core_slot = static_cast<uint8_t>(data.has_fusion_core_slot ? 1 : 0);
    view.race_flags = data.race_flags;
    view.keyword_count = data.keyword_count;
  });
}

radicle_status radicle_power_armor_piece_decode(const radicle_env* env, const radicle_record* armor,
    radicle_power_armor_piece_info* out) {
  return decode_parity_rec(env, armor, "ARMO", out, "unknown exception while decoding power armor ARMO",
                           [&](const fo4::env::RecordRef& ref, radicle_power_armor_piece_info& view) {
    const auto data = fo4::forms::decode_power_armor_piece(env->value, ref);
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
  });
}

radicle_status radicle_dlc_settlement_classify(const radicle_env* env,  const radicle_record* record, 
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

radicle_status radicle_speech_check_curve_decode(const radicle_env* env, radicle_speech_check_curve* out) {
  return decode_parity_env(env, out, "unknown exception while decoding speech check curve",
                           [&](radicle_speech_check_curve& view) {
    const auto data = fo4::forms::decode_speech_check_curve(env->value);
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
  });
}

radicle_status radicle_dialogue_speech_check_decode(const radicle_env* env,  const radicle_record* record, 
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
    radicle_speech_challenge_difficulty difficulty,  float charisma,  float* out_chance) {
  clear_error();
  if (!radicle_c_detail::all_present(curve, out_chance)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "curve and out_chance are required");
  const int level = radicle_c_detail::enum_bits(difficulty);
  if (level < 0 || level > 7) {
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
      cpp_curve, static_cast<fo4::forms::SpeechChallengeDifficulty>(level), charisma);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_surface_material_decode(const radicle_env* env, const radicle_record* material,
    radicle_surface_material_info* out) {
  return decode_parity_rec(env, material, "MATT", out, "unknown exception while decoding MATT surface material",
                           [&](const fo4::env::RecordRef& ref, radicle_surface_material_info& view) {
    const auto data = fo4::forms::decode_surface_material(env->value, ref);
    view.material = to_c_key(*env, data.material);
    view.has_parent_material = static_cast<uint8_t>(data.parent_material ? 1 : 0);
    view.parent_material = to_c_key(*env, data.parent_material);
    view.has_havok_impact_set = static_cast<uint8_t>(data.havok_impact_set ? 1 : 0);
    view.havok_impact_set = to_c_key(*env, data.havok_impact_set);
    view.buoyancy = data.buoyancy;
    view.flags = data.flags;
    if (const auto* mnam = fo4::find_subrecord(*ref.record, k_sig_mnam)) view.material_name = stored_text(*env, fo4::zstring_view(*mnam));
  });
}

radicle_status radicle_surface_impact_lookup(const radicle_env* env,  radicle_form_key material, 
    radicle_form_key impact_set,  radicle_surface_impact_result* out) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out are required");
  const auto matt_key = to_form_key(material);
  if (!matt_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid material key is required");
  const auto ipds_key = to_form_key(impact_set).value_or(fo4::FormKey{});
  return parity_guarded("unknown exception while looking up surface impact", [&] {
    const auto data = fo4::forms::lookup_surface_impact(env->value, *matt_key, ipds_key);
    *out = to_c_impact_result(*env, data);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_surface_footstep_lookup(const radicle_env* env,  radicle_form_key material, 
    radicle_form_key footstep_set,  radicle_footstep_move_kind move_kind,  uint32_t step_index, 
    radicle_surface_impact_result* out) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out are required");
  const auto matt_key = to_form_key(material);
  const auto fsts_key = to_form_key(footstep_set);
  if (!matt_key || !fsts_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "valid material and footstep_set keys are required");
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

// --- c_api_dialogue_author.cpp ---
namespace {

using Status = fo4::forms::DialogueAuthorStatus;

radicle_status status_result(Status status) {
  switch (status) {
    case Status::ok:
      return RADICLE_STATUS_OK;
    case Status::quest_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "no QUST record with that form key is in the plugin");
    case Status::branch_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "no DLBR record with that form key is in the plugin");
    case Status::topic_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "no DIAL record with that form key is in the plugin");
    case Status::info_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "no INFO record with that form key is in the plugin");
    case Status::not_local:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "dialogue records must be local to this plugin, not owned by a master");
    case Status::invalid_argument:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "dialogue argument is invalid: a string holds an embedded NUL byte, or a subtype name is not 4 characters");
    case Status::localized_unsupported:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "the plugin is localized, so topic names and response text would need string ids this write does not produce");
    case Status::undecodable:
      return fail(RADICLE_STATUS_PARSE_ERROR, "the record is present but cannot be decoded");
    case Status::structure_invalid:
      return fail(RADICLE_STATUS_PARSE_ERROR,
                  "the dialogue group layout does not match what this write expects, or a form key does not resolve through the masters");
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown dialogue authoring status");
}

bool valid_text(const char* text) {
  return text == nullptr || (fo4::text::is_valid_utf8(text) && text_representable(text));
}

std::string text_or_empty(const char* text) {
  return text == nullptr ? std::string{} : std::string(text);
}

std::optional<std::string> subtype_bytes(const char* text) {
  if (text == nullptr) return std::string{};
  if (!fo4::text::is_valid_utf8(text)) return std::nullopt;
  return fo4::text::utf8_to_windows1252(text);
}

bool optional_key(int32_t present, radicle_form_key key, std::optional<fo4::FormKey>& out) {
  if (present == 0) return true;
  out = to_form_key(key);
  return out.has_value();
}

radicle_status native_runs(const radicle_dialogue_response_spec* responses, size_t response_count,
                           const radicle_dialogue_condition* conditions, size_t condition_count,
                           std::vector<fo4::forms::DialogueResponseSpec>& out_responses,
                           std::vector<fo4::CtdaCondition>& out_conditions) {
  if ((responses == nullptr && response_count != 0) || (conditions == nullptr && condition_count != 0)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                "response and condition arrays are required when their counts are not zero");
  }
  for (size_t i = 0; i < response_count; ++i) {
    const auto& row = responses[i];
    if (!valid_text(row.text) || !valid_text(row.script_notes)) return bad_text();
    fo4::forms::DialogueResponseSpec response;
    response.text = text_or_empty(row.text);
    response.script_notes = text_or_empty(row.script_notes);
    if (!optional_key(row.has_emotion, row.emotion, response.emotion) ||
        !optional_key(row.has_sound, row.sound, response.sound)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "response emotion or sound is not a valid form key");
    }
    response.number = row.number;
    response.interrupt_percent = row.interrupt_percent;
    response.camera_target_alias = row.camera_target_alias;
    response.camera_location_alias = row.camera_location_alias;
    out_responses.push_back(std::move(response));
  }
  for (size_t i = 0; i < condition_count; ++i) {
    fo4::CtdaCondition condition;
    if (!to_ctda(conditions[i], condition)) return bad_text();
    out_conditions.push_back(std::move(condition));
  }
  return RADICLE_STATUS_OK;
}

radicle_status native_info(const radicle_dialogue_info_spec& spec, fo4::forms::DialogueInfoSpec& out) {
  out.flags = spec.flags;
  out.reset_hours = spec.reset_time_encoded;
  return native_runs(spec.responses, spec.response_count, spec.conditions, spec.condition_count, out.responses,
                     out.conditions);
}

radicle_status native_patch(const radicle_dialogue_info_patch& patch, fo4::forms::DialogueInfoPatch& out) {
  if (patch.has_flags != 0) out.flags = patch.flags;
  if (patch.has_reset_time != 0) out.reset_hours = patch.reset_time_encoded;
  if (patch.has_stage_on_begin != 0) out.set_stage_on_begin = patch.stage_on_begin;
  if (patch.has_stage_on_end != 0) out.set_stage_on_end = patch.stage_on_end;
  std::vector<fo4::forms::DialogueResponseSpec> responses;
  std::vector<fo4::CtdaCondition> conditions;
  const auto status = native_runs(patch.has_responses != 0 ? patch.responses : nullptr,
                                  patch.has_responses != 0 ? patch.response_count : 0,
                                  patch.has_conditions != 0 ? patch.conditions : nullptr,
                                  patch.has_conditions != 0 ? patch.condition_count : 0, responses, conditions);
  if (status != RADICLE_STATUS_OK) return status;
  if (patch.has_responses != 0) out.responses = std::move(responses);
  if (patch.has_conditions != 0) out.conditions = std::move(conditions);
  return RADICLE_STATUS_OK;
}

radicle_status created(fo4::Plugin& plugin, const fo4::forms::DialogueCreateResult& result,
                       radicle_form_key* out_key) {
  if (result.status != Status::ok) return status_result(result.status);
  *out_key = {plugin.key.filename().data(), result.key.local().value()};
  return RADICLE_STATUS_OK;
}

}

extern "C" {

radicle_status radicle_plugin_create_dialogue_branch(radicle_plugin* plugin,  radicle_form_key quest, 
    const radicle_dialogue_branch_spec* spec,  radicle_form_key* out_key) {
  clear_error();
  if (out_key != nullptr) *out_key = {nullptr, 0};
  const auto quest_key = to_form_key(quest);
  if (plugin == nullptr || spec == nullptr || out_key == nullptr || !quest_key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid quest key, spec and out_key are required");
  }
  if (!valid_text(spec->editor_id)) return bad_text();
  return guarded("unknown exception while creating a dialogue branch", [&] {
    fo4::forms::DialogueBranchSpec native;
    native.editor_id = text_or_empty(spec->editor_id);
    native.category = spec->category;
    native.flags = spec->flags;
    return created(plugin->value, fo4::forms::create_dialogue_branch(plugin->value, *quest_key, native), out_key);
  });
}

radicle_status radicle_plugin_create_dialogue_topic(radicle_plugin* plugin,  radicle_form_key quest, 
    const radicle_dialogue_topic_spec* spec,  radicle_form_key* out_key) {
  clear_error();
  if (out_key != nullptr) *out_key = {nullptr, 0};
  const auto quest_key = to_form_key(quest);
  if (plugin == nullptr || spec == nullptr || out_key == nullptr || !quest_key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid quest key, spec and out_key are required");
  }
  if (!valid_text(spec->editor_id) || !valid_text(spec->name)) return bad_text();
  const auto subtype = subtype_bytes(spec->subtype_name);
  if (!subtype) return bad_text();
  return guarded("unknown exception while creating a dialogue topic", [&] {
    fo4::forms::DialogueTopicSpec native;
    native.editor_id = text_or_empty(spec->editor_id);
    native.name = text_or_empty(spec->name);
    native.priority = spec->priority;
    native.topic_flags = spec->topic_flags;
    native.category = spec->category;
    native.subtype = spec->subtype;
    native.subtype_name = *subtype;
    if (!optional_key(spec->has_branch, spec->branch, native.branch) ||
        !optional_key(spec->has_keyword, spec->keyword, native.keyword)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "topic branch or keyword is not a valid form key");
    }
    return created(plugin->value, fo4::forms::create_dialogue_topic(plugin->value, *quest_key, native), out_key);
  });
}

radicle_status radicle_plugin_set_dialogue_branch_start(radicle_plugin* plugin,  radicle_form_key branch, 
    radicle_form_key topic) {
  clear_error();
  const auto branch_key = to_form_key(branch);
  const auto topic_key = to_form_key(topic);
  if (plugin == nullptr || !branch_key || !topic_key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid branch key and a valid topic key are required");
  }
  return guarded("unknown exception while setting a dialogue branch start", [&] {
    return status_result(fo4::forms::set_dialogue_branch_start(plugin->value, *branch_key, *topic_key));
  });
}

radicle_status radicle_plugin_create_dialogue_info(radicle_plugin* plugin,  radicle_form_key topic, 
    const radicle_dialogue_info_spec* spec,  radicle_form_key* out_key) {
  clear_error();
  if (out_key != nullptr) *out_key = {nullptr, 0};
  const auto topic_key = to_form_key(topic);
  if (plugin == nullptr || spec == nullptr || out_key == nullptr || !topic_key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid topic key, spec and out_key are required");
  }
  return guarded("unknown exception while creating a dialogue INFO", [&] {
    fo4::forms::DialogueInfoSpec native;
    if (const auto status = native_info(*spec, native); status != RADICLE_STATUS_OK) return status;
    return created(plugin->value, fo4::forms::create_dialogue_info(plugin->value, *topic_key, native), out_key);
  });
}

radicle_status radicle_plugin_update_dialogue_info(radicle_plugin* plugin,  radicle_form_key info, 
    const radicle_dialogue_info_spec* spec) {
  clear_error();
  const auto info_key = to_form_key(info);
  if (plugin == nullptr || spec == nullptr || !info_key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid INFO key and spec are required");
  }
  return guarded("unknown exception while updating a dialogue INFO", [&] {
    fo4::forms::DialogueInfoSpec native;
    if (const auto status = native_info(*spec, native); status != RADICLE_STATUS_OK) return status;
    return status_result(fo4::forms::update_dialogue_info(plugin->value, *info_key, native));
  });
}

radicle_status radicle_plugin_patch_dialogue_info(radicle_plugin* plugin,  radicle_form_key info, 
    const radicle_dialogue_info_patch* patch) {
  clear_error();
  const auto info_key = to_form_key(info);
  if (plugin == nullptr || patch == nullptr || !info_key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid INFO key and patch are required");
  }
  return guarded("unknown exception while patching a dialogue INFO", [&] {
    fo4::forms::DialogueInfoPatch native;
    if (const auto status = native_patch(*patch, native); status != RADICLE_STATUS_OK) return status;
    return status_result(fo4::forms::update_dialogue_info(plugin->value, *info_key, native));
  });
}

radicle_status radicle_plugin_remove_dialogue_info(radicle_plugin* plugin, radicle_form_key info) {
  clear_error();
  const auto info_key = to_form_key(info);
  if (plugin == nullptr || !info_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and a valid INFO key are required");
  return guarded("unknown exception while removing a dialogue INFO", [&] {
    return status_result(fo4::forms::remove_dialogue_info(plugin->value, *info_key));
  });
}

}

// --- c_api_record_flags.cpp ---
namespace {

static_assert(sizeof(radicle_placed_ref_flag_row) == sizeof(fo4::schema::FlagRow));
static_assert(std::is_same_v<decltype(radicle_placed_ref_flag_row::bit), decltype(fo4::schema::FlagRow::bit)>);
static_assert(std::is_same_v<decltype(radicle_placed_ref_flag_row::name), decltype(fo4::schema::FlagRow::name)>);
static_assert(std::is_standard_layout_v<radicle_placed_ref_flag_row> && std::is_standard_layout_v<fo4::schema::FlagRow>);

// Constraint: names are xEdit Core/wbDefinitionsFO4.pas @93cc0bc5 wbXESP lines 4330-4336; the bits must be read as positions in a U8, not record-header bits.
constexpr radicle_placed_ref_flag_row k_enable_parent[] = {
    {0, "Set Enable State to Opposite of Parent"},
    {1, "Pop In"},
};

template <std::size_t N>
void give(const radicle_placed_ref_flag_row (&rows)[N], const radicle_placed_ref_flag_row** out_rows, std::size_t* out_count) {
  *out_rows = rows;
  *out_count = N;
}

void give_rows(std::span<const fo4::schema::FlagRow> rows, const radicle_placed_ref_flag_row** out_rows, std::size_t* out_count) {
  *out_rows = reinterpret_cast<const radicle_placed_ref_flag_row*>(rows.data());
  *out_count = rows.size();
}

}  // namespace

extern "C" radicle_status radicle_record_flag_table(const char* signature,
                                                    const radicle_placed_ref_flag_row** out_rows,
                                                    std::size_t* out_count) {
  if (signature == nullptr || out_rows == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "signature, out_rows and out_count are required");
  }
  give_rows(fo4::schema::record_header_flag_rows(signature), out_rows, out_count);
  return RADICLE_STATUS_OK;
}

extern "C" radicle_status radicle_enable_parent_flag_table(const radicle_placed_ref_flag_row** out_rows,
                                                           std::size_t* out_count) {
  if (out_rows == nullptr || out_count == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_rows and out_count are required");
  give(k_enable_parent, out_rows, out_count);
  return RADICLE_STATUS_OK;
}

// --- c_api_record_json.cpp ---
extern "C" {

radicle_status radicle_env_record_json(const radicle_env* env,  const char* plugin,  const char* form_key, 
    int32_t include_raw,  char*** out_strings,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, plugin, form_key, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, plugin, form_key, out_strings and out_count are required");
  radicle_c_detail::zero_outs(out_strings, out_count);
  return guarded("unknown exception while exporting record JSON", [&] {
    const auto index = env->value.find_plugin(plugin);
    if (!index) return fail(RADICLE_STATUS_NOT_FOUND, "plugin is not loaded in this environment");
    fo4::FormKey key;
    try {
      key = fo4::FormKey::parse(form_key);
    } catch (const std::exception& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
    try {
      const fo4::RecordJsonOptions options{.include_raw = include_raw != 0};
      const auto json = fo4::record_to_json(env->value.plugin(*index), key, options);
      return copy_strings(std::vector<std::string>{json}, out_strings, out_count);
    } catch (const std::out_of_range& error) {
      return fail_exception(RADICLE_STATUS_NOT_FOUND, error);
    }
  });
}

}
