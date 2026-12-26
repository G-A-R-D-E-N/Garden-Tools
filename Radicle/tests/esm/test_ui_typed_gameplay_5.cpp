#include "esm_test_helpers.hpp"
#include "fo4/c_api_dialogue.h"
#include "fo4/c_api_npc_visual.h"
#include "fo4/c_api_records.h"
#include "fo4/c_api_sound.h"
#include "fo4/c_api_ui_records.h"
#include "fo4/environment/ui_hud_barter_decoders.hpp"
#include "test_ui_records_fixture.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>

namespace sec_test_typed_ui_audio_decoders {
using fo4::test::esm::words; using fo4::test::esm::floats;
namespace {
using Sub = std::pair<std::string, std::vector<std::byte>>;
struct Rec {
  std::string signature;
  std::uint32_t id;
  std::vector<Sub> subs;
  std::uint16_t version{131};
};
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
    root = std::filesystem::temp_directory_path() / ("radicle_typed_ui_audio_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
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
    file.write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
  }
  fo4::env::Environment load_env() const {
    const std::filesystem::path paths[] = {path};
    return fo4::env::Environment::load(paths);
  }
  const fo4::env::RecordRef& record(const fo4::env::Environment& env, std::uint32_t id) const {
    return *env.winner(fo4::FormKey{fo4::PluginKey::from_filename("TypedUiAudio.esm"), fo4::LocalFormId{id}});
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
    EXPECT_EQ(radicle_env_winner(abi, radicle_form_key{"TypedUiAudio.esm", id}, &handle), RADICLE_STATUS_OK);
    return handle;
  }
  std::filesystem::path root;
  std::filesystem::path path;
};
TEST_F(TypedUiAudioDecodersTest, ImageSpaceDecodesEnamFallbackAndModernSubrecords) {
  const auto enam = floats({1.5f, 0.2f, 0.8f, 0.4f, 2.0f, 1.1f, 0.9f, 0.75f, 1.05f, 1.25f, 0.3f, 0.2f, 0.4f, 0.6f});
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
      {"IMGS", 0x800, {{"ENAM", enam}}}, {"IMGS", 0x801, {{"ENAM", enam}, {"HNAM", hnam}, {"CNAM", cnam}, {"TNAM", tnam},
                       {"DNAM", dnam.bytes}, {"TX00", zstr("Textures\\LUT\\Default.dds")}}}, });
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
      {"BOOK", 0x800, {{"FULL", zstr("Grognak #1")}, {"DESC", zstr("Body text")}, {"CNAM", zstr("Short text")}, {"DATA", book_data.bytes},
                       {"DNAM", book_dnam_perk.bytes}, {"MODL", zstr("Props\\Book.nif")}, {"INAM", words({0x821})}, {"FIMD", words({0x822})},
                       {"YNAM", words({0x823})}, {"ZNAM", words({0x824})}, {"ICON", zstr("Icons\\Book.dds")}, {"MICO", zstr("Icons\\Msg.dds")}}},
      {"BOOK", 0x801, {{"DNAM", book_dnam_plain.bytes}}}, {"LSCR", 0x802, {{"DESC", zstr("Tip text")}, {"CTDA", dummy_ctda()},
                       {"NNAM", words({0x830})}, {"TNAM", words({0x831})}, {"ONAM", lscr_onam.bytes}, {"ZNAM", floats({0.5f, 2.0f})},
                       {"MOD2", zstr("Cameras\\LoadCam.nif")}, {"RNAM", floats({1.0f, 2.0f, 3.0f})}, {"XNAM", floats({4.0f, 5.0f, 6.0f})},
                       {"SNAM", floats({1.25f})}}}, {"MESG", 0x803, {{"FULL", zstr("Confirm")}, {"DESC", zstr("Proceed?")},
                       {"NNAM", zstr("Short")}, {"INAM", words({3})}, {"QNAM", words({0x840})}, {"DNAM", words({1})},
                       {"TNAM", words({5})}, {"SNAM", zstr("Interface\\Msg.swf")}, {"ITXT", zstr("Yes")}, {"CTDA", dummy_ctda()}, {"ITXT", zstr("No")}}}, });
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
TEST_F(TypedUiAudioDecodersTest, ColorFormDecodesRgbaRampIndexAndRefusesMissingCnamAndOtherRecords) {
  fo4::test::ByteWriter rgb;
  rgb.u8(0x10);
  rgb.u8(0x20);
  rgb.u8(0x30);
  rgb.u8(0x00);
  fo4::test::ByteWriter ramp;
  ramp.f32(0.25f);
  fo4::test::ByteWriter shorty;
  shorty.u16(0x2010);
  write_plugin({{"CLFM", 0x800, {{"EDID", zstr("RgbColor")}, {"FNAM", words({1})}, {"CNAM", rgb.bytes}}},
                {"CLFM", 0x801, {{"EDID", zstr("RampColor")}, {"FNAM", words({3})}, {"CNAM", ramp.bytes}}},
                {"CLFM", 0x802, {{"FNAM", words({1})}}}, {"BOOK", 0x803, {{"FULL", zstr("Not a color")}}},
                {"CLFM", 0x804, {{"FNAM", words({1})}, {"CNAM", shorty.bytes}}}});
  auto* abi = load_c_env();
  radicle_color_form_info* info = nullptr;
  ASSERT_EQ(radicle_color_form_decode(abi, winner_c(abi, 0x800), &info), RADICLE_STATUS_OK);
  EXPECT_STREQ(info->color.editor_id, "RgbColor");
  EXPECT_EQ(info->color.form_key.local_id, 0x800u);
  EXPECT_EQ(info->color.flags, 1u);
  EXPECT_EQ(info->color.rgba[0], 0x10);
  EXPECT_EQ(info->color.rgba[1], 0x20);
  EXPECT_EQ(info->color.rgba[2], 0x30);
  radicle_color_form_free(info);
  info = nullptr;
  ASSERT_EQ(radicle_color_form_decode(abi, winner_c(abi, 0x801), &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info->color.flags, 3u);
  EXPECT_FLOAT_EQ(info->color.remapping_index, 0.25f);
  EXPECT_EQ(info->color.rgba[0], 0);
  radicle_color_form_free(info);
  info = nullptr;
  EXPECT_EQ(radicle_color_form_decode(abi, winner_c(abi, 0x802), &info), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(info, nullptr);
  EXPECT_EQ(radicle_color_form_decode(abi, winner_c(abi, 0x803), &info), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(info, nullptr);
  EXPECT_EQ(radicle_color_form_decode(abi, winner_c(abi, 0x804), &info), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(info, nullptr);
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
      {"SNCT", 0x800, {{"FULL", zstr("SFX")}, {"FNAM", words({0x05})}, {"PNAM", words({0x810})}, {"ONAM", words({0x811})},
                       {"VNAM", snct_vnam.bytes}, {"UNAM", snct_unam.bytes}, {"MNAM", floats({0.2f})}, {"CNAM", floats({0.8f})}}},
      {"MUST", 0x801, {{"CNAM", words({0x23F678C3u})}, {"FLTV", floats({64.0f})}, {"DNAM", floats({3.5f})}, {"ANAM", zstr("Music\\Explore.xwm")},
                       {"BNAM", zstr("Music\\Finale.xwm")}, {"LNAM", must_lnam.bytes}, {"FNAM", floats({10.0f, 20.0f})}, {"SNAM", words({0x850, 0x851})},
                       {"CTDA", dummy_ctda()}}}, {"REVB", 0x802, {{"DATA", revb_data.bytes}, {"ANAM", words({7})}}},
      {"ASPC", 0x803, {{"SNAM", words({0x860})}, {"RDAT", words({0x861})}, {"BNAM", words({0x802})}, {"XTRI", aspc_xtri.bytes}, {"WNAM", aspc_wnam.bytes}}},
      {"WEAP", 0x804, {{"DNAM", weap_dnam.bytes}, {"YNAM", words({0x909})}, {"ZNAM", words({0x90A})}, {"STCP", words({0x90B})}}}, });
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
TEST_F(TypedUiAudioDecodersTest, WeaponSoundsBelowFormVersion123HaveNoFastEquip) {
  fo4::test::ByteWriter dnam;
  dnam.bytes.resize(132, std::byte{0});
  dnam.patch_u32(97, 0x907);
  dnam.patch_u32(101, 0x908);
  write_plugin({{"WEAP", 0x804, {{"DNAM", dnam.bytes}}, 122}});
  auto* abi = load_c_env();
  radicle_weapon_sounds_info weap{};
  ASSERT_EQ(radicle_weapon_sounds_decode(abi, winner_c(abi, 0x804), &weap), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(weap.unequip.local_id, 0x907u);
  EXPECT_EQ(weap.fast_equip.plugin, nullptr);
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
      {"CAMS", 0x800, {{"MODL", zstr("Cameras\\VatsShot.nif")}, {"MNAM", words({0x880})}, {"CTDA", dummy_ctda()}, {"DATA", cams_data.bytes}}},
      {"CPTH", 0x801, {{"CTDA", dummy_ctda()}, {"ANAM", words({0x890, 0x891})}, {"DATA", cpth_data.bytes}, {"SNAM", words({0x800})}, {"SNAM", words({0x892})}}},
      {"REVB", 0x802, {{"DATA", words({1})}}}, });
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
  EXPECT_EQ(radicle_camera_path_decode(abi, winner_c(abi, 0x800), &cpth), RADICLE_STATUS_PARSE_ERROR);
  radicle_reverb_info bad_revb{};
  EXPECT_EQ(radicle_reverb_decode(abi, winner_c(abi, 0x802), &bad_revb), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_reverb_decode(nullptr, winner_c(abi, 0x802), &bad_revb), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(abi);
}
}  // namespace
}  // namespace sec_test_typed_ui_audio_decoders

namespace sec_test_ui_records_p2 {
using namespace test_ui_records_shared;
TEST_F(UiRecordsCApi, OmodPropertiesDecodeRejectsTheWrongSignatureMalformedDataAndNullArguments) {
  radicle_omod_properties_info* info = nullptr;
  EXPECT_EQ(radicle_omod_properties_decode(env_, winner(k_cobj), &info), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(info, nullptr);
  EXPECT_EQ(radicle_omod_properties_decode(env_, winner(k_omod_no_data), &info), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_omod_properties_decode(env_, winner(k_omod_short_data), &info), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(info, nullptr);
  EXPECT_EQ(radicle_omod_properties_decode(env_, winner(k_omod_props), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_omod_properties_decode(nullptr, winner(k_omod_props), &info), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_omod_properties_free(nullptr);
}
TEST_F(UiRecordsCApi, NoteRowsExposeTypeProgramAndValue) {
  EXPECT_EQ(field(k_note, "NOTE\\Type"), "2");
  EXPECT_EQ(field(k_note, "NOTE\\ProgramFile"), "game.swf");
  EXPECT_EQ(field(k_note, "NOTE\\Value"), "5");
  EXPECT_EQ(field(k_note, "NOTE\\Weight"), "0.5");
  std::string text;
  EXPECT_EQ(read_field(k_cobj, "NOTE\\Type", 0, text), RADICLE_STATUS_INVALID_ARGUMENT);
}
TEST_F(UiRecordsCApi, ComponentRowsExposeAutoCalcValueAndScrapItem) {
  EXPECT_EQ(field(k_cmpo_item, "CMPO\\AutoCalcValue"), "3");
  EXPECT_EQ(field(k_cmpo_item, "CMPO\\ScrapItem"), link(k_misc_item));
  std::string text;
  EXPECT_EQ(read_field(k_cmpo_item, "CMPO\\ModScrapScalar", 0, text), RADICLE_STATUS_NOT_FOUND);
}
TEST_F(UiRecordsCApi, ConstructibleObjectDecodeDropsNullComponentsAndRejectsBadFnam) {
  radicle_constructible_object* object = nullptr;
  ASSERT_EQ(radicle_constructible_object_decode(env_, winner(k_cobj_null_component), &object), RADICLE_STATUS_OK);
  EXPECT_EQ(object->component_count, 0u);
  radicle_constructible_object_free(object);
  EXPECT_EQ(radicle_constructible_object_decode(env_, winner(k_cobj_bad_fnam), &object), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(object, nullptr);
}
TEST_F(UiRecordsCApi, FormLinksFreeAcceptsNullAndAnEmptyResultAndRejectsNullArguments) {
  radicle_form_links_free(nullptr);
  radicle_form_links* links = nullptr;
  ASSERT_EQ(radicle_record_form_links(env_, winner(k_note_bare), &links), RADICLE_STATUS_OK);
  ASSERT_NE(links, nullptr);
  EXPECT_EQ(links->link_count, 0u);
  EXPECT_EQ(links->links, nullptr);
  radicle_form_links_free(links);
  EXPECT_EQ(radicle_record_form_links(nullptr, winner(k_note_bare), &links), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(links, nullptr);
}
TEST_F(UiRecordsCApi, LockInfoReadReportsLevelKindKeyAndLeveledFlag) {
  radicle_lock_info info{};
  ASSERT_EQ(radicle_lock_info_read(env_, winner(k_refr_locked), &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.has_lock_data, 1);
  EXPECT_EQ(info.level, 75);
  EXPECT_EQ(info.kind, RADICLE_LOCK_EXPERT);
  EXPECT_EQ(info.key.local_id, k_misc_item);
  EXPECT_EQ(info.flags, 0x04);
  EXPECT_EQ(info.leveled_lock, 1);
  ASSERT_EQ(radicle_lock_info_read(env_, winner(k_refr_unlocked), &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.has_lock_data, 0);
  EXPECT_EQ(info.kind, RADICLE_LOCK_NONE);
  ASSERT_EQ(radicle_lock_info_read(env_, winner(k_refr_short_lock), &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.has_lock_data, 0);
}
TEST_F(UiRecordsCApi, InteractionDecodesExposeItemsDestinationsMarkersAndTexts) {
  radicle_activator_info* acti = nullptr;
  ASSERT_EQ(radicle_activator_decode(env_, winner(k_acti), &acti), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_STREQ(acti->activate_text.text, "Pull");
  EXPECT_EQ(acti->has_flags, 1);
  EXPECT_EQ(acti->interaction_keyword.local_id, k_workbench);
  radicle_activator_free(acti);
  radicle_container_info* cont = nullptr;
  ASSERT_EQ(radicle_container_decode(env_, winner(k_cont), &cont), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(cont->item_count, 2u);
  EXPECT_EQ(cont->items[0].item.local_id, k_misc_item);
  EXPECT_EQ(cont->items[1].count, -1);
  EXPECT_FLOAT_EQ(cont->weight, 12.5f);
  EXPECT_EQ(cont->open_sound.local_id, k_created);
  radicle_container_free(cont);
  radicle_door_info* door = nullptr;
  ASSERT_EQ(radicle_door_decode(env_, winner(k_door), &door), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(door->flags, 0x0A);
  EXPECT_STREQ(door->open_text.text, "Unlock");
  ASSERT_EQ(door->random_destination_count, 2u);
  EXPECT_EQ(door->random_destinations[1].local_id, k_cmpo_item);
  radicle_door_free(door);
  radicle_furniture_info* furn = nullptr;
  ASSERT_EQ(radicle_furniture_decode(env_, winner(k_furn), &furn), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(furn->bench_type, 7);
  EXPECT_EQ(furn->item_count, 1u);
  ASSERT_EQ(furn->marker_count, 2u);
  EXPECT_EQ(furn->markers[0].has_disabled_entry_points, 1);
  EXPECT_EQ(furn->markers[1].has_disabled_entry_points, 0);
  ASSERT_EQ(furn->entry_point_count, 2u);
  EXPECT_EQ(furn->entry_points[1].anim_type, 4);
  ASSERT_EQ(furn->marker_param_count, 2u);
  EXPECT_EQ(furn->marker_params[0].entry_types, 0x05);
  EXPECT_EQ(furn->marker_params[1].keyword.plugin, nullptr);
  EXPECT_STREQ(furn->marker_model, "Chair.nif");
  radicle_furniture_free(furn);
}
TEST_F(UiRecordsCApi, InteractionDecodesRejectTheWrongSignatureAndMalformedRecordsAndNullOutput) {
  radicle_door_info* door = nullptr;
  EXPECT_EQ(radicle_door_decode(env_, winner(k_cont), &door), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(door, nullptr);
  radicle_furniture_info* furn = nullptr;
  EXPECT_EQ(radicle_furniture_decode(env_, winner(k_furn_bad_snam), &furn), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(furn, nullptr);
  radicle_container_info* cont = nullptr;
  EXPECT_EQ(radicle_container_decode(env_, winner(k_cont_bad_cnto), &cont), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_activator_decode(env_, winner(k_acti), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_activator_free(nullptr);
  radicle_container_free(nullptr);
  radicle_door_free(nullptr);
  radicle_furniture_free(nullptr);
}
TEST_F(UiRecordsCApi, LockInfoReadRejectsANonPlacedRecordAndNullArguments) {
  radicle_lock_info info{};
  EXPECT_EQ(radicle_lock_info_read(env_, winner(k_misc_item), &info), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_lock_info_read(env_, winner(k_refr_locked), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_lock_info_read(nullptr, winner(k_refr_locked), &info), RADICLE_STATUS_INVALID_ARGUMENT);
}
TEST(DefaultObjectManagerDecode, DecodesEntriesLookupNullEntriesAndRejectsMalformedDnam) {
  auto dnam_bytes = [](std::initializer_list<std::pair<const char*, std::uint32_t>> rows) {
    fo4::test::ByteWriter out;
    for (const auto& [use, form_id] : rows) {
      for (std::size_t i = 0; i < 4; ++i) out.u8(static_cast<std::uint8_t>(use[i]));
      out.u32(form_id);
    }
    return out.bytes;
  };
  const auto bytes = build({}, 1, {
      {"KYWD", 0x800, {{"EDID", zstr("RoleA")}}}, {"KYWD", 0x801, {{"EDID", zstr("RoleB")}}}, {"DOBJ", 0x900, {{"EDID", zstr("DefaultObjectManager")},
                       {"DNAM", dnam_bytes({{"PLYT", 0x800}, {"NULL", 0u}, {"AACT", 0x801}})}}}, {"DOBJ", 0x901, {{"EDID", zstr("EmptyDobj")}}},
      {"DOBJ", 0x902, {{"EDID", zstr("BadSize")}, {"DNAM", u8s({1, 2, 3, 4, 5, 6})}}}, {"DOBJ", 0x903, {{"EDID", zstr("DupDnam")},
                       {"DNAM", dnam_bytes({{"PLYT", 0x800}})}, {"DNAM", dnam_bytes({{"AACT", 0x801}})}}}, });
  const auto dir = std::filesystem::temp_directory_path() / "radicle_test_dobj_decode";
  std::filesystem::create_directories(dir);
  const auto path = dir / "Base.esm";
  {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  const std::vector<std::filesystem::path> paths{path};
  const auto env = fo4::env::Environment::load(paths);
  const auto& plugin = env.plugin(0);
  const auto rec = [&](std::uint32_t id) -> const fo4::Record& { return *env.winner(key(id))->record; };
  const auto dobj = fo4::forms::decode_default_object_manager(plugin, rec(0x900));
  EXPECT_EQ(dobj.key, key(0x900));
  ASSERT_EQ(dobj.entries.size(), 3u);
  EXPECT_EQ(dobj.entries[0].use, fo4::Signature::from_string("PLYT"));
  EXPECT_EQ(dobj.entries[0].object, key(0x800));
  EXPECT_EQ(dobj.entries[1].use, fo4::Signature::from_string("NULL"));
  EXPECT_FALSE(dobj.entries[1].object.has_value());
  EXPECT_EQ(dobj.entries[2].use, fo4::Signature::from_string("AACT"));
  EXPECT_EQ(dobj.entries[2].object, key(0x801));
  EXPECT_EQ(dobj.find(fo4::Signature::from_string("PLYT")), key(0x800));
  EXPECT_EQ(dobj.find("AACT"), key(0x801));
  EXPECT_FALSE(dobj.find("NULL").has_value());
  EXPECT_FALSE(dobj.find("MISS").has_value());
  EXPECT_FALSE(dobj.find("TOO_LONG").has_value());
  const auto empty = fo4::forms::decode_default_object_manager(plugin, rec(0x901));
  EXPECT_TRUE(empty.entries.empty());
  EXPECT_THROW(fo4::forms::decode_default_object_manager(plugin, rec(0x902)), fo4::forms::UiRecordError);
  EXPECT_THROW(fo4::forms::decode_default_object_manager(plugin, rec(0x903)), fo4::forms::UiRecordError);
  EXPECT_THROW(fo4::forms::decode_default_object_manager(plugin, rec(0x800)), fo4::forms::UiRecordError);
  const auto utf8 = path.u8string();
  const std::string path_str(utf8.begin(), utf8.end());
  const char* raw[] = {path_str.c_str()};
  radicle_env* c_env = nullptr;
  ASSERT_EQ(radicle_env_load(raw, 1, &c_env), RADICLE_STATUS_OK) << radicle_last_error();
  const std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)> guard(c_env, radicle_env_destroy);
  const radicle_record* c_rec = nullptr;
  ASSERT_EQ(radicle_env_winner(c_env, {"Base.esm", 0x900}, &c_rec), RADICLE_STATUS_OK);
  radicle_default_object_manager_info* info = nullptr;
  ASSERT_EQ(radicle_default_object_manager_decode(c_env, c_rec, &info), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_NE(info, nullptr);
  EXPECT_EQ(info->record.local_id, 0x900u);
  ASSERT_EQ(info->entry_count, 3u);
  EXPECT_STREQ(info->entries[0].use, "PLYT");
  EXPECT_EQ(info->entries[0].object.local_id, 0x800u);
  EXPECT_STREQ(info->entries[1].use, "NULL");
  EXPECT_EQ(info->entries[1].object.plugin, nullptr);
  EXPECT_STREQ(info->entries[2].use, "AACT");
  EXPECT_EQ(info->entries[2].object.local_id, 0x801u);
  radicle_form_key looked{};
  ASSERT_EQ(radicle_default_object_manager_lookup(info, "AACT", &looked), RADICLE_STATUS_OK);
  EXPECT_STREQ(looked.plugin, "Base.esm");
  EXPECT_EQ(looked.local_id, 0x801u);
  EXPECT_EQ(radicle_default_object_manager_lookup(info, "NULL", &looked), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(looked.plugin, nullptr);
  EXPECT_EQ(radicle_default_object_manager_lookup(info, "MISS", &looked), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_default_object_manager_lookup(info, "BAD", &looked), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_default_object_manager_lookup(nullptr, "AACT", &looked), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_default_object_manager_free(info);
  radicle_default_object_manager_free(nullptr);
  ASSERT_EQ(radicle_env_winner(c_env, {"Base.esm", 0x902}, &c_rec), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_default_object_manager_decode(c_env, c_rec, &info), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(info, nullptr);
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}
TEST(IdleMarkerDecode, DecodesBoundsModelFlagsCountTimerIdlesKeywordsAndRejectsMalformed) {
  auto obnd = [](std::int16_t x0, std::int16_t y0, std::int16_t z0, std::int16_t x1, std::int16_t y1, std::int16_t z1) {
    fo4::test::ByteWriter out;
    out.u16(static_cast<std::uint16_t>(x0));
    out.u16(static_cast<std::uint16_t>(y0));
    out.u16(static_cast<std::uint16_t>(z0));
    out.u16(static_cast<std::uint16_t>(x1));
    out.u16(static_cast<std::uint16_t>(y1));
    out.u16(static_cast<std::uint16_t>(z1));
    return out.bytes;
  };
  auto f32le = [](float value) {
    fo4::test::ByteWriter out;
    out.f32(value);
    return out.bytes;
  };
  const auto bytes = build({}, 1, {
      {"IDLE", 0x800, {{"EDID", zstr("IdleA")}}}, {"IDLE", 0x801, {{"EDID", zstr("IdleB")}}}, {"KYWD", 0x810, {{"EDID", zstr("KwA")}}},
      {"KYWD", 0x811, {{"EDID", zstr("KwB")}}}, {"IDLM", 0x900, {
          {"EDID", zstr("FullMarker")}, {"OBND", obnd(-16, -24, 0, 16, 24, 96)}, {"KSIZ", words({2})}, {"KWDA", words({0x810, 0x811})}, {"IDLF", u8s({0x15})},
          {"IDLC", u8s({2})}, {"IDLT", f32le(4.5f)}, {"IDLA", words({0x800, 0u, 0x801})}, {"MODL", zstr("Markers\\IdleMarker.nif")}, }},
      {"IDLM", 0x901, {{"EDID", zstr("BareMarker")}}}, {"IDLM", 0x902, {{"EDID", zstr("BadObnd")}, {"OBND", u8s({1, 2, 3})}}},
      {"IDLM", 0x903, {{"EDID", zstr("BadIdla")}, {"IDLA", u8s({1, 2, 3, 4, 5, 6})}}},
      {"IDLM", 0x904, {{"EDID", zstr("BadKsiz")}, {"KSIZ", words({3})}, {"KWDA", words({0x810})}}},
      {"IDLM", 0x905, {{"EDID", zstr("BadIdlf")}, {"IDLF", u8s({1, 2})}}}, });
  const auto dir = std::filesystem::temp_directory_path() / "radicle_test_idlm_decode";
  std::filesystem::create_directories(dir);
  const auto path = dir / "Base.esm";
  {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  const std::vector<std::filesystem::path> paths{path};
  const auto env = fo4::env::Environment::load(paths);
  const auto& plugin = env.plugin(0);
  const auto rec = [&](std::uint32_t id) -> const fo4::Record& { return *env.winner(key(id))->record; };
  const auto full = fo4::forms::decode_idle_marker(plugin, rec(0x900));
  EXPECT_EQ(full.key, key(0x900));
  ASSERT_TRUE(full.bounds.has_value());
  EXPECT_EQ(full.bounds->min_x, -16);
  EXPECT_EQ(full.bounds->min_y, -24);
  EXPECT_EQ(full.bounds->min_z, 0);
  EXPECT_EQ(full.bounds->max_x, 16);
  EXPECT_EQ(full.bounds->max_y, 24);
  EXPECT_EQ(full.bounds->max_z, 96);
  EXPECT_EQ(full.model, "Markers\\IdleMarker.nif");
  EXPECT_EQ(full.flags, 0x15);
  EXPECT_EQ(full.animation_count, 2);
  ASSERT_TRUE(full.idle_timer.has_value());
  EXPECT_FLOAT_EQ(*full.idle_timer, 4.5f);
  ASSERT_EQ(full.idles.size(), 2u);
  EXPECT_EQ(full.idles[0], key(0x800));
  EXPECT_EQ(full.idles[1], key(0x801));
  ASSERT_EQ(full.keywords.size(), 2u);
  EXPECT_EQ(full.keywords[0], key(0x810));
  EXPECT_EQ(full.keywords[1], key(0x811));
  const auto bare = fo4::forms::decode_idle_marker(plugin, rec(0x901));
  EXPECT_FALSE(bare.bounds.has_value());
  EXPECT_FALSE(bare.model.has_value());
  EXPECT_FALSE(bare.flags.has_value());
  EXPECT_FALSE(bare.animation_count.has_value());
  EXPECT_FALSE(bare.idle_timer.has_value());
  EXPECT_TRUE(bare.idles.empty());
  EXPECT_TRUE(bare.keywords.empty());
  for (const auto bad : {0x902u, 0x903u, 0x904u, 0x905u, 0x800u}) {
    EXPECT_THROW(fo4::forms::decode_idle_marker(plugin, rec(bad)), fo4::forms::UiRecordError) << bad;
  }
  const auto utf8 = path.u8string();
  const std::string path_str(utf8.begin(), utf8.end());
  const char* raw[] = {path_str.c_str()};
  radicle_env* c_env = nullptr;
  ASSERT_EQ(radicle_env_load(raw, 1, &c_env), RADICLE_STATUS_OK) << radicle_last_error();
  const std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)> guard(c_env, radicle_env_destroy);
  const radicle_record* c_rec = nullptr;
  ASSERT_EQ(radicle_env_winner(c_env, {"Base.esm", 0x900}, &c_rec), RADICLE_STATUS_OK);
  radicle_idle_marker_info* info = nullptr;
  ASSERT_EQ(radicle_idle_marker_decode(c_env, c_rec, &info), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_NE(info, nullptr);
  EXPECT_EQ(info->record.local_id, 0x900u);
  EXPECT_EQ(info->has_bounds, 1);
  EXPECT_EQ(info->bounds.min_x, -16);
  EXPECT_EQ(info->bounds.max_z, 96);
  EXPECT_STREQ(info->model, "Markers\\IdleMarker.nif");
  EXPECT_EQ(info->has_flags, 1);
  EXPECT_EQ(info->flags, 0x15);
  EXPECT_EQ(info->has_animation_count, 1);
  EXPECT_EQ(info->animation_count, 2);
  EXPECT_EQ(info->has_idle_timer, 1);
  EXPECT_FLOAT_EQ(info->idle_timer, 4.5f);
  ASSERT_EQ(info->idle_count, 2u);
  EXPECT_EQ(info->idles[0].local_id, 0x800u);
  EXPECT_EQ(info->idles[1].local_id, 0x801u);
  ASSERT_EQ(info->keyword_count, 2u);
  EXPECT_EQ(info->keywords[0].local_id, 0x810u);
  EXPECT_EQ(info->keywords[1].local_id, 0x811u);
  radicle_idle_marker_free(info);
  radicle_idle_marker_free(nullptr);
  ASSERT_EQ(radicle_env_winner(c_env, {"Base.esm", 0x904}, &c_rec), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_idle_marker_decode(c_env, c_rec, &info), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(info, nullptr);
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}
}  // namespace sec_test_ui_records_p2
