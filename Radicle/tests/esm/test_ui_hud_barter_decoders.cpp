#include "fo4/c_api_gameplay.h"
#include "fo4/c_api_ui_records.h"
#include "fo4/environment/ui_hud_barter_decoders.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace {

using Sub = std::pair<std::string, std::vector<std::byte>>;
struct Rec {
  std::string signature;
  std::uint32_t id;
  std::vector<Sub> subs;
  std::uint16_t version{131};
};

std::vector<std::byte> words(std::initializer_list<std::uint32_t> values) {
  fo4::test::ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}

std::vector<std::byte> floats(std::initializer_list<float> values) {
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

std::vector<std::byte> u8_bytes(std::initializer_list<std::uint8_t> values) {
  fo4::test::ByteWriter out;
  for (const auto value : values) out.u8(value);
  return out.bytes;
}

std::vector<std::byte> u16_bytes(std::initializer_list<std::uint16_t> values) {
  fo4::test::ByteWriter out;
  for (const auto value : values) out.u16(value);
  return out.bytes;
}

std::vector<std::byte> ctda_has_perk_op(std::uint32_t perk_id, std::uint8_t op, float value) {
  fo4::test::ByteWriter out;
  out.u8(static_cast<std::uint8_t>((op & 0x7u) << 5));
  out.u8(0);
  out.u8(0);
  out.u8(0);
  out.f32(value);
  out.u16(448);
  out.u16(0);
  out.u32(perk_id);
  out.i32(0);
  out.u32(0);
  out.u32(0);
  out.i32(-1);
  return out.bytes;
}

std::vector<std::byte> ctda_has_perk(std::uint32_t perk_id, float rank) {
  return ctda_has_perk_op(perk_id, 3u, rank);
}

class UiHudBarterDecodersTest : public testing::Test {
protected:
  void SetUp() override {
    root = std::filesystem::temp_directory_path() /
           ("radicle_ui_hud_barter_" +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    path = root / "UiHudBarter.esm";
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
      const auto r = fo4::test::begin_record(out, rec.signature, 0, rec.id, rec.version);
      for (const auto& [tag, bytes] : rec.subs) fo4::test::write_subrecord(out, tag, bytes);
      fo4::test::end_record(out, r);
      fo4::test::end_group(out, group);
    }

    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(out.bytes.data()),
               static_cast<std::streamsize>(out.bytes.size()));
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
    EXPECT_EQ(radicle_env_winner(abi, radicle_form_key{"UiHudBarter.esm", id}, &handle),
              RADICLE_STATUS_OK);
    return handle;
  }

  std::filesystem::path root;
  std::filesystem::path path;
};

TEST_F(UiHudBarterDecodersTest, HudStealthGmstAndCompassMarkerResolver) {
  write_plugin({
      {"GMST", 0x801, {{"EDID", zstr("fMapMarkerMaxVisibleDistance")}, {"DATA", floats({15000.0f})}}},
      {"GMST", 0x802, {{"EDID", zstr("fSneakMaxDistance")}, {"DATA", floats({3200.0f})}}},
      {"GMST", 0x803, {{"EDID", zstr("fPowerArmorBatteryDrainRate")}, {"DATA", floats({0.12f})}}},
      {"REFR", 0x810, {
          {"XMRK", {}},
          {"FULL", zstr("Sanctuary Hills")},
          {"TNAM", u16_bytes({0x001Au})},
          {"FNAM", u8_bytes({0x03u})},
          {"DATA", floats({100.0f, 0.0f, 50.0f, 0.0f, 0.0f, 0.0f})},
      }},
      {"LCTN", 0x811, {
          {"FULL", zstr("Sanctuary Location")},
          {"MNAM", words({0x810})},
      }},
  });

  auto* abi = load_c_env();
  ASSERT_NE(abi, nullptr);

  radicle_hud_stealth_config cfg{};
  ASSERT_EQ(radicle_hud_stealth_config_read(abi, &cfg), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(cfg.compass_max_visible_distance, 15000.0f);
  EXPECT_FLOAT_EQ(cfg.sneak_max_distance, 3200.0f);
  EXPECT_FLOAT_EQ(cfg.power_armor_battery_drain_rate, 0.12f);
  EXPECT_EQ(cfg.overridden_count, 3u);

  radicle_compass_marker_info* marker = nullptr;
  ASSERT_EQ(radicle_compass_marker_resolve(abi, winner_c(abi, 0x811), 0.0f, 0.0f, 0.0f, 0.0f, &marker),
            RADICLE_STATUS_OK);
  ASSERT_NE(marker, nullptr);
  EXPECT_EQ(marker->has_map_marker, 1u);
  EXPECT_EQ(marker->marker_type, 0x001Au);
  EXPECT_EQ(marker->marker_flags, 0x03u);
  EXPECT_EQ(marker->has_position, 1u);
  EXPECT_NEAR(marker->distance_2d, 100.0f, 0.01f);
  EXPECT_NEAR(marker->bearing_deg, 90.0f, 0.01f);
  EXPECT_EQ(marker->within_visible_range, 1u);
  EXPECT_STREQ(marker->full_name.text, "Sanctuary Location");
  radicle_compass_marker_free(marker);
  radicle_env_destroy(abi);
}

TEST_F(UiHudBarterDecodersTest, PipboyHolotapeAndCategoryClassifier) {
  fo4::test::ByteWriter note_data;
  note_data.u32(100);
  note_data.f32(0.0f);

  fo4::test::ByteWriter junk_data;
  junk_data.u32(15);
  junk_data.f32(2.5f);

  write_plugin({
      {"NOTE", 0x820, {
          {"FULL", zstr("Red Menace")},
          {"DNAM", u8_bytes({2u})},
          {"PNAM", zstr("RedMenace.swf")},
          {"MODL", zstr("Props\\Holotape.nif")},
          {"DATA", note_data.bytes},
      }},
      {"MISC", 0x821, {
          {"FULL", zstr("Desk Fan")},
          {"DATA", junk_data.bytes},
          {"CVPA", words({0x900, 2})},
          {"CVPA", words({0x901, 2})},
      }},
  });

  auto* abi = load_c_env();
  ASSERT_NE(abi, nullptr);

  radicle_holotape_info* holo = nullptr;
  ASSERT_EQ(radicle_holotape_decode(abi, winner_c(abi, 0x820), &holo), RADICLE_STATUS_OK);
  ASSERT_NE(holo, nullptr);
  EXPECT_STREQ(holo->full_name.text, "Red Menace");
  EXPECT_EQ(holo->note_type, 2u);
  EXPECT_STREQ(holo->program_swf, "RedMenace.swf");
  EXPECT_EQ(holo->is_minigame, 1u);
  EXPECT_EQ(holo->has_terminal, 0u);
  EXPECT_EQ(holo->value, 100u);
  radicle_holotape_free(holo);

  radicle_pipboy_category_info cat{};
  ASSERT_EQ(radicle_pipboy_classify_record(abi, winner_c(abi, 0x821), &cat), RADICLE_STATUS_OK);
  EXPECT_EQ(cat.tab, RADICLE_PIPBOY_TAB_INV);
  EXPECT_EQ(cat.subtab, RADICLE_PIPBOY_SUBTAB_JUNK);
  EXPECT_EQ(cat.is_junk, 1u);
  EXPECT_EQ(cat.value, 15u);
  EXPECT_FLOAT_EQ(cat.weight, 2.5f);
  radicle_env_destroy(abi);
}

TEST_F(UiHudBarterDecodersTest, FavoritesVatsDialogueUiMetadata) {
  fo4::test::ByteWriter weap_dnam;
  for (int i = 0; i < 16; ++i) weap_dnam.u32(0);
  weap_dnam.f32(22.5f);

  write_plugin({
      {"GMST", 0x830, {{"EDID", zstr("fVATSMaxEngageDistance")}, {"DATA", floats({5000.0f})}}},
      {"WEAP", 0x831, {{"DNAM", weap_dnam.bytes}, {"ETYP", words({0x910})}}},
      {"INFO", 0x832, {{"ENAM", u16_bytes({0x0002u})}, {"IOVR", u8_bytes({2u})}, {"ANAM", words({0x911})}}},
  });

  auto* abi = load_c_env();
  ASSERT_NE(abi, nullptr);

  radicle_favorites_vats_dialogue_ui_config cfg{};
  ASSERT_EQ(radicle_favorites_vats_dialogue_ui_config_read(abi, &cfg), RADICLE_STATUS_OK);
  EXPECT_EQ(cfg.favorites_cross_slots, 12);
  EXPECT_FLOAT_EQ(cfg.vats_max_engage_distance, 5000.0f);
  EXPECT_FLOAT_EQ(cfg.speech_challenge_easy_chance, 1.0f);
  EXPECT_FLOAT_EQ(cfg.speech_challenge_medium_chance, 0.65f);
  EXPECT_FLOAT_EQ(cfg.speech_challenge_hard_chance, 0.35f);
  EXPECT_EQ(cfg.overridden_count, 1u);

  radicle_ui_binding_metadata weap_meta{};
  ASSERT_EQ(radicle_ui_binding_metadata_decode(abi, winner_c(abi, 0x831), &weap_meta), RADICLE_STATUS_OK);
  EXPECT_EQ(weap_meta.can_favorite, 1u);
  EXPECT_EQ(weap_meta.default_slot_group, 1u);
  EXPECT_EQ(weap_meta.has_vats_data, 1u);
  EXPECT_FLOAT_EQ(weap_meta.vats_ap_cost, 22.5f);
  EXPECT_EQ(weap_meta.equip_type.local_id, 0x910u);

  radicle_ui_binding_metadata info_meta{};
  ASSERT_EQ(radicle_ui_binding_metadata_decode(abi, winner_c(abi, 0x832), &info_meta), RADICLE_STATUS_OK);
  EXPECT_EQ(info_meta.can_favorite, 0u);
  EXPECT_EQ(info_meta.dialogue_response_slot, 3u);
  EXPECT_EQ(info_meta.speech_challenge_level, 2u);
  EXPECT_EQ(info_meta.camera_target_form.local_id, 0x911u);
  radicle_env_destroy(abi);
}

TEST_F(UiHudBarterDecodersTest, BarterCurveVendorChestAndQuickLootPreview) {
  fo4::test::ByteWriter venv;
  venv.u16(8);
  venv.u16(20);
  venv.u16(512);
  venv.u16(0);
  venv.u8(1);
  venv.u8(0);

  fo4::test::ByteWriter item_data;
  item_data.u32(50);
  item_data.f32(1.5f);

  write_plugin({
      {"GMST", 0x840, {{"EDID", zstr("fBarterMax")}, {"DATA", floats({3.5f})}}},
      {"MISC", 0x841, {{"FULL", zstr("Stimpak Case")}, {"DATA", item_data.bytes}}},
      {"CONT", 0x842, {{"FULL", zstr("Vendor Chest")}, {"CNTO", words({0x841, 3})}}},
      {"REFR", 0x843, {{"NAME", words({0x842})}, {"XLOC", u8_bytes({50u})}, {"XOWN", words({0x844})}}},
      {"FACT", 0x844, {{"DATA", words({0x4000u})}, {"VENC", words({0x843})}, {"VENV", venv.bytes}}},
      {"NPC_", 0x845, {{"SNAM", words({0x844, 0})}}},
  });

  auto* abi = load_c_env();
  ASSERT_NE(abi, nullptr);

  radicle_barter_curve_config bcfg{};
  ASSERT_EQ(radicle_barter_curve_config_read(abi, &bcfg), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(bcfg.barter_max, 3.5f);
  EXPECT_EQ(bcfg.overridden_count, 1u);

  radicle_barter_price_quote quote{};
  ASSERT_EQ(radicle_barter_evaluate_prices(&bcfg, 100.0f, 10.0f, 1.0f, 1.0f, &quote), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(quote.buy_multiplier, 2.0f);
  EXPECT_EQ(quote.buy_price, 200u);
  EXPECT_EQ(quote.sell_price, 50u);

  radicle_vendor_info vendor{};
  ASSERT_EQ(radicle_vendor_info_decode(abi, winner_c(abi, 0x845), &vendor), RADICLE_STATUS_OK);
  EXPECT_EQ(vendor.is_vendor, 1u);
  EXPECT_EQ(vendor.vendor_faction.local_id, 0x844u);
  EXPECT_EQ(vendor.merchant_container_ref.local_id, 0x843u);
  EXPECT_EQ(vendor.merchant_container_base.local_id, 0x842u);
  EXPECT_EQ(vendor.start_hour, 8u);
  EXPECT_EQ(vendor.end_hour, 20u);
  EXPECT_EQ(vendor.only_buys_stolen, 1u);

  radicle_quickloot_preview* preview = nullptr;
  ASSERT_EQ(radicle_quickloot_preview_resolve(abi, winner_c(abi, 0x843), &preview), RADICLE_STATUS_OK);
  ASSERT_NE(preview, nullptr);
  EXPECT_EQ(preview->is_locked, 1u);
  EXPECT_EQ(preview->lock_level, 50u);
  EXPECT_EQ(preview->is_owned, 1u);
  EXPECT_EQ(preview->item_count, 1u);
  EXPECT_EQ(preview->total_item_count, 3u);
  EXPECT_EQ(preview->total_value, 150u);
  EXPECT_FLOAT_EQ(preview->total_weight, 4.5f);
  radicle_quickloot_preview_free(preview);
  radicle_env_destroy(abi);
}

TEST_F(UiHudBarterDecodersTest, LockpickCurveAndTerminalHackingDecoder) {
  write_plugin({
      {"TERM", 0x850, {
          {"FULL", zstr("Overseer Terminal")},
          {"NAM0", zstr("ROBCO INDUSTRIES")},
          {"WNAM", zstr("WELCOME")},
          {"BTXT", zstr("Entry 1")},
          {"ITXT", zstr("Open Submenu")},
          {"TNAM", words({0x852})},
          {"CNTO", words({0x853, 1})},
      }},
      {"REFR", 0x851, {{"NAME", words({0x850})}, {"XLOC", u8_bytes({75u})}}},
  });

  auto* abi = load_c_env();
  ASSERT_NE(abi, nullptr);

  radicle_lockpick_curve_config lcfg{};
  ASSERT_EQ(radicle_lockpick_curve_config_read(abi, &lcfg), RADICLE_STATUS_OK);
  radicle_lockpick_difficulty_profile prof{};
  ASSERT_EQ(radicle_lockpick_evaluate_difficulty(&lcfg, 75u, 1.0f, &prof), RADICLE_STATUS_OK);
  EXPECT_EQ(prof.tier, 3u);
  EXPECT_EQ(prof.required_perk_rank, 2u);
  EXPECT_GT(prof.sweet_spot_angle_deg, 2.0f);

  radicle_terminal_hacking_info* hack = nullptr;
  ASSERT_EQ(radicle_terminal_hacking_decode(abi, winner_c(abi, 0x851), &hack), RADICLE_STATUS_OK);
  ASSERT_NE(hack, nullptr);
  EXPECT_EQ(hack->terminal.local_id, 0x850u);
  EXPECT_EQ(hack->source_ref.local_id, 0x851u);
  EXPECT_EQ(hack->hacking_difficulty_tier, 3u);
  EXPECT_EQ(hack->word_length, 9u);
  EXPECT_EQ(hack->required_perk_rank, 2u);
  EXPECT_EQ(hack->body_text_count, 1u);
  EXPECT_EQ(hack->menu_item_count, 1u);
  ASSERT_EQ(hack->sub_terminal_count, 1u);
  EXPECT_EQ(hack->sub_terminals[0].local_id, 0x852u);
  ASSERT_EQ(hack->holotape_count, 1u);
  EXPECT_EQ(hack->holotapes[0].local_id, 0x853u);
  radicle_terminal_hacking_free(hack);
  radicle_env_destroy(abi);
}

TEST_F(UiHudBarterDecodersTest, WorkshopCraftingRecipeAndCategoryMetadata) {
  fo4::test::ByteWriter obnd;
  obnd.u16(static_cast<std::uint16_t>(static_cast<std::int16_t>(-10)));
  obnd.u16(static_cast<std::uint16_t>(static_cast<std::int16_t>(-20)));
  obnd.u16(0);
  obnd.u16(10);
  obnd.u16(20);
  obnd.u16(40);

  write_plugin({
      {"KYWD", 0x860, {
          {"EDID", zstr("WorkshopRecipeFilterTurrets")},
          {"FULL", zstr("Turrets")},
          {"CNAM", u8_bytes({255, 128, 64, 255})},
          {"TNAM", words({5u})},
      }},
      {"CMPO", 0x861, {{"FULL", zstr("Steel")}}},
      {"STAT", 0x862, {
          {"MODL", zstr("Actors\\Turret\\Turret.nif")},
          {"PTRN", words({0x865})},
          {"OBND", obnd.bytes},
      }},
      {"COBJ", 0x863, {
          {"BNAM", words({0x864})},
          {"CNAM", words({0x862})},
          {"FNAM", words({0x860})},
          {"FVPA", words({0x861, 8})},
          {"INTV", u16_bytes({1u, 10u})},
          {"CTDA", ctda_has_perk(0x866, 2.0f)},
      }},
  });

  auto* abi = load_c_env();
  ASSERT_NE(abi, nullptr);

  radicle_crafting_category_metadata* cat = nullptr;
  ASSERT_EQ(radicle_crafting_category_decode(abi, winner_c(abi, 0x860), &cat), RADICLE_STATUS_OK);
  ASSERT_NE(cat, nullptr);
  EXPECT_STREQ(cat->editor_id, "WorkshopRecipeFilterTurrets");
  EXPECT_STREQ(cat->full_name.text, "Turrets");
  EXPECT_EQ(cat->has_color, 1u);
  EXPECT_EQ(cat->color_rgba[0], 255u);
  EXPECT_EQ(cat->keyword_type, 5u);
  radicle_crafting_category_metadata_free(cat);

  radicle_crafting_recipe_resolved* recipe = nullptr;
  ASSERT_EQ(radicle_crafting_recipe_resolve(abi, winner_c(abi, 0x863), &recipe), RADICLE_STATUS_OK);
  ASSERT_NE(recipe, nullptr);
  EXPECT_EQ(recipe->workbench_keyword.local_id, 0x864u);
  EXPECT_EQ(recipe->created_object.local_id, 0x862u);
  EXPECT_STREQ(recipe->preview_model, "Actors\\Turret\\Turret.nif");
  EXPECT_EQ(recipe->preview_transform.local_id, 0x865u);
  EXPECT_EQ(recipe->has_preview_bounds, 1u);
  EXPECT_EQ(recipe->preview_bounds.max_z, 40);
  ASSERT_EQ(recipe->category_count, 1u);
  EXPECT_STREQ(recipe->categories[0].full_name.text, "Turrets");
  ASSERT_EQ(recipe->ingredient_count, 1u);
  EXPECT_EQ(recipe->ingredients[0].count, 8u);
  EXPECT_EQ(recipe->ingredients[0].is_component, 1u);
  ASSERT_EQ(recipe->perk_gate_count, 1u);
  EXPECT_EQ(recipe->perk_gates[0].perk.local_id, 0x866u);
  EXPECT_EQ(recipe->perk_gates[0].required_rank, 2u);
  radicle_crafting_recipe_resolved_free(recipe);
  radicle_env_destroy(abi);
}

TEST_F(UiHudBarterDecodersTest, RefusalsMissingBaseAndErrorPaths) {
  write_plugin({
      {"MISC", 0x870, {{"FULL", zstr("Plain Misc")}}},
      {"LCTN", 0x871, {{"FULL", zstr("Unlinked Location")}, {"MNAM", words({0x999})}}},
      {"REFR", 0x872, {{"NAME", words({0x998})}}},
      {"REFR", 0x873, {{"NAME", words({0x870})}}},
      {"NPC_", 0x874, {}},
      {"COBJ", 0x875, {
          {"CTDA", ctda_has_perk_op(0x880, 0u, 0.0f)},
          {"CTDA", ctda_has_perk_op(0x881, 4u, 1.0f)},
          {"CTDA", ctda_has_perk_op(0x882, 5u, 0.0f)},
          {"CTDA", ctda_has_perk_op(0x883, 1u, 0.0f)},
          {"CTDA", ctda_has_perk_op(0x884, 2u, 1.0f)},
          {"CTDA", ctda_has_perk_op(0x885, 0u, 3.0f)},
      }},
  });

  auto* abi = load_c_env();
  ASSERT_NE(abi, nullptr);
  const auto* misc_rec = winner_c(abi, 0x870);

  radicle_hud_stealth_config hud_cfg{};
  EXPECT_EQ(radicle_hud_stealth_config_read(nullptr, &hud_cfg), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hud_stealth_config_read(abi, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_barter_curve_config bcfg{};
  ASSERT_EQ(radicle_barter_curve_config_read(abi, &bcfg), RADICLE_STATUS_OK);
  radicle_barter_price_quote quote{};
  EXPECT_EQ(radicle_barter_evaluate_prices(nullptr, 10.0f, 5.0f, 1.0f, 1.0f, &quote), RADICLE_STATUS_INVALID_ARGUMENT);

  ASSERT_EQ(radicle_barter_evaluate_prices(&bcfg, std::numeric_limits<float>::quiet_NaN(), 5.0f, 1.0f, 1.0f, &quote),
            RADICLE_STATUS_OK);
  EXPECT_EQ(quote.buy_price, 0u);
  EXPECT_EQ(quote.sell_price, 0u);

  ASSERT_EQ(radicle_barter_evaluate_prices(&bcfg, std::numeric_limits<float>::infinity(), 5.0f, 1.0f, 1.0f, &quote),
            RADICLE_STATUS_OK);
  EXPECT_EQ(quote.buy_price, 0u);
  EXPECT_EQ(quote.sell_price, 0u);

  ASSERT_EQ(radicle_barter_evaluate_prices(&bcfg, -50.0f, 5.0f, 1.0f, 1.0f, &quote), RADICLE_STATUS_OK);
  EXPECT_EQ(quote.buy_price, 0u);
  EXPECT_EQ(quote.sell_price, 0u);

  ASSERT_EQ(radicle_barter_evaluate_prices(&bcfg, 1e30f, 0.0f, 1.0f, 1.0f, &quote), RADICLE_STATUS_OK);
  EXPECT_EQ(quote.buy_price, std::numeric_limits<std::uint32_t>::max());

  radicle_compass_marker_info* marker = nullptr;
  EXPECT_EQ(radicle_compass_marker_resolve(abi, misc_rec, 0, 0, 0, 0, &marker), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(marker, nullptr);

  ASSERT_EQ(radicle_compass_marker_resolve(abi, winner_c(abi, 0x871), 0, 0, 0, 0, &marker), RADICLE_STATUS_OK);
  ASSERT_NE(marker, nullptr);
  EXPECT_EQ(marker->has_position, 0u);
  radicle_compass_marker_free(marker);

  radicle_holotape_info* holo = nullptr;
  EXPECT_EQ(radicle_holotape_decode(abi, misc_rec, &holo), RADICLE_STATUS_PARSE_ERROR);

  radicle_vendor_info vendor{};
  EXPECT_EQ(radicle_vendor_info_decode(abi, misc_rec, &vendor), RADICLE_STATUS_PARSE_ERROR);
  ASSERT_EQ(radicle_vendor_info_decode(abi, winner_c(abi, 0x874), &vendor), RADICLE_STATUS_OK);
  EXPECT_EQ(vendor.is_vendor, 0u);

  radicle_quickloot_preview* preview = nullptr;
  ASSERT_EQ(radicle_quickloot_preview_resolve(abi, winner_c(abi, 0x872), &preview), RADICLE_STATUS_OK);
  ASSERT_NE(preview, nullptr);
  EXPECT_EQ(preview->is_empty, 1u);
  EXPECT_EQ(preview->item_count, 0u);
  radicle_quickloot_preview_free(preview);

  radicle_terminal_hacking_info* hack = nullptr;
  EXPECT_EQ(radicle_terminal_hacking_decode(abi, misc_rec, &hack), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_terminal_hacking_decode(abi, winner_c(abi, 0x872), &hack), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_terminal_hacking_decode(abi, winner_c(abi, 0x873), &hack), RADICLE_STATUS_PARSE_ERROR);

  radicle_crafting_category_metadata* cat = nullptr;
  EXPECT_EQ(radicle_crafting_category_decode(abi, misc_rec, &cat), RADICLE_STATUS_PARSE_ERROR);

  radicle_crafting_recipe_resolved* recipe = nullptr;
  EXPECT_EQ(radicle_crafting_recipe_resolve(abi, misc_rec, &recipe), RADICLE_STATUS_PARSE_ERROR);
  ASSERT_EQ(radicle_crafting_recipe_resolve(abi, winner_c(abi, 0x875), &recipe), RADICLE_STATUS_OK);
  ASSERT_NE(recipe, nullptr);
  ASSERT_EQ(recipe->perk_gate_count, 3u);
  EXPECT_EQ(recipe->perk_gates[0].perk.local_id, 0x883u);
  EXPECT_EQ(recipe->perk_gates[0].required_rank, 1u);
  EXPECT_EQ(recipe->perk_gates[1].perk.local_id, 0x884u);
  EXPECT_EQ(recipe->perk_gates[1].required_rank, 2u);
  EXPECT_EQ(recipe->perk_gates[2].perk.local_id, 0x885u);
  EXPECT_EQ(recipe->perk_gates[2].required_rank, 3u);
  radicle_crafting_recipe_resolved_free(recipe);
  radicle_env_destroy(abi);
}

}  // namespace
