#include "fo4/forms/activator_records.hpp"
#include "fo4/forms/definition_records.hpp"
#include "fo4/forms/gameplay_definitions.hpp"
#include "fo4/forms/manager_records.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "typed_record_testing.hpp"

#include <gtest/gtest.h>

#include <variant>

namespace typed_activator {

namespace {

using fo4::test::ByteWriter;
using fo4::test::expect_same_subrecords;
using fo4::test::typed_key;
using fo4::test::typed_link;
using fo4::test::typed_plugin;
using fo4::test::typed_zstr;

std::vector<std::byte> bounds() {
  ByteWriter w;
  for (const int v : {-10, -20, -30, 10, 20, 30}) w.u16(static_cast<std::uint16_t>(v));
  return w.bytes;
}

std::vector<std::byte> dest_header() {
  ByteWriter w;
  w.i32(250);
  w.u8(2);
  w.u8(1);
  w.u8(7);
  w.u8(9);
  return w.bytes;
}

std::vector<std::byte> dstd(std::uint8_t percent, std::uint32_t explosion) {
  ByteWriter w;
  w.u8(percent);
  w.u8(1);
  w.u8(2);
  w.u8(3);
  w.i32(-4);
  w.u32(explosion);
  w.u32(0);
  w.i32(5);
  return w.bytes;
}

std::vector<std::byte> float_bytes(float value) {
  ByteWriter w;
  w.f32(value);
  return w.bytes;
}

std::vector<std::byte> one_byte(std::uint8_t value) {
  ByteWriter w;
  w.u8(value);
  return w.bytes;
}

std::vector<std::byte> property() {
  ByteWriter w;
  w.u32(0x801);
  w.f32(1.5F);
  return w.bytes;
}

std::vector<fo4::test::TypedSub> full_mstt() {
  return {{"EDID", typed_zstr("TestMoveable")},
          {"VMAD", {std::byte{6}, std::byte{0}, std::byte{2}, std::byte{0}, std::byte{0}, std::byte{0}}},
          {"OBND", bounds()},
          {"PTRN", typed_link(0x801)},
          {"FULL", typed_zstr("Moveable")},
          {"MODL", typed_zstr("Meshes\\Moveable.nif")},
          {"MODT", {std::byte{1}, std::byte{2}}},
          {"MODC", float_bytes(0.5F)},
          {"MODS", typed_link(0x802)},
          {"MODF", one_byte(3)},
          {"DEST", dest_header()},
          {"DAMC", [] { ByteWriter w; w.u32(0x803); w.u32(12); return w.bytes; }()},
          {"DSTD", dstd(100, 0x804)},
          {"DSTF", {}},
          {"DSTD", dstd(50, 0)},
          {"DSTA", typed_zstr("Break")},
          {"DMDL", typed_zstr("Meshes\\Broken.nif")},
          {"DMDT", {std::byte{4}}},
          {"DMDC", float_bytes(0.25F)},
          {"DMDS", typed_link(0x805)},
          {"DSTF", {}},
          {"KSIZ", [] { ByteWriter w; w.u32(2); return w.bytes; }()},
          {"KWDA", [] { ByteWriter w; w.u32(0x806); w.u32(0x807); return w.bytes; }()},
          {"PRPS", property()},
          {"DATA", one_byte(0)},
          {"SNAM", typed_link(0x808)}};
}

}  // namespace

TEST(ActivatorRecords, MoveableStaticDecodesEveryField) {
  const auto plugin = typed_plugin("MSTT", full_mstt());
  const auto mstt = fo4::forms::decode_moveable_static(plugin, typed_key());

  EXPECT_EQ(mstt.editor_id, "TestMoveable");
  ASSERT_TRUE(mstt.script_data.has_value());
  EXPECT_EQ(mstt.script_data->size(), 6u);
  ASSERT_TRUE(mstt.bounds.has_value());
  EXPECT_EQ(mstt.bounds->values[0], -10);
  EXPECT_EQ(mstt.bounds->values[5], 30);
  EXPECT_EQ(mstt.preview_transform, fo4::FormKey::parse("000801:Patch.esp"));
  ASSERT_TRUE(mstt.full_name.has_value());
  EXPECT_EQ(mstt.full_name->inline_text(), "Moveable");

  ASSERT_TRUE(mstt.model.has_value());
  EXPECT_EQ(mstt.model->path, "Meshes\\Moveable.nif");
  EXPECT_EQ(mstt.model->texture_data->size(), 2u);
  EXPECT_EQ(mstt.model->color_remapping, 0.5F);
  EXPECT_EQ(mstt.model->material_swap, fo4::FormKey::parse("000802:Patch.esp"));
  EXPECT_EQ(mstt.model->flags, 3u);

  ASSERT_TRUE(mstt.destructible.has_value());
  const auto& dest = *mstt.destructible;
  EXPECT_EQ(dest.health, 250);
  EXPECT_EQ(dest.stage_count, 2u);
  EXPECT_EQ(dest.flags, 1u);
  EXPECT_EQ(dest.reserved[1], 9u);
  ASSERT_TRUE(dest.resistances.has_value());
  ASSERT_EQ(dest.resistances->size(), 1u);
  EXPECT_EQ((*dest.resistances)[0].damage_type, fo4::FormKey::parse("000803:Patch.esp"));
  EXPECT_EQ((*dest.resistances)[0].value, 12u);
  ASSERT_EQ(dest.stages.size(), 2u);
  EXPECT_EQ(dest.stages[0].data.health_percent, 100u);
  EXPECT_EQ(dest.stages[0].data.self_damage_per_second, -4);
  EXPECT_EQ(dest.stages[0].data.explosion, fo4::FormKey::parse("000804:Patch.esp"));
  EXPECT_TRUE(dest.stages[0].data.debris.owner().empty());
  EXPECT_EQ(dest.stages[0].data.debris_count, 5);
  EXPECT_FALSE(dest.stages[0].model.has_value());
  EXPECT_EQ(dest.stages[1].sequence_name, "Break");
  ASSERT_TRUE(dest.stages[1].model.has_value());
  EXPECT_EQ(dest.stages[1].model->path, "Meshes\\Broken.nif");
  EXPECT_EQ(dest.stages[1].model->color_remapping, 0.25F);
  EXPECT_EQ(dest.stages[1].model->material_swap, fo4::FormKey::parse("000805:Patch.esp"));

  ASSERT_TRUE(mstt.keywords.has_value());
  ASSERT_EQ(mstt.keywords->size(), 2u);
  EXPECT_EQ((*mstt.keywords)[1], fo4::FormKey::parse("000807:Patch.esp"));
  ASSERT_TRUE(mstt.properties.has_value());
  ASSERT_EQ(mstt.properties->size(), 1u);
  EXPECT_EQ((*mstt.properties)[0].value, 1.5F);
  EXPECT_EQ(mstt.on_local_map, 0u);
  EXPECT_EQ(mstt.looping_sound, fo4::FormKey::parse("000808:Patch.esp"));
}

TEST(ActivatorRecords, MoveableStaticReencodesByteForByte) {
  const auto plugin = typed_plugin("MSTT", full_mstt());
  expect_same_subrecords(plugin, fo4::forms::encode_moveable_static(
                                     plugin, fo4::forms::decode_moveable_static(plugin, typed_key())));
}

TEST(ActivatorRecords, MoveableStaticMinimalRecordReencodes) {
  const auto plugin = typed_plugin("MSTT", {{"EDID", typed_zstr("Bare")}, {"OBND", bounds()}, {"DATA", one_byte(1)}});
  const auto mstt = fo4::forms::decode_moveable_static(plugin, typed_key());
  EXPECT_FALSE(mstt.model.has_value());
  EXPECT_FALSE(mstt.destructible.has_value());
  EXPECT_FALSE(mstt.keywords.has_value());
  EXPECT_FALSE(mstt.looping_sound.has_value());
  expect_same_subrecords(plugin, fo4::forms::encode_moveable_static(plugin, mstt));
}

TEST(ActivatorRecords, MoveableStaticRefusesMalformedRecords) {
  EXPECT_THROW(fo4::forms::decode_moveable_static(typed_plugin("MSTT", {{"EDID", typed_zstr("NoData")}}), typed_key()),
               fo4::forms::TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_moveable_static(
                   typed_plugin("MSTT", {{"OBND", {std::byte{1}}}, {"DATA", one_byte(1)}}), typed_key()),
               fo4::forms::TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_moveable_static(
                   typed_plugin("MSTT", {{"DATA", one_byte(1)}, {"SNAM", typed_link(0x801)}, {"MODL", typed_zstr("x")}}),
                   typed_key()),
               fo4::forms::TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_moveable_static(
                   typed_plugin("MSTT", {{"KSIZ", [] { ByteWriter w; w.u32(2); return w.bytes; }()},
                                         {"KWDA", typed_link(0x801)},
                                         {"DATA", one_byte(1)}}),
                   typed_key()),
               fo4::forms::TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_moveable_static(typed_plugin("TACT", {{"EDID", typed_zstr("X")}}), typed_key()),
               fo4::forms::TypedRecordError);
}

TEST(ActivatorRecords, TalkingActivatorDecodesAndReencodes) {
  const std::vector<fo4::test::TypedSub> subs{{"EDID", typed_zstr("TestTalker")},
                                              {"OBND", bounds()},
                                              {"FULL", typed_zstr("Talker")},
                                              {"MODL", typed_zstr("Meshes\\Talker.nif")},
                                              {"MODT", {std::byte{9}}},
                                              {"PNAM", {std::byte{255}, std::byte{0}, std::byte{0}, std::byte{0}}},
                                              {"SNAM", typed_link(0x801)},
                                              {"FNAM", {std::byte{1}, std::byte{0}}},
                                              {"VNAM", typed_link(0x802)}};
  const auto plugin = typed_plugin("TACT", subs);
  const auto tact = fo4::forms::decode_talking_activator(plugin, typed_key());
  EXPECT_EQ(tact.editor_id, "TestTalker");
  EXPECT_EQ(tact.full_name->inline_text(), "Talker");
  EXPECT_EQ(tact.model->path, "Meshes\\Talker.nif");
  EXPECT_EQ(tact.unknown_pnam.size(), 4u);
  EXPECT_EQ(tact.unknown_fnam.size(), 2u);
  EXPECT_EQ(tact.looping_sound, fo4::FormKey::parse("000801:Patch.esp"));
  EXPECT_EQ(tact.voice_type, fo4::FormKey::parse("000802:Patch.esp"));
  expect_same_subrecords(plugin, fo4::forms::encode_talking_activator(plugin, tact));
}

TEST(ActivatorRecords, TalkingActivatorWithoutVoiceTypeRoundTrips) {
  const std::vector<fo4::test::TypedSub> subs{{"EDID", typed_zstr("Silent")},
                                              {"OBND", bounds()},
                                              {"PNAM", {std::byte{0}, std::byte{0}, std::byte{0}, std::byte{0}}},
                                              {"FNAM", {std::byte{0}, std::byte{0}}}};
  const auto plugin = typed_plugin("TACT", subs);
  const auto tact = fo4::forms::decode_talking_activator(plugin, typed_key());
  EXPECT_FALSE(tact.voice_type.has_value());
  expect_same_subrecords(plugin, fo4::forms::encode_talking_activator(plugin, tact));
  EXPECT_THROW(fo4::forms::decode_talking_activator(typed_plugin("TACT", {{"EDID", typed_zstr("X")}}), typed_key()),
               fo4::forms::TypedRecordError);
}

}  // namespace typed_activator

namespace typed_definition {

namespace {

using fo4::FormKey;
using fo4::forms::TypedRecordError;
using fo4::test::ByteWriter;
using fo4::test::expect_same_subrecords;
using fo4::test::typed_key;
using fo4::test::typed_link;
using fo4::test::typed_plugin;
using fo4::test::typed_zstr;

std::vector<std::byte> u32_bytes(std::uint32_t value) {
  ByteWriter w;
  w.u32(value);
  return w.bytes;
}

std::vector<std::byte> float_bytes(float value) {
  ByteWriter w;
  w.f32(value);
  return w.bytes;
}

std::vector<std::byte> bounds() {
  ByteWriter w;
  for (const int v : {-1, -2, -3, 1, 2, 3}) w.u16(static_cast<std::uint16_t>(v));
  return w.bytes;
}

FormKey key(const char* text) { return FormKey::parse(text); }

}  // namespace

TEST(DefinitionRecords, PackInDecodesAndReencodes) {
  const auto plugin = typed_plugin("PKIN", {{"EDID", typed_zstr("TestPack")},
                                            {"OBND", bounds()},
                                            {"FLTR", typed_zstr("Pack-Ins\\Test")},
                                            {"CNAM", typed_link(0x801)},
                                            {"VNAM", u32_bytes(7)}});
  const auto pkin = fo4::forms::decode_pack_in(plugin, typed_key());
  EXPECT_EQ(pkin.editor_id, "TestPack");
  EXPECT_EQ(pkin.bounds->values[2], -3);
  EXPECT_EQ(pkin.filter, "Pack-Ins\\Test");
  EXPECT_EQ(pkin.cell, key("000801:Patch.esp"));
  EXPECT_EQ(pkin.version, 7u);
  expect_same_subrecords(plugin, fo4::forms::encode_pack_in(plugin, pkin));
}

TEST(DefinitionRecords, PackInWithoutEditorIdOrBoundsRoundTrips) {
  const auto plugin = typed_plugin("PKIN", {{"CNAM", typed_link(0x801)}, {"VNAM", u32_bytes(1)}});
  const auto pkin = fo4::forms::decode_pack_in(plugin, typed_key());
  EXPECT_TRUE(pkin.editor_id.empty());
  EXPECT_FALSE(pkin.bounds.has_value());
  EXPECT_FALSE(pkin.filter.has_value());
  expect_same_subrecords(plugin, fo4::forms::encode_pack_in(plugin, pkin));
  EXPECT_THROW(fo4::forms::decode_pack_in(typed_plugin("PKIN", {{"VNAM", u32_bytes(1)}, {"CNAM", typed_link(1)}}),
                                          typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_pack_in(typed_plugin("PKIN", {{"OBND", {std::byte{1}}}}), typed_key()),
               TypedRecordError);
}

TEST(DefinitionRecords, DualCastDataDecodesAndReencodes) {
  ByteWriter data;
  data.u32(0x801);
  data.u32(0x802);
  data.u32(0);
  data.u32(0x803);
  data.u32(0x804);
  data.u32(5);
  const auto plugin = typed_plugin("DUAL", {{"EDID", typed_zstr("TestDual")}, {"OBND", bounds()}, {"DATA", data.bytes}});
  const auto dual = fo4::forms::decode_dual_cast_data(plugin, typed_key());
  EXPECT_EQ(dual.projectile, key("000801:Patch.esp"));
  EXPECT_EQ(dual.explosion, key("000802:Patch.esp"));
  EXPECT_TRUE(dual.effect_shader.owner().empty());
  EXPECT_EQ(dual.hit_effect_art, key("000803:Patch.esp"));
  EXPECT_EQ(dual.impact_data_set, key("000804:Patch.esp"));
  EXPECT_EQ(dual.inherit_scale, 5u);
  expect_same_subrecords(plugin, fo4::forms::encode_dual_cast_data(plugin, dual));
}

TEST(DefinitionRecords, DualCastDataRefusesBadData) {
  EXPECT_THROW(fo4::forms::decode_dual_cast_data(typed_plugin("DUAL", {{"EDID", typed_zstr("X")}}), typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_dual_cast_data(typed_plugin("DUAL", {{"DATA", u32_bytes(1)}}), typed_key()),
               TypedRecordError);
}

TEST(DefinitionRecords, SoundKeywordMappingDecodesAndReencodes) {
  ByteWriter rnam_a;
  rnam_a.u32(2);
  rnam_a.u32(0x806);
  ByteWriter rnam_b;
  rnam_b.u32(1);
  rnam_b.u32(0);
  const auto plugin = typed_plugin("KSSM", {{"EDID", typed_zstr("TestMapping")},
                                            {"DNAM", typed_link(0x801)},
                                            {"ENAM", typed_link(0x802)},
                                            {"VNAM", typed_link(0x803)},
                                            {"TNAM", float_bytes(2.5F)},
                                            {"KNAM", typed_link(0x804)},
                                            {"KNAM", typed_link(0x805)},
                                            {"RNAM", rnam_a.bytes},
                                            {"RNAM", rnam_b.bytes}});
  const auto kssm = fo4::forms::decode_sound_keyword_mapping(plugin, typed_key());
  EXPECT_EQ(kssm.primary_descriptor, key("000801:Patch.esp"));
  EXPECT_EQ(kssm.exterior_tail, key("000802:Patch.esp"));
  EXPECT_EQ(kssm.vats_descriptor, key("000803:Patch.esp"));
  EXPECT_EQ(kssm.vats_threshold, 2.5F);
  ASSERT_EQ(kssm.keywords.size(), 2u);
  EXPECT_EQ(kssm.keywords[1], key("000805:Patch.esp"));
  ASSERT_EQ(kssm.sounds.size(), 2u);
  EXPECT_EQ(kssm.sounds[0].reverb_class, 2u);
  EXPECT_EQ(kssm.sounds[0].descriptor, key("000806:Patch.esp"));
  EXPECT_TRUE(kssm.sounds[1].descriptor.owner().empty());
  expect_same_subrecords(plugin, fo4::forms::encode_sound_keyword_mapping(plugin, kssm));
}

TEST(DefinitionRecords, SoundKeywordMappingWithoutEditorIdOrSoundsRoundTrips) {
  const auto plugin = typed_plugin("KSSM", {{"DNAM", typed_link(0x801)}, {"KNAM", typed_link(0x802)}});
  const auto kssm = fo4::forms::decode_sound_keyword_mapping(plugin, typed_key());
  EXPECT_TRUE(kssm.editor_id.empty());
  EXPECT_TRUE(kssm.sounds.empty());
  expect_same_subrecords(plugin, fo4::forms::encode_sound_keyword_mapping(plugin, kssm));
  EXPECT_THROW(fo4::forms::decode_sound_keyword_mapping(
                   typed_plugin("KSSM", {{"DNAM", typed_link(1)}, {"RNAM", u32_bytes(1)}}), typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_sound_keyword_mapping(
                   typed_plugin("KSSM", {{"RNAM", ByteWriter{}.bytes}, {"KNAM", typed_link(1)}}), typed_key()),
               TypedRecordError);
}

TEST(DefinitionRecords, CollisionLayerDecodesAndReencodes) {
  ByteWriter cnam;
  cnam.u32(0x801);
  cnam.u32(0x802);
  const auto plugin = typed_plugin("COLL", {{"EDID", typed_zstr("TestLayer")},
                                            {"DESC", typed_zstr("A layer")},
                                            {"BNAM", u32_bytes(9)},
                                            {"FNAM", {std::byte{10}, std::byte{20}, std::byte{30}, std::byte{0}}},
                                            {"GNAM", u32_bytes(3)},
                                            {"MNAM", typed_zstr("TEST")},
                                            {"INTV", u32_bytes(4)},
                                            {"CNAM", cnam.bytes}});
  const auto coll = fo4::forms::decode_collision_layer(plugin, typed_key());
  EXPECT_EQ(coll.description->inline_text(), "A layer");
  EXPECT_EQ(coll.index, 9u);
  EXPECT_EQ(coll.debug_color[2], 30u);
  EXPECT_EQ(coll.flags, 3u);
  EXPECT_EQ(coll.name, "TEST");
  EXPECT_EQ(coll.interactables_count, 4u);
  ASSERT_TRUE(coll.collides_with.has_value());
  ASSERT_EQ(coll.collides_with->size(), 2u);
  EXPECT_EQ((*coll.collides_with)[1], key("000802:Patch.esp"));
  expect_same_subrecords(plugin, fo4::forms::encode_collision_layer(plugin, coll));
}

TEST(DefinitionRecords, CollisionLayerWithoutCollidesWithRoundTrips) {
  const auto plugin = typed_plugin("COLL", {{"EDID", typed_zstr("Alone")},
                                            {"DESC", typed_zstr("")},
                                            {"BNAM", u32_bytes(1)},
                                            {"FNAM", {std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}}},
                                            {"GNAM", u32_bytes(0)},
                                            {"MNAM", typed_zstr("ALONE")},
                                            {"INTV", u32_bytes(0)}});
  const auto coll = fo4::forms::decode_collision_layer(plugin, typed_key());
  EXPECT_FALSE(coll.collides_with.has_value());
  expect_same_subrecords(plugin, fo4::forms::encode_collision_layer(plugin, coll));
  EXPECT_THROW(fo4::forms::decode_collision_layer(typed_plugin("COLL", {{"EDID", typed_zstr("X")}}), typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_collision_layer(
                   typed_plugin("COLL", {{"BNAM", u32_bytes(1)},
                                         {"FNAM", {std::byte{1}}},
                                         {"GNAM", u32_bytes(0)},
                                         {"MNAM", typed_zstr("X")},
                                         {"INTV", u32_bytes(0)}}),
                   typed_key()),
               TypedRecordError);
}

TEST(DefinitionRecords, MovementTypeKeepsEverySpeedLayout) {
  for (const std::size_t size : {40u, 44u, 68u, 112u}) {
    ByteWriter sped_words;
    for (std::size_t i = 0; i < size / 4; ++i) sped_words.f32(static_cast<float>(i + 1));
    const auto sped = sped_words.bytes;
    ByteWriter inam;
    inam.f32(1.0F);
    inam.f32(2.0F);
    inam.f32(3.0F);
    const auto plugin = typed_plugin("MOVT", {{"EDID", typed_zstr("TestMove")},
                                              {"MNAM", typed_zstr("Walk")},
                                              {"SPED", sped},
                                              {"INAM", inam.bytes},
                                              {"JNAM", float_bytes(4.0F)},
                                              {"LNAM", float_bytes(0.1F)}});
    const auto movt = fo4::forms::decode_movement_type(plugin, typed_key());
    EXPECT_EQ(movt.name, "Walk");
    ASSERT_TRUE(movt.speeds.has_value());
    EXPECT_EQ(movt.speeds->left.walk, size == 112u ? 2.0F : 1.0F);
    EXPECT_EQ(movt.speeds->left.run, size == 112u ? 3.0F : 2.0F);
    EXPECT_EQ(movt.speeds->back.run, size == 112u ? 15.0F : 8.0F);
    if (size == 112u) {
      EXPECT_EQ(movt.speeds->left.standing, 1.0F);
      EXPECT_EQ(movt.speeds->yaw.sprint, 28.0F);
    }
    if (size == 44u) {
      EXPECT_EQ(movt.speeds->unknown_angles[0], 11.0F);
    }
    if (size == 68u) {
      EXPECT_EQ(movt.speeds->yaw.run, 14.0F);
      EXPECT_EQ(movt.speeds->unknown_angles[2], 17.0F);
    }
    EXPECT_EQ(movt.anim_change_thresholds->movement_speed, 2.0F);
    EXPECT_EQ(movt.float_height, 4.0F);
    EXPECT_EQ(movt.flight_angle_gain, 0.1F);
    expect_same_subrecords(plugin, fo4::forms::encode_movement_type(plugin, movt));
  }
}

TEST(DefinitionRecords, MovementTypeMinimalAndMalformed) {
  const auto plugin = typed_plugin("MOVT", {{"EDID", typed_zstr("Bare")}, {"MNAM", typed_zstr("Bare")}});
  const auto movt = fo4::forms::decode_movement_type(plugin, typed_key());
  EXPECT_FALSE(movt.speeds.has_value());
  EXPECT_FALSE(movt.anim_change_thresholds.has_value());
  expect_same_subrecords(plugin, fo4::forms::encode_movement_type(plugin, movt));
  EXPECT_THROW(fo4::forms::decode_movement_type(typed_plugin("MOVT", {{"INAM", u32_bytes(1)}}), typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_movement_type(
                   typed_plugin("MOVT", {{"SPED", std::vector<std::byte>(48)}}), typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_movement_type(
                   typed_plugin("MOVT", {{"LNAM", float_bytes(1.0F)}, {"JNAM", float_bytes(1.0F)}}), typed_key()),
               TypedRecordError);
}

TEST(DefinitionRecords, ClassDecodesAndReencodes) {
  ByteWriter prps;
  prps.u32(0x801);
  prps.f32(2.0F);
  ByteWriter data;
  data.u32(0x01020304);
  data.f32(0.15F);
  const auto plugin = typed_plugin("CLAS", {{"EDID", typed_zstr("TestClass")},
                                            {"FULL", typed_zstr("Test Class")},
                                            {"DESC", typed_zstr("About")},
                                            {"ICON", typed_zstr("icon.dds")},
                                            {"PRPS", prps.bytes},
                                            {"DATA", data.bytes}});
  const auto clas = fo4::forms::decode_class(plugin, typed_key());
  EXPECT_EQ(clas.full_name->inline_text(), "Test Class");
  EXPECT_EQ(clas.description->inline_text(), "About");
  EXPECT_EQ(clas.icon, "icon.dds");
  ASSERT_TRUE(clas.properties.has_value());
  EXPECT_EQ((*clas.properties)[0].value, 2.0F);
  EXPECT_EQ(clas.unknown[0], 4u);
  EXPECT_EQ(clas.bleedout_default, 0.15F);
  expect_same_subrecords(plugin, fo4::forms::encode_class(plugin, clas));
}

TEST(DefinitionRecords, ClassWithoutFullNameOrPropertiesRoundTrips) {
  ByteWriter data;
  data.u32(0);
  data.f32(0.0F);
  const auto plugin = typed_plugin("CLAS", {{"EDID", typed_zstr("Plain")}, {"DESC", typed_zstr("")}, {"DATA", data.bytes}});
  const auto clas = fo4::forms::decode_class(plugin, typed_key());
  EXPECT_FALSE(clas.full_name.has_value());
  EXPECT_FALSE(clas.properties.has_value());
  expect_same_subrecords(plugin, fo4::forms::encode_class(plugin, clas));
  EXPECT_THROW(fo4::forms::decode_class(typed_plugin("CLAS", {{"EDID", typed_zstr("X")}}), typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_class(typed_plugin("CLAS", {{"DATA", u32_bytes(1)}}), typed_key()),
               TypedRecordError);
}

TEST(DefinitionRecords, AssociationTypeDecodesAndReencodes) {
  const auto plugin = typed_plugin("ASTP", {{"EDID", typed_zstr("TestAssoc")},
                                            {"MPRT", typed_zstr("Father")},
                                            {"FPRT", typed_zstr("Mother")},
                                            {"MCHT", typed_zstr("Son")},
                                            {"FCHT", typed_zstr("Daughter")},
                                            {"DATA", u32_bytes(1)}});
  const auto astp = fo4::forms::decode_association_type(plugin, typed_key());
  EXPECT_EQ(astp.male_parent_title, "Father");
  EXPECT_EQ(astp.female_child_title, "Daughter");
  EXPECT_EQ(astp.flags, 1u);
  expect_same_subrecords(plugin, fo4::forms::encode_association_type(plugin, astp));
}

TEST(DefinitionRecords, AssociationTypeWithPartialTitlesRoundTrips) {
  const auto plugin = typed_plugin("ASTP", {{"EDID", typed_zstr("Partial")},
                                            {"MPRT", typed_zstr("Boss")},
                                            {"FPRT", typed_zstr("Boss")},
                                            {"DATA", u32_bytes(0)}});
  const auto astp = fo4::forms::decode_association_type(plugin, typed_key());
  EXPECT_FALSE(astp.male_child_title.has_value());
  expect_same_subrecords(plugin, fo4::forms::encode_association_type(plugin, astp));
  EXPECT_THROW(fo4::forms::decode_association_type(typed_plugin("ASTP", {{"EDID", typed_zstr("X")}}), typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_association_type(
                   typed_plugin("ASTP", {{"FCHT", typed_zstr("a")}, {"MPRT", typed_zstr("b")}, {"DATA", u32_bytes(0)}}),
                   typed_key()),
               TypedRecordError);
}

}  // namespace typed_definition

namespace typed_gameplay_definitions {

namespace {

using fo4::FormKey;
using fo4::forms::TypedRecordError;
using fo4::test::ByteWriter;
using fo4::test::expect_same_subrecords;
using fo4::test::typed_key;
using fo4::test::typed_link;
using fo4::test::typed_plugin;
using fo4::test::typed_zstr;

std::vector<std::byte> words(std::initializer_list<std::uint32_t> values) {
  ByteWriter w;
  for (const auto value : values) w.u32(value);
  return w.bytes;
}

std::vector<std::byte> floats(std::initializer_list<float> values) {
  ByteWriter w;
  for (const auto value : values) w.f32(value);
  return w.bytes;
}

FormKey key(const char* text) { return FormKey::parse(text); }

}  // namespace

TEST(GameplayDefinitions, ActionDecodesAndReencodes) {
  const auto plugin = typed_plugin("AACT", {{"EDID", typed_zstr("TestAction")},
                                            {"CNAM", {std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}}},
                                            {"DNAM", typed_zstr("notes")},
                                            {"TNAM", words({5})},
                                            {"DATA", typed_link(0x801)},
                                            {"FULL", typed_zstr("Action")}});
  const auto aact = fo4::forms::decode_action(plugin, typed_key());
  EXPECT_EQ((*aact.color)[3], 4u);
  EXPECT_EQ(aact.notes, "notes");
  EXPECT_EQ(aact.type, 5u);
  EXPECT_EQ(aact.attraction_rule, key("000801:Patch.esp"));
  EXPECT_EQ(aact.full_name->inline_text(), "Action");
  expect_same_subrecords(plugin, fo4::forms::encode_action(plugin, aact));
}

TEST(GameplayDefinitions, ActionWithOnlyAnEditorIdRoundTrips) {
  const auto plugin = typed_plugin("AACT", {{"EDID", typed_zstr("Stub")}});
  expect_same_subrecords(plugin, fo4::forms::encode_action(plugin, fo4::forms::decode_action(plugin, typed_key())));
  EXPECT_THROW(fo4::forms::decode_action(typed_plugin("AACT", {{"CNAM", {std::byte{1}}}}), typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_action(typed_plugin("AACT", {{"TNAM", words({1})}, {"CNAM", words({1})}}), typed_key()),
               TypedRecordError);
}

TEST(GameplayDefinitions, LocationReferenceTypeDecodesAndReencodes) {
  const auto plugin = typed_plugin("LCRT", {{"EDID", typed_zstr("TestLoc")},
                                            {"CNAM", {std::byte{9}, std::byte{8}, std::byte{7}, std::byte{6}}},
                                            {"TNAM", words({2})}});
  const auto lcrt = fo4::forms::decode_location_reference_type(plugin, typed_key());
  EXPECT_EQ((*lcrt.color)[0], 9u);
  EXPECT_EQ(lcrt.type, 2u);
  expect_same_subrecords(plugin, fo4::forms::encode_location_reference_type(plugin, lcrt));
  EXPECT_THROW(fo4::forms::decode_location_reference_type(typed_plugin("LCRT", {{"TNAM", {std::byte{1}}}}), typed_key()),
               TypedRecordError);
}

TEST(GameplayDefinitions, AimModelDecodesAndReencodes) {
  ByteWriter w;
  for (std::size_t i = 0; i < 16; ++i) {
    if (i == 4 || i == 11) {
      w.u32(static_cast<std::uint32_t>(i * 3));
    } else {
      w.f32(static_cast<float>(i) + 0.5F);
    }
  }
  const auto plugin = typed_plugin("AMDL", {{"EDID", typed_zstr("TestAim")}, {"DNAM", w.bytes}});
  const auto amdl = fo4::forms::decode_aim_model(plugin, typed_key());
  EXPECT_EQ(amdl.data->cone_min_angle, 0.5F);
  EXPECT_EQ(amdl.data->cone_decrease_delay_ms, 12u);
  EXPECT_EQ(amdl.data->runaway_recoil_shots, 33u);
  EXPECT_EQ(amdl.data->base_stability, 15.5F);
  expect_same_subrecords(plugin, fo4::forms::encode_aim_model(plugin, amdl));
  EXPECT_THROW(fo4::forms::decode_aim_model(typed_plugin("AMDL", {{"DNAM", words({1})}}), typed_key()),
               TypedRecordError);
}

TEST(GameplayDefinitions, AttractionRuleKeepsReservedBytes) {
  ByteWriter w;
  w.f32(600.0F);
  w.f32(1.0F);
  w.f32(30.0F);
  w.u8(1);
  w.u8(0);
  w.u8(0xAB);
  w.u8(0xCD);
  const auto plugin = typed_plugin("AORU", {{"EDID", typed_zstr("TestRule")}, {"AOR2", w.bytes}});
  const auto aoru = fo4::forms::decode_attraction_rule(plugin, typed_key());
  EXPECT_EQ(aoru.data->radius, 600.0F);
  EXPECT_EQ(aoru.data->reserved[1], 0xCDu);
  expect_same_subrecords(plugin, fo4::forms::encode_attraction_rule(plugin, aoru));
  EXPECT_THROW(fo4::forms::decode_attraction_rule(typed_plugin("AORU", {{"AOR2", words({1})}}), typed_key()),
               TypedRecordError);
}

TEST(GameplayDefinitions, DefaultObjectKeepsUnresolvableIds) {
  const auto plugin = typed_plugin("DFOB", {{"EDID", typed_zstr("TestDefault")}, {"DATA", typed_link(0x801)}});
  const auto resolved = fo4::forms::decode_default_object(plugin, typed_key());
  EXPECT_EQ(resolved.object->key, key("000801:Patch.esp"));
  EXPECT_FALSE(resolved.object->unresolved.has_value());
  expect_same_subrecords(plugin, fo4::forms::encode_default_object(plugin, resolved));

  const auto outside = typed_plugin("DFOB", {{"EDID", typed_zstr("Far")}, {"DATA", typed_link(0x0100080D)}});
  const auto loose = fo4::forms::decode_default_object(outside, typed_key());
  EXPECT_EQ(loose.object->unresolved, 0x0100080Du);
  expect_same_subrecords(outside, fo4::forms::encode_default_object(outside, loose));

  const auto stub = typed_plugin("DFOB", {{"EDID", typed_zstr("Stub")}});
  EXPECT_FALSE(fo4::forms::decode_default_object(stub, typed_key()).object.has_value());
  expect_same_subrecords(stub, fo4::forms::encode_default_object(stub, fo4::forms::decode_default_object(stub, typed_key())));
}

TEST(GameplayDefinitions, DialogViewDecodesAndReencodes) {
  const auto plugin = typed_plugin("DLVW", {{"EDID", typed_zstr("TestView")},
                                            {"QNAM", typed_link(0x801)},
                                            {"BNAM", typed_link(0x802)},
                                            {"ENAM", words({0})},
                                            {"DNAM", {std::byte{7}}}});
  const auto dlvw = fo4::forms::decode_dialog_view(plugin, typed_key());
  EXPECT_EQ(dlvw.quest, key("000801:Patch.esp"));
  EXPECT_EQ(dlvw.branch, key("000802:Patch.esp"));
  EXPECT_EQ(dlvw.unused_dnam->size(), 1u);
  expect_same_subrecords(plugin, fo4::forms::encode_dialog_view(plugin, dlvw));
}

TEST(GameplayDefinitions, DamageTypeFollowsTheFormVersion) {
  const auto indices = typed_plugin("DMGT", {{"EDID", typed_zstr("OldDamage")}, {"DNAM", words({33, 34})}}, 71);
  const auto old_layout = fo4::forms::decode_damage_type(indices, typed_key());
  ASSERT_TRUE(old_layout.actor_value_indices.has_value());
  EXPECT_FALSE(old_layout.damage_types.has_value());
  EXPECT_EQ((*old_layout.actor_value_indices)[1], 34u);
  expect_same_subrecords(indices, fo4::forms::encode_damage_type(indices, old_layout));

  const auto links = typed_plugin("DMGT", {{"EDID", typed_zstr("NewDamage")}, {"DNAM", words({0x801, 0x802, 0, 0x803})}}, 129);
  const auto new_layout = fo4::forms::decode_damage_type(links, typed_key());
  ASSERT_TRUE(new_layout.damage_types.has_value());
  ASSERT_EQ(new_layout.damage_types->size(), 2u);
  EXPECT_EQ((*new_layout.damage_types)[0].spell, key("000802:Patch.esp"));
  EXPECT_TRUE((*new_layout.damage_types)[1].actor_value.owner().empty());
  expect_same_subrecords(links, fo4::forms::encode_damage_type(links, new_layout));

  auto both = new_layout;
  both.actor_value_indices = std::vector<std::uint32_t>{1};
  EXPECT_THROW(fo4::forms::encode_damage_type(links, both), TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_damage_type(typed_plugin("DMGT", {{"DNAM", words({1})}}, 129), typed_key()),
               TypedRecordError);
}

TEST(GameplayDefinitions, EquipTypeKeepsTheNoneActorValue) {
  const auto plugin = typed_plugin("EQUP", {{"EDID", typed_zstr("TestEquip")},
                                            {"PNAM", words({0x801, 0x802})},
                                            {"DATA", words({3})},
                                            {"ANAM", words({0xFFFFFFFF})}});
  const auto equp = fo4::forms::decode_equip_type(plugin, typed_key());
  ASSERT_EQ(equp.slot_parents->size(), 2u);
  EXPECT_EQ(equp.flags, 3u);
  EXPECT_EQ(equp.condition_actor_value->unresolved, 0xFFFFFFFFu);
  expect_same_subrecords(plugin, fo4::forms::encode_equip_type(plugin, equp));

  const auto linked = typed_plugin("EQUP", {{"EDID", typed_zstr("Linked")}, {"DATA", words({0})}, {"ANAM", typed_link(0x801)}});
  const auto linked_value = fo4::forms::decode_equip_type(linked, typed_key());
  EXPECT_FALSE(linked_value.slot_parents.has_value());
  EXPECT_EQ(linked_value.condition_actor_value->key, key("000801:Patch.esp"));
  expect_same_subrecords(linked, fo4::forms::encode_equip_type(linked, linked_value));

  const auto bare = typed_plugin("EQUP", {{"EDID", typed_zstr("Bare")}, {"DATA", words({0})}});
  EXPECT_FALSE(fo4::forms::decode_equip_type(bare, typed_key()).condition_actor_value.has_value());
  EXPECT_THROW(fo4::forms::decode_equip_type(typed_plugin("EQUP", {{"PNAM", {std::byte{1}}}}), typed_key()),
               TypedRecordError);
}

TEST(GameplayDefinitions, PlayerReferenceDecodesAndReencodes) {
  const auto plugin = typed_plugin("PLYR", {{"EDID", typed_zstr("Player")}, {"PLYR", typed_link(0x801)}});
  const auto plyr = fo4::forms::decode_player_reference(plugin, typed_key());
  EXPECT_EQ(plyr.player, key("000801:Patch.esp"));
  expect_same_subrecords(plugin, fo4::forms::encode_player_reference(plugin, plyr));
  EXPECT_THROW(fo4::forms::decode_player_reference(typed_plugin("PLYR", {{"PLYR", {std::byte{1}}}}), typed_key()),
               TypedRecordError);
}

TEST(GameplayDefinitions, RelationshipDecodesAndReencodes) {
  ByteWriter w;
  w.u32(0x801);
  w.u32(0x802);
  w.u8(3);
  w.u8(0x11);
  w.u8(0x22);
  w.u8(0x80);
  w.u32(0x803);
  const auto plugin = typed_plugin("RELA", {{"EDID", typed_zstr("TestRel")}, {"DATA", w.bytes}});
  const auto rela = fo4::forms::decode_relationship(plugin, typed_key());
  EXPECT_EQ(rela.data->parent, key("000801:Patch.esp"));
  EXPECT_EQ(rela.data->rank, 3u);
  EXPECT_EQ(rela.data->unknown[1], 0x22u);
  EXPECT_EQ(rela.data->flags, 0x80u);
  EXPECT_EQ(rela.data->association_type, key("000803:Patch.esp"));
  expect_same_subrecords(plugin, fo4::forms::encode_relationship(plugin, rela));
  EXPECT_THROW(fo4::forms::decode_relationship(typed_plugin("RELA", {{"DATA", words({1, 2})}}), typed_key()),
               TypedRecordError);
}

TEST(GameplayDefinitions, VisualEffectDecodesAndReencodes) {
  const auto plugin = typed_plugin("RFCT", {{"EDID", typed_zstr("TestFx")}, {"DATA", words({0x801, 0, 5})}});
  const auto rfct = fo4::forms::decode_visual_effect(plugin, typed_key());
  EXPECT_EQ(rfct.data->effect_art, key("000801:Patch.esp"));
  EXPECT_TRUE(rfct.data->shader.owner().empty());
  EXPECT_EQ(rfct.data->flags, 5u);
  expect_same_subrecords(plugin, fo4::forms::encode_visual_effect(plugin, rfct));
  EXPECT_THROW(fo4::forms::decode_visual_effect(typed_plugin("RFCT", {{"DATA", words({1})}}), typed_key()),
               TypedRecordError);
}

TEST(GameplayDefinitions, ReferenceGroupAcceptsEveryShape) {
  const auto full = typed_plugin("RFGP", {{"NNAM", typed_zstr("Group")}, {"RNAM", typed_link(0x801)}, {"PNAM", typed_link(0x802)}});
  const auto rfgp = fo4::forms::decode_reference_group(full, typed_key());
  EXPECT_EQ(rfgp.name, "Group");
  EXPECT_EQ(rfgp.reference, key("000801:Patch.esp"));
  EXPECT_EQ(rfgp.pack_in, key("000802:Patch.esp"));
  expect_same_subrecords(full, fo4::forms::encode_reference_group(full, rfgp));

  for (const auto& subs : {std::vector<fo4::test::TypedSub>{}, std::vector<fo4::test::TypedSub>{{"RNAM", typed_link(0x801)}},
                           std::vector<fo4::test::TypedSub>{{"NNAM", typed_zstr("N")}}}) {
    const auto plugin = typed_plugin("RFGP", subs);
    expect_same_subrecords(plugin, fo4::forms::encode_reference_group(plugin, fo4::forms::decode_reference_group(plugin, typed_key())));
  }
  EXPECT_THROW(fo4::forms::decode_reference_group(typed_plugin("RFGP", {{"RNAM", typed_link(1)}, {"NNAM", typed_zstr("N")}}),
                                                  typed_key()),
               TypedRecordError);
}

TEST(GameplayDefinitions, VoiceTypeDecodesAndReencodes) {
  const auto plugin = typed_plugin("VTYP", {{"EDID", typed_zstr("TestVoice")}, {"DNAM", {std::byte{3}}}});
  const auto vtyp = fo4::forms::decode_voice_type(plugin, typed_key());
  EXPECT_EQ(vtyp.flags, 3u);
  expect_same_subrecords(plugin, fo4::forms::encode_voice_type(plugin, vtyp));
  EXPECT_THROW(fo4::forms::decode_voice_type(typed_plugin("VTYP", {{"DNAM", words({1})}}), typed_key()),
               TypedRecordError);
}

TEST(GameplayDefinitions, ZoomDecodesAndReencodes) {
  ByteWriter w;
  w.f32(0.8F);
  w.u32(2);
  w.u32(0x801);
  w.f32(1.0F);
  w.f32(2.0F);
  w.f32(3.0F);
  const auto plugin = typed_plugin("ZOOM", {{"EDID", typed_zstr("TestZoom")}, {"GNAM", w.bytes}});
  const auto zoom = fo4::forms::decode_zoom(plugin, typed_key());
  EXPECT_EQ(zoom.data->fov_mult, 0.8F);
  EXPECT_EQ(zoom.data->overlay, 2u);
  EXPECT_EQ(zoom.data->imagespace_modifier, key("000801:Patch.esp"));
  EXPECT_EQ(zoom.data->camera_offset[2], 3.0F);
  expect_same_subrecords(plugin, fo4::forms::encode_zoom(plugin, zoom));
  EXPECT_THROW(fo4::forms::decode_zoom(typed_plugin("ZOOM", {{"GNAM", floats({1.0F})}}), typed_key()), TypedRecordError);
}

}  // namespace typed_gameplay_definitions

namespace typed_manager {

namespace {

using fo4::FormKey;
using fo4::forms::TypedRecordError;
using fo4::test::ByteWriter;
using fo4::test::expect_same_subrecords;
using fo4::test::typed_key;
using fo4::test::typed_link;
using fo4::test::typed_plugin;
using fo4::test::typed_zstr;

std::vector<std::byte> words(std::initializer_list<std::uint32_t> values) {
  ByteWriter w;
  for (const auto value : values) w.u32(value);
  return w.bytes;
}

std::vector<std::byte> bounds(float first) {
  ByteWriter w;
  for (std::size_t i = 0; i < 6; ++i) w.f32(first + static_cast<float>(i));
  return w.bytes;
}

}  // namespace

TEST(ManagerRecords, NavmeshObstacleManagerKeepsGroupsAndEntries) {
  const auto plugin = typed_plugin("NOCM", {{"INDX", words({1})},
                                            {"DATA", words({10, 11})},
                                            {"DATA", words({12, 13})},
                                            {"INTV", words({2})},
                                            {"INDX", words({3})},
                                            {"INTV", words({4})},
                                            {"NAM1", typed_zstr("Meshes\\a.nif")},
                                            {"INDX", words({5})},
                                            {"INTV", words({6})}});
  const auto nocm = fo4::forms::decode_navmesh_obstacle_manager(plugin, typed_key());
  EXPECT_TRUE(nocm.editor_id.empty());
  ASSERT_EQ(nocm.groups.size(), 2u);
  ASSERT_EQ(nocm.groups[0].entries.size(), 2u);
  EXPECT_EQ(nocm.groups[0].entries[0].index, 1u);
  EXPECT_EQ(nocm.groups[0].entries[0].data.size(), 2u);
  EXPECT_TRUE(nocm.groups[0].entries[1].data.empty());
  EXPECT_EQ(nocm.groups[0].model, "Meshes\\a.nif");
  ASSERT_EQ(nocm.groups[1].entries.size(), 1u);
  EXPECT_FALSE(nocm.groups[1].model.has_value());
  expect_same_subrecords(plugin, fo4::forms::encode_navmesh_obstacle_manager(plugin, nocm));
}

TEST(ManagerRecords, NavmeshObstacleManagerRefusesBadRecords) {
  EXPECT_THROW(fo4::forms::decode_navmesh_obstacle_manager(typed_plugin("NOCM", {{"INDX", words({1})}}), typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_navmesh_obstacle_manager(typed_plugin("NOCM", {{"INTV", words({1})}}), typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_navmesh_obstacle_manager(
                   typed_plugin("NOCM", {{"INDX", words({1})}, {"INTV", words({1})}, {"NAM1", typed_zstr("a")},
                                         {"NAM1", typed_zstr("b")}}),
                   typed_key()),
               TypedRecordError);
  const auto empty = typed_plugin("NOCM", {{"EDID", typed_zstr("NavmeshObstacleCoverManager")}});
  expect_same_subrecords(empty, fo4::forms::encode_navmesh_obstacle_manager(
                                    empty, fo4::forms::decode_navmesh_obstacle_manager(empty, typed_key())));
}

TEST(ManagerRecords, ObjectVisibilityManagerDecodesAndReencodes) {
  const auto plugin = typed_plugin("OVIS", {{"INDX", typed_link(0x801)},
                                            {"DATA", bounds(1.0F)},
                                            {"INDX", typed_link(0x802)},
                                            {"DATA", bounds(-5.0F)}});
  const auto ovis = fo4::forms::decode_object_visibility_manager(plugin, typed_key());
  ASSERT_EQ(ovis.objects.size(), 2u);
  EXPECT_EQ(ovis.objects[0].object, FormKey::parse("000801:Patch.esp"));
  EXPECT_EQ(ovis.objects[0].bounds[5], 6.0F);
  EXPECT_EQ(ovis.objects[1].bounds[0], -5.0F);
  expect_same_subrecords(plugin, fo4::forms::encode_object_visibility_manager(plugin, ovis));
  EXPECT_THROW(fo4::forms::decode_object_visibility_manager(typed_plugin("OVIS", {{"INDX", typed_link(1)}}), typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_object_visibility_manager(
                   typed_plugin("OVIS", {{"INDX", typed_link(1)}, {"DATA", words({1})}}), typed_key()),
               TypedRecordError);
}

}  // namespace typed_manager
