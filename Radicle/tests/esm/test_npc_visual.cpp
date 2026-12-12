#include "fo4/c_api_env.h"
#include "fo4/c_api_nif_mesh.h"
#include "fo4/c_api_npc_visual.h"
#include "fo4/environment/environment.hpp"
#include "fo4/forms/npc_visual.hpp"
#include "fo4/nif/tri_file.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "npc_visual_fixture.hpp"

using namespace npc_visual_fixture;

TEST(NpcVisualDecode, HumanFemaleGetsFaceGenUncoveredSkinAndOutfit) {
  const auto env = base_env();
  const auto visual = decode(env, 0x850);
  EXPECT_EQ(visual.npc, key(0x850));
  ASSERT_TRUE(visual.race.has_value());
  EXPECT_EQ(*visual.race, key(k_human));
  EXPECT_EQ(visual.race_editor_id, std::optional<std::string>("HumanRaceT"));
  EXPECT_TRUE(visual.female);
  ASSERT_TRUE(visual.skin_tint.has_value());
  EXPECT_EQ(*visual.skin_tint, (std::array<float, 4>{0.1f, 0.2f, 0.3f, 1.0f}));
  EXPECT_EQ(visual.skeleton_hkx_entry, std::optional<std::string>(std::string(k_human_skeleton)));
  EXPECT_EQ(visual.idle_clip_entry, std::optional<std::string>(std::string(k_human_idle)));
  const std::vector<NpcVisualPart> expected{
      part(std::string(k_facegen_dir) + "00000850.nif", 0, NpcVisualSource::facegen),
      part("meshes/actors/character/characterassets/femalehands.nif", 0x30, NpcVisualSource::skin),
      part("meshes/armor/raider/raiderfemale.nif", 0x8, NpcVisualSource::outfit),
  };
  EXPECT_EQ(visual.parts, expected);
  EXPECT_TRUE(visual.stubs.empty());
}

TEST(NpcVisualDecode, AddonForAnotherRaceIsDroppedAndAdditionalRacesMatch) {
  const auto env = base_env();
  const auto male = decode(env, 0x851);
  const std::vector<NpcVisualPart> expected_male{
      part(std::string(k_facegen_dir) + "00000851.nif", 0, NpcVisualSource::facegen),
      part("meshes/actors/character/characterassets/malebody.nif", 0x8, NpcVisualSource::skin),
      part("meshes/actors/character/characterassets/malehands.nif", 0x30, NpcVisualSource::skin),
  };
  EXPECT_EQ(male.parts, expected_male);
  EXPECT_FALSE(male.female);
  EXPECT_FALSE(male.skin_tint.has_value());
  EXPECT_TRUE(male.stubs.empty());

  const auto extra = decode(env, 0x893);
  ASSERT_FALSE(extra.parts.empty());
  EXPECT_EQ(extra.parts.back(), part("meshes/armor/extra.nif", 0x40, NpcVisualSource::outfit));
}

TEST(NpcVisualDecode, GhoulWearsAnAddonForItsRacesArmorRace) {
  const auto env = armor_race_env();
  const auto ghoul = decode(env, k_npc_ghoul_suit);
  const std::vector<NpcVisualPart> expected{
      part(std::string(k_facegen_dir) + "000008F5.nif", 0, NpcVisualSource::facegen),
      part("meshes/armor/suit/suitm.nif", 0x8, NpcVisualSource::outfit),
      part("meshes/armor/suit/glovesm.nif", 0x30, NpcVisualSource::outfit),
  };
  EXPECT_EQ(ghoul.parts, expected);
  EXPECT_TRUE(ghoul.stubs.empty());
}

TEST(NpcVisualDecode, HumanKeepsTheSameSuit) {
  const auto env = armor_race_env();
  const auto human = decode(env, k_npc_human_suit);
  const std::vector<NpcVisualPart> expected{
      part(std::string(k_facegen_dir) + "000008F6.nif", 0, NpcVisualSource::facegen),
      part("meshes/armor/suit/suitm.nif", 0x8, NpcVisualSource::outfit),
      part("meshes/armor/suit/glovesm.nif", 0x30, NpcVisualSource::outfit),
  };
  EXPECT_EQ(human.parts, expected);
}

TEST(NpcVisualDecode, GhoulOnlyAddonStillWorksForAGhoulAndIsNotWornByAHuman) {
  const auto env = armor_race_env();
  const auto ghoul = decode(env, k_npc_ghoul_own);
  const std::vector<NpcVisualPart> expected_ghoul{
      part(std::string(k_facegen_dir) + "000008FA.nif", 0, NpcVisualSource::facegen),
      part("meshes/armor/ghoul/body.nif", 0x8, NpcVisualSource::outfit),
  };
  EXPECT_EQ(ghoul.parts, expected_ghoul);

  const auto human = decode(env, k_npc_human_ghoul_own);
  const std::vector<NpcVisualPart> expected_human{
      part(std::string(k_facegen_dir) + "000008FB.nif", 0, NpcVisualSource::facegen),
      part("meshes/actors/character/characterassets/malebody.nif", 0x8, NpcVisualSource::skin),
      part("meshes/actors/character/characterassets/malehands.nif", 0x30, NpcVisualSource::skin),
  };
  EXPECT_EQ(human.parts, expected_human);
}

TEST(NpcVisualDecode, OutfitThatSuppliesNoAddonDoesNotRemoveTheSkinBody) {
  const auto env = armor_race_env();
  const auto human = decode(env, k_npc_human_unmatched);
  const std::vector<NpcVisualPart> expected{
      part(std::string(k_facegen_dir) + "000008FE.nif", 0, NpcVisualSource::facegen),
      part("meshes/actors/character/characterassets/malebody.nif", 0x8, NpcVisualSource::skin),
      part("meshes/actors/character/characterassets/malehands.nif", 0x30, NpcVisualSource::skin),
  };
  EXPECT_EQ(human.parts, expected);
}

TEST(NpcVisualDecode, ArmorRaceCycleStopsAndStillMatches) {
  const auto env = armor_race_env();
  const auto cycle = decode(env, k_npc_race_cycle);
  const std::vector<NpcVisualPart> expected{
      part("meshes/armor/cycle/body.nif", 0x8, NpcVisualSource::outfit),
  };
  EXPECT_EQ(cycle.parts, expected);
  EXPECT_TRUE(cycle.stubs.empty());
}

TEST(NpcVisualDecode, MatchedAddonWithoutAModelStillBlocksTheSkinSlot) {
  const auto env = armor_race_env();
  const auto human = decode(env, k_npc_blocker);
  const std::vector<NpcVisualPart> expected{
      part(std::string(k_facegen_dir) + "000009B3.nif", 0, NpcVisualSource::facegen),
      part("meshes/actors/character/characterassets/malehands.nif", 0x30, NpcVisualSource::skin),
  };
  EXPECT_EQ(human.parts, expected);
  const std::vector<std::string> stubs{"armor addon 0009B1:Base.esm has no male model"};
  EXPECT_EQ(human.stubs, stubs);
}

TEST(NpcVisualDecode, SharedSlotKeepsTheAddonMatchingEarliestInTheChain) {
  const auto env = armor_race_env();
  const auto ghoul = decode(env, k_npc_mixed_ghoul);
  const std::vector<NpcVisualPart> expected_ghoul{
      part(std::string(k_facegen_dir) + "000009B8.nif", 0, NpcVisualSource::facegen),
      part("meshes/armor/mixed/ghoul.nif", 0x8, NpcVisualSource::outfit),
  };
  EXPECT_EQ(ghoul.parts, expected_ghoul);

  const auto human = decode(env, k_npc_mixed_human);
  const std::vector<NpcVisualPart> expected_human{
      part(std::string(k_facegen_dir) + "000009B9.nif", 0, NpcVisualSource::facegen),
      part("meshes/actors/character/characterassets/malehands.nif", 0x30, NpcVisualSource::skin),
      part("meshes/armor/mixed/human.nif", 0x8, NpcVisualSource::outfit),
  };
  EXPECT_EQ(human.parts, expected_human);
}

TEST(NpcVisualDecode, ArmorRaceChainStopsAfterEightHops) {
  const auto env = armor_race_env();
  const auto visual = decode(env, k_npc_hops);
  const std::vector<NpcVisualPart> expected{
      part("meshes/armor/hop/eight.nif", 0x8, NpcVisualSource::outfit),
  };
  EXPECT_EQ(visual.parts, expected);
  EXPECT_TRUE(visual.stubs.empty());
}

TEST(NpcVisualDecode, ArmorRaceWithTheWrongSizeIsOneStubAndTheOwnRaceStillMatches) {
  const auto env = armor_race_env();
  const auto visual = decode(env, k_npc_bad_rnam);
  EXPECT_TRUE(visual.parts.empty());
  const std::vector<std::string> stubs{"RACE 0009E0:Base.esm RNAM must be 4 bytes"};
  EXPECT_EQ(visual.stubs, stubs);
}

TEST(NpcVisualDecode, SelfReferencingArmorRaceMatchesOnceWithoutStubs) {
  const auto env = armor_race_env();
  const auto visual = decode(env, k_npc_self_rnam);
  const std::vector<NpcVisualPart> expected{
      part("meshes/armor/self/body.nif", 0x8, NpcVisualSource::outfit),
  };
  EXPECT_EQ(visual.parts, expected);
  EXPECT_TRUE(visual.stubs.empty());
}

TEST(NpcVisualDecode, ArmorRaceThatIsNotALiveRaceIsNotFollowed) {
  const auto env = armor_race_env();
  const auto visual = decode(env, k_npc_dead_rnam);
  EXPECT_TRUE(visual.parts.empty());
  EXPECT_TRUE(visual.stubs.empty());
}

TEST(NpcVisualDecode, FemaleFallsBackToTheMaleModelAndUnusableItemsBecomeStubs) {
  const auto env = base_env();
  const auto female = decode(env, 0x852);
  const std::vector<NpcVisualPart> expected{
      part(std::string(k_facegen_dir) + "00000852.nif", 0, NpcVisualSource::facegen),
      part("meshes/actors/character/characterassets/femalebody.nif", 0x8, NpcVisualSource::skin),
      part("meshes/armor/raider/glovesmale.nif", 0x30, NpcVisualSource::outfit),
  };
  EXPECT_EQ(female.parts, expected);
  const std::vector<std::string> stubs{
      "armor addon 000835:Base.esm has no female model",
      "leveled list 000837:Base.esm has no entry at level 1",
  };
  EXPECT_EQ(female.stubs, stubs);
}

TEST(NpcVisualDecode, TemplateTraitsAndInventoryAreFollowedIndependently) {
  const auto env = base_env();
  const auto child = decode(env, 0x861);
  ASSERT_TRUE(child.race.has_value());
  EXPECT_EQ(*child.race, key(k_human));
  EXPECT_FALSE(child.female);
  ASSERT_TRUE(child.skin_tint.has_value());
  EXPECT_EQ(*child.skin_tint, (std::array<float, 4>{0.5f, 0.25f, 0.125f, 1.0f}));
  const std::vector<NpcVisualPart> expected{
      part(std::string(k_facegen_dir) + "00000860.nif", 0, NpcVisualSource::facegen),
      part("meshes/actors/character/characterassets/malehands.nif", 0x30, NpcVisualSource::skin),
      part("meshes/armor/raider/raidermale.nif", 0x8, NpcVisualSource::outfit),
  };
  EXPECT_EQ(child.parts, expected);
  EXPECT_TRUE(child.stubs.empty());

  const auto traits_only = decode(env, 0x864);
  EXPECT_FALSE(traits_only.female);
  const std::vector<NpcVisualPart> expected_traits_only{
      part(std::string(k_facegen_dir) + "00000860.nif", 0, NpcVisualSource::facegen),
      part("meshes/actors/character/characterassets/malebody.nif", 0x8, NpcVisualSource::skin),
      part("meshes/armor/raider/glovesmale.nif", 0x30, NpcVisualSource::outfit),
  };
  EXPECT_EQ(traits_only.parts, expected_traits_only);
}

TEST(NpcVisualDecode, TptaTraitsEntryOverridesTheDefaultTemplate) {
  const auto env = base_env();
  const auto visual = decode(env, 0x863);
  EXPECT_TRUE(visual.female);
  ASSERT_TRUE(visual.skin_tint.has_value());
  EXPECT_EQ(*visual.skin_tint, (std::array<float, 4>{1.0f, 0.0f, 0.0f, 1.0f}));
  ASSERT_FALSE(visual.parts.empty());
  EXPECT_EQ(visual.parts.front().mesh_entry, std::string(k_facegen_dir) + "00000865.nif");
}

TEST(NpcVisualDecode, ObjectTemplateGivesRobotPartsAndNestedModsAreFollowed) {
  const auto env = base_env();
  const auto visual = decode(env, k_npc_robot);
  ASSERT_TRUE(visual.skeleton_hkx_entry.has_value());
  EXPECT_EQ(*visual.skeleton_hkx_entry, std::string(k_robot_skeleton));
  EXPECT_EQ(visual.idle_clip_entry,
            std::optional<std::string>("meshes/actors/robot/animations/idle.hkx"));
  ASSERT_EQ(visual.parts.size(), 2u);
  EXPECT_EQ(visual.parts[0],
            part("meshes/actors/robot/parts/torsohandy.nif", 0, NpcVisualSource::object_template));
  EXPECT_EQ(visual.parts[1],
            part("meshes/actors/robot/parts/armhandy.nif", 0, NpcVisualSource::object_template));
  for (const auto& stub : visual.stubs) {
    EXPECT_EQ(stub.find("object template"), std::string::npos) << stub;
  }
}

TEST(NpcVisualDecode, MissingObjectTemplateItemBecomesAStub) {
  const auto env = base_env();
  const auto visual = decode(env, k_npc_robot_bad);
  EXPECT_TRUE(visual.parts.empty());
  EXPECT_NE(std::find(visual.stubs.begin(), visual.stubs.end(),
                      "object template item 0008BF:Base.esm not found"),
            visual.stubs.end());
}

TEST(NpcVisualDecode, ObjectTemplatePrefersTheNpcsOwnBeforeItsTemplates) {
  const auto env = base_env();
  const auto own = decode(env, k_npc_robot_own);
  const std::vector<NpcVisualPart> own_expected{
      part("meshes/actors/robot/parts/headhandy.nif", 0, NpcVisualSource::object_template),
  };
  EXPECT_EQ(own.parts, own_expected);

  const auto inherited = decode(env, k_npc_robot_inherit);
  const std::vector<NpcVisualPart> inherited_expected{
      part("meshes/actors/robot/parts/torsohandy.nif", 0, NpcVisualSource::object_template),
  };
  EXPECT_EQ(inherited.parts, inherited_expected);
}

TEST(NpcVisualDecode, ObjectTemplateOnAMidChainTemplateIsUsed) {
  const auto env = base_env();
  const auto visual = decode(env, k_npc_chain_a);
  const std::vector<NpcVisualPart> expected{
      part("meshes/actors/robot/parts/headhandy.nif", 0, NpcVisualSource::object_template),
  };
  EXPECT_EQ(visual.parts, expected)
      << "stopping at the terminal template loses the mid-chain OBTS";
}

TEST(NpcVisualDecode, ObjectTemplateOnTheInventoryTemplateIsUsed) {
  const auto env = base_env();
  const auto visual = decode(env, k_npc_inventory_obts);
  const std::vector<NpcVisualPart> expected{
      part("meshes/actors/robot/parts/torsohandy.nif", 0, NpcVisualSource::object_template),
  };
  EXPECT_EQ(visual.parts, expected);
}

TEST(NpcVisualDecode, TruncatedObjectTemplateBecomesAStub) {
  const auto env = base_env();
  const auto visual = decode(env, k_npc_truncated);
  EXPECT_TRUE(visual.parts.empty());
  const auto bad = std::find_if(visual.stubs.begin(), visual.stubs.end(), [](const auto& stub) {
    return stub.find("did not decode") != std::string::npos;
  });
  EXPECT_NE(bad, visual.stubs.end()) << "a miscounted OBTS must not throw or decode silently";
}

TEST(NpcVisualDecode, OmodCycleKeepsBothMeshesOnce) {
  const auto env = base_env();
  const auto visual = decode(env, k_npc_omod_cycle);
  ASSERT_EQ(visual.parts.size(), 2u);
  EXPECT_EQ(visual.parts[0].mesh_entry, "meshes/actors/robot/parts/cyclea.nif");
  EXPECT_EQ(visual.parts[1].mesh_entry, "meshes/actors/robot/parts/cycleb.nif");
  const auto deep = std::find_if(visual.stubs.begin(), visual.stubs.end(), [](const auto& stub) {
    return stub.find("nests deeper than 8") != std::string::npos;
  });
  EXPECT_EQ(deep, visual.stubs.end()) << "the seen guard must stop the cycle before the depth cap";
}

TEST(NpcVisualDecode, OmodNestingStopsAfterEightLevels) {
  const auto eight = omod_chain_env(8);
  const auto eight_visual = decode_in(eight, "Chain.esp", 0x95F);
  EXPECT_EQ(eight_visual.parts.size(), 8u) << "eight nested OMODs must all contribute";
  const auto eight_deep = std::find_if(eight_visual.stubs.begin(), eight_visual.stubs.end(),
                                       [](const auto& stub) {
                                         return stub.find("nests deeper than 8") != std::string::npos;
                                       });
  EXPECT_EQ(eight_deep, eight_visual.stubs.end());

  const auto nine = omod_chain_env(9);
  const auto nine_visual = decode_in(nine, "Chain.esp", 0x95F);
  EXPECT_EQ(nine_visual.parts.size(), 8u);
  const auto nine_deep = std::find_if(nine_visual.stubs.begin(), nine_visual.stubs.end(),
                                      [](const auto& stub) {
                                        return stub.find("nests deeper than 8") != std::string::npos;
                                      });
  EXPECT_NE(nine_deep, nine_visual.stubs.end());
}

TEST(NpcVisualDecode, NonOmodIncludeIsReported) {
  const auto env = base_env();
  const auto visual = decode(env, k_npc_non_omod);
  EXPECT_TRUE(visual.parts.empty());
  const auto wrong = std::find_if(visual.stubs.begin(), visual.stubs.end(), [](const auto& stub) {
    return stub.find("is a ARMO record; not resolved") != std::string::npos;
  });
  EXPECT_NE(wrong, visual.stubs.end());
}

TEST(NpcVisualDecode, ObjectTemplateIsNotUsedWhenTheNpcAlreadyHasASkin) {
  const auto env = base_env();
  const auto visual = decode(env, k_npc_robot_dressed);
  const auto template_parts = std::count_if(visual.parts.begin(), visual.parts.end(),
                                           [](const auto& item) {
                                             return item.source == NpcVisualSource::object_template;
                                           });
  EXPECT_EQ(template_parts, 0) << "a skinned robot would draw the template mesh twice";
  const auto note = std::find_if(visual.stubs.begin(), visual.stubs.end(), [](const auto& stub) {
    return stub.find("not used: the NPC already has") != std::string::npos;
  });
  EXPECT_NE(note, visual.stubs.end());
}

TEST(NpcVisualDecode, ObjectTemplateIsNotUsedWhenTheNpcHasOnlyASkinOrAnOutfit) {
  const auto env = base_env();
  for (const auto id : {k_npc_human_obts, k_npc_robot_skin, k_npc_robot_outfit, k_npc_face_only}) {
    const auto visual = decode(env, id);
    const auto template_parts = std::count_if(visual.parts.begin(), visual.parts.end(),
                                             [](const auto& item) {
                                               return item.source ==
                                                      NpcVisualSource::object_template;
                                             });
    EXPECT_EQ(template_parts, 0) << "NPC " << id << " drew a template part";
    const auto note = std::find_if(visual.stubs.begin(), visual.stubs.end(), [](const auto& stub) {
      return stub.starts_with("note: object template on ");
    });
    EXPECT_NE(note, visual.stubs.end()) << "NPC " << id << " lost its skip note";
  }
}

TEST(NpcVisualDecode, ObjectTemplateBadMasterIndexInAnOmodIsReported) {
  const auto env = base_env();
  const auto visual = decode(env, k_npc_omod_bad_include);
  ASSERT_EQ(visual.parts.size(), 1u);
  EXPECT_EQ(visual.parts.front().mesh_entry, "meshes/actors/robot/parts/badinclude.nif");
  const auto bad = std::find_if(visual.stubs.begin(), visual.stubs.end(), [](const auto& stub) {
    return stub.find("has a bad form ID") != std::string::npos;
  });
  EXPECT_NE(bad, visual.stubs.end()) << "a bad master index must not fail the whole decode";
}

TEST(NpcVisualDecode, BadFormIdInAnObjectTemplateBecomesAStub) {
  const auto env = base_env();
  const auto visual = decode(env, k_npc_robot_badform);
  EXPECT_TRUE(visual.parts.empty());
  const auto bad = std::find_if(visual.stubs.begin(), visual.stubs.end(), [](const auto& stub) {
    return stub.find("has a bad form ID") != std::string::npos;
  });
  EXPECT_NE(bad, visual.stubs.end());
}

TEST(NpcVisualDecode, ObjectTemplatePrefersTheDefaultParentlessCombination) {
  const auto env = base_env();
  const auto visual = decode(env, k_npc_robot_combos);
  const std::vector<NpcVisualPart> expected{
      part("meshes/actors/robot/parts/headhandy.nif", 0, NpcVisualSource::object_template),
  };
  EXPECT_EQ(visual.parts, expected);
}

TEST(NpcVisualDecode, ObjectTemplateWithKeywordsAndPropertiesStillDecodes) {
  const auto env = base_env();
  const auto visual = decode(env, k_npc_robot_rich);
  const std::vector<NpcVisualPart> expected{
      part("meshes/actors/robot/parts/headhandy.nif", 0, NpcVisualSource::object_template),
  };
  EXPECT_EQ(visual.parts, expected);
  EXPECT_TRUE(visual.stubs.empty());
}

TEST(NpcVisualDecode, TemplateCycleStopsAtDepthEight) {
  const auto env = base_env();
  const auto visual = decode(env, 0x866);
  ASSERT_FALSE(visual.stubs.empty());
  EXPECT_NE(visual.stubs.front().find("deeper than 8"), std::string::npos);
  EXPECT_EQ(visual.stubs.size(), 1u);
}

TEST(NpcVisualDecode, NonFaceGenRaceUsesItsOwnSkeletonSkinAndDeduplicates) {
  const auto env = base_env();
  const auto male = decode(env, 0x886);
  EXPECT_EQ(male.skeleton_hkx_entry, std::optional<std::string>("meshes/actors/robot/characterassets/skeleton.hkx"));
  EXPECT_EQ(male.idle_clip_entry,
            std::optional<std::string>("meshes/actors/robot/animations/idle.hkx"));
  EXPECT_TRUE(male.stubs.empty());
  const std::vector<NpcVisualPart> expected{
      part("meshes/actors/robot/body.nif", 0x8, NpcVisualSource::skin),
      part("meshes/actors/robot/head.nif", 0x4, NpcVisualSource::skin),
  };
  EXPECT_EQ(male.parts, expected);

  const auto female = decode(env, 0x887);
  EXPECT_EQ(female.skeleton_hkx_entry,
            std::optional<std::string>("meshes/actors/createabot/characterassets/skeleton.hkx"));
  EXPECT_EQ(female.parts, expected);
  EXPECT_FALSE(female.idle_clip_entry) << "only the shared robot skeleton has a mapped idle";
  const auto no_idle = std::find_if(female.stubs.begin(), female.stubs.end(),
                                    [](const auto& stub) {
                                      return stub.find("no idle mapped") != std::string::npos;
                                    });
  EXPECT_NE(no_idle, female.stubs.end());
}

TEST(NpcVisualDecode, FaceGenUsesTheOriginalPluginAndTheWinningRecordSuppliesTheFields) {
  const auto patch = build({"Base.esm"}, 0x0,
                           {npc({.id = 0x850, .flags = 0, .outfit = k_outfit_raider})});
  const auto env = make_env({{"Base.esm", build({}, 0x1, base_records())}, {"Patch.esp", patch}});
  const auto visual = decode(env, 0x850);
  EXPECT_EQ(visual.npc, key(0x850));
  EXPECT_FALSE(visual.female);
  ASSERT_FALSE(visual.parts.empty());
  EXPECT_EQ(visual.parts.front().mesh_entry, std::string(k_facegen_dir) + "00000850.nif");
  EXPECT_FALSE(visual.skin_tint.has_value());
}

TEST(NpcVisualDecode, NonNpcRecordIsRejected) {
  const auto env = base_env();
  const auto* race_ref = env.winner(key(k_human));
  ASSERT_NE(race_ref, nullptr);
  EXPECT_THROW(fo4::forms::decode_npc_visual(env, *race_ref), NpcVisualError);
}

TEST(NpcVisualDecode, EntriesAreLowercaseSlashedAndPrefixedOnce) {
  EXPECT_EQ(fo4::forms::npc_visual_mesh_entry("Actors\\Character\\CharacterAssets\\MaleBody.nif"),
            "meshes/actors/character/characterassets/malebody.nif");
  EXPECT_EQ(fo4::forms::npc_visual_mesh_entry("Meshes\\Armor\\Extra.NIF"), "meshes/armor/extra.nif");
  EXPECT_EQ(fo4::forms::npc_visual_mesh_entry("/meshes/Armor/Extra.nif"), "meshes/armor/extra.nif");
  EXPECT_EQ(fo4::forms::npc_visual_hkx_entry("Actors\\Character\\CharacterAssets\\skeleton.nif"),
            "meshes/actors/character/characterassets/skeleton.hkx");
  EXPECT_EQ(fo4::forms::npc_visual_hkx_entry("Actors\\Supermutant\\CharacterAssets\\skeleton.nif"),
            "meshes/actors/supermutant/characterassets/skeleton.hkx");
  EXPECT_EQ(fo4::forms::npc_visual_hkx_entry("Actors\\Odd.Dir\\skeleton"), "meshes/actors/odd.dir/skeleton.hkx");
}

using EnvPtr = std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)>;
using VisualPtr = std::unique_ptr<radicle_npc_visual, decltype(&radicle_npc_visual_free)>;

class NpcVisualCApi : public ::testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() /
            ("radicle_npc_visual_" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
    path_ = (root_ / "Base.esm").string();
    const auto bytes = build({}, 0x1, base_records());
    std::ofstream stream(path_, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.close();
    const char* paths[] = {path_.c_str()};
    radicle_env* env = nullptr;
    ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK);
    env_.reset(env);
  }

  void TearDown() override {
    env_.reset();
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }

  const radicle_record* winner(std::uint32_t local) {
    const radicle_record* record = nullptr;
    EXPECT_EQ(radicle_env_winner(env_.get(), radicle_form_key{"Base.esm", local}, &record), RADICLE_STATUS_OK);
    return record;
  }

  std::filesystem::path root_;
  std::string path_;
  EnvPtr env_{nullptr, radicle_env_destroy};
};

TEST_F(NpcVisualCApi, DecodeReportsThePlanAndFreeReleasesIt) {
  radicle_npc_visual* raw = nullptr;
  ASSERT_EQ(radicle_npc_visual_decode_ex(env_.get(), winner(0x850), nullptr, &raw), RADICLE_STATUS_OK);
  const VisualPtr view(raw, radicle_npc_visual_free);
  EXPECT_STREQ(view->npc.plugin, "Base.esm");
  EXPECT_EQ(view->npc.local_id, 0x850u);
  EXPECT_EQ(view->has_race, 1);
  EXPECT_STREQ(view->race.plugin, "Base.esm");
  EXPECT_EQ(view->race.local_id, k_human);
  EXPECT_STREQ(view->race_editor_id, "HumanRaceT");
  EXPECT_EQ(view->female, 1);
  EXPECT_EQ(view->has_skin_tint, 1);
  EXPECT_FLOAT_EQ(view->skin_tint[0], 0.1f);
  EXPECT_FLOAT_EQ(view->skin_tint[3], 1.0f);
  EXPECT_STREQ(view->skeleton_hkx_entry, k_human_skeleton.data());
  EXPECT_STREQ(view->idle_clip_entry, k_human_idle.data());
  ASSERT_EQ(view->part_count, 3u);
  ASSERT_NE(view->parts, nullptr);
  EXPECT_EQ(view->parts[0].source, 0);
  EXPECT_EQ(view->parts[0].biped_slots, 0u);
  EXPECT_STREQ(view->parts[0].mesh_entry,
               (std::string(k_facegen_dir) + "00000850.nif").c_str());
  EXPECT_EQ(view->parts[1].source, 1);
  EXPECT_EQ(view->parts[1].biped_slots, 0x30u);
  EXPECT_STREQ(view->parts[1].mesh_entry, "meshes/actors/character/characterassets/femalehands.nif");
  EXPECT_EQ(view->parts[2].source, 2);
  EXPECT_EQ(view->parts[2].biped_slots, 0x8u);
  EXPECT_EQ(view->stub_count, 0u);
  EXPECT_EQ(view->stubs, nullptr);
}

TEST_F(NpcVisualCApi, StubsAndAbsentFieldsAreReported) {
  radicle_npc_visual* raw = nullptr;
  ASSERT_EQ(radicle_npc_visual_decode_ex(env_.get(), winner(0x887), nullptr, &raw), RADICLE_STATUS_OK);
  const VisualPtr view(raw, radicle_npc_visual_free);
  EXPECT_EQ(view->has_skin_tint, 0);
  EXPECT_EQ(view->idle_clip_entry, nullptr);
  ASSERT_EQ(view->stub_count, 1u);
  ASSERT_NE(view->stubs, nullptr);
  EXPECT_EQ(std::string(view->stubs[0]).rfind("no idle mapped for race ", 0), 0u);
  ASSERT_EQ(view->part_count, 2u);
}

TEST_F(NpcVisualCApi, OptionsCarryTheLevelAndSeed) {
  radicle_npc_visual_options options{};
  options.has_level = 1;
  options.level = 25;
  options.seed = 0x5EED;
  radicle_npc_visual* raw = nullptr;
  ASSERT_EQ(radicle_npc_visual_decode_ex(env_.get(), winner(0x87C), &options, &raw),
            RADICLE_STATUS_OK);
  const VisualPtr view(raw, radicle_npc_visual_free);
  EXPECT_EQ(view->has_skin_tint, 1);
  EXPECT_FLOAT_EQ(view->skin_tint[0], 0.75f);

  radicle_npc_visual* defaults = nullptr;
  ASSERT_EQ(radicle_npc_visual_decode_ex(env_.get(), winner(0x87C), nullptr, &defaults),
            RADICLE_STATUS_OK);
  const VisualPtr default_view(defaults, radicle_npc_visual_free);
  ASSERT_EQ(default_view->has_skin_tint, 1);
  EXPECT_FLOAT_EQ(default_view->skin_tint[0], 0.25f) << "NULL options must decode at level 1";

  std::set<float> tints;
  for (std::uint64_t seed = 0; seed < 64; ++seed) {
    radicle_npc_visual_options varied{};
    varied.has_level = 1;
    varied.level = 25;
    varied.seed = seed;
    radicle_npc_visual* picked = nullptr;
    ASSERT_EQ(radicle_npc_visual_decode_ex(env_.get(), winner(0x877), &varied, &picked),
              RADICLE_STATUS_OK);
    const VisualPtr picked_view(picked, radicle_npc_visual_free);
    ASSERT_EQ(picked_view->has_skin_tint, 1);
    tints.insert(picked_view->skin_tint[0]);
  }
  EXPECT_EQ(tints.size(), 2u) << "the seed does not reach the leveled pick";
}

TEST_F(NpcVisualCApi, ObjectTemplatePartsReachTheCView) {
  radicle_npc_visual* raw = nullptr;
  ASSERT_EQ(radicle_npc_visual_decode_ex(env_.get(), winner(k_npc_robot), nullptr, &raw), RADICLE_STATUS_OK);
  const VisualPtr view(raw, radicle_npc_visual_free);
  ASSERT_EQ(view->part_count, 2u);
  EXPECT_EQ(view->parts[0].source, 3);
  EXPECT_STREQ(view->parts[0].mesh_entry, "meshes/actors/robot/parts/torsohandy.nif");
  EXPECT_EQ(view->parts[1].source, 3);
}

TEST_F(NpcVisualCApi, RejectsOutOfRangeOptions) {
  radicle_npc_visual_options options{};
  options.has_level = 1;
  options.level = 0;
  radicle_npc_visual* raw = nullptr;
  EXPECT_EQ(radicle_npc_visual_decode_ex(env_.get(), winner(0x850), &options, &raw),
            RADICLE_STATUS_INVALID_ARGUMENT);
  options.level = 70000;
  EXPECT_EQ(radicle_npc_visual_decode_ex(env_.get(), winner(0x850), &options, &raw),
            RADICLE_STATUS_INVALID_ARGUMENT);
  options.level = 5;
  options.has_level = 2;
  EXPECT_EQ(radicle_npc_visual_decode_ex(env_.get(), winner(0x850), &options, &raw),
            RADICLE_STATUS_INVALID_ARGUMENT);
  options.has_level = 1;
  options.reserved[1] = 1;
  EXPECT_EQ(radicle_npc_visual_decode_ex(env_.get(), winner(0x850), &options, &raw),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(raw, nullptr);
}

TEST_F(NpcVisualCApi, RejectsNonNpcRecordsAndMissingArguments) {
  radicle_npc_visual* raw = reinterpret_cast<radicle_npc_visual*>(0x1);
  EXPECT_EQ(radicle_npc_visual_decode_ex(env_.get(), winner(k_human), nullptr, &raw), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(raw, nullptr);
  EXPECT_EQ(radicle_npc_visual_decode_ex(env_.get(), winner(0x850), nullptr, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_npc_visual_decode_ex(env_.get(), nullptr, nullptr, &raw), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_npc_visual_decode_ex(nullptr, winner(0x850), nullptr, &raw), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(raw, nullptr);
  radicle_npc_visual_free(nullptr);
}

namespace {

std::vector<Rec> armor_addon_records() {
  auto gloves = arma(0x9F1, k_human, 0x30, "Armor\\Test\\GlovesM.nif", "Armor\\Test\\GlovesF.nif");
  gloves.subs.push_back({"MOD4", zstr("Armor\\Test\\Gloves1stM.nif")});
  auto records = base_records();
  records.push_back(gloves);
  records.push_back(arma(0x9F2, k_bot, 0x8, "Armor\\Test\\Body.nif", ""));
  records.push_back(arma(0x9F3, k_human, 0x800, "", ""));
  records.push_back(armo(0x9F0, 0x838, {0x9F1, 0x9F2, 0x9F3}));
  return records;
}

fo4::forms::ArmorAddons addons(const fo4::env::Environment& env, std::uint32_t race, bool female, bool first_person) {
  return fo4::forms::decode_armor_addons(env, *env.winner(key(0x9F0)), key(race), female, first_person);
}

}  // namespace

TEST(ArmorAddonsDecode, PicksTheRaceSexAndViewMeshAndKeepsEveryMatchedSlot) {
  const auto env = make_env({{"Base.esm", build({}, 0x1, armor_addon_records())}});

  const auto male = addons(env, k_human, false, false);
  EXPECT_EQ(male.parts, (std::vector<NpcVisualPart>{part("meshes/armor/test/glovesm.nif", 0x30, NpcVisualSource::outfit)}));
  EXPECT_EQ(male.matched_slots, 0x830u);
  EXPECT_EQ(male.stubs.size(), 1u);

  EXPECT_EQ(addons(env, k_human, true, false).parts,
            (std::vector<NpcVisualPart>{part("meshes/armor/test/glovesf.nif", 0x30, NpcVisualSource::outfit)}));

  const auto first = addons(env, k_human, false, true);
  EXPECT_EQ(first.parts, (std::vector<NpcVisualPart>{part("meshes/armor/test/gloves1stm.nif", 0x30, NpcVisualSource::outfit)}));
  EXPECT_EQ(first.matched_slots, 0x830u);
  EXPECT_TRUE(first.stubs.empty());

  EXPECT_EQ(addons(env, k_human, true, true).parts, first.parts);

  const auto bot = addons(env, k_bot, false, false);
  EXPECT_EQ(bot.parts, (std::vector<NpcVisualPart>{part("meshes/armor/test/body.nif", 0x8, NpcVisualSource::outfit)}));
  EXPECT_EQ(bot.matched_slots, 0x8u);
}

TEST(ArmorAddonsDecode, FemaleFirstPersonPrefersMod5OverMod4) {
  auto visor = arma(0x9F5, k_human, 0x30, "Armor\\Test\\VisorM.nif", "Armor\\Test\\VisorF.nif");
  visor.subs.push_back({"MOD4", zstr("Armor\\Test\\Visor1stM.nif")});
  visor.subs.push_back({"MOD5", zstr("Armor\\Test\\Visor1stF.nif")});
  auto records = base_records();
  records.push_back(visor);
  records.push_back(armo(0x9F4, 0x30, {0x9F5}));
  const auto env = make_env({{"Base.esm", build({}, 0x1, records)}});
  const auto decode = [&](bool female) {
    return fo4::forms::decode_armor_addons(env, *env.winner(key(0x9F4)), key(k_human), female, true);
  };

  EXPECT_EQ(decode(true).parts,
            (std::vector<NpcVisualPart>{part("meshes/armor/test/visor1stf.nif", 0x30, NpcVisualSource::outfit)}));
  EXPECT_EQ(decode(false).parts,
            (std::vector<NpcVisualPart>{part("meshes/armor/test/visor1stm.nif", 0x30, NpcVisualSource::outfit)}));
}

TEST(ArmorAddonsDecode, RejectsARecordThatIsNotAnArmor) {
  const auto env = base_env();
  EXPECT_THROW(fo4::forms::decode_armor_addons(env, *env.winner(key(0x850)), key(k_human), false, false), NpcVisualError);
}

TEST_F(NpcVisualCApi, ArmorAddonsReportTheMeshAndSlotsAndFreeReleasesThem) {
  radicle_armor_addons* raw = nullptr;
  ASSERT_EQ(radicle_armor_addons_decode(env_.get(), winner(k_raider_armor), radicle_form_key{"Base.esm", k_human}, 1, 0, &raw),
            RADICLE_STATUS_OK);
  const std::unique_ptr<radicle_armor_addons, decltype(&radicle_armor_addons_free)> view(raw, radicle_armor_addons_free);
  ASSERT_EQ(view->part_count, 1u);
  EXPECT_STREQ(view->parts[0].mesh_entry, "meshes/armor/raider/raiderfemale.nif");
  EXPECT_EQ(view->parts[0].biped_slots, 0x8u);
  EXPECT_EQ(view->parts[0].source, 2u);
  EXPECT_EQ(view->matched_slots, 0x8u);
  EXPECT_EQ(view->stub_count, 0u);
}

TEST_F(NpcVisualCApi, ArmorAddonsRejectBadArguments) {
  radicle_armor_addons* raw = nullptr;
  const radicle_form_key human{"Base.esm", k_human};
  EXPECT_EQ(radicle_armor_addons_decode(env_.get(), winner(0x850), human, 0, 0, &raw), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_armor_addons_decode(env_.get(), winner(k_raider_armor), radicle_form_key{nullptr, k_human}, 0, 0, &raw),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_armor_addons_decode(env_.get(), winner(k_raider_armor), human, 2, 0, &raw), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_armor_addons_decode(env_.get(), winner(k_raider_armor), human, 0, 2, &raw), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_armor_addons_decode(env_.get(), nullptr, human, 0, 0, &raw), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_armor_addons_decode(nullptr, winner(k_raider_armor), human, 0, 0, &raw), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_armor_addons_decode(env_.get(), winner(k_raider_armor), human, 0, 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(raw, nullptr);
  radicle_armor_addons_free(nullptr);
}

TEST(ArmorBipedSlotsDecode, DecodesFourByteEightByteAbsentAndRejectsMalformedBod2) {
  std::vector<Rec> records;
  records.push_back(Rec{"ARMO", 0x900, {{"EDID", zstr("Bod2Four")}, {"BOD2", words({0x00000028u})}}});
  records.push_back(Rec{"ARMO", 0x901, {{"EDID", zstr("Bod2Eight")}, {"BOD2", words({0x00000800u, 2u})}}});
  records.push_back(Rec{"ARMO", 0x902, {{"EDID", zstr("Bod2Absent")}}});
  records.push_back(Rec{"ARMO", 0x903, {{"EDID", zstr("Bod2Short")}, {"BOD2", Bytes{std::byte{1}, std::byte{2}}}}});
  records.push_back(Rec{"ARMO", 0x904, {{"EDID", zstr("Bod2Long")}, {"BOD2", words({1u, 2u, 3u})}}});
  records.push_back(Rec{"MISC", 0x905, {{"EDID", zstr("NotArmor")}, {"BOD2", words({0x8u})}}});
  const auto env = make_env({{"Base.esm", build({}, 0x1, records)}});

  const auto four = fo4::forms::decode_armor_biped_slots(*env.winner(key(0x900)));
  EXPECT_TRUE(four.has_bod2);
  EXPECT_EQ(four.first_person_flags, 0x00000028u);
  EXPECT_FALSE(four.has_armor_type);
  EXPECT_EQ(four.armor_type, 0u);

  const auto eight = fo4::forms::decode_armor_biped_slots(*env.winner(key(0x901)));
  EXPECT_TRUE(eight.has_bod2);
  EXPECT_EQ(eight.first_person_flags, 0x00000800u);
  EXPECT_TRUE(eight.has_armor_type);
  EXPECT_EQ(eight.armor_type, 2u);

  const auto absent = fo4::forms::decode_armor_biped_slots(*env.winner(key(0x902)));
  EXPECT_FALSE(absent.has_bod2);
  EXPECT_EQ(absent.first_person_flags, 0u);
  EXPECT_FALSE(absent.has_armor_type);
  EXPECT_EQ(absent.armor_type, 0u);

  EXPECT_THROW(fo4::forms::decode_armor_biped_slots(*env.winner(key(0x903))), NpcVisualError);
  EXPECT_THROW(fo4::forms::decode_armor_biped_slots(*env.winner(key(0x904))), NpcVisualError);
  EXPECT_THROW(fo4::forms::decode_armor_biped_slots(*env.winner(key(0x905))), NpcVisualError);
}

TEST_F(NpcVisualCApi, ArmorBipedSlotsDecodesAndValidatesArguments) {
  radicle_armor_biped_slots slots{};
  ASSERT_EQ(radicle_armor_biped_slots_decode(env_.get(), winner(k_raider_armor), &slots), RADICLE_STATUS_OK);
  EXPECT_EQ(slots.has_bod2, 1u);
  EXPECT_EQ(slots.first_person_flags, 0x8u);
  EXPECT_EQ(slots.has_armor_type, 0u);
  EXPECT_EQ(slots.armor_type, 0u);

  EXPECT_EQ(radicle_armor_biped_slots_decode(env_.get(), winner(0x850), &slots), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_armor_biped_slots_decode(env_.get(), nullptr, &slots), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_armor_biped_slots_decode(nullptr, winner(k_raider_armor), &slots), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_armor_biped_slots_decode(env_.get(), winner(k_raider_armor), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(NpcFaceGenDecode, DecodesTintLayersRaceMasksMorphsHeadPartsAndHairColor) {
  auto u32 = [](std::uint32_t v) {
    fo4::test::ByteWriter w;
    w.u32(v);
    return w.bytes;
  };
  auto pack_u16 = [](std::uint16_t a, std::uint16_t b) {
    fo4::test::ByteWriter w;
    w.u16(a);
    w.u16(b);
    return w.bytes;
  };
  auto pack_tend = [](std::uint8_t value, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a,
                      std::int16_t template_idx) {
    fo4::test::ByteWriter w;
    w.u8(value);
    w.u8(r);
    w.u8(g);
    w.u8(b);
    w.u8(a);
    w.u16(static_cast<std::uint16_t>(template_idx));
    return w.bytes;
  };
  auto pack_ttec = [](std::uint32_t clfm_id, float alpha, std::uint16_t template_idx, std::uint32_t blend_op) {
    fo4::test::ByteWriter w;
    w.u32(clfm_id);
    w.f32(alpha);
    w.u16(template_idx);
    w.u32(blend_op);
    return w.bytes;
  };
  auto pack_fmrs = [](float px, float py, float pz, float rx, float ry, float rz, float s) {
    fo4::test::ByteWriter w;
    w.f32(px);
    w.f32(py);
    w.f32(pz);
    w.f32(rx);
    w.f32(ry);
    w.f32(rz);
    w.f32(s);
    return w.bytes;
  };
  auto pack_f32s = [](std::initializer_list<float> values) {
    fo4::test::ByteWriter w;
    for (float v : values) w.f32(v);
    return w.bytes;
  };
  auto pack_u32s = [](std::initializer_list<std::uint32_t> values) {
    fo4::test::ByteWriter w;
    for (std::uint32_t v : values) w.u32(v);
    return w.bytes;
  };
  auto pack_u8 = [](std::uint8_t v) {
    fo4::test::ByteWriter w;
    w.u8(v);
    return w.bytes;
  };

  const std::uint32_t k_clfm_hair = 0xA01;
  const std::uint32_t k_clfm_lips = 0xA02;
  const std::uint32_t k_txst_face = 0xA03;
  const std::uint32_t k_hdpt_hair = 0xA10;
  const std::uint32_t k_hdpt_hairline = 0xA11;
  const std::uint32_t k_hdpt_eyes = 0xA12;
  const std::uint32_t k_race_fg = 0xA20;
  const std::uint32_t k_npc_nora = 0xA30;

  std::vector<Rec> records;
  records.push_back(Rec{"CLFM", k_clfm_hair, {
      {"EDID", zstr("HairColorChestnut")},
      {"CNAM", pack_f32s({0.375f})},
      {"FNAM", u32(0x7u)},
  }});
  records.push_back(Rec{"CLFM", k_clfm_lips, {
      {"EDID", zstr("LipColorRose")},
      {"CNAM", {std::byte{200}, std::byte{80}, std::byte{95}, std::byte{255}}},
      {"FNAM", u32(0x1u)},
  }});
  records.push_back(Rec{"TXST", k_txst_face, {{"EDID", zstr("FaceTxst")}}});
  records.push_back(Rec{"HDPT", k_hdpt_hairline, {
      {"EDID", zstr("HairlineFemale01")},
      {"MODL", zstr("Actors\\Character\\CharacterAssets\\Hair\\Female\\Hairline01.nif")},
      {"DATA", pack_u8(0x0Cu)},
      {"PNAM", u32(3u)},
  }});
  records.push_back(Rec{"HDPT", k_hdpt_hair, {
      {"EDID", zstr("HairFemale01")},
      {"MODL", zstr("Actors\\Character\\CharacterAssets\\Hair\\Female\\Hair01.nif")},
      {"DATA", pack_u8(0x05u)},
      {"PNAM", u32(3u)},
      {"HNAM", u32(k_hdpt_hairline)},
      {"TNAM", u32(k_txst_face)},
      {"CNAM", u32(k_clfm_hair)},
      {"NAM0", u32(1u)},
      {"NAM1", zstr("Actors\\Character\\CharacterAssets\\Hair\\Female\\Hair01.tri")},
  }});
  records.push_back(Rec{"HDPT", k_hdpt_eyes, {
      {"EDID", zstr("FemaleEyesHumanBrown")},
      {"MODL", zstr("Actors\\Character\\CharacterAssets\\Eyes\\FemaleEyes.nif")},
      {"DATA", pack_u8(0x05u)},
      {"PNAM", u32(2u)},
  }});

  Bytes race_data(200);
  race_data[32] = std::byte{0x02};
  records.push_back(Rec{"RACE", k_race_fg, {
      {"EDID", zstr("HumanFaceGenRace")},
      {"DATA", race_data},
      {"HCLF", pack_u32s({k_clfm_lips, k_clfm_hair})},
      {"NAM0", {}},
      {"FNAM", {}},
      {"HEAD", u32(k_hdpt_eyes)},
      {"TTGP", zstr("Makeup")},
      {"TETI", pack_u16(7u, 1101u)},
      {"TTGP", zstr("Lipstick")},
      {"TTEF", pack_u16(2u, 0u)},
      {"TTET", zstr("Actors\\Character\\CharacterAssets\\TintMasks\\FemaleHeadLipstick.dds")},
      {"TTEB", u32(1u)},
      {"TTEC", pack_ttec(k_clfm_lips, 0.85f, 3u, 2u)},
      {"TTED", pack_f32s({0.5f})},
      {"TETI", pack_u16(8u, 1102u)},
      {"TTGP", zstr("Blush")},
      {"TTET", zstr("Actors\\Character\\CharacterAssets\\TintMasks\\FemaleHeadBlush.dds")},
      {"TTGE", u32(2u)},
      {"TTGP", zstr("Eyes")},
      {"TETI", pack_u16(9u, 1103u)},
      {"TTGP", zstr("Eyeliner")},
      {"TTET", zstr("Actors\\Character\\CharacterAssets\\TintMasks\\FemaleHeadEyeliner.dds")},
      {"TTGE", u32(5u)},
      {"TINI", pack_u16(1200u, 0u)},
      {"TINT", zstr("Actors\\Character\\CharacterAssets\\TintMasks\\LegacyBlush.dds")},
      {"TINC", u32(k_clfm_lips)},
      {"TINV", pack_f32s({0.25f})},
      {"MPGN", zstr("Nose")},
      {"MPPK", pack_u16(1223u, 0u)},
      {"MPPI", u32(42u)},
      {"MPPN", zstr("Nose Bridge")},
      {"MPPM", zstr("NoseBridgeHigh")},
      {"MPPT", u32(k_txst_face)},
      {"MPPF", pack_u8(1u)},
      {"MPGS", pack_u32s({100u})},
      {"MSID", u32(100u)},
      {"MSM0", zstr("NoseNarrow")},
      {"MSM1", zstr("NoseWide")},
      {"FMRI", u32(7u)},
      {"FMRN", zstr("Cheeks")},
  }});

  Bytes acbs(20);
  acbs[0] = std::byte{0x01};
  records.push_back(Rec{"NPC_", k_npc_nora, {
      {"EDID", zstr("NoraFaceGen")},
      {"ACBS", acbs},
      {"RNAM", u32(k_race_fg)},
      {"QNAM", pack_f32s({0.8f, 0.65f, 0.55f, 0.9f})},
      {"HCLF", u32(k_clfm_hair)},
      {"PNAM", u32(k_hdpt_hair)},
      {"FMIN", pack_f32s({0.75f})},
      {"MRSV", pack_f32s({0.1f, 0.2f, 0.3f, 0.4f, 0.5f})},
      {"TETI", pack_u16(1u, 1101u)},
      {"TEND", pack_tend(80u, 210u, 70u, 90u, 255u, 3)},
      {"TETI", pack_u16(2u, 1200u)},
      {"TEND", pack_u8(40u)},
      {"FMRI", u32(7u)},
      {"FMRS", pack_fmrs(0.1f, -0.2f, 0.3f, 0.01f, 0.02f, 0.03f, 1.05f)},
      {"MSDK", pack_u32s({100u, 42u})},
      {"MSDV", pack_f32s({-0.6f, 0.4f})},
  }});

  const auto env = make_env({{"Base.esm", build({}, 0x1, records)}});

  const auto race_fg = fo4::forms::decode_race_facegen(env, *env.winner(key(k_race_fg)), true);
  EXPECT_TRUE(race_fg.stubs.empty());
  ASSERT_TRUE(race_fg.default_hair_color.has_value());
  EXPECT_EQ(race_fg.default_hair_color->editor_id, "HairColorChestnut");
  EXPECT_TRUE(race_fg.default_hair_color->is_playable());
  EXPECT_TRUE(race_fg.default_hair_color->is_remapping_index());
  EXPECT_TRUE(race_fg.default_hair_color->is_extended_lut());
  EXPECT_FLOAT_EQ(race_fg.default_hair_color->remapping_index, 0.375f);
  ASSERT_EQ(race_fg.tint_layers.size(), 4u);
  EXPECT_EQ(race_fg.tint_layers[0].slot, 7u);
  EXPECT_EQ(race_fg.tint_layers[0].index, 1101u);
  EXPECT_EQ(race_fg.tint_layers[0].group_name, "Lipstick");
  EXPECT_EQ(race_fg.tint_layers[0].category_index, 2u);
  ASSERT_EQ(race_fg.tint_layers[0].mask_textures.size(), 1u);
  EXPECT_EQ(race_fg.tint_layers[0].mask_textures[0], "textures/actors/character/characterassets/tintmasks/femaleheadlipstick.dds");
  ASSERT_EQ(race_fg.tint_layers[0].template_colors.size(), 1u);
  EXPECT_EQ(race_fg.tint_layers[0].template_colors[0].rgba, (std::array<std::uint8_t, 4>{200, 80, 95, 255}));
  EXPECT_EQ(race_fg.tint_layers[1].slot, 8u);
  EXPECT_EQ(race_fg.tint_layers[1].index, 1102u);
  EXPECT_EQ(race_fg.tint_layers[1].group_name, "Blush");
  EXPECT_EQ(race_fg.tint_layers[1].category_index, 2u);
  EXPECT_EQ(race_fg.tint_layers[2].slot, 9u);
  EXPECT_EQ(race_fg.tint_layers[2].index, 1103u);
  EXPECT_EQ(race_fg.tint_layers[2].group_name, "Eyeliner");
  EXPECT_EQ(race_fg.tint_layers[2].category_index, 5u);
  EXPECT_EQ(race_fg.tint_layers[3].index, 1200u);
  EXPECT_EQ(race_fg.tint_layers[3].category_index, 0u);
  ASSERT_EQ(race_fg.tint_layers[3].mask_textures.size(), 1u);
  EXPECT_EQ(race_fg.tint_layers[3].mask_textures[0], "textures/actors/character/characterassets/tintmasks/legacyblush.dds");
  ASSERT_EQ(race_fg.morph_groups.size(), 1u);
  EXPECT_EQ(race_fg.morph_groups[0].name, "Nose");
  ASSERT_EQ(race_fg.morph_groups[0].presets.size(), 1u);
  EXPECT_EQ(race_fg.morph_groups[0].presets[0].morph_name, "NoseBridgeHigh");

  const auto npc_fg = fo4::forms::decode_npc_facegen(env, *env.winner(key(k_npc_nora)));
  EXPECT_TRUE(npc_fg.stubs.empty());
  EXPECT_TRUE(npc_fg.female);
  ASSERT_TRUE(npc_fg.hair_color.has_value());
  EXPECT_FLOAT_EQ(npc_fg.hair_color->remapping_index, 0.375f);
  ASSERT_TRUE(npc_fg.facial_morph_intensity.has_value());
  EXPECT_FLOAT_EQ(*npc_fg.facial_morph_intensity, 0.75f);
  ASSERT_TRUE(npc_fg.body_morph_regions.has_value());
  EXPECT_FLOAT_EQ((*npc_fg.body_morph_regions)[4], 0.5f);
  ASSERT_EQ(npc_fg.head_parts.size(), 3u);
  EXPECT_EQ(npc_fg.head_parts[0].form_key, key(k_hdpt_hair));
  EXPECT_EQ(npc_fg.head_parts[0].model_entry, "meshes/actors/character/characterassets/hair/female/hair01.nif");
  EXPECT_EQ(npc_fg.head_parts[0].part_type, 3u);
  ASSERT_EQ(npc_fg.head_parts[0].extra_parts.size(), 1u);
  EXPECT_EQ(npc_fg.head_parts[0].extra_parts[0], key(k_hdpt_hairline));
  EXPECT_EQ(npc_fg.head_parts[0].texture_set, std::optional<fo4::FormKey>(key(k_txst_face)));
  ASSERT_EQ(npc_fg.head_parts[0].tri_parts.size(), 1u);
  EXPECT_EQ(npc_fg.head_parts[0].tri_parts[0].mesh_entry, "meshes/actors/character/characterassets/hair/female/hair01.tri");
  EXPECT_EQ(npc_fg.head_parts[1].form_key, key(k_hdpt_hairline));
  EXPECT_EQ(npc_fg.head_parts[2].form_key, key(k_hdpt_eyes));
  ASSERT_EQ(npc_fg.tint_layers.size(), 2u);
  EXPECT_TRUE(npc_fg.tint_layers[0].resolved_from_race);
  EXPECT_EQ(npc_fg.tint_layers[0].slot, 7u);
  EXPECT_EQ(npc_fg.tint_layers[0].group_name, "Lipstick");
  EXPECT_EQ(npc_fg.tint_layers[0].blend_op, 2u);
  EXPECT_EQ(npc_fg.tint_layers[0].color, (std::array<std::uint8_t, 4>{210, 70, 90, 255}));
  EXPECT_TRUE(npc_fg.tint_layers[1].resolved_from_race);
  EXPECT_EQ(npc_fg.tint_layers[1].mask_texture, "textures/actors/character/characterassets/tintmasks/legacyblush.dds");
  ASSERT_EQ(npc_fg.face_bone_morphs.size(), 1u);
  EXPECT_EQ(npc_fg.face_bone_morphs[0].region_name, "Cheeks");
  EXPECT_FLOAT_EQ(npc_fg.face_bone_morphs[0].scale, 1.05f);
  ASSERT_EQ(npc_fg.morph_sliders.size(), 2u);
  EXPECT_EQ(npc_fg.morph_sliders[0].tri_morph_name, "NoseNarrow");
  EXPECT_FLOAT_EQ(npc_fg.morph_sliders[0].tri_weight, 0.6f);
  EXPECT_EQ(npc_fg.morph_sliders[1].tri_morph_name, "NoseBridgeHigh");
  EXPECT_FLOAT_EQ(npc_fg.morph_sliders[1].tri_weight, 0.4f);

  fo4::nif::TriFile tri;
  tri.vertex_count = 1;
  tri.positions = {10.0f, 20.0f, 30.0f};
  tri.morphs.push_back(fo4::nif::TriMorph{"NoseNarrow", 0.5f, {2, -4, 6}});
  tri.morphs.push_back(fo4::nif::TriMorph{"NoseBridgeHigh", 1.0f, {0, 5, -10}});
  tri.morphs.push_back(fo4::nif::TriMorph{"BadSize", 1.0f, {1, 2}});
  const std::array<fo4::nif::TriMorphWeight, 2> weights{{
      {npc_fg.morph_sliders[0].tri_morph_name, npc_fg.morph_sliders[0].tri_weight},
      {npc_fg.morph_sliders[1].tri_morph_name, npc_fg.morph_sliders[1].tri_weight},
  }};
  const auto morphed = fo4::nif::evaluate_tri_morphs(tri, weights, 10.0f);
  ASSERT_EQ(morphed.size(), 3u);
  EXPECT_NEAR(morphed[0], 1.06f, 1e-5f);
  EXPECT_NEAR(morphed[1], 2.78f, 1e-5f);
  EXPECT_NEAR(morphed[2], -2.08f, 1e-5f);

  const std::array<fo4::nif::TriMorphWeight, 1> unknown_weight{{{"NoSuchMorph", 0.5f}}};
  EXPECT_THROW(fo4::nif::evaluate_tri_morphs(tri, unknown_weight, 10.0f), std::invalid_argument);
  const std::array<fo4::nif::TriMorphWeight, 1> empty_weight{{{"", 0.5f}}};
  EXPECT_THROW(fo4::nif::evaluate_tri_morphs(tri, empty_weight, 10.0f), std::invalid_argument);
  const std::array<fo4::nif::TriMorphWeight, 1> bad_size_weight{{{"BadSize", 0.5f}}};
  EXPECT_THROW(fo4::nif::evaluate_tri_morphs(tri, bad_size_weight, 10.0f), std::invalid_argument);
  const std::array<fo4::nif::TriMorphWeight, 1> nan_weight{{{"NoseNarrow", std::numeric_limits<float>::quiet_NaN()}}};
  EXPECT_THROW(fo4::nif::evaluate_tri_morphs(tri, nan_weight, 10.0f), std::invalid_argument);
  const std::array<fo4::nif::TriMorphWeight, 1> inf_weight{{{"NoseNarrow", std::numeric_limits<float>::infinity()}}};
  EXPECT_THROW(fo4::nif::evaluate_tri_morphs(tri, inf_weight, 10.0f), std::invalid_argument);
}

TEST(NpcFaceGenDecode, WrongSizeQnamAndMrsvAreSkippedWithStubs) {
  auto u32 = [](std::uint32_t v) {
    fo4::test::ByteWriter w;
    w.u32(v);
    return w.bytes;
  };
  Bytes acbs(20);
  Bytes race_data(200);
  std::vector<Rec> records;
  records.push_back(Rec{"RACE", 0xB01, {{"EDID", zstr("TestRace")}, {"DATA", race_data}}});
  records.push_back(Rec{"NPC_", 0xB02, {
      {"EDID", zstr("MalformedTintNpc")},
      {"ACBS", acbs},
      {"RNAM", u32(0xB01)},
      {"QNAM", Bytes(8)},
      {"MRSV", Bytes(12)},
  }});
  const auto env = make_env({{"Base.esm", build({}, 0x1, records)}});
  const auto fg = fo4::forms::decode_npc_facegen(env, *env.winner(key(0xB02)));
  EXPECT_FALSE(fg.skin_tint.has_value());
  EXPECT_FALSE(fg.body_morph_regions.has_value());
  ASSERT_EQ(fg.stubs.size(), 2u);
  EXPECT_NE(fg.stubs[0].find("QNAM"), std::string::npos);
  EXPECT_NE(fg.stubs[1].find("MRSV"), std::string::npos);
}

TEST_F(NpcVisualCApi, FaceGenAndSkinTintAlphaCApiRefusalAndRoundTripPaths) {
  radicle_race_facegen* race_fg = nullptr;
  ASSERT_EQ(radicle_race_facegen_decode(env_.get(), winner(k_human), 1, &race_fg), RADICLE_STATUS_OK);
  ASSERT_NE(race_fg, nullptr);
  EXPECT_EQ(race_fg->female, 1u);
  EXPECT_STREQ(race_fg->race_editor_id, "HumanRaceT");
  radicle_race_facegen_free(race_fg);
  radicle_race_facegen_free(nullptr);

  radicle_npc_facegen* npc_fg = nullptr;
  ASSERT_EQ(radicle_npc_facegen_decode_ex(env_.get(), winner(0x850), nullptr, &npc_fg), RADICLE_STATUS_OK);
  ASSERT_NE(npc_fg, nullptr);
  EXPECT_EQ(npc_fg->female, 1u);
  EXPECT_EQ(npc_fg->has_skin_tint, 1u);
  EXPECT_FLOAT_EQ(npc_fg->skin_tint[3], 1.0f);
  radicle_npc_facegen_free(npc_fg);
  radicle_npc_facegen_free(nullptr);

  radicle_race_facegen* bad_race = nullptr;
  EXPECT_EQ(radicle_race_facegen_decode(nullptr, winner(k_human), 0, &bad_race), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_race_facegen_decode(env_.get(), nullptr, 0, &bad_race), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_race_facegen_decode(env_.get(), winner(k_human), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_race_facegen_decode(env_.get(), winner(0x850), 0, &bad_race), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_race_facegen_decode(env_.get(), winner(k_human), 2, &bad_race), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bad_race, nullptr);

  radicle_npc_facegen* bad_npc = nullptr;
  EXPECT_EQ(radicle_npc_facegen_decode_ex(nullptr, winner(0x850), nullptr, &bad_npc), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_npc_facegen_decode_ex(env_.get(), nullptr, nullptr, &bad_npc), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_npc_facegen_decode_ex(env_.get(), winner(0x850), nullptr, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_npc_facegen_decode_ex(env_.get(), winner(k_human), nullptr, &bad_npc), RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_npc_visual_options bad_opt{};
  bad_opt.has_level = 2;
  EXPECT_EQ(radicle_npc_facegen_decode_ex(env_.get(), winner(0x850), &bad_opt, &bad_npc), RADICLE_STATUS_INVALID_ARGUMENT);
  bad_opt = {};
  bad_opt.reserved[0] = 1;
  EXPECT_EQ(radicle_npc_facegen_decode_ex(env_.get(), winner(0x850), &bad_opt, &bad_npc), RADICLE_STATUS_INVALID_ARGUMENT);
  bad_opt = {};
  bad_opt.has_level = 1;
  bad_opt.level = 0;
  EXPECT_EQ(radicle_npc_facegen_decode_ex(env_.get(), winner(0x850), &bad_opt, &bad_npc), RADICLE_STATUS_INVALID_ARGUMENT);
  bad_opt.level = 70000;
  EXPECT_EQ(radicle_npc_facegen_decode_ex(env_.get(), winner(0x850), &bad_opt, &bad_npc), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bad_npc, nullptr);

  float* tri_out = nullptr;
  size_t tri_count = 0;
  EXPECT_EQ(radicle_tri_apply_morphs(nullptr, nullptr, 0, 10.0f, &tri_out, &tri_count), RADICLE_STATUS_INVALID_ARGUMENT);
  float alpha = 0.0f;
  EXPECT_EQ(radicle_nif_mesh_material_skin_tint_alpha(nullptr, 0, &alpha), RADICLE_STATUS_INVALID_ARGUMENT);
}
