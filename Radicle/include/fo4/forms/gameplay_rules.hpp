#pragma once

#include "fo4/environment/environment.hpp"
#include "fo4/core/formid.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace fo4::forms {

class GameplayError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

enum class CombatReaction : std::uint8_t {
  neutral = 0,
  enemy = 1,
  ally = 2,
  friendly = 3,
  unknown = 4,
};

enum class ReactionReason : std::uint8_t {
  relation = 0,
  no_relation = 1,
  conflict = 2,
};

enum class LevelReason : std::uint8_t {
  fixed = 0,
  level_mult_unproven = 1,
  template_stats_unproven = 2,
  xlcm_unproven = 3,
  zone_unproven = 4,
};

enum class AvSource : std::uint8_t {
  none = 0,
  calculated_health = 1,
  calculated_action_points = 2,
  stored_property = 3,
  sum_of_records = 4,
};

enum class AvEvidence : std::uint8_t {
  record_stored = 0,
  unproven = 1,
};

struct FactionMembership {
  FormKey faction{};
  std::int32_t rank{0};

  friend bool operator==(const FactionMembership&, const FactionMembership&) = default;
};

struct ActorLevel {
  std::uint32_t level{0};
  std::uint32_t raw_level{0};
  LevelReason reason{LevelReason::fixed};
  std::uint32_t zone_level{0};
};

using EngineDefaultFloat = std::function<std::optional<float>(std::string_view)>;

struct FactionReaction {
  CombatReaction reaction{CombatReaction::neutral};
  ReactionReason reason{ReactionReason::no_relation};
  std::optional<FormKey> decider_actor_faction;
  std::optional<FormKey> decider_target_faction;
};

struct ActorValueBase {
  float base{0.0f};
  AvSource source{AvSource::none};
  AvEvidence evidence{AvEvidence::unproven};
};

struct PlayerBaseStats {
  std::optional<float> health_default_value;         // AVIF Health NAM0
  std::optional<float> action_points_default_value;  // AVIF ActionPoints NAM0
  std::optional<float> health_data_value;            // GMST fHealthDataValue
  std::optional<float> health_endurance_offset;      // GMST fHealthEnduranceOffset
  std::optional<float> pc_health_level_bonus;        // GMST fPCHealthLevelBonus
  std::optional<float> health_start_end_mult;        // GMST fAVDHealthStartEndMult
  std::optional<float> action_points_setting_base;   // GMST fAVDActionPointsBase
  std::optional<float> action_points_setting_mult;   // GMST fAVDActionPointsMult

  std::uint32_t settings_found{0};
};

enum class CombatStyleSource : std::uint8_t {
  own_record = 0,
  absent_fallback_unproven = 1,
};

struct CombatProfile {
  FormKey npc{};
  std::optional<FormKey> style;
  CombatStyleSource source{CombatStyleSource::own_record};
};

struct CrimeValues {
  std::uint8_t arrest{0};
  std::uint8_t attack_on_sight{0};
  std::uint16_t murder{0};
  std::uint16_t assault{0};
  std::uint16_t trespass{0};
  std::uint16_t pickpocket{0};
  std::uint16_t unknown{0};

  friend bool operator==(const CrimeValues&, const CrimeValues&) = default;
};

struct CrimeRules {
  FormKey faction{};
  std::optional<CrimeValues> values;
  std::optional<float> steal_multiplier;
  std::optional<std::uint16_t> escape;
  std::optional<std::uint16_t> werewolf;
  std::optional<FormKey> shared_crime_list;
};

struct EncounterZoneData {
  FormKey zone{};
  std::optional<FormKey> owner;
  std::optional<FormKey> location;
  std::int8_t rank{0};
  std::int8_t min_level{0};
  std::uint8_t flags{0};
  std::int8_t max_level{0};

  bool never_resets() const noexcept { return (flags & 0x01u) != 0; }
  bool match_pc_below_min() const noexcept { return (flags & 0x02u) != 0; }
  bool disable_combat_boundary() const noexcept { return (flags & 0x04u) != 0; }
  bool is_workshop() const noexcept { return (flags & 0x08u) != 0; }

  friend bool operator==(const EncounterZoneData&, const EncounterZoneData&) = default;
};

struct TransformRecord {
  FormKey form{};
  float position_x{0.0f};
  float position_y{0.0f};
  float position_z{0.0f};
  float rotation_x{0.0f};
  float rotation_y{0.0f};
  float rotation_z{0.0f};
  float scale{1.0f};
  std::optional<float> zoom_min;
  std::optional<float> zoom_max;

  friend bool operator==(const TransformRecord&, const TransformRecord&) = default;
};

ActorLevel actor_level_for_spawn(const env::Environment& environment,
                                 const env::RecordRef& npc,
                                 std::uint32_t player_level,
                                 std::int32_t level_modifier,
                                 const std::optional<FormKey>& encounter_zone,
                                 const EngineDefaultFloat& engine_default = {});

std::optional<std::uint32_t> zone_level_of(const env::Environment& environment,
                                           const FormKey& zone,
                                           std::uint32_t player_level,
                                           const EngineDefaultFloat& engine_default = {});

FactionReaction faction_reaction(const env::Environment& environment,
                                 std::span<const FormKey> actor_factions,
                                 std::span<const FormKey> target_factions);

ActorValueBase actor_value_base(const env::Environment& environment,
                                const env::RecordRef& npc,
                                const FormKey& avif);

PlayerBaseStats player_base_stats(const env::Environment& environment);

CombatProfile combat_profile(const env::Environment& environment, const env::RecordRef& npc);

CrimeRules decode_crime_rules(const env::Environment& environment, const env::RecordRef& faction);

EncounterZoneData decode_encounter_zone(const env::Environment& environment, const env::RecordRef& eczn);

TransformRecord decode_transform_record(const env::RecordRef& trns);

bool ownership_allowed(const env::Environment& environment,
                       const FormKey& owner,
                       const FormKey& actor,
                       std::span<const FactionMembership> actor_factions,
                       std::int32_t required_rank);

}  // namespace fo4::forms
