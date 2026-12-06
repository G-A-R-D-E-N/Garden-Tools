#include "fo4/forms/effect_visuals.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using fo4::test::ByteWriter;

constexpr std::uint32_t k_record_id = 0x00000801;


fo4::Plugin make_plugin(std::string_view signature, const std::function<void(ByteWriter&)>& fill,
                       std::uint16_t form_version = 131) {
  ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x801);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);

  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, k_record_id, form_version);
  fill(out);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  fo4::assign_record_form_keys(plugin);
  return plugin;
}

fo4::FormKey only_key(const fo4::Plugin& plugin) {
  std::vector<fo4::FormKey> keys;
  for (const auto* record : fo4::collect_records(plugin)) {
    if (record->header.signature != fo4::sig_tes4) keys.push_back(record->form_key);
  }
  EXPECT_EQ(keys.size(), 1u);
  return keys.front();
}

void zstring(ByteWriter& out, std::string_view sig, std::string_view text) {
  std::string value{text};
  value.push_back('\0');
  fo4::test::write_subrecord(out, sig, value);
}

void u32_sub(ByteWriter& out, std::string_view sig, std::uint32_t value) {
  ByteWriter w;
  w.u32(value);
  fo4::test::write_subrecord(out, sig, w.bytes);
}

ByteWriter obnd_bytes() {
  ByteWriter w;
  for (const int v : {-10, -9, -8, 10, 11, 12}) w.u16(static_cast<std::uint16_t>(v));
  return w;
}


ByteWriter efsh_dnam(std::size_t pad_to = 157) {
  ByteWriter w;
  w.u32(5);
  w.u32(2);
  w.u32(3);
  w.u8(1); w.u8(2); w.u8(3);
  w.u8(0);
  for (int i = 0; i < 9; ++i) w.f32(1.0f + static_cast<float>(i));
  w.u8(10); w.u8(20); w.u8(30); w.u8(0);
  for (int i = 0; i < 6; ++i) w.f32(20.0f + static_cast<float>(i));
  w.f32(0.25f);
  w.f32(0.75f);
  w.u32(7);
  w.f32(30.0f);
  w.f32(31.0f);
  w.f32(32.0f);
  w.f32(33.0f);
  w.u32(0xDEADBEEF);
  w.u8(40); w.u8(41); w.u8(42); w.u8(0);
  w.u8(50); w.u8(51); w.u8(52); w.u8(0);
  w.u8(9);
  for (float f : {1.5f, 2.5f, 3.5f}) w.f32(f);
  for (float f : {0.1f, 0.5f, 0.9f}) w.f32(f);
  w.u32(0x00010203);
  w.f32(4.0f);
  w.f32(8.0f);
  while (w.size() < pad_to) w.u8(0xAA);
  return w;
}

}

TEST(EffectVisuals, ArtObjectDecodesEveryDeclaredField) {
  const auto plugin = make_plugin("ARTO", [](ByteWriter& out) {
    zstring(out, "EDID", "TestArt");
    fo4::test::write_subrecord(out, "OBND", obnd_bytes().bytes);
    zstring(out, "MODL", "Effects\\Art.nif");
    ByteWriter modc;
    modc.f32(0.5f);
    fo4::test::write_subrecord(out, "MODC", modc.bytes);
    u32_sub(out, "MODS", 0x00000900);
    u32_sub(out, "DNAM", 1);
  });
  const auto art = fo4::forms::decode_art_object(plugin, only_key(plugin));

  EXPECT_EQ(art.editor_id, "TestArt");
  EXPECT_EQ(art.bounds, (fo4::forms::EffectObjectBounds{-10, -9, -8, 10, 11, 12}));
  EXPECT_EQ(art.model, "Effects\\Art.nif");
  EXPECT_TRUE(art.has_art_type);
  EXPECT_EQ(art.art_type_raw, 1u);
  ASSERT_TRUE(art.art_type.has_value());
  EXPECT_EQ(*art.art_type, fo4::forms::ArtObjectType::magic_hit_effect);
  ASSERT_TRUE(art.color_remapping.has_value());
  EXPECT_EQ(*art.color_remapping, 0.5f);
  EXPECT_EQ(art.material_swap, fo4::FormKey::parse("000900:Patch.esp"));
  EXPECT_TRUE(art.preview_transform.owner().empty());
}

TEST(EffectVisuals, ArtObjectKeepsAnUnknownArtTypeRaw) {
  const auto plugin = make_plugin("ARTO", [](ByteWriter& out) { u32_sub(out, "DNAM", 77); });
  const auto art = fo4::forms::decode_art_object(plugin, only_key(plugin));
  EXPECT_TRUE(art.has_art_type);
  EXPECT_EQ(art.art_type_raw, 77u);
  EXPECT_FALSE(art.art_type.has_value());
}

TEST(EffectVisuals, ArtObjectWithOnlyAnEditorIdLeavesTheRestAbsent) {
  const auto plugin = make_plugin("ARTO", [](ByteWriter& out) { zstring(out, "EDID", "Bare"); });
  const auto art = fo4::forms::decode_art_object(plugin, only_key(plugin));
  EXPECT_EQ(art.editor_id, "Bare");
  EXPECT_TRUE(art.model.empty());
  EXPECT_FALSE(art.has_art_type);
  EXPECT_FALSE(art.color_remapping.has_value());
}

TEST(EffectVisuals, ArtObjectRefusesMalformedSubrecords) {
  const auto bad_dnam = make_plugin("ARTO", [](ByteWriter& out) {
    fo4::test::write_subrecord(out, "DNAM", std::string_view{"\x01\x00", 2});
  });
  EXPECT_THROW(fo4::forms::decode_art_object(bad_dnam, only_key(bad_dnam)),
               fo4::forms::EffectVisualsError);

  const auto bad_obnd = make_plugin("ARTO", [](ByteWriter& out) {
    fo4::test::write_subrecord(out, "OBND", std::string_view{"\0\0\0\0", 4});
  });
  EXPECT_THROW(fo4::forms::decode_art_object(bad_obnd, only_key(bad_obnd)),
               fo4::forms::EffectVisualsError);

  const auto bad_mods = make_plugin("ARTO", [](ByteWriter& out) {
    fo4::test::write_subrecord(out, "MODS", std::string_view{"\0\0", 2});
  });
  EXPECT_THROW(fo4::forms::decode_art_object(bad_mods, only_key(bad_mods)),
               fo4::forms::EffectVisualsError);
}

TEST(EffectVisuals, EffectShaderDecodesTextureAndDnamFields) {
  const auto plugin = make_plugin("EFSH", [](ByteWriter& out) {
    zstring(out, "EDID", "TestShader");
    zstring(out, "ICON", "Effects\\Fill.dds");
    zstring(out, "ICO2", "Effects\\Particle.dds");
    zstring(out, "NAM7", "Effects\\Holes.dds");
    zstring(out, "NAM8", "Effects\\Membrane.dds");
    zstring(out, "NAM9", "Effects\\ParticlePalette.dds");
    fo4::test::write_subrecord(out, "DNAM", efsh_dnam().bytes);
  });
  const auto efsh = fo4::forms::decode_effect_shader(plugin, only_key(plugin));

  EXPECT_EQ(efsh.editor_id, "TestShader");
  EXPECT_EQ(efsh.fill_texture, "Effects\\Fill.dds");
  EXPECT_EQ(efsh.particle_shader_texture, "Effects\\Particle.dds");
  EXPECT_EQ(efsh.holes_texture, "Effects\\Holes.dds");
  EXPECT_EQ(efsh.membrane_palette_texture, "Effects\\Membrane.dds");
  EXPECT_EQ(efsh.particle_palette_texture, "Effects\\ParticlePalette.dds");

  const auto& d = efsh.data;
  EXPECT_EQ(d.membrane_source_blend, 5u);
  EXPECT_EQ(d.membrane_blend_op, 2u);
  EXPECT_EQ(d.membrane_z_test, 3u);
  EXPECT_EQ(d.fill_color_key1, (fo4::forms::EffectRgb{1, 2, 3}));
  EXPECT_EQ(d.fill_alpha_fade_in, 1.0f);
  EXPECT_EQ(d.fill_alpha_pulse_frequency, 6.0f);
  EXPECT_EQ(d.fill_anim_speed_v, 8.0f);
  EXPECT_EQ(d.edge_falloff, 9.0f);
  EXPECT_EQ(d.edge_color, (fo4::forms::EffectRgb{10, 20, 30}));
  EXPECT_EQ(d.edge_alpha_fade_in, 20.0f);
  EXPECT_EQ(d.edge_alpha_pulse_frequency, 25.0f);
  EXPECT_EQ(d.fill_full_alpha_ratio, 0.25f);
  EXPECT_EQ(d.edge_full_alpha_ratio, 0.75f);
  EXPECT_EQ(d.membrane_dest_blend, 7u);
  EXPECT_EQ(d.holes_start_time, 30.0f);
  EXPECT_EQ(d.holes_end_value, 33.0f);
  EXPECT_EQ(d.fill_color_key2, (fo4::forms::EffectRgb{40, 41, 42}));
  EXPECT_EQ(d.fill_color_key3, (fo4::forms::EffectRgb{50, 51, 52}));
  EXPECT_EQ(d.unknown_byte, 9u);
  EXPECT_EQ(d.fill_color_scale, (std::array<float, 3>{1.5f, 2.5f, 3.5f}));
  EXPECT_EQ(d.fill_color_time, (std::array<float, 3>{0.1f, 0.5f, 0.9f}));
  EXPECT_EQ(d.flags, 0x00010203u);
  EXPECT_EQ(d.fill_texture_scale_u, 4.0f);
  EXPECT_EQ(d.fill_texture_scale_v, 8.0f);
}

TEST(EffectVisuals, EffectShaderTexturesAreOptional) {
  const auto plugin = make_plugin("EFSH", [](ByteWriter& out) {
    fo4::test::write_subrecord(out, "DNAM", efsh_dnam().bytes);
  });
  const auto efsh = fo4::forms::decode_effect_shader(plugin, only_key(plugin));
  EXPECT_TRUE(efsh.fill_texture.empty());
  EXPECT_TRUE(efsh.particle_palette_texture.empty());
  EXPECT_EQ(efsh.data.flags, 0x00010203u);
}

TEST(EffectVisuals, EffectShaderIgnoresBytesPastTheKnownLayout) {
  const auto plugin = make_plugin("EFSH", [](ByteWriter& out) {
    fo4::test::write_subrecord(out, "DNAM", efsh_dnam(165).bytes);
  });
  const auto efsh = fo4::forms::decode_effect_shader(plugin, only_key(plugin));
  EXPECT_EQ(efsh.data.fill_texture_scale_v, 8.0f);
}

TEST(EffectVisuals, EffectShaderRefusesTruncatedOrMissingDnam) {
  const auto truncated = make_plugin("EFSH", [](ByteWriter& out) {
    auto dnam = efsh_dnam();
    dnam.bytes.resize(156);
    fo4::test::write_subrecord(out, "DNAM", dnam.bytes);
  });
  EXPECT_THROW(fo4::forms::decode_effect_shader(truncated, only_key(truncated)),
               fo4::forms::EffectVisualsError);

  const auto missing = make_plugin("EFSH", [](ByteWriter& out) { zstring(out, "EDID", "NoData"); });
  EXPECT_THROW(fo4::forms::decode_effect_shader(missing, only_key(missing)),
               fo4::forms::EffectVisualsError);
}

TEST(EffectVisuals, DecodersRefuseTheWrongRecordType) {
  const auto plugin = make_plugin("ARTO", [](ByteWriter& out) { zstring(out, "EDID", "A"); });
  EXPECT_THROW(fo4::forms::decode_effect_shader(plugin, only_key(plugin)),
               fo4::forms::EffectVisualsError);
  EXPECT_THROW(fo4::forms::decode_art_object(plugin, fo4::FormKey::parse("000FFF:Patch.esp")),
               fo4::forms::EffectVisualsError);
}

TEST(EffectVisuals, EffectShaderRefusesRecordsOlderThanTheDnamLayout) {
  const auto old = make_plugin(
      "EFSH",
      [](ByteWriter& out) { fo4::test::write_subrecord(out, "DNAM", efsh_dnam().bytes); }, 105);
  EXPECT_THROW(fo4::forms::decode_effect_shader(old, only_key(old)), fo4::forms::EffectVisualsError);

  const auto current = make_plugin(
      "EFSH",
      [](ByteWriter& out) { fo4::test::write_subrecord(out, "DNAM", efsh_dnam().bytes); }, 106);
  EXPECT_NO_THROW(fo4::forms::decode_effect_shader(current, only_key(current)));
}
