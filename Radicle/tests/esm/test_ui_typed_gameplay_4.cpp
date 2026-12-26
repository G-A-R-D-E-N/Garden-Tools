#include "esm_test_helpers.hpp"
#include "fo4/c_api_gameplay.h"
#include "fo4/c_api_records.h"
#include "fo4/c_api_sound.h"
#include "fo4/environment/gameplay_systems.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>

namespace sec_test_gameplay_systems {
namespace {
using Sub = std::pair<std::string, std::vector<std::byte>>;
struct Rec {
  std::string signature;
  std::uint32_t id;
  std::vector<Sub> subs;
  std::uint16_t version{131};
  std::vector<Rec> topic_children{};
  std::uint32_t flags{0};
};
std::vector<std::byte> u32_bytes(std::initializer_list<std::uint32_t> values) {
  fo4::test::ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}
std::vector<std::byte> u16_bytes(std::initializer_list<std::uint16_t> values) {
  fo4::test::ByteWriter out;
  for (const auto value : values) out.u16(value);
  return out.bytes;
}
std::vector<std::byte> f32_bytes(std::initializer_list<float> values) {
  fo4::test::ByteWriter out;
  for (const auto value : values) out.f32(value);
  return out.bytes;
}
std::vector<std::byte> zstr(const char* value) {
  fo4::test::ByteWriter out;
  out.raw(value);
  out.u8(0);
  return out.bytes;
}
std::string u32_label(std::uint32_t value) {
  std::string label(4, '\0');
  label[0] = static_cast<char>(value & 0xFFu);
  label[1] = static_cast<char>((value >> 8) & 0xFFu);
  label[2] = static_cast<char>((value >> 16) & 0xFFu);
  label[3] = static_cast<char>((value >> 24) & 0xFFu);
  return label;
}
std::vector<std::byte> make_acbs(std::uint32_t flags, std::int16_t disposition, std::uint16_t bleedout_override) {
  fo4::test::ByteWriter out;
  out.u32(flags);
  out.u16(0);
  out.u16(0);
  out.u16(10);
  out.u16(0);
  out.u16(static_cast<std::uint16_t>(disposition));
  out.u16(0);
  out.u16(bleedout_override);
  out.u16(0);
  return out.bytes;
}
std::vector<std::byte> make_bpnd(float damage_mult, std::uint8_t flags, std::uint8_t part_type, std::uint8_t health_pct, std::uint32_t avif_id,
                                 std::uint8_t to_hit_chance, std::uint8_t expl_chance, std::uint8_t dismember_chance, std::uint8_t seg_idx) {
  fo4::test::ByteWriter out;
  out.f32(damage_mult);
  for (std::size_t i = 4; i < 64; ++i) out.u8(0);
  out.u8(flags);
  out.u8(part_type);
  out.u8(health_pct);
  out.u32(avif_id);
  out.u8(to_hit_chance);
  out.u8(expl_chance);
  out.u8(dismember_chance);
  for (std::size_t i = 74; i < 78; ++i) out.u8(0);
  out.u8(seg_idx);
  for (std::size_t i = 79; i < 101; ++i) out.u8(0);
  return out.bytes;
}
std::vector<std::byte> make_trda(std::uint32_t emotion_id, std::uint8_t number, std::uint32_t sound_id) {
  fo4::test::ByteWriter out;
  out.u32(emotion_id);
  out.u8(number);
  out.u32(sound_id);
  out.u8(0);
  out.u16(0);
  out.i32(-1);
  out.i32(-1);
  return out.bytes;
}
class GameplaySystemsTest : public testing::Test {
protected:
  void SetUp() override {
    root = std::filesystem::temp_directory_path() / ("radicle_gameplay_systems_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    path = root / "GameplaySystems.esm";
  }
  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
  }
  void write_plugin(const std::vector<Rec>& records) {
    fo4::test::ByteWriter out;
    const auto header = fo4::test::begin_record(out, "TES4", 1, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(static_cast<std::uint32_t>(records.size()));
    hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, header);
    for (const auto& rec : records) {
      const auto group = fo4::test::begin_group(out, rec.signature, 0);
      const auto r = fo4::test::begin_record(out, rec.signature, rec.flags, rec.id, rec.version);
      for (const auto& [tag, bytes] : rec.subs) fo4::test::write_subrecord(out, tag, bytes);
      fo4::test::end_record(out, r);
      if (!rec.topic_children.empty()) {
        const auto topic_group = fo4::test::begin_group(out, u32_label(rec.id), 7);
        for (const auto& child : rec.topic_children) {
          const auto cr = fo4::test::begin_record(out, child.signature, 0, child.id, child.version);
          for (const auto& [tag, bytes] : child.subs) fo4::test::write_subrecord(out, tag, bytes);
          fo4::test::end_record(out, cr);
        }
        fo4::test::end_group(out, topic_group);
      }
      fo4::test::end_group(out, group);
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
  }
  fo4::env::Environment load_env() const {
    const std::filesystem::path paths[] = {path};
    return fo4::env::Environment::load(paths);
  }
  const fo4::env::RecordRef& record(const fo4::env::Environment& env, std::uint32_t id) const {
    return *env.winner(fo4::FormKey{fo4::PluginKey::from_filename("GameplaySystems.esm"), fo4::LocalFormId{id}});
  }
  radicle_env* load_c_env() const {
    const auto utf8 = path.string();
    const char* paths[] = {utf8.c_str()};
    radicle_env* abi = nullptr;
    EXPECT_EQ(radicle_env_load(paths, 1, &abi), RADICLE_STATUS_OK);
    return abi;
  }
  const radicle_record* winner_c(radicle_env* abi, std::uint32_t id) const {
    const radicle_record* handle = nullptr;
    EXPECT_EQ(radicle_env_winner(abi, radicle_form_key{"GameplaySystems.esm", id}, &handle), RADICLE_STATUS_OK);
    return handle;
  }
  std::filesystem::path root;
  std::filesystem::path path;
};
TEST_F(GameplaySystemsTest, CompanionAffinityAndNpcMetadataDecode) {
  fo4::test::ByteWriter snam;
  snam.u32(0x810);
  snam.u8(2);
  snam.u8(0);
  snam.u8(0);
  snam.u8(0);
  fo4::test::ByteWriter prps;
  prps.u32(0x801);
  prps.f32(250.0f);
  write_plugin({
      {"AVIF", 0x801, {{"EDID", zstr("CA_affinity")}, {"FULL", zstr("Companion Affinity")}, {"DESC", zstr("Tracks companion approval")}, {"ANAM", zstr("AFF")},
        {"AVFL", u32_bytes({0x00000404u})}, {"NAM0", u32_bytes({8u})}, {"NAM1", f32_bytes({0.0f})}, {"ENUM", zstr("Neutral")}, {"ENUM", zstr("Idolized")}}},
      {"GMST", 0x802, {{"EDID", zstr("fCompanionAffinityIdolized")}, {"DATA", f32_bytes({900.0f})}}},
      {"GMST", 0x803, {{"EDID", zstr("fCommandModeMaxDistance")}, {"DATA", f32_bytes({3000.0f})}}},
      {"FACT", 0x810, {{"EDID", zstr("CurrentCompanionFaction")}}}, {"KYWD", 0x811, {{"EDID", zstr("ActorTypeCompanion")}}}, {"NPC_", 0x820,
       {{"EDID", zstr("CompanionPiper")}, {"ACBS", make_acbs(0x40000822u, 35, 15)}, {"VTCK", u32_bytes({0x830})}, {"CNAM", u32_bytes({0x831})},
        {"DOFT", u32_bytes({0x832})}, {"SPOR", u32_bytes({0x833})}, {"ECOR", u32_bytes({0x834})}, {"PKID", u32_bytes({0x835})}, {"KWDA", u32_bytes({0x811})},
        {"SNAM", snam.bytes}, {"PRPS", prps.bytes}}}, });
  const auto env = load_env();
  const auto av = fo4::env::decode_actor_value_info(env, record(env, 0x801));
  ASSERT_TRUE(av.abbreviation.has_value());
  EXPECT_EQ(*av.abbreviation, "AFF");
  ASSERT_TRUE(av.flags.has_value());
  EXPECT_EQ(*av.flags, 0x00000404u);
  ASSERT_TRUE(av.av_type.has_value());
  EXPECT_EQ(*av.av_type, 8u);
  EXPECT_EQ(av.enum_names.size(), 2u);
  const auto cfg = fo4::env::decode_companion_affinity_config(env);
  EXPECT_FLOAT_EQ(cfg.threshold_idolized, 900.0f);
  EXPECT_FLOAT_EQ(cfg.command_max_distance, 3000.0f);
  EXPECT_NE(cfg.gmst_override_mask, 0u);
  EXPECT_EQ(fo4::env::classify_companion_affinity(950.0f, cfg), fo4::env::CompanionAffinityTier::idolized);
  EXPECT_EQ(fo4::env::classify_companion_affinity(-600.0f, cfg), fo4::env::CompanionAffinityTier::hated);
  const auto npc = fo4::env::decode_npc_companion_metadata(env, record(env, 0x820));
  EXPECT_TRUE(npc.essential);
  EXPECT_TRUE(npc.unique);
  EXPECT_TRUE(npc.protected_actor);
  EXPECT_TRUE(npc.no_bleedout_recovery);
  EXPECT_TRUE(npc.is_companion_candidate);
  EXPECT_EQ(npc.disposition_base, 35);
  EXPECT_EQ(npc.bleedout_override, 15u);
  ASSERT_EQ(npc.factions.size(), 1u);
  EXPECT_EQ(npc.factions[0].rank, 2);
  ASSERT_EQ(npc.properties.size(), 1u);
  EXPECT_FLOAT_EQ(npc.properties[0].value, 250.0f);
  auto* abi = load_c_env();
  ASSERT_NE(abi, nullptr);
  const radicle_actor_value_info* c_av = nullptr;
  ASSERT_EQ(radicle_actor_value_info_decode(abi, winner_c(abi, 0x801), &c_av), RADICLE_STATUS_OK);
  ASSERT_NE(c_av, nullptr);
  EXPECT_STREQ(c_av->abbreviation, "AFF");
  EXPECT_EQ(c_av->enum_name_count, 2u);
  radicle_actor_value_info_free(c_av);
  radicle_companion_affinity_config c_cfg{};
  ASSERT_EQ(radicle_companion_affinity_config_decode(abi, &c_cfg), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(c_cfg.threshold_idolized, 900.0f);
  radicle_companion_affinity_tier c_tier = RADICLE_COMPANION_AFFINITY_NEUTRAL;
  ASSERT_EQ(radicle_companion_affinity_classify(950.0f, &c_cfg, &c_tier), RADICLE_STATUS_OK);
  EXPECT_EQ(c_tier, RADICLE_COMPANION_AFFINITY_IDOLIZED);
  const radicle_npc_companion_metadata* c_npc = nullptr;
  ASSERT_EQ(radicle_npc_companion_metadata_decode(abi, winner_c(abi, 0x820), &c_npc), RADICLE_STATUS_OK);
  ASSERT_NE(c_npc, nullptr);
  EXPECT_EQ(c_npc->essential, 1u);
  EXPECT_EQ(c_npc->is_companion_candidate, 1u);
  EXPECT_EQ(c_npc->bleedout_override, 15u);
  EXPECT_EQ(c_npc->package_count, 1u);
  EXPECT_EQ(c_npc->faction_count, 1u);
  EXPECT_EQ(c_npc->property_count, 1u);
  radicle_npc_companion_metadata_free(c_npc);
  radicle_env_destroy(abi);
}
TEST_F(GameplaySystemsTest, VatsConfigCurvesAndBodyPartsDecode) {
  write_plugin({
      {"GMST", 0x801, {{"EDID", zstr("fVATSMaxChance")}, {"DATA", f32_bytes({95.0f})}}},
      {"GMST", 0x802, {{"EDID", zstr("fVATSCritDamageMult")}, {"DATA", f32_bytes({2.5f})}}}, {"BPTD", 0x810, {{"BPTN", zstr("Head")}, {"BPNN", zstr("HEAD")},
        {"BPNT", zstr("VATS_Head")}, {"BPND", make_bpnd(2.0f, 0x2Bu, 1u, 30u, 0x899u, 65u, 40u, 10u, 2u)}, {"BPTN", zstr("Root")}, {"BPNN", zstr("NPC Root")},
        {"BPND", make_bpnd(1.0f, 0x00u, 18u, 100u, 0u, 0u, 0u, 0u, 0u)}}}, });
  const auto env = load_env();
  const auto cfg = fo4::env::decode_vats_config(env);
  EXPECT_FLOAT_EQ(cfg.max_chance, 95.0f);
  EXPECT_FLOAT_EQ(cfg.crit_damage_mult, 2.5f);
  EXPECT_NE(cfg.gmst_override_mask, 0u);
  const float hit = fo4::env::vats_compute_hit_chance(cfg, 1000.0f, 500.0f, 65.0f, 5, 1.0f);
  EXPECT_GT(hit, 65.0f);
  EXPECT_LE(hit, 95.0f);
  EXPECT_FLOAT_EQ(fo4::env::vats_compute_hit_chance(cfg, 1000.0f, 9999.0f, 65.0f, 5, 1.0f), 0.0f);
  EXPECT_FLOAT_EQ(fo4::env::vats_compute_ap_cost(cfg, 25.0f, 0.8f, false), 20.0f);
  EXPECT_FLOAT_EQ(fo4::env::vats_compute_crit_fill(cfg, 10, 1.0f), 20.0f);
  EXPECT_FLOAT_EQ(fo4::env::vats_compute_limb_damage(cfg, 40.0f, 2.0f, true, 1.0f), 200.0f);
  const auto bptd = fo4::env::decode_vats_body_parts(env, record(env, 0x810));
  ASSERT_EQ(bptd.parts.size(), 2u);
  EXPECT_TRUE(bptd.parts[0].is_vats_targetable);
  EXPECT_TRUE(bptd.parts[0].severable);
  EXPECT_TRUE(bptd.parts[0].explodable);
  EXPECT_TRUE(bptd.parts[0].on_cripple);
  EXPECT_EQ(bptd.parts[0].to_hit_chance, 65u);
  EXPECT_FLOAT_EQ(bptd.parts[0].damage_mult, 2.0f);
  EXPECT_FALSE(bptd.parts[1].is_vats_targetable);
  auto* abi = load_c_env();
  ASSERT_NE(abi, nullptr);
  radicle_vats_config c_cfg{};
  ASSERT_EQ(radicle_vats_config_decode(abi, &c_cfg), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(c_cfg.crit_damage_mult, 2.5f);
  float c_hit = 0.0f;
  ASSERT_EQ(radicle_vats_compute_hit_chance(&c_cfg, 1000.0f, 500.0f, 65.0f, 5, 1.0f, &c_hit), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(c_hit, hit);
  float c_ap = 0.0f;
  ASSERT_EQ(radicle_vats_compute_ap_cost(&c_cfg, 25.0f, 0.8f, 0u, &c_ap), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(c_ap, 20.0f);
  float c_crit = 0.0f;
  ASSERT_EQ(radicle_vats_compute_crit_fill(&c_cfg, 10, 1.0f, &c_crit), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(c_crit, 20.0f);
  float c_dmg = 0.0f;
  ASSERT_EQ(radicle_vats_compute_limb_damage(&c_cfg, 40.0f, 2.0f, 1u, 1.0f, &c_dmg), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(c_dmg, 200.0f);
  const radicle_vats_body_part_list* c_parts = nullptr;
  ASSERT_EQ(radicle_vats_body_parts_decode(abi, winner_c(abi, 0x810), &c_parts), RADICLE_STATUS_OK);
  ASSERT_NE(c_parts, nullptr);
  ASSERT_EQ(c_parts->part_count, 2u);
  EXPECT_EQ(c_parts->parts[0].is_vats_targetable, 1u);
  EXPECT_STREQ(c_parts->parts[0].vats_target, "VATS_Head");
  EXPECT_EQ(c_parts->parts[1].is_vats_targetable, 0u);
  radicle_vats_body_parts_free(c_parts);
  radicle_env_destroy(abi);
}
TEST_F(GameplaySystemsTest, CombatGrenadeConfigReadsPluginOverrides) {
  write_plugin({
      {"GMST", 0x821, {{"EDID", zstr("fCombatRangedGrenadeThrowDelay")}, {"DATA", f32_bytes({9.0f})}}},
      {"GMST", 0x822, {{"EDID", zstr("fCombatInventoryGrenadeEquipRange")}, {"DATA", f32_bytes({640.0f})}}},
  });
  const auto env = load_env();
  const auto cfg = fo4::env::decode_combat_grenade_config(env);
  EXPECT_FLOAT_EQ(cfg.throw_delay, 9.0f);
  EXPECT_FLOAT_EQ(cfg.inventory_equip_range, 640.0f);
  EXPECT_FLOAT_EQ(cfg.throw_chance_min, 0.0f);
  EXPECT_FLOAT_EQ(cfg.throw_chance_max, 0.05f);
  EXPECT_FLOAT_EQ(cfg.throw_group_delay, 5.0f);
  EXPECT_FLOAT_EQ(cfg.throw_minimum_range, 512.0f);
  EXPECT_FLOAT_EQ(cfg.throw_unreachable_delay, 2.5f);
  EXPECT_EQ(cfg.gmst_override_mask, (1u << 2) | (1u << 6));
  auto* abi = load_c_env();
  ASSERT_NE(abi, nullptr);
  radicle_combat_grenade_config c_cfg{};
  ASSERT_EQ(radicle_combat_grenade_config_decode(abi, &c_cfg), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(c_cfg.throw_delay, 9.0f);
  EXPECT_FLOAT_EQ(c_cfg.inventory_equip_range, 640.0f);
  EXPECT_FLOAT_EQ(c_cfg.throw_unreachable_delay, 2.5f);
  EXPECT_EQ(c_cfg.gmst_override_mask, cfg.gmst_override_mask);
  radicle_env_destroy(abi);
  EXPECT_EQ(radicle_combat_grenade_config_decode(nullptr, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}
TEST_F(GameplaySystemsTest, CombatGrenadeConfigIgnoresDeletedGmst) {
  write_plugin({
      {"GMST", 0x824, {{"EDID", zstr("fCombatRangedGrenadeThrowDelay")}, {"DATA", f32_bytes({9.0f})}}, 131, {}, 0x20},
  });
  const auto env = load_env();
  const auto cfg = fo4::env::decode_combat_grenade_config(env);
  EXPECT_FLOAT_EQ(cfg.throw_delay, 7.5f);
  EXPECT_EQ(cfg.gmst_override_mask, 0u);
  auto* abi = load_c_env();
  ASSERT_NE(abi, nullptr);
  radicle_combat_grenade_config c_cfg{};
  ASSERT_EQ(radicle_combat_grenade_config_decode(abi, &c_cfg), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(c_cfg.throw_delay, 7.5f);
  EXPECT_EQ(c_cfg.gmst_override_mask, 0u);
  radicle_env_destroy(abi);
}
TEST_F(GameplaySystemsTest, GmstFloatUsesTheWinningRecord) {
  write_plugin({
      {"GMST", 0x801, {{"EDID", zstr("fVATSMaxChance")}, {"DATA", f32_bytes({80.0f})}}},
      {"GMST", 0x824, {{"EDID", zstr("fCombatRangedGrenadeThrowDelay")}, {"DATA", f32_bytes({9.0f})}}},
  });
  fo4::test::ByteWriter out;
  const auto header = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", zstr("GameplaySystems.esm"));
  fo4::test::write_subrecord(out, "DATA", std::vector<std::byte>(8, std::byte{0}));
  fo4::test::end_record(out, header);
  const auto group = fo4::test::begin_group(out, "GMST", 0);
  for (const std::uint32_t id : {0x801u, 0x824u}) {
    const auto deleted = fo4::test::begin_record(out, "GMST", 0x20, id, 131);
    fo4::test::end_record(out, deleted);
  }
  fo4::test::end_group(out, group);
  const auto patch = root / "Patch.esp";
  std::ofstream(patch, std::ios::binary)
      .write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
  const std::filesystem::path paths[] = {path, patch};
  const auto env = fo4::env::Environment::load(paths);
  const auto grenade = fo4::env::decode_combat_grenade_config(env);
  EXPECT_FLOAT_EQ(grenade.throw_delay, 7.5f);
  EXPECT_EQ(grenade.gmst_override_mask, 0u);
  const auto vats = fo4::env::decode_vats_config(env);
  EXPECT_FLOAT_EQ(vats.max_chance, fo4::env::VatsConfig{}.max_chance);
  EXPECT_EQ(vats.gmst_override_mask, 0u);
}
TEST_F(GameplaySystemsTest, CombatGrenadeConfigFallsBackToEngineDefaults) {
  write_plugin({
      {"GMST", 0x823, {{"EDID", zstr("fUnrelatedSetting")}, {"DATA", f32_bytes({3.0f})}}},
  });
  const auto env = load_env();
  const auto cfg = fo4::env::decode_combat_grenade_config(env);
  EXPECT_FLOAT_EQ(cfg.throw_chance_min, 0.0f);
  EXPECT_FLOAT_EQ(cfg.throw_chance_max, 0.05f);
  EXPECT_FLOAT_EQ(cfg.throw_delay, 7.5f);
  EXPECT_FLOAT_EQ(cfg.throw_group_delay, 5.0f);
  EXPECT_FLOAT_EQ(cfg.throw_minimum_range, 512.0f);
  EXPECT_FLOAT_EQ(cfg.throw_unreachable_delay, 2.5f);
  EXPECT_FLOAT_EQ(cfg.inventory_equip_range, 512.0f);
  EXPECT_EQ(cfg.gmst_override_mask, 0u);
  auto* abi = load_c_env();
  ASSERT_NE(abi, nullptr);
  radicle_combat_grenade_config c_cfg{};
  ASSERT_EQ(radicle_combat_grenade_config_decode(abi, &c_cfg), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(c_cfg.throw_delay, 7.5f);
  EXPECT_FLOAT_EQ(c_cfg.inventory_equip_range, 512.0f);
  EXPECT_EQ(c_cfg.gmst_override_mask, 0u);
  radicle_env_destroy(abi);
}
TEST_F(GameplaySystemsTest, WorkshopRecipeStaticKeywordAndBudgetDecode) {
  fo4::test::ByteWriter fvpa;
  fvpa.u32(0x840);
  fvpa.u32(4);
  fvpa.u32(0x841);
  fvpa.u32(2);
  fo4::test::ByteWriter obnd;
  obnd.u16(static_cast<std::uint16_t>(-64));
  obnd.u16(static_cast<std::uint16_t>(-64));
  obnd.u16(0);
  obnd.u16(64);
  obnd.u16(64);
  obnd.u16(128);
  fo4::test::ByteWriter stat_dnam;
  stat_dnam.f32(45.0f);
  stat_dnam.u32(0x850);
  fo4::test::ByteWriter prps;
  prps.u32(0x851);
  prps.f32(5.0f);
  fo4::test::ByteWriter cnam;
  cnam.u8(255);
  cnam.u8(128);
  cnam.u8(32);
  cnam.u8(255);
  write_plugin({
      {"GMST", 0x801, {{"EDID", zstr("iWorkshopMaxTriangles")}, {"DATA", u32_bytes({500000u})}}},
      {"GMST", 0x802, {{"EDID", zstr("iWorkshopMaxDraws")}, {"DATA", u32_bytes({500u})}}}, {"KYWD", 0x810, {{"EDID", zstr("WorkshopMenuWood")},
        {"FULL", zstr("Wood")}, {"DNAM", zstr("Wood structures")}, {"NNAM", zstr("WoodLegacy")}, {"CNAM", cnam.bytes}, {"TNAM", u32_bytes({9u})}}},
      {"KYWD", 0x811, {{"EDID", zstr("WorkshopWorkbenchKeyword")}}}, {"KYWD", 0x812, {{"EDID", zstr("WorkshopScrapRecipe")}}},
      {"KYWD", 0x813, {{"EDID", zstr("WorkshopUnscrappable")}}}, {"KYWD", 0x814, {{"EDID", zstr("WorkshopCanBePowered")}}},
      {"KYWD", 0x815, {{"EDID", zstr("WorkshopSnapNode")}}}, {"STAT", 0x820, {{"EDID", zstr("ShackFloor01")}, {"OBND", obnd.bytes},
        {"MODL", zstr("SetDressing\\Workshop\\ShackFloor01.nif")}, {"DNAM", stat_dnam.bytes}, {"PTRN", u32_bytes({0x852})},
        {"KWDA", u32_bytes({0x813, 0x814, 0x815})}, {"PRPS", prps.bytes}}}, {"COBJ", 0x830, {{"EDID", zstr("co_Workshop_ShackFloor01")},
        {"BNAM", u32_bytes({0x811})}, {"CNAM", u32_bytes({0x820})}, {"FNAM", u32_bytes({0x810})}, {"FVPA", fvpa.bytes}, {"NAM1", u16_bytes({1u})},
        {"NAM3", u16_bytes({10u})}, {"DESC", zstr("Wooden floor tile")}}}, {"COBJ", 0x831, {{"EDID", zstr("co_Scrap_Tire")}, {"BNAM", u32_bytes({0x812})},
        {"FVPA", fvpa.bytes}}}, });
  const auto env = load_env();
  const auto build = fo4::env::decode_workshop_recipe(env, record(env, 0x830));
  EXPECT_EQ(build.kind, fo4::env::WorkshopRecipeKind::build);
  ASSERT_EQ(build.components.size(), 2u);
  EXPECT_EQ(build.components[0].count, 4u);
  ASSERT_EQ(build.category_keywords.size(), 1u);
  const auto scrap = fo4::env::decode_workshop_recipe(env, record(env, 0x831));
  EXPECT_EQ(scrap.kind, fo4::env::WorkshopRecipeKind::scrap);
  const auto st = fo4::env::decode_workshop_static(env, record(env, 0x820));
  EXPECT_FALSE(st.can_scrap);
  EXPECT_TRUE(st.can_store);
  EXPECT_TRUE(st.can_move);
  EXPECT_TRUE(st.can_be_powered);
  EXPECT_TRUE(st.has_snap_behavior);
  ASSERT_TRUE(st.max_angle.has_value());
  EXPECT_FLOAT_EQ(*st.max_angle, 45.0f);
  const auto kw = fo4::env::decode_workshop_keyword(env, record(env, 0x810));
  ASSERT_TRUE(kw.editor_id.has_value());
  EXPECT_EQ(*kw.editor_id, "WorkshopMenuWood");
  ASSERT_TRUE(kw.keyword_type.has_value());
  EXPECT_EQ(*kw.keyword_type, 9u);
  const auto budget = fo4::env::decode_workshop_budget(env, 250000u, 600u);
  EXPECT_EQ(budget.max_triangles, 500000u);
  EXPECT_EQ(budget.max_draws, 500u);
  EXPECT_TRUE(budget.over_budget);
  EXPECT_FLOAT_EQ(budget.percent_used, 120.0f);
  auto* abi = load_c_env();
  ASSERT_NE(abi, nullptr);
  const radicle_workshop_recipe* c_recipe = nullptr;
  ASSERT_EQ(radicle_workshop_recipe_decode(abi, winner_c(abi, 0x830), &c_recipe), RADICLE_STATUS_OK);
  ASSERT_NE(c_recipe, nullptr);
  EXPECT_EQ(c_recipe->kind, RADICLE_WORKSHOP_RECIPE_BUILD);
  EXPECT_EQ(c_recipe->component_count, 2u);
  EXPECT_EQ(c_recipe->category_keyword_count, 1u);
  radicle_workshop_recipe_free(c_recipe);
  const radicle_workshop_static_info* c_stat = nullptr;
  ASSERT_EQ(radicle_workshop_static_decode(abi, winner_c(abi, 0x820), &c_stat), RADICLE_STATUS_OK);
  ASSERT_NE(c_stat, nullptr);
  EXPECT_EQ(c_stat->can_scrap, 0u);
  EXPECT_EQ(c_stat->can_be_powered, 1u);
  EXPECT_EQ(c_stat->has_snap_behavior, 1u);
  EXPECT_EQ(c_stat->property_count, 1u);
  radicle_workshop_static_free(c_stat);
  const radicle_workshop_keyword_info* c_kw = nullptr;
  ASSERT_EQ(radicle_workshop_keyword_decode(abi, winner_c(abi, 0x810), &c_kw), RADICLE_STATUS_OK);
  ASSERT_NE(c_kw, nullptr);
  EXPECT_STREQ(c_kw->editor_id, "WorkshopMenuWood");
  EXPECT_EQ(c_kw->has_color, 1);
  EXPECT_EQ(c_kw->color_rgba[0], 255u);
  radicle_workshop_keyword_free(c_kw);
  radicle_workshop_budget c_budget{};
  ASSERT_EQ(radicle_workshop_budget_decode(abi, 250000u, 250u, &c_budget), RADICLE_STATUS_OK);
  EXPECT_EQ(c_budget.over_budget, 0u);
  EXPECT_FLOAT_EQ(c_budget.percent_used, 50.0f);
  radicle_env_destroy(abi);
}
TEST_F(GameplaySystemsTest, RadioReceiverAndStationPlaylistDecode) {
  fo4::test::ByteWriter xrdo;
  xrdo.f32(98.0f);
  xrdo.f32(500.0f);
  xrdo.f32(1500.0f);
  xrdo.u32(0u);
  fo4::test::ByteWriter refr_data;
  refr_data.f32(10.0f);
  refr_data.f32(20.0f);
  refr_data.f32(30.0f);
  refr_data.f32(0.0f);
  refr_data.f32(0.0f);
  refr_data.f32(1.5f);
  fo4::test::ByteWriter qust_dnam;
  qust_dnam.u16(0x0011u);
  qust_dnam.u8(50u);
  qust_dnam.u8(0u);
  qust_dnam.u32(0u);
  qust_dnam.u32(0u);
  fo4::test::ByteWriter scen_radio_action_type;
  scen_radio_action_type.u16(6u);
  write_plugin({
      {"ACTI", 0x810, {{"EDID", zstr("RadioDiamondCityTransmitter")}, {"FULL", zstr("Diamond City Radio")}, {"MODL", zstr("SetDressing\\Radio\\Radio01.nif")},
        {"FNAM", u16_bytes({0x0010u})}, {"RADR", u32_bytes({0x815})}, {"SNAM", u32_bytes({0x816})}}}, {"REFR", 0x811, {{"NAME", u32_bytes({0x810})},
        {"DATA", refr_data.bytes}, {"XSCL", f32_bytes({1.25f})}, {"XRDO", xrdo.bytes}}}, {"QUST", 0x820, {{"EDID", zstr("RadioDiamondCity")},
        {"FULL", zstr("Diamond City Radio")}, {"DNAM", qust_dnam.bytes}}}, {"SCEN", 0x821, {{"EDID", zstr("RadioDCRScene01")},
        {"ANAM", scen_radio_action_type.bytes}, {"ANAM", {}}, {"PNAM", u32_bytes({0x820})}}}, {"DIAL", 0x830,
       {{"EDID", zstr("RadioDCRPlaylist")}, {"QNAM", u32_bytes({0x820})}}, 131, {
           {"INFO", 0x831, {{"ENAM", u16_bytes({0x0002u, 0u})}, {"ANAM", u32_bytes({0x840})}, {"TRDA", make_trda(0u, 1u, 0x841u)},
             {"NAM1", zstr("Hey everyone, this is Travis.")}}}, {"INFO", 0x832, {{"ENAM", u16_bytes({0x0002u, 0u})}, {"TRDA", make_trda(0u, 1u, 0x842u)},
             {"NAM1", zstr("")}}}, }}, });
  const auto env = load_env();
  const auto rx = fo4::env::decode_radio_receiver(env, record(env, 0x811));
  EXPECT_TRUE(rx.has_xrdo);
  EXPECT_FLOAT_EQ(rx.frequency, 98.0f);
  EXPECT_FLOAT_EQ(rx.min_weak_distance, 500.0f);
  EXPECT_FLOAT_EQ(rx.max_weak_distance, 1500.0f);
  EXPECT_TRUE(rx.is_radio_activator);
  EXPECT_TRUE(rx.has_placement);
  EXPECT_FLOAT_EQ(rx.scale, 1.25f);
  EXPECT_FLOAT_EQ(fo4::env::radio_compute_signal_strength(rx, 250.0f), 1.0f);
  EXPECT_FLOAT_EQ(fo4::env::radio_compute_signal_strength(rx, 1000.0f), 0.5f);
  EXPECT_FLOAT_EQ(fo4::env::radio_compute_signal_strength(rx, 2000.0f), 0.0f);
  const auto station = fo4::env::decode_radio_station(env, record(env, 0x820));
  EXPECT_EQ(station.topic_count, 1u);
  EXPECT_EQ(station.radio_scene_count, 1u);
  ASSERT_EQ(station.entries.size(), 2u);
  EXPECT_TRUE(station.entries[0].is_dj_commentary);
  EXPECT_FALSE(station.entries[0].is_music_track);
  EXPECT_FALSE(station.entries[1].is_dj_commentary);
  EXPECT_TRUE(station.entries[1].is_music_track);
  auto* abi = load_c_env();
  ASSERT_NE(abi, nullptr);
  const radicle_radio_receiver_info* c_rx = nullptr;
  ASSERT_EQ(radicle_radio_receiver_decode(abi, winner_c(abi, 0x811), &c_rx), RADICLE_STATUS_OK);
  ASSERT_NE(c_rx, nullptr);
  EXPECT_FLOAT_EQ(c_rx->frequency, 98.0f);
  EXPECT_EQ(c_rx->is_radio_activator, 1u);
  float c_strength = 0.0f;
  ASSERT_EQ(radicle_radio_signal_strength(c_rx, 1000.0f, &c_strength), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(c_strength, 0.5f);
  radicle_radio_receiver_free(c_rx);
  const radicle_radio_station_info* c_station = nullptr;
  ASSERT_EQ(radicle_radio_station_decode(abi, winner_c(abi, 0x820), &c_station), RADICLE_STATUS_OK);
  ASSERT_NE(c_station, nullptr);
  EXPECT_EQ(c_station->topic_count, 1u);
  EXPECT_EQ(c_station->radio_scene_count, 1u);
  ASSERT_EQ(c_station->entry_count, 2u);
  EXPECT_EQ(c_station->entries[0].is_dj_commentary, 1u);
  EXPECT_STREQ(c_station->entries[0].first_response_text, "Hey everyone, this is Travis.");
  EXPECT_EQ(c_station->entries[1].is_music_track, 1u);
  radicle_radio_station_free(c_station);
  radicle_env_destroy(abi);
}
TEST_F(GameplaySystemsTest, ErrorPathsRejectWrongSignatureAndMalformedSubrecords) {
  write_plugin({
      {"AVIF", 0x901, {{"AVFL", u16_bytes({1u})}}}, {"NPC_", 0x902, {{"ACBS", u32_bytes({0u})}}}, {"NPC_", 0x903, {{"ACBS", make_acbs(0x00100000u, 0, 0)}}},
      {"BPTD", 0x904, {{"BPNN", zstr("HEAD")}, {"BPND", u32_bytes({0u})}}}, {"COBJ", 0x905, {{"FVPA", u32_bytes({0x840u})}}},
      {"STAT", 0x906, {{"DNAM", u32_bytes({0u})}}}, {"KYWD", 0x907, {{"CNAM", u16_bytes({0u})}}}, {"REFR", 0x908, {{"XRDO", u32_bytes({0u})}}},
      {"QUST", 0x909, {{"DNAM", u16_bytes({0u})}}}, });
  const auto env = load_env();
  EXPECT_THROW(fo4::env::decode_actor_value_info(env, record(env, 0x901)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_actor_value_info(env, record(env, 0x902)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_npc_companion_metadata(env, record(env, 0x902)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_npc_companion_metadata(env, record(env, 0x901)), fo4::env::WorldDecodeError);
  EXPECT_FALSE(fo4::env::decode_npc_companion_metadata(env, record(env, 0x903)).no_bleedout_recovery);
  EXPECT_THROW(fo4::env::decode_vats_body_parts(env, record(env, 0x904)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_vats_body_parts(env, record(env, 0x901)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_workshop_recipe(env, record(env, 0x905)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_workshop_static(env, record(env, 0x906)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_workshop_keyword(env, record(env, 0x907)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_radio_receiver(env, record(env, 0x908)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_radio_receiver(env, record(env, 0x909)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_radio_station(env, record(env, 0x909)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_radio_station(env, record(env, 0x901)), fo4::env::WorldDecodeError);
  auto* abi = load_c_env();
  ASSERT_NE(abi, nullptr);
  const radicle_actor_value_info* c_av = nullptr;
  EXPECT_EQ(radicle_actor_value_info_decode(abi, winner_c(abi, 0x901), &c_av), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(c_av, nullptr);
  const radicle_npc_companion_metadata* c_npc = nullptr;
  EXPECT_EQ(radicle_npc_companion_metadata_decode(abi, winner_c(abi, 0x902), &c_npc), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(c_npc, nullptr);
  const radicle_vats_body_part_list* c_parts = nullptr;
  EXPECT_EQ(radicle_vats_body_parts_decode(abi, winner_c(abi, 0x904), &c_parts), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(c_parts, nullptr);
  const radicle_workshop_recipe* c_recipe = nullptr;
  EXPECT_EQ(radicle_workshop_recipe_decode(abi, winner_c(abi, 0x905), &c_recipe), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(c_recipe, nullptr);
  const radicle_radio_receiver_info* c_rx = nullptr;
  EXPECT_EQ(radicle_radio_receiver_decode(abi, winner_c(abi, 0x908), &c_rx), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(c_rx, nullptr);
  EXPECT_EQ(radicle_companion_affinity_config_decode(nullptr, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_vats_config_decode(nullptr, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_workshop_budget_decode(nullptr, 0u, 0u, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_radio_signal_strength(nullptr, 0.0f, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(abi);
}
}  // namespace
}  // namespace sec_test_gameplay_systems
