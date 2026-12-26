#include "esm_test_helpers.hpp"
#include "../../src/forms/npc/npc_visual_detail.hpp"
#include "fo4/forms/npc_visual.hpp"
#include "fo4/forms/definition_records.hpp"
#include "fo4/forms/leveled_instance.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/forms/spawn_rules.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "npc_visual_fixture.hpp"
#include "esm_record_schema_fixture.hpp"
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <vector>

namespace sec_test_spawn_rules {
using namespace npc_visual_fixture;
using fo4::forms::EnableLink;
using fo4::forms::EnableStop;
using fo4::forms::EnableVerdict;
using fo4::forms::LeveledPickReason;
namespace {
using Links = std::map<fo4::FormKey, EnableLink>;
fo4::forms::EnableLinkLookup lookup_in(const Links& links) {
  return [&links](const fo4::FormKey& key) -> std::optional<EnableLink> {
    const auto found = links.find(key);
    if (found == links.end()) return std::nullopt;
    return found->second;
  };
}
fo4::forms::EnableOverrideLookup overrides_of(std::map<fo4::FormKey, bool> values) {
  return [values = std::move(values)](const fo4::FormKey& key) -> std::optional<bool> {
    const auto found = values.find(key);
    if (found == values.end()) return std::nullopt;
    return found->second;
  };
}
EnableLink root(bool initially_disabled) {
  EnableLink link;
  link.initially_disabled = initially_disabled;
  return link;
}
EnableLink child_of(std::uint32_t parent, bool opposite, bool initially_disabled = false) {
  EnableLink link;
  link.initially_disabled = initially_disabled;
  link.parent = key(parent);
  link.opposite = opposite;
  return link;
}
EnableVerdict evaluate(std::uint32_t ref, const Links& links, const fo4::forms::EnableOverrideLookup& overrides = {}) {
  return fo4::forms::evaluate_enable_state(key(ref), links.at(key(ref)), lookup_in(links), overrides);
}
Bytes xesp(std::uint32_t parent, std::uint8_t flags) {
  fo4::test::ByteWriter out;
  out.u32(parent);
  out.u8(flags);
  out.u8(0);
  out.u8(0);
  out.u8(0);
  return out.bytes;
}
fo4::env::Environment spawn_env() {
  auto records = base_records();
  records.push_back(Rec{"ARMO", 0x910, {{"EDID", zstr("Armor")}, {"BOD2", words({0x8})}}});
  records.push_back(Rec{"REFR", 0x930, {{"NAME", words({0x862})}, {"XCNT", words({3})}, {"XLCM", words({2})}, {"XEZN", words({0x940})},
                         {"XESP", xesp(0x931, 0x01)}}});
  records.push_back(Rec{"REFR", 0x931, {{"NAME", words({0x870})}}});
  records.push_back(Rec{"REFR", 0x932, {{"NAME", words({0x87F})}}});
  records.push_back(npc({.id = 0x872}));
  records.push_back(leveled("LVLN", 0x87F, 0x01, 0, {{1, 0x872, 0}}));
  fo4::test::ByteWriter zone;
  zone.u32(0);
  zone.u32(0);
  zone.u8(0);
  zone.u8(7);
  zone.u8(0);
  zone.u8(50);
  records.push_back(Rec{"ECZN", 0x940, {{"EDID", zstr("Zone")}, {"DATA", zone.bytes}}});
  return make_env({{"Base.esm", build({}, 0x1, records)}});
}
}
TEST(EnableState, RootUsesItsOwnInitialFlag) {
  const Links links{{key(1), root(false)}, {key(2), root(true)}};
  const auto on = evaluate(1, links);
  EXPECT_TRUE(on.enabled);
  EXPECT_EQ(on.stop, EnableStop::root);
  EXPECT_EQ(on.chain_length, 0u);
  EXPECT_FALSE(evaluate(2, links).enabled);
}
TEST(EnableState, ChildFollowsItsParent) {
  const Links links{{key(1), root(true)}, {key(2), child_of(1, false)}};
  const auto verdict = evaluate(2, links);
  EXPECT_FALSE(verdict.enabled);
  EXPECT_EQ(verdict.deciding, key(1));
  EXPECT_EQ(verdict.chain_length, 1u);
  EXPECT_EQ(verdict.stop, EnableStop::root);
}
TEST(EnableState, OppositeFlagInvertsTheParentState) {
  const Links links{{key(1), root(true)}, {key(2), child_of(1, true)}};
  EXPECT_TRUE(evaluate(2, links).enabled);
}
TEST(EnableState, ChildIgnoresItsOwnInitialFlagWhenTheParentResolves) {
  const Links links{{key(1), root(false)}, {key(2), child_of(1, false, true)}};
  EXPECT_TRUE(evaluate(2, links).enabled);
}
TEST(EnableState, CycleStopsAndUsesTheCurrentLinkFlag) {
  const Links links{{key(1), child_of(2, false, false)}, {key(2), child_of(1, true, true)}};
  const auto verdict = evaluate(1, links);
  EXPECT_EQ(verdict.stop, EnableStop::cycle);
  EXPECT_FALSE(verdict.enabled);
  EXPECT_EQ(verdict.deciding, key(2));
}
TEST(EnableState, MissingParentUsesTheCurrentLinkFlag) {
  const Links links{{key(2), child_of(9, true, true)}};
  const auto verdict = evaluate(2, links);
  EXPECT_EQ(verdict.stop, EnableStop::missing_parent);
  EXPECT_FALSE(verdict.enabled);
  EXPECT_EQ(verdict.deciding, key(2));
  EXPECT_EQ(verdict.chain_length, 0u);
}
TEST(EnableState, OverrideOnTheRefWins) {
  const Links links{{key(1), root(false)}, {key(2), child_of(1, false)}};
  const auto verdict = evaluate(2, links, overrides_of({{key(2), false}}));
  EXPECT_FALSE(verdict.enabled);
  EXPECT_EQ(verdict.stop, EnableStop::overridden);
  EXPECT_EQ(verdict.chain_length, 0u);
}
TEST(EnableState, OverrideOnTheParentFlipsTheChild) {
  const Links links{{key(1), root(true)}, {key(2), child_of(1, false)}};
  EXPECT_FALSE(evaluate(2, links).enabled);
  const auto enabled_parent = evaluate(2, links, overrides_of({{key(1), true}}));
  EXPECT_TRUE(enabled_parent.enabled);
  EXPECT_EQ(enabled_parent.stop, EnableStop::overridden);
  EXPECT_EQ(enabled_parent.deciding, key(1));
  const Links inverted{{key(1), root(true)}, {key(2), child_of(1, true)}};
  EXPECT_FALSE(evaluate(2, inverted, overrides_of({{key(1), true}})).enabled);
}
TEST(EnableState, DepthLimitStopsAtSixteenLinks) {
  Links links;
  for (std::uint32_t index = 0; index < 20; ++index) { links.emplace(key(100 + index), child_of(101 + index, false)); }
  links.emplace(key(120), root(false));
  const auto verdict = evaluate(100, links);
  EXPECT_EQ(verdict.stop, EnableStop::depth_limit);
  EXPECT_EQ(verdict.chain_length, fo4::forms::k_enable_max_depth);
  EXPECT_EQ(verdict.deciding, key(static_cast<std::uint32_t>(100 + fo4::forms::k_enable_max_depth)));
}
TEST(LeveledPickReasons, PickedReportsTheEntryAndDepth) {
  const auto env = chain_env(1);
  const auto pick = fo4::forms::pick_leveled(env, chain_key(0x900), 1, 7);
  ASSERT_EQ(pick.entries.size(), 1u);
  EXPECT_EQ(pick.entries.front(), chain_key(0x910));
  EXPECT_EQ(pick.reason, LeveledPickReason::picked);
  EXPECT_EQ(pick.depth_used, 0u);
}
TEST(LeveledPickReasons, DeepestNestIsReported) {
  const auto env = chain_env(8);
  const auto pick = fo4::forms::pick_leveled(env, chain_key(0x900), 1, 7);
  EXPECT_EQ(pick.reason, LeveledPickReason::picked);
  EXPECT_EQ(pick.depth_used, 7u);
}
TEST(LeveledPickReasons, DepthLimitOutranksTheRest) {
  const auto env = chain_env(9);
  const auto pick = fo4::forms::pick_leveled(env, chain_key(0x900), 1, 7);
  EXPECT_TRUE(pick.entries.empty());
  EXPECT_EQ(pick.reason, LeveledPickReason::depth_exceeded);
  EXPECT_EQ(pick.depth_used, 8u);
}
TEST(LeveledPickReasons, MissingAndNonLeveledListsAreNamed) {
  const auto env = chain_env(1);
  EXPECT_EQ(fo4::forms::pick_leveled(env, chain_key(0x999), 1, 7).reason, LeveledPickReason::list_missing);
  EXPECT_EQ(fo4::forms::pick_leveled(env, chain_key(0x910), 1, 7).reason, LeveledPickReason::not_leveled_list);
}
TEST(LeveledPickReasons, ChanceNoneAndTierMissesAreNamed) {
  const auto env = make_env({{"Chain.esm", build({}, 0x1, {leveled("LVLI", 0x920, 0x01, 100, {{1, 0x910, 0}}), leveled("LVLI", 0x921, 0x01, 0, {{5, 0x910, 0}}),
                                     leveled("LVLI", 0x922, 0x01, 0, {{1, 0x910, 100}}),
                                     Rec{"ARMO", 0x910, {{"EDID", zstr("Armor")}, {"BOD2", words({0x8})}}}})}});
  const auto chance = fo4::forms::pick_leveled(env, chain_key(0x920), 1, 7);
  EXPECT_TRUE(chance.entries.empty());
  EXPECT_EQ(chance.reason, LeveledPickReason::chance_none);
  EXPECT_EQ(fo4::forms::pick_leveled(env, chain_key(0x921), 1, 7).reason, LeveledPickReason::no_entry_at_level);
  EXPECT_EQ(fo4::forms::pick_leveled(env, chain_key(0x922), 1, 7).reason, LeveledPickReason::entries_rolled_out);
}
TEST(PlacedActorSpawn, DecodesCountLevelModifierAndAChainVerdict) {
  const auto env = spawn_env();
  const auto spawn = fo4::forms::decode_placed_actor_spawn(env, *env.winner(key(0x930)), 1, 7);
  EXPECT_EQ(spawn.base, key(0x862));
  EXPECT_EQ(spawn.base_kind, fo4::forms::SpawnBaseKind::npc);
  EXPECT_EQ(spawn.resolved_base, key(0x862));
  EXPECT_EQ(spawn.count, std::optional<std::int32_t>(3));
  EXPECT_EQ(spawn.level_modifier, std::optional<std::int32_t>(2));
  EXPECT_FALSE(spawn.enable.enabled);
  EXPECT_EQ(spawn.enable.deciding, key(0x931));
  EXPECT_EQ(spawn.enable.chain_length, 1u);
}
TEST(PlacedActorSpawn, OverrideOnTheParentIsAppliedBeforeTheOpposite) {
  const auto env = spawn_env();
  const auto spawn = fo4::forms::decode_placed_actor_spawn(env, *env.winner(key(0x930)), 1, 7, overrides_of({{key(0x931), false}}));
  EXPECT_TRUE(spawn.enable.enabled);
  EXPECT_EQ(spawn.enable.stop, EnableStop::overridden);
}
TEST(PlacedActorSpawn, LeveledBaseIsNamedAndNotResolved) {
  const auto env = spawn_env();
  const auto spawn = fo4::forms::decode_placed_actor_spawn(env, *env.winner(key(0x931)), 1, 7);
  EXPECT_EQ(spawn.base_kind, fo4::forms::SpawnBaseKind::leveled_npc);
  EXPECT_FALSE(spawn.count.has_value());
  EXPECT_FALSE(spawn.level_modifier.has_value());
  EXPECT_TRUE(spawn.enable.enabled);
}
TEST(PlacedActorSpawn, ZoneMinLevelAndLeveledBaseResolveAtThePlayerLevel) {
  const auto env = spawn_env();
  const auto spawn = fo4::forms::decode_placed_actor_spawn(env, *env.winner(key(0x930)), 1, 7);
  EXPECT_EQ(spawn.encounter_zone, std::optional<fo4::FormKey>(key(0x940)));
  EXPECT_EQ(spawn.encounter_zone_min_level, std::optional<std::int32_t>(7));
  const auto leveled_ref = fo4::forms::decode_placed_actor_spawn(env, *env.winner(key(0x932)), 1, 7);
  EXPECT_EQ(leveled_ref.base_kind, fo4::forms::SpawnBaseKind::leveled_npc);
  EXPECT_EQ(leveled_ref.resolved_base, key(0x872));
  EXPECT_FALSE(leveled_ref.encounter_zone_min_level.has_value());
}
TEST(LeveledPickReasons, BudgetExceededOutranksTheRest) {
  std::vector<Rec> records;
  for (std::uint32_t index = 0; index < 1093; ++index) {
    const std::uint32_t id = 0xA00 + index;
    if (index < 364) {
      const std::uint32_t first = 0xA00 + 3 * index + 1;
      records.push_back(leveled("LVLI", id, 0x04, 0, {{1, first, 0}, {1, first + 1, 0}, {1, first + 2, 0}}));
    } else {
      records.push_back(leveled("LVLI", id, 0x04, 0, {{1, 0x910, 0}}));
    }
  }
  records.push_back(Rec{"ARMO", 0x910, {{"EDID", zstr("Armor")}, {"BOD2", words({0x8})}}});
  const auto env = make_env({{"Tree.esm", build({}, 0x1, records)}});
  const auto tree_root = fo4::FormKey{fo4::PluginKey::from_filename("Tree.esm"), fo4::LocalFormId{0xA00}};
  EXPECT_EQ(fo4::forms::pick_leveled(env, tree_root, 1, 7).reason, LeveledPickReason::budget_exceeded);
}
TEST(LeveledPickReasons, ForcedUseAllKeepsEveryTier) {
  const auto force_key = [](std::uint32_t local) {
    return fo4::FormKey{fo4::PluginKey::from_filename("Force.esm"), fo4::LocalFormId{local}};
  };
  const auto env = make_env({{"Force.esm", build({}, 0x1, {leveled("LVLI", 0xA80, 0x00, 0, {{1, 0x910, 0}, {5, 0x911, 0}}),
                                     Rec{"ARMO", 0x910, {{"EDID", zstr("Armor")}, {"BOD2", words({0x8})}}},
                                     Rec{"ARMO", 0x911, {{"EDID", zstr("Armor")}, {"BOD2", words({0x8})}}}})}});
  const auto tiered = fo4::forms::pick_leveled(env, force_key(0xA80), 5, 7);
  ASSERT_EQ(tiered.entries.size(), 1u);
  EXPECT_EQ(tiered.entries.front(), force_key(0x911));
  const auto forced = fo4::forms::pick_leveled(env, force_key(0xA80), 5, 7, nullptr, 0x04);
  EXPECT_EQ(forced.entries.size(), 2u);
  EXPECT_EQ(forced.reason, LeveledPickReason::picked);
}
namespace {
constexpr std::uint32_t k_each = 0xB00;
constexpr std::uint32_t k_once = 0xB01;
constexpr std::uint32_t k_each_chance = 0xB02;
fo4::FormKey count_key(std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Count.esm"), fo4::LocalFormId{local}};
}
fo4::env::Environment count_env() {
  return make_env({{"Count.esm", build({}, 0x1, {leveled("LVLI", k_each, 0x03, 0, {{1, 0x910, 0}, {1, 0x911, 0}}),
                           leveled("LVLI", k_once, 0x01, 0, {{1, 0x910, 0}, {1, 0x911, 0}}), leveled("LVLI", k_each_chance, 0x03, 50, {{1, 0x910, 0}}),
                           Rec{"ARMO", 0x910, {{"EDID", zstr("Armor")}, {"BOD2", words({0x8})}}},
                           Rec{"ARMO", 0x911, {{"EDID", zstr("Armor")}, {"BOD2", words({0x8})}}}})}});
}
Rec repeated(std::uint32_t id, std::uint32_t item, std::uint8_t times) {
  Rec rec = leveled("LVLI", id, 0x04, 0, {{1, item, 0}});
  const auto row = rec.subs.back();
  rec.subs[rec.subs.size() - 2].second = {std::byte{times}};
  rec.subs.insert(rec.subs.end(), static_cast<std::size_t>(times) - 1, row);
  return rec;
}
}
TEST(LeveledPickCount, CalculateForEachDrawsCountIndependentRolls) {
  const auto env = count_env();
  const auto pick = fo4::forms::pick_leveled_counted(env, count_key(k_each), 1, 7, 64);
  EXPECT_EQ(pick.entries.size(), 64u);
  EXPECT_EQ(pick.rolls, 64u);
  EXPECT_EQ(pick.multiplier, 1u);
  EXPECT_EQ(pick.reason, LeveledPickReason::picked);
  const std::set<fo4::FormKey> distinct(pick.entries.begin(), pick.entries.end());
  EXPECT_EQ(distinct.size(), 2u) << "64 rolls repeated one draw";
}
TEST(LeveledPickCount, ClearFlagDrawsOnceAndCarriesTheCountAsMultiplier) {
  const auto env = count_env();
  const auto pick = fo4::forms::pick_leveled_counted(env, count_key(k_once), 1, 7, 64);
  EXPECT_EQ(pick.entries.size(), 1u);
  EXPECT_EQ(pick.rolls, 1u);
  EXPECT_EQ(pick.multiplier, 64u);
}
TEST(LeveledPickCount, ForcedCalculateForEachAppliesToAClearList) {
  const auto env = count_env();
  const auto pick = fo4::forms::pick_leveled_counted(env, count_key(k_once), 1, 7, 64, nullptr, 0x02);
  EXPECT_EQ(pick.entries.size(), 64u);
  EXPECT_EQ(pick.rolls, 64u);
  EXPECT_EQ(pick.multiplier, 1u);
}
TEST(LeveledPickCount, CountOneEqualsThePlainPickForEverySeed) {
  const auto env = count_env();
  for (const auto list : {k_each, k_once}) {
    for (std::uint64_t seed = 0; seed < 16; ++seed) {
      const auto plain = fo4::forms::pick_leveled(env, count_key(list), 1, seed);
      const auto counted = fo4::forms::pick_leveled_counted(env, count_key(list), 1, seed, 1);
      EXPECT_EQ(counted.entries, plain.entries) << "list " << list << " seed " << seed;
      EXPECT_EQ(counted.reason, plain.reason);
      EXPECT_EQ(counted.rolls, 1u);
      EXPECT_EQ(counted.multiplier, 1u);
    }
  }
}
TEST(LeveledPickCount, SameSeedRepeatsAndAnotherSeedChangesTheSequence) {
  const auto env = count_env();
  const auto first = fo4::forms::pick_leveled_counted(env, count_key(k_each), 1, 7, 64);
  const auto again = fo4::forms::pick_leveled_counted(env, count_key(k_each), 1, 7, 64);
  const auto other = fo4::forms::pick_leveled_counted(env, count_key(k_each), 1, 8, 64);
  EXPECT_EQ(first.entries, again.entries);
  EXPECT_NE(first.entries, other.entries);
}
TEST(LeveledPickCount, EveryRollRollsTheListChanceNoneApart) {
  const auto env = count_env();
  const auto pick = fo4::forms::pick_leveled_counted(env, count_key(k_each_chance), 1, 7, 64);
  EXPECT_EQ(pick.rolls, 64u);
  EXPECT_GT(pick.entries.size(), 0u);
  EXPECT_LT(pick.entries.size(), 64u);
  EXPECT_EQ(pick.reason, LeveledPickReason::picked);
}
TEST(LeveledPickCount, MissingListReportsItsReasonWithOneRoll) {
  const auto env = count_env();
  const auto pick = fo4::forms::pick_leveled_counted(env, count_key(0xB99), 1, 7, 5);
  EXPECT_TRUE(pick.entries.empty());
  EXPECT_EQ(pick.reason, LeveledPickReason::list_missing);
  EXPECT_EQ(pick.rolls, 1u);
  EXPECT_EQ(pick.multiplier, 5u);
}
TEST(LeveledPickCount, ForcedCalculateForEachOnAnUnresolvedListStillReportsMultiplierOne) {
  const auto env = count_env();
  const auto pick = fo4::forms::pick_leveled_counted(env, count_key(0xB99), 1, 7, 5, nullptr, 0x02);
  EXPECT_TRUE(pick.entries.empty());
  EXPECT_EQ(pick.reason, LeveledPickReason::list_missing);
  EXPECT_EQ(pick.rolls, 5u);
  EXPECT_EQ(pick.multiplier, 1u);
}
TEST(LeveledPickCount, RollSeedsAreDistinctAcrossSeedsAndRollsAndRollZeroIsTheSeed) {
  std::set<std::uint64_t> seen;
  for (std::uint64_t seed = 0; seed < 64; ++seed) {
    EXPECT_EQ(fo4::forms::detail::roll_seed(seed, 0), seed);
    for (std::uint64_t roll = 1; roll < 64; ++roll) {
      EXPECT_TRUE(seen.insert(fo4::forms::detail::roll_seed(seed, roll)).second) << "seed " << seed << " roll " << roll << " repeats an earlier stream";
    }
  }
  EXPECT_EQ(seen.size(), 64u * 63u);
}
TEST(LeveledPickCount, TotalNodeBudgetStopsAnOversizedCountWithBudgetExceeded) {
  std::vector<Rec> records;
  for (std::uint32_t index = 0; index < 121; ++index) {
    const std::uint32_t id = 0xC00 + index;
    const std::uint8_t flags = index == 0 ? 0x06 : 0x04;
    if (index < 40) {
      const std::uint32_t first = 0xC00 + 3 * index + 1;
      records.push_back(leveled("LVLI", id, flags, 0, {{1, first, 0}, {1, first + 1, 0}, {1, first + 2, 0}}));
    } else {
      records.push_back(leveled("LVLI", id, flags, 0, {{1, 0x910, 0}}));
    }
  }
  records.push_back(Rec{"ARMO", 0x910, {{"EDID", zstr("Armor")}, {"BOD2", words({0x8})}}});
  const auto env = make_env({{"Tree.esm", build({}, 0x1, records)}});
  const auto root_key = fo4::FormKey{fo4::PluginKey::from_filename("Tree.esm"), fo4::LocalFormId{0xC00}};
  const auto pick = fo4::forms::pick_leveled_counted(env, root_key, 1, 7, 1000);
  EXPECT_EQ(pick.reason, LeveledPickReason::budget_exceeded);
  EXPECT_EQ(pick.multiplier, 1u);
  EXPECT_FALSE(pick.entries.empty());
  EXPECT_EQ(pick.rolls, 542u);
  EXPECT_GT(pick.entries.size(), 541u * 81u);
  EXPECT_LT(pick.entries.size(), 542u * 81u);
}
TEST(LeveledPickCount, TotalEntryCapStopsAnOversizedCountWithBudgetExceeded) {
  const auto env = make_env( {{"Wide.esm", build({}, 0x1, {leveled("LVLI", 0xD00, 0x06, 0, {{1, 0x910, 0}, {1, 0x910, 0}, {1, 0x910, 0}, {1, 0x910, 0},
                        {1, 0x910, 0}, {1, 0x910, 0}, {1, 0x910, 0}, {1, 0x910, 0}}),
               Rec{"ARMO", 0x910, {{"EDID", zstr("Armor")}, {"BOD2", words({0x8})}}}})}});
  const auto root_key = fo4::FormKey{fo4::PluginKey::from_filename("Wide.esm"), fo4::LocalFormId{0xD00}};
  const auto pick = fo4::forms::pick_leveled_counted(env, root_key, 1, 7, 20000);
  EXPECT_EQ(pick.reason, LeveledPickReason::budget_exceeded);
  EXPECT_EQ(pick.multiplier, 1u);
  EXPECT_EQ(pick.entries.size(), 65536u);
  EXPECT_EQ(pick.rolls, 8192u);
}
namespace {
Rec counted_list(std::uint32_t id, std::uint8_t flags, std::uint8_t max_count,
                 std::initializer_list<std::tuple<std::uint16_t, std::uint32_t, std::uint16_t>> rows) {
  auto rec = leveled("LVLI", id, flags, 0, {});
  std::erase_if(rec.subs, [](const auto& sub) { return sub.first == "LLCT"; });
  rec.subs.push_back({"LLCT", {static_cast<std::byte>(rows.size())}});
  for (auto& sub : rec.subs) {
    if (sub.first == "LVLM") sub.second = {static_cast<std::byte>(max_count)};
  }
  for (const auto& [level, item, count] : rows) {
    fo4::test::ByteWriter row;
    row.u16(level);
    row.u16(0);
    row.u32(item);
    row.u16(count);
    row.u16(0);
    rec.subs.push_back({"LVLO", row.bytes});
  }
  return rec;
}
Rec loot_armor(std::uint32_t id) { return Rec{"ARMO", id, {{"EDID", zstr("Armor")}, {"BOD2", words({0x8})}}}; }
fo4::FormKey loot_key(std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Loot.esm"), fo4::LocalFormId{local}};
}
fo4::env::Environment loot_env(std::vector<Rec> records) {
  records.push_back(loot_armor(0x910));
  records.push_back(loot_armor(0x911));
  records.push_back(loot_armor(0x912));
  return make_env({{"Loot.esm", build({}, 0x1, records)}});
}
}
TEST(LeveledPickCount, ANestedListTakesTheCountOfTheRowThatNamesIt) {
  const auto env = loot_env({counted_list(0xE00, 0x00, 0, {{1, 0x910, 2}}), counted_list(0xE01, 0x00, 0, {{1, 0xE00, 3}}),
                             counted_list(0xE02, 0x02, 0, {{1, 0x910, 2}}), counted_list(0xE03, 0x00, 0, {{1, 0xE02, 3}})});
  const auto once = fo4::forms::pick_leveled_counted(env, loot_key(0xE01), 1, 7, 1);
  EXPECT_EQ(once.counts, std::vector<std::uint16_t>{6});
  const auto each = fo4::forms::pick_leveled_counted(env, loot_key(0xE03), 1, 7, 1);
  EXPECT_EQ(each.counts, (std::vector<std::uint16_t>{2, 2, 2}));
  EXPECT_EQ(each.entries.size(), 3u);
}
TEST(LeveledPickCount, TotalEntryCapStopsNestedRolls) {
  auto wide = counted_list(0xE30, 0x06, 0, {});
  for (auto& sub : wide.subs) {
    if (sub.first == "LLCT") sub.second = {static_cast<std::byte>(128)};
  }
  for (std::uint32_t index = 0; index < 128; ++index) {
    fo4::test::ByteWriter row;
    row.u16(1);
    row.u16(0);
    row.u32(0x910);
    row.u16(1);
    row.u16(0);
    wide.subs.push_back({"LVLO", row.bytes});
  }
  const auto env = loot_env({wide, counted_list(0xE31, 0x00, 0, {{1, 0xE30, 1000}})});
  const auto pick = fo4::forms::pick_leveled_counted(env, loot_key(0xE31), 1, 7, 1);
  EXPECT_EQ(pick.reason, LeveledPickReason::budget_exceeded);
  EXPECT_EQ(pick.entries.size(), 65536u);
  EXPECT_EQ(pick.counts.size(), pick.entries.size());
}
TEST(LeveledPickCount, AFullNestedCapLeavesTheBudgetForTheNextList) {
  const auto env = loot_env({counted_list(0xE40, 0x02, 0, {{1, 0x910, 1}}), counted_list(0xE41, 0x04, 1, {{1, 0xE40, 2000}}),
                             counted_list(0xE42, 0x00, 0, {{1, 0x911, 1}}),
                             counted_list(0xE43, 0x04, 0, {{1, 0xE41, 1}, {1, 0xE42, 1}})});
  const auto pick = fo4::forms::pick_leveled_counted(env, loot_key(0xE43), 1, 7, 1);
  EXPECT_EQ(pick.entries, (std::vector<fo4::FormKey>{loot_key(0x910), loot_key(0x911)}));
  EXPECT_EQ(pick.reason, LeveledPickReason::picked);
}
TEST(LeveledPickCount, ARowWithCountZeroAddsNothing) {
  const auto env = loot_env({counted_list(0xE50, 0x02, 0, {{1, 0x910, 1}}), counted_list(0xE51, 0x00, 0, {{1, 0xE50, 0}}),
                             counted_list(0xE52, 0x04, 0, {{1, 0x911, 0}, {1, 0xE50, 0}, {1, 0x912, 1}})});
  const auto only = fo4::forms::pick_leveled_counted(env, loot_key(0xE51), 1, 7, 1);
  EXPECT_TRUE(only.entries.empty());
  EXPECT_EQ(only.reason, LeveledPickReason::nothing_live);
  const auto rest = fo4::forms::pick_leveled_counted(env, loot_key(0xE52), 1, 7, 1);
  EXPECT_EQ(rest.entries, (std::vector<fo4::FormKey>{loot_key(0x912)}));
  EXPECT_EQ(rest.counts, std::vector<std::uint16_t>{1});
}
TEST(LeveledPickCount, MaxCountKeepsOneFilterPerEntry) {
  const auto env = loot_env({counted_list(0xE12, 0x06, 2, {{1, 0x910, 1}, {1, 0x911, 1}, {1, 0x912, 1}})});
  const auto instanced = fo4::forms::pick_leveled_instances(env, loot_key(0xE12), 1, 7, 3, {});
  EXPECT_EQ(instanced.pick.entries.size(), 6u);
  EXPECT_EQ(instanced.pick.counts.size(), 6u);
  EXPECT_EQ(instanced.filters.size(), 6u);
}
TEST(LeveledPickCount, MaxCountCapsAUseAllList) {
  const auto env = loot_env({counted_list(0xE10, 0x04, 2, {{1, 0x910, 1}, {1, 0x911, 1}, {1, 0x912, 1}})});
  const auto pick = fo4::forms::pick_leveled_counted(env, loot_key(0xE10), 1, 7, 1);
  EXPECT_EQ(pick.entries, (std::vector<fo4::FormKey>{loot_key(0x910), loot_key(0x911)}));
  EXPECT_EQ(pick.counts.size(), 2u);
}
TEST(LeveledPickCount, TheLevelDifferenceSettingLimitsHowFarAllLevelsReachesDown) {
  const auto drawn = [](std::optional<std::uint32_t> difference) {
    std::vector<Rec> records{counted_list(0xE20, 0x01, 0, {{1, 0x910, 1}, {10, 0x911, 1}, {20, 0x912, 1}})};
    if (difference) {
      records.push_back(Rec{"GMST", 0xE21, {{"EDID", zstr("iLevItemLevelDifferenceMax")}, {"DATA", words({*difference})}}});
    }
    const auto env = loot_env(records);
    std::set<fo4::FormKey> seen;
    for (std::uint64_t seed = 0; seed < 64; ++seed) {
      for (const auto& entry : fo4::forms::pick_leveled(env, loot_key(0xE20), 22, seed).entries) seen.insert(entry);
    }
    return seen;
  };
  EXPECT_EQ(drawn(5), (std::set<fo4::FormKey>{loot_key(0x912)}));
  EXPECT_EQ(drawn(15), (std::set<fo4::FormKey>{loot_key(0x911), loot_key(0x912)}));
  EXPECT_EQ(drawn(0).size(), 3u);
  EXPECT_EQ(drawn(std::nullopt).size(), 3u);
}
TEST(LeveledPickCount, TotalEntryCapHoldsWhenTheLastRollWouldPassIt) {
  const auto env = make_env( {{"Three.esm", build({}, 0x1, {leveled("LVLI", 0xD00, 0x06, 0, {{1, 0x910, 0}, {1, 0x910, 0}, {1, 0x910, 0}}),
               Rec{"ARMO", 0x910, {{"EDID", zstr("Armor")}, {"BOD2", words({0x8})}}}})}});
  const auto root_key = fo4::FormKey{fo4::PluginKey::from_filename("Three.esm"), fo4::LocalFormId{0xD00}};
  const auto pick = fo4::forms::pick_leveled_counted(env, root_key, 1, 7, 21846);
  EXPECT_EQ(pick.reason, LeveledPickReason::budget_exceeded);
  EXPECT_EQ(pick.rolls, 21846u);
  EXPECT_EQ(pick.entries.size(), 65536u);
  EXPECT_EQ(pick.counts.size(), 65536u);
}
TEST(LeveledPickCount, SingleDrawHoldsTheEntryCapLikeACountOfOne) {
  const auto env = make_env({{"Deep.esm", build({}, 0x1, {leveled("LVLI", 0xE00, 0x04, 0, {{1, 0xE01, 0}, {1, 0xE01, 0}}),
      repeated(0xE01, 0xE02, 129), repeated(0xE02, 0x910, 255),
      Rec{"ARMO", 0x910, {{"EDID", zstr("Armor")}, {"BOD2", words({0x8})}}}})}});
  const auto root_key = fo4::FormKey{fo4::PluginKey::from_filename("Deep.esm"), fo4::LocalFormId{0xE00}};
  const auto single = fo4::forms::pick_leveled(env, root_key, 1, 7);
  EXPECT_EQ(single.reason, LeveledPickReason::budget_exceeded);
  ASSERT_EQ(single.entries.size(), 65536u);
  EXPECT_EQ(single.entries, fo4::forms::pick_leveled_counted(env, root_key, 1, 7, 1).entries);
}
TEST(LeveledPickReasons, EntryCapAfterAnOverDepthBranchReportsBudgetExceeded) {
  std::vector<Rec> records;
  for (std::uint32_t index = 0; index < 9; ++index) {
    const std::uint32_t next = index + 1 < 9 ? 0xF01 + index : 0x910u;
    records.push_back(leveled("LVLI", 0xF00 + index, 0x01, 0, {{1, next, 0}}));
  }
  records.push_back(leveled("LVLI", 0xF20, 0x04, 0, {{1, 0xF00, 0}, {1, 0xF30, 0}, {1, 0xF30, 0}}));
  records.push_back(repeated(0xF30, 0xF31, 129));
  records.push_back(repeated(0xF31, 0x910, 255));
  records.push_back(Rec{"ARMO", 0x910, {{"EDID", zstr("Armor")}, {"BOD2", words({0x8})}}});
  const auto env = make_env({{"Mixed.esm", build({}, 0x1, records)}});
  const auto root_key = fo4::FormKey{fo4::PluginKey::from_filename("Mixed.esm"), fo4::LocalFormId{0xF20}};
  const auto pick = fo4::forms::pick_leveled(env, root_key, 1, 7);
  EXPECT_EQ(pick.reason, LeveledPickReason::budget_exceeded);
  ASSERT_EQ(pick.entries.size(), 65536u);
}
TEST(LeveledPickReasons, NodeCapAcrossRollsAfterAnOverDepthBranchReportsBudgetExceeded) {
  std::vector<Rec> records;
  for (std::uint32_t index = 0; index < 9; ++index) {
    const std::uint32_t next = index + 1 < 9 ? 0xF01 + index : 0x910u;
    records.push_back(leveled("LVLI", 0xF00 + index, 0x01, 0, {{1, next, 0}}));
  }
  records.push_back(leveled("LVLI", 0xF20, 0x06, 0, {{1, 0xF00, 0}}));
  records.push_back(Rec{"ARMO", 0x910, {{"EDID", zstr("Armor")}, {"BOD2", words({0x8})}}});
  const auto env = make_env({{"Capped.esm", build({}, 0x1, records)}});
  const auto root_key = fo4::FormKey{fo4::PluginKey::from_filename("Capped.esm"), fo4::LocalFormId{0xF20}};
  const auto pick = fo4::forms::pick_leveled_counted(env, root_key, 1, 7, 32767);
  EXPECT_EQ(pick.reason, LeveledPickReason::budget_exceeded);
  EXPECT_TRUE(pick.entries.empty());
}
TEST(LeveledPickReasons, NodeRefusalOnTheLastRollOutranksAnEarlierDepthRefusal) {
  std::vector<Rec> records;
  for (std::uint32_t index = 0; index < 9; ++index) {
    const std::uint32_t next = index + 1 < 9 ? 0xF01 + index : 0x910u;
    records.push_back(leveled("LVLI", 0xF00 + index, 0x01, 0, {{1, next, 0}}));
  }
  records.push_back(leveled("LVLI", 0xF30, 0x01, 0, {{1, 0x910, 0}}));
  records.push_back(leveled("LVLI", 0xF20, 0x06, 0, {{1, 0xF00, 0}, {1, 0xF30, 0}}));
  records.push_back(Rec{"ARMO", 0x910, {{"EDID", zstr("Armor")}, {"BOD2", words({0x8})}}});
  const auto env = make_env({{"Capped.esm", build({}, 0x1, records)}});
  const auto root_key = fo4::FormKey{fo4::PluginKey::from_filename("Capped.esm"), fo4::LocalFormId{0xF20}};
  const auto pick = fo4::forms::pick_leveled_counted(env, root_key, 1, 7, 7282);
  EXPECT_EQ(pick.reason, LeveledPickReason::budget_exceeded);
  EXPECT_EQ(pick.rolls, 7282u);
  EXPECT_EQ(pick.entries.size(), 7281u);
}
TEST(LeveledPickReasons, EntryCapAcrossRollsAfterAnOverDepthBranchReportsBudgetExceeded) {
  std::vector<Rec> records;
  for (std::uint32_t index = 0; index < 9; ++index) {
    const std::uint32_t next = index + 1 < 9 ? 0xF01 + index : 0x910u;
    records.push_back(leveled("LVLI", 0xF00 + index, 0x01, 0, {{1, next, 0}}));
  }
  records.push_back(leveled("LVLI", 0xF20, 0x06, 0, {{1, 0xF00, 0},
      {1, 0x910, 0}, {1, 0x910, 0}, {1, 0x910, 0}, {1, 0x910, 0},
      {1, 0x910, 0}, {1, 0x910, 0}, {1, 0x910, 0}, {1, 0x910, 0},
      {1, 0x910, 0}, {1, 0x910, 0}, {1, 0x910, 0}, {1, 0x910, 0},
      {1, 0x910, 0}, {1, 0x910, 0}, {1, 0x910, 0}, {1, 0x910, 0}}));
  records.push_back(Rec{"ARMO", 0x910, {{"EDID", zstr("Armor")}, {"BOD2", words({0x8})}}});
  const auto env = make_env({{"Capped.esm", build({}, 0x1, records)}});
  const auto root_key = fo4::FormKey{fo4::PluginKey::from_filename("Capped.esm"), fo4::LocalFormId{0xF20}};
  const auto pick = fo4::forms::pick_leveled_counted(env, root_key, 1, 7, 20000);
  EXPECT_EQ(pick.reason, LeveledPickReason::budget_exceeded);
  EXPECT_EQ(pick.rolls, 4096u);
  EXPECT_EQ(pick.entries.size(), 65536u);
}
TEST(ScriptSpawnPlan, NpcBaseGivesItselfAndLeveledBaseIsPicked) {
  const auto env = spawn_env();
  const auto npc = fo4::forms::plan_script_spawn(env, key(0x862), 1, 7, 2);
  ASSERT_EQ(npc.entries.size(), 1u);
  EXPECT_EQ(npc.entries.front(), key(0x862));
  EXPECT_EQ(npc.reason, LeveledPickReason::picked);
  EXPECT_EQ(npc.level_modifier, std::optional<std::int32_t>(2));
  const auto leveled_plan = fo4::forms::plan_script_spawn(env, key(0x870), 1, 7);
  EXPECT_EQ(leveled_plan.base_kind, fo4::forms::SpawnBaseKind::leveled_npc);
  EXPECT_TRUE(leveled_plan.entries.empty());
  EXPECT_EQ(leveled_plan.reason, LeveledPickReason::no_entry_at_level);
  EXPECT_FALSE(leveled_plan.level_modifier.has_value());
}
TEST(ScriptSpawnPlan, OtherBaseIsNotSpawnable) {
  const auto env = spawn_env();
  const auto plan = fo4::forms::plan_script_spawn(env, key(0x910), 1, 7);
  EXPECT_TRUE(plan.entries.empty());
  EXPECT_EQ(plan.reason, LeveledPickReason::not_spawnable);
}
}  // namespace sec_test_spawn_rules

namespace sec_test_placed_variants {
using fo4::test::esm::u32_bytes; using fo4::test::esm::label_of; using fo4::test::esm::ByteWriter;
namespace {
constexpr std::array<std::string_view, 8> kVariants{
    "PARW", "PBAR", "PBEA", "PCON", "PFLA", "PGRE", "PHZD", "PMIS"};
constexpr std::uint32_t kCellLocal = 0x800;
constexpr std::uint32_t kAddnLocal = 0x900;
constexpr std::uint32_t kVariantLocal = 0x810;
constexpr std::uint32_t kReferenceLocal = 0x801;
fo4::FormKey local_key(std::uint32_t id) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Patch.esp"), fo4::LocalFormId{id}};
}
fo4::FormKey master_key(std::uint32_t id) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Fallout4.esm"), fo4::LocalFormId{id}};
}
void write_u32(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t value) {
  fo4::test::ByteWriter data;
  data.u32(value);
  fo4::test::write_subrecord(out, signature, data.bytes);
}
std::uint32_t subrecord_u32(const fo4::Record& record, std::string_view signature) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature != fo4::Signature::from_string(signature)) continue;
    std::uint32_t value = 0;
    std::memcpy(&value, sub.data.data(), sizeof(value));
    return value;
  }
  return 0;
}
void write_placed(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t local, std::uint32_t base) {
  const auto at = fo4::test::begin_record(out, signature, 0, 0x01000000u | local);
  write_u32(out, "NAME", base);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Placed\0", 7});
  fo4::test::ByteWriter transform;
  for (const float value : {1.0f, 2.0f, 3.0f, 0.0f, 0.0f, 0.5f}) transform.f32(value);
  fo4::test::write_subrecord(out, "DATA", transform.bytes);
  fo4::test::ByteWriter enable;
  enable.u32(0);
  enable.u32(0);
  fo4::test::write_subrecord(out, "XESP", enable.bytes);
  fo4::test::ByteWriter owner;
  owner.u32(0x903);
  owner.u32(0);
  owner.u32(0);
  fo4::test::write_subrecord(out, "XOWN", owner.bytes);
  write_u32(out, "XHLT", 100);
  fo4::test::ByteWriter scale;
  scale.f32(2.0f);
  fo4::test::write_subrecord(out, "XSCL", scale.bytes);
  fo4::test::end_record(out, at);
}
void write_addn(fo4::test::ByteWriter& out) {
  const auto at = fo4::test::begin_record(out, "ADDN", 0, 0x01000000u | kAddnLocal);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Addon\0", 6});
  write_u32(out, "DATA", 284);
  write_u32(out, "SNAM", 0x905);
  write_u32(out, "LNAM", 0x906);
  fo4::test::ByteWriter flags;
  flags.u16(10);
  flags.u16(1);
  fo4::test::write_subrecord(out, "DNAM", flags.bytes);
  fo4::test::end_record(out, at);
}
std::vector<std::byte> make_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm"}, 0, 0x900, 1.0f, 0);
  const auto addn_group = fo4::test::begin_group(out, "ADDN", 0);
  write_addn(out);
  fo4::test::end_group(out, addn_group);
  const auto cell_group = fo4::test::begin_group(out, "CELL", 0);
  const auto cell = fo4::test::begin_record(out, "CELL", 0, 0x01000000u | kCellLocal);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Garden\0", 7});
  fo4::test::end_record(out, cell);
  const auto label = label_of(0x01000000u | kCellLocal);
  const auto children = fo4::test::begin_group(out, label, 6);
  const auto persistent = fo4::test::begin_group(out, label, 8);
  write_placed(out, "REFR", kReferenceLocal, 0x900);
  fo4::test::end_group(out, persistent);
  const auto temporary = fo4::test::begin_group(out, label, 9);
  for (std::size_t i = 0; i < kVariants.size(); ++i) { write_placed(out, kVariants[i], kVariantLocal + static_cast<std::uint32_t>(i), 0x900); }
  fo4::test::end_group(out, temporary);
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, cell_group);
  return out.bytes;
}
}  // namespace
TEST(PlacedVariants, CellListingDecodesEveryVariantAsVariant) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto refs = fo4::forms::placed_references_for_cell(plugin, local_key(kCellLocal));
  ASSERT_EQ(refs.size(), 1 + kVariants.size());
  EXPECT_EQ(refs[0].kind, fo4::forms::PlacedReferenceKind::object);
  for (std::size_t i = 0; i < kVariants.size(); ++i) {
    const auto& ref = refs[i + 1];
    EXPECT_EQ(ref.kind, fo4::forms::PlacedReferenceKind::variant) << kVariants[i];
    ASSERT_TRUE(ref.base.has_value()) << kVariants[i];
    EXPECT_EQ(*ref.base, master_key(0x900)) << kVariants[i];
    EXPECT_EQ(ref.transform.x, 1.0f);
    EXPECT_EQ(ref.transform.y, 2.0f);
    EXPECT_EQ(ref.transform.z, 3.0f);
    EXPECT_EQ(ref.transform.rz, 0.5f);
    EXPECT_EQ(ref.scale, 2.0f);
    EXPECT_FALSE(ref.persistent);
  }
}
TEST(PlacedVariants, DecodeSkipsAddonNodeBecauseItIsNotAReference) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto* addn = fo4::find_record(plugin, local_key(kAddnLocal));
  ASSERT_NE(addn, nullptr);
  EXPECT_FALSE(fo4::forms::decode_placed_reference(plugin, *addn).has_value());
}
TEST(PlacedVariants, EveryScalarAndFormLinkRowReadsItsSubrecord) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  std::size_t scalar_rows = 0;
  std::size_t link_rows = 0;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    for (const auto& field : fo4::schema::scalar_fields(record.header.signature)) {
      for (const auto& sub : record.subrecords) {
        if (sub.signature != field.scalar.subrecord) continue;
        const auto bytes = fo4::schema::scalar_field_bytes(sub.data, field.scalar);
        EXPECT_FALSE(bytes.empty()) << field.path;
        static_cast<void>(fo4::schema::decode_scalar(bytes, field.scalar));
        ++scalar_rows;
      }
    }
    for (const auto& field : fo4::schema::formlink_fields(record.header.signature)) {
      for (const auto& sub : record.subrecords) {
        if (sub.signature != field.subrecord) continue;
        EXPECT_GE(sub.data.size(), field.offset + 4) << field.path;
        ++link_rows;
      }
    }
  });
  EXPECT_EQ(scalar_rows, kVariants.size() * 10u + 10u + 3u);
  EXPECT_EQ(link_rows, kVariants.size() * 3u + 3u + 2u);
}
TEST(PlacedVariants, EditsOneScalarAndOneLinkPerRecordAndRoundTrips) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  for (std::size_t i = 0; i < kVariants.size(); ++i) {
    const auto signature = fo4::Signature::from_string(kVariants[i]);
    const auto prefix = std::string(kVariants[i]);
    const auto key = local_key(kVariantLocal + static_cast<std::uint32_t>(i));
    const auto health = fo4::schema::scalar_field_descriptor(signature, prefix + "\\HealthPercent");
    const auto scale = fo4::schema::scalar_field_descriptor(signature, prefix + "\\Scale");
    const auto base = fo4::schema::formlink_field_descriptor(signature, prefix + "\\Base");
    const auto owner = fo4::schema::formlink_field_descriptor(signature, prefix + "\\Owner");
    ASSERT_TRUE(health.has_value() && scale.has_value() && base.has_value() && owner.has_value());
    EXPECT_EQ(fo4::set_record_scalar(plugin, key, *health, 0, "50"), fo4::ScalarMutationStatus::updated);
    EXPECT_EQ(fo4::set_record_scalar(plugin, key, *scale, 0, "3.5"), fo4::ScalarMutationStatus::updated);
    EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *base, 0, master_key(0x901)), fo4::FormLinkFieldMutationStatus::updated);
    EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *owner, 0, master_key(0x902)), fo4::FormLinkFieldMutationStatus::updated);
  }
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  for (std::size_t i = 0; i < kVariants.size(); ++i) {
    const auto* record = fo4::find_record(reread, local_key(kVariantLocal + static_cast<std::uint32_t>(i)));
    ASSERT_NE(record, nullptr) << kVariants[i];
    const auto view = fo4::forms::decode_placed_reference(reread, *record);
    ASSERT_TRUE(view.has_value()) << kVariants[i];
    EXPECT_EQ(view->kind, fo4::forms::PlacedReferenceKind::variant) << kVariants[i];
    ASSERT_TRUE(view->base.has_value()) << kVariants[i];
    EXPECT_EQ(*view->base, master_key(0x901)) << kVariants[i];
    EXPECT_EQ(view->scale, 3.5f) << kVariants[i];
    EXPECT_EQ(subrecord_u32(*record, "XHLT"), 50u) << kVariants[i];
    EXPECT_EQ(subrecord_u32(*record, "XOWN"), 0x902u) << kVariants[i];
  }
}
TEST(PlacedVariants, EditsAddonIndexAndSoundLinkAndRoundTrips) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto addn = fo4::Signature::from_string("ADDN");
  const auto index = fo4::schema::scalar_field_descriptor(addn, "ADDN\\Index");
  const auto sound = fo4::schema::formlink_field_descriptor(addn, "ADDN\\Sound");
  ASSERT_TRUE(index.has_value() && sound.has_value());
  EXPECT_EQ(fo4::set_record_scalar(plugin, local_key(kAddnLocal), *index, 0, "300"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, local_key(kAddnLocal), *sound, 0, master_key(0x907)), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* record = fo4::find_record(reread, local_key(kAddnLocal));
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(subrecord_u32(*record, "DATA"), 300u);
  EXPECT_EQ(subrecord_u32(*record, "SNAM"), 0x907u);
}
namespace typed_placed_projectile {
namespace {
using fo4::FormKey;
using fo4::forms::TypedRecordError;
using fo4::test::expect_same_subrecords;
using fo4::test::typed_key;
using fo4::test::typed_link;
using fo4::test::typed_plugin;
using fo4::test::typed_zstr;
std::vector<std::byte> float_bytes(float value) {
  ByteWriter w;
  w.f32(value);
  return w.bytes;
}
std::vector<std::byte> vec3(float a, float b, float c) {
  ByteWriter w;
  w.f32(a);
  w.f32(b);
  w.f32(c);
  return w.bytes;
}
std::vector<std::byte> placement() {
  ByteWriter w;
  for (const float v : {1.0F, 2.0F, 3.0F, 0.1F, 0.2F, 0.3F}) w.f32(v);
  return w.bytes;
}
std::vector<std::byte> pair32(std::uint32_t a, std::uint32_t b) {
  ByteWriter w;
  w.u32(a);
  w.u32(b);
  return w.bytes;
}
std::vector<std::byte> xesp() {
  ByteWriter w;
  w.u32(0x801);
  w.u8(3);
  w.u8(7);
  w.u8(8);
  w.u8(9);
  return w.bytes;
}
std::vector<std::byte> xown() {
  ByteWriter w;
  w.u32(0x802);
  w.u32(0xAABBCCDD);
  w.u8(1);
  w.u8(4);
  w.u8(5);
  w.u8(6);
  return w.bytes;
}
std::vector<fo4::test::TypedSub> every_field() {
  return {{"EDID", typed_zstr("TestPlaced")}, {"VMAD", {std::byte{6}, std::byte{0}, std::byte{2}, std::byte{0}, std::byte{0}, std::byte{0}}},
          {"NAME", typed_link(0x803)}, {"XEZN", typed_link(0x804)}, {"XHTW", float_bytes(0.5F)}, {"XFVC", float_bytes(1.5F)}, {"XPWR", pair32(0x805, 2)},
          {"XPWR", typed_link(0x806)}, {"XLKR", pair32(0x807, 0x808)}, {"XLKR", pair32(0, 0x809)}, {"XAPD", {std::byte{1}}},
          {"XAPR", [] { ByteWriter w; w.u32(0x80A); w.f32(2.5F); return w.bytes; }()}, {"XASP", typed_link(0x80B)}, {"XATP", {}}, {"XAMC", u32_bytes(12)},
          {"XLKT", {}}, {"XLYR", typed_link(0x80C)}, {"XMSP", typed_link(0x80D)}, {"XRFG", typed_link(0x80E)}, {"XCVR", vec3(1.0F, 2.0F, 3.0F)},
          {"XESP", xesp()}, {"XOWN", xown()}, {"XRNK", u32_bytes(0xFFFFFFFE)}, {"XRGD", [] {
             ByteWriter w;
             for (const std::uint8_t bone : {std::uint8_t{7}, std::uint8_t{8}}) {
               w.u8(bone);
               w.u8(1);
               w.u8(2);
               w.u8(3);
               for (std::size_t i = 0; i < 6; ++i) w.f32(static_cast<float>(bone) + static_cast<float>(i));
             }
             return w.bytes;
           }()}, {"XRGB", vec3(4.0F, 5.0F, 6.0F)}, {"XHLT", u32_bytes(80)}, {"XEMI", typed_link(0x80F)}, {"XMBR", typed_link(0x810)}, {"XIS2", {}},
          {"XLRT", pair32(0x811, 0)}, {"XLRL", typed_link(0x812)}, {"XSCL", float_bytes(1.25F)}, {"XLOD", vec3(7.0F, 8.0F, 9.0F)}, {"DATA", placement()},
          {"MNAM", typed_zstr("note")}};
}
}  // namespace
TEST(PlacedProjectile, DecodesEveryField) {
  const auto plugin = typed_plugin("PGRE", every_field());
  const auto ref = fo4::forms::decode_placed_projectile(plugin, typed_key());
  EXPECT_EQ(ref.editor_id, "TestPlaced");
  EXPECT_EQ(ref.script_data->size(), 6u);
  EXPECT_EQ(ref.projectile, FormKey::parse("000803:Patch.esp"));
  EXPECT_EQ(ref.encounter_zone, FormKey::parse("000804:Patch.esp"));
  EXPECT_EQ(ref.head_tracking_weight, 0.5F);
  EXPECT_EQ(ref.favor_cost, 1.5F);
  ASSERT_EQ(ref.water_effects.size(), 2u);
  EXPECT_EQ(ref.water_effects[0].type, 2u);
  EXPECT_FALSE(ref.water_effects[1].type.has_value());
  ASSERT_EQ(ref.linked_references.size(), 2u);
  EXPECT_EQ(ref.linked_references[0].reference, FormKey::parse("000808:Patch.esp"));
  EXPECT_TRUE(ref.linked_references[1].keyword_or_reference.owner().empty());
  EXPECT_EQ(ref.parent_activate_only, 1u);
  ASSERT_EQ(ref.activate_parents.size(), 1u);
  EXPECT_EQ(ref.activate_parents[0].delay, 2.5F);
  EXPECT_EQ(ref.acoustic_parent, FormKey::parse("00080B:Patch.esp"));
  EXPECT_TRUE(ref.has_activation_point);
  EXPECT_EQ(ref.ammo_count, 12u);
  EXPECT_TRUE(ref.has_linked_ref_transient);
  EXPECT_EQ(ref.layer, FormKey::parse("00080C:Patch.esp"));
  EXPECT_EQ(ref.material_swap, FormKey::parse("00080D:Patch.esp"));
  EXPECT_EQ(ref.reference_group, FormKey::parse("00080E:Patch.esp"));
  EXPECT_EQ((*ref.water_current_zone)[2], 3.0F);
  ASSERT_TRUE(ref.enable_parent.has_value());
  EXPECT_EQ(ref.enable_parent->flags, 3u);
  EXPECT_EQ(ref.enable_parent->reserved[2], 9u);
  ASSERT_TRUE(ref.ownership.has_value());
  EXPECT_EQ(ref.ownership->owner, FormKey::parse("000802:Patch.esp"));
  EXPECT_EQ(ref.ownership->reserved_after_owner, 0xAABBCCDDu);
  EXPECT_EQ(ref.ownership->no_crime, 1u);
  EXPECT_EQ(ref.ownership->reserved_after_no_crime[2], 6u);
  EXPECT_EQ(ref.faction_rank, -2);
  ASSERT_EQ(ref.ragdoll_bones->size(), 2u);
  EXPECT_EQ((*ref.ragdoll_bones)[1].bone_id, 8u);
  EXPECT_EQ((*ref.ragdoll_bones)[1].reserved[2], 3u);
  EXPECT_EQ((*ref.ragdoll_bones)[0].position[2], 9.0F);
  EXPECT_EQ((*ref.ragdoll_bones)[1].rotation[2], 13.0F);
  EXPECT_EQ((*ref.biped_rotation)[0], 4.0F);
  EXPECT_EQ(ref.health_percent, 80u);
  EXPECT_EQ(ref.emittance, FormKey::parse("00080F:Patch.esp"));
  EXPECT_EQ(ref.multibound_reference, FormKey::parse("000810:Patch.esp"));
  EXPECT_TRUE(ref.ignored_by_sandbox);
  ASSERT_EQ(ref.location_ref_types->size(), 2u);
  EXPECT_EQ(ref.location_reference, FormKey::parse("000812:Patch.esp"));
  EXPECT_EQ(ref.scale, 1.25F);
  EXPECT_EQ((*ref.distant_lod)[1], 8.0F);
  EXPECT_EQ(ref.placement->position[2], 3.0F);
  EXPECT_EQ(ref.placement->rotation[0], 0.1F);
  EXPECT_EQ(ref.comments, "note");
}
TEST(PlacedProjectile, EveryShapeReencodesByteForByte) {
  for (const char* signature : {"PARW", "PBAR", "PBEA", "PCON", "PFLA", "PGRE", "PHZD", "PMIS"}) {
    const auto plugin = typed_plugin(signature, every_field());
    expect_same_subrecords(plugin, fo4::forms::encode_placed_projectile( plugin, fo4::forms::decode_placed_projectile(plugin, typed_key())));
  }
}
TEST(PlacedProjectile, KeepsTheStoredFieldOrder) {
  const auto plugin = typed_plugin("PGRE", {{"NAME", typed_link(0x803)}, {"XOWN", xown()}, {"XLYR", typed_link(0x80C)}, {"XESP", xesp()},
                                            {"DATA", placement()}});
  const auto ref = fo4::forms::decode_placed_projectile(plugin, typed_key());
  EXPECT_FALSE(ref.editor_id.has_value());
  ASSERT_EQ(ref.stored_order.size(), 5u);
  EXPECT_EQ(ref.stored_order[1], "XOWN");
  expect_same_subrecords(plugin, fo4::forms::encode_placed_projectile(plugin, ref));
}
TEST(PlacedProjectile, FieldsAddedAfterDecodeFollowXEditOrder) {
  const auto plugin = typed_plugin("PHZD", {{"XLYR", typed_link(0x80C)}, {"NAME", typed_link(0x803)}, {"DATA", placement()}});
  auto ref = fo4::forms::decode_placed_projectile(plugin, typed_key());
  ref.scale = 2.0F;
  ref.editor_id = "Added";
  const auto encoded = fo4::forms::encode_placed_projectile(plugin, ref);
  ASSERT_EQ(encoded.size(), 5u);
  EXPECT_EQ(encoded[0].signature.to_string(), "XLYR");
  EXPECT_EQ(encoded[1].signature.to_string(), "NAME");
  EXPECT_EQ(encoded[2].signature.to_string(), "DATA");
  EXPECT_EQ(encoded[3].signature.to_string(), "EDID");
  EXPECT_EQ(encoded[4].signature.to_string(), "XSCL");
  auto fresh = ref;
  fresh.stored_order.clear();
  const auto canonical = fo4::forms::encode_placed_projectile(plugin, fresh);
  EXPECT_EQ(canonical[0].signature.to_string(), "EDID");
  EXPECT_EQ(canonical[1].signature.to_string(), "NAME");
  EXPECT_EQ(canonical[2].signature.to_string(), "XLYR");
  EXPECT_EQ(canonical[3].signature.to_string(), "XSCL");
  EXPECT_EQ(canonical[4].signature.to_string(), "DATA");
}
TEST(PlacedProjectile, DeletedRecordWithOnlyANameRoundTrips) {
  const auto plugin = typed_plugin("PHZD", {{"NAME", typed_link(0x803)}});
  const auto ref = fo4::forms::decode_placed_projectile(plugin, typed_key());
  EXPECT_FALSE(ref.placement.has_value());
  expect_same_subrecords(plugin, fo4::forms::encode_placed_projectile(plugin, ref));
}
TEST(PlacedProjectile, RefusesMalformedRecords) {
  EXPECT_THROW(fo4::forms::decode_placed_projectile(typed_plugin("REFR", {{"NAME", typed_link(1)}}), typed_key()), TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_placed_projectile( typed_plugin("PGRE", {{"NAME", typed_link(1)}, {"XLYR", typed_link(2)}, {"NAME", typed_link(1)}}),
                   typed_key()), TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_placed_projectile( typed_plugin("PGRE", {{"XLKR", pair32(1, 2)}, {"XLYR", typed_link(2)}, {"XLKR", pair32(1, 2)}}),
                   typed_key()), TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_placed_projectile(typed_plugin("PGRE", {{"DATA", float_bytes(1.0F)}}), typed_key()), TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_placed_projectile(typed_plugin("PGRE", {{"XOWN", typed_link(1)}}), typed_key()), TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_placed_projectile(typed_plugin("PGRE", {{"ZZZZ", typed_link(1)}}), typed_key()), TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_placed_projectile(typed_plugin("PGRE", {{"XATP", typed_link(1)}}), typed_key()), TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_placed_projectile( typed_plugin("PGRE", {{"XRGD", std::vector<std::byte>(27)}}), typed_key()), TypedRecordError);
}
}  // namespace typed_placed_projectile
}  // namespace sec_test_placed_variants
