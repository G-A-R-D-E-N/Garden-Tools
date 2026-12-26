#include "c_api_test_common.hpp"
#include "fo4/c_api_effect_records.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_records.h"
#include "fo4/forms/volumetric_lighting.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"
#include <map>

namespace part_test_c_api_effect_records {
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
}  // namespace part_test_c_api_effect_records

namespace part_test_c_api_vfx_decals {
namespace {

constexpr const char* kPlugin = "VfxDecals.esp";
using fo4::test::ByteWriter;
using EnvPtr = std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)>;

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

std::vector<std::byte> f32(float value) {
  ByteWriter w;
  w.f32(value);
  return w.bytes;
}

std::vector<std::byte> gdry_data() {
  ByteWriter w;
  for (const float v : {0.1F, 0.2F, 0.3F, 0.9F, 0.8F, 0.7F, 2.5F, 1.1F, 1.2F, 1.3F, 0.4F, 0.5F, 0.6F, 0.75F, 0.85F}) {
    w.f32(v);
  }
  return w.bytes;
}

std::vector<std::byte> ipct_data() {
  ByteWriter w;
  w.f32(0.5F);
  w.u32(1);
  w.f32(30.0F);
  w.f32(12.0F);
  w.u32(3);
  w.u8(2);
  w.u8(1);
  w.u8(0);
  w.u8(0);
  return w.bytes;
}

std::vector<std::byte> ipct_dodt() {
  ByteWriter w;
  w.f32(4.0F);
  w.f32(8.0F);
  w.f32(5.0F);
  w.f32(10.0F);
  w.f32(16.0F);
  w.f32(2.0F);
  w.f32(0.35F);
  w.u8(6);
  w.u8(0x0B);
  w.u16(0);
  w.u8(120);
  w.u8(140);
  w.u8(160);
  w.u8(0);
  return w.bytes;
}

std::vector<std::byte> efsh_dnam() {
  ByteWriter w;
  w.u32(5);
  w.u32(2);
  w.u32(3);
  w.u8(10);
  w.u8(20);
  w.u8(30);
  w.u8(0);
  for (int i = 0; i < 9; ++i) w.f32(1.0F + static_cast<float>(i));
  w.u8(40);
  w.u8(50);
  w.u8(60);
  w.u8(0);
  for (int i = 0; i < 6; ++i) w.f32(10.0F + static_cast<float>(i));
  w.f32(0.25F);
  w.f32(0.75F);
  w.u32(6);
  for (const float v : {1.0F, 2.0F, 0.1F, 0.9F}) w.f32(v);
  w.u32(0);
  w.u8(70);
  w.u8(80);
  w.u8(90);
  w.u8(0);
  w.u8(100);
  w.u8(110);
  w.u8(120);
  w.u8(0);
  w.u8(4);
  for (const float v : {1.5F, 2.5F, 3.5F}) w.f32(v);
  for (const float v : {0.2F, 0.5F, 0.8F}) w.f32(v);
  w.u32(0x1234);
  w.f32(2.0F);
  w.f32(3.0F);
  return w.bytes;
}

void add(ByteWriter& out, const char* sig, std::uint32_t id,
         const std::vector<std::pair<std::string_view, std::vector<std::byte>>>& subs) {
  const auto group = fo4::test::begin_group(out, sig, 0);
  const auto record = fo4::test::begin_record(out, sig, 0, id, 131);
  for (const auto& [name, data] : subs) fo4::test::write_subrecord(out, name, data);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}

std::vector<std::byte> fixture() {
  ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  ByteWriter hedr;
  hedr.f32(1.0F);
  hedr.u32(12);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);

  add(out, "GDRY", 0x801, {{"EDID", zstr("ClearGodRays")}, {"DATA", gdry_data()}});
  add(out, "GDRY", 0x802, {{"EDID", zstr("BadGodRays")}, {"DATA", std::vector<std::byte>(12, std::byte{0})}});
  add(out, "VOLI", 0x803,
      {{"EDID", zstr("ClearVoli")},
       {"CNAM", f32(1.75F)},
       {"DNAM", f32(0.5F)},
       {"ENAM", f32(0.8F)},
       {"FNAM", f32(0.6F)},
       {"GNAM", f32(0.4F)},
       {"HNAM", f32(0.9F)},
       {"INAM", f32(32.0F)},
       {"JNAM", f32(1.25F)},
       {"KNAM", f32(-0.5F)},
       {"LNAM", f32(0.7F)},
       {"MNAM", f32(0.35F)},
       {"NNAM", f32(2.0F)},
       {"ONAM", f32(0.15F)}});
  add(out, "VOLI", 0x804, {{"EDID", zstr("BadVoli")}, {"CNAM", std::vector<std::byte>(2, std::byte{1})}});

  ByteWriter wgdr;
  for (int i = 0; i < 8; ++i) wgdr.u32(i == 1 ? 0x801U : 0U);
  add(out, "WTHR", 0x805, {{"EDID", zstr("ClearWeather")}, {"WGDR", wgdr.bytes}});

  add(out, "IPCT", 0x810,
      {{"EDID", zstr("BulletConcrete")},
       {"MODL", zstr("Effects\\ConcreteHit.nif")},
       {"MODC", f32(0.5F)},
       {"DATA", ipct_data()},
       {"DODT", ipct_dodt()},
       {"DNAM", u32(0x820)},
       {"ENAM", u32(0x821)},
       {"SNAM", u32(0x822)},
       {"NAM1", u32(0x823)},
       {"FNAM", f32(512.0F)}});

  ByteWriter pnam1;
  pnam1.u32(0x830);
  pnam1.u32(0x810);
  ByteWriter pnam2;
  pnam2.u32(0x831);
  pnam2.u32(0x810);
  add(out, "IPDS", 0x811, {{"EDID", zstr("BulletSet")}, {"PNAM", pnam1.bytes}, {"PNAM", pnam2.bytes}});

  ByteWriter obnd;
  for (const std::uint16_t v : std::array<std::uint16_t, 6>{1, 2, 3, 4, 5, 6}) obnd.u16(v);
  add(out, "ARTO", 0x812,
      {{"EDID", zstr("LaserHitArt")},
       {"OBND", obnd.bytes},
       {"MODL", zstr("Effects\\LaserHit.nif")},
       {"DNAM", u32(1)},
       {"MODC", f32(0.25F)},
       {"MODS", u32(0x840)},
       {"PTRN", u32(0x841)}});

  add(out, "EFSH", 0x813,
      {{"EDID", zstr("PlasmaGlow")},
       {"ICON", zstr("Effects\\Fill.dds")},
       {"ICO2", zstr("Effects\\Particle.dds")},
       {"NAM7", zstr("Effects\\Holes.dds")},
       {"NAM8", zstr("Effects\\Membrane.dds")},
       {"NAM9", zstr("Effects\\PartPal.dds")},
       {"MODL", zstr("Effects\\Glow.nif")},
       {"DNAM", efsh_dnam()}});

  ByteWriter addn_dnam;
  addn_dnam.u16(250);
  addn_dnam.u16(0x0003);
  add(out, "ADDN", 0x814,
      {{"EDID", zstr("MuzzleAddon")},
       {"DATA", u32(42)},
       {"LNAM", u32(0x850)},
       {"MODL", zstr("Effects\\Muzzle.nif")},
       {"DNAM", addn_dnam.bytes}});
  return out.bytes;
}

class VfxDecalsCApiTest : public ::testing::Test {
 protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() /
            ("radicle_vfx_decals_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
    const auto path = (root_ / kPlugin).string();
    bytes_ = fixture();
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes_.data()), static_cast<std::streamsize>(bytes_.size()));
    stream.close();
    const char* paths[] = {path.c_str()};
    radicle_env* env = nullptr;
    ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
    env_.reset(env);
  }

  void TearDown() override {
    env_.reset();
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }

  const radicle_record* winner(std::uint32_t id) const {
    const radicle_record* record = nullptr;
    EXPECT_EQ(radicle_env_winner(env_.get(), radicle_form_key{kPlugin, id}, &record), RADICLE_STATUS_OK);
    return record;
  }

  std::filesystem::path root_;
  std::vector<std::byte> bytes_;
  EnvPtr env_{nullptr, radicle_env_destroy};
};

TEST_F(VfxDecalsCApiTest, DecodesGodRaysVolumetricAndWeatherLink) {
  const auto plugin = fo4::read_plugin(bytes_, kPlugin);
  const auto gdry_cpp = fo4::forms::decode_god_rays(plugin, fo4::FormKey{fo4::PluginKey::from_filename(kPlugin), fo4::LocalFormId{0x801}});
  EXPECT_EQ(gdry_cpp.editor_id, "ClearGodRays");
  EXPECT_FLOAT_EQ(gdry_cpp.intensity, 2.5F);
  EXPECT_FLOAT_EQ(gdry_cpp.forward_phase, 0.85F);
  EXPECT_THROW(fo4::forms::decode_god_rays(plugin, fo4::FormKey{fo4::PluginKey::from_filename(kPlugin), fo4::LocalFormId{0x802}}),
               fo4::forms::VolumetricLightingError);

  radicle_god_rays_info* gdry = nullptr;
  ASSERT_EQ(radicle_god_rays_decode(env_.get(), winner(0x801), &gdry), RADICLE_STATUS_OK);
  std::unique_ptr<radicle_god_rays_info, decltype(&radicle_god_rays_free)> gdry_guard(gdry, radicle_god_rays_free);
  EXPECT_STREQ(gdry->editor_id, "ClearGodRays");
  EXPECT_FLOAT_EQ(gdry->back_color[0], 0.1F);
  EXPECT_FLOAT_EQ(gdry->forward_color[0], 0.9F);
  EXPECT_FLOAT_EQ(gdry->air_color[2], 0.75F);
  EXPECT_FLOAT_EQ(gdry->air_color_scale, 1.1F);

  radicle_god_rays_info* wthr_gdry = nullptr;
  ASSERT_EQ(radicle_weather_god_rays_decode(env_.get(), winner(0x805), 1, &wthr_gdry), RADICLE_STATUS_OK);
  std::unique_ptr<radicle_god_rays_info, decltype(&radicle_god_rays_free)> wg_guard(wthr_gdry, radicle_god_rays_free);
  EXPECT_FLOAT_EQ(wthr_gdry->intensity, 2.5F);
  EXPECT_EQ(radicle_weather_god_rays_decode(env_.get(), winner(0x805), 0, &wthr_gdry), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_weather_god_rays_decode(env_.get(), winner(0x805), 8, &wthr_gdry), RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_volumetric_lighting_info* voli = nullptr;
  ASSERT_EQ(radicle_volumetric_lighting_decode(env_.get(), winner(0x803), &voli), RADICLE_STATUS_OK);
  std::unique_ptr<radicle_volumetric_lighting_info, decltype(&radicle_volumetric_lighting_free)> voli_guard(
      voli, radicle_volumetric_lighting_free);
  EXPECT_STREQ(voli->editor_id, "ClearVoli");
  EXPECT_EQ(voli->has_intensity, 1);
  EXPECT_FLOAT_EQ(voli->intensity, 1.75F);
  EXPECT_EQ(voli->has_color, 1);
  EXPECT_FLOAT_EQ(voli->color[0], 0.8F);
  EXPECT_FLOAT_EQ(voli->density_size, 32.0F);
  EXPECT_FLOAT_EQ(voli->phase_scattering, 0.35F);
  EXPECT_FLOAT_EQ(voli->falloff_range_factor, 2.0F);
  EXPECT_FLOAT_EQ(voli->noise_contribution, 0.15F);
  EXPECT_EQ(radicle_volumetric_lighting_decode(env_.get(), winner(0x804), &voli), RADICLE_STATUS_PARSE_ERROR);
}

TEST_F(VfxDecalsCApiTest, DecodesTypedImpactAndImpactDataSet) {
  radicle_impact_info* ipct = nullptr;
  ASSERT_EQ(radicle_impact_decode(env_.get(), winner(0x810), &ipct), RADICLE_STATUS_OK);
  std::unique_ptr<radicle_impact_info, decltype(&radicle_impact_free)> ipct_guard(ipct, radicle_impact_free);
  EXPECT_STREQ(ipct->editor_id, "BulletConcrete");
  EXPECT_STREQ(ipct->model, "Effects\\ConcreteHit.nif");
  EXPECT_EQ(ipct->has_decal, 1);
  EXPECT_FLOAT_EQ(ipct->decal.min_width, 4.0F);
  EXPECT_FLOAT_EQ(ipct->decal.max_height, 10.0F);
  EXPECT_FLOAT_EQ(ipct->decal.depth, 16.0F);
  EXPECT_FLOAT_EQ(ipct->decal.parallax_scale, 0.35F);
  EXPECT_EQ(ipct->decal.parallax_passes, 6U);
  EXPECT_EQ(ipct->decal.parallax, 1);
  EXPECT_EQ(ipct->decal.alpha_blending, 1);
  EXPECT_EQ(ipct->decal.alpha_testing, 0);
  EXPECT_EQ(ipct->decal.no_subtextures, 1);
  EXPECT_EQ(ipct->texture_set.local_id, 0x820U);
  EXPECT_EQ(ipct->secondary_texture_set.local_id, 0x821U);
  EXPECT_EQ(ipct->sound1.local_id, 0x822U);
  EXPECT_EQ(ipct->sound2.local_id, 0x823U);
  EXPECT_FLOAT_EQ(ipct->footstep_particle_max_distance, 512.0F);

  radicle_impact_data_set_info* ipds = nullptr;
  ASSERT_EQ(radicle_impact_data_set_decode(env_.get(), winner(0x811), &ipds), RADICLE_STATUS_OK);
  std::unique_ptr<radicle_impact_data_set_info, decltype(&radicle_impact_data_set_free)> ipds_guard(
      ipds, radicle_impact_data_set_free);
  EXPECT_EQ(ipds->entry_count, 2U);
  radicle_form_key mapped{};
  ASSERT_EQ(radicle_impact_data_set_find_impact(ipds, radicle_form_key{"vfxdecals.esp", 0x830}, &mapped),
            RADICLE_STATUS_OK);
  EXPECT_EQ(mapped.local_id, 0x810U);
  EXPECT_EQ(radicle_impact_data_set_find_impact(ipds, radicle_form_key{kPlugin, 0x999}, &mapped),
            RADICLE_STATUS_NOT_FOUND);
}

TEST_F(VfxDecalsCApiTest, DecodesTypedArtObjectEffectShaderAndAddonNode) {
  radicle_art_object_info* arto = nullptr;
  ASSERT_EQ(radicle_art_object_decode(env_.get(), winner(0x812), &arto), RADICLE_STATUS_OK);
  std::unique_ptr<radicle_art_object_info, decltype(&radicle_art_object_free)> arto_guard(arto, radicle_art_object_free);
  EXPECT_STREQ(arto->editor_id, "LaserHitArt");
  EXPECT_STREQ(arto->model, "Effects\\LaserHit.nif");
  EXPECT_EQ(arto->has_art_type, 1);
  EXPECT_EQ(arto->art_type, 1U);
  EXPECT_EQ(arto->bounds[5], 6);
  EXPECT_EQ(arto->material_swap.local_id, 0x840U);
  EXPECT_EQ(arto->preview_transform.local_id, 0x841U);

  radicle_effect_shader_info* efsh = nullptr;
  ASSERT_EQ(radicle_effect_shader_decode(env_.get(), winner(0x813), &efsh), RADICLE_STATUS_OK);
  std::unique_ptr<radicle_effect_shader_info, decltype(&radicle_effect_shader_free)> efsh_guard(
      efsh, radicle_effect_shader_free);
  EXPECT_STREQ(efsh->editor_id, "PlasmaGlow");
  EXPECT_STREQ(efsh->fill_texture, "Effects\\Fill.dds");
  EXPECT_STREQ(efsh->holes_texture, "Effects\\Holes.dds");
  EXPECT_EQ(efsh->membrane_source_blend, 5U);
  EXPECT_EQ(efsh->membrane_dest_blend, 6U);
  EXPECT_EQ(efsh->fill_color_key1[0], 10U);
  EXPECT_EQ(efsh->edge_color[2], 60U);
  EXPECT_EQ(efsh->flags, 0x1234U);
  EXPECT_FLOAT_EQ(efsh->fill_texture_scale_u, 2.0F);
  EXPECT_FLOAT_EQ(efsh->fill_texture_scale_v, 3.0F);

  radicle_add_on_node_info addn{};
  ASSERT_EQ(radicle_add_on_node_get_info(env_.get(), winner(0x814), &addn), RADICLE_STATUS_OK);
  EXPECT_EQ(addn.has_node_index, 1);
  EXPECT_EQ(addn.node_index, 42U);
  EXPECT_EQ(addn.light.local_id, 0x850U);
  EXPECT_STREQ(addn.model, "Effects\\Muzzle.nif");
  EXPECT_EQ(addn.has_dnam, 1);
  EXPECT_EQ(addn.master_particle_cap, 250U);
  EXPECT_EQ(addn.flags, 0x0003U);
}

}  // namespace
}  // namespace part_test_c_api_vfx_decals
