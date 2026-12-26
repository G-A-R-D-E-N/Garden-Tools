#include "esm_test_helpers.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_gameplay.h"
#include "fo4/c_api_localization.h"
#include "fo4/c_api_records.h"
#include "fo4/c_api_ui_records.h"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/strings.hpp"
#include "fo4/forms/typed_rpg.hpp"
#include "fo4/localization/strings.hpp"
#include "fo4/plugin/journal.hpp"
#include "temp_data_dir.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <tuple>

namespace sec_test_typed_rpg_decoders {
namespace {
constexpr const char* k_plugin_name = "TypedRpgTest.esm";
constexpr const char* k_localized_name = "TypedRpgLocalized.esm";
void write_tes4(fo4::test::ByteWriter& out, std::uint32_t flags = 0) {
  fo4::test::esm::write_tes4(out, {}, 0, 0x1000, 1.0F, flags, 131);
}
void write_u32_sub(fo4::test::ByteWriter& out, std::string_view sig, std::uint32_t value) {
  fo4::test::ByteWriter w;
  w.u32(value);
  fo4::test::write_subrecord(out, sig, w.bytes);
}
void write_i32_sub(fo4::test::ByteWriter& out, std::string_view sig, std::int32_t value) {
  fo4::test::ByteWriter w;
  w.i32(value);
  fo4::test::write_subrecord(out, sig, w.bytes);
}
void write_f32_sub(fo4::test::ByteWriter& out, std::string_view sig, float value) {
  fo4::test::ByteWriter w;
  w.f32(value);
  fo4::test::write_subrecord(out, sig, w.bytes);
}
void write_u16_sub(fo4::test::ByteWriter& out, std::string_view sig, std::uint16_t value) {
  fo4::test::ByteWriter w;
  w.u16(value);
  fo4::test::write_subrecord(out, sig, w.bytes);
}
void write_zstring_sub(fo4::test::ByteWriter& out, std::string_view sig, std::string_view text) {
  fo4::test::ByteWriter w;
  w.raw(text);
  w.u8(0u);
  fo4::test::write_subrecord(out, sig, w.bytes);
}
void write_canonical_omod_data(fo4::test::ByteWriter& out, std::uint32_t include_count, std::uint32_t property_count, std::uint32_t form_type,
                               std::uint8_t max_rank, std::uint8_t tier_offset, std::uint32_t attach_point) {
  fo4::test::ByteWriter data;
  data.u32(include_count);
  data.u32(property_count);
  data.u8(0u);
  data.u8(0u);
  data.u32(form_type);
  data.u8(max_rank);
  data.u8(tier_offset);
  data.u32(attach_point);
  data.u32(0u);
  data.u32(0u);
  for (std::uint32_t i = 0; i < include_count * 7u; ++i) data.u8(0u);
  for (std::uint32_t i = 0; i < property_count * 24u; ++i) data.u8(0u);
  fo4::test::write_subrecord(out, "DATA", data.bytes);
}
void write_named_stub(fo4::test::ByteWriter& out, std::string_view sig, std::uint32_t form_id, std::string_view edid) {
  const auto rec = fo4::test::begin_record(out, sig, 0, form_id, 131);
  write_zstring_sub(out, "EDID", edid);
  fo4::test::end_record(out, rec);
}
std::vector<std::byte> build_rpg_plugin() {
  fo4::test::ByteWriter out;
  write_tes4(out, 0x00000001u);
  {
    const auto grp = fo4::test::begin_group(out, "KYWD", 0);
    write_named_stub(out, "KYWD", 0x801, "dn_HasLegendary_TwoShot");
    write_named_stub(out, "KYWD", 0x802, "ap_legendary");
    write_named_stub(out, "KYWD", 0x803, "ma_CombatArmor");
    write_named_stub(out, "KYWD", 0x804, "if_tmp_Weapon");
    fo4::test::end_group(out, grp);
  }
  {
    const auto grp = fo4::test::begin_group(out, "DMGT", 0);
    write_named_stub(out, "DMGT", 0x810, "dtEnergy");
    write_named_stub(out, "DMGT", 0x811, "dtRadiationExposure");
    write_named_stub(out, "DMGT", 0x812, "dtPoison");
    fo4::test::end_group(out, grp);
  }
  {
    const auto grp = fo4::test::begin_group(out, "AVIF", 0);
    write_named_stub(out, "AVIF", 0x820, "Health");
    write_named_stub(out, "AVIF", 0x821, "EnergyResist");
    write_named_stub(out, "AVIF", 0x822, "ActionPoints");
    fo4::test::end_group(out, grp);
  }
  {
    const auto grp = fo4::test::begin_group(out, "PROJ", 0);
    write_named_stub(out, "PROJ", 0x823, "LaserBeamProj");
    fo4::test::end_group(out, grp);
  }
  {
    const auto grp = fo4::test::begin_group(out, "EXPL", 0);
    write_named_stub(out, "EXPL", 0x824, "PlasmaExplosion");
    fo4::test::end_group(out, grp);
  }
  {
    const auto grp = fo4::test::begin_group(out, "EFSH", 0);
    write_named_stub(out, "EFSH", 0x825, "FireHitFXS");
    fo4::test::end_group(out, grp);
  }
  {
    const auto grp = fo4::test::begin_group(out, "NPC_", 0);
    write_named_stub(out, "NPC_", 0x826, "SummonedSynth");
    fo4::test::end_group(out, grp);
  }
  {
    const auto grp = fo4::test::begin_group(out, "MISC", 0);
    write_named_stub(out, "MISC", 0x827, "LooseLegendaryMod");
    fo4::test::end_group(out, grp);
  }
  {
    const auto grp = fo4::test::begin_group(out, "GMST", 0);
    {
      const auto rec = fo4::test::begin_record(out, "GMST", 0, 0x830, 131);
      write_zstring_sub(out, "EDID", "iXPRewardKill");
      write_i32_sub(out, "DATA", -42);
      fo4::test::end_record(out, rec);
    }
    {
      const auto rec = fo4::test::begin_record(out, "GMST", 0, 0x831, 131);
      write_zstring_sub(out, "EDID", "fJumpHeightMin");
      write_f32_sub(out, "DATA", 96.5F);
      fo4::test::end_record(out, rec);
    }
    {
      const auto rec = fo4::test::begin_record(out, "GMST", 0, 0x832, 131);
      write_zstring_sub(out, "EDID", "bUsePerks");
      write_u32_sub(out, "DATA", 1u);
      fo4::test::end_record(out, rec);
    }
    {
      const auto rec = fo4::test::begin_record(out, "GMST", 0, 0x833, 131);
      write_zstring_sub(out, "EDID", "sMonthJanuary");
      write_zstring_sub(out, "DATA", "January");
      fo4::test::end_record(out, rec);
    }
    {
      const auto rec = fo4::test::begin_record(out, "GMST", 0, 0x834, 131);
      write_zstring_sub(out, "EDID", "iBrokenSetting");
      write_u16_sub(out, "DATA", 7u);
      fo4::test::end_record(out, rec);
    }
    fo4::test::end_group(out, grp);
  }
  {
    const auto grp = fo4::test::begin_group(out, "MGEF", 0);
    {
      const auto rec = fo4::test::begin_record(out, "MGEF", 0, 0x840, 131);
      write_zstring_sub(out, "EDID", "abFireBurnEffect");
      write_zstring_sub(out, "FULL", "Fire Burn");
      write_zstring_sub(out, "DNAM", "Burns the target for <mag> dmg.");
      write_u32_sub(out, "KSIZ", 1u);
      write_u32_sub(out, "KWDA", 0x801u);
      fo4::test::ByteWriter data;
      data.u32(0x00000005u);
      data.f32(12.5F);
      data.u32(0x826u);
      data.i32(-1);
      data.u32(0x821u);
      data.u32(2u);
      data.u32(0u);
      data.f32(1.25F);
      data.u32(0x825u);
      data.u32(0u);
      data.u32(25u);
      data.u32(10u);
      data.f32(0.5F);
      data.f32(2.0F);
      data.f32(3.5F);
      data.f32(0.75F);
      data.u32(18u);
      data.u32(0x820u);
      data.u32(0x823u);
      data.u32(0x824u);
      data.u32(1u);
      data.u32(2u);
      data.u32(0x822u);
      data.u32(0u);
      data.u32(0u);
      data.u32(0u);
      data.f32(1.1F);
      data.u32(0u);
      data.f32(2.2F);
      data.u32(0u);
      data.u32(0u);
      data.u32(0u);
      data.u32(0u);
      data.u32(0u);
      data.u32(0u);
      data.u32(3u);
      data.f32(4.0F);
      data.f32(1.5F);
      fo4::test::write_subrecord(out, "DATA", data.bytes);
      fo4::test::end_record(out, rec);
    }
    {
      const auto rec = fo4::test::begin_record(out, "MGEF", 0, 0x841, 131);
      write_zstring_sub(out, "EDID", "abBrokenMgef");
      write_u32_sub(out, "DATA", 0u);
      fo4::test::end_record(out, rec);
    }
    fo4::test::end_group(out, grp);
  }
  {
    const auto grp = fo4::test::begin_group(out, "INNR", 0);
    {
      const auto rec = fo4::test::begin_record(out, "INNR", 0, 0x850, 131);
      write_zstring_sub(out, "EDID", "dn_CommonArmor");
      write_u32_sub(out, "UNAM", 29u);
      write_u32_sub(out, "VNAM", 2u);
      write_zstring_sub(out, "WNAM", "Two Shot");
      write_u32_sub(out, "KSIZ", 1u);
      write_u32_sub(out, "KWDA", 0x801u);
      {
        fo4::test::ByteWriter xnam;
        xnam.f32(10.0F);
        xnam.u8(6u);
        xnam.u8(0u);
        fo4::test::write_subrecord(out, "XNAM", xnam.bytes);
      }
      write_u16_sub(out, "YNAM", 1u);
      write_zstring_sub(out, "WNAM", "Heavy");
      write_u32_sub(out, "KSIZ", 1u);
      write_u32_sub(out, "KWDA", 0x803u);
      write_u16_sub(out, "YNAM", 2u);
      write_u32_sub(out, "VNAM", 1u);
      write_zstring_sub(out, "WNAM", "Combat Armor");
      write_u16_sub(out, "YNAM", 0u);
      fo4::test::end_record(out, rec);
    }
    {
      const auto rec = fo4::test::begin_record(out, "INNR", 0, 0x851, 131);
      write_zstring_sub(out, "EDID", "dn_BrokenInnr");
      write_zstring_sub(out, "WNAM", "OrphanRule");
      fo4::test::end_record(out, rec);
    }
    fo4::test::end_group(out, grp);
  }
  {
    const auto grp = fo4::test::begin_group(out, "ARMO", 0);
    {
      const auto rec = fo4::test::begin_record(out, "ARMO", 0, 0x860, 131);
      write_zstring_sub(out, "EDID", "Armor_Combat_Torso");
      write_u32_sub(out, "BOD2", 0x00000800u);
      write_u32_sub(out, "INRD", 0x850u);
      {
        fo4::test::ByteWriter data;
        data.i32(140);
        data.f32(8.5F);
        data.u32(250u);
        fo4::test::write_subrecord(out, "DATA", data.bytes);
      }
      {
        fo4::test::ByteWriter fnam;
        fnam.u16(35u);
        fnam.u16(2u);
        fnam.u8(1u);
        fnam.u8(0u);
        fnam.u8(0u);
        fnam.u8(0u);
        fo4::test::write_subrecord(out, "FNAM", fnam.bytes);
      }
      {
        fo4::test::ByteWriter dama;
        dama.u32(0x810u);
        dama.u32(30u);
        dama.u32(0x811u);
        dama.u32(15u);
        dama.u32(0x812u);
        dama.u32(5u);
        fo4::test::write_subrecord(out, "DAMA", dama.bytes);
      }
      write_u32_sub(out, "KSIZ", 1u);
      write_u32_sub(out, "KWDA", 0x803u);
      fo4::test::end_record(out, rec);
    }
    {
      const auto rec = fo4::test::begin_record(out, "ARMO", 0, 0x861, 131);
      write_zstring_sub(out, "EDID", "Armor_LegacyDnam");
      write_u32_sub(out, "DNAM", 45u);
      fo4::test::end_record(out, rec);
    }
    {
      const auto rec = fo4::test::begin_record(out, "ARMO", 0, 0x862, 131);
      write_zstring_sub(out, "EDID", "Armor_BadDama");
      write_u32_sub(out, "DAMA", 0x810u);
      fo4::test::end_record(out, rec);
    }
    fo4::test::end_group(out, grp);
  }
  {
    const auto grp = fo4::test::begin_group(out, "OMOD", 0);
    {
      const auto rec = fo4::test::begin_record(out, "OMOD", 0x10u, 0x870, 131);
      write_zstring_sub(out, "EDID", "mod_Legendary_Weapon_TwoShot");
      write_zstring_sub(out, "FULL", "Two Shot");
      write_zstring_sub(out, "DESC", "Shoots an additional projectile.");
      write_canonical_omod_data(out, 0u, 2u, 43u, 1u, 0u, 0x802u);
      write_u32_sub(out, "LNAM", 0x827u);
      write_u32_sub(out, "MNAM", 0x801u);
      write_u32_sub(out, "FNAM", 0x804u);
      fo4::test::end_record(out, rec);
    }
    {
      const auto rec = fo4::test::begin_record(out, "OMOD", 0, 0x871, 131);
      write_zstring_sub(out, "EDID", "mod_Receiver_Standard");
      write_zstring_sub(out, "FULL", "Standard Receiver");
      write_canonical_omod_data(out, 0u, 0u, 43u, 1u, 0u, 0x803u);
      fo4::test::end_record(out, rec);
    }
    {
      const auto rec = fo4::test::begin_record(out, "OMOD", 0, 0x872, 131);
      write_zstring_sub(out, "EDID", "mod_Custom_SpecialEffect");
      write_zstring_sub(out, "FULL", "Custom Special");
      write_canonical_omod_data(out, 0u, 0u, 43u, 1u, 0u, 0x802u);
      fo4::test::end_record(out, rec);
    }
    {
      const auto rec = fo4::test::begin_record(out, "OMOD", 0, 0x873, 131);
      write_zstring_sub(out, "EDID", "mod_TruncatedData");
      fo4::test::ByteWriter short_data;
      for (std::uint32_t i = 0; i < 16u; ++i) short_data.u8(0u);
      fo4::test::write_subrecord(out, "DATA", short_data.bytes);
      fo4::test::end_record(out, rec);
    }
    {
      const auto rec = fo4::test::begin_record(out, "OMOD", 0x10u, 0x874, 101);
      write_zstring_sub(out, "EDID", "mod_Older_Layout");
      fo4::test::ByteWriter old_data;
      old_data.u32(0u);
      old_data.u32(0u);
      old_data.u8(0u);
      old_data.u8(0u);
      old_data.u32(43u);
      old_data.u8(3u);
      old_data.u32(0x802u);
      old_data.u32(0u);
      old_data.u32(0u);
      fo4::test::write_subrecord(out, "DATA", old_data.bytes);
      fo4::test::end_record(out, rec);
    }
    fo4::test::end_group(out, grp);
  }
  return out.bytes;
}
std::vector<std::byte> build_localized_plugin() {
  fo4::test::ByteWriter out;
  write_tes4(out, 0x00000081u);
  const auto grp = fo4::test::begin_group(out, "GMST", 0);
  const auto rec = fo4::test::begin_record(out, "GMST", 0, 0x900, 131);
  write_zstring_sub(out, "EDID", "sLocalizedGreeting");
  write_u32_sub(out, "DATA", 0x1234u);
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grp);
  return out.bytes;
}
class TypedRpgDecodersTest : public testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() / ("radicle_typed_rpg_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
    plugin_path_ = root_ / k_plugin_name;
    localized_path_ = root_ / k_localized_name;
    write_file(plugin_path_, build_rpg_plugin());
    write_file(localized_path_, build_localized_plugin());
  }
  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }
  static void write_file(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  std::filesystem::path root_;
  std::filesystem::path plugin_path_;
  std::filesystem::path localized_path_;
};
}
TEST_F(TypedRpgDecodersTest, DecodesAndLooksUpGameSettingsCppAndCApi) {
  const std::vector<std::filesystem::path> paths{plugin_path_, localized_path_};
  const auto env = fo4::env::Environment::load(paths);
  const auto int_gmst = fo4::forms::lookup_game_setting(env, "ixprewardkill");
  ASSERT_TRUE(int_gmst.has_value());
  EXPECT_EQ(int_gmst->kind, fo4::forms::GameSettingKind::integer);
  EXPECT_TRUE(int_gmst->has_data);
  EXPECT_EQ(int_gmst->int_value, -42);
  const auto float_gmst = fo4::forms::lookup_game_setting(env, "fJumpHeightMin");
  ASSERT_TRUE(float_gmst.has_value());
  EXPECT_EQ(float_gmst->kind, fo4::forms::GameSettingKind::floating);
  EXPECT_FLOAT_EQ(float_gmst->float_value, 96.5F);
  const auto bool_gmst = fo4::forms::lookup_game_setting(env, "bUsePerks");
  ASSERT_TRUE(bool_gmst.has_value());
  EXPECT_EQ(bool_gmst->kind, fo4::forms::GameSettingKind::boolean);
  EXPECT_TRUE(bool_gmst->bool_value);
  const auto str_gmst = fo4::forms::lookup_game_setting(env, "sMonthJanuary");
  ASSERT_TRUE(str_gmst.has_value());
  EXPECT_EQ(str_gmst->kind, fo4::forms::GameSettingKind::string);
  ASSERT_TRUE(str_gmst->string_value.has_value());
  EXPECT_EQ(str_gmst->string_value->inline_text(), "January");
  const auto loc_gmst = fo4::forms::lookup_game_setting(env, "sLocalizedGreeting");
  ASSERT_TRUE(loc_gmst.has_value());
  EXPECT_EQ(loc_gmst->kind, fo4::forms::GameSettingKind::string);
  ASSERT_TRUE(loc_gmst->string_value.has_value());
  ASSERT_TRUE(loc_gmst->string_value->id.has_value());
  EXPECT_EQ(*loc_gmst->string_value->id, 0x1234u);
  EXPECT_FALSE(fo4::forms::lookup_game_setting(env, "iDoesNotExist").has_value());
  const auto* broken_ref = env.winner(fo4::FormKey{fo4::PluginKey::from_filename(k_plugin_name), fo4::LocalFormId{0x834u}});
  ASSERT_NE(broken_ref, nullptr);
  EXPECT_THROW(fo4::forms::decode_game_setting(env, *broken_ref), fo4::forms::TypedRpgError);
  const std::string p1 = plugin_path_.string();
  const std::string p2 = localized_path_.string();
  const char* c_paths[2] = {p1.c_str(), p2.c_str()};
  radicle_env* c_env = nullptr;
  ASSERT_EQ(radicle_env_load(c_paths, 2, &c_env), RADICLE_STATUS_OK);
  radicle_game_setting_info* info = nullptr;
  ASSERT_EQ(radicle_game_setting_lookup(c_env, "fJumpHeightMin", &info), RADICLE_STATUS_OK);
  ASSERT_NE(info, nullptr);
  EXPECT_EQ(info->kind, RADICLE_GAME_SETTING_FLOAT);
  EXPECT_FLOAT_EQ(info->float_value, 96.5F);
  radicle_game_setting_free(info);
  radicle_game_setting_info* loc_info = nullptr;
  ASSERT_EQ(radicle_game_setting_lookup(c_env, "sLocalizedGreeting", &loc_info), RADICLE_STATUS_OK);
  EXPECT_EQ(loc_info->string_kind, RADICLE_NAME_STRING_ID);
  EXPECT_EQ(loc_info->string_id, 0x1234u);
  radicle_game_setting_free(loc_info);
  radicle_game_setting_info* missing = nullptr;
  EXPECT_EQ(radicle_game_setting_lookup(c_env, "iMissing", &missing), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(missing, nullptr);
  radicle_env_destroy(c_env);
}
TEST_F(TypedRpgDecodersTest, DecodesMagicEffectBodyCppAndCApi) {
  const std::string p1 = plugin_path_.string();
  const char* c_paths[1] = {p1.c_str()};
  radicle_env* c_env = nullptr;
  ASSERT_EQ(radicle_env_load(c_paths, 1, &c_env), RADICLE_STATUS_OK);
  const radicle_record* rec = nullptr;
  ASSERT_EQ(radicle_env_winner(c_env, radicle_form_key{k_plugin_name, 0x840u}, &rec), RADICLE_STATUS_OK);
  radicle_magic_effect_info* info = nullptr;
  ASSERT_EQ(radicle_magic_effect_decode(c_env, rec, &info), RADICLE_STATUS_OK);
  ASSERT_NE(info, nullptr);
  EXPECT_STREQ(info->editor_id, "abFireBurnEffect");
  EXPECT_EQ(info->full_name_kind, RADICLE_NAME_INLINE);
  EXPECT_STREQ(info->full_name, "Fire Burn");
  EXPECT_EQ(info->has_data, 1u);
  EXPECT_EQ(info->flags, 0x00000005u);
  EXPECT_FLOAT_EQ(info->base_cost, 12.5F);
  EXPECT_EQ(info->has_associated_item_form, 1u);
  EXPECT_EQ(info->associated_item.local_id, 0x826u);
  EXPECT_EQ(info->magic_skill, -1);
  EXPECT_EQ(info->resist_value.local_id, 0x821u);
  EXPECT_FLOAT_EQ(info->taper_weight, 1.25F);
  EXPECT_EQ(info->hit_shader.local_id, 0x825u);
  EXPECT_FLOAT_EQ(info->taper_curve, 2.0F);
  EXPECT_FLOAT_EQ(info->taper_duration, 3.5F);
  EXPECT_EQ(info->archetype, 18u);
  EXPECT_EQ(info->actor_value.local_id, 0x820u);
  EXPECT_EQ(info->projectile.local_id, 0x823u);
  EXPECT_EQ(info->explosion.local_id, 0x824u);
  EXPECT_EQ(info->casting_type, 1u);
  EXPECT_EQ(info->delivery, 2u);
  EXPECT_EQ(info->second_actor_value.local_id, 0x822u);
  EXPECT_FLOAT_EQ(info->dual_casting_scale, 2.2F);
  EXPECT_EQ(info->keyword_count, 1u);
  EXPECT_EQ(info->keywords[0].local_id, 0x801u);
  radicle_magic_effect_free(info);
  const radicle_record* broken = nullptr;
  ASSERT_EQ(radicle_env_winner(c_env, radicle_form_key{k_plugin_name, 0x841u}, &broken), RADICLE_STATUS_OK);
  radicle_magic_effect_info* broken_info = nullptr;
  EXPECT_EQ(radicle_magic_effect_decode(c_env, broken, &broken_info), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(broken_info, nullptr);
  radicle_env_destroy(c_env);
}
TEST_F(TypedRpgDecodersTest, DecodesArmorResistancesCppAndCApi) {
  const std::string p1 = plugin_path_.string();
  const char* c_paths[1] = {p1.c_str()};
  radicle_env* c_env = nullptr;
  ASSERT_EQ(radicle_env_load(c_paths, 1, &c_env), RADICLE_STATUS_OK);
  const radicle_record* rec = nullptr;
  ASSERT_EQ(radicle_env_winner(c_env, radicle_form_key{k_plugin_name, 0x860u}, &rec), RADICLE_STATUS_OK);
  radicle_armor_resistance_info* info = nullptr;
  ASSERT_EQ(radicle_armor_resistance_decode(c_env, rec, &info), RADICLE_STATUS_OK);
  ASSERT_NE(info, nullptr);
  EXPECT_STREQ(info->editor_id, "Armor_Combat_Torso");
  EXPECT_EQ(info->has_data, 1u);
  EXPECT_EQ(info->value, 140);
  EXPECT_FLOAT_EQ(info->weight, 8.5F);
  EXPECT_EQ(info->health, 250u);
  EXPECT_EQ(info->has_armor_rating, 1u);
  EXPECT_EQ(info->armor_rating, 35u);
  EXPECT_EQ(info->base_addon_index, 2u);
  EXPECT_EQ(info->stagger_rating, 1u);
  EXPECT_EQ(info->has_biped_flags, 1u);
  EXPECT_EQ(info->biped_slot_flags, 0x00000800u);
  EXPECT_EQ(info->has_instance_naming, 1u);
  EXPECT_EQ(info->instance_naming.local_id, 0x850u);
  ASSERT_EQ(info->resistance_count, 3u);
  EXPECT_EQ(info->resistances[0].damage_type.local_id, 0x810u);
  EXPECT_EQ(info->resistances[0].amount, 30u);
  EXPECT_EQ(info->resistances[1].damage_type.local_id, 0x811u);
  EXPECT_EQ(info->resistances[1].amount, 15u);
  EXPECT_EQ(info->resistances[2].damage_type.local_id, 0x812u);
  EXPECT_EQ(info->resistances[2].amount, 5u);
  ASSERT_EQ(info->keyword_count, 1u);
  EXPECT_EQ(info->keywords[0].local_id, 0x803u);
  radicle_armor_resistance_free(info);
  const radicle_record* legacy = nullptr;
  ASSERT_EQ(radicle_env_winner(c_env, radicle_form_key{k_plugin_name, 0x861u}, &legacy), RADICLE_STATUS_OK);
  radicle_armor_resistance_info* legacy_info = nullptr;
  ASSERT_EQ(radicle_armor_resistance_decode(c_env, legacy, &legacy_info), RADICLE_STATUS_OK);
  EXPECT_EQ(legacy_info->has_armor_rating, 1u);
  EXPECT_EQ(legacy_info->armor_rating, 45u);
  radicle_armor_resistance_free(legacy_info);
  const radicle_record* bad = nullptr;
  ASSERT_EQ(radicle_env_winner(c_env, radicle_form_key{k_plugin_name, 0x862u}, &bad), RADICLE_STATUS_OK);
  radicle_armor_resistance_info* bad_info = nullptr;
  EXPECT_EQ(radicle_armor_resistance_decode(c_env, bad, &bad_info), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(bad_info, nullptr);
  radicle_env_destroy(c_env);
}
TEST_F(TypedRpgDecodersTest, DecodesInstanceNamingAndLegendaryModInfo) {
  const std::string p1 = plugin_path_.string();
  const char* c_paths[1] = {p1.c_str()};
  radicle_env* c_env = nullptr;
  ASSERT_EQ(radicle_env_load(c_paths, 1, &c_env), RADICLE_STATUS_OK);
  const radicle_record* innr_rec = nullptr;
  ASSERT_EQ(radicle_env_winner(c_env, radicle_form_key{k_plugin_name, 0x850u}, &innr_rec), RADICLE_STATUS_OK);
  radicle_instance_naming_info* innr = nullptr;
  ASSERT_EQ(radicle_instance_naming_decode(c_env, innr_rec, &innr), RADICLE_STATUS_OK);
  ASSERT_NE(innr, nullptr);
  EXPECT_STREQ(innr->editor_id, "dn_CommonArmor");
  EXPECT_EQ(innr->has_target, 1u);
  EXPECT_EQ(innr->target, 29u);
  ASSERT_EQ(innr->ruleset_count, 2u);
  EXPECT_EQ(innr->rulesets[0].declared_count, 2u);
  ASSERT_EQ(innr->rulesets[0].rule_count, 2u);
  EXPECT_STREQ(innr->rulesets[0].rules[0].text.text, "Two Shot");
  ASSERT_EQ(innr->rulesets[0].rules[0].keyword_count, 1u);
  EXPECT_EQ(innr->rulesets[0].rules[0].keywords[0].local_id, 0x801u);
  EXPECT_EQ(innr->rulesets[0].rules[0].has_property, 1u);
  EXPECT_FLOAT_EQ(innr->rulesets[0].rules[0].property_value, 10.0F);
  EXPECT_EQ(innr->rulesets[0].rules[0].property_target, 6u);
  EXPECT_EQ(innr->rulesets[0].rules[0].property_operator, 0u);
  EXPECT_EQ(innr->rulesets[0].rules[0].has_name_index, 1u);
  EXPECT_EQ(innr->rulesets[0].rules[0].name_index, 1u);
  EXPECT_STREQ(innr->rulesets[1].rules[0].text.text, "Combat Armor");
  radicle_instance_naming_free(innr);
  const radicle_record* leg_rec = nullptr;
  ASSERT_EQ(radicle_env_winner(c_env, radicle_form_key{k_plugin_name, 0x870u}, &leg_rec), RADICLE_STATUS_OK);
  radicle_legendary_mod_info* leg = nullptr;
  ASSERT_EQ(radicle_legendary_mod_decode(c_env, leg_rec, &leg), RADICLE_STATUS_OK);
  ASSERT_NE(leg, nullptr);
  EXPECT_STREQ(leg->editor_id, "mod_Legendary_Weapon_TwoShot");
  EXPECT_STREQ(leg->full_name.text, "Two Shot");
  EXPECT_STREQ(leg->description.text, "Shoots an additional projectile.");
  EXPECT_EQ(leg->has_data, 1u);
  EXPECT_EQ(leg->property_count, 2u);
  EXPECT_EQ(leg->form_type, 43u);
  EXPECT_EQ(leg->has_attach_point, 1u);
  EXPECT_EQ(leg->attach_point.local_id, 0x802u);
  EXPECT_EQ(leg->has_loose_mod, 1u);
  EXPECT_EQ(leg->loose_mod.local_id, 0x827u);
  ASSERT_EQ(leg->target_keyword_count, 1u);
  EXPECT_EQ(leg->target_keywords[0].local_id, 0x801u);
  ASSERT_EQ(leg->filter_keyword_count, 1u);
  EXPECT_EQ(leg->filter_keywords[0].local_id, 0x804u);
  EXPECT_EQ(leg->is_legendary, 1u);
  radicle_legendary_mod_free(leg);
  const radicle_record* std_rec = nullptr;
  ASSERT_EQ(radicle_env_winner(c_env, radicle_form_key{k_plugin_name, 0x871u}, &std_rec), RADICLE_STATUS_OK);
  radicle_legendary_mod_info* std_mod = nullptr;
  ASSERT_EQ(radicle_legendary_mod_decode(c_env, std_rec, &std_mod), RADICLE_STATUS_OK);
  EXPECT_EQ(std_mod->is_legendary, 0u);
  radicle_legendary_mod_free(std_mod);
  const radicle_record* ap_leg_rec = nullptr;
  ASSERT_EQ(radicle_env_winner(c_env, radicle_form_key{k_plugin_name, 0x872u}, &ap_leg_rec), RADICLE_STATUS_OK);
  radicle_legendary_mod_info* ap_leg = nullptr;
  ASSERT_EQ(radicle_legendary_mod_decode(c_env, ap_leg_rec, &ap_leg), RADICLE_STATUS_OK);
  ASSERT_NE(ap_leg, nullptr);
  EXPECT_STREQ(ap_leg->editor_id, "mod_Custom_SpecialEffect");
  EXPECT_EQ(ap_leg->attach_point.local_id, 0x802u);
  EXPECT_EQ(ap_leg->is_legendary, 0u);
  radicle_legendary_mod_free(ap_leg);
  const radicle_record* trunc_omod_rec = nullptr;
  ASSERT_EQ(radicle_env_winner(c_env, radicle_form_key{k_plugin_name, 0x873u}, &trunc_omod_rec), RADICLE_STATUS_OK);
  radicle_legendary_mod_info* trunc_omod = nullptr;
  EXPECT_EQ(radicle_legendary_mod_decode(c_env, trunc_omod_rec, &trunc_omod), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(trunc_omod, nullptr);
  const radicle_record* old_omod_rec = nullptr;
  ASSERT_EQ(radicle_env_winner(c_env, radicle_form_key{k_plugin_name, 0x874u}, &old_omod_rec), RADICLE_STATUS_OK);
  radicle_legendary_mod_info* old_omod = nullptr;
  ASSERT_EQ(radicle_legendary_mod_decode(c_env, old_omod_rec, &old_omod), RADICLE_STATUS_OK);
  EXPECT_EQ(old_omod->form_type, 43u);
  EXPECT_EQ(old_omod->max_rank, 3u);
  EXPECT_EQ(old_omod->level_tier_scaled_offset, 0u);
  EXPECT_EQ(old_omod->attach_point.local_id, 0x802u);
  EXPECT_EQ(old_omod->is_legendary, 1u);
  radicle_legendary_mod_free(old_omod);
  const radicle_record* bad_innr_rec = nullptr;
  ASSERT_EQ(radicle_env_winner(c_env, radicle_form_key{k_plugin_name, 0x851u}, &bad_innr_rec), RADICLE_STATUS_OK);
  radicle_instance_naming_info* bad_innr = nullptr;
  EXPECT_EQ(radicle_instance_naming_decode(c_env, bad_innr_rec, &bad_innr), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(bad_innr, nullptr);
  radicle_game_setting_info* wrong_gmst = nullptr;
  EXPECT_EQ(radicle_game_setting_decode(c_env, std_rec, &wrong_gmst), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_game_setting_lookup(c_env, "", &wrong_gmst), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_game_setting_lookup(c_env, nullptr, &wrong_gmst), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_magic_effect_info* wrong_mgef = nullptr;
  EXPECT_EQ(radicle_magic_effect_decode(c_env, std_rec, &wrong_mgef), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_armor_resistance_info* wrong_armo = nullptr;
  EXPECT_EQ(radicle_armor_resistance_decode(c_env, std_rec, &wrong_armo), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_instance_naming_info* wrong_innr = nullptr;
  EXPECT_EQ(radicle_instance_naming_decode(c_env, std_rec, &wrong_innr), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_legendary_mod_info* wrong_omod = nullptr;
  EXPECT_EQ(radicle_legendary_mod_decode(c_env, innr_rec, &wrong_omod), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(c_env);
}
}  // namespace sec_test_typed_rpg_decoders

namespace sec_test_localized_save {
namespace {
using fo4::localization::StringTableKind;
constexpr const char* kPlugin = "Journal.esp";
constexpr auto k_cnam = fo4::Signature::from_string("CNAM");
constexpr auto k_nnam = fo4::Signature::from_string("NNAM");
const fo4::FormKey k_quest = fo4::FormKey::parse("000800:Journal.esp");
std::vector<std::byte> id_bytes(std::uint32_t id) {
  std::vector<std::byte> out(4);
  std::memcpy(out.data(), &id, 4);
  return out;
}
std::vector<std::byte> quest_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x801);
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0x80, 0);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "QUST", 0);
  const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x800);
  fo4::test::write_subrecord(out, "CNAM", id_bytes(1));
  fo4::test::write_subrecord(out, "NNAM", id_bytes(1));
  fo4::test::end_record(out, quest);
  fo4::test::end_group(out, group);
  return out.bytes;
}
std::vector<std::byte> table_bytes(StringTableKind kind, std::string_view text) {
  fo4::localization::LocalizedStringTable table{kind, {}};
  fo4::localization::insert_string(table, 1, text);
  return fo4::localization::write_string_table(table);
}
std::vector<std::byte> raw(std::string_view text) {
  const auto bytes = std::as_bytes(std::span(text));
  return {bytes.begin(), bytes.end()};
}
struct Language {
  const char* token;
  const char* log;
  const char* objective;
  const char* stored_log;
  const char* stored_objective;
};
const Language k_languages[] = {
    {"en", "Caf\xC3\xA9 is open", "Find the caf\xC3\xA9", "Caf\xE9 is open", "Find the caf\xE9"},
    {"fr", "Journal mis \xC3\xA0 jour", "Trouver l'\xC3\xA9p\xC3\xA9" "e", nullptr, nullptr},
    {"de", "Gr\xC3\xB6\xC3\x9F" "e erreicht", "Finde die T\xC3\xBCr", nullptr, nullptr},
    {"ru", "\xD0\x97\xD0\xB0\xD0\xB4\xD0\xB0\xD0\xBD\xD0\xB8\xD0\xB5", "\xD0\x9D\xD0\xB0\xD0\xB9\xD1\x82\xD0\xB8", nullptr, nullptr},
    {"ja", "\xE3\x82\xAF\xE3\x82\xA8\xE3\x82\xB9\xE3\x83\x88", "\xE6\x8E\xA2\xE3\x81\x99", nullptr, nullptr},
    {"zhhans", "\xE4\xBB\xBB\xE5\x8A\xA1", "\xE5\xAF\xBB\xE6\x89\xBE", nullptr, nullptr}, };
class LocalizedSaveTest : public ::testing::TestWithParam<std::tuple<Language, int>> {
protected:
  void SetUp() override {
    language = std::get<0>(GetParam());
    dir.write(kPlugin, quest_plugin(), 0);
    dir.write(std::string("Strings/Journal_") + language.token + ".DLSTRINGS", table_bytes(StringTableKind::dlstrings, "Old log"), 0);
    dir.write(std::string("Strings/Journal_") + language.token + ".STRINGS", table_bytes(StringTableKind::strings, "Old objective"), 0);
  }
  std::filesystem::path table(const char* extension) const { return dir.path() / "Strings" / (std::string("Journal_") + language.token + extension); }
  std::vector<std::byte> text(const std::filesystem::path& path, StringTableKind kind) const {
    const auto table = fo4::localization::read_string_table_file(path, kind);
    const auto* entry = fo4::localization::find_string(table, 1);
    return entry == nullptr ? std::vector<std::byte>{} : entry->text;
  }
  fo4::test::TempDataDir dir;
  Language language{};
};
#ifdef FO4_TEST_HOOKS
int crash_step = -1;
void crash_at(std::size_t step) { if (static_cast<int>(step) == crash_step) throw std::runtime_error("simulated crash"); }
#endif
TEST_P(LocalizedSaveTest, QuestLogAndObjectiveTextSurviveACrashAtEveryStep) {
  const auto journal = dir.path() / "state" / "journal";
  const auto plugin_path = dir.path() / kPlugin;
  auto plugin = fo4::read_plugin_file(plugin_path);
  auto save = fo4::LocalizedSave::open(plugin, plugin_path, {language.token, nullptr, journal});
  std::uint32_t id = 0;
  ASSERT_EQ(save.set_text(plugin, k_quest, k_cnam, 0, language.log, id), fo4::LocalizedValueStatus::updated);
  EXPECT_EQ(id, 1u);
  ASSERT_EQ(save.set_text(plugin, k_quest, k_nnam, 0, language.objective, id), fo4::LocalizedValueStatus::updated);
  EXPECT_EQ(id, 1u);
  const int step = std::get<1>(GetParam());
  if (step < 0) {
    save.publish(plugin);
  } else {
#ifdef FO4_TEST_HOOKS
    crash_step = step;
    fo4::journal::setJournalCommitHook(crash_at);
    EXPECT_THROW(save.publish(plugin), fo4::journal::JournalRecoveryRequired);
    fo4::journal::setJournalCommitHook(nullptr);
    const std::filesystem::path plugins[] = {plugin_path};
    EXPECT_TRUE(fo4::recover_localized_saves(journal, plugins));
#endif
  }
  EXPECT_FALSE(fo4::journal::journalHasRecoveryFiles(journal));
  const auto stored_log = raw(language.stored_log ? language.stored_log : language.log);
  EXPECT_EQ(text(table(".DLSTRINGS"), StringTableKind::dlstrings), stored_log);
  EXPECT_EQ(text(table(".STRINGS"), StringTableKind::strings), raw(language.stored_objective ? language.stored_objective : language.objective));
  EXPECT_NE(fo4::find_record(fo4::read_plugin_file(plugin_path), k_quest), nullptr);
}
std::vector<int> crash_steps() {
#ifdef FO4_TEST_HOOKS
  return {-1, 0, 1, 2};
#else
  return {-1};
#endif
}
INSTANTIATE_TEST_SUITE_P(Languages, LocalizedSaveTest, ::testing::Combine(::testing::ValuesIn(k_languages), ::testing::ValuesIn(crash_steps())),
                         [](const auto& info) {
                           const auto step = std::get<1>(info.param);
                           return std::string(std::get<0>(info.param).token) + (step < 0 ? "_clean" : "_crash" + std::to_string(step));
                         });
TEST(LocalizedSaveCApi, SetsTextPublishesAndRefusesInvalidUtf8) {
  fo4::test::TempDataDir dir;
  dir.write(kPlugin, quest_plugin(), 0);
  const auto plugin_path = (dir.path() / kPlugin).string();
  const auto journal = (dir.path() / "state" / "journal").string();
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(plugin_path.c_str(), &plugin), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_localized_save* save = nullptr;
  ASSERT_EQ(radicle_localized_save_open(plugin, plugin_path.c_str(), "en", nullptr, journal.c_str(), &save), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_form_key key{"Journal.esp", 0x800};
  radicle_localized_value_status status{};
  std::uint32_t id = 0;
  EXPECT_EQ(radicle_localized_save_set_text(save, plugin, key, "NNAM", 0, "\xFF", &status, &id), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_localized_save_set_text(save, plugin, key, "NNAM", 0, "Find the vault", &status, &id), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(status, RADICLE_LOCALIZED_VALUE_UPDATED);
  EXPECT_EQ(id, 1u);
  ASSERT_EQ(radicle_localized_save_publish(save, plugin), RADICLE_STATUS_OK) << radicle_last_error();
  const auto table = fo4::localization::read_string_table_file(dir.path() / "Strings" / "Journal_en.STRINGS", StringTableKind::strings);
  EXPECT_EQ(fo4::localization::find_string(table, 1)->text, raw("Find the vault"));
  const char* plugins[] = {plugin_path.c_str()};
  std::int32_t recovered = -1;
  EXPECT_EQ(radicle_localized_saves_recover(journal.c_str(), plugins, 1, &recovered), RADICLE_STATUS_OK);
  EXPECT_EQ(recovered, 0);
  radicle_localized_save_destroy(save);
  radicle_plugin_destroy(plugin);
}
}
}  // namespace sec_test_localized_save
