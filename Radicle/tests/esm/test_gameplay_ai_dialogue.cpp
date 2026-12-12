#include "npc_visual_fixture.hpp"

#include "fo4/c_api_dialogue.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_gameplay.h"
#include "fo4/environment/dialogue.hpp"
#include "fo4/forms/dialogue_read.hpp"
#include "fo4/forms/gameplay_rules.hpp"
#include "fo4/forms/leveled_list.hpp"
#include "fo4/forms/npc_gameplay.hpp"
#include "fo4/forms/spawn_rules.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using npc_visual_fixture::Bytes;
using npc_visual_fixture::Rec;
using npc_visual_fixture::build;
using npc_visual_fixture::key;
using npc_visual_fixture::make_env;
using npc_visual_fixture::words;
using npc_visual_fixture::zstr;

constexpr std::uint32_t k_owner_faction = 0xA00;
constexpr std::uint32_t k_location = 0xA01;
constexpr std::uint32_t k_eczn_full = 0xA02;
constexpr std::uint32_t k_eczn_short = 0xA03;
constexpr std::uint32_t k_trns_full = 0xA10;
constexpr std::uint32_t k_trns_base = 0xA11;
constexpr std::uint32_t k_trns_short = 0xA12;
constexpr std::uint32_t k_npc_creature = 0xA20;
constexpr std::uint32_t k_lvlc_nested = 0xA21;
constexpr std::uint32_t k_lvlc_top = 0xA22;
constexpr std::uint32_t k_npc_companion = 0xA30;
constexpr std::uint32_t k_kywd_happy = 0xA40;
constexpr std::uint32_t k_cpth_close = 0xA41;
constexpr std::uint32_t k_idle_speaker = 0xA42;
constexpr std::uint32_t k_idle_listener = 0xA43;
constexpr std::uint32_t k_info_mood = 0xA44;

Bytes eczn_data(std::uint32_t owner,
                std::uint32_t location,
                std::int8_t rank,
                std::int8_t min_level,
                std::uint8_t flags,
                std::int8_t max_level) {
  fo4::test::ByteWriter out;
  out.u32(owner);
  out.u32(location);
  out.u8(static_cast<std::uint8_t>(rank));
  out.u8(static_cast<std::uint8_t>(min_level));
  out.u8(flags);
  out.u8(static_cast<std::uint8_t>(max_level));
  return out.bytes;
}

Bytes trns_data(float px, float py, float pz,
                float rx, float ry, float rz,
                float scale,
                bool with_zoom,
                float zoom_min = 0.0f,
                float zoom_max = 0.0f) {
  fo4::test::ByteWriter out;
  out.f32(px);
  out.f32(py);
  out.f32(pz);
  out.f32(rx);
  out.f32(ry);
  out.f32(rz);
  out.f32(scale);
  if (with_zoom) {
    out.f32(zoom_min);
    out.f32(zoom_max);
  }
  return out.bytes;
}

Bytes lvlo_bytes(std::uint16_t level, std::uint32_t form_id, std::uint16_t count) {
  fo4::test::ByteWriter out;
  out.u16(level);
  out.u16(0);
  out.u32(form_id);
  out.u16(count);
  out.u8(0);
  out.u8(0);
  return out.bytes;
}

Bytes acbs_full(std::uint32_t flags, std::int16_t disposition, std::uint16_t bleedout_override) {
  fo4::test::ByteWriter out;
  out.u32(flags);
  out.u16(0);
  out.u16(10);
  out.u16(1);
  out.u16(50);
  out.u16(static_cast<std::uint16_t>(disposition));
  out.u16(0);
  out.u16(bleedout_override);
  out.u16(0);
  return out.bytes;
}

Bytes aidt_full(std::uint8_t aggression,
                std::uint8_t confidence,
                std::uint8_t energy,
                std::uint8_t morality,
                std::uint8_t mood,
                std::uint8_t assistance,
                std::uint8_t aggro_behavior,
                std::uint8_t aggro_unknown,
                std::uint32_t warn,
                std::uint32_t warn_attack,
                std::uint32_t attack,
                std::uint8_t no_slow_approach) {
  fo4::test::ByteWriter out;
  out.u8(aggression);
  out.u8(confidence);
  out.u8(energy);
  out.u8(morality);
  out.u8(mood);
  out.u8(assistance);
  out.u8(aggro_behavior);
  out.u8(aggro_unknown);
  out.u32(warn);
  out.u32(warn_attack);
  out.u32(attack);
  out.u8(no_slow_approach);
  return out.bytes;
}

Bytes trda_bytes(std::uint32_t emotion,
                 std::uint8_t number,
                 std::uint32_t sound,
                 std::uint8_t unknown,
                 std::uint16_t interrupt_percent,
                 std::int32_t cam_target,
                 std::int32_t cam_location) {
  fo4::test::ByteWriter out;
  out.u32(emotion);
  out.u8(number);
  out.u32(sound);
  out.u8(unknown);
  out.u16(interrupt_percent);
  out.u32(static_cast<std::uint32_t>(cam_target));
  out.u32(static_cast<std::uint32_t>(cam_location));
  return out.bytes;
}

Bytes u16_bytes(std::uint16_t value) {
  fo4::test::ByteWriter out;
  out.u16(value);
  return out.bytes;
}

struct ScopedTempPlugin {
  std::filesystem::path dir;
  std::filesystem::path path;

  explicit ScopedTempPlugin(const Bytes& content) {
    dir = std::filesystem::temp_directory_path() /
          ("radicle_gameplay_ai_dialogue_" +
           std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(dir);
    path = dir / "Base.esm";
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(content.data()),
               static_cast<std::streamsize>(content.size()));
  }

  ~ScopedTempPlugin() {
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
  }
};

std::vector<Rec> make_records() {
  std::vector<Rec> recs;
  recs.push_back(Rec{"FACT", k_owner_faction, {{"EDID", zstr("ZoneOwnerFact")}}});
  recs.push_back(Rec{"LCTN", k_location, {{"EDID", zstr("ZoneLoc")}}});
  recs.push_back(Rec{"ECZN", k_eczn_full,
                     {{"EDID", zstr("ZoneFull")},
                      {"DATA", eczn_data(k_owner_faction, k_location, -2, 5, 0x0Fu, 45)}}});
  recs.push_back(Rec{"ECZN", k_eczn_short,
                     {{"EDID", zstr("ZoneShort")},
                      {"DATA", words({0})}}});

  recs.push_back(Rec{"TRNS", k_trns_full,
                     {{"EDID", zstr("DialogueCamTrns")},
                      {"DATA", trns_data(1.5f, -2.25f, 3.0f, 0.1f, 0.2f, 0.3f, 1.25f, true, 0.5f, 2.5f)}}});
  recs.push_back(Rec{"TRNS", k_trns_base,
                     {{"EDID", zstr("BaseTrns")},
                      {"DATA", trns_data(4.0f, 5.0f, 6.0f, 0.0f, 0.0f, 0.0f, 1.0f, false)}}});
  recs.push_back(Rec{"TRNS", k_trns_short,
                     {{"EDID", zstr("ShortTrns")},
                      {"DATA", words({0, 1})}}});

  recs.push_back(Rec{"NPC_", k_npc_creature,
                     {{"EDID", zstr("DeathclawBase")},
                      {"ACBS", acbs_full(0u, 0, 0)}}});
  recs.push_back(Rec{"LVLC", k_lvlc_nested,
                     {{"EDID", zstr("NestedCreatures")},
                      {"LVLD", Bytes{std::byte{0}}},
                      {"LVLF", Bytes{std::byte{0x01}}},
                      {"LLCT", Bytes{std::byte{1}}},
                      {"LVLO", lvlo_bytes(1, k_npc_creature, 1)}}});
  recs.push_back(Rec{"LVLC", k_lvlc_top,
                     {{"EDID", zstr("TopCreatures")},
                      {"LVLD", Bytes{std::byte{0}}},
                      {"LVLF", Bytes{std::byte{0x01}}},
                      {"LLCT", Bytes{std::byte{1}}},
                      {"LVLO", lvlo_bytes(1, k_lvlc_nested, 1)}}});

  const std::uint32_t comp_flags =
      0x00000002u | 0x00000020u | 0x00000040u | 0x00000800u | 0x00008000u |
      0x00010000u | 0x02000000u | 0x08000000u | 0x40000000u | 0x80000000u;
  recs.push_back(Rec{"NPC_", k_npc_companion,
                     {{"EDID", zstr("CompanionNpc")},
                      {"ACBS", acbs_full(comp_flags, -15, 250)},
                      {"AIDT", aidt_full(1, 3, 75, 2, 4, 2, 1, 7, 512, 256, 128, 1)},
                      {"PTRN", words({k_trns_full})}}});

  recs.push_back(Rec{"KYWD", k_kywd_happy, {{"EDID", zstr("AnimFaceArchetypeHappy")}}});
  recs.push_back(Rec{"CPTH", k_cpth_close, {{"EDID", zstr("DialogueCameraClose")}}});
  recs.push_back(Rec{"IDLE", k_idle_speaker, {{"EDID", zstr("SpeakerIdle")}}});
  recs.push_back(Rec{"IDLE", k_idle_listener, {{"EDID", zstr("ListenerIdle")}}});
  recs.push_back(Rec{"INFO", k_info_mood,
                     {{"ENAM", words({0x00000001u})},
                      {"TRDA", trda_bytes(k_kywd_happy, 1, 0, 0x12, 85, -1, 3)},
                      {"NAM1", zstr("Glad to see you.")},
                      {"NAM2", zstr("Warm delivery")},
                      {"SNAM", words({k_idle_speaker})},
                      {"LNAM", words({k_idle_listener})},
                      {"TNAM", u16_bytes(40)},
                      {"SRAF", words({k_cpth_close})},
                      {"TRDA", trda_bytes(0xFFFFFFFFu, 2, 0, 0, 100, 0, -1)},
                      {"NAM1", zstr("Neutral line.")},
                      {"RNAM", zstr("Greet warmly")}}});
  return recs;
}

TEST(GameplayAiDialogue, DecodesLvlcAndEncounterZone) {
  const auto bytes = build({}, 0x1, make_records());
  const auto env = make_env({{"Base.esm", bytes}});

  const auto list = fo4::forms::decode_leveled_list(env.plugin(0), key(k_lvlc_top));
  ASSERT_EQ(list.entries.size(), 1u);
  EXPECT_EQ(list.entries[0].item, key(k_lvlc_nested));
  EXPECT_EQ(fo4::forms::spawn_base_kind_of(env, key(k_lvlc_top)), fo4::forms::SpawnBaseKind::leveled_npc);

  const auto picked = fo4::forms::pick_leveled(env, key(k_lvlc_top), 10, 42);
  ASSERT_EQ(picked.entries.size(), 1u);
  EXPECT_EQ(picked.entries[0], key(k_npc_creature));

  const auto zone = fo4::forms::decode_encounter_zone(env, *env.winner(key(k_eczn_full)));
  ASSERT_TRUE(zone.owner.has_value());
  EXPECT_EQ(*zone.owner, key(k_owner_faction));
  ASSERT_TRUE(zone.location.has_value());
  EXPECT_EQ(*zone.location, key(k_location));
  EXPECT_EQ(zone.rank, -2);
  EXPECT_EQ(zone.min_level, 5);
  EXPECT_EQ(zone.max_level, 45);
  EXPECT_EQ(zone.flags, 0x0Fu);
  EXPECT_TRUE(zone.never_resets());
  EXPECT_TRUE(zone.match_pc_below_min());
  EXPECT_TRUE(zone.disable_combat_boundary());
  EXPECT_TRUE(zone.is_workshop());

  EXPECT_THROW(fo4::forms::decode_encounter_zone(env, *env.winner(key(k_eczn_short))),
               fo4::forms::GameplayError);
}

TEST(GameplayAiDialogue, DecodesNpcAiBehaviorAndTransformRecords) {
  const auto bytes = build({}, 0x1, make_records());
  const auto env = make_env({{"Base.esm", bytes}});

  const auto behavior = fo4::forms::decode_npc_ai_behavior(env, *env.winner(key(k_npc_companion)));
  EXPECT_EQ(behavior.disposition_base, -15);
  EXPECT_EQ(behavior.bleedout_override, 250u);
  EXPECT_FALSE(behavior.affects_stealth_meter);
  EXPECT_TRUE(behavior.essential);
  EXPECT_TRUE(behavior.unique);
  EXPECT_TRUE(behavior.protected_actor);
  EXPECT_TRUE(behavior.player_protected);
  EXPECT_TRUE(behavior.invulnerable);
  EXPECT_TRUE(behavior.disable_non_combat_regen);
  EXPECT_TRUE(behavior.doesnt_bleed);
  EXPECT_TRUE(behavior.no_bleedout_recovery);
  EXPECT_TRUE(behavior.disable_combat);
  ASSERT_TRUE(behavior.preview_transform.has_value());
  EXPECT_EQ(*behavior.preview_transform, key(k_trns_full));
  ASSERT_TRUE(behavior.ai.has_value());
  EXPECT_EQ(behavior.ai->aggression, 1u);
  EXPECT_EQ(behavior.ai->confidence, 3u);
  EXPECT_EQ(behavior.ai->energy_level, 75u);
  EXPECT_EQ(behavior.ai->morality, 2u);
  EXPECT_EQ(behavior.ai->mood, 4u);
  EXPECT_EQ(behavior.ai->assistance, 2u);
  EXPECT_EQ(behavior.ai->aggro_radius_behavior, 1u);
  EXPECT_EQ(behavior.ai->aggro_unknown, 7u);
  EXPECT_EQ(behavior.ai->warn_radius, 512u);
  EXPECT_EQ(behavior.ai->warn_attack_radius, 256u);
  EXPECT_EQ(behavior.ai->attack_radius, 128u);
  EXPECT_TRUE(behavior.ai->has_no_slow_approach);
  EXPECT_EQ(behavior.ai->no_slow_approach, 1u);

  const auto trns_full = fo4::forms::decode_transform_record(*env.winner(key(k_trns_full)));
  EXPECT_FLOAT_EQ(trns_full.position_x, 1.5f);
  EXPECT_FLOAT_EQ(trns_full.position_y, -2.25f);
  EXPECT_FLOAT_EQ(trns_full.position_z, 3.0f);
  EXPECT_FLOAT_EQ(trns_full.scale, 1.25f);
  ASSERT_TRUE(trns_full.zoom_min.has_value());
  ASSERT_TRUE(trns_full.zoom_max.has_value());
  EXPECT_FLOAT_EQ(*trns_full.zoom_min, 0.5f);
  EXPECT_FLOAT_EQ(*trns_full.zoom_max, 2.5f);

  const auto trns_base = fo4::forms::decode_transform_record(*env.winner(key(k_trns_base)));
  EXPECT_FLOAT_EQ(trns_base.position_x, 4.0f);
  EXPECT_FALSE(trns_base.zoom_min.has_value());
  EXPECT_FALSE(trns_base.zoom_max.has_value());

  EXPECT_THROW(fo4::forms::decode_transform_record(*env.winner(key(k_trns_short))),
               fo4::forms::GameplayError);
}

TEST(GameplayAiDialogue, DecodesDialogueMoodCameraAndCAbi) {
  const auto bytes = build({}, 0x1, make_records());
  const ScopedTempPlugin plugin_file(bytes);
  const std::string path_str = plugin_file.path.string();
  const char* paths[] = {path_str.c_str()};

  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK);
  ASSERT_NE(env, nullptr);

  const radicle_record* rec = nullptr;
  ASSERT_EQ(radicle_env_winner(env, radicle_form_key{"Base.esm", k_eczn_full}, &rec), RADICLE_STATUS_OK);
  radicle_encounter_zone zone{};
  ASSERT_EQ(radicle_encounter_zone_decode(env, rec, &zone), RADICLE_STATUS_OK);
  EXPECT_EQ(zone.has_owner, 1u);
  EXPECT_EQ(zone.owner.local_id, k_owner_faction);
  EXPECT_EQ(zone.has_location, 1u);
  EXPECT_EQ(zone.location.local_id, k_location);
  EXPECT_EQ(zone.rank, -2);
  EXPECT_EQ(zone.min_level, 5);
  EXPECT_EQ(zone.max_level, 45);
  EXPECT_EQ(zone.never_resets, 1u);
  EXPECT_EQ(zone.match_pc_below_min, 1u);
  EXPECT_EQ(zone.disable_combat_boundary, 1u);
  EXPECT_EQ(zone.is_workshop, 1u);

  ASSERT_EQ(radicle_env_winner(env, radicle_form_key{"Base.esm", k_trns_full}, &rec), RADICLE_STATUS_OK);
  radicle_transform_record trns{};
  ASSERT_EQ(radicle_transform_decode(env, rec, &trns), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(trns.position_x, 1.5f);
  EXPECT_FLOAT_EQ(trns.scale, 1.25f);
  EXPECT_EQ(trns.has_zoom_min, 1u);
  EXPECT_FLOAT_EQ(trns.zoom_min, 0.5f);
  EXPECT_EQ(trns.has_zoom_max, 1u);
  EXPECT_FLOAT_EQ(trns.zoom_max, 2.5f);

  ASSERT_EQ(radicle_env_winner(env, radicle_form_key{"Base.esm", k_npc_companion}, &rec), RADICLE_STATUS_OK);
  radicle_npc_ai_behavior npc{};
  ASSERT_EQ(radicle_npc_ai_behavior_decode(env, rec, &npc), RADICLE_STATUS_OK);
  EXPECT_EQ(npc.affects_stealth_meter, 0u);
  EXPECT_EQ(npc.player_protected, 1u);
  EXPECT_EQ(npc.disable_non_combat_regen, 1u);
  EXPECT_EQ(npc.has_ai_data, 1u);
  EXPECT_EQ(npc.mood, 4u);
  EXPECT_EQ(npc.warn_radius, 512u);
  EXPECT_EQ(npc.has_no_slow_approach, 1u);
  EXPECT_EQ(npc.no_slow_approach, 1u);
  EXPECT_EQ(npc.has_preview_transform, 1u);
  EXPECT_EQ(npc.preview_transform.local_id, k_trns_full);

  ASSERT_EQ(radicle_env_winner(env, radicle_form_key{"Base.esm", k_info_mood}, &rec), RADICLE_STATUS_OK);
  const radicle_dialogue_info_presentation* pres = nullptr;
  ASSERT_EQ(radicle_dialogue_info_presentation_decode(env, rec, &pres), RADICLE_STATUS_OK);
  ASSERT_NE(pres, nullptr);
  EXPECT_STREQ(pres->prompt.text, "Greet warmly");
  ASSERT_EQ(pres->response_count, 2u);
  EXPECT_EQ(pres->responses[0].number, 1u);
  EXPECT_EQ(pres->responses[0].has_emotion, 1u);
  EXPECT_EQ(pres->responses[0].emotion.local_id, k_kywd_happy);
  EXPECT_EQ(pres->responses[0].emotion_raw, k_kywd_happy);
  EXPECT_STREQ(pres->responses[0].emotion_editor_id, "AnimFaceArchetypeHappy");
  EXPECT_EQ(pres->responses[0].interrupt_percent, 85u);
  EXPECT_EQ(pres->responses[0].has_idle_interrupt_percent, 1u);
  EXPECT_EQ(pres->responses[0].idle_interrupt_percent, 40u);
  EXPECT_EQ(pres->responses[0].camera_target_alias, -1);
  EXPECT_EQ(pres->responses[0].camera_location_alias, 3);
  EXPECT_EQ(pres->responses[0].has_camera_path, 1u);
  EXPECT_EQ(pres->responses[0].camera_path.local_id, k_cpth_close);
  EXPECT_EQ(pres->responses[0].has_speaker_idle, 1u);
  EXPECT_EQ(pres->responses[0].speaker_idle.local_id, k_idle_speaker);
  EXPECT_EQ(pres->responses[0].has_listener_idle, 1u);
  EXPECT_EQ(pres->responses[0].listener_idle.local_id, k_idle_listener);
  EXPECT_STREQ(pres->responses[0].text.text, "Glad to see you.");
  EXPECT_STREQ(pres->responses[0].script_notes, "Warm delivery");

  EXPECT_EQ(pres->responses[1].has_emotion, 0u);
  EXPECT_EQ(pres->responses[1].emotion_raw, 0xFFFFFFFFu);
  EXPECT_EQ(pres->responses[1].emotion_editor_id, nullptr);
  EXPECT_EQ(pres->responses[1].has_camera_path, 0u);

  radicle_dialogue_info_presentation_free(pres);
  radicle_env_destroy(env);
}

}  // namespace
