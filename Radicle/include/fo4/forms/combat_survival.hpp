#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/environment/environment.hpp"

#include <cstdint>
#include <optional>
#include <stdexcept>

namespace fo4::forms {

class CombatSurvivalError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

struct CombatSneakTuning {
  static constexpr std::uint32_t k_bit_sneak_attack = 1u << 0;
  static constexpr std::uint32_t k_bit_sneak_ranged = 1u << 1;
  static constexpr std::uint32_t k_bit_sneak_melee = 1u << 2;
  static constexpr std::uint32_t k_bit_sneak_unarmed = 1u << 3;
  static constexpr std::uint32_t k_bit_sneak_critical = 1u << 4;
  static constexpr std::uint32_t k_bit_sneak_distance_exp = 1u << 5;
  static constexpr std::uint32_t k_bit_bash_reach = 1u << 6;
  static constexpr std::uint32_t k_bit_bash_power_mult = 1u << 7;
  static constexpr std::uint32_t k_bit_block_h2h_mult = 1u << 8;
  static constexpr std::uint32_t k_bit_block_max = 1u << 9;
  static constexpr std::uint32_t k_bit_block_skill_base = 1u << 10;
  static constexpr std::uint32_t k_bit_stagger_attack_mult = 1u << 11;
  static constexpr std::uint32_t k_bit_stagger_block_mult = 1u << 12;
  static constexpr std::uint32_t k_bit_stagger_max_duration = 1u << 13;

  float sneak_attack_mult{2.0F};
  float sneak_ranged_attack_mult{2.0F};
  float sneak_melee_attack_mult{2.0F};
  float sneak_unarmed_attack_mult{2.0F};
  float sneak_critical_mult{1.0F};
  float sneak_distance_attenuation_exp{1.5F};
  float bash_reach{100.0F};
  float bash_power_attack_mult{1.5F};
  float block_h2h_mult{0.5F};
  float block_max{0.85F};
  float block_skill_base{0.3F};
  float stagger_attack_mult{1.0F};
  float stagger_block_mult{0.5F};
  float stagger_max_duration{3.0F};
  std::uint32_t present_mask{0};
  std::uint32_t gmst_found_count{0};
};

struct SurvivalTuning {
  static constexpr std::uint32_t k_bit_player_damage_mult = 1u << 0;
  static constexpr std::uint32_t k_bit_enemy_damage_mult = 1u << 1;
  static constexpr std::uint32_t k_bit_no_fast_travel = 1u << 2;
  static constexpr std::uint32_t k_bit_ammo_weight = 1u << 3;
  static constexpr std::uint32_t k_bit_disease_enabled = 1u << 4;
  static constexpr std::uint32_t k_bit_sustenance_enabled = 1u << 5;
  static constexpr std::uint32_t k_bit_hunger_level = 1u << 6;
  static constexpr std::uint32_t k_bit_thirst_level = 1u << 7;
  static constexpr std::uint32_t k_bit_fatigue_level = 1u << 8;
  static constexpr std::uint32_t k_bit_adrenaline_kills = 1u << 9;
  static constexpr std::uint32_t k_bit_adrenaline_max_rank = 1u << 10;
  static constexpr std::uint32_t k_bit_hunger_check_hours = 1u << 11;
  static constexpr std::uint32_t k_bit_thirst_check_hours = 1u << 12;
  static constexpr std::uint32_t k_bit_fatigue_check_hours = 1u << 13;

  float player_damage_mult{1.5F};
  float enemy_damage_mult{2.0F};
  float no_fast_travel{1.0F};
  float ammo_weight_enabled{1.0F};
  float disease_enabled{1.0F};
  float sustenance_enabled{1.0F};
  float hunger_level{0.0F};
  float thirst_level{0.0F};
  float fatigue_level{0.0F};
  float adrenaline_kills{0.0F};
  float adrenaline_max_rank{10.0F};
  float hunger_check_hours{6.0F};
  float thirst_check_hours{3.0F};
  float fatigue_check_hours{14.0F};
  std::uint32_t present_mask{0};
  std::uint32_t globals_found_count{0};
};

struct SpellDiseaseInfo {
  FormKey spell{};
  std::uint32_t base_cost{0};
  std::uint32_t spit_flags{0};
  std::uint32_t spell_type{0};
  std::uint32_t cast_type{0};
  std::uint32_t target_type{0};
  float charge_time{0.0F};
  float cast_duration{0.0F};
  float range{0.0F};
  std::uint32_t effect_count{0};
  bool is_disease{false};
  bool is_addiction{false};
  bool is_sustenance_effect{false};
  bool is_adrenaline{false};
};

struct ConsumableSurvivalInfo {
  FormKey consumable{};
  std::int32_t value{0};
  float weight{0.0F};
  std::uint32_t enit_flags{0};
  float addiction_chance{0.0F};
  std::optional<FormKey> addiction;
  std::optional<FormKey> use_sound;
  std::uint32_t effect_count{0};
  bool is_food{false};
  bool is_drink{false};
  bool is_medicine{false};
  bool is_poison{false};
  bool is_caffeinated{false};
  bool is_disease_cure{false};
  bool is_herbal{false};
};

CombatSneakTuning decode_combat_sneak_tuning(const env::Environment& environment);
SurvivalTuning decode_survival_tuning(const env::Environment& environment);
SpellDiseaseInfo decode_spell_disease_info(const env::Environment& environment, const env::RecordRef& spell);
ConsumableSurvivalInfo decode_consumable_survival_info(const env::Environment& environment,
                                                       const env::RecordRef& consumable);

}  // namespace fo4::forms
