#include "fo4/c_api_dialogue.h"
#include "fo4/c_api_records.h"
#include "fo4/c_api_sound.h"
#include "fo4/c_api_ui_records.h"
#include "fo4/environment/typed_ui_audio_decoders.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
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

std::vector<std::byte> dummy_ctda() {
  fo4::test::ByteWriter out;
  out.u8(0);
  out.u8(0);
  out.u8(0);
  out.u8(0);
  out.f32(1.0f);
  out.u16(14);
  out.u16(0);
  out.i32(0);
  out.i32(0);
  out.u32(0);
  out.u32(0);
  out.i32(-1);
  return out.bytes;
}

class TypedUiAudioDecodersTest : public testing::Test {
protected:
  void SetUp() override {
    root = std::filesystem::temp_directory_path() /
           ("radicle_typed_ui_audio_" +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    path = root / "TypedUiAudio.esm";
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

  fo4::env::Environment load_env() const {
    const std::filesystem::path paths[] = {path};
    return fo4::env::Environment::load(paths);
  }

  const fo4::env::RecordRef& record(const fo4::env::Environment& env, std::uint32_t id) const {
    return *env.winner(fo4::FormKey{fo4::PluginKey::from_filename("TypedUiAudio.esm"),
                                    fo4::LocalFormId{id}});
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
    EXPECT_EQ(radicle_env_winner(abi, radicle_form_key{"TypedUiAudio.esm", id}, &handle),
              RADICLE_STATUS_OK);
    return handle;
  }

  std::filesystem::path root;
  std::filesystem::path path;
};

TEST_F(TypedUiAudioDecodersTest, ImageSpaceDecodesEnamFallbackAndModernSubrecords) {
  const auto enam = floats({1.5f, 0.2f, 0.8f, 0.4f, 2.0f, 1.1f, 0.9f,
                            0.75f, 1.05f, 1.25f, 0.3f, 0.2f, 0.4f, 0.6f});
  const auto hnam = floats({2.5f, 0.35f, 0.9f, 0.6f, 3.0f, 0.5f, 1.4f, 1.2f, 0.18f});
  const auto cnam = floats({0.85f, 1.15f, 1.35f});
  const auto tnam = floats({0.5f, 0.9f, 0.5f, 0.1f});
  fo4::test::ByteWriter dnam;
  dnam.f32(0.7f);
  dnam.f32(512.0f);
  dnam.f32(1024.0f);
  dnam.u16(0);
  dnam.u16(4);
  dnam.f32(0.45f);
  dnam.f32(0.25f);

  write_plugin({
      {"IMGS", 0x800, {{"ENAM", enam}}},
      {"IMGS", 0x801, {{"ENAM", enam}, {"HNAM", hnam}, {"CNAM", cnam}, {"TNAM", tnam},
                       {"DNAM", dnam.bytes}, {"TX00", zstr("Textures\\LUT\\Default.dds")}}},
  });

  const auto env = load_env();
  const auto legacy = fo4::env::decode_image_space(env, record(env, 0x800));
  ASSERT_TRUE(legacy.hdr);
  EXPECT_FLOAT_EQ(legacy.hdr->eye_adapt_speed, 1.5f);
  EXPECT_FLOAT_EQ(legacy.hdr->auto_exposure_min, 2.0f);
  EXPECT_FLOAT_EQ(legacy.hdr->auto_exposure_max, 2.0f);
  ASSERT_TRUE(legacy.cinematic);
  EXPECT_FLOAT_EQ(legacy.cinematic->saturation, 0.75f);
  ASSERT_TRUE(legacy.tint);
  EXPECT_FLOAT_EQ(legacy.tint->b, 0.6f);
  EXPECT_FALSE(legacy.dof);

  auto* abi = load_c_env();
  radicle_image_space* view = nullptr;
  ASSERT_EQ(radicle_image_space_decode(abi, winner_c(abi, 0x801), &view), RADICLE_STATUS_OK);
  ASSERT_NE(view, nullptr);
  EXPECT_EQ(view->has_hdr, 1);
  EXPECT_FLOAT_EQ(view->hdr_eye_adapt_speed, 2.5f);
  EXPECT_FLOAT_EQ(view->hdr_middle_gray, 0.18f);
  EXPECT_EQ(view->has_cinematic, 1);
  EXPECT_FLOAT_EQ(view->cinematic_contrast, 1.35f);
  EXPECT_EQ(view->has_tint, 1);
  EXPECT_FLOAT_EQ(view->tint_r, 0.9f);
  EXPECT_EQ(view->has_dof, 1);
  EXPECT_FLOAT_EQ(view->dof_distance, 512.0f);
  EXPECT_EQ(view->dof_sky_blur_radius, 4u);
  EXPECT_FLOAT_EQ(view->dof_vignette_strength, 0.25f);
  ASSERT_NE(view->lut, nullptr);
  EXPECT_STREQ(view->lut, "Textures\\LUT\\Default.dds");
  radicle_image_space_free(view);
  radicle_env_destroy(abi);
}

TEST_F(TypedUiAudioDecodersTest, BookLoadingScreenAndMessageDecodeTypedFields) {
  fo4::test::ByteWriter book_data;
  book_data.u32(75);
  book_data.f32(0.5f);

  fo4::test::ByteWriter book_dnam_perk;
  book_dnam_perk.u8(0x10);
  book_dnam_perk.u32(0x820);
  book_dnam_perk.u32(12);
  book_dnam_perk.u32(24);

  fo4::test::ByteWriter book_dnam_plain;
  book_dnam_plain.u8(0x02);
  book_dnam_plain.u32(0x820);
  book_dnam_plain.u32(0);
  book_dnam_plain.u32(0);

  fo4::test::ByteWriter lscr_onam;
  lscr_onam.u16(static_cast<std::uint16_t>(static_cast<std::int16_t>(-45)));
  lscr_onam.u16(static_cast<std::uint16_t>(static_cast<std::int16_t>(90)));

  write_plugin({
      {"BOOK", 0x800, {{"FULL", zstr("Grognak #1")}, {"DESC", zstr("Body text")},
                       {"CNAM", zstr("Short text")}, {"DATA", book_data.bytes},
                       {"DNAM", book_dnam_perk.bytes}, {"MODL", zstr("Props\\Book.nif")},
                       {"INAM", words({0x821})}, {"FIMD", words({0x822})},
                       {"YNAM", words({0x823})}, {"ZNAM", words({0x824})},
                       {"ICON", zstr("Icons\\Book.dds")}, {"MICO", zstr("Icons\\Msg.dds")}}},
      {"BOOK", 0x801, {{"DNAM", book_dnam_plain.bytes}}},
      {"LSCR", 0x802, {{"DESC", zstr("Tip text")}, {"CTDA", dummy_ctda()},
                       {"NNAM", words({0x830})}, {"TNAM", words({0x831})},
                       {"ONAM", lscr_onam.bytes}, {"ZNAM", floats({0.5f, 2.0f})},
                       {"MOD2", zstr("Cameras\\LoadCam.nif")},
                       {"RNAM", floats({1.0f, 2.0f, 3.0f})},
                       {"XNAM", floats({4.0f, 5.0f, 6.0f})},
                       {"SNAM", floats({1.25f})}}},
      {"MESG", 0x803, {{"FULL", zstr("Confirm")}, {"DESC", zstr("Proceed?")},
                       {"NNAM", zstr("Short")}, {"INAM", words({3})},
                       {"QNAM", words({0x840})}, {"DNAM", words({1})},
                       {"TNAM", words({5})}, {"SNAM", zstr("Interface\\Msg.swf")},
                       {"ITXT", zstr("Yes")}, {"CTDA", dummy_ctda()},
                       {"ITXT", zstr("No")}}},
  });

  auto* abi = load_c_env();

  radicle_book_info* book = nullptr;
  ASSERT_EQ(radicle_book_decode(abi, winner_c(abi, 0x800), &book), RADICLE_STATUS_OK);
  EXPECT_EQ(book->full_name.kind, RADICLE_NAME_INLINE);
  EXPECT_STREQ(book->full_name.text, "Grognak #1");
  EXPECT_STREQ(book->description.text, "Body text");
  EXPECT_EQ(book->has_data, 1);
  EXPECT_EQ(book->value, 75u);
  EXPECT_FLOAT_EQ(book->weight, 0.5f);
  EXPECT_EQ(book->has_dnam, 1);
  EXPECT_EQ(book->flags, 0x10u);
  EXPECT_EQ(book->teaches_form.local_id, 0x820u);
  EXPECT_EQ(book->text_offset_x, 12u);
  EXPECT_EQ(book->text_offset_y, 24u);
  EXPECT_STREQ(book->model, "Props\\Book.nif");
  EXPECT_EQ(book->inventory_art.local_id, 0x821u);
  EXPECT_EQ(book->pickup_sound.local_id, 0x823u);
  EXPECT_EQ(book->putdown_sound.local_id, 0x824u);
  radicle_book_free(book);

  radicle_book_info* plain_book = nullptr;
  ASSERT_EQ(radicle_book_decode(abi, winner_c(abi, 0x801), &plain_book), RADICLE_STATUS_OK);
  EXPECT_EQ(plain_book->teaches_raw, 0x820u);
  EXPECT_EQ(plain_book->teaches_form.plugin, nullptr);
  radicle_book_free(plain_book);

  radicle_loading_screen_info* lscr = nullptr;
  ASSERT_EQ(radicle_loading_screen_decode(abi, winner_c(abi, 0x802), &lscr), RADICLE_STATUS_OK);
  EXPECT_STREQ(lscr->description.text, "Tip text");
  EXPECT_EQ(lscr->loading_screen_nif.local_id, 0x830u);
  EXPECT_EQ(lscr->transform.local_id, 0x831u);
  EXPECT_EQ(lscr->has_rotation_limits, 1);
  EXPECT_EQ(lscr->rotation_min, -45);
  EXPECT_EQ(lscr->rotation_max, 90);
  EXPECT_EQ(lscr->has_zoom_limits, 1);
  EXPECT_FLOAT_EQ(lscr->zoom_min, 0.5f);
  EXPECT_FLOAT_EQ(lscr->zoom_max, 2.0f);
  EXPECT_STREQ(lscr->camera_path, "Cameras\\LoadCam.nif");
  EXPECT_EQ(lscr->has_rotation, 1);
  EXPECT_FLOAT_EQ(lscr->rotation[2], 3.0f);
  EXPECT_EQ(lscr->has_offset, 1);
  EXPECT_FLOAT_EQ(lscr->offset[1], 5.0f);
  EXPECT_EQ(lscr->has_scale, 1);
  EXPECT_FLOAT_EQ(lscr->scale, 1.25f);
  EXPECT_EQ(lscr->condition_count, 1u);
  radicle_loading_screen_free(lscr);

  radicle_message_info* mesg = nullptr;
  ASSERT_EQ(radicle_message_decode(abi, winner_c(abi, 0x803), &mesg), RADICLE_STATUS_OK);
  EXPECT_STREQ(mesg->full_name.text, "Confirm");
  EXPECT_STREQ(mesg->description.text, "Proceed?");
  EXPECT_EQ(mesg->owner_quest.local_id, 0x840u);
  EXPECT_EQ(mesg->flags, 1u);
  EXPECT_EQ(mesg->display_time, 5u);
  EXPECT_STREQ(mesg->swf, "Interface\\Msg.swf");
  ASSERT_EQ(mesg->button_count, 2u);
  EXPECT_STREQ(mesg->buttons[0].text.text, "Yes");
  EXPECT_EQ(mesg->buttons[0].condition_count, 1u);
  EXPECT_STREQ(mesg->buttons[1].text.text, "No");
  EXPECT_EQ(mesg->buttons[1].condition_count, 0u);
  radicle_message_free(mesg);

  radicle_env_destroy(abi);
}

TEST_F(TypedUiAudioDecodersTest, AudioRecordsAndWeaponSoundsDecodeTypedFields) {
  fo4::test::ByteWriter snct_vnam;
  snct_vnam.u16(32768);
  fo4::test::ByteWriter snct_unam;
  snct_unam.u16(65535);

  fo4::test::ByteWriter must_lnam;
  must_lnam.f32(1.25f);
  must_lnam.f32(30.5f);
  must_lnam.u32(2);

  fo4::test::ByteWriter revb_data;
  revb_data.u16(1250);
  revb_data.u16(5000);
  revb_data.u8(static_cast<std::uint8_t>(static_cast<std::int8_t>(-10)));
  revb_data.u8(static_cast<std::uint8_t>(static_cast<std::int8_t>(-6)));
  revb_data.u8(static_cast<std::uint8_t>(static_cast<std::int8_t>(-4)));
  revb_data.u8(static_cast<std::uint8_t>(static_cast<std::int8_t>(2)));
  revb_data.u8(80);
  revb_data.u8(12);
  revb_data.u8(24);
  revb_data.u8(95);
  revb_data.u8(90);
  revb_data.u8(1);

  fo4::test::ByteWriter aspc_xtri;
  aspc_xtri.u8(1);
  fo4::test::ByteWriter aspc_wnam;
  aspc_wnam.u16(600);

  fo4::test::ByteWriter weap_dnam;
  weap_dnam.bytes.resize(132, std::byte{0});
  auto put_u32 = [&](std::size_t off, std::uint32_t v) { weap_dnam.patch_u32(off, v); };
  put_u32(69, 2);
  put_u32(73, 0x901);
  put_u32(77, 0x902);
  put_u32(81, 0x903);
  put_u32(85, 0x904);
  put_u32(89, 0);
  put_u32(93, 0x906);
  put_u32(97, 0x907);
  put_u32(101, 0x908);

  write_plugin({
      {"SNCT", 0x800, {{"FULL", zstr("SFX")}, {"FNAM", words({0x05})},
                       {"PNAM", words({0x810})}, {"ONAM", words({0x811})},
                       {"VNAM", snct_vnam.bytes}, {"UNAM", snct_unam.bytes},
                       {"MNAM", floats({0.2f})}, {"CNAM", floats({0.8f})}}},
      {"MUST", 0x801, {{"CNAM", words({0x23F678C3u})}, {"FLTV", floats({64.0f})},
                       {"DNAM", floats({3.5f})}, {"ANAM", zstr("Music\\Explore.xwm")},
                       {"BNAM", zstr("Music\\Finale.xwm")}, {"LNAM", must_lnam.bytes},
                       {"FNAM", floats({10.0f, 20.0f})}, {"SNAM", words({0x850, 0x851})},
                       {"CTDA", dummy_ctda()}}},
      {"REVB", 0x802, {{"DATA", revb_data.bytes}, {"ANAM", words({7})}}},
      {"ASPC", 0x803, {{"SNAM", words({0x860})}, {"RDAT", words({0x861})},
                       {"BNAM", words({0x802})}, {"XTRI", aspc_xtri.bytes},
                       {"WNAM", aspc_wnam.bytes}}},
      {"WEAP", 0x804, {{"DNAM", weap_dnam.bytes}, {"YNAM", words({0x909})},
                       {"ZNAM", words({0x90A})}, {"STCP", words({0x90B})}}},
  });

  auto* abi = load_c_env();

  const radicle_sound_category_info* snct = nullptr;
  ASSERT_EQ(radicle_sound_category_decode(abi, winner_c(abi, 0x800), &snct), RADICLE_STATUS_OK);
  EXPECT_STREQ(snct->full_name, "SFX");
  EXPECT_EQ(snct->flags, 0x05u);
  EXPECT_EQ(snct->parent_category.local_id, 0x810u);
  EXPECT_EQ(snct->menu_slider_category.local_id, 0x811u);
  EXPECT_EQ(snct->static_volume_raw, 32768u);
  EXPECT_NEAR(snct->static_volume_multiplier, 0.5f, 0.001f);
  EXPECT_FLOAT_EQ(snct->default_menu_value, 1.0f);
  EXPECT_FLOAT_EQ(snct->min_frequency_multiplier, 0.2f);
  EXPECT_FLOAT_EQ(snct->sidechain_target_multiplier, 0.8f);
  radicle_sound_category_free(snct);

  const radicle_music_track_info* must = nullptr;
  ASSERT_EQ(radicle_music_track_decode(abi, winner_c(abi, 0x801), &must), RADICLE_STATUS_OK);
  EXPECT_EQ(must->track_type, 0x23F678C3u);
  EXPECT_FLOAT_EQ(must->duration, 64.0f);
  EXPECT_FLOAT_EQ(must->fade_out, 3.5f);
  EXPECT_STREQ(must->track_file, "Music\\Explore.xwm");
  EXPECT_STREQ(must->finale_file, "Music\\Finale.xwm");
  EXPECT_EQ(must->has_loop, 1);
  EXPECT_FLOAT_EQ(must->loop_begins, 1.25f);
  EXPECT_FLOAT_EQ(must->loop_ends, 30.5f);
  EXPECT_EQ(must->loop_count, 2u);
  ASSERT_EQ(must->cue_point_count, 2u);
  EXPECT_FLOAT_EQ(must->cue_points[1], 20.0f);
  ASSERT_EQ(must->subtrack_count, 2u);
  EXPECT_EQ(must->subtracks[1].local_id, 0x851u);
  EXPECT_EQ(must->condition_count, 1u);
  radicle_music_track_free(must);

  radicle_reverb_info revb{};
  ASSERT_EQ(radicle_reverb_decode(abi, winner_c(abi, 0x802), &revb), RADICLE_STATUS_OK);
  EXPECT_EQ(revb.has_data, 1);
  EXPECT_EQ(revb.decay_time, 1250u);
  EXPECT_EQ(revb.hf_reference, 5000u);
  EXPECT_EQ(revb.room_filter, -10);
  EXPECT_EQ(revb.room_hf_filter, -6);
  EXPECT_EQ(revb.reflections, -4);
  EXPECT_EQ(revb.reverb_amp, 2);
  EXPECT_EQ(revb.diffusion, 95u);
  EXPECT_EQ(revb.density, 90u);
  EXPECT_EQ(revb.reverb_class, 7u);

  radicle_acoustic_space_info aspc{};
  ASSERT_EQ(radicle_acoustic_space_decode(abi, winner_c(abi, 0x803), &aspc), RADICLE_STATUS_OK);
  EXPECT_EQ(aspc.looping_sound.local_id, 0x860u);
  EXPECT_EQ(aspc.region_sound.local_id, 0x861u);
  EXPECT_EQ(aspc.reverb.local_id, 0x802u);
  EXPECT_EQ(aspc.has_is_interior, 1);
  EXPECT_EQ(aspc.is_interior, 1u);
  EXPECT_EQ(aspc.weather_attenuation, 600u);

  radicle_weapon_sounds_info weap{};
  ASSERT_EQ(radicle_weapon_sounds_decode(abi, winner_c(abi, 0x804), &weap), RADICLE_STATUS_OK);
  EXPECT_EQ(weap.has_sound_level, 1);
  EXPECT_EQ(weap.sound_level, 2u);
  EXPECT_EQ(weap.attack_3d.local_id, 0x901u);
  EXPECT_EQ(weap.attack_2d.local_id, 0x902u);
  EXPECT_EQ(weap.attack_loop.local_id, 0x903u);
  EXPECT_EQ(weap.attack_fail.local_id, 0x904u);
  EXPECT_EQ(weap.idle.plugin, nullptr);
  EXPECT_EQ(weap.equip.local_id, 0x906u);
  EXPECT_EQ(weap.unequip.local_id, 0x907u);
  EXPECT_EQ(weap.fast_equip.local_id, 0x908u);
  EXPECT_EQ(weap.pickup.local_id, 0x909u);
  EXPECT_EQ(weap.putdown.local_id, 0x90Au);
  EXPECT_EQ(weap.animation_sound.local_id, 0x90Bu);

  radicle_env_destroy(abi);
}

TEST_F(TypedUiAudioDecodersTest, CameraShotAndCameraPathDecodeAndRejectBadInputs) {
  fo4::test::ByteWriter cams_data;
  cams_data.u32(1);
  cams_data.u32(2);
  cams_data.u32(3);
  cams_data.u32(0x0F);
  cams_data.f32(0.25f);
  cams_data.f32(0.5f);
  cams_data.f32(0.75f);
  cams_data.f32(4.0f);
  cams_data.f32(1.0f);
  cams_data.f32(50.0f);
  cams_data.f32(120.0f);
  cams_data.f32(8.0f);
  cams_data.f32(6.0f);
  cams_data.f32(0.1f);
  cams_data.f32(0.2f);
  cams_data.f32(0.3f);

  fo4::test::ByteWriter cpth_data;
  cpth_data.u8(0x82);

  write_plugin({
      {"CAMS", 0x800, {{"MODL", zstr("Cameras\\VatsShot.nif")}, {"MNAM", words({0x880})},
                       {"CTDA", dummy_ctda()}, {"DATA", cams_data.bytes}}},
      {"CPTH", 0x801, {{"CTDA", dummy_ctda()}, {"ANAM", words({0x890, 0x891})},
                       {"DATA", cpth_data.bytes}, {"SNAM", words({0x800})},
                       {"SNAM", words({0x892})}}},
      {"REVB", 0x802, {{"DATA", words({1})}}},
  });

  auto* abi = load_c_env();

  const radicle_camera_shot_info* cams = nullptr;
  ASSERT_EQ(radicle_camera_shot_decode(abi, winner_c(abi, 0x800), &cams), RADICLE_STATUS_OK);
  EXPECT_STREQ(cams->model, "Cameras\\VatsShot.nif");
  EXPECT_EQ(cams->image_space_modifier.local_id, 0x880u);
  EXPECT_EQ(cams->has_data, 1);
  EXPECT_EQ(cams->action, 1u);
  EXPECT_EQ(cams->location, 2u);
  EXPECT_EQ(cams->target, 3u);
  EXPECT_EQ(cams->flags, 0x0Fu);
  EXPECT_FLOAT_EQ(cams->player_time_multiplier, 0.25f);
  EXPECT_FLOAT_EQ(cams->global_time_multiplier, 0.75f);
  EXPECT_FLOAT_EQ(cams->max_time, 4.0f);
  EXPECT_FLOAT_EQ(cams->near_target_distance, 120.0f);
  EXPECT_FLOAT_EQ(cams->rotation_offset[2], 0.3f);
  EXPECT_EQ(cams->condition_count, 1u);
  radicle_camera_shot_free(cams);

  const radicle_camera_path_info* cpth = nullptr;
  ASSERT_EQ(radicle_camera_path_decode(abi, winner_c(abi, 0x801), &cpth), RADICLE_STATUS_OK);
  EXPECT_EQ(cpth->parent.local_id, 0x890u);
  EXPECT_EQ(cpth->previous.local_id, 0x891u);
  EXPECT_EQ(cpth->has_flags, 1);
  EXPECT_EQ(cpth->flags, 0x82u);
  EXPECT_EQ(cpth->zoom_mode, 2u);
  ASSERT_EQ(cpth->camera_shot_count, 2u);
  EXPECT_EQ(cpth->camera_shots[0].local_id, 0x800u);
  EXPECT_EQ(cpth->camera_shots[1].local_id, 0x892u);
  EXPECT_EQ(cpth->condition_count, 1u);
  radicle_camera_path_free(cpth);

  EXPECT_EQ(radicle_camera_path_decode(abi, winner_c(abi, 0x800), &cpth),
            RADICLE_STATUS_PARSE_ERROR);
  radicle_reverb_info bad_revb{};
  EXPECT_EQ(radicle_reverb_decode(abi, winner_c(abi, 0x802), &bad_revb),
            RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_reverb_decode(nullptr, winner_c(abi, 0x802), &bad_revb),
            RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_env_destroy(abi);
}

}  // namespace
