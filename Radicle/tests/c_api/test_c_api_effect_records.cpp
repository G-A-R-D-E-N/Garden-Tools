#include "fo4/c_api_effect_records.h"

#include "fo4/c_api.h"
#include "fo4/c_api_env.h"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr const char* kPlugin = "Effects.esp";
using fo4::test::ByteWriter;
using EnvPtr = std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)>;
using DecodedPtr = std::unique_ptr<radicle_effect_record, decltype(&radicle_effect_record_free)>;

std::vector<std::byte> zstr(std::string_view text) {
  ByteWriter w;
  w.raw(text);
  w.u8(0);
  return w.bytes;
}

std::vector<std::byte> u32(std::uint32_t value) {
  ByteWriter w;
  w.u32(value);
  return w.bytes;
}

std::vector<std::byte> ipct_data() {
  ByteWriter w;
  w.f32(0.25F);
  w.u32(2);
  w.f32(15.0F);
  w.f32(8.0F);
  w.u32(4);
  w.u8(1);
  w.u8(3);
  w.u8(0);
  w.u8(0);
  return w.bytes;
}

std::vector<std::byte> hazd_data() {
  ByteWriter w;
  w.u32(5);
  for (const float f : {10.0F, 20.0F, 30.0F, 40.0F})
    w.f32(f);
  w.u32(2);
  w.u32(0x801);
  w.u32(0);
  w.u32(0x801);
  w.u32(0);
  for (const float f : {0.5F, 0.75F, 1.5F})
    w.f32(f);
  return w.bytes;
}

std::vector<std::byte> proj_dnam() {
  ByteWriter w;
  w.u16(3);
  w.u16(1);
  w.f32(0.5F);
  w.f32(1200.0F);
  w.f32(5000.0F);
  w.u32(0);
  w.u32(0);
  w.f32(12.0F);
  w.f32(2.5F);
  w.u32(0x807);
  w.u32(0);
  w.f32(0.25F);
  w.f32(0.5F);
  w.f32(25.0F);
  w.u32(0);
  w.u32(0);
  w.u32(0);
  w.f32(1.5F);
  w.f32(4.0F);
  w.f32(6.0F);
  w.f32(0.0F);
  w.u32(0);
  w.u32(0);
  w.u8(2);
  w.u32(0x806);
  return w.bytes;
}

std::vector<std::byte> expl_data() {
  ByteWriter w;
  w.u32(0);
  w.u32(0);
  w.u32(0);
  w.u32(0x801);
  w.u32(0);
  w.u32(0x806);
  w.f32(50.0F);
  w.f32(75.0F);
  w.f32(128.0F);
  w.f32(256.0F);
  w.f32(300.0F);
  w.f32(0.5F);
  w.u32(9);
  w.u32(3);
  w.f32(1.5F);
  w.u32(2);
  w.f32(0.0F);
  w.f32(0.0F);
  w.f32(1.0F);
  w.f32(15.0F);
  w.u32(4);
  return w.bytes;
}

std::vector<std::byte> efsh_dnam() {
  ByteWriter w;
  w.u32(5);
  w.u32(2);
  w.u32(3);
  w.u8(1);
  w.u8(2);
  w.u8(3);
  w.u8(0);
  for (int i = 0; i < 9; ++i)
    w.f32(1.0F + static_cast<float>(i));
  w.u8(10);
  w.u8(20);
  w.u8(30);
  w.u8(0);
  for (int i = 0; i < 6; ++i)
    w.f32(20.0F + static_cast<float>(i));
  w.f32(0.25F);
  w.f32(0.75F);
  w.u32(7);
  w.f32(30.0F);
  w.f32(31.0F);
  w.f32(32.0F);
  w.f32(33.0F);
  w.u32(0xDEADBEEF);
  w.u8(40);
  w.u8(41);
  w.u8(42);
  w.u8(0);
  w.u8(50);
  w.u8(51);
  w.u8(52);
  w.u8(0);
  w.u8(9);
  for (const float f : {1.5F, 2.5F, 3.5F})
    w.f32(f);
  for (const float f : {0.25F, 0.5F, 0.75F})
    w.f32(f);
  w.u32(0x00010203);
  w.f32(4.0F);
  w.f32(8.0F);
  return w.bytes;
}

void add(ByteWriter& out, const char* sig, std::uint32_t id,
         const std::vector<std::pair<std::string_view, std::vector<std::byte>>>& subs) {
  const auto group = fo4::test::begin_group(out, sig, 0);
  const auto record = fo4::test::begin_record(out, sig, 0, id, 131);
  for (const auto& [name, data] : subs)
    fo4::test::write_subrecord(out, name, data);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}

std::vector<std::byte> fixture() {
  ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  ByteWriter hedr;
  hedr.f32(1.0F);
  hedr.u32(10);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  add(out, "IPCT", 0x800,
      {{"EDID", zstr("Impact")}, {"MODL", zstr("Effects\\Hit.nif")}, {"DATA", ipct_data()}, {"DNAM", u32(0x801)}});
  ByteWriter pair;
  pair.u32(0x800);
  pair.u32(0);
  add(out, "IPDS", 0x801, {{"EDID", zstr("Set")}, {"PNAM", pair.bytes}});
  add(out, "ARTO", 0x802, {{"EDID", zstr("Art")}, {"MODL", zstr("Art\\A.nif")}, {"DNAM", u32(1)}});
  add(out, "HAZD", 0x803, {{"EDID", zstr("Hazard")}, {"DNAM", hazd_data()}});
  add(out, "ARTO", 0x804, {{"EDID", zstr("BadArt")}, {"DNAM", std::vector<std::byte>(3, std::byte{1})}});
  add(out, "STAT", 0x805, {{"EDID", zstr("Rock")}});
  add(out, "PROJ", 0x806,
      {{"EDID", zstr("Bolt")},
       {"FULL", zstr("Plasma Bolt")},
       {"NAM1", zstr("Effects\\Flash.nif")},
       {"VNAM", u32(2)},
       {"DNAM", proj_dnam()}});
  add(out, "EXPL", 0x807, {{"EDID", zstr("Blast")}, {"FULL", zstr("Big Blast")}, {"DATA", expl_data()}});
  add(out, "EFSH", 0x808,
      {{"EDID", zstr("Glow")},
       {"ICON", zstr("Effects\\Fill.dds")},
       {"ICO2", zstr("Effects\\Part.dds")},
       {"DNAM", efsh_dnam()}});
  add(out, "HAZD", 0x809, {{"EDID", zstr("BadHazard")}, {"DNAM", std::vector<std::byte>(4, std::byte{1})}});
  return out.bytes;
}

class EffectRecordsCApi : public ::testing::Test {
 protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() /
            ("radicle_c_effects_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
    const auto path = (root_ / kPlugin).string();
    const auto bytes = fixture();
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.close();
    const char* paths[] = {path.c_str()};
    radicle_env* env = nullptr;
    ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
    env_.reset(env);
  }

  void TearDown() override {
    env_.reset();
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }

  const radicle_record* winner(std::uint32_t id) const {
    const radicle_record* record = nullptr;
    EXPECT_EQ(radicle_env_winner(env_.get(), radicle_form_key{kPlugin, id}, &record), RADICLE_STATUS_OK);
    return record;
  }

  DecodedPtr decode(std::uint32_t id) const {
    radicle_effect_record* decoded = nullptr;
    EXPECT_EQ(radicle_effect_record_decode(env_.get(), winner(id), &decoded), RADICLE_STATUS_OK)
        << radicle_last_error();
    return DecodedPtr(decoded, radicle_effect_record_free);
  }

  static std::map<std::string, std::vector<double>> fields(const radicle_effect_record* decoded) {
    radicle_effect_record_info info{};
    EXPECT_EQ(radicle_effect_record_info_get(decoded, &info), RADICLE_STATUS_OK);
    std::map<std::string, std::vector<double>> out;
    for (size_t i = 0; i < info.field_count; ++i) {
      radicle_effect_field field{};
      EXPECT_EQ(radicle_effect_record_field(decoded, i, &field), RADICLE_STATUS_OK);
      out[field.name] = std::vector<double>(field.values, field.values + field.count);
    }
    return out;
  }

  static std::map<std::string, std::uint32_t> links(const radicle_effect_record* decoded) {
    radicle_effect_record_info info{};
    EXPECT_EQ(radicle_effect_record_info_get(decoded, &info), RADICLE_STATUS_OK);
    std::map<std::string, std::uint32_t> out;
    for (size_t i = 0; i < info.link_count; ++i) {
      radicle_effect_link link{};
      EXPECT_EQ(radicle_effect_record_link(decoded, i, &link), RADICLE_STATUS_OK);
      out[link.name] = link.key.local_id;
    }
    return out;
  }

  static std::map<std::string, std::string> texts(const radicle_effect_record* decoded) {
    radicle_effect_record_info info{};
    EXPECT_EQ(radicle_effect_record_info_get(decoded, &info), RADICLE_STATUS_OK);
    std::map<std::string, std::string> out;
    for (size_t i = 0; i < info.text_count; ++i) {
      radicle_effect_text text{};
      EXPECT_EQ(radicle_effect_record_text(decoded, i, &text), RADICLE_STATUS_OK);
      out[text.name] = text.value;
    }
    return out;
  }

  std::filesystem::path root_;
  EnvPtr env_{nullptr, radicle_env_destroy};
};

}  // namespace

TEST_F(EffectRecordsCApi, DecodesAnImpactWithItsLinksAndText) {
  const auto decoded = decode(0x800);
  radicle_effect_record_info info{};
  ASSERT_EQ(radicle_effect_record_info_get(decoded.get(), &info), RADICLE_STATUS_OK);
  EXPECT_STREQ(info.signature, "IPCT");
  EXPECT_STREQ(info.editor_id, "Impact");
  const auto table = fields(decoded.get());
  EXPECT_EQ(table.at("effect_duration"), std::vector<double>{0.25});
  EXPECT_EQ(table.at("effect_orientation"), std::vector<double>{2});
  EXPECT_EQ(table.at("angle_threshold"), std::vector<double>{15});
  EXPECT_EQ(table.at("sound_level"), std::vector<double>{4});
  EXPECT_EQ(table.at("impact_result"), std::vector<double>{3});
  ASSERT_EQ(info.text_count, 1u);
  radicle_effect_text text{};
  ASSERT_EQ(radicle_effect_record_text(decoded.get(), 0, &text), RADICLE_STATUS_OK);
  EXPECT_STREQ(text.name, "model");
  EXPECT_STREQ(text.value, "Effects\\Hit.nif");
  ASSERT_EQ(info.link_count, 1u);
  radicle_effect_link link{};
  ASSERT_EQ(radicle_effect_record_link(decoded.get(), 0, &link), RADICLE_STATUS_OK);
  EXPECT_STREQ(link.name, "texture_set");
  EXPECT_STREQ(link.key.plugin, kPlugin);
  EXPECT_EQ(link.key.local_id, 0x801u);
}

TEST_F(EffectRecordsCApi, DecodesAnImpactDataSetSlotPair) {
  const auto decoded = decode(0x801);
  radicle_effect_record_info info{};
  ASSERT_EQ(radicle_effect_record_info_get(decoded.get(), &info), RADICLE_STATUS_OK);
  EXPECT_STREQ(info.signature, "IPDS");
  ASSERT_GE(info.link_count, 1u);
  radicle_effect_link link{};
  ASSERT_EQ(radicle_effect_record_link(decoded.get(), 0, &link), RADICLE_STATUS_OK);
  EXPECT_STREQ(link.name, "first");
  EXPECT_EQ(link.key.local_id, 0x800u);
}

TEST_F(EffectRecordsCApi, DecodesAnArtObjectAndAHazard) {
  const auto art = decode(0x802);
  const auto art_table = fields(art.get());
  EXPECT_EQ(art_table.at("art_type_raw"), std::vector<double>{1});
  EXPECT_EQ(art_table.at("has_art_type"), std::vector<double>{1});

  const auto hazard = decode(0x803);
  const auto table = fields(hazard.get());
  EXPECT_EQ(table.at("limit"), std::vector<double>{5});
  EXPECT_EQ(table.at("radius"), std::vector<double>{10});
  EXPECT_EQ(table.at("lifetime"), std::vector<double>{20});
  EXPECT_EQ(table.at("flags"), std::vector<double>{2});
  EXPECT_EQ(table.at("taper_curve"), std::vector<double>{1.5});
  radicle_effect_link link{};
  ASSERT_EQ(radicle_effect_record_link(hazard.get(), 0, &link), RADICLE_STATUS_OK);
  EXPECT_STREQ(link.name, "spell");
  EXPECT_EQ(link.key.local_id, 0x801u);
}

TEST_F(EffectRecordsCApi, DecodesAProjectileAnExplosionAndAnEffectShader) {
  const auto proj = decode(0x806);
  radicle_effect_record_info proj_info{};
  ASSERT_EQ(radicle_effect_record_info_get(proj.get(), &proj_info), RADICLE_STATUS_OK);
  EXPECT_STREQ(proj_info.signature, "PROJ");
  EXPECT_STREQ(proj_info.editor_id, "Bolt");
  const auto proj_fields = fields(proj.get());
  EXPECT_EQ(proj_fields.at("flags"), std::vector<double>{3});
  EXPECT_EQ(proj_fields.at("speed"), std::vector<double>{1200});
  EXPECT_EQ(proj_fields.at("tracer_frequency"), std::vector<double>{2});
  EXPECT_EQ(proj_fields.at("sound_level"), std::vector<double>{2});
  const auto proj_links = links(proj.get());
  EXPECT_EQ(proj_links.at("explosion_type"), 0x807u);
  EXPECT_EQ(proj_links.at("vats_projectile"), 0x806u);
  const auto proj_texts = texts(proj.get());
  EXPECT_EQ(proj_texts.at("muzzle_flash_model"), "Effects\\Flash.nif");
  EXPECT_EQ(proj_texts.at("name"), "Plasma Bolt");

  const auto expl = decode(0x807);
  radicle_effect_record_info expl_info{};
  ASSERT_EQ(radicle_effect_record_info_get(expl.get(), &expl_info), RADICLE_STATUS_OK);
  EXPECT_STREQ(expl_info.signature, "EXPL");
  EXPECT_STREQ(expl_info.editor_id, "Blast");
  const auto expl_fields = fields(expl.get());
  EXPECT_EQ(expl_fields.at("damage"), std::vector<double>{75});
  EXPECT_EQ(expl_fields.at("outer_radius"), std::vector<double>{256});
  EXPECT_EQ(expl_fields.at("spawn_projectile_vector"), (std::vector<double>{0, 0, 1}));
  EXPECT_EQ(expl_fields.at("projectile_count"), std::vector<double>{4});
  const auto expl_links = links(expl.get());
  EXPECT_EQ(expl_links.at("impact_data_set"), 0x801u);
  EXPECT_EQ(expl_links.at("spawn_projectile"), 0x806u);
  EXPECT_EQ(texts(expl.get()).at("name"), "Big Blast");

  const auto efsh = decode(0x808);
  radicle_effect_record_info efsh_info{};
  ASSERT_EQ(radicle_effect_record_info_get(efsh.get(), &efsh_info), RADICLE_STATUS_OK);
  EXPECT_STREQ(efsh_info.signature, "EFSH");
  EXPECT_STREQ(efsh_info.editor_id, "Glow");
  const auto efsh_fields = fields(efsh.get());
  EXPECT_EQ(efsh_fields.at("membrane_source_blend"), std::vector<double>{5});
  EXPECT_EQ(efsh_fields.at("fill_color_key1"), (std::vector<double>{1, 2, 3}));
  EXPECT_EQ(efsh_fields.at("fill_color_key2"), (std::vector<double>{40, 41, 42}));
  EXPECT_EQ(efsh_fields.at("fill_color_key3"), (std::vector<double>{50, 51, 52}));
  EXPECT_EQ(efsh_fields.at("fill_color_scale"), (std::vector<double>{1.5, 2.5, 3.5}));
  EXPECT_EQ(efsh_fields.at("fill_color_time"), (std::vector<double>{0.25, 0.5, 0.75}));
  EXPECT_EQ(efsh_fields.at("fill_texture_scale_u"), std::vector<double>{4});
  EXPECT_EQ(efsh_fields.at("fill_texture_scale_v"), std::vector<double>{8});
  const auto efsh_texts = texts(efsh.get());
  EXPECT_EQ(efsh_texts.at("fill_texture"), "Effects\\Fill.dds");
  EXPECT_EQ(efsh_texts.at("particle_shader_texture"), "Effects\\Part.dds");
}

TEST_F(EffectRecordsCApi, RefusesAMalformedPayloadAndAForeignSignature) {
  radicle_effect_record* decoded = nullptr;
  EXPECT_EQ(radicle_effect_record_decode(env_.get(), winner(0x804), &decoded), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(decoded, nullptr);
  EXPECT_NE(std::string(radicle_last_error()).find("DNAM"), std::string::npos);
  EXPECT_EQ(radicle_effect_record_decode(env_.get(), winner(0x809), &decoded), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(decoded, nullptr);
  EXPECT_NE(std::string(radicle_last_error()).find("DNAM"), std::string::npos);
  EXPECT_EQ(radicle_effect_record_decode(env_.get(), winner(0x805), &decoded), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(decoded, nullptr);
}

TEST_F(EffectRecordsCApi, RefusesNullArgumentsAndOutOfRangeIndexes) {
  radicle_effect_record* decoded = nullptr;
  EXPECT_EQ(radicle_effect_record_decode(nullptr, winner(0x800), &decoded), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_effect_record_decode(env_.get(), nullptr, &decoded), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_effect_record_decode(env_.get(), winner(0x800), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_effect_record_free(nullptr);

  const auto good = decode(0x800);
  radicle_effect_field field{};
  radicle_effect_link link{};
  radicle_effect_text text{};
  EXPECT_EQ(radicle_effect_record_field(good.get(), 999, &field), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_effect_record_link(good.get(), 999, &link), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_effect_record_text(good.get(), 999, &text), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_effect_record_field(nullptr, 0, &field), RADICLE_STATUS_INVALID_ARGUMENT);
}
