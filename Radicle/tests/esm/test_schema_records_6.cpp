#include "esm_test_helpers.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_itpo.h"
#include "fo4/forms/effect_visuals.hpp"
#include "fo4/forms/definition_records.hpp"
#include "fo4/plugin/maintenance.hpp"
#include "esm_record_schema_fixture.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>

namespace sec_test_effect_visuals {
using fo4::test::esm::words; using fo4::test::esm::ByteWriter;
namespace {
constexpr std::uint32_t k_record_id = 0x00000801;
fo4::Plugin make_plugin(std::string_view signature, const std::function<void(ByteWriter&)>& fill, std::uint16_t form_version = 131) {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 2, 0x801, 1.0f, 0);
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
  for (const auto* record : fo4::collect_records(plugin)) { if (record->header.signature != fo4::sig_tes4) keys.push_back(record->form_key); }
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
  EXPECT_THROW(fo4::forms::decode_art_object(bad_dnam, only_key(bad_dnam)), fo4::forms::EffectVisualsError);
  const auto bad_obnd = make_plugin("ARTO", [](ByteWriter& out) {
    fo4::test::write_subrecord(out, "OBND", std::string_view{"\0\0\0\0", 4});
  });
  EXPECT_THROW(fo4::forms::decode_art_object(bad_obnd, only_key(bad_obnd)), fo4::forms::EffectVisualsError);
  const auto bad_mods = make_plugin("ARTO", [](ByteWriter& out) {
    fo4::test::write_subrecord(out, "MODS", std::string_view{"\0\0", 2});
  });
  EXPECT_THROW(fo4::forms::decode_art_object(bad_mods, only_key(bad_mods)), fo4::forms::EffectVisualsError);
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
TEST(EffectVisuals, EffectShaderAmbientSoundHasALinkRow) {
  const auto sound = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("EFSH"), "EFSH\\AmbientSound");
  ASSERT_TRUE(sound.has_value());
  EXPECT_EQ(sound->subrecord, fo4::Signature::from_string("DNAM"));
  EXPECT_EQ(sound->offset, 108u);
  EXPECT_EQ(sound->payload_sizes[0], 157u);
  EXPECT_EQ(sound->min_form_version, 106u);
  EXPECT_TRUE(sound->nullable);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(*sound, fo4::Signature::from_string("SNDR")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(*sound, fo4::Signature::from_string("SOUN")));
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
  EXPECT_THROW(fo4::forms::decode_effect_shader(truncated, only_key(truncated)), fo4::forms::EffectVisualsError);
  const auto missing = make_plugin("EFSH", [](ByteWriter& out) { zstring(out, "EDID", "NoData"); });
  EXPECT_THROW(fo4::forms::decode_effect_shader(missing, only_key(missing)), fo4::forms::EffectVisualsError);
}
TEST(EffectVisuals, DecodersRefuseTheWrongRecordType) {
  const auto plugin = make_plugin("ARTO", [](ByteWriter& out) { zstring(out, "EDID", "A"); });
  EXPECT_THROW(fo4::forms::decode_effect_shader(plugin, only_key(plugin)), fo4::forms::EffectVisualsError);
  EXPECT_THROW(fo4::forms::decode_art_object(plugin, fo4::FormKey::parse("000FFF:Patch.esp")), fo4::forms::EffectVisualsError);
}
TEST(EffectVisuals, EffectShaderRefusesRecordsOlderThanTheDnamLayout) {
  const auto old = make_plugin( "EFSH", [](ByteWriter& out) { fo4::test::write_subrecord(out, "DNAM", efsh_dnam().bytes); }, 105);
  EXPECT_THROW(fo4::forms::decode_effect_shader(old, only_key(old)), fo4::forms::EffectVisualsError);
  const auto current = make_plugin( "EFSH", [](ByteWriter& out) { fo4::test::write_subrecord(out, "DNAM", efsh_dnam().bytes); }, 106);
  EXPECT_NO_THROW(fo4::forms::decode_effect_shader(current, only_key(current)));
}
namespace typed_visual {
namespace {
using fo4::FormKey;
using fo4::forms::TypedRecordError;
using fo4::test::expect_same_subrecords;
using fo4::test::typed_key;
using fo4::test::typed_link;
using fo4::test::typed_plugin;
using fo4::test::typed_zstr;
std::vector<std::byte> float_bytes(float value) {
  ByteWriter w;
  w.f32(value);
  return w.bytes;
}
std::vector<std::byte> debris_data(std::uint8_t percent, std::string_view path, std::uint8_t collision) {
  ByteWriter w;
  w.u8(percent);
  w.raw(path);
  w.u8(0);
  w.u8(collision);
  return w.bytes;
}
std::vector<std::byte> lfsd(float first) {
  ByteWriter w;
  for (std::size_t i = 0; i < 8; ++i) w.f32(first + static_cast<float>(i));
  w.u32(2);
  return w.bytes;
}
std::vector<std::byte> mato_data(std::size_t size) {
  ByteWriter w;
  for (std::size_t offset = 0; offset < size; offset += 4) w.f32(static_cast<float>(offset) / 4.0F + 0.25F);
  return w.bytes;
}
}  // namespace
TEST(VisualRecords, AnimatedObjectDecodesAndReencodes) {
  const auto plugin = typed_plugin("ANIO", {{"EDID", typed_zstr("TestAnio")}, {"MODL", typed_zstr("Meshes\\Anim.nif")}, {"MODT", {std::byte{1}, std::byte{2}}},
                                            {"MODS", typed_link(0x801)}, {"BNAM", typed_zstr("Unload")}});
  const auto anio = fo4::forms::decode_animated_object(plugin, typed_key());
  EXPECT_EQ(anio.model->path, "Meshes\\Anim.nif");
  EXPECT_EQ(anio.model->material_swap, FormKey::parse("000801:Patch.esp"));
  EXPECT_EQ(anio.unload_event, "Unload");
  expect_same_subrecords(plugin, fo4::forms::encode_animated_object(plugin, anio));
  EXPECT_THROW(fo4::forms::decode_animated_object(typed_plugin("ANIO", {{"BNAM", typed_zstr("a")}, {"MODL", typed_zstr("b")}}), typed_key()), TypedRecordError);
}
TEST(VisualRecords, DebrisKeepsEveryModelPair) {
  const auto plugin = typed_plugin("DEBR", {{"EDID", typed_zstr("TestDebris")}, {"DATA", debris_data(50, "Debris\\A.nif", 1)}, {"MODT", {std::byte{9}}},
                                            {"DATA", debris_data(100, "", 0)}});
  const auto debr = fo4::forms::decode_debris(plugin, typed_key());
  ASSERT_EQ(debr.models.size(), 2u);
  EXPECT_EQ(debr.models[0].percentage, 50u);
  EXPECT_EQ(debr.models[0].path, "Debris\\A.nif");
  EXPECT_EQ(debr.models[0].has_collision, 1u);
  EXPECT_TRUE(debr.models[0].texture_data.has_value());
  EXPECT_TRUE(debr.models[1].path.empty());
  EXPECT_FALSE(debr.models[1].texture_data.has_value());
  expect_same_subrecords(plugin, fo4::forms::encode_debris(plugin, debr));
}
TEST(VisualRecords, DebrisRefusesBadData) {
  EXPECT_THROW(fo4::forms::decode_debris(typed_plugin("DEBR", {{"DATA", {std::byte{1}, std::byte{0}}}}), typed_key()), TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_debris(
                   typed_plugin("DEBR", {{"DATA", {std::byte{1}, std::byte{'a'}, std::byte{0}, std::byte{'b'}, std::byte{0}, std::byte{0}}}}), typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_debris(typed_plugin("DEBR", {{"MODT", {std::byte{1}}}}), typed_key()), TypedRecordError);
}
TEST(VisualRecords, LensFlareTellsTheTwoDnamsApart) {
  const auto plugin = typed_plugin("LENS", {{"EDID", typed_zstr("TestLens")}, {"CNAM", float_bytes(0.5F)}, {"DNAM", float_bytes(1.5F)}, {"LFSP", words({2})},
                                            {"DNAM", typed_zstr("Sprite1")}, {"FNAM", typed_zstr("Textures\\a.dds")}, {"LFSD", lfsd(1.0F)},
                                            {"DNAM", typed_zstr("Sprite2")}, {"FNAM", typed_zstr("Textures\\b.dds")}, {"LFSD", lfsd(10.0F)}});
  const auto lens = fo4::forms::decode_lens_flare(plugin, typed_key());
  EXPECT_EQ(lens.color_influence, 0.5F);
  EXPECT_EQ(lens.fade_distance_radius_scale, 1.5F);
  EXPECT_EQ(lens.sprite_count, 2u);
  ASSERT_EQ(lens.sprites.size(), 2u);
  EXPECT_EQ(lens.sprites[0].sprite_id, "Sprite1");
  EXPECT_EQ(lens.sprites[0].texture, "Textures\\a.dds");
  EXPECT_EQ(lens.sprites[0].tint[2], 3.0F);
  EXPECT_EQ(lens.sprites[1].opacity, 17.0F);
  EXPECT_EQ(lens.sprites[1].flags, 2u);
  expect_same_subrecords(plugin, fo4::forms::encode_lens_flare(plugin, lens));
}
TEST(VisualRecords, LensFlareWithoutTheFloatsKeepsTheStoredCount) {
  const auto plugin = typed_plugin("LENS", {{"EDID", typed_zstr("Odd")}, {"LFSP", words({5})}, {"DNAM", typed_zstr("Only")}, {"FNAM", typed_zstr("t.dds")},
                                            {"LFSD", lfsd(0.0F)}});
  const auto lens = fo4::forms::decode_lens_flare(plugin, typed_key());
  EXPECT_FALSE(lens.color_influence.has_value());
  EXPECT_EQ(lens.sprite_count, 5u);
  EXPECT_EQ(lens.sprites.size(), 1u);
  expect_same_subrecords(plugin, fo4::forms::encode_lens_flare(plugin, lens));
  EXPECT_THROW(fo4::forms::decode_lens_flare( typed_plugin("LENS", {{"LFSP", words({1})}, {"DNAM", typed_zstr("x")}, {"LFSD", lfsd(0.0F)}}), typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_lens_flare( typed_plugin("LENS", {{"LFSP", words({1})}, {"DNAM", typed_zstr("x")}, {"FNAM", typed_zstr("y")},
                                         {"LFSD", words({1})}}), typed_key()), TypedRecordError);
}
TEST(VisualRecords, MaterialObjectKeepsEveryDataSize) {
  for (const std::size_t size : {28u, 32u, 44u, 48u}) {
    const auto plugin = typed_plugin("MATO", {{"EDID", typed_zstr("TestMat")}, {"MODL", typed_zstr("Meshes\\m.nif")},
                                              {"DNAM", {std::byte{1}, std::byte{2}, std::byte{3}}}, {"DNAM", {std::byte{4}}}, {"DATA", mato_data(size)}});
    const auto mato = fo4::forms::decode_material_object(plugin, typed_key());
    EXPECT_EQ(mato.model->path, "Meshes\\m.nif");
    EXPECT_EQ(mato.property_data.size(), 2u);
    EXPECT_EQ(mato.data->falloff_scale, 0.25F);
    EXPECT_EQ(mato.data->projection_vector[2], 6.25F);
    EXPECT_EQ(mato.data->normal_dampener.has_value(), size >= 32u);
    EXPECT_EQ(mato.data->single_pass_color.has_value(), size >= 44u);
    EXPECT_EQ(mato.data->single_pass.has_value(), size >= 48u);
    expect_same_subrecords(plugin, fo4::forms::encode_material_object(plugin, mato));
  }
}
TEST(VisualRecords, MaterialObjectEdgeCases) {
  const auto plugin = typed_plugin("MATO", {{"EDID", typed_zstr("NoModel")}, {"DATA", mato_data(48)}});
  auto mato = fo4::forms::decode_material_object(plugin, typed_key());
  EXPECT_FALSE(mato.model.has_value());
  expect_same_subrecords(plugin, fo4::forms::encode_material_object(plugin, mato));
  mato.data->normal_dampener.reset();
  EXPECT_THROW(fo4::forms::encode_material_object(plugin, mato), TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_material_object(typed_plugin("MATO", {{"DATA", mato_data(36)}}), typed_key()), TypedRecordError);
}
TEST(VisualRecords, ParticleGeometryKeepsUnusedWords) {
  ByteWriter w;
  for (std::uint32_t i = 0; i < 12; ++i) {
    if (i >= 7 && i <= 10) {
      w.u32(i * 10);
    } else { w.f32(static_cast<float>(i) + 0.5F); }
    w.u32(0xA0000000u + i);
  }
  const auto plugin = typed_plugin("SPGD", {{"EDID", typed_zstr("TestSpgd")}, {"DATA", w.bytes}, {"MNAM", typed_zstr("Textures\\rain.dds")}});
  const auto spgd = fo4::forms::decode_shader_particle_geometry(plugin, typed_key());
  EXPECT_EQ(spgd.data->gravity_velocity, 0.5F);
  EXPECT_EQ(spgd.data->subtextures_x, 70u);
  EXPECT_EQ(spgd.data->type, 90u);
  EXPECT_EQ(spgd.data->box_size, 100u);
  EXPECT_EQ(spgd.data->particle_density, 11.5F);
  EXPECT_EQ(spgd.data->unused[11], 0xA000000Bu);
  EXPECT_EQ(spgd.particle_texture, "Textures\\rain.dds");
  expect_same_subrecords(plugin, fo4::forms::encode_shader_particle_geometry(plugin, spgd));
  EXPECT_EQ(spgd.data->stored_words, 24u);
  for (const std::size_t size : {40u, 44u, 60u}) {
    const auto shorter = typed_plugin("SPGD", {{"DATA", std::vector<std::byte>(w.bytes.begin(), w.bytes.begin() + size)}});
    const auto partial = fo4::forms::decode_shader_particle_geometry(shorter, typed_key());
    EXPECT_EQ(partial.data->stored_words, size / 4);
    EXPECT_EQ(partial.data->center_offset_min, 4.5F);
    EXPECT_EQ(partial.data->box_size, size >= 84 ? 100u : 0u);
    expect_same_subrecords(shorter, fo4::forms::encode_shader_particle_geometry(shorter, partial));
  }
  for (const std::size_t size : {36u, 42u, 100u}) {
    EXPECT_THROW(fo4::forms::decode_shader_particle_geometry( typed_plugin("SPGD", {{"DATA", std::vector<std::byte>(size)}}), typed_key()), TypedRecordError);
  }
}
}  // namespace typed_visual
}  // namespace sec_test_effect_visuals

namespace sec_test_itpo {
namespace {
struct Subspec {
  std::string_view signature;
  std::string_view data;
};
struct RecordSpec {
  std::string_view signature;
  std::uint32_t form_id;
  std::string_view editor_id;
  std::uint32_t keyword{0};
  std::uint32_t flags{0};
  std::vector<Subspec> extra{};
};
fo4::Plugin make_plugin(std::string_view name, std::initializer_list<std::string_view> masters, const std::vector<RecordSpec>& records) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(records.size()));
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  for (const auto master : masters) {
    std::vector<std::byte> bytes;
    for (const char ch : master) bytes.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    bytes.push_back(std::byte{0});
    fo4::test::write_subrecord(out, "MAST", bytes);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  for (const auto& spec : records) {
    const auto group = fo4::test::begin_group(out, spec.signature, 0);
    const auto record = fo4::test::begin_record(out, spec.signature, spec.flags, spec.form_id);
    fo4::test::write_subrecord(out, "EDID", spec.editor_id);
    for (const auto& extra : spec.extra) fo4::test::write_subrecord(out, extra.signature, extra.data);
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
  }
  return fo4::read_plugin(out.bytes, std::string(name));
}
struct Nested {
  std::string_view parent;
  std::int32_t children_type;
  std::int32_t inner_type;
  std::string_view child;
  std::string_view child_edid;
};
fo4::Plugin make_nested(std::string_view name, bool with_master, const Nested& spec, bool master_a = false) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  if (with_master) {
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "MAST", std::string_view{"Base.esm\0", 9});
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  if (master_a) {
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "MAST", std::string_view{"A.esp\0", 6});
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  const auto top = fo4::test::begin_group(out, spec.parent, 0);
  const auto parent = fo4::test::begin_record(out, spec.parent, 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Parent\0", 7});
  fo4::test::end_record(out, parent);
  const auto children = fo4::test::begin_group(out, spec.parent, spec.children_type);
  out.patch_u32(children + 8, 0x800);
  const auto child = fo4::test::begin_record(out, spec.child, 0, 0x00000801);
  fo4::test::write_subrecord(out, "EDID", spec.child_edid);
  fo4::test::end_record(out, child);
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, top);
  return fo4::read_plugin(out.bytes, std::string(name));
}
constexpr Nested k_topic{"DIAL", 7, -1, "INFO", std::string_view{"Info\0", 5}};
constexpr Nested k_moved{"DIAL", 7, -1, "INFO", std::string_view{"Moved\0", 6}};
}
TEST(Itpo, OverrideIdenticalToPreviousOverrideIsFound) {
  const auto base = make_plugin("Base.esm", {}, {{"KYWD", 0x000800, std::string_view{"Item\0", 5}}});
  const auto first = make_plugin("A.esp", {"Base.esm"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
  const auto second = make_plugin("B.esp", {"Base.esm", "A.esp"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
  const std::vector<const fo4::Plugin*> load_order{&base, &first, &second};
  const auto found = fo4::find_identical_to_previous_override(load_order, 2);
  ASSERT_EQ(found.size(), 1u);
  EXPECT_EQ(found[0].key, fo4::FormKey::parse("000800:Base.esm"));
  EXPECT_EQ(found[0].previous.filename(), "A.esp");
}
TEST(Itpo, RemoveDropsIdenticalPreviousOverride) {
  const auto base = make_plugin("Base.esm", {}, {{"KYWD", 0x000800, std::string_view{"Item\0", 5}}});
  const auto first = make_plugin("A.esp", {"Base.esm"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
  auto second = make_plugin("B.esp", {"Base.esm", "A.esp"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
  const std::vector<const fo4::Plugin*> load_order{&base, &first, &second};
  EXPECT_EQ(fo4::remove_identical_to_previous_override(second, load_order, 2), 1u);
  const auto reread = fo4::read_plugin(fo4::write_plugin(second), "B.esp");
  EXPECT_EQ(fo4::find_record(reread, fo4::FormKey::parse("000800:Base.esm")), nullptr);
  EXPECT_TRUE(reread.groups.empty());
}
TEST(Itpo, IndependentEarlierPluginIsNotAPreviousOverride) {
  const auto base = make_plugin("Base.esm", {}, {{"KYWD", 0x000800, std::string_view{"Item\0", 5}}});
  const auto first = make_plugin("A.esp", {"Base.esm"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
  auto second = make_plugin("B.esp", {"Base.esm"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
  const std::vector<const fo4::Plugin*> load_order{&base, &first, &second};
  EXPECT_TRUE(fo4::find_identical_to_previous_override(load_order, 2).empty());
  EXPECT_EQ(fo4::remove_identical_to_previous_override(second, load_order, 2), 0u);
  EXPECT_NE(fo4::find_record(second, fo4::FormKey::parse("000800:Base.esm")), nullptr);
}
TEST(Itpo, NearestHolderThatIsNotAMasterBlocksTheReport) {
  const auto base = make_plugin("Base.esm", {}, {{"KYWD", 0x000800, std::string_view{"Item\0", 5}}});
  const auto first = make_plugin("A.esp", {"Base.esm"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
  for (const std::string_view other_edid : {std::string_view{"Other\0", 6}, std::string_view{"Changed\0", 8}}) {
    const auto other = make_plugin("X.esp", {"Base.esm"}, {{"KYWD", 0x00000800, other_edid}});
    auto second = make_plugin("B.esp", {"Base.esm", "A.esp"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
    const std::vector<const fo4::Plugin*> load_order{&base, &first, &other, &second};
    EXPECT_TRUE(fo4::find_identical_to_previous_override(load_order, 3).empty());
    EXPECT_EQ(fo4::remove_identical_to_previous_override(second, load_order, 3), 0u);
    EXPECT_NE(fo4::find_record(second, fo4::FormKey::parse("000800:Base.esm")), nullptr);
  }
}
TEST(Itpo, MasterNamesMatchIgnoringCase) {
  const auto base = make_plugin("Base.esm", {}, {{"KYWD", 0x000800, std::string_view{"Item\0", 5}}});
  const auto first = make_plugin("A.esp", {"Base.esm"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
  const auto second = make_plugin("B.esp", {"Base.esm", "a.ESP"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
  const std::vector<const fo4::Plugin*> load_order{&base, &first, &second};
  EXPECT_EQ(fo4::find_identical_to_previous_override(load_order, 2).size(), 1u);
}
TEST(Itpo, OverridesDifferingOnlyInAnIgnoredSubrecordAreReportedButNotRemoved) {
  const auto base = make_plugin("Base.esm", {}, {{"TACT", 0x000800, std::string_view{"Base\0", 5}}});
  const auto first = make_plugin("A.esp", {"Base.esm"}, {{"TACT", 0x00000800, std::string_view{"Item\0", 5}, 0, 0,
                                   {{"PNAM", std::string_view{"\x01\0\0\0", 4}}}}});
  auto second = make_plugin("B.esp", {"Base.esm", "A.esp"}, {{"TACT", 0x00000800, std::string_view{"Item\0", 5}, 0, 0,
                              {{"PNAM", std::string_view{"\x02\0\0\0", 4}}}}});
  const std::vector<const fo4::Plugin*> load_order{&base, &first, &second};
  EXPECT_EQ(fo4::find_identical_to_previous_override(load_order, 2).size(), 1u);
  EXPECT_TRUE(fo4::find_identical_to_previous_override(load_order, 2, 0, true).empty());
  EXPECT_EQ(fo4::remove_identical_to_previous_override(second, load_order, 2), 0u);
  EXPECT_NE(fo4::find_record(second, fo4::FormKey::parse("000800:Base.esm")), nullptr);
}
TEST(Itpo, ByteIdenticalOverridesWithAnIgnoredSubrecordAreRemoved) {
  const auto base = make_plugin("Base.esm", {}, {{"TACT", 0x000800, std::string_view{"Base\0", 5}}});
  const auto first = make_plugin("A.esp", {"Base.esm"}, {{"TACT", 0x00000800, std::string_view{"Item\0", 5}, 0, 0,
                                   {{"PNAM", std::string_view{"\x01\0\0\0", 4}}}}});
  auto second = make_plugin("B.esp", {"Base.esm", "A.esp"}, {{"TACT", 0x00000800, std::string_view{"Item\0", 5}, 0, 0,
                              {{"PNAM", std::string_view{"\x01\0\0\0", 4}}}}});
  const std::vector<const fo4::Plugin*> load_order{&base, &first, &second};
  EXPECT_EQ(fo4::remove_identical_to_previous_override(second, load_order, 2), 1u);
  EXPECT_EQ(fo4::find_record(second, fo4::FormKey::parse("000800:Base.esm")), nullptr);
}
TEST(Itpo, DifferingOverrideIsKept) {
  const auto base = make_plugin("Base.esm", {}, {{"KYWD", 0x000800, std::string_view{"Item\0", 5}}});
  const auto first = make_plugin("A.esp", {"Base.esm"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
  auto second = make_plugin("B.esp", {"Base.esm", "A.esp"}, {{"KYWD", 0x00000800, std::string_view{"Other\0", 6}}});
  const std::vector<const fo4::Plugin*> load_order{&base, &first, &second};
  EXPECT_TRUE(fo4::find_identical_to_previous_override(load_order, 2).empty());
  EXPECT_EQ(fo4::remove_identical_to_previous_override(second, load_order, 2), 0u);
}
TEST(Itpo, IdenticalToMasterButNotToPreviousOverrideIsKept) {
  const auto base = make_plugin("Base.esm", {}, {{"KYWD", 0x000800, std::string_view{"Item\0", 5}}});
  const auto first = make_plugin("A.esp", {"Base.esm"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
  const auto second = make_plugin("B.esp", {"Base.esm", "A.esp"}, {{"KYWD", 0x00000800, std::string_view{"Item\0", 5}}});
  const std::vector<const fo4::Plugin*> load_order{&base, &first, &second};
  EXPECT_TRUE(fo4::find_identical_to_previous_override(load_order, 2).empty());
}
TEST(Itpo, FirstOverrideIdenticalToMasterIsNotItpo) {
  const auto base = make_plugin("Base.esm", {}, {{"KYWD", 0x000800, std::string_view{"Item\0", 5}}});
  const auto first = make_plugin("A.esp", {"Base.esm"}, {{"KYWD", 0x00000800, std::string_view{"Item\0", 5}}});
  const std::vector<const fo4::Plugin*> load_order{&base, &first};
  EXPECT_TRUE(fo4::find_identical_to_previous_override(load_order, 1).empty());
  EXPECT_EQ(fo4::find_identical_to_master(load_order, 1).size(), 1u);
}
TEST(Itpo, IgnoredSubrecordDifferenceStillIdentical) {
  const auto base = make_plugin("Base.esm", {}, {{"TACT", 0x000800, std::string_view{"Base\0", 5}}});
  const auto first = make_plugin("A.esp", {"Base.esm"}, {{"TACT", 0x00000800, std::string_view{"Item\0", 5}, 0, 0,
                                   {{"PNAM", std::string_view{"\x01\0\0\0", 4}}}}});
  const auto second = make_plugin("B.esp", {"Base.esm", "A.esp"}, {{"TACT", 0x00000800, std::string_view{"Item\0", 5}, 0, 0,
                                    {{"PNAM", std::string_view{"\x02\0\0\0", 4}}}}});
  const std::vector<const fo4::Plugin*> load_order{&base, &first, &second};
  const auto found = fo4::find_identical_to_previous_override(load_order, 2);
  ASSERT_EQ(found.size(), 1u);
  EXPECT_EQ(found[0].previous.filename(), "A.esp");
}
TEST(Itpo, DeletedFlagDifferenceIsNotIdentical) {
  const auto base = make_plugin("Base.esm", {}, {{"MISC", 0x000800, std::string_view{"Item\0", 5}}});
  const auto first = make_plugin("A.esp", {"Base.esm"}, {{"MISC", 0x00000800, std::string_view{"Item\0", 5}, 0, fo4::RecordFlags::deleted}});
  const auto second = make_plugin("B.esp", {"Base.esm", "A.esp"}, {{"MISC", 0x00000800, std::string_view{"Item\0", 5}}});
  const std::vector<const fo4::Plugin*> load_order{&base, &first, &second};
  EXPECT_TRUE(fo4::find_identical_to_previous_override(load_order, 2).empty());
}
TEST(Itpo, IdenticalChildGroupIsFoundChildFirst) {
  const auto base = make_nested("Base.esm", false, k_topic);
  const auto first = make_nested("A.esp", true, k_moved);
  const auto second = make_nested("B.esp", true, k_moved, true);
  const std::vector<const fo4::Plugin*> load_order{&base, &first, &second};
  const auto found = fo4::find_identical_to_previous_override(load_order, 2);
  ASSERT_EQ(found.size(), 2u);
  EXPECT_EQ(found[0].key, fo4::FormKey::parse("000801:Base.esm"));
  EXPECT_EQ(found[1].key, fo4::FormKey::parse("000800:Base.esm"));
  EXPECT_EQ(found[0].previous.filename(), "A.esp");
  EXPECT_EQ(found[1].previous.filename(), "A.esp");
}
TEST(Itpo, ParentOfDifferingChildIsKept) {
  const auto base = make_nested("Base.esm", false, k_topic);
  const auto first = make_nested("A.esp", true, k_moved);
  const auto second = make_nested("B.esp", true, k_topic, true);
  const std::vector<const fo4::Plugin*> load_order{&base, &first, &second};
  EXPECT_TRUE(fo4::find_identical_to_previous_override(load_order, 2).empty());
}
TEST(Itpo, RemoveNestedDropsItpoRecordsAndTheirGroups) {
  const auto base = make_nested("Base.esm", false, k_topic);
  const auto first = make_nested("A.esp", true, k_moved);
  auto second = make_nested("B.esp", true, k_moved, true);
  const std::vector<const fo4::Plugin*> load_order{&base, &first, &second};
  EXPECT_EQ(fo4::remove_identical_to_previous_override(second, load_order, 2), 2u);
  const auto reread = fo4::read_plugin(fo4::write_plugin(second), "B.esp");
  EXPECT_TRUE(reread.groups.empty());
}
TEST(Itpo, ComparesOnlyAgainstNearestEarlierOverride) {
  const auto base = make_plugin("Base.esm", {}, {{"KYWD", 0x000800, std::string_view{"Item\0", 5}}});
  const auto first = make_plugin("A.esp", {"Base.esm"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
  const auto middle = make_plugin("B.esp", {"Base.esm", "A.esp"}, {{"KYWD", 0x00000800, std::string_view{"Other\0", 6}}});
  const auto last = make_plugin("C.esp", {"Base.esm", "A.esp", "B.esp"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
  const std::vector<const fo4::Plugin*> load_order{&base, &first, &middle, &last};
  EXPECT_TRUE(fo4::find_identical_to_previous_override(load_order, 3).empty());
}
TEST(Itpo, NearestEarlierOverrideIdenticalIsFound) {
  const auto base = make_plugin("Base.esm", {}, {{"KYWD", 0x000800, std::string_view{"Item\0", 5}}});
  const auto first = make_plugin("A.esp", {"Base.esm"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
  const auto middle = make_plugin("B.esp", {"Base.esm", "A.esp"}, {{"KYWD", 0x00000800, std::string_view{"Other\0", 6}}});
  const auto last = make_plugin("C.esp", {"Base.esm", "A.esp", "B.esp"}, {{"KYWD", 0x00000800, std::string_view{"Other\0", 6}}});
  const std::vector<const fo4::Plugin*> load_order{&base, &first, &middle, &last};
  const auto found = fo4::find_identical_to_previous_override(load_order, 3);
  ASSERT_EQ(found.size(), 1u);
  EXPECT_EQ(found[0].previous.filename(), "B.esp");
}
TEST(Itpo, IndexOutOfRangeIsRefused) {
  const auto base = make_plugin("Base.esm", {}, {{"KYWD", 0x000800, std::string_view{"Item\0", 5}}});
  const auto first = make_plugin("A.esp", {"Base.esm"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
  auto second = make_plugin("B.esp", {"Base.esm", "A.esp"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
  const std::vector<const fo4::Plugin*> load_order{&base, &first, &second};
  EXPECT_TRUE(fo4::find_identical_to_previous_override(load_order, 3).empty());
  EXPECT_EQ(fo4::remove_identical_to_previous_override(second, load_order, 3), 0u);
}
TEST(Itpo, NullLoadOrderEntryIsSkippedWhenLookingForHolder) {
  const auto base = make_plugin("Base.esm", {}, {{"KYWD", 0x000800, std::string_view{"Item\0", 5}}});
  const auto first = make_plugin("A.esp", {"Base.esm"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
  const auto second = make_plugin("B.esp", {"Base.esm", "A.esp"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
  const std::vector<const fo4::Plugin*> load_order{&base, &first, nullptr, &second};
  const auto found = fo4::find_identical_to_previous_override(load_order, 3);
  ASSERT_EQ(found.size(), 1u);
  EXPECT_EQ(found[0].previous.filename(), "A.esp");
}
TEST(Itpo, OwnerAbsentFromLoadOrderIsRefused) {
  const auto first = make_plugin("A.esp", {"Base.esm"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
  const auto second = make_plugin("B.esp", {"Base.esm", "A.esp"}, {{"KYWD", 0x00000800, std::string_view{"Changed\0", 8}}});
  const std::vector<const fo4::Plugin*> load_order{&first, &second};
  EXPECT_TRUE(fo4::find_identical_to_previous_override(load_order, 1).empty());
}
TEST(Itpo, NewRecordWithOwnKeyIsNotReported) {
  const auto first = make_plugin("A.esp", {}, {{"KYWD", 0x000800, std::string_view{"Changed\0", 8}}});
  const auto second = make_plugin("B.esp", {}, {{"KYWD", 0x000800, std::string_view{"Changed\0", 8}}});
  const std::vector<const fo4::Plugin*> load_order{&first, &second};
  EXPECT_TRUE(fo4::find_identical_to_previous_override(load_order, 1).empty());
}
namespace {
std::vector<std::byte> plugin_bytes(std::initializer_list<std::string_view> masters, std::string_view editor_id, std::uint32_t form_id) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto master : masters) {
    std::vector<std::byte> name;
    for (const char ch : master) name.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    name.push_back(std::byte{0});
    fo4::test::write_subrecord(out, "MAST", name);
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "KYWD", 0);
  const auto record = fo4::test::begin_record(out, "KYWD", 0, form_id);
  fo4::test::write_subrecord(out, "EDID", editor_id);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
std::string write_file(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
  std::ofstream(path, std::ios::binary) .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  const auto text = path.u8string();
  return {text.begin(), text.end()};
}
std::vector<std::string> take(char** strings, size_t count) {
  std::vector<std::string> out(strings, strings + count);
  radicle_free_string_array(strings, count);
  return out;
}
}
TEST(CApiItpo, ReportsAndRemovesIdenticalToPreviousOverride) {
  const auto root = std::filesystem::temp_directory_path() / ("radicle_c_itpo_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::create_directories(root);
  const auto base = write_file(root / "Base.esm", plugin_bytes({}, std::string_view{"Item\0", 5}, 0x000800));
  const auto first = write_file(root / "A.esp", plugin_bytes({"Base.esm"}, std::string_view{"Changed\0", 8}, 0x00000800));
  const auto second = write_file(root / "B.esp", plugin_bytes({"Base.esm", "A.esp"}, std::string_view{"Changed\0", 8}, 0x00000800));
  const char* paths[] = {base.c_str(), first.c_str(), second.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 3, &env), RADICLE_STATUS_OK) << radicle_last_error();
  char** strings = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_env_identical_to_previous_override(env, "B.esp", 0, &strings, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take(strings, count), std::vector<std::string>{"000800:Base.esm\tKYWD\tA.esp"});
  radicle_plugin* patch = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(second.c_str(), &patch), RADICLE_STATUS_OK) << radicle_last_error();
  size_t removed = 0;
  ASSERT_EQ(radicle_plugin_remove_identical_to_previous_override(patch, env, &removed), RADICLE_STATUS_OK);
  EXPECT_EQ(removed, 1u);
  ASSERT_EQ(radicle_plugin_collect_form_keys(patch, &strings, &count), RADICLE_STATUS_OK);
  const auto keys = take(strings, count);
  EXPECT_EQ(std::find(keys.begin(), keys.end(), std::string{"000800:Base.esm"}), keys.end());
  EXPECT_EQ(radicle_env_identical_to_previous_override(env, "Missing.esp", 0, &strings, &count), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_env_identical_to_previous_override(nullptr, "B.esp", 0, &strings, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_remove_identical_to_previous_override(nullptr, env, &removed), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_plugin_destroy(patch);
  radicle_env_destroy(env);
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
}
}  // namespace sec_test_itpo
