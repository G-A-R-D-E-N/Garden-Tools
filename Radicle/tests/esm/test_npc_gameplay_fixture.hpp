#pragma once
#include "esm_test_helpers.hpp"
#include "fo4/c_api_env.h"
#include "fo4/c_api_gameplay.h"
#include "fo4/forms/gameplay_rules.hpp"
#include "fo4/forms/npc_gameplay.hpp"
#include "npc_visual_fixture.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>

namespace test_npc_gameplay_shared {
using fo4::forms::AvEvidence;
using fo4::forms::AvSource;
using fo4::forms::CombatReaction;
using fo4::forms::CombatStyleSource;
using fo4::forms::FactionMembership;
using fo4::forms::LevelReason;
using fo4::forms::ReactionReason;
using npc_visual_fixture::Bytes;
using npc_visual_fixture::Rec;
using npc_visual_fixture::Subs;
using npc_visual_fixture::build;
using npc_visual_fixture::key;
using npc_visual_fixture::make_env;
using npc_visual_fixture::words;
using npc_visual_fixture::zstr;
constexpr std::uint32_t k_faction_a = 0x900;
constexpr std::uint32_t k_faction_b = 0x901;
constexpr std::uint32_t k_faction_c = 0x902;
constexpr std::uint32_t k_faction_d = 0x903;
constexpr std::uint32_t k_faction_e = 0x904;
constexpr std::uint32_t k_faction_unrelated = 0x905;
constexpr std::uint32_t k_faction_deleted = 0x906;
constexpr std::uint32_t k_faction_undecodable = 0x907;
constexpr std::uint32_t k_faction_self = 0x908;
constexpr std::uint32_t k_zone_plain = 0x960;
constexpr std::uint32_t k_zone_match_pc = 0x961;
constexpr std::uint32_t k_zone_capped = 0x962;
constexpr std::uint32_t k_zone_short = 0x963;
constexpr std::uint32_t k_level_scaling = 0x964;
constexpr std::uint32_t k_crime_faction = 0x920;
constexpr std::uint32_t k_health = 0x930;
constexpr std::uint32_t k_strength = 0x931;
constexpr std::uint32_t k_action_points = 0x932;
constexpr std::uint32_t k_avif_deleted = 0x933;
constexpr std::uint32_t k_avif_undecodable = 0x934;
constexpr std::uint32_t k_perception = 0x935;
constexpr std::uint32_t k_endurance = 0x936;
constexpr std::uint32_t k_charisma = 0x937;
constexpr std::uint32_t k_intelligence = 0x938;
constexpr std::uint32_t k_agility = 0x939;
constexpr std::uint32_t k_luck = 0x93A;
constexpr std::uint32_t k_speed_mult = 0x93B;
constexpr std::uint32_t k_race = 0x940;
constexpr std::uint32_t k_class = 0x941;
constexpr std::uint32_t k_style = 0x942;
constexpr std::uint32_t k_spell = 0x943;
constexpr std::uint32_t k_perk = 0x944;
constexpr std::uint32_t k_template_a = 0x950;
constexpr std::uint32_t k_template_b = 0x951;
constexpr std::uint32_t k_missing_template = 0x952;
constexpr std::uint32_t k_npc = 0x910;
constexpr std::uint32_t k_npc_child = 0x911;
constexpr std::uint32_t k_npc_missing = 0x912;
constexpr std::uint32_t k_npc_scaled = 0x913;
constexpr std::uint32_t k_npc_undecodable = 0x914;
constexpr std::uint32_t k_template_undecodable = 0x953;
constexpr std::uint32_t k_deleted_flag = 0x20;
constexpr std::uint32_t k_compressed_flag = 0x00040000;
inline Rec undecodable_rec(const char* signature, std::uint32_t id) {
  return Rec{signature, id, {{"EDID", zstr("Corrupt")}}, k_compressed_flag};
}
inline Bytes acbs_with_level(std::uint32_t flags, std::uint16_t level, std::uint16_t template_flags, std::uint16_t calc_min = 0, std::uint16_t calc_max = 0) {
  fo4::test::ByteWriter out;
  out.u32(flags);
  out.u16(0);
  out.u16(level);
  out.u16(calc_min);
  out.u16(calc_max);
  out.u16(0);
  out.u16(template_flags);
  out.u16(0);
  out.u16(0);
  return out.bytes;
}
inline Bytes faction_membership(std::uint32_t faction, std::uint8_t rank) {
  fo4::test::ByteWriter out;
  out.u32(faction);
  out.u8(rank);
  return out.bytes;
}
inline Bytes perk_rank(std::uint32_t perk, std::uint8_t rank) {
  fo4::test::ByteWriter out;
  out.u32(perk);
  out.u8(rank);
  return out.bytes;
}
inline Bytes calculated_stats(std::uint16_t health, std::uint16_t action_points) {
  fo4::test::ByteWriter out;
  out.u16(health);
  out.u16(action_points);
  out.u16(0);
  out.u16(0);
  return out.bytes;
}
inline Bytes properties(std::initializer_list<std::pair<std::uint32_t, float>> entries) {
  fo4::test::ByteWriter out;
  for (const auto& [avif, value] : entries) {
    out.u32(avif);
    out.f32(value);
  }
  return out.bytes;
}
Rec npc_with(std::uint32_t id, std::uint32_t flags, std::uint16_t level, std::uint16_t template_flags,
             Subs extra = {}, std::uint16_t calc_min = 0, std::uint16_t calc_max = 0);
inline Rec special_npc(std::uint16_t template_flags = 0) {
  return npc_with(k_npc, 0, 12, template_flags, {{"DNAM", calculated_stats(150, 40)}, {"PRPS", properties({{k_speed_mult, 100.0f}, {k_strength, 7.0f},
                                        {k_perception, 6.0f}, {k_endurance, -2.0f}, {k_charisma, 4.6f}, {k_intelligence, 0.0f}})}});
}
inline Bytes aidt() {
  fo4::test::ByteWriter out;
  out.u8(1);
  out.u8(2);
  out.u8(3);
  out.u8(4);
  out.u8(5);
  out.u8(6);
  for (int index = 0; index < 18; ++index) out.u8(0);
  return out.bytes;
}
inline Bytes eczn_data(std::uint8_t min_level, std::uint8_t flags, std::uint8_t max_level) {
  fo4::test::ByteWriter out;
  out.u32(0);
  out.u32(0);
  out.u8(0);
  out.u8(min_level);
  out.u8(flags);
  out.u8(max_level);
  return out.bytes;
}
inline Rec level_scaling(float slope) {
  fo4::test::ByteWriter out;
  out.f32(slope);
  return Rec{"GMST", k_level_scaling, {{"EDID", zstr("fLevelScalingMult")}, {"DATA", out.bytes}}};
}
inline Bytes tpta(std::uint32_t stats) { return words({0, stats, 0, 0}); }
inline Bytes crime_values() {
  fo4::test::ByteWriter out;
  out.u8(1);
  out.u8(1);
  out.u16(10);
  out.u16(20);
  out.u16(30);
  out.u16(40);
  out.u16(50);
  out.f32(0.5f);
  out.u16(60);
  out.u16(70);
  return out.bytes;
}
Rec npc_with(std::uint32_t id, std::uint32_t flags, std::uint16_t level, std::uint16_t template_flags,
             Subs extra, std::uint16_t calc_min, std::uint16_t calc_max) {
  Subs subs{{"EDID", zstr("Npc" + std::to_string(id))}, {"ACBS", acbs_with_level(flags, level, template_flags, calc_min, calc_max)}};
  subs.insert(subs.end(), extra.begin(), extra.end());
  return Rec{"NPC_", id, std::move(subs)};
}
inline Rec npc_record(std::uint32_t flags, std::uint16_t level, std::uint16_t template_flags) {
  return npc_with(k_npc, flags, level, template_flags, {{"SNAM", faction_membership(k_faction_a, 2)}, {"DNAM", calculated_stats(150, 40)}});
}
inline Rec rich_npc() {
  return npc_with(k_npc, 0, 12, 0, {{"SNAM", faction_membership(k_faction_a, 2)}, {"DNAM", calculated_stats(150, 40)}, {"RNAM", words({k_race})},
                   {"CNAM", words({k_class})}, {"ZNAM", words({k_style})}, {"CRIF", words({k_crime_faction})}, {"SPLO", words({k_spell})}, {"PRKZ", words({1})},
                   {"PRKR", perk_rank(k_perk, 3)}, {"AIDT", aidt()}});
}
inline Rec template_a() { return npc_with(k_template_a, 0, 5, 0); }
inline Rec template_b() { return npc_with(k_template_b, 0, 6, 0x2, {{"TPTA", tpta(k_template_a)}}); }
inline Rec child_of_b() { return npc_with(k_npc_child, 0, 9, 0x2, {{"TPTA", tpta(k_template_b)}}); }
inline Rec child_of_missing() { return npc_with(k_npc_missing, 0, 9, 0x2, {{"TPTA", tpta(k_missing_template)}}); }
inline std::vector<Rec> records_with(std::vector<Rec> npcs) {
  std::vector<Rec> records{
      Rec{"FACT", k_faction_a, {{"EDID", zstr("FactionA")}, {"XNAM", words({k_faction_b, 0, 1})}}},
      Rec{"FACT", k_faction_b, {{"EDID", zstr("FactionB")}, {"XNAM", words({k_faction_a, 0, 2})}}}, Rec{"FACT", k_faction_c, {{"EDID", zstr("FactionC")},
           {"XNAM", words({k_faction_d, 5, 3})}, {"XNAM", words({k_faction_e, static_cast<std::uint32_t>(-50), 1})}}}, Rec{"FACT", k_faction_self,
          {{"EDID", zstr("FactionSelf")}, {"XNAM", words({k_faction_b, static_cast<std::uint32_t>(-100), 1})}, {"XNAM", words({k_faction_self, 10, 2})}}},
      Rec{"ECZN", k_zone_plain, {{"EDID", zstr("ZonePlain")}, {"DATA", eczn_data(10, 0, 0)}}},
      Rec{"ECZN", k_zone_match_pc, {{"EDID", zstr("ZoneMatch")}, {"DATA", eczn_data(10, 0x02, 0)}}},
      Rec{"ECZN", k_zone_capped, {{"EDID", zstr("ZoneCapped")}, {"DATA", eczn_data(10, 0, 20)}}},
      Rec{"ECZN", k_zone_short, {{"EDID", zstr("ZoneShort")}, {"DATA", words({0, 0})}}}, Rec{"FACT", k_faction_d, {{"EDID", zstr("FactionD")}}},
      Rec{"FACT", k_faction_e, {{"EDID", zstr("FactionE")}}}, Rec{"FACT", k_faction_unrelated, {{"EDID", zstr("FactionF")}}},
      Rec{"FACT", k_crime_faction, {{"EDID", zstr("Crime")}, {"CRVA", crime_values()}}}, Rec{"AVIF", k_health, {{"EDID", zstr("Health")}}},
      Rec{"AVIF", k_strength, {{"EDID", zstr("Strength")}}}, Rec{"AVIF", k_action_points, {{"EDID", zstr("ActionPoints")}}},
      Rec{"AVIF", k_perception, {{"EDID", zstr("PERCEPTION")}, {"NAM0", npc_visual_fixture::floats({50.0f})}}}, Rec{"AVIF", k_endurance, {{"EDID", zstr("Endurance")}}},
      Rec{"AVIF", k_charisma, {{"EDID", zstr("Charisma")}}}, Rec{"AVIF", k_intelligence, {{"EDID", zstr("Intelligence")}}},
      Rec{"AVIF", k_agility, {{"EDID", zstr("Agility")}}}, Rec{"AVIF", k_luck, {{"EDID", zstr("Luck")}}},
      Rec{"AVIF", k_speed_mult, {{"EDID", zstr("SpeedMult")}}}, Rec{"RACE", k_race, {{"EDID", zstr("Race")}}}, Rec{"CLAS", k_class, {{"EDID", zstr("Class")}}},
      Rec{"CSTY", k_style, {{"EDID", zstr("Style")}}}, Rec{"SPEL", k_spell, {{"EDID", zstr("Spell")}}}, Rec{"PERK", k_perk, {{"EDID", zstr("Perk")}}}, };
  for (auto& npc : npcs) records.push_back(std::move(npc));
  return records;
}
inline fo4::env::Environment env_with(std::vector<Rec> npcs) {
  return make_env({{"Base.esm", build({}, 0x1, records_with(std::move(npcs)))}});
}
inline fo4::env::Environment env_of(Rec npc) { return env_with({std::move(npc)}); }
inline const fo4::env::RecordRef& ref_of(const fo4::env::Environment& env, std::uint32_t local) {
  const auto* ref = env.winner(key(local));
  if (ref == nullptr) throw std::runtime_error("fixture record missing");
  return *ref;
}
inline fo4::forms::NpcGameplay decode_local(const fo4::env::Environment& env, std::uint32_t local) { return fo4::forms::decode_npc_gameplay(env, ref_of(env, local)); }
using EnvPtr = std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)>;
using GameplayPtr = std::unique_ptr<radicle_npc_gameplay, decltype(&radicle_npc_gameplay_free)>;
class NpcGameplayCApi : public ::testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() / ("radicle_npc_gameplay_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
  }
  void TearDown() override {
    env_.reset();
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }
  void load(std::vector<Rec> npcs) {
    const auto path = (root_ / "Base.esm").string();
    const auto bytes = build({}, 0x1, records_with(std::move(npcs)));
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.close();
    const char* paths[] = {path.c_str()};
    radicle_env* env = nullptr;
    ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK);
    env_.reset(env);
  }
  const radicle_record* winner(std::uint32_t local) {
    const radicle_record* record = nullptr;
    EXPECT_EQ(radicle_env_winner(env_.get(), radicle_form_key{"Base.esm", local}, &record), RADICLE_STATUS_OK);
    return record;
  }
  std::filesystem::path root_;
  EnvPtr env_{nullptr, radicle_env_destroy};
};
}  // namespace test_npc_gameplay_shared
