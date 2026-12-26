#include "esm_test_helpers.hpp"
#include "fo4/c_api_env.h"
#include "fo4/c_api_npc_visual.h"
#include "fo4/environment/environment.hpp"
#include "fo4/forms/npc_visual.hpp"
#include "npc_visual_fixture.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <tuple>

namespace sec_test_npc_visual_leveled {
using namespace npc_visual_fixture;
TEST(NpcVisualDecode, LeveledTemplateBecomesOneStubAndOwnFieldsAreUsed) {
  const auto env = base_env();
  const auto visual = decode(env, 0x862);
  const std::vector<std::string> stubs{"leveled list 000870:Base.esm has no entry at level 1"};
  EXPECT_EQ(visual.stubs, stubs);
  EXPECT_FALSE(visual.female);
  ASSERT_TRUE(visual.race.has_value());
  EXPECT_EQ(*visual.race, key(k_human));
  ASSERT_FALSE(visual.parts.empty());
  EXPECT_EQ(visual.parts.front().mesh_entry, std::string(k_facegen_dir) + "00000862.nif");
}
TEST(NpcVisualDecode, LeveledTemplateFollowsTheEntryForTheSpawnLevel) {
  const auto env = base_env();
  const auto visual = decode(env, 0x877, 5, 0x5EED);
  EXPECT_TRUE(visual.stubs.empty());
  ASSERT_TRUE(visual.skin_tint.has_value());
  EXPECT_EQ(*visual.skin_tint, (std::array<float, 4>{0.25f, 0.0f, 0.0f, 1.0f}));
  ASSERT_FALSE(visual.parts.empty());
  EXPECT_EQ(visual.parts.front().mesh_entry, std::string(k_facegen_dir) + "00000875.nif");
  for (std::uint64_t seed = 0; seed < 64; ++seed) {
    const auto picked = fo4::forms::pick_leveled_entry(env, key(k_lvln_template), 5, seed);
    ASSERT_TRUE(picked.has_value());
    EXPECT_EQ(*picked, key(k_npc_low)) << "seed " << seed << " drew the level 20 entry at level 5";
  }
}
TEST(NpcVisualDecode, LeveledTemplateWithoutAllLevelsUsesTheHighestTier) {
  const auto env = base_env();
  const auto visual = decode(env, 0x87C, 25, 0x5EED);
  EXPECT_TRUE(visual.stubs.empty());
  ASSERT_TRUE(visual.skin_tint.has_value());
  EXPECT_EQ(*visual.skin_tint, (std::array<float, 4>{0.75f, 0.0f, 0.0f, 1.0f}));
  ASSERT_FALSE(visual.parts.empty());
  EXPECT_EQ(visual.parts.front().mesh_entry, std::string(k_facegen_dir) + "00000876.nif");
}
TEST(NpcVisualDecode, LeveledOutfitItemBecomesItsArmor) {
  const auto env = base_env();
  const auto visual = decode(env, 0x878, 5, 0x5EED);
  EXPECT_TRUE(visual.stubs.empty());
  const auto picked = std::any_of(visual.parts.begin(), visual.parts.end(), [](const auto& item) {
    return item.source == NpcVisualSource::outfit && item.mesh_entry == "meshes/armor/raider/raidermale.nif";
  });
  EXPECT_TRUE(picked);
}
TEST(NpcVisualDecode, LeveledListChanceNoneYieldsNothing) {
  const auto env = base_env();
  const auto visual = decode(env, 0x879, 20, 0x5EED);
  const std::vector<std::string> stubs{"note: leveled list 000839:Base.esm rolled its chance none"};
  EXPECT_EQ(visual.stubs, stubs);
  const auto outfit = std::any_of(visual.parts.begin(), visual.parts.end(), [](const auto& item) {
    return item.source == NpcVisualSource::outfit;
  });
  EXPECT_FALSE(outfit);
}
TEST(NpcVisualDecode, NestedLeveledListStopsAtDepthEight) {
  const auto env = base_env();
  std::vector<std::string> stubs;
  const auto picked = fo4::forms::pick_leveled_entry(env, key(k_lvln_self), 20, 0x5EED, &stubs);
  EXPECT_FALSE(picked.has_value());
  ASSERT_EQ(stubs.size(), 1u);
  EXPECT_NE(stubs.front().find("nests deeper than 8"), std::string::npos);
}
TEST(NpcVisualDecode, LeveledPickIsStableForTheSameSeed) {
  const auto env = base_env();
  const auto first = fo4::forms::pick_leveled_entry(env, key(k_lvln_template), 25, 0x1234);
  const auto again = fo4::forms::pick_leveled_entry(env, key(k_lvln_template), 25, 0x1234);
  ASSERT_TRUE(first.has_value());
  EXPECT_EQ(first, again);
  EXPECT_TRUE(*first == key(k_npc_low) || *first == key(k_npc_high));
}
TEST(NpcVisualDecode, LeveledPickUsesEverySeedBit) {
  const auto env = base_env();
  for (const int shift : {8, 32}) {
    std::set<std::uint32_t> picks;
    for (std::uint64_t index = 0; index < 64; ++index) {
      const auto picked = fo4::forms::pick_leveled_entry(env, key(k_lvln_template), 25, index << shift);
      ASSERT_TRUE(picked.has_value()) << "shift " << shift << " index " << index;
      picks.insert(picked->local().value());
    }
    EXPECT_EQ(picks.size(), 2u) << "seeds with shift " << shift << " only reach one entry";
  }
}
TEST(NpcVisualDecode, SeedDependentIsSetOnlyWhenTheSeedCanChangeTheVisual) {
  const auto env = base_env();
  EXPECT_FALSE(decode(env, 0x877, 5, 0).seed_dependent);
  EXPECT_TRUE(decode(env, 0x877, 25, 0).seed_dependent);
  EXPECT_FALSE(decode(env, 0x87C, 25, 0).seed_dependent);
  EXPECT_FALSE(decode(env, k_npc_all, 1, 0).seed_dependent);
  EXPECT_TRUE(decode(env, k_npc_all, 5, 0).seed_dependent);
}
void expect_same_visual(const NpcVisual& actual, const NpcVisual& expected, const std::string& label) {
  EXPECT_EQ(actual.npc, expected.npc) << label;
  EXPECT_EQ(actual.race, expected.race) << label;
  EXPECT_EQ(actual.race_editor_id, expected.race_editor_id) << label;
  EXPECT_EQ(actual.female, expected.female) << label;
  EXPECT_EQ(actual.skin_tint, expected.skin_tint) << label;
  EXPECT_EQ(actual.skeleton_hkx_entry, expected.skeleton_hkx_entry) << label;
  EXPECT_EQ(actual.parts, expected.parts) << label;
  EXPECT_EQ(actual.idle_clip_entry, expected.idle_clip_entry) << label;
  EXPECT_EQ(actual.stubs, expected.stubs) << label;
  EXPECT_EQ(actual.seed_dependent, expected.seed_dependent) << label;
}
TEST(NpcVisualDecode, SeedIndependentNpcsDecodeIdenticallyAcrossSeedsAndLevels) {
  const auto env = base_env();
  const std::vector<std::uint32_t> corpus{0x850, 0x877, 0x878, 0x879, 0x87C, k_npc_all, 0x8E6, k_npc_nested_none, k_npc_lvlg, k_npc_low, k_npc_high,
                                          k_npc_wrong_outfit, k_npc_robot, k_npc_robot_combos, k_npc_robot_template, k_npc_robot_own, k_npc_robot_inherit,
                                          k_npc_chain_a, k_npc_inventory_obts};
  std::size_t checked = 0;
  for (const std::uint16_t level : {std::uint16_t{1}, std::uint16_t{5}, std::uint16_t{25}}) {
    for (const std::uint32_t local : corpus) {
      const auto baseline = decode(env, local, level, 0);
      if (baseline.seed_dependent) continue;
      ++checked;
      for (std::uint64_t seed = 1; seed < 64; ++seed) {
        expect_same_visual(decode(env, local, level, seed), baseline, "npc " + std::to_string(local) + " level " + std::to_string(level) +
                               " seed " + std::to_string(seed));
      }
    }
  }
  EXPECT_GE(checked, 10u);
}
TEST(NpcVisualDecode, SeedDependentIsSetByAChanceNoneOnTheListEvenWithOneEntry) {
  const auto env = base_env();
  EXPECT_TRUE(decode(env, 0x8E6, 1, 0).seed_dependent);
}
TEST(NpcVisualDecode, SeedDependentIsSetByAGlobalChanceNoneEvenWhenTheStoredValueIsZero) {
  const auto env = base_env();
  EXPECT_TRUE(decode(env, k_npc_lvlg, 1, 0).seed_dependent);
}
TEST(NpcVisualDecode, SeedDependentIsSetByAChanceNoneOneListDownTheChain) {
  const auto env = base_env();
  EXPECT_TRUE(decode(env, k_npc_nested_none, 1, 0).seed_dependent);
}
TEST(NpcVisualDecode, LeveledTierFilterRunsBeforeEachEntryChanceNone) {
  const auto env = base_env();
  std::vector<std::string> stubs;
  const auto picked = fo4::forms::pick_leveled_entry(env, key(k_lvln_top_rolled), 25, 0x5EED, &stubs);
  EXPECT_FALSE(picked.has_value());
  ASSERT_FALSE(stubs.empty());
  EXPECT_EQ(stubs.front(), "note: leveled list 0008C2:Base.esm rolled the chance none of its picked entry at level 25");
}
TEST(NpcVisualDecode, LeveledPickDoesNotFallBackToAnotherRowWhenThePickedOneRollsNone) {
  const auto env = base_env();
  std::size_t drawn = 0;
  for (std::uint64_t seed = 0; seed < 256; ++seed) { if (fo4::forms::pick_leveled_entry(env, key(k_lvln_twin_rows), 5, seed)) ++drawn; }
  EXPECT_GT(drawn, 96u);
  EXPECT_LT(drawn, 160u) << "rolling every row before the pick draws from two 50 percent rows about three times in four";
}
TEST(NpcVisualDecode, LeveledUseAllStillPicksOneActorTemplate) {
  const auto env = base_env();
  const auto picked = fo4::forms::pick_leveled_entries(env, key(k_lvln_use_all), 5, 0x5EED);
  ASSERT_EQ(picked.size(), 1u);
  EXPECT_TRUE(picked.front() == key(k_npc_low) || picked.front() == key(k_npc_high));
}
TEST(NpcVisualDecode, LeveledNpcListWithUseAllIsStillNarrowedToItsTopTier) {
  const auto env = base_env();
  for (std::uint64_t seed = 0; seed < 64; ++seed) {
    const auto picked = fo4::forms::pick_leveled_entries(env, key(k_lvln_use_all_tiers), 25, seed);
    ASSERT_EQ(picked.size(), 1u);
    EXPECT_EQ(picked.front(), key(k_npc_high)) << "seed " << seed;
  }
}
TEST(NpcVisualDecode, LeveledEntryThatIsNotALiveRecordBecomesAStub) {
  const auto env = base_env();
  std::vector<std::string> stubs;
  const auto picked = fo4::forms::pick_leveled_entry(env, key(k_lvli_missing), 5, 0x5EED, &stubs);
  EXPECT_FALSE(picked.has_value());
  ASSERT_FALSE(stubs.empty());
  EXPECT_EQ(stubs.front(), "leveled list 0008C4:Base.esm picks 0008CF:Base.esm which is not a live record");
}
TEST(NpcVisualDecode, LeveledItemThatPicksAWrongTypeIsReportedByTheOutfit) {
  const auto env = base_env();
  const auto visual = decode(env, k_npc_wrong_outfit, 5, 0x5EED);
  const auto wrong = std::find_if(visual.stubs.begin(), visual.stubs.end(), [](const auto& stub) {
    return stub.find("which is a RACE record; not resolved") != std::string::npos;
  });
  EXPECT_NE(wrong, visual.stubs.end());
  const auto outfit = std::any_of(visual.parts.begin(), visual.parts.end(), [](const auto& item) {
    return item.source == NpcVisualSource::outfit;
  });
  EXPECT_FALSE(outfit) << "a wrong-type pick must not become an outfit part";
}
TEST(NpcVisualDecode, LeveledUseGlobalReportsAnApproximation) {
  const auto env = base_env();
  std::vector<std::string> stubs;
  const auto picked = fo4::forms::pick_leveled_entry(env, key(k_lvlg), 5, 0x5EED, &stubs);
  ASSERT_TRUE(picked.has_value());
  const auto unresolved = std::find_if(stubs.begin(), stubs.end(), [](const auto& stub) {
    return stub.rfind("leveled list 0008CA:Base.esm reads its chance none from global", 0) == 0;
  });
  EXPECT_NE(unresolved, stubs.end()) << "the stored chance can differ from the runtime global";
}
TEST(NpcVisualDecode, LeveledListCycleStopsAtDepthEight) {
  const auto env = base_env();
  std::vector<std::string> stubs;
  const auto picked = fo4::forms::pick_leveled_entry(env, key(k_lvln_cycle_a), 5, 0x5EED, &stubs);
  EXPECT_FALSE(picked.has_value());
  const auto depth = std::find_if(stubs.begin(), stubs.end(), [](const auto& stub) {
    return stub.find("nests deeper than 8") != std::string::npos;
  });
  EXPECT_NE(depth, stubs.end());
}
TEST(NpcVisualDecode, LeveledNestingAllowsEightListsAndStopsAtNine) {
  const auto eight = chain_env(8);
  std::vector<std::string> stubs8;
  const auto ok = fo4::forms::pick_leveled_entry(eight, chain_key(0x900), 5, 0x5EED, &stubs8);
  ASSERT_TRUE(ok.has_value()) << "eight nested lists must still reach their item";
  EXPECT_EQ(ok->local().value(), 0x910u);
  EXPECT_TRUE(stubs8.empty());
  const auto nine = chain_env(9);
  std::vector<std::string> stubs9;
  const auto stopped = fo4::forms::pick_leveled_entry(nine, chain_key(0x900), 5, 0x5EED, &stubs9);
  EXPECT_FALSE(stopped.has_value());
  const auto depth = std::find_if(stubs9.begin(), stubs9.end(), [](const auto& stub) {
    return stub.find("nests deeper than 8") != std::string::npos;
  });
  EXPECT_NE(depth, stubs9.end());
}
TEST(NpcVisualDecode, LevelZeroFindsNoEntryAndLevel65535TakesTheTopTier) {
  const auto env = base_env();
  std::vector<std::string> zero_stubs;
  EXPECT_FALSE( fo4::forms::pick_leveled_entry(env, key(k_lvln_template), 0, 0x5EED, &zero_stubs));
  ASSERT_FALSE(zero_stubs.empty());
  EXPECT_EQ(zero_stubs.front(), "note: leveled list 000871:Base.esm has no entry at level 0; the lowest entry is at level 1");
  const auto picked = fo4::forms::pick_leveled_entry(env, key(k_lvln_tier), 65535, 0x5EED);
  ASSERT_TRUE(picked.has_value());
  EXPECT_EQ(*picked, key(k_npc_high));
}
TEST(NpcVisualDecode, LeveledUseAllNodeBudgetStopsARunawayList) {
  const auto env = base_env();
  std::vector<std::string> stubs;
  const auto picked = fo4::forms::pick_leveled_entries(env, key(k_lvli_self_all), 5, 0x5EED, &stubs);
  EXPECT_TRUE(picked.empty());
  const auto budget = std::find_if(stubs.begin(), stubs.end(), [](const auto& stub) {
    return stub.find("1024-node budget") != std::string::npos;
  });
  EXPECT_NE(budget, stubs.end()) << "the node budget must stop the runaway list";
}
TEST(NpcVisualDecode, LeveledOutfitListWithUseAllContributesEveryEntry) {
  const auto env = base_env();
  const auto picked = fo4::forms::pick_leveled_entries(env, key(k_lvli_all), 10, 0x5EED);
  ASSERT_EQ(picked.size(), 2u);
  EXPECT_EQ(picked[0], key(k_raider_armor));
  EXPECT_EQ(picked[1], key(k_gloves_armor));
  const auto below = fo4::forms::pick_leveled_entries(env, key(k_lvli_all), 3, 0x5EED);
  ASSERT_EQ(below.size(), 1u) << "Use all must not hand over an entry above the spawn level";
  EXPECT_EQ(below.front(), key(k_raider_armor));
  const auto visual = decode(env, k_npc_all, 10, 0x5EED);
  EXPECT_TRUE(visual.stubs.empty());
  const auto outfit_parts = std::count_if(visual.parts.begin(), visual.parts.end(), [](const auto& item) {
                                            return item.source == NpcVisualSource::outfit;
                                          });
  EXPECT_EQ(outfit_parts, 2);
}
}  // namespace sec_test_npc_visual_leveled

namespace sec_test_npc_face_tint_rows {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter;
namespace {
constexpr auto k_npc = fo4::Signature::from_string("NPC_");
struct RowExpectation {
  std::string path;
  std::size_t offset;
  fo4::schema::ScalarStorage storage;
  std::size_t minimum_payload_size;
};
const std::array k_face_morph_rows{
    RowExpectation{"NPC_\\FaceMorphPositionX", 0, fo4::schema::ScalarStorage::f32, 28},
    RowExpectation{"NPC_\\FaceMorphPositionY", 4, fo4::schema::ScalarStorage::f32, 28},
    RowExpectation{"NPC_\\FaceMorphPositionZ", 8, fo4::schema::ScalarStorage::f32, 28},
    RowExpectation{"NPC_\\FaceMorphRotationX", 12, fo4::schema::ScalarStorage::f32, 28},
    RowExpectation{"NPC_\\FaceMorphRotationY", 16, fo4::schema::ScalarStorage::f32, 28},
    RowExpectation{"NPC_\\FaceMorphRotationZ", 20, fo4::schema::ScalarStorage::f32, 28},
    RowExpectation{"NPC_\\FaceMorphScale", 24, fo4::schema::ScalarStorage::f32, 28}, };
const std::array k_tint_rows{
    RowExpectation{"NPC_\\TintLayerValue", 0, fo4::schema::ScalarStorage::u8, 1},
    RowExpectation{"NPC_\\TintLayerColorRed", 1, fo4::schema::ScalarStorage::u8, 5},
    RowExpectation{"NPC_\\TintLayerColorGreen", 2, fo4::schema::ScalarStorage::u8, 5},
    RowExpectation{"NPC_\\TintLayerColorBlue", 3, fo4::schema::ScalarStorage::u8, 5},
    RowExpectation{"NPC_\\TintLayerTemplateColorIndex", 5, fo4::schema::ScalarStorage::i16, 7}, };
fo4::FormKey npc_key() { return fo4::FormKey::parse("000800:Patch.esp"); }
fo4::schema::ScalarFieldDescriptor scalar(std::string_view path) { return fo4::schema::scalar_field_descriptor(path).value(); }
std::uint32_t read_u32(const Bytes& data, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) { value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[offset + i])) << (8 * i); }
  return value;
}
Bytes fmrs() {
  ByteWriter out;
  out.f32(1.25f);
  out.f32(-2.5f);
  out.f32(3.75f);
  out.f32(0.5f);
  out.f32(1.0f);
  out.f32(-0.25f);
  out.f32(2.0f);
  for (int i = 0; i < 8; ++i) out.u8(0xAB);
  return out.bytes;
}
Bytes tend7() {
  ByteWriter out;
  out.u8(42);
  out.u8(10);
  out.u8(20);
  out.u8(30);
  out.u8(0);
  out.u16(0xFFFD);
  return out.bytes;
}
std::vector<std::byte> make_plugin(const std::vector<Bytes>& fmris, const std::vector<Bytes>& fmrses,
                                   const std::vector<Bytes>& tetis, const std::vector<Bytes>& tends) {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x911, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, "NPC_", 0);
  const auto record = fo4::test::begin_record(out, "NPC_", 0, 0x000800);
  for (const auto& instance : fmris) fo4::test::write_subrecord(out, "FMRI", instance);
  for (const auto& instance : fmrses) fo4::test::write_subrecord(out, "FMRS", instance);
  for (const auto& instance : tetis) fo4::test::write_subrecord(out, "TETI", instance);
  for (const auto& instance : tends) fo4::test::write_subrecord(out, "TEND", instance);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
Bytes subrecord_payload(const fo4::Plugin& plugin, std::string_view signature, std::size_t index) {
  const auto* record = fo4::find_record(plugin, npc_key());
  if (record == nullptr) return {};
  const auto wanted = fo4::Signature::from_string(signature);
  std::size_t seen = 0;
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature != wanted) continue;
    if (seen == index) return subrecord.data;
    ++seen;
  }
  return {};
}
std::string read_member(const fo4::Plugin& plugin, std::string_view path, std::size_t index) {
  const auto field = scalar(path);
  const auto* record = fo4::find_record(plugin, npc_key());
  if (record == nullptr) return "absent";
  const auto resolved = fo4::schema::resolve_field_slots( *record, fo4::schema::scalar_field_shape(field.scalar), field.scalar.address);
  if (index >= resolved.slots.size() || !resolved.slots[index].valid) return "absent";
  const auto slot = resolved.slots[index];
  return fo4::schema::decode_scalar( fo4::schema::scalar_slot_bytes(record->subrecords[slot.subrecord].data, slot, field.scalar), field.scalar);
}
}  // namespace
TEST(NpcFaceTintRows, RowsDeclareEveryFaceMorphAndTintMember) {
  const auto index = scalar("NPC_\\FaceMorphIndex");
  EXPECT_EQ(index.record, k_npc);
  EXPECT_EQ(index.scalar.subrecord, fo4::Signature::from_string("FMRI"));
  EXPECT_EQ(index.scalar.storage, fo4::schema::ScalarStorage::u32);
  EXPECT_FALSE(index.scalar.embedded);
  EXPECT_TRUE(index.scalar.address.repeated);
  EXPECT_FALSE(index.can_insert);
  for (const auto& expected : k_face_morph_rows) {
    const auto field = scalar(expected.path);
    EXPECT_EQ(field.record, k_npc) << expected.path;
    EXPECT_EQ(field.scalar.subrecord, fo4::Signature::from_string("FMRS")) << expected.path;
    EXPECT_EQ(field.scalar.offset, expected.offset) << expected.path;
    EXPECT_EQ(field.scalar.storage, expected.storage) << expected.path;
    EXPECT_EQ(field.scalar.payload_size, 0u) << expected.path;
    EXPECT_EQ(field.scalar.minimum_payload_size, expected.minimum_payload_size) << expected.path;
    EXPECT_TRUE(field.scalar.embedded) << expected.path;
    EXPECT_TRUE(field.scalar.address.repeated) << expected.path;
    EXPECT_FALSE(field.can_insert) << expected.path;
  }
  const auto data_type = scalar("NPC_\\TintLayerDataType");
  EXPECT_EQ(data_type.scalar.subrecord, fo4::Signature::from_string("TETI"));
  EXPECT_EQ(data_type.scalar.payload_size, 4u);
  EXPECT_TRUE(data_type.scalar.address.repeated);
  const auto layer_index = scalar("NPC_\\TintLayerIndex");
  EXPECT_EQ(layer_index.scalar.subrecord, fo4::Signature::from_string("TETI"));
  EXPECT_EQ(layer_index.scalar.offset, 2u);
  EXPECT_EQ(layer_index.scalar.payload_size, 4u);
  EXPECT_TRUE(layer_index.scalar.address.repeated);
  for (const auto& expected : k_tint_rows) {
    const auto field = scalar(expected.path);
    EXPECT_EQ(field.record, k_npc) << expected.path;
    EXPECT_EQ(field.scalar.subrecord, fo4::Signature::from_string("TEND")) << expected.path;
    EXPECT_EQ(field.scalar.offset, expected.offset) << expected.path;
    EXPECT_EQ(field.scalar.storage, expected.storage) << expected.path;
    EXPECT_EQ(field.scalar.minimum_payload_size, expected.minimum_payload_size) << expected.path;
    EXPECT_EQ(field.scalar.payload_size, 0u) << expected.path;
    EXPECT_TRUE(field.scalar.address.repeated) << expected.path;
  }
}
TEST(NpcFaceTintRows, FaceMorphsReadAndWriteAtTheirOwnOffsets) {
  ByteWriter fmri;
  fmri.u32(0x0000020F);
  ByteWriter teti;
  teti.u16(2);
  teti.u16(0x0014);
  auto plugin = fo4::read_plugin( make_plugin({fmri.bytes}, {fmrs()}, {teti.bytes}, {tend7()}), "Patch.esp");
  EXPECT_EQ(read_member(plugin, "NPC_\\FaceMorphIndex", 0), "527");
  EXPECT_EQ(read_member(plugin, "NPC_\\FaceMorphPositionX", 0), "1.25");
  EXPECT_EQ(read_member(plugin, "NPC_\\FaceMorphPositionY", 0), "-2.5");
  EXPECT_EQ(read_member(plugin, "NPC_\\FaceMorphRotationZ", 0), "-0.25");
  EXPECT_EQ(read_member(plugin, "NPC_\\FaceMorphScale", 0), "2");
  EXPECT_EQ(read_member(plugin, "NPC_\\TintLayerDataType", 0), "2");
  EXPECT_EQ(read_member(plugin, "NPC_\\TintLayerIndex", 0), "20");
  EXPECT_EQ(read_member(plugin, "NPC_\\TintLayerValue", 0), "42");
  EXPECT_EQ(read_member(plugin, "NPC_\\TintLayerColorRed", 0), "10");
  EXPECT_EQ(read_member(plugin, "NPC_\\TintLayerTemplateColorIndex", 0), "-3");
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\FaceMorphPositionY"), 0, "-4.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\TintLayerValue"), 0, "7"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\TintLayerColorBlue"), 0, "255"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\FaceMorphIndex"), 0, "16"), fo4::ScalarMutationStatus::updated);
  const auto after = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(read_member(after, "NPC_\\FaceMorphPositionY", 0), "-4.5");
  EXPECT_EQ(read_member(after, "NPC_\\TintLayerValue", 0), "7");
  EXPECT_EQ(read_member(after, "NPC_\\TintLayerColorBlue", 0), "255");
  EXPECT_EQ(read_member(after, "NPC_\\FaceMorphIndex", 0), "16");
  EXPECT_EQ(read_member(after, "NPC_\\FaceMorphPositionX", 0), "1.25");
  EXPECT_EQ(read_member(after, "NPC_\\TintLayerColorGreen", 0), "20");
  EXPECT_EQ(read_member(after, "NPC_\\TintLayerTemplateColorIndex", 0), "-3");
  const auto payload = subrecord_payload(after, "FMRS", 0);
  ASSERT_EQ(payload.size(), 36u);
  EXPECT_EQ(read_u32(payload, 0), 0x3FA00000u);
  EXPECT_EQ(read_u32(payload, 4), 0xC0900000u);
  EXPECT_EQ(read_u32(payload, 24), 0x40000000u);
  EXPECT_EQ(read_u32(payload, 28), 0xABABABABu);
  const auto tint = subrecord_payload(after, "TEND", 0);
  ASSERT_EQ(tint.size(), 7u);
  EXPECT_EQ(std::to_integer<std::uint8_t>(tint[0]), 7u);
  EXPECT_EQ(std::to_integer<std::uint8_t>(tint[3]), 255u);
  EXPECT_EQ(std::to_integer<std::uint8_t>(tint[4]), 0u);
}
TEST(NpcFaceTintRows, ShortTendExposesOnlyTheValue) {
  auto plugin = fo4::read_plugin(make_plugin({}, {}, {}, {Bytes{std::byte{9}}}), "Patch.esp");
  EXPECT_EQ(read_member(plugin, "NPC_\\TintLayerValue", 0), "9");
  EXPECT_EQ(read_member(plugin, "NPC_\\TintLayerColorRed", 0), "absent");
  EXPECT_EQ(read_member(plugin, "NPC_\\TintLayerColorBlue", 0), "absent");
  EXPECT_EQ(read_member(plugin, "NPC_\\TintLayerTemplateColorIndex", 0), "absent");
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\TintLayerValue"), 0, "3"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\TintLayerColorRed"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\TintLayerTemplateColorIndex"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto after = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto tint = subrecord_payload(after, "TEND", 0);
  ASSERT_EQ(tint.size(), 1u);
  EXPECT_EQ(std::to_integer<std::uint8_t>(tint[0]), 3u);
}
TEST(NpcFaceTintRows, ShortOrMissingPayloadsHideEveryMember) {
  auto plugin = fo4::read_plugin(make_plugin({}, {}, {Bytes(2, std::byte{0})}, {}), "Patch.esp");
  EXPECT_EQ(read_member(plugin, "NPC_\\FaceMorphPositionX", 0), "absent");
  EXPECT_EQ(read_member(plugin, "NPC_\\FaceMorphScale", 0), "absent");
  EXPECT_EQ(read_member(plugin, "NPC_\\TintLayerIndex", 0), "absent");
  EXPECT_EQ(read_member(plugin, "NPC_\\TintLayerValue", 0), "absent");
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\FaceMorphScale"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\TintLayerDataType"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto after = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_payload(after, "TETI", 0), Bytes(2, std::byte{0}));
  EXPECT_EQ(subrecord_payload(after, "FMRS", 0), Bytes{});
}
TEST(NpcFaceTintRows, FaceMorphPayloadsBelowTheMinimumHideEveryMember) {
  auto plugin = fo4::read_plugin(make_plugin({}, {Bytes(27, std::byte{0})}, {}, {}), "Patch.esp");
  EXPECT_EQ(read_member(plugin, "NPC_\\FaceMorphPositionX", 0), "absent");
  EXPECT_EQ(read_member(plugin, "NPC_\\FaceMorphScale", 0), "absent");
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\FaceMorphScale"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  auto sized = fo4::read_plugin(make_plugin({}, {Bytes(28, std::byte{0})}, {}, {}), "Patch.esp");
  EXPECT_EQ(read_member(sized, "NPC_\\FaceMorphPositionX", 0), "0");
  EXPECT_EQ(read_member(sized, "NPC_\\FaceMorphScale", 0), "0");
  EXPECT_EQ(fo4::set_record_scalar(sized, npc_key(), scalar("NPC_\\FaceMorphScale"), 0, "3"), fo4::ScalarMutationStatus::updated);
  const auto after = fo4::read_plugin(fo4::write_plugin(sized), "Patch.esp");
  EXPECT_EQ(read_member(after, "NPC_\\FaceMorphScale", 0), "3");
  EXPECT_EQ(subrecord_payload(after, "FMRS", 0).size(), 28u);
}
TEST(NpcFaceTintRows, SecondInstanceIsAddressedByIndexAndUnknownIndexIsRefused) {
  ByteWriter first;
  first.u32(1);
  ByteWriter second;
  second.u32(2);
  ByteWriter teti_first;
  teti_first.u16(1);
  teti_first.u16(3);
  ByteWriter teti_second;
  teti_second.u16(2);
  teti_second.u16(4);
  auto plugin = fo4::read_plugin( make_plugin({first.bytes, second.bytes}, {fmrs(), fmrs()}, {teti_first.bytes, teti_second.bytes}, {tend7(), tend7()}),
      "Patch.esp");
  EXPECT_EQ(read_member(plugin, "NPC_\\FaceMorphIndex", 1), "2");
  EXPECT_EQ(read_member(plugin, "NPC_\\TintLayerColorRed", 8), "absent");
  EXPECT_EQ(read_member(plugin, "NPC_\\TintLayerIndex", 1), "4");
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\FaceMorphScale"), 1, "0.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\FaceMorphScale"), 2, "0.5"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto after = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_payload(after, "FMRS", 0), fmrs());
  const auto second_payload = subrecord_payload(after, "FMRS", 1);
  ASSERT_EQ(second_payload.size(), 36u);
  EXPECT_EQ(read_u32(second_payload, 24), 0x3F000000u);
  EXPECT_EQ(read_u32(second_payload, 0), 0x3FA00000u);
  EXPECT_EQ(read_u32(second_payload, 28), 0xABABABABu);
}
TEST(NpcFaceTintRows, OutOfRangeValuesAreRefused) {
  ByteWriter teti;
  teti.u16(0);
  teti.u16(0);
  auto plugin = fo4::read_plugin(make_plugin({}, {}, {teti.bytes}, {tend7()}), "Patch.esp");
  EXPECT_THROW(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\TintLayerDataType"), 0, "3"), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\TintLayerValue"), 0, "-1"), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\TintLayerColorRed"), 0, "256"), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\TintLayerTemplateColorIndex"), 0, "32768"), fo4::schema::ScalarError);
  EXPECT_EQ(subrecord_payload(plugin, "TETI", 0), teti.bytes);
  EXPECT_EQ(subrecord_payload(plugin, "TEND", 0), tend7());
}
}  // namespace sec_test_npc_face_tint_rows
