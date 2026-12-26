#include "esm_test_helpers.hpp"
#include "fo4/schema/field_address.hpp"
#include "test_npc_gameplay_fixture.hpp"

namespace sec_test_npc_gameplay_p1 {
using namespace test_npc_gameplay_shared;
TEST(NpcGameplayDecode, ReadsStoredFactionMembershipAndRawLevel) {
  const auto env = env_of(npc_record(0, 12, 0));
  const auto gameplay = fo4::forms::decode_npc_gameplay(env, ref_of(env, k_npc));
  ASSERT_EQ(gameplay.factions.size(), 1u);
  EXPECT_EQ(gameplay.factions[0].faction, key(k_faction_a));
  EXPECT_EQ(gameplay.factions[0].rank, 2);
  EXPECT_EQ(gameplay.level_raw, 12u);
  EXPECT_FALSE(gameplay.level_is_multiplier);
}
TEST(NpcGameplayDecode, ReadsStoredCalculatedStats) {
  const auto env = env_of(npc_record(0, 12, 0));
  const auto gameplay = fo4::forms::decode_npc_gameplay(env, ref_of(env, k_npc));
  ASSERT_TRUE(gameplay.calculated.has_value());
  EXPECT_EQ(gameplay.calculated->health, 150);
  EXPECT_EQ(gameplay.calculated->action_points, 40);
}
TEST(NpcGameplayDecode, ReadsEveryDirectLinkAndSubrecord) {
  const auto env = env_of(rich_npc());
  const auto gameplay = decode_local(env, k_npc);
  ASSERT_TRUE(gameplay.race.has_value());
  EXPECT_EQ(*gameplay.race, key(k_race));
  ASSERT_TRUE(gameplay.class_form.has_value());
  EXPECT_EQ(*gameplay.class_form, key(k_class));
  ASSERT_TRUE(gameplay.combat_style.has_value());
  EXPECT_EQ(*gameplay.combat_style, key(k_style));
  ASSERT_TRUE(gameplay.crime_faction.has_value());
  EXPECT_EQ(*gameplay.crime_faction, key(k_crime_faction));
  ASSERT_EQ(gameplay.spells.size(), 1u);
  EXPECT_EQ(gameplay.spells[0], key(k_spell));
  ASSERT_EQ(gameplay.perks.size(), 1u);
  EXPECT_EQ(gameplay.perks[0].perk, key(k_perk));
  EXPECT_EQ(gameplay.perks[0].rank, 3);
  ASSERT_TRUE(gameplay.ai.has_value());
  EXPECT_EQ(gameplay.ai->aggression, 1);
  EXPECT_EQ(gameplay.ai->confidence, 2);
  EXPECT_EQ(gameplay.ai->energy_level, 3);
  EXPECT_EQ(gameplay.ai->morality, 4);
  EXPECT_EQ(gameplay.ai->mood, 5);
  EXPECT_EQ(gameplay.ai->assistance, 6);
  EXPECT_FALSE(gameplay.template_base.has_value());
}
TEST(NpcGameplayDecode, TemplateChainFollowsStatsTemplatesAndReportsMissingOnes) {
  const auto env = env_with({template_a(), template_b(), child_of_b(), child_of_missing()});
  const auto chained = decode_local(env, k_npc_child);
  ASSERT_EQ(chained.template_chain.size(), 2u);
  EXPECT_EQ(chained.template_chain[0], key(k_template_b));
  EXPECT_EQ(chained.template_chain[1], key(k_template_a));
  ASSERT_TRUE(chained.template_base.has_value());
  EXPECT_EQ(*chained.template_base, key(k_template_b));
  EXPECT_EQ(chained.template_flags, 0x2u);
  EXPECT_TRUE(chained.stubs.empty());
  const auto broken = decode_local(env, k_npc_missing);
  ASSERT_EQ(broken.template_chain.size(), 1u);
  EXPECT_EQ(broken.template_chain[0], key(k_missing_template));
  ASSERT_EQ(broken.stubs.size(), 1u);
  EXPECT_NE(broken.stubs[0].find("not found"), std::string::npos);
}
TEST(NpcGameplayDecode, UndecodableTemplateIsReportedAsUndecodableNotMissing) {
  const auto env = env_with({undecodable_rec("NPC_", k_template_undecodable), npc_with(k_npc_child, 0, 9, 0x2, {{"TPTA", tpta(k_template_undecodable)}})});
  const auto decoded = decode_local(env, k_npc_child);
  ASSERT_EQ(decoded.template_chain.size(), 1u);
  EXPECT_EQ(decoded.template_chain[0], key(k_template_undecodable));
  ASSERT_EQ(decoded.stubs.size(), 1u);
  EXPECT_NE(decoded.stubs[0].find("is undecodable"), std::string::npos);
  EXPECT_EQ(decoded.stubs[0].find("not found"), std::string::npos);
}
TEST(SpawnLevel, FixedLevelReturnsTheStoredLevel) {
  const auto env = env_of(npc_record(0, 12, 0));
  const auto level = fo4::forms::actor_level_for_spawn(env, ref_of(env, k_npc), 50, 0, std::nullopt);
  EXPECT_EQ(level.level, 12u);
  EXPECT_EQ(level.reason, LevelReason::fixed);
}
TEST(SpawnLevel, MultiplierFlagScalesThePlayerLevelByPerMilleAndTruncates) {
  const auto env = env_of(npc_record(0x80, 1000, 0));
  for (const std::uint32_t player_level : {1u, 30u, 50u}) {
    const auto level = fo4::forms::actor_level_for_spawn(env, ref_of(env, k_npc), player_level, 0, std::nullopt);
    EXPECT_EQ(level.level, player_level) << "player level " << player_level;
    EXPECT_EQ(level.raw_level, 1000u);
    EXPECT_EQ(level.reason, LevelReason::fixed);
  }
  const auto half = env_of(npc_record(0x80, 500, 0));
  EXPECT_EQ(fo4::forms::actor_level_for_spawn(half, ref_of(half, k_npc), 25, 0, std::nullopt).level, 12u);
  const auto triple = env_of(npc_record(0x80, 12000, 0));
  EXPECT_EQ(fo4::forms::actor_level_for_spawn(triple, ref_of(triple, k_npc), 50, 0, std::nullopt).level, 600u);
}
TEST(SpawnLevel, CalcMinFloorsAndCalcMaxCapsOnlyUnderTheMultiplier) {
  const auto bounded = env_of(npc_with(k_npc, 0x80, 1000, 0, {}, 10, 20));
  const auto level_at = [&](std::uint32_t player_level) {
    return fo4::forms::actor_level_for_spawn(bounded, ref_of(bounded, k_npc), player_level, 0, std::nullopt).level;
  };
  EXPECT_EQ(level_at(3), 10u);
  EXPECT_EQ(level_at(15), 15u);
  EXPECT_EQ(level_at(50), 20u);
  const auto unbounded = env_of(npc_with(k_npc, 0x80, 1000, 0, {}, 0, 0));
  EXPECT_EQ(fo4::forms::actor_level_for_spawn(unbounded, ref_of(unbounded, k_npc), 50, 0, std::nullopt).level, 50u);
  const auto fixed = env_of(npc_with(k_npc, 0, 12, 0, {}, 20, 5));
  EXPECT_EQ(fo4::forms::actor_level_for_spawn(fixed, ref_of(fixed, k_npc), 50, 0, std::nullopt).level, 12u);
}
TEST(SpawnLevel, TemplateStatsAndModifierLeaveLevelUnproven) {
  const auto env = env_of(npc_record(0, 12, 0x2));
  const auto templated = fo4::forms::actor_level_for_spawn(env, ref_of(env, k_npc), 50, 0, std::nullopt);
  EXPECT_EQ(templated.level, 0u);
  EXPECT_EQ(templated.reason, LevelReason::template_stats_unproven);
  const auto plain = env_of(npc_record(0, 12, 0));
  const auto modified = fo4::forms::actor_level_for_spawn(plain, ref_of(plain, k_npc), 50, 3, std::nullopt);
  EXPECT_EQ(modified.level, 0u);
  EXPECT_EQ(modified.reason, LevelReason::xlcm_unproven);
}
TEST(SpawnLevel, EncounterZoneLevelScalesTheExcessByTheLevelScalingSetting) {
  const auto env = env_with({npc_record(0, 12, 0), level_scaling(0.5f)});
  const auto zone_level = [&](std::uint32_t zone, std::uint32_t player_level) {
    const auto level = fo4::forms::actor_level_for_spawn(env, ref_of(env, k_npc), player_level, 0, std::optional(key(zone)));
    EXPECT_EQ(level.level, 12u);
    EXPECT_EQ(level.reason, LevelReason::fixed);
    EXPECT_EQ(fo4::forms::zone_level_of(env, key(zone), player_level), std::optional<std::uint32_t>(level.zone_level));
    return level.zone_level;
  };
  EXPECT_EQ(zone_level(k_zone_plain, 30), 20u);
  EXPECT_EQ(zone_level(k_zone_plain, 11), 10u);
  EXPECT_EQ(zone_level(k_zone_plain, 10), 10u);
  EXPECT_EQ(zone_level(k_zone_plain, 5), 10u);
  EXPECT_EQ(zone_level(k_zone_match_pc, 5), 5u);
  EXPECT_EQ(zone_level(k_zone_match_pc, 30), 20u);
  EXPECT_EQ(zone_level(k_zone_capped, 40), 20u);
  EXPECT_EQ(zone_level(k_zone_capped, 12), 11u);
  const auto none = fo4::forms::actor_level_for_spawn(env, ref_of(env, k_npc), 30, 0, std::nullopt);
  EXPECT_EQ(none.zone_level, 0u);
}
TEST(SpawnLevel, EncounterZoneLevelFollowsTheRecordOverTheEngineDefault) {
  const auto env = env_with({npc_record(0, 12, 0), level_scaling(1.0f)});
  const auto engine_default = [](std::string_view) { return std::optional<float>(0.5f); };
  EXPECT_EQ(fo4::forms::zone_level_of(env, key(k_zone_plain), 30, engine_default), std::optional<std::uint32_t>(30u));
}
TEST(SpawnLevel, EncounterZoneLevelUsesTheEngineDefaultWithoutARecord) {
  const auto env = env_of(npc_record(0, 12, 0));
  const auto engine_default = [](std::string_view editor_id) {
    EXPECT_EQ(editor_id, "fLevelScalingMult");
    return std::optional<float>(0.25f);
  };
  EXPECT_EQ(fo4::forms::zone_level_of(env, key(k_zone_plain), 30, engine_default), std::optional<std::uint32_t>(15u));
}
TEST(SpawnLevel, EncounterZoneLevelIsUnprovenWithoutTheSetting) {
  const auto env = env_of(npc_record(0, 12, 0));
  const auto level = fo4::forms::actor_level_for_spawn(env, ref_of(env, k_npc), 30, 0, std::optional(key(k_zone_plain)));
  EXPECT_EQ(level.zone_level, 0u);
  EXPECT_EQ(level.level, 12u);
  EXPECT_EQ(level.reason, LevelReason::zone_unproven);
  EXPECT_FALSE(fo4::forms::zone_level_of(env, key(k_zone_plain), 30).has_value());
  EXPECT_EQ(fo4::forms::zone_level_of(env, key(k_zone_plain), 5), std::optional<std::uint32_t>(10u));
  const auto zero = env_with({npc_record(0, 12, 0), level_scaling(-10.0f)});
  const auto proven = fo4::forms::actor_level_for_spawn(zero, ref_of(zero, k_npc), 11, 0, std::optional(key(k_zone_plain)));
  EXPECT_EQ(proven.zone_level, 0u);
  EXPECT_EQ(proven.reason, LevelReason::fixed);
}
TEST(SpawnLevel, EncounterZoneLevelIgnoresAScalingSettingTheWinnerDeleted) {
  const auto env = make_env({{"Base.esm", build({}, 0x1, records_with({level_scaling(0.5f)}))},
                             {"Patch.esm", build({"Base.esm"}, 0x1, {Rec{"GMST", k_level_scaling, {}, k_deleted_flag}})}});
  const auto engine_default = [](std::string_view) { return std::optional<float>(0.25f); };
  EXPECT_FALSE(fo4::forms::zone_level_of(env, key(k_zone_plain), 30).has_value());
  EXPECT_EQ(fo4::forms::zone_level_of(env, key(k_zone_plain), 30, engine_default), std::optional<std::uint32_t>(15u));
}
TEST(SpawnLevel, EncounterZoneLevelOutsideSixteenBitsIsUnproven) {
  const auto zone_level = [](float slope) {
    const auto env = env_of(level_scaling(slope));
    return fo4::forms::zone_level_of(env, key(k_zone_plain), 11);
  };
  EXPECT_EQ(zone_level(65525.0f), std::optional<std::uint32_t>(65535u));
  EXPECT_FALSE(zone_level(65526.0f).has_value());
  EXPECT_EQ(zone_level(-10.0f), std::optional<std::uint32_t>(0u));
  EXPECT_FALSE(zone_level(-11.0f).has_value());
}
TEST(SpawnLevel, EncounterZoneMustBeALiveEcznWithItsData) {
  const auto env = env_of(npc_record(0, 12, 0));
  EXPECT_THROW(fo4::forms::actor_level_for_spawn(env, ref_of(env, k_npc), 30, 0, std::optional(key(k_faction_d))), fo4::forms::GameplayError);
  EXPECT_THROW(fo4::forms::actor_level_for_spawn(env, ref_of(env, k_npc), 30, 0, std::optional(key(k_zone_short))), fo4::forms::GameplayError);
}
TEST(FactionReaction, SingleRelationReturnsItsReactionAndDecider) {
  const auto env = env_of(npc_record(0, 12, 0));
  const std::vector<fo4::FormKey> actors{key(k_faction_a)};
  const std::vector<fo4::FormKey> targets{key(k_faction_b)};
  const auto result = fo4::forms::faction_reaction(env, actors, targets);
  EXPECT_EQ(result.reaction, CombatReaction::enemy);
  EXPECT_EQ(result.reason, ReactionReason::relation);
  ASSERT_TRUE(result.decider_actor_faction.has_value());
  EXPECT_EQ(*result.decider_actor_faction, key(k_faction_a));
  EXPECT_EQ(*result.decider_target_faction, key(k_faction_b));
}
TEST(FactionReaction, NoRelationIsNeutralNotAnError) {
  const auto env = env_of(npc_record(0, 12, 0));
  const std::vector<fo4::FormKey> actors{key(k_faction_a)};
  const std::vector<fo4::FormKey> targets{key(k_faction_unrelated)};
  const auto result = fo4::forms::faction_reaction(env, actors, targets);
  EXPECT_EQ(result.reaction, CombatReaction::neutral);
  EXPECT_EQ(result.reason, ReactionReason::no_relation);
  EXPECT_FALSE(result.decider_actor_faction.has_value());
}
TEST(FactionReaction, CrossPairsKeepTheMinimumModifierRatherThanFlaggingAConflict) {
  const auto env = env_of(npc_record(0, 12, 0));
  const std::vector<fo4::FormKey> actors{key(k_faction_c)};
  const std::vector<fo4::FormKey> targets{key(k_faction_d), key(k_faction_e)};
  const auto result = fo4::forms::faction_reaction(env, actors, targets);
  EXPECT_EQ(result.reaction, CombatReaction::enemy);
  EXPECT_EQ(result.reason, ReactionReason::relation);
  ASSERT_TRUE(result.decider_target_faction.has_value());
  EXPECT_EQ(*result.decider_target_faction, key(k_faction_e));
  const std::vector<fo4::FormKey> reversed{key(k_faction_e), key(k_faction_d)};
  EXPECT_EQ(fo4::forms::faction_reaction(env, actors, reversed).reaction, CombatReaction::enemy);
}
TEST(FactionReaction, IdenticalFactionUsesItsSelfReactionOverAnyCrossPair) {
  const auto env = env_of(npc_record(0, 12, 0));
  const std::vector<fo4::FormKey> actors{key(k_faction_self)};
  const std::vector<fo4::FormKey> shared{key(k_faction_b), key(k_faction_self)};
  const auto result = fo4::forms::faction_reaction(env, actors, shared);
  EXPECT_EQ(result.reaction, CombatReaction::ally);
  EXPECT_EQ(result.reason, ReactionReason::relation);
  ASSERT_TRUE(result.decider_actor_faction.has_value());
  EXPECT_EQ(*result.decider_actor_faction, key(k_faction_self));
  EXPECT_EQ(*result.decider_target_faction, key(k_faction_self));
  const std::vector<fo4::FormKey> cross_only{key(k_faction_b)};
  EXPECT_EQ(fo4::forms::faction_reaction(env, actors, cross_only).reaction, CombatReaction::enemy);
}
TEST(FactionReaction, SharedFactionWithoutASelfEntryIsNeutralAndStillDominates) {
  const auto env = env_of(npc_record(0, 12, 0));
  const std::vector<fo4::FormKey> actors{key(k_faction_a)};
  const std::vector<fo4::FormKey> targets{key(k_faction_b), key(k_faction_a)};
  const auto result = fo4::forms::faction_reaction(env, actors, targets);
  EXPECT_EQ(result.reaction, CombatReaction::neutral);
  EXPECT_EQ(result.reason, ReactionReason::relation);
  ASSERT_TRUE(result.decider_actor_faction.has_value());
  EXPECT_EQ(*result.decider_actor_faction, key(k_faction_a));
  EXPECT_EQ(*result.decider_target_faction, key(k_faction_a));
}
TEST(FactionReaction, RelationIsReadOnlyFromTheActorSide) {
  const auto env = env_of(npc_record(0, 12, 0));
  const std::vector<fo4::FormKey> actors{key(k_faction_d)};
  const std::vector<fo4::FormKey> targets{key(k_faction_c)};
  const auto result = fo4::forms::faction_reaction(env, actors, targets);
  EXPECT_EQ(result.reaction, CombatReaction::neutral);
  EXPECT_EQ(result.reason, ReactionReason::no_relation);
}
TEST(CrimeRules, DecodesCrimeValuesAndOptionalTail) {
  const auto env = env_of(npc_record(0, 12, 0));
  const auto rules = fo4::forms::decode_crime_rules(env, ref_of(env, k_crime_faction));
  ASSERT_TRUE(rules.values.has_value());
  EXPECT_EQ(rules.values->arrest, 1);
  EXPECT_EQ(rules.values->attack_on_sight, 1);
  EXPECT_EQ(rules.values->murder, 10);
  EXPECT_EQ(rules.values->unknown, 50);
  ASSERT_TRUE(rules.steal_multiplier.has_value());
  EXPECT_FLOAT_EQ(*rules.steal_multiplier, 0.5f);
  ASSERT_TRUE(rules.escape.has_value());
  EXPECT_EQ(*rules.escape, 60);
  ASSERT_TRUE(rules.werewolf.has_value());
  EXPECT_EQ(*rules.werewolf, 70);
  EXPECT_FALSE(rules.shared_crime_list.has_value());
}
TEST(Ownership, OwnerFactionNeedsTheRequiredRankOrTheOwnerIsTheActor) {
  const auto env = env_of(npc_record(0, 12, 0));
  const std::vector<FactionMembership> member{{key(k_faction_a), 3}};
  const std::vector<FactionMembership> none{};
  EXPECT_TRUE(fo4::forms::ownership_allowed(env, key(k_faction_a), key(k_npc), member, 2));
  EXPECT_FALSE(fo4::forms::ownership_allowed(env, key(k_faction_a), key(k_npc), member, 4));
  EXPECT_FALSE(fo4::forms::ownership_allowed(env, key(k_faction_a), key(k_npc), none, 0));
  EXPECT_TRUE(fo4::forms::ownership_allowed(env, key(k_npc), key(k_npc), none, 99));
}
TEST(Ownership, TheFirstEntryForTheOwnerFactionDecidesSoAReferenceOverrideWinsOverTheBase) {
  const auto env = env_of(npc_record(0, 12, 0));
  const std::vector<FactionMembership> override_first{{key(k_faction_a), 0}, {key(k_faction_a), 3}};
  const std::vector<FactionMembership> base_first{{key(k_faction_a), 3}, {key(k_faction_a), 0}};
  EXPECT_FALSE(fo4::forms::ownership_allowed(env, key(k_faction_a), key(k_npc), override_first, 2));
  EXPECT_TRUE(fo4::forms::ownership_allowed(env, key(k_faction_a), key(k_npc), base_first, 2));
}
TEST(ActorValueBase, HealthReadsTheStoredCalculatedValueAndSpecialSumsTheRecords) {
  const auto env = env_of(npc_record(0, 12, 0));
  const auto health = fo4::forms::actor_value_base(env, ref_of(env, k_npc), key(k_health));
  EXPECT_EQ(health.base, 150);
  EXPECT_EQ(health.source, AvSource::calculated_health);
  EXPECT_EQ(health.evidence, AvEvidence::record_stored);
  const auto strength = fo4::forms::actor_value_base(env, ref_of(env, k_npc), key(k_strength));
  EXPECT_EQ(strength.base, 1);
  EXPECT_EQ(strength.source, AvSource::sum_of_records);
  EXPECT_EQ(strength.evidence, AvEvidence::record_stored);
}
TEST(ActorValueBase, ActionPointsReadsDnamOffsetTwo) {
  const auto env = env_of(npc_record(0, 12, 0));
  const auto points = fo4::forms::actor_value_base(env, ref_of(env, k_npc), key(k_action_points));
  EXPECT_EQ(points.base, 40);
  EXPECT_EQ(points.source, AvSource::calculated_action_points);
  EXPECT_EQ(points.evidence, AvEvidence::record_stored);
}
TEST(ActorValueBase, TemplatedOrLevelMultNpcsAreUnprovenForHealth) {
  const auto templated = env_of(npc_record(0, 12, 0x2));
  const auto stats = fo4::forms::actor_value_base(templated, ref_of(templated, k_npc), key(k_health));
  EXPECT_EQ(stats.base, 0);
  EXPECT_EQ(stats.source, AvSource::calculated_health);
  EXPECT_EQ(stats.evidence, AvEvidence::unproven);
  const auto scaled = env_of(npc_record(0x80, 12000, 0));
  const auto mult = fo4::forms::actor_value_base(scaled, ref_of(scaled, k_npc), key(k_action_points));
  EXPECT_EQ(mult.base, 0);
  EXPECT_EQ(mult.source, AvSource::calculated_action_points);
  EXPECT_EQ(mult.evidence, AvEvidence::unproven);
}
TEST(ActorValueBase, SpecialReadsFromPrpsByEditorIdWithoutRounding) {
  const auto env = env_of(special_npc());
  const auto expect = [&](std::uint32_t avif, float base) {
    const auto value = fo4::forms::actor_value_base(env, ref_of(env, k_npc), key(avif));
    EXPECT_FLOAT_EQ(value.base, base) << std::hex << avif;
    EXPECT_EQ(value.source, AvSource::sum_of_records) << std::hex << avif;
    EXPECT_EQ(value.evidence, AvEvidence::record_stored) << std::hex << avif;
  };
  expect(k_strength, 7.0f);
  expect(k_perception, 6.0f);
  expect(k_endurance, 1.0f);
  expect(k_charisma, 4.6f);
  expect(k_intelligence, 1.0f);
  expect(k_agility, 1.0f);
  expect(k_luck, 1.0f);
}
TEST(ActorValueBase, OtherEditorIdsStayNone) {
  const auto env = env_of(special_npc());
  const auto value = fo4::forms::actor_value_base(env, ref_of(env, k_npc), key(k_speed_mult));
  EXPECT_EQ(value.base, 0);
  EXPECT_EQ(value.source, AvSource::none);
  EXPECT_EQ(value.evidence, AvEvidence::unproven);
}
TEST(ActorValueBase, SpecialLeavesHealthUnchangedAndAStatsTemplateWithoutALinkIsUnproven) {
  const auto env = env_of(special_npc());
  const auto health = fo4::forms::actor_value_base(env, ref_of(env, k_npc), key(k_health));
  EXPECT_EQ(health.base, 150);
  EXPECT_EQ(health.source, AvSource::calculated_health);
  EXPECT_EQ(health.evidence, AvEvidence::record_stored);
  const auto templated = env_of(special_npc(0x2));
  const auto strength = fo4::forms::actor_value_base(templated, ref_of(templated, k_npc), key(k_strength));
  EXPECT_EQ(strength.base, 0);
  EXPECT_EQ(strength.source, AvSource::sum_of_records);
  EXPECT_EQ(strength.evidence, AvEvidence::unproven);
  const auto missing = fo4::forms::actor_value_base(templated, ref_of(templated, k_npc), key(k_luck));
  EXPECT_EQ(missing.evidence, AvEvidence::unproven);
}
TEST(ActorValueBase, SpecialWithANonFiniteValueIsUnproven) {
  const auto infinite = env_of(npc_with(k_npc, 0, 12, 0, {{"PRPS", properties({{k_strength, std::numeric_limits<float>::infinity()}})}}));
  const auto value = fo4::forms::actor_value_base(infinite, ref_of(infinite, k_npc), key(k_strength));
  EXPECT_EQ(value.base, 0);
  EXPECT_EQ(value.source, AvSource::sum_of_records);
  EXPECT_EQ(value.evidence, AvEvidence::unproven);
}
constexpr std::uint32_t k_sum_race_a = 0x970, k_sum_race_b = 0x971, k_sum_class_a = 0x972, k_sum_class_b = 0x973;
constexpr std::uint32_t k_sum_b = 0x974, k_sum_c = 0x975, k_sum_d = 0x976, k_sum_lvln = 0x977;
Rec with_perception(Rec record, std::optional<float> value) {
  if (value) record.subs.push_back({"PRPS", properties({{k_perception, *value}})});
  return record;
}
Rec part(const char* signature, std::uint32_t id, std::optional<float> perception) { return with_perception(Rec{signature, id, {}}, perception); }
Rec actor(std::uint32_t id, std::uint16_t flags, std::optional<float> perception, std::uint32_t race, std::uint32_t actor_class, Subs extra = {}) {
  extra.push_back({"RNAM", words({race})});
  if (actor_class != 0) extra.push_back({"CNAM", words({actor_class})});
  return with_perception(npc_with(id, 0, 1, flags, std::move(extra)), perception);
}
void expect_perception(std::vector<Rec> records, float base, AvEvidence evidence = AvEvidence::record_stored) {
  const auto env = env_with(std::move(records));
  const auto value = fo4::forms::actor_value_base(env, ref_of(env, k_npc), key(k_perception));
  EXPECT_FLOAT_EQ(value.base, base);
  EXPECT_EQ(value.source, AvSource::sum_of_records);
  EXPECT_EQ(value.evidence, evidence);
}
TEST(ActorValueBase, SpecialAddsTheRaceAndClassPartsAndRaisesTheResultToOne) {
  struct Row { std::optional<float> own, race, actor_class; float expected; };
  for (const Row& row : {Row{2.0f, {}, 4.0f, 6.0f}, Row{{}, 5.0f, 4.0f, 9.0f}, Row{-6.0f, {}, 4.0f, 1.0f}, Row{0.5f, {}, {}, 1.0f},
                         Row{30.0f, {}, {}, 30.0f}, Row{{}, {}, {}, 1.0f}}) {
    SCOPED_TRACE(row.expected);
    expect_perception({part("RACE", k_sum_race_a, row.race), part("CLAS", k_sum_class_a, row.actor_class),
                       actor(k_npc, 0, row.own, k_sum_race_a, k_sum_class_a)}, row.expected);
  }
  expect_perception({part("RACE", k_sum_race_a, 2.0f), actor(k_npc, 0, 3.0f, k_sum_race_a, 0)}, 5.0f);
  expect_perception({part("RACE", k_sum_race_a, 2.0f), actor(k_npc, 0, 3.0f, k_sum_race_a, k_missing_template)}, 5.0f);
  expect_perception({part("RACE", k_sum_race_a, 2.0f), actor(k_npc, 0, 3.0f, k_sum_race_a, k_sum_race_a)}, 0.0f, AvEvidence::unproven);
}
TEST(ActorValueBase, SpecialTakesStatsAndTraitsPartsFromTheirOwnTemplates) {
  struct Row { std::uint16_t flags; std::optional<float> template_own; float expected; };
  for (const Row& row : {Row{0, 1.0f, 20.0f}, Row{0x2, 1.0f, 8.0f}, Row{0x1, 1.0f, 21.0f}, Row{0x3, 1.0f, 9.0f}, Row{0x2, {}, 7.0f}}) {
    SCOPED_TRACE(row.expected);
    expect_perception({part("RACE", k_sum_race_a, 2.0f), part("RACE", k_sum_race_b, 3.0f), part("CLAS", k_sum_class_a, 9.0f),
                       part("CLAS", k_sum_class_b, 5.0f), actor(k_npc, row.flags, 9.0f, k_sum_race_a, k_sum_class_a, {{"TPLT", words({k_sum_b})}}),
                       actor(k_sum_b, 0, row.template_own, k_sum_race_b, k_sum_class_b)}, row.expected);
  }
  expect_perception({part("RACE", k_sum_race_a, 2.0f), part("CLAS", k_sum_class_a, 3.0f),
                     actor(k_npc, 0x2, 9.0f, k_sum_race_a, 0, {{"TPLT", words({k_sum_d})}, {"TPTA", tpta(k_sum_b)}}),
                     actor(k_sum_b, 0x2, 40.0f, k_sum_race_a, 0, {{"TPLT", words({k_sum_c})}}),
                     actor(k_sum_c, 0, 4.0f, k_sum_race_a, k_sum_class_a), actor(k_sum_d, 0, 50.0f, k_sum_race_a, 0)}, 9.0f);
}
TEST(ActorValueBase, SpecialWithATemplateThatCannotBeResolvedIsUnproven) {
  for (const auto flags : {std::uint16_t{0x1}, std::uint16_t{0x2}}) {
    for (const auto target : {k_missing_template, k_sum_lvln, k_race}) {
      SCOPED_TRACE(target);
      expect_perception({Rec{"LVLN", k_sum_lvln, {}}, actor(k_npc, flags, 9.0f, k_race, 0, {{"TPLT", words({target})}})}, 0.0f, AvEvidence::unproven);
    }
  }
  expect_perception({actor(k_npc, 0x1, 9.0f, k_race, 0)}, 0.0f, AvEvidence::unproven);
}
TEST(ActorValueBase, SpecialUsesTheFirstEntryForAnActorValueIncludingAgility) {
  const auto env = env_with({Rec{"CLAS", k_sum_class_a, {{"PRPS", properties({{k_agility, 3.0f}})}}},
                             npc_with(k_npc, 0, 1, 0, {{"CNAM", words({k_sum_class_a})}, {"PRPS", properties({{k_agility, 1.0f}, {k_agility, 8.0f}})}})});
  EXPECT_FLOAT_EQ(fo4::forms::actor_value_base(env, ref_of(env, k_npc), key(k_agility)).base, 4.0f);
}
TEST(ActorValueBase, SpecialRejectsAMalformedPrpsOnEveryHolderAndDistrustsAnUndecodableLink) {
  const Subs odd{{"PRPS", Bytes(7)}};
  for (const auto& records : {std::vector<Rec>{Rec{"RACE", k_sum_race_a, odd}, actor(k_npc, 0, 1.0f, k_sum_race_a, 0)},
                              std::vector<Rec>{Rec{"CLAS", k_sum_class_a, odd}, actor(k_npc, 0, 1.0f, k_race, k_sum_class_a)},
                              std::vector<Rec>{npc_with(k_sum_b, 0, 1, 0, odd), actor(k_npc, 0x2, 1.0f, k_race, 0, {{"TPLT", words({k_sum_b})}})}}) {
    const auto env = env_with(records);
    EXPECT_THROW(fo4::forms::actor_value_base(env, ref_of(env, k_npc), key(k_perception)), fo4::forms::GameplayError);
  }
  expect_perception({undecodable_rec("RACE", k_sum_race_a), actor(k_npc, 0, 1.0f, k_sum_race_a, 0)}, 0.0f, AvEvidence::unproven);
  expect_perception({undecodable_rec("CLAS", k_sum_class_a), actor(k_npc, 0, 1.0f, k_race, k_sum_class_a)}, 0.0f, AvEvidence::unproven);
}
TEST(CombatProfile, OwnZnamIsReportedAndAbsentIsUnprovenFallback) {
  const auto env = env_of(rich_npc());
  const auto own = fo4::forms::combat_profile(env, ref_of(env, k_npc));
  ASSERT_TRUE(own.style.has_value());
  EXPECT_EQ(*own.style, key(k_style));
  EXPECT_EQ(own.source, CombatStyleSource::own_record);
  const auto plain = env_of(npc_record(0, 12, 0));
  const auto absent = fo4::forms::combat_profile(plain, ref_of(plain, k_npc));
  EXPECT_FALSE(absent.style.has_value());
  EXPECT_EQ(absent.source, CombatStyleSource::absent_fallback_unproven);
}
TEST_F(NpcGameplayCApi, DecodeReportsStoredFieldsAndFreeReleasesThem) {
  load({rich_npc()});
  radicle_npc_gameplay* raw = nullptr;
  ASSERT_EQ(radicle_npc_gameplay_decode(env_.get(), winner(k_npc), &raw), RADICLE_STATUS_OK);
  const GameplayPtr view(raw, radicle_npc_gameplay_free);
  ASSERT_NE(raw, nullptr);
  EXPECT_STREQ(view->npc.plugin, "Base.esm");
  EXPECT_EQ(view->npc.local_id, k_npc);
  EXPECT_EQ(view->level_raw, 12u);
  EXPECT_EQ(view->has_race, 1);
  EXPECT_EQ(view->race.local_id, k_race);
  EXPECT_EQ(view->has_combat_style, 1);
  EXPECT_EQ(view->combat_style.local_id, k_style);
  EXPECT_EQ(view->has_crime_faction, 1);
  EXPECT_EQ(view->has_template, 0);
  ASSERT_EQ(view->faction_count, 1u);
  EXPECT_EQ(view->factions[0].faction.local_id, k_faction_a);
  EXPECT_EQ(view->factions[0].rank, 2);
  ASSERT_EQ(view->perk_count, 1u);
  EXPECT_EQ(view->perks[0].rank, 3u);
  EXPECT_EQ(view->spell_count, 1u);
  EXPECT_EQ(view->has_ai_data, 1);
  EXPECT_EQ(view->ai.aggression, 1);
  EXPECT_EQ(view->has_calculated_stats, 1);
  EXPECT_EQ(view->calculated_health, 150u);
  EXPECT_EQ(view->stub_count, 0u);
}
TEST_F(NpcGameplayCApi, DecodeRejectsARecordThatIsNotAnNpc) {
  load({rich_npc()});
  radicle_npc_gameplay* raw = nullptr;
  EXPECT_EQ(radicle_npc_gameplay_decode(env_.get(), winner(k_faction_a), &raw), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(raw, nullptr);
}
TEST_F(NpcGameplayCApi, SpawnLevelReportsFixedAndScaledReasons) {
  load({rich_npc(), npc_with(k_npc_scaled, 0x80, 12000, 0, {{"DNAM", calculated_stats(150, 40)}}, 0, 400), level_scaling(0.5f)});
  radicle_actor_level level{};
  ASSERT_EQ(radicle_actor_level_for_spawn(env_.get(), winner(k_npc), 50, 0, nullptr, &level), RADICLE_STATUS_OK);
  EXPECT_EQ(level.level, 12u);
  EXPECT_EQ(level.reason, RADICLE_LEVEL_REASON_FIXED);
  EXPECT_EQ(level.zone_level, 0u);
  ASSERT_EQ(radicle_actor_level_for_spawn(env_.get(), winner(k_npc_scaled), 50, 0, nullptr, &level), RADICLE_STATUS_OK);
  EXPECT_EQ(level.level, 400u);
  EXPECT_EQ(level.raw_level, 12000u);
  EXPECT_EQ(level.reason, RADICLE_LEVEL_REASON_FIXED);
  const radicle_form_key zone{"Base.esm", k_zone_plain};
  ASSERT_EQ(radicle_actor_level_for_spawn(env_.get(), winner(k_npc), 50, 0, &zone, &level), RADICLE_STATUS_OK);
  EXPECT_EQ(level.level, 12u);
  EXPECT_EQ(level.zone_level, 30u);
  EXPECT_EQ(level.reason, RADICLE_LEVEL_REASON_FIXED);
  uint32_t zone_level = 0;
  uint8_t proven = 0;
  ASSERT_EQ(radicle_encounter_zone_level(env_.get(), &zone, 50, &zone_level, &proven), RADICLE_STATUS_OK);
  EXPECT_EQ(zone_level, 30u);
  EXPECT_EQ(proven, 1);
  const radicle_form_key not_a_zone{"Base.esm", k_faction_d};
  EXPECT_EQ(radicle_actor_level_for_spawn(env_.get(), winner(k_npc), 50, 0, &not_a_zone, &level), RADICLE_STATUS_INVALID_ARGUMENT);
}
TEST_F(NpcGameplayCApi, EncounterZoneLevelIsUnprovenWithoutTheSetting) {
  load({rich_npc()});
  const radicle_form_key zone{"Base.esm", k_zone_plain};
  uint32_t zone_level = 7;
  uint8_t proven = 1;
  ASSERT_EQ(radicle_encounter_zone_level(env_.get(), &zone, 50, &zone_level, &proven), RADICLE_STATUS_OK);
  EXPECT_EQ(zone_level, 0u);
  EXPECT_EQ(proven, 0);
  radicle_actor_level level{};
  ASSERT_EQ(radicle_actor_level_for_spawn(env_.get(), winner(k_npc), 50, 0, &zone, &level), RADICLE_STATUS_OK);
  EXPECT_EQ(level.zone_level, 0u);
  EXPECT_EQ(level.reason, RADICLE_LEVEL_REASON_ZONE_UNPROVEN);
  const radicle_form_key not_a_zone{"Base.esm", k_faction_d};
  EXPECT_EQ(radicle_encounter_zone_level(env_.get(), &not_a_zone, 50, &zone_level, &proven), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_encounter_zone_level(env_.get(), nullptr, 50, &zone_level, &proven), RADICLE_STATUS_INVALID_ARGUMENT);
}
TEST_F(NpcGameplayCApi, FactionReactionAndOwnershipReturnTheCoreAnswers) {
  load({rich_npc()});
  const radicle_form_key actor_factions[] = {{"Base.esm", k_faction_a}};
  const radicle_form_key target_factions[] = {{"Base.esm", k_faction_b}};
  radicle_faction_reaction_result reaction{};
  ASSERT_EQ(radicle_faction_reaction(env_.get(), actor_factions, 1, target_factions, 1, &reaction), RADICLE_STATUS_OK);
  EXPECT_EQ(reaction.reaction, RADICLE_COMBAT_REACTION_ENEMY);
  EXPECT_EQ(reaction.reason, RADICLE_REACTION_REASON_RELATION);
  EXPECT_EQ(reaction.has_decider, 1);
  EXPECT_EQ(reaction.decider_actor_faction.local_id, k_faction_a);
  const radicle_form_key unrelated[] = {{"Base.esm", k_faction_unrelated}};
  ASSERT_EQ(radicle_faction_reaction(env_.get(), actor_factions, 1, unrelated, 1, &reaction), RADICLE_STATUS_OK);
  EXPECT_EQ(reaction.reaction, RADICLE_COMBAT_REACTION_NEUTRAL);
  EXPECT_EQ(reaction.reason, RADICLE_REACTION_REASON_NO_RELATION);
  EXPECT_EQ(reaction.has_decider, 0);
  const radicle_form_key npc_as_faction[] = {{"Base.esm", k_npc}};
  EXPECT_EQ(radicle_faction_reaction(env_.get(), npc_as_faction, 1, target_factions, 1, &reaction), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_faction_reaction(env_.get(), nullptr, 1, target_factions, 1, &reaction), RADICLE_STATUS_INVALID_ARGUMENT);
  const radicle_npc_faction_membership members[] = {{{"Base.esm", k_faction_a}, 3}};
  uint8_t allowed = 0;
  ASSERT_EQ(radicle_ownership_check(env_.get(), {"Base.esm", k_faction_a}, {"Base.esm", k_npc}, members, 1, 2, &allowed), RADICLE_STATUS_OK);
  EXPECT_EQ(allowed, 1);
  ASSERT_EQ(radicle_ownership_check(env_.get(), {"Base.esm", k_faction_a}, {"Base.esm", k_npc}, members, 1, 4, &allowed), RADICLE_STATUS_OK);
  EXPECT_EQ(allowed, 0);
  ASSERT_EQ(radicle_ownership_check(env_.get(), {"Base.esm", k_npc}, {"Base.esm", k_npc}, nullptr, 0, 99, &allowed), RADICLE_STATUS_OK);
  EXPECT_EQ(allowed, 1);
}
TEST_F(NpcGameplayCApi, ActorValueCombatStyleAndCrimeRulesReadThroughTheAbi) {
  load({rich_npc(), npc_with(k_npc_scaled, 0x80, 12000, 0, {{"DNAM", calculated_stats(150, 40)}})});
  radicle_actor_value_base_result value{};
  ASSERT_EQ(radicle_actor_value_base(env_.get(), winner(k_npc), {"Base.esm", k_health}, &value), RADICLE_STATUS_OK);
  EXPECT_EQ(value.base, 150);
  EXPECT_EQ(value.source, RADICLE_AV_SOURCE_CALCULATED_HEALTH);
  EXPECT_EQ(value.evidence, RADICLE_AV_EVIDENCE_RECORD_STORED);
  ASSERT_EQ(radicle_actor_value_base(env_.get(), winner(k_npc_scaled), {"Base.esm", k_health}, &value), RADICLE_STATUS_OK);
  EXPECT_EQ(value.base, 0);
  EXPECT_EQ(value.evidence, RADICLE_AV_EVIDENCE_UNPROVEN);
  radicle_combat_profile profile{};
  ASSERT_EQ(radicle_combat_profile_decode(env_.get(), winner(k_npc), &profile), RADICLE_STATUS_OK);
  EXPECT_EQ(profile.has_style, 1);
  EXPECT_EQ(profile.style.local_id, k_style);
  EXPECT_EQ(profile.source, RADICLE_COMBAT_STYLE_SOURCE_OWN_RECORD);
  ASSERT_EQ(radicle_combat_profile_decode(env_.get(), winner(k_npc_scaled), &profile), RADICLE_STATUS_OK);
  EXPECT_EQ(profile.has_style, 0);
  EXPECT_EQ(profile.source, RADICLE_COMBAT_STYLE_SOURCE_ABSENT_FALLBACK_UNPROVEN);
  radicle_crime_rules crime{};
  ASSERT_EQ(radicle_crime_rules_decode(env_.get(), winner(k_crime_faction), &crime), RADICLE_STATUS_OK);
  EXPECT_EQ(crime.has_crime_values, 1);
  EXPECT_EQ(crime.arrest, 1);
  EXPECT_EQ(crime.murder, 10);
  EXPECT_EQ(crime.unknown, 50);
  EXPECT_EQ(crime.has_steal_multiplier, 1);
  EXPECT_FLOAT_EQ(crime.steal_multiplier, 0.5f);
  EXPECT_EQ(crime.has_escape, 1);
  EXPECT_EQ(crime.escape, 60);
  EXPECT_EQ(crime.has_werewolf, 1);
  EXPECT_EQ(crime.werewolf, 70);
  EXPECT_EQ(crime.has_shared_crime_list, 0);
}
TEST_F(NpcGameplayCApi, SpecialReadsThroughTheAbi) {
  load({special_npc()});
  radicle_actor_value_base_result value{};
  ASSERT_EQ(radicle_actor_value_base(env_.get(), winner(k_npc), {"Base.esm", k_strength}, &value), RADICLE_STATUS_OK);
  EXPECT_EQ(value.base, 7);
  EXPECT_EQ(value.source, RADICLE_AV_SOURCE_SUM_OF_RECORDS);
  EXPECT_EQ(value.evidence, RADICLE_AV_EVIDENCE_RECORD_STORED);
  ASSERT_EQ(radicle_actor_value_base(env_.get(), winner(k_npc), {"Base.esm", k_luck}, &value), RADICLE_STATUS_OK);
  EXPECT_EQ(value.base, 1);
  EXPECT_EQ(value.source, RADICLE_AV_SOURCE_SUM_OF_RECORDS);
}
TEST_F(NpcGameplayCApi, SpecialFractionsReadOnlyThroughTheFloatFormAndACorruptClassIsAParseError) {
  load({npc_with(k_npc, 0, 1, 0, {{"PRPS", properties({{k_perception, 2.5f}})}}), npc_with(k_npc_child, 0, 1, 0, {{"CNAM", words({k_sum_class_a})}}),
        Rec{"CLAS", k_sum_class_a, {{"PRPS", Bytes(7)}}}});
  const radicle_form_key perception{"Base.esm", k_perception};
  radicle_actor_value_base_ex_result exact{};
  ASSERT_EQ(radicle_actor_value_base_ex(env_.get(), winner(k_npc), perception, &exact), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(exact.base, 2.5f);
  EXPECT_EQ(static_cast<int>(exact.source), 4);
  EXPECT_EQ(exact.evidence, RADICLE_AV_EVIDENCE_RECORD_STORED);
  radicle_actor_value_base_result integer{};
  ASSERT_EQ(radicle_actor_value_base(env_.get(), winner(k_npc), perception, &integer), RADICLE_STATUS_OK);
  EXPECT_EQ(integer.base, 0);
  EXPECT_EQ(integer.evidence, RADICLE_AV_EVIDENCE_UNPROVEN);
  EXPECT_EQ(radicle_actor_value_base_ex(env_.get(), winner(k_npc_child), perception, &exact), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_actor_value_base_ex(env_.get(), winner(k_npc), perception, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}
TEST_F(NpcGameplayCApi, DeletedFactionAndActorValueAreNotFound) {
  load({rich_npc(), Rec{"FACT", k_faction_deleted, {{"EDID", zstr("Gone")}}, k_deleted_flag},
        Rec{"AVIF", k_avif_deleted, {{"EDID", zstr("Gone")}}, k_deleted_flag}});
  const radicle_form_key actor_factions[] = {{"Base.esm", k_faction_a}};
  const radicle_form_key deleted_target[] = {{"Base.esm", k_faction_deleted}};
  radicle_faction_reaction_result reaction{};
  EXPECT_EQ(radicle_faction_reaction(env_.get(), actor_factions, 1, deleted_target, 1, &reaction), RADICLE_STATUS_NOT_FOUND);
  radicle_actor_value_base_result value{};
  EXPECT_EQ(radicle_actor_value_base(env_.get(), winner(k_npc), {"Base.esm", k_avif_deleted}, &value), RADICLE_STATUS_NOT_FOUND);
}
TEST_F(NpcGameplayCApi, UndecodableRecordsAreParseErrors) {
  load({rich_npc(), undecodable_rec("FACT", k_faction_undecodable), undecodable_rec("AVIF", k_avif_undecodable), undecodable_rec("NPC_", k_npc_undecodable)});
  const radicle_form_key good[] = {{"Base.esm", k_faction_a}};
  const radicle_form_key bad[] = {{"Base.esm", k_faction_undecodable}};
  radicle_faction_reaction_result reaction{};
  EXPECT_EQ(radicle_faction_reaction(env_.get(), good, 1, bad, 1, &reaction), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_faction_reaction(env_.get(), bad, 1, good, 1, &reaction), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_faction_reaction(env_.get(), nullptr, 0, bad, 1, &reaction), RADICLE_STATUS_PARSE_ERROR);
  radicle_actor_value_base_result value{};
  EXPECT_EQ(radicle_actor_value_base(env_.get(), winner(k_npc), {"Base.esm", k_avif_undecodable}, &value), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_actor_value_base(env_.get(), winner(k_npc_undecodable), {"Base.esm", k_health}, &value), RADICLE_STATUS_PARSE_ERROR);
  radicle_combat_profile profile{};
  EXPECT_EQ(radicle_combat_profile_decode(env_.get(), winner(k_npc_undecodable), &profile), RADICLE_STATUS_PARSE_ERROR);
  radicle_crime_rules crime{};
  EXPECT_EQ(radicle_crime_rules_decode(env_.get(), winner(k_faction_undecodable), &crime), RADICLE_STATUS_PARSE_ERROR);
  radicle_npc_gameplay* gameplay = nullptr;
  EXPECT_EQ(radicle_npc_gameplay_decode(env_.get(), winner(k_npc_undecodable), &gameplay), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(gameplay, nullptr);
  radicle_actor_level level{};
  EXPECT_EQ(radicle_actor_level_for_spawn(env_.get(), winner(k_npc_undecodable), 10, 0, nullptr, &level), RADICLE_STATUS_PARSE_ERROR);
}
TEST(PlayerBaseStats, ReadsTheAvifDefaultValuesAndTheFallout4HealthAndActionPointSettings) {
  const auto f32 = [](float value) {
    fo4::test::ByteWriter out;
    out.f32(value);
    return out.bytes;
  };
  const auto gmst = [&](std::uint32_t id, const char* name, float value) {
    return Rec{"GMST", id, {{"EDID", zstr(name)}, {"DATA", f32(value)}}};
  };
  const std::vector<Rec> records{
      Rec{"AVIF", k_health, {{"EDID", zstr("Health")}, {"NAM0", f32(90.0f)}}},
      Rec{"AVIF", k_action_points, {{"EDID", zstr("ActionPoints")}, {"NAM0", f32(80.0f)}}}, gmst(0x950, "fHealthDataValue1", 1.1f),
      gmst(0x957, "fHealthDataValue", 9.9f), gmst(0x951, "fHealthEnduranceOffset", 5.0f), gmst(0x952, "fPCHealthLevelBonus", 2.5f),
      gmst(0x953, "fAVDHealthStartEndMult", 0.5f), gmst(0x954, "fAVDActionPointsBase", 60.0f), gmst(0x955, "fAVDActionPointsMult", 1.5f),
      gmst(0x956, "fPlayerHealthBase", 999.0f), };
  const auto env = make_env({{"Base.esm", build({}, 0x1, records)}});
  const auto stats = fo4::forms::player_base_stats(env);
  ASSERT_TRUE(stats.health_default_value.has_value());
  EXPECT_FLOAT_EQ(*stats.health_default_value, 90.0f);
  ASSERT_TRUE(stats.action_points_default_value.has_value());
  EXPECT_FLOAT_EQ(*stats.action_points_default_value, 80.0f);
  ASSERT_TRUE(stats.health_data_value.has_value());
  EXPECT_FLOAT_EQ(*stats.health_data_value, 1.1f);
  ASSERT_TRUE(stats.health_endurance_offset.has_value());
  EXPECT_FLOAT_EQ(*stats.health_endurance_offset, 5.0f);
  ASSERT_TRUE(stats.pc_health_level_bonus.has_value());
  EXPECT_FLOAT_EQ(*stats.pc_health_level_bonus, 2.5f);
  ASSERT_TRUE(stats.health_start_end_mult.has_value());
  EXPECT_FLOAT_EQ(*stats.health_start_end_mult, 0.5f);
  ASSERT_TRUE(stats.action_points_setting_base.has_value());
  EXPECT_FLOAT_EQ(*stats.action_points_setting_base, 60.0f);
  ASSERT_TRUE(stats.action_points_setting_mult.has_value());
  EXPECT_FLOAT_EQ(*stats.action_points_setting_mult, 1.5f);
  EXPECT_EQ(stats.settings_found, 6u);
}
TEST(PlayerBaseStats, AMissingActorValueRecordAndMissingSettingsStayEmpty) {
  const auto env = make_env({{"Base.esm", build({}, 0x1, {})}});
  const auto stats = fo4::forms::player_base_stats(env);
  EXPECT_FALSE(stats.health_default_value.has_value());
  EXPECT_FALSE(stats.action_points_default_value.has_value());
  EXPECT_FALSE(stats.health_data_value.has_value());
  EXPECT_FALSE(stats.action_points_setting_base.has_value());
  EXPECT_EQ(stats.settings_found, 0u);
}
TEST(PlayerBaseStats, MalformedGmstDataOrAvifNam0ThrowsGameplayError) {
  const auto bad_gmst_env = make_env({{"Base.esm", build({}, 0x1, {
      Rec{"GMST", 0x960, {{"EDID", zstr("fHealthDataValue1")}, {"DATA", Bytes{std::byte{0x01}, std::byte{0x02}}}}}, })}});
  EXPECT_THROW(fo4::forms::player_base_stats(bad_gmst_env), fo4::forms::GameplayError);
  const auto bad_avif_env = make_env({{"Base.esm", build({}, 0x1, {
      Rec{"AVIF", k_health, {{"EDID", zstr("Health")}, {"NAM0", Bytes{std::byte{0x01}, std::byte{0x02}}}}}, })}});
  EXPECT_THROW(fo4::forms::player_base_stats(bad_avif_env), fo4::forms::GameplayError);
}
}  // namespace sec_test_npc_gameplay_p1

namespace sec_test_npc_race_rows {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter;
namespace {
constexpr auto k_npc = fo4::Signature::from_string("NPC_");
fo4::FormKey npc_key() { return fo4::FormKey::parse("000800:Patch.esp"); }
fo4::schema::ScalarFieldDescriptor scalar(std::string_view path) { return fo4::schema::scalar_field_descriptor(path).value(); }
Bytes u32_words(std::initializer_list<std::uint32_t> values) {
  ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}
Bytes f32_words(std::initializer_list<float> values) {
  ByteWriter out;
  for (const auto value : values) out.f32(value);
  return out.bytes;
}
std::vector<std::byte> make_plugin(const Bytes& keys, const Bytes& values) {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x911, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, "NPC_", 0);
  const auto record = fo4::test::begin_record(out, "NPC_", 0, 0x000800);
  fo4::test::write_subrecord(out, "MSDK", keys);
  fo4::test::write_subrecord(out, "MSDV", values);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
Bytes payload(const fo4::Plugin& plugin, std::string_view signature) {
  const auto* record = fo4::find_record(plugin, npc_key());
  if (record == nullptr) return {};
  const auto wanted = fo4::Signature::from_string(signature);
  for (const auto& subrecord : record->subrecords) { if (subrecord.signature == wanted) return subrecord.data; }
  return {};
}
}  // namespace
TEST(NpcMorphRows, MorphKeysAndValuesDeclareStridedArrayMembers) {
  const auto keys = scalar("NPC_\\MorphKeys");
  EXPECT_EQ(keys.record, k_npc);
  EXPECT_EQ(keys.scalar.subrecord, fo4::Signature::from_string("MSDK"));
  EXPECT_EQ(keys.scalar.storage, fo4::schema::ScalarStorage::u32);
  EXPECT_EQ(keys.scalar.address.stride, 4u);
  EXPECT_FALSE(keys.scalar.address.repeated);
  EXPECT_TRUE(keys.scalar.embedded);
  const auto values = scalar("NPC_\\MorphValues");
  EXPECT_EQ(values.record, k_npc);
  EXPECT_EQ(values.scalar.subrecord, fo4::Signature::from_string("MSDV"));
  EXPECT_EQ(values.scalar.storage, fo4::schema::ScalarStorage::f32);
  EXPECT_EQ(values.scalar.address.stride, 4u);
  EXPECT_FALSE(values.scalar.address.repeated);
  EXPECT_TRUE(values.scalar.embedded);
}
TEST(NpcMorphRows, MorphArrayElementsResolveAndWriteBack) {
  const auto keys = scalar("NPC_\\MorphKeys");
  const auto values = scalar("NPC_\\MorphValues");
  const auto out = make_plugin(u32_words({0x11u, 0x22u, 0x33u}), f32_words({0.25f, 0.5f}));
  auto plugin = fo4::read_plugin(out, "Patch.esp");
  const auto* record = fo4::find_record(plugin, npc_key());
  ASSERT_NE(record, nullptr);
  const auto key_slots = fo4::schema::resolve_field_slots( *record, fo4::schema::scalar_field_shape(keys.scalar), keys.scalar.address);
  const auto value_slots = fo4::schema::resolve_field_slots( *record, fo4::schema::scalar_field_shape(values.scalar), values.scalar.address);
  EXPECT_EQ(key_slots.slots.size(), 3u);
  EXPECT_EQ(value_slots.slots.size(), 2u);
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc_key(), keys, 1, "99"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc_key(), values, 0, "2.5"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, "MSDK"), u32_words({0x11u, 99u, 0x33u}));
  EXPECT_EQ(payload(reread, "MSDV"), f32_words({2.5f, 0.5f}));
}
}  // namespace sec_test_npc_race_rows
