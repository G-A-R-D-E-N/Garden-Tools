#include "fo4/forms/combat_survival.hpp"

#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::forms {
namespace {

const Signature k_sig_gmst = Signature::from_string("GMST");
const Signature k_sig_glob = Signature::from_string("GLOB");
const Signature k_sig_spel = Signature::from_string("SPEL");
const Signature k_sig_alch = Signature::from_string("ALCH");
const Signature k_sig_data = Signature::from_string("DATA");
const Signature k_sig_fltv = Signature::from_string("FLTV");
const Signature k_sig_spit = Signature::from_string("SPIT");
const Signature k_sig_enit = Signature::from_string("ENIT");
const Signature k_sig_kwda = Signature::from_string("KWDA");
const Signature k_sig_efid = Signature::from_string("EFID");

template <typename T>
T read_le(std::span<const std::byte> data, std::size_t offset) {
  T value{};
  std::memcpy(&value, data.data() + offset, sizeof(T));
  return value;
}

std::string to_lower_ascii(std::string_view input) {
  std::string out;
  out.reserve(input.size());
  for (const char ch : input) {
    out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
  }
  return out;
}

bool contains_ci(std::string_view haystack_lower, std::string_view needle_lower) {
  return haystack_lower.find(needle_lower) != std::string_view::npos;
}

std::optional<float> read_gmst_float(const env::Environment& env, std::string_view editor_id) {
  const auto* ref = env.find_by_editor_id(editor_id, k_sig_gmst);
  if (ref == nullptr || ref->record == nullptr || ref->record->header.flags.is_deleted()) {
    return std::nullopt;
  }
  const auto* data = find_subrecord(*ref->record, k_sig_data);
  if (data == nullptr || data->data.size() < 4) {
    return std::nullopt;
  }
  if (!editor_id.empty() && (editor_id[0] == 'i' || editor_id[0] == 'I')) {
    return static_cast<float>(read_le<std::int32_t>(data->data, 0));
  }
  if (!editor_id.empty() && (editor_id[0] == 'b' || editor_id[0] == 'B')) {
    return read_le<std::uint32_t>(data->data, 0) != 0u ? 1.0F : 0.0F;
  }
  return read_le<float>(data->data, 0);
}

std::optional<float> read_glob_float(const env::Environment& env, std::string_view editor_id) {
  const auto* ref = env.find_by_editor_id(editor_id, k_sig_glob);
  if (ref == nullptr || ref->record == nullptr || ref->record->header.flags.is_deleted()) {
    return std::nullopt;
  }
  const auto* fltv = find_subrecord(*ref->record, k_sig_fltv);
  if (fltv == nullptr || fltv->data.size() < 4) {
    return std::nullopt;
  }
  return read_le<float>(fltv->data, 0);
}

std::vector<std::string> collect_keyword_edids_lower(const env::Environment& env, const env::RecordRef& ref) {
  std::vector<std::string> out;
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature != k_sig_kwda) continue;
    const std::size_t count = sub.data.size() / 4;
    for (std::size_t i = 0; i < count; ++i) {
      const auto raw = RawFormId{read_le<std::uint32_t>(sub.data, i * 4)};
      const auto key = env.resolve_link(ref, raw);
      if (key.owner().empty()) continue;
      const auto* kw_ref = env.winner(key);
      if (kw_ref == nullptr || kw_ref->record == nullptr || kw_ref->record->header.flags.is_deleted()) {
        continue;
      }
      if (const auto edid = editor_id_of(*kw_ref->record); edid && !edid->empty()) {
        out.push_back(to_lower_ascii(*edid));
      }
    }
  }
  return out;
}

std::uint32_t count_effects(const Record& record) {
  std::uint32_t count = 0;
  for (const auto& sub : record.subrecords) {
    if (sub.signature == k_sig_efid) ++count;
  }
  return count;
}

}  // namespace

CombatSneakTuning decode_combat_sneak_tuning(const env::Environment& environment) {
  CombatSneakTuning out{};
  auto apply = [&](std::string_view name, float& target, std::uint32_t bit) {
    if (const auto value = read_gmst_float(environment, name)) {
      target = *value;
      out.present_mask |= bit;
      ++out.gmst_found_count;
    }
  };

  apply("fSneakAttackMult", out.sneak_attack_mult, CombatSneakTuning::k_bit_sneak_attack);
  apply("fSneakRangedAttackMult", out.sneak_ranged_attack_mult, CombatSneakTuning::k_bit_sneak_ranged);
  apply("fSneakMeleeAttackMult", out.sneak_melee_attack_mult, CombatSneakTuning::k_bit_sneak_melee);
  apply("fSneakUnarmedAttackMult", out.sneak_unarmed_attack_mult, CombatSneakTuning::k_bit_sneak_unarmed);
  apply("fSneakCriticalMult", out.sneak_critical_mult, CombatSneakTuning::k_bit_sneak_critical);
  apply("fSneakDistanceAttenuationExponent", out.sneak_distance_attenuation_exp,
        CombatSneakTuning::k_bit_sneak_distance_exp);
  apply("fBashReach", out.bash_reach, CombatSneakTuning::k_bit_bash_reach);
  apply("fBashPowerAttackMult", out.bash_power_attack_mult, CombatSneakTuning::k_bit_bash_power_mult);
  apply("fBlockAmountHandToHandMult", out.block_h2h_mult, CombatSneakTuning::k_bit_block_h2h_mult);
  apply("fBlockMax", out.block_max, CombatSneakTuning::k_bit_block_max);
  apply("fBlockSkillBase", out.block_skill_base, CombatSneakTuning::k_bit_block_skill_base);
  apply("fStaggerAttackMult", out.stagger_attack_mult, CombatSneakTuning::k_bit_stagger_attack_mult);
  apply("fStaggerBlockMult", out.stagger_block_mult, CombatSneakTuning::k_bit_stagger_block_mult);
  apply("fStaggerMaxDuration", out.stagger_max_duration, CombatSneakTuning::k_bit_stagger_max_duration);
  return out;
}

SurvivalTuning decode_survival_tuning(const env::Environment& environment) {
  SurvivalTuning out{};
  auto apply = [&](std::string_view primary, std::string_view fallback, float& target, std::uint32_t bit) {
    auto value = read_glob_float(environment, primary);
    if (!value && !fallback.empty()) {
      value = read_glob_float(environment, fallback);
    }
    if (value) {
      target = *value;
      out.present_mask |= bit;
      ++out.globals_found_count;
    }
  };

  apply("HC_Rule_DamageMult", "HC_DamageMult_Player", out.player_damage_mult,
        SurvivalTuning::k_bit_player_damage_mult);
  apply("HC_DamageMult_Enemy", "", out.enemy_damage_mult, SurvivalTuning::k_bit_enemy_damage_mult);
  apply("HC_Rule_NoFastTravel", "", out.no_fast_travel, SurvivalTuning::k_bit_no_fast_travel);
  apply("HC_Rule_AmmoWeight", "", out.ammo_weight_enabled, SurvivalTuning::k_bit_ammo_weight);
  apply("HC_Rule_Disease", "", out.disease_enabled, SurvivalTuning::k_bit_disease_enabled);
  apply("HC_Rule_Sustenance", "", out.sustenance_enabled, SurvivalTuning::k_bit_sustenance_enabled);
  apply("HC_HungerEffect", "", out.hunger_level, SurvivalTuning::k_bit_hunger_level);
  apply("HC_ThirstEffect", "", out.thirst_level, SurvivalTuning::k_bit_thirst_level);
  apply("HC_SleepEffect", "", out.fatigue_level, SurvivalTuning::k_bit_fatigue_level);
  apply("HC_AdrenalineKills", "", out.adrenaline_kills, SurvivalTuning::k_bit_adrenaline_kills);
  apply("HC_AdrenalineMaxRank", "", out.adrenaline_max_rank, SurvivalTuning::k_bit_adrenaline_max_rank);
  apply("HC_HoursBetweenHungerChecks", "", out.hunger_check_hours, SurvivalTuning::k_bit_hunger_check_hours);
  apply("HC_HoursBetweenThirstChecks", "", out.thirst_check_hours, SurvivalTuning::k_bit_thirst_check_hours);
  apply("HC_HoursBetweenSleepChecks", "", out.fatigue_check_hours, SurvivalTuning::k_bit_fatigue_check_hours);
  return out;
}

SpellDiseaseInfo decode_spell_disease_info(const env::Environment& environment, const env::RecordRef& spell) {
  if (spell.record == nullptr || spell.record->header.signature != k_sig_spel) {
    throw CombatSurvivalError("expected SPEL record");
  }
  SpellDiseaseInfo out{};
  out.spell = spell.record->form_key;
  out.effect_count = count_effects(*spell.record);

  if (const auto* spit = find_subrecord(*spell.record, k_sig_spit)) {
    if (spit->data.size() < 36) {
      throw CombatSurvivalError(spell.record->form_key.to_string() + " SPIT subrecord is truncated");
    }
    out.base_cost = read_le<std::uint32_t>(spit->data, 0);
    out.spit_flags = read_le<std::uint32_t>(spit->data, 4);
    out.spell_type = read_le<std::uint32_t>(spit->data, 8);
    out.charge_time = read_le<float>(spit->data, 12);
    out.cast_type = read_le<std::uint32_t>(spit->data, 16);
    out.target_type = read_le<std::uint32_t>(spit->data, 20);
    out.cast_duration = read_le<float>(spit->data, 24);
    out.range = read_le<float>(spit->data, 28);
  }

  out.is_disease = (out.spell_type == 1u);
  out.is_addiction = (out.spell_type == 10u);

  const std::string edid_lower = to_lower_ascii(editor_id_of(*spell.record).value_or(""));
  auto inspect_token = [&](std::string_view token) {
    if (contains_ci(token, "disease")) out.is_disease = true;
    if (contains_ci(token, "addiction")) out.is_addiction = true;
    if (contains_ci(token, "hc_hunger") || contains_ci(token, "hc_thirst") ||
        contains_ci(token, "hc_sleep") || contains_ci(token, "hc_fatigue") ||
        contains_ci(token, "hc_sustenance")) {
      out.is_sustenance_effect = true;
    }
    if (contains_ci(token, "hc_adrenaline")) out.is_adrenaline = true;
  };

  inspect_token(edid_lower);
  for (const auto& kw : collect_keyword_edids_lower(environment, spell)) {
    inspect_token(kw);
  }
  return out;
}

ConsumableSurvivalInfo decode_consumable_survival_info(const env::Environment& environment,
                                                       const env::RecordRef& consumable) {
  if (consumable.record == nullptr || consumable.record->header.signature != k_sig_alch) {
    throw CombatSurvivalError("expected ALCH record");
  }
  ConsumableSurvivalInfo out{};
  out.consumable = consumable.record->form_key;
  out.effect_count = count_effects(*consumable.record);

  if (const auto* data = find_subrecord(*consumable.record, k_sig_data)) {
    if (data->data.size() >= 4) {
      out.weight = read_le<float>(data->data, 0);
    }
  }

  if (const auto* enit = find_subrecord(*consumable.record, k_sig_enit)) {
    if (enit->data.size() < 20) {
      throw CombatSurvivalError(consumable.record->form_key.to_string() + " ENIT subrecord is truncated");
    }
    out.value = read_le<std::int32_t>(enit->data, 0);
    out.enit_flags = read_le<std::uint32_t>(enit->data, 4);
    const auto addiction_key = environment.resolve_link(consumable, RawFormId{read_le<std::uint32_t>(enit->data, 8)});
    if (!addiction_key.owner().empty()) out.addiction = addiction_key;
    out.addiction_chance = read_le<float>(enit->data, 12);
    const auto sound_key = environment.resolve_link(consumable, RawFormId{read_le<std::uint32_t>(enit->data, 16)});
    if (!sound_key.owner().empty()) out.use_sound = sound_key;
  }

  out.is_food = (out.enit_flags & 0x00000002u) != 0u;
  out.is_medicine = (out.enit_flags & 0x00010000u) != 0u;
  out.is_poison = (out.enit_flags & 0x00020000u) != 0u;

  const std::string edid_lower = to_lower_ascii(editor_id_of(*consumable.record).value_or(""));
  auto inspect_token = [&](std::string_view token) {
    if (contains_ci(token, "objecttypefood") || contains_ci(token, "hc_sustenancetype_food")) {
      out.is_food = true;
    }
    if (contains_ci(token, "objecttypewater") || contains_ci(token, "objecttypedrink") ||
        contains_ci(token, "objecttypealcohol") || contains_ci(token, "nukacola") ||
        contains_ci(token, "hc_sustenancetype_drink") || contains_ci(token, "hc_sustenancetype_quench")) {
      out.is_drink = true;
    }
    if (contains_ci(token, "objecttypechem") || contains_ci(token, "objecttypestimpak")) {
      out.is_medicine = true;
    }
    if (contains_ci(token, "caffeinated") || contains_ci(token, "nukacola")) {
      out.is_caffeinated = true;
    }
    if (contains_ci(token, "diseasecure") || contains_ci(token, "antibiotic")) {
      out.is_disease_cure = true;
    }
    if (contains_ci(token, "hc_herbal")) {
      out.is_herbal = true;
    }
  };

  inspect_token(edid_lower);
  for (const auto& kw : collect_keyword_edids_lower(environment, consumable)) {
    inspect_token(kw);
  }
  return out;
}

}  // namespace fo4::forms
