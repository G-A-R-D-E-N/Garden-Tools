#include "fo4/forms/impact_records.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <string_view>
#include <utility>
#include <vector>

namespace {

using fo4::test::ByteWriter;
using Sub = std::pair<std::string_view, std::vector<std::byte>>;

std::vector<std::byte> zstr(std::string_view text) {
  ByteWriter w;
  w.raw(text);
  w.u8(0);
  return w.bytes;
}

std::vector<std::byte> link(std::uint32_t id) {
  ByteWriter w;
  w.u32(id);
  return w.bytes;
}

std::vector<std::byte> ipct_data(std::uint8_t flags = 1, std::uint8_t result = 3) {
  ByteWriter w;
  w.f32(0.25F);
  w.u32(2);
  w.f32(15.0F);
  w.f32(8.0F);
  w.u32(4);
  w.u8(flags);
  w.u8(result);
  w.u8(0);
  w.u8(0);
  return w.bytes;
}

std::vector<std::byte> dodt() {
  ByteWriter w;
  for (const float f : {1.0F, 2.0F, 3.0F, 4.0F, 0.5F, 0.75F, 0.125F}) w.f32(f);
  w.u8(7); 
  w.u8(18);
  w.u8(0);
  w.u8(0);
  w.u8(10);
  w.u8(20);
  w.u8(30);
  w.u8(0);
  return w.bytes;
}

fo4::Plugin make_plugin(std::string_view signature, const std::vector<Sub>& subs) {
  ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  ByteWriter hedr;
  hedr.f32(1.0F);
  hedr.u32(2);
  hedr.u32(0x801);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);

  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, 0x00000800);
  for (const auto& [sig, data] : subs) fo4::test::write_subrecord(out, sig, data);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Patch.esp");
}

const fo4::FormKey k_key = fo4::FormKey::parse("000800:Patch.esp");

}  // namespace

TEST(ImpactRecords, DecodesEveryIpctField) {
  const auto plugin = make_plugin(
      "IPCT", {{"EDID", zstr("TestImpact")},
               {"MODL", zstr("Effects\\Impact.nif")},
               {"MODT", {std::byte{1}, std::byte{2}, std::byte{3}}},
               {"MODC", [] { ByteWriter w; w.f32(0.5F); return w.bytes; }()},
               {"MODS", link(0x807)},
               {"DATA", ipct_data()},
               {"DODT", dodt()},
               {"DNAM", link(0x801)},
               {"ENAM", link(0x802)},
               {"SNAM", link(0x803)},
               {"NAM1", link(0x804)},
               {"NAM2", link(0x805)},
               {"NAM3", link(0x806)},
               {"FNAM", [] { ByteWriter w; w.f32(64.0F); return w.bytes; }()}});

  const auto impact = fo4::forms::decode_impact(plugin, k_key);
  EXPECT_EQ(impact.editor_id, "TestImpact");
  EXPECT_EQ(impact.model, "Effects\\Impact.nif");
  ASSERT_TRUE(impact.model_texture_data.has_value());
  EXPECT_EQ(impact.model_texture_data->size(), 3u);
  EXPECT_EQ(impact.model_color_remapping, 0.5F);
  EXPECT_EQ(impact.material_swap, fo4::FormKey::parse("000807:Patch.esp"));
  EXPECT_EQ(impact.effect_duration, 0.25F);
  EXPECT_EQ(impact.effect_orientation, 2u);
  EXPECT_EQ(impact.angle_threshold, 15.0F);
  EXPECT_EQ(impact.placement_radius, 8.0F);
  EXPECT_EQ(impact.sound_level, 4u);
  EXPECT_EQ(impact.flags, 1u);
  EXPECT_EQ(impact.impact_result, 3u);

  ASSERT_TRUE(impact.decal.has_value());
  EXPECT_EQ(impact.decal->min_width, 1.0F);
  EXPECT_EQ(impact.decal->max_width, 2.0F);
  EXPECT_EQ(impact.decal->min_height, 3.0F);
  EXPECT_EQ(impact.decal->max_height, 4.0F);
  EXPECT_EQ(impact.decal->depth, 0.5F);
  EXPECT_EQ(impact.decal->shininess, 0.75F);
  EXPECT_EQ(impact.decal->parallax_scale, 0.125F);
  EXPECT_EQ(impact.decal->parallax_passes, 7u);
  EXPECT_EQ(impact.decal->flags, 18u);
  EXPECT_EQ(impact.decal->color_red, 10u);
  EXPECT_EQ(impact.decal->color_green, 20u);
  EXPECT_EQ(impact.decal->color_blue, 30u);

  EXPECT_EQ(impact.texture_set, fo4::FormKey::parse("000801:Patch.esp"));
  EXPECT_EQ(impact.secondary_texture_set, fo4::FormKey::parse("000802:Patch.esp"));
  EXPECT_EQ(impact.sound1, fo4::FormKey::parse("000803:Patch.esp"));
  EXPECT_EQ(impact.sound2, fo4::FormKey::parse("000804:Patch.esp"));
  EXPECT_EQ(impact.hazard, fo4::FormKey::parse("000805:Patch.esp"));
  EXPECT_EQ(impact.footstep_explosion, fo4::FormKey::parse("000806:Patch.esp"));
  EXPECT_EQ(impact.footstep_particle_max_distance, 64.0F);
}

TEST(ImpactRecords, OptionalSubrecordsStayAbsent) {
  const auto plugin = make_plugin("IPCT", {{"EDID", zstr("Bare")}, {"DATA", ipct_data()}});
  const auto impact = fo4::forms::decode_impact(plugin, k_key);
  EXPECT_FALSE(impact.model.has_value());
  EXPECT_FALSE(impact.decal.has_value());
  EXPECT_FALSE(impact.texture_set.has_value());
  EXPECT_FALSE(impact.hazard.has_value());
  EXPECT_FALSE(impact.footstep_particle_max_distance.has_value());
}

TEST(ImpactRecords, NullLinkDecodesToEmptyKeyNotAbsent) {
  const auto plugin = make_plugin("IPCT", {{"DATA", ipct_data()}, {"DNAM", link(0)}});
  const auto impact = fo4::forms::decode_impact(plugin, k_key);
  ASSERT_TRUE(impact.texture_set.has_value());
  EXPECT_TRUE(impact.texture_set->owner().empty());
}

TEST(ImpactRecords, IpctRefusesMissingOrMalformedPayloads) {
  EXPECT_THROW(fo4::forms::decode_impact(make_plugin("IPCT", {{"EDID", zstr("X")}}), k_key),
               fo4::forms::ImpactRecordError);

  auto short_data = ipct_data();
  short_data.pop_back();
  EXPECT_THROW(fo4::forms::decode_impact(make_plugin("IPCT", {{"DATA", short_data}}), k_key),
               fo4::forms::ImpactRecordError);

  auto short_dodt = dodt();
  short_dodt.resize(30);
  EXPECT_THROW(
      fo4::forms::decode_impact(make_plugin("IPCT", {{"DATA", ipct_data()}, {"DODT", short_dodt}}),
                                k_key),
      fo4::forms::ImpactRecordError);

  auto short_link = link(0x801);
  short_link.pop_back();
  EXPECT_THROW(fo4::forms::decode_impact(
                   make_plugin("IPCT", {{"DATA", ipct_data()}, {"SNAM", short_link}}), k_key),
               fo4::forms::ImpactRecordError);
}

TEST(ImpactRecords, WrongRecordTypeOrKeyThrows) {
  const auto plugin = make_plugin("IPDS", {{"EDID", zstr("Set")}});
  EXPECT_THROW(fo4::forms::decode_impact(plugin, k_key), fo4::forms::ImpactRecordError);
  EXPECT_THROW(fo4::forms::decode_impact_data_set(plugin, fo4::FormKey::parse("000999:Patch.esp")),
               fo4::forms::ImpactRecordError);
}

TEST(ImpactRecords, IpdsDecodesPnamPairsInOrder) {
  ByteWriter a;
  a.u32(0x801);
  a.u32(0x802);
  ByteWriter b;
  b.u32(0x803);
  b.u32(0x804);
  const auto plugin = make_plugin(
      "IPDS", {{"EDID", zstr("Set")}, {"PNAM", a.bytes}, {"PNAM", b.bytes}});

  const auto set = fo4::forms::decode_impact_data_set(plugin, k_key);
  EXPECT_EQ(set.editor_id, "Set");
  ASSERT_EQ(set.impacts.size(), 2u);
  EXPECT_EQ(set.impacts[0].first, fo4::FormKey::parse("000801:Patch.esp"));
  EXPECT_EQ(set.impacts[0].second, fo4::FormKey::parse("000802:Patch.esp"));
  EXPECT_EQ(set.impacts[1].first, fo4::FormKey::parse("000803:Patch.esp"));
  EXPECT_EQ(set.impacts[1].second, fo4::FormKey::parse("000804:Patch.esp"));
}

TEST(ImpactRecords, IpdsAllowsNoPairsAndRefusesTruncatedPnam) {
  const auto empty = fo4::forms::decode_impact_data_set(make_plugin("IPDS", {}), k_key);
  EXPECT_TRUE(empty.impacts.empty());

  EXPECT_THROW(fo4::forms::decode_impact_data_set(make_plugin("IPDS", {{"PNAM", link(0x801)}}), k_key),
               fo4::forms::ImpactRecordError);
}
