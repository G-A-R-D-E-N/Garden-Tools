#include "npc_visual_fixture.hpp"

#include "fo4/c_api_dialogue.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_gameplay.h"
#include "fo4/c_api_sound.h"
#include "fo4/forms/combat_survival.hpp"
#include "fo4/forms/power_armor_dlc.hpp"
#include "fo4/forms/speech_surface.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using fo4::forms::CombatSneakTuning;
using fo4::forms::DlcSettlementCategory;
using fo4::forms::DlcSettlementPack;
using fo4::forms::FootstepMoveKind;
using fo4::forms::PowerArmorSlot;
using fo4::forms::SpeechChallengeDifficulty;
using fo4::forms::SpeechCheckCurve;
using fo4::forms::SurvivalTuning;
using npc_visual_fixture::Bytes;
using npc_visual_fixture::Rec;
using npc_visual_fixture::build;
using npc_visual_fixture::key;
using npc_visual_fixture::make_env;
using npc_visual_fixture::words;
using npc_visual_fixture::zstr;

Bytes f32_bytes(float v) {
  std::uint32_t bits = 0;
  std::memcpy(&bits, &v, sizeof(bits));
  return words({bits});
}

Bytes u16_bytes(std::uint16_t v) {
  fo4::test::ByteWriter out;
  out.u16(v);
  return std::move(out.bytes);
}

Bytes armo_data(std::uint32_t value, float weight, std::uint32_t health) {
  fo4::test::ByteWriter out;
  out.u32(value);
  std::uint32_t wbits = 0;
  std::memcpy(&wbits, &weight, sizeof(wbits));
  out.u32(wbits);
  out.u32(health);
  return std::move(out.bytes);
}

Bytes armo_fnam(std::uint16_t rating) {
  fo4::test::ByteWriter out;
  out.u16(rating);
  out.u16(0);
  out.u32(0);
  return std::move(out.bytes);
}

Bytes spel_spit(std::uint32_t cost, std::uint32_t flags, std::uint32_t type) {
  fo4::test::ByteWriter out;
  out.u32(cost);
  out.u32(flags);
  out.u32(type);
  out.u32(0);
  out.u32(1);
  out.u32(0);
  out.u32(0);
  out.u32(0);
  out.u32(0);
  return std::move(out.bytes);
}

Bytes alch_enit(std::int32_t value, std::uint32_t flags, std::uint32_t addiction, float chance, std::uint32_t sound) {
  fo4::test::ByteWriter out;
  out.u32(static_cast<std::uint32_t>(value));
  out.u32(flags);
  out.u32(addiction);
  std::uint32_t cbits = 0;
  std::memcpy(&cbits, &chance, sizeof(cbits));
  out.u32(cbits);
  out.u32(sound);
  return std::move(out.bytes);
}

Bytes ipct_data(std::uint32_t sound_level) {
  fo4::test::ByteWriter out;
  out.u32(0);
  out.u32(0);
  out.u32(0);
  out.u32(0);
  out.u32(sound_level);
  out.u32(0);
  return std::move(out.bytes);
}

Bytes dial_data(std::uint8_t flags, std::uint8_t category, std::uint16_t subtype) {
  fo4::test::ByteWriter out;
  out.u8(flags);
  out.u8(category);
  out.u16(subtype);
  return std::move(out.bytes);
}

Bytes info_enam(std::uint16_t flags, std::uint16_t reset) {
  fo4::test::ByteWriter out;
  out.u16(flags);
  out.u16(reset);
  return std::move(out.bytes);
}

struct CEnvFixture {
  using EnvPtr = std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)>;

  explicit CEnvFixture(const std::string& tag) {
    root_ = std::filesystem::temp_directory_path() /
            ("radicle_final_parity_" + tag + "_" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
  }

  ~CEnvFixture() {
    env_.reset();
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }

  void load(std::vector<Rec> records, const std::string& filename = "Base.esm") {
    filename_ = filename;
    const auto path = (root_ / filename).string();
    const auto bytes = build({}, 0x1, std::move(records));
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.close();
    const char* paths[] = {path.c_str()};
    radicle_env* env = nullptr;
    ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK);
    env_.reset(env);
  }

  const radicle_record* winner(std::uint32_t local) const {
    const radicle_record* rec = nullptr;
    EXPECT_EQ(radicle_env_winner(env_.get(), radicle_form_key{filename_.c_str(), local}, &rec), RADICLE_STATUS_OK);
    return rec;
  }

  radicle_form_key ckey(std::uint32_t local) const { return radicle_form_key{filename_.c_str(), local}; }

  std::filesystem::path root_;
  std::string filename_{"Base.esm"};
  EnvPtr env_{nullptr, radicle_env_destroy};
};

}  // namespace

TEST(FinalParityCombatSurvival, DecodesCombatSneakAndSurvivalBundlesAndFlags) {
  const auto env = make_env({{"Base.esm", build({}, 0x1, {
      Rec{"GMST", 0x801, {{"EDID", zstr("fSneakAttackMult")}, {"DATA", f32_bytes(3.5F)}}},
      Rec{"GMST", 0x802, {{"EDID", zstr("fBashReach")}, {"DATA", f32_bytes(125.0F)}}},
      Rec{"GMST", 0x803, {{"EDID", zstr("fStaggerMaxDuration")}, {"DATA", f32_bytes(4.25F)}}},
      Rec{"GLOB", 0x810, {{"EDID", zstr("HC_Rule_DamageMult")}, {"FLTV", f32_bytes(1.75F)}}},
      Rec{"GLOB", 0x811, {{"EDID", zstr("HC_Rule_AmmoWeight")}, {"FLTV", f32_bytes(1.0F)}}},
      Rec{"GLOB", 0x812, {{"EDID", zstr("HC_AdrenalineKills")}, {"FLTV", f32_bytes(5.0F)}}},
      Rec{"KYWD", 0x820, {{"EDID", zstr("HC_DiseaseCure")}}},
      Rec{"KYWD", 0x821, {{"EDID", zstr("ObjectTypeWater")}}},
      Rec{"KYWD", 0x822, {{"EDID", zstr("HC_Caffeinated")}}},
      Rec{"SPEL", 0x830, {{"EDID", zstr("HC_Disease_Infection")},
                          {"SPIT", spel_spit(0, 0x1, 1)},
                          {"EFID", words({0x900})},
                          {"EFID", words({0x901})}}},
      Rec{"SPEL", 0x831, {{"EDID", zstr("HC_Adrenaline_Spell")}, {"SPIT", spel_spit(0, 0, 4)}}},
      Rec{"ALCH", 0x840, {{"EDID", zstr("Antibiotics")},
                          {"DATA", f32_bytes(0.1F)},
                          {"ENIT", alch_enit(75, 0x10000u, 0, 0.0F, 0x910)},
                          {"KWDA", words({0x820})},
                          {"EFID", words({0x902})}}},
      Rec{"ALCH", 0x841, {{"EDID", zstr("NukaColaQuantum")},
                          {"DATA", f32_bytes(1.0F)},
                          {"ENIT", alch_enit(50, 0x2u, 0, 0.0F, 0)},
                          {"KWDA", words({0x821, 0x822})}}},
  })}});

  const auto combat = fo4::forms::decode_combat_sneak_tuning(env);
  EXPECT_FLOAT_EQ(combat.sneak_attack_mult, 3.5F);
  EXPECT_FLOAT_EQ(combat.bash_reach, 125.0F);
  EXPECT_FLOAT_EQ(combat.stagger_max_duration, 4.25F);
  EXPECT_FLOAT_EQ(combat.block_max, 0.85F);
  EXPECT_EQ(combat.gmst_found_count, 3u);
  EXPECT_NE(combat.present_mask & CombatSneakTuning::k_bit_sneak_attack, 0u);
  EXPECT_EQ(combat.present_mask & CombatSneakTuning::k_bit_block_max, 0u);

  const auto survival = fo4::forms::decode_survival_tuning(env);
  EXPECT_FLOAT_EQ(survival.player_damage_mult, 1.75F);
  EXPECT_FLOAT_EQ(survival.ammo_weight_enabled, 1.0F);
  EXPECT_FLOAT_EQ(survival.adrenaline_kills, 5.0F);
  EXPECT_EQ(survival.globals_found_count, 3u);
  EXPECT_NE(survival.present_mask & SurvivalTuning::k_bit_player_damage_mult, 0u);

  const auto disease = fo4::forms::decode_spell_disease_info(env, *env.winner(key(0x830)));
  EXPECT_TRUE(disease.is_disease);
  EXPECT_FALSE(disease.is_addiction);
  EXPECT_EQ(disease.effect_count, 2u);

  const auto adrenaline = fo4::forms::decode_spell_disease_info(env, *env.winner(key(0x831)));
  EXPECT_TRUE(adrenaline.is_adrenaline);
  EXPECT_FALSE(adrenaline.is_disease);

  const auto antibiotics = fo4::forms::decode_consumable_survival_info(env, *env.winner(key(0x840)));
  EXPECT_TRUE(antibiotics.is_medicine);
  EXPECT_TRUE(antibiotics.is_disease_cure);
  EXPECT_FALSE(antibiotics.is_food);
  EXPECT_EQ(antibiotics.value, 75);
  EXPECT_EQ(antibiotics.effect_count, 1u);

  const auto nuka = fo4::forms::decode_consumable_survival_info(env, *env.winner(key(0x841)));
  EXPECT_TRUE(nuka.is_food);
  EXPECT_TRUE(nuka.is_drink);
  EXPECT_TRUE(nuka.is_caffeinated);
}

TEST(FinalParityPowerArmorDlc, DecodesPowerArmorDurabilitySlotsAndDlcSettlementClasses) {
  const auto env = make_env({{"Base.esm", build({}, 0x1, {
      Rec{"KYWD", 0x801, {{"EDID", zstr("IsPowerArmorFrame")}}},
      Rec{"KYWD", 0x802, {{"EDID", zstr("ArmorTypePower")}}},
      Rec{"KYWD", 0x803, {{"EDID", zstr("DLC01WorkbenchRobot")}}},
      Rec{"KYWD", 0x804, {{"EDID", zstr("WorkshopPowerConnection")}}},
      Rec{"RACE", 0x810, {{"EDID", zstr("PowerArmorRace")}, {"KWDA", words({0x801})}}},
      Rec{"ARMO", 0x820, {{"EDID", zstr("Armor_T60_Torso")},
                          {"RNAM", words({0x810})},
                          {"DATA", armo_data(200, 20.0F, 350)},
                          {"FNAM", armo_fnam(180)},
                          {"BOD2", words({1u << 11})},
                          {"KWDA", words({0x802})}}},
      Rec{"ARMO", 0x821, {{"EDID", zstr("Armor_Power_Frame")},
                          {"RNAM", words({0x810})},
                          {"KWDA", words({0x801})}}},
      Rec{"ARMO", 0x822, {{"EDID", zstr("Armor_Leather_ArmLeft")},
                          {"DATA", armo_data(15, 2.5F, 0)},
                          {"FNAM", armo_fnam(8)}}},
      Rec{"COBJ", 0x830, {{"EDID", zstr("co_DLC01_RobotWorkbench")},
                          {"BNAM", words({0x803})},
                          {"CNAM", words({0x840})},
                          {"NAM1", u16_bytes(1)},
                          {"FVPA", words({0x900, 4, 0x901, 2})}}},
      Rec{"COBJ", 0x831, {{"EDID", zstr("co_DLC02_WorkshopCage_Deathclaw")},
                          {"FNAM", words({0x804})},
                          {"FVPA", words({0x900, 6})}}},
      Rec{"ACTI", 0x832, {{"EDID", zstr("DLC05WorkshopLogicGateAND")}, {"KWDA", words({0x804})}}},
      Rec{"ACTI", 0x833, {{"EDID", zstr("DLC06OverseerDeskExperiment")}}},
      Rec{"COBJ", 0x834, {{"EDID", zstr("co_DLC04_NukaWorld_RaiderOutpostFlag")}}},
  })}});

  const auto pa_race = fo4::forms::decode_power_armor_race(env, *env.winner(key(0x810)));
  EXPECT_TRUE(pa_race.is_power_armor_race);
  EXPECT_TRUE(pa_race.has_fusion_core_slot);

  const auto torso = fo4::forms::decode_power_armor_piece(env, *env.winner(key(0x820)));
  EXPECT_TRUE(torso.is_power_armor);
  EXPECT_FALSE(torso.is_frame);
  EXPECT_EQ(torso.slot, PowerArmorSlot::torso);
  EXPECT_EQ(torso.health, 350u);
  EXPECT_EQ(torso.armor_rating, 180u);
  EXPECT_EQ(torso.value, 200u);
  EXPECT_FLOAT_EQ(torso.weight, 20.0F);

  const auto frame = fo4::forms::decode_power_armor_piece(env, *env.winner(key(0x821)));
  EXPECT_TRUE(frame.is_power_armor);
  EXPECT_TRUE(frame.is_frame);
  EXPECT_EQ(frame.slot, PowerArmorSlot::frame);

  const auto leather = fo4::forms::decode_power_armor_piece(env, *env.winner(key(0x822)));
  EXPECT_FALSE(leather.is_power_armor);

  const auto robot_bench = fo4::forms::classify_dlc_settlement_record(env, *env.winner(key(0x830)));
  EXPECT_EQ(robot_bench.pack, DlcSettlementPack::automatron);
  EXPECT_EQ(robot_bench.category, DlcSettlementCategory::robot_bench);
  EXPECT_EQ(robot_bench.component_count, 2u);
  EXPECT_EQ(robot_bench.created_count, 1u);

  const auto cage = fo4::forms::classify_dlc_settlement_record(env, *env.winner(key(0x831)));
  EXPECT_EQ(cage.pack, DlcSettlementPack::wasteland_workshop);
  EXPECT_EQ(cage.category, DlcSettlementCategory::cage);
  EXPECT_TRUE(cage.is_powered);

  const auto logic_gate = fo4::forms::classify_dlc_settlement_record(env, *env.winner(key(0x832)));
  EXPECT_EQ(logic_gate.pack, DlcSettlementPack::contraptions);
  EXPECT_EQ(logic_gate.category, DlcSettlementCategory::logic_gate);
  EXPECT_TRUE(logic_gate.is_powered);

  const auto vault_exp = fo4::forms::classify_dlc_settlement_record(env, *env.winner(key(0x833)));
  EXPECT_EQ(vault_exp.pack, DlcSettlementPack::vault_tec);
  EXPECT_EQ(vault_exp.category, DlcSettlementCategory::vault_experiment);

  const auto nuka_flag = fo4::forms::classify_dlc_settlement_record(env, *env.winner(key(0x834)));
  EXPECT_EQ(nuka_flag.pack, DlcSettlementPack::nuka_world);
  EXPECT_EQ(nuka_flag.category, DlcSettlementCategory::raider_outpost);
}

TEST(FinalParitySpeechSurface, DecodesSpeechChecksAndSurfaceFootstepImpactChains) {
  const auto env = make_env({{"Base.esm", build({}, 0x1, {
      Rec{"GMST", 0x801, {{"EDID", zstr("fSpeechChallengeHardChance")}, {"DATA", f32_bytes(0.10F)}}},
      Rec{"GMST", 0x802, {{"EDID", zstr("fSpeechChallengeCharismaMult")}, {"DATA", f32_bytes(0.10F)}}},
      Rec{"DIAL", 0x810, {{"EDID", zstr("SpeechTopic")}, {"DATA", dial_data(0, 2, 14)}}},
      Rec{"INFO", 0x811, {{"INCC", words({3})}, {"ENAM", info_enam(0x0010, 0)}, {"TPIC", words({0x810})}}},
      Rec{"INFO", 0x812, {{"INCC", words({6})}}},
      Rec{"INFO", 0x813, {{"INCC", u16_bytes(2)}}},
      Rec{"INFO", 0x814, {{"INCC", words({99})}}},
      Rec{"SNDR", 0x820, {{"EDID", zstr("FSTConcreteWalk")}}},
      Rec{"SNDR", 0x821, {{"EDID", zstr("IMPBulletMetal")}}},
      Rec{"SNDR", 0x822, {{"EDID", zstr("FSTConcreteRunL")}}},
      Rec{"SNDR", 0x823, {{"EDID", zstr("FSTConcreteRunR")}}},
      Rec{"SNDR", 0x824, {{"EDID", zstr("FSTConcreteSprint")}}},
      Rec{"IPCT", 0x830, {{"EDID", zstr("ImpactConcrete")}, {"DATA", ipct_data(2)}, {"SNAM", words({0x820})}}},
      Rec{"IPCT", 0x831, {{"EDID", zstr("ImpactMetal")}, {"DATA", ipct_data(3)}, {"SNAM", words({0x821})}}},
      Rec{"IPCT", 0x832, {{"EDID", zstr("ImpactConcreteRunL")}, {"DATA", ipct_data(2)}, {"SNAM", words({0x822})}}},
      Rec{"IPCT", 0x833, {{"EDID", zstr("ImpactConcreteRunR")}, {"DATA", ipct_data(2)}, {"SNAM", words({0x823})}}},
      Rec{"IPCT", 0x834, {{"EDID", zstr("ImpactConcreteSprint")}, {"DATA", ipct_data(3)}, {"SNAM", words({0x824})}}},
      Rec{"IPDS", 0x840, {{"EDID", zstr("FootstepIPDS")}, {"PNAM", words({0x850, 0x830})}}},
      Rec{"IPDS", 0x841, {{"EDID", zstr("BulletIPDS")}, {"PNAM", words({0x852, 0x831})}}},
      Rec{"IPDS", 0x842, {{"EDID", zstr("FootstepRunLIPDS")}, {"PNAM", words({0x850, 0x832})}}},
      Rec{"IPDS", 0x843, {{"EDID", zstr("FootstepRunRIPDS")}, {"PNAM", words({0x850, 0x833})}}},
      Rec{"IPDS", 0x844, {{"EDID", zstr("FootstepSprintIPDS")}, {"PNAM", words({0x850, 0x834})}}},
      Rec{"MATT", 0x850, {{"EDID", zstr("MaterialConcrete")},
                          {"MNAM", zstr("Concrete")},
                          {"BNAM", f32_bytes(0.25F)},
                          {"FNAM", words({0x2})},
                          {"HNAM", words({0x840})}}},
      Rec{"MATT", 0x851, {{"EDID", zstr("MaterialConcreteCracked")},
                          {"PNAM", words({0x850})},
                          {"MNAM", zstr("CrackedConcrete")}}},
      Rec{"MATT", 0x852, {{"EDID", zstr("MaterialMetal")}, {"MNAM", zstr("Metal")}, {"HNAM", words({0x841})}}},
      Rec{"MATT", 0x853, {{"EDID", zstr("MaterialCycleA")}, {"PNAM", words({0x854})}}},
      Rec{"MATT", 0x854, {{"EDID", zstr("MaterialCycleB")}, {"PNAM", words({0x853})}}},
      Rec{"FSTP", 0x860, {{"EDID", zstr("FootstepWalkL")}, {"DATA", words({0x840})}, {"ANAM", zstr("Left")}}},
      Rec{"FSTP", 0x861, {{"EDID", zstr("FootstepRunL")}, {"DATA", words({0x842})}, {"ANAM", zstr("Left")}}},
      Rec{"FSTP", 0x862, {{"EDID", zstr("FootstepRunR")}, {"DATA", words({0x843})}, {"ANAM", zstr("Right")}}},
      Rec{"FSTP", 0x863, {{"EDID", zstr("FootstepSprintL")}, {"DATA", words({0x844})}, {"ANAM", zstr("Left")}}},
      Rec{"FSTS", 0x870, {{"EDID", zstr("DefaultFootstepSet")},
                          {"XCNT", words({1, 0, 0, 0, 0})},
                          {"DATA", words({0x860})}}},
      Rec{"FSTS", 0x871, {{"EDID", zstr("MultiBucketFootstepSet")},
                          {"XCNT", words({1, 2, 1, 0, 0})},
                          {"DATA", words({0x860, 0x861, 0x862, 0x863})}}},
      Rec{"FSTS", 0x872, {{"EDID", zstr("TruncatedFootstepSet")},
                          {"XCNT", words({1, 0, 0})},
                          {"DATA", words({0x860})}}},
  })}});

  const auto curve = fo4::forms::decode_speech_check_curve(env);
  EXPECT_FLOAT_EQ(curve.easy_chance, 1.0F);
  EXPECT_FLOAT_EQ(curve.medium_chance, 0.65F);
  EXPECT_FLOAT_EQ(curve.hard_chance, 0.10F);
  EXPECT_FLOAT_EQ(curve.charisma_mult, 0.10F);
  EXPECT_EQ(curve.gmst_found_count, 2u);
  EXPECT_NEAR(fo4::forms::evaluate_speech_check_chance(curve, SpeechChallengeDifficulty::hard, 5.0F), 0.60F, 1e-5F);
  EXPECT_FLOAT_EQ(fo4::forms::evaluate_speech_check_chance(curve, SpeechChallengeDifficulty::always_succeeds, 1.0F), 1.0F);
  EXPECT_FLOAT_EQ(fo4::forms::evaluate_speech_check_chance(curve, SpeechChallengeDifficulty::hard, 20.0F), 1.0F);

  const auto hard_info = fo4::forms::decode_dialogue_speech_check(env, *env.winner(key(0x811)));
  EXPECT_TRUE(hard_info.has_challenge);
  EXPECT_FALSE(hard_info.repeatable);
  EXPECT_EQ(hard_info.difficulty, SpeechChallengeDifficulty::hard);
  EXPECT_EQ(hard_info.topic_category, 2u);
  EXPECT_EQ(hard_info.topic_subtype, 14u);

  const auto rep_info = fo4::forms::decode_dialogue_speech_check(env, *env.winner(key(0x812)));
  EXPECT_TRUE(rep_info.has_challenge);
  EXPECT_TRUE(rep_info.repeatable);
  EXPECT_EQ(rep_info.difficulty, SpeechChallengeDifficulty::medium_repeatable);

  const auto matt = fo4::forms::decode_surface_material(env, *env.winner(key(0x850)));
  EXPECT_EQ(matt.material_name, "Concrete");
  EXPECT_FLOAT_EQ(matt.buoyancy, 0.25F);
  EXPECT_EQ(matt.flags, 0x2u);

  const auto direct = fo4::forms::lookup_surface_impact(env, key(0x852), fo4::FormKey{});
  EXPECT_TRUE(direct.found);
  EXPECT_EQ(direct.parent_hops, 0u);
  EXPECT_EQ(direct.sound1, key(0x821));
  EXPECT_EQ(direct.sound_level, 3u);

  const auto inherited = fo4::forms::lookup_surface_footstep(env, key(0x851), key(0x870), FootstepMoveKind::run, 0);
  EXPECT_TRUE(inherited.found);
  EXPECT_EQ(inherited.matched_material, key(0x850));
  EXPECT_EQ(inherited.parent_hops, 1u);
  EXPECT_EQ(inherited.sound1, key(0x820));

  const auto cyclic = fo4::forms::lookup_surface_impact(env, key(0x853), key(0x840));
  EXPECT_FALSE(cyclic.found);

  const auto run0 = fo4::forms::lookup_surface_footstep(env, key(0x850), key(0x871), FootstepMoveKind::run, 0);
  EXPECT_TRUE(run0.found);
  EXPECT_EQ(run0.sound1, key(0x822));

  const auto run1 = fo4::forms::lookup_surface_footstep(env, key(0x850), key(0x871), FootstepMoveKind::run, 1);
  EXPECT_TRUE(run1.found);
  EXPECT_EQ(run1.sound1, key(0x823));

  const auto run_wrap = fo4::forms::lookup_surface_footstep(env, key(0x850), key(0x871), FootstepMoveKind::run, 2);
  EXPECT_TRUE(run_wrap.found);
  EXPECT_EQ(run_wrap.sound1, key(0x822));

  const auto sprint = fo4::forms::lookup_surface_footstep(env, key(0x850), key(0x871), FootstepMoveKind::sprint, 0);
  EXPECT_TRUE(sprint.found);
  EXPECT_EQ(sprint.sound1, key(0x824));

  const auto sneak_fallback =
      fo4::forms::lookup_surface_footstep(env, key(0x850), key(0x871), FootstepMoveKind::sneak, 0);
  EXPECT_TRUE(sneak_fallback.found);
  EXPECT_EQ(sneak_fallback.sound1, key(0x820));

  EXPECT_THROW(fo4::forms::decode_dialogue_speech_check(env, *env.winner(key(0x813))),
               fo4::forms::SpeechSurfaceError);
  EXPECT_THROW(fo4::forms::decode_dialogue_speech_check(env, *env.winner(key(0x814))),
               fo4::forms::SpeechSurfaceError);
  EXPECT_THROW(fo4::forms::decode_surface_material(env, *env.winner(key(0x810))),
               fo4::forms::SpeechSurfaceError);
  EXPECT_FALSE(fo4::forms::lookup_surface_footstep(env, key(0x850), key(0x872), FootstepMoveKind::walk, 0).found);
  EXPECT_FALSE(fo4::forms::lookup_surface_footstep(env, key(0x850), key(0x999), FootstepMoveKind::walk, 0).found);
}

TEST(FinalParityCApi, RoundTripsAllNewCApiEntryPointsAndValidatesErrors) {
  CEnvFixture fx("capi");
  fx.load({
      Rec{"GMST", 0x801, {{"EDID", zstr("fSneakMeleeAttackMult")}, {"DATA", f32_bytes(4.0F)}}},
      Rec{"GLOB", 0x802, {{"EDID", zstr("HC_Rule_NoFastTravel")}, {"FLTV", f32_bytes(1.0F)}}},
      Rec{"SPEL", 0x803, {{"EDID", zstr("HC_Disease_Fatigue")}, {"SPIT", spel_spit(0, 0, 1)}}},
      Rec{"ALCH", 0x804, {{"EDID", zstr("PurifiedWater")}, {"DATA", f32_bytes(0.5F)}, {"ENIT", alch_enit(20, 0x2u, 0, 0.0F, 0)}}},
      Rec{"RACE", 0x805, {{"EDID", zstr("PowerArmorRace")}}},
      Rec{"ARMO", 0x806, {{"EDID", zstr("Armor_X01_Helmet")},
                          {"RNAM", words({0x805})},
                          {"DATA", armo_data(300, 12.0F, 220)},
                          {"FNAM", armo_fnam(140)},
                          {"BOD2", words({1u << 0})}}},
      Rec{"ACTI", 0x807, {{"EDID", zstr("DLC05ConveyorBeltStraight")}}},
      Rec{"INFO", 0x808, {{"INCC", words({2})}}},
      Rec{"INFO", 0x80F, {{"INCC", u16_bytes(2)}}},
      Rec{"INFO", 0x810, {{"INCC", words({99})}}},
      Rec{"SNDR", 0x809, {{"EDID", zstr("FSTMetalRun")}}},
      Rec{"IPCT", 0x80A, {{"EDID", zstr("ImpactMetal")}, {"DATA", ipct_data(2)}, {"SNAM", words({0x809})}}},
      Rec{"IPDS", 0x80B, {{"EDID", zstr("FootstepIPDS")}, {"PNAM", words({0x80C, 0x80A})}}},
      Rec{"MATT", 0x80C, {{"EDID", zstr("MaterialMetal")}, {"MNAM", zstr("Metal")}, {"HNAM", words({0x80B})}}},
      Rec{"FSTP", 0x80D, {{"EDID", zstr("FootstepMetal")}, {"DATA", words({0x80B})}}},
      Rec{"FSTS", 0x80E, {{"EDID", zstr("SetMetal")}, {"XCNT", words({1, 0, 0, 0, 0})}, {"DATA", words({0x80D})}}},
  });

  radicle_combat_sneak_tuning combat{};
  ASSERT_EQ(radicle_combat_sneak_tuning_decode(fx.env_.get(), &combat), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(combat.sneak_melee_attack_mult, 4.0F);
  EXPECT_EQ(combat.gmst_found_count, 1u);

  radicle_survival_tuning survival{};
  ASSERT_EQ(radicle_survival_tuning_decode(fx.env_.get(), &survival), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(survival.no_fast_travel, 1.0F);

  radicle_spell_disease_info spel{};
  ASSERT_EQ(radicle_spell_disease_info_decode(fx.env_.get(), fx.winner(0x803), &spel), RADICLE_STATUS_OK);
  EXPECT_EQ(spel.is_disease, 1u);

  radicle_consumable_survival_info alch{};
  ASSERT_EQ(radicle_consumable_survival_info_decode(fx.env_.get(), fx.winner(0x804), &alch), RADICLE_STATUS_OK);
  EXPECT_EQ(alch.is_food, 1u);

  radicle_power_armor_race_info race{};
  ASSERT_EQ(radicle_power_armor_race_decode(fx.env_.get(), fx.winner(0x805), &race), RADICLE_STATUS_OK);
  EXPECT_EQ(race.is_power_armor_race, 1u);

  radicle_power_armor_piece_info piece{};
  ASSERT_EQ(radicle_power_armor_piece_decode(fx.env_.get(), fx.winner(0x806), &piece), RADICLE_STATUS_OK);
  EXPECT_EQ(piece.is_power_armor, 1u);
  EXPECT_EQ(piece.slot, RADICLE_POWER_ARMOR_SLOT_HELMET);
  EXPECT_EQ(piece.health, 220u);

  radicle_dlc_settlement_classification dlc{};
  ASSERT_EQ(radicle_dlc_settlement_classify(fx.env_.get(), fx.winner(0x807), &dlc), RADICLE_STATUS_OK);
  EXPECT_EQ(dlc.pack, RADICLE_DLC_PACK_CONTRAPTIONS);
  EXPECT_EQ(dlc.category, RADICLE_DLC_CATEGORY_CONVEYOR);

  radicle_speech_check_curve curve{};
  ASSERT_EQ(radicle_speech_check_curve_decode(fx.env_.get(), &curve), RADICLE_STATUS_OK);
  radicle_dialogue_speech_check_info speech{};
  ASSERT_EQ(radicle_dialogue_speech_check_decode(fx.env_.get(), fx.winner(0x808), &speech), RADICLE_STATUS_OK);
  EXPECT_EQ(speech.difficulty, RADICLE_SPEECH_CHALLENGE_MEDIUM);
  float chance = 0.0F;
  ASSERT_EQ(radicle_speech_check_evaluate(&curve, speech.difficulty, 4.0F, &chance), RADICLE_STATUS_OK);
  EXPECT_GT(chance, 0.20F);

  radicle_surface_material_info matt{};
  ASSERT_EQ(radicle_surface_material_decode(fx.env_.get(), fx.winner(0x80C), &matt), RADICLE_STATUS_OK);
  ASSERT_NE(matt.material_name, nullptr);
  EXPECT_STREQ(matt.material_name, "Metal");

  radicle_surface_impact_result step{};
  ASSERT_EQ(radicle_surface_footstep_lookup(fx.env_.get(), fx.ckey(0x80C), fx.ckey(0x80E),
                                            RADICLE_FOOTSTEP_MOVE_WALK, 0, &step),
            RADICLE_STATUS_OK);
  EXPECT_EQ(step.found, 1u);
  EXPECT_EQ(step.has_sound1, 1u);
  EXPECT_EQ(step.sound1.local_id, 0x809u);

  EXPECT_EQ(radicle_combat_sneak_tuning_decode(nullptr, &combat), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_spell_disease_info_decode(fx.env_.get(), fx.winner(0x804), &spel), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_speech_check_evaluate(&curve, static_cast<radicle_speech_challenge_difficulty>(99), 1.0F, &chance),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_dialogue_speech_check_decode(fx.env_.get(), fx.winner(0x80F), &speech),
            RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_dialogue_speech_check_decode(fx.env_.get(), fx.winner(0x810), &speech),
            RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_surface_footstep_lookup(fx.env_.get(), fx.ckey(0x80C), fx.ckey(0x80E),
                                            static_cast<radicle_footstep_move_kind>(5), 0, &step),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_surface_footstep_lookup(fx.env_.get(), radicle_form_key{nullptr, 0}, fx.ckey(0x80E),
                                            RADICLE_FOOTSTEP_MOVE_WALK, 0, &step),
            RADICLE_STATUS_INVALID_ARGUMENT);
}
