#include "fo4/forms/weapon_damage.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using Bytes = std::vector<std::byte>;
using fo4::test::ByteWriter;

Bytes u32_words(std::initializer_list<std::uint32_t> values) {
  ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}

fo4::Plugin weapon_plugin(std::string_view signature, const Bytes& dama, std::uint16_t form_version) {
  ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
  fo4::test::write_subrecord(out, "DATA", Bytes(8));
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, 0x01000B01u, form_version);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Gun\0", 4});
  fo4::test::write_subrecord(out, "DAMA", dama);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Guns.esp");
}

const auto k_weapon = fo4::FormKey::parse("000B01:Guns.esp");

struct RefusalCase {
  const char* name;
  const char* signature;
  std::vector<std::uint32_t> dama;
  std::uint16_t form_version;
  const char* message;
};

class WeaponDamageApiRefusal : public testing::TestWithParam<RefusalCase> {};

}

TEST(WeaponDamageApi, ReadsEightByteEntriesBeforeTheCurveFormVersion) {
  const auto plugin = weapon_plugin("WEAP", u32_words({0x00000C10u, 5u, 0x00000C11u, 9u}), 131);
  const auto entries = fo4::forms::read_weapon_damage_types(plugin, k_weapon);
  ASSERT_EQ(entries.size(), 2U);
  EXPECT_EQ(entries[0].type.to_string(), "000C10:Fallout4.esm");
  EXPECT_EQ(entries[0].amount, 5U);
  EXPECT_EQ(entries[0].curve_table, fo4::FormKey{});
  EXPECT_EQ(entries[1].type.to_string(), "000C11:Fallout4.esm");
  EXPECT_EQ(entries[1].amount, 9U);
}

TEST(WeaponDamageApi, ReadsTwelveByteEntriesWithTheirCurveTable) {
  const auto plugin = weapon_plugin("WEAP", u32_words({0x00000C10u, 7u, 0x00000D20u, 0x00000C11u, 3u, 0u}), 152);
  const auto entries = fo4::forms::read_weapon_damage_types(plugin, k_weapon);
  ASSERT_EQ(entries.size(), 2U);
  EXPECT_EQ(entries[0].amount, 7U);
  EXPECT_EQ(entries[0].curve_table.to_string(), "000D20:Fallout4.esm");
  EXPECT_EQ(entries[1].amount, 3U);
  EXPECT_EQ(entries[1].curve_table, fo4::FormKey{});
}

TEST_P(WeaponDamageApiRefusal, Throws) {
  const auto& c = GetParam();
  ByteWriter dama;
  for (const auto word : c.dama) dama.u32(word);
  const auto plugin = weapon_plugin(c.signature, dama.bytes, c.form_version);
  try {
    (void)fo4::forms::read_weapon_damage_types(plugin, k_weapon);
    ADD_FAILURE() << "expected a refusal";
  } catch (const std::runtime_error& error) {
    EXPECT_NE(std::string(error.what()).find(c.message), std::string::npos) << error.what();
  }
}

INSTANTIATE_TEST_SUITE_P(
    Cases,
    WeaponDamageApiRefusal,
    testing::Values(RefusalCase{"NotAWeapon", "ARMO", {0x00000C10u, 5u}, 131, "does not resolve to a WEAP"},
                    RefusalCase{"PartialEntry", "WEAP", {0x00000C10u, 5u, 0x00000C11u}, 131, "whole number of entries"},
                    RefusalCase{"LinkOutsideMasters", "WEAP", {0x05000C10u, 5u}, 131, "outside the master table"}),
    [](const testing::TestParamInfo<RefusalCase>& info) { return std::string(info.param.name); });
