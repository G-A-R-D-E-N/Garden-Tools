#include "object_base_fixture.hpp"

#include "fo4/plugin/field_access.hpp"

#include <initializer_list>
#include <string>

using namespace object_base_fixture;

namespace {

Bytes words(std::initializer_list<std::uint32_t> values) {
  ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}

Bytes half(std::uint16_t value) {
  ByteWriter out;
  out.u16(value);
  return out.bytes;
}

Bytes floats(std::initializer_list<float> values) {
  ByteWriter out;
  for (const auto value : values) out.f32(value);
  return out.bytes;
}

void expect_row(std::string_view signature, std::string_view subrecord, const Bytes& data,
                std::string_view path, std::string_view expected, std::size_t index = 0) {
  SCOPED_TRACE(std::string(path));
  const auto plugin = template_record_plugin(signature, 0x840, {{subrecord, data}});
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000840:Patch.esp"));
  ASSERT_NE(record, nullptr);
  std::string text;
  ASSERT_EQ(fo4::read_record_field(plugin, *record, path, index, text), fo4::FieldStatus::ok);
  EXPECT_EQ(text, expected);
}

}  // namespace

TEST(RemainingRows, TextRowsRead) {
  const auto text = zstr("Radicle text");
  expect_row("DOOR", "ONAM", text, "DOOR\\AlternateTextOpen", "Radicle text");
  expect_row("AMMO", "ONAM", text, "AMMO\\ShortName", "Radicle text");
  expect_row("FLOR", "ATTX", text, "FLOR\\ActivateText", "Radicle text");
  expect_row("ALCH", "DNAM", text, "ALCH\\AddictionName", "Radicle text");
  expect_row("REGN", "RDMP", text, "REGN\\MapName", "Radicle text");
  expect_row("AVIF", "ANAM", text, "AVIF\\Abbreviation", "Radicle text");
  expect_row("MESG", "NNAM", text, "MESG\\ShortTitle", "Radicle text");
  expect_row("RACE", "FMRN", text, "RACE\\FaceMorphName", "Radicle text");
  expect_row("WEAP", "MOD4", text, "WEAP\\FirstPersonModel", "Radicle text");
}

TEST(RemainingRows, NumberRowsRead) {
  expect_row("LVLN", "LLCT", u8_bytes(4), "LVLN\\ListSize", "4");
  expect_row("TERM", "BSIZ", words({3u}), "TERM\\BodyTextCount", "3");
  expect_row("TACT", "FNAM", half(7), "TACT\\UnknownFnam", "7");
  expect_row("INFO", "INTV", words({2u}), "INFO\\UnknownIntv", "2");
  expect_row("SMQN", "QNAM", words({6u}), "SMQN\\QuestCount", "6");
  expect_row("SNDR", "ITMC", words({8u}), "SNDR\\ItemCount", "8");
  expect_row("COBJ", "NAM2", words({9u}), "COBJ\\UnusedNam2", "9");
  expect_row("SCCO", "VNAM", words({1u}), "SCCO\\UnknownVnam", "1");
  expect_row("WATR", "GNAM", words({1u, 2u, 3u}), "WATR\\Unused3", "3");
  expect_row("ANIO", "MODC", floats({0.5f}), "ANIO\\ColorRemappingIndex", "0.5");
  expect_row("MSTT", "MODC", floats({0.25f}), "MSTT\\ColorRemappingIndex", "0.25");
  expect_row("FURN", "PNAM", words({4u}), "FURN\\MarkerColor", "4");
}

TEST(RemainingRows, ArrayRowsReadEachEntry) {
  const auto placements = floats({1.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f,
                                  2.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 3.5f});
  expect_row("SCOL", "DATA", placements, "SCOL\\PlacementPositionX", "2.5", 1);
  expect_row("SCOL", "DATA", placements, "SCOL\\PlacementScale", "3.5", 1);
  expect_row("REGN", "RPLD", floats({1.5f, 2.5f, 3.5f, 4.5f}), "REGN\\AreaPointY", "4.5", 1);
}

TEST(RemainingRows, NavmeshArrayRowsRead) {
  ByteWriter vertices;
  vertices.u16(2);
  vertices.u16(513);
  expect_row("NAVM", "PNAM", vertices.bytes, "NAVM\\PreferredConnectorVertex", "2");
  expect_row("NAVM", "NNAM", vertices.bytes, "NAVM\\NonConnectorVertex", "513", 1);
  expect_row("NAVM", "ONAM", words({0xA01u, 0xA02u}), "NAVM\\BaseObjects", "000A02:Patch.esp", 1);
}

TEST(RemainingRows, LinkRowsRead) {
  const auto one = words({0xA01u});
  const auto link = "000A01:Patch.esp";
  expect_row("REFR", "LNAM", one, "REFR\\LightingTemplate", link);
  expect_row("EXPL", "MNAM", one, "EXPL\\ImageSpaceModifier", link);
  expect_row("BPTD", "CNAM", one, "BPTD\\MeatCapTextureSet", link);
  expect_row("MISC", "MODS", one, "MISC\\MaterialSwap", link);
  expect_row("OMOD", "MODS", one, "OMOD\\MaterialSwap", link);
  expect_row("NPC_", "PRKR", Bytes{std::byte{1}, std::byte{0}, std::byte{0}, std::byte{0}, std::byte{3}},
             "NPC_\\PerkRank", "3");
  expect_row("LVLI", "COED", words({0xA01u, 0u, 0u}), "LVLI\\EntryOwner", link);
  expect_row("ACTI", "RADR", words({0xA01u, 0u, 0u}), "ACTI\\RadioSoundModel", link);
  expect_row("MGEF", "SNDD", words({3u, 0xA01u}), "MGEF\\Sound", link);
  expect_row("KSSM", "RNAM", words({5u, 0xA01u}), "KSSM\\SoundDescriptor", link);
  expect_row("PERK", "EPFB", half(12), "PERK\\EntryId", "12");
  expect_row("IDLM", "IDLA", words({0xA01u, 0xA02u}), "IDLM\\Animations", "000A02:Patch.esp", 1);
  expect_row("PHZD", "XLRT", words({0xA01u, 0xA02u}), "PHZD\\LocationRefTypes", "000A02:Patch.esp", 1);
}

TEST(RemainingRows, PackageIdleAndDebrisRowsRead) {
  expect_row("PACK", "IDLF", u8_bytes(8), "PACK\\IdleFlags", "8");
  expect_row("PACK", "IDLC", u8_bytes(2), "PACK\\IdleAnimationCount", "2");
  expect_row("PACK", "IDLT", floats({1.5f}), "PACK\\IdleTimer", "1.5");
  expect_row("PACK", "IDLA", words({0xA01u, 0xA02u}), "PACK\\IdleAnimations", "000A02:Patch.esp", 1);
  auto debris = u8_bytes(10);
  const auto model = zstr("Radicle.nif");
  debris.insert(debris.end(), model.begin(), model.end());
  debris.push_back(std::byte{1});
  expect_row("DEBR", "DATA", debris, "DEBR\\Percentage", "10");
  expect_row("DEBR", "DATA", debris, "DEBR\\Model", "Radicle.nif");
}
