#include "fo4/forms/magic_effects.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin/writer.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

void write_effect(fo4::test::ByteWriter& out, std::uint32_t effect, float magnitude, std::uint32_t area,
                  std::uint32_t duration) {
  fo4::test::ByteWriter efid;
  efid.u32(effect);
  fo4::test::write_subrecord(out, "EFID", efid.bytes);
  fo4::test::ByteWriter efit;
  efit.f32(magnitude);
  efit.u32(area);
  efit.u32(duration);
  fo4::test::write_subrecord(out, "EFIT", efit.bytes);
}

void write_named(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t form_id,
                 std::string_view editor_id) {
  auto record = fo4::test::begin_record(out, signature, 0, form_id, 131);
  fo4::test::write_subrecord(out, "EDID", editor_id);
  fo4::test::end_record(out, record);
}

std::vector<std::byte> effects_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0, 131);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0xB00);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);

  const auto mgef = fo4::test::begin_group(out, "MGEF", 0);
  write_named(out, "MGEF", 0x801, "FireDamage");
  write_named(out, "MGEF", 0x802, "FrostDamage");
  fo4::test::end_group(out, mgef);

  const auto kywd = fo4::test::begin_group(out, "KYWD", 0);
  write_named(out, "KYWD", 0x860, "NotAnEffect");
  fo4::test::end_group(out, kywd);

  const auto spel = fo4::test::begin_group(out, "SPEL", 0);
  auto spell = fo4::test::begin_record(out, "SPEL", 0, 0x800, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view("Spell"));
  write_effect(out, 0x801, 1.5f, 2, 3);
  write_effect(out, 0x802, 2.5f, 0, 10);
  fo4::test::end_record(out, spell);
  auto broken = fo4::test::begin_record(out, "SPEL", 0, 0x841, 131);
  fo4::test::ByteWriter efid;
  efid.u32(0x801);
  fo4::test::write_subrecord(out, "EFID", efid.bytes);
  fo4::test::end_record(out, broken);
  fo4::test::end_group(out, spel);

  const auto alch = fo4::test::begin_group(out, "ALCH", 0);
  write_named(out, "ALCH", 0x811, "EmptyPotion");
  fo4::test::end_group(out, alch);

  const auto weap = fo4::test::begin_group(out, "WEAP", 0);
  write_named(out, "WEAP", 0x830, "Weapon");
  fo4::test::end_group(out, weap);
  return out.bytes;
}

fo4::FormKey key(std::string_view text) { return fo4::FormKey::parse(text); }

const fo4::Record& record_of(const fo4::Plugin& plugin, std::string_view text) {
  const auto* record = fo4::find_record(plugin, key(text));
  EXPECT_NE(record, nullptr);
  return *record;
}

struct Refusal {
  const char* name;
  const char* record;
  std::size_t index;
  const char* effect;
  fo4::forms::MagicEffectWrite add;
  fo4::forms::MagicEffectWrite set;
  fo4::forms::MagicEffectWrite remove;
};

class MagicEffectsApiRefusal : public testing::TestWithParam<Refusal> {};

}

TEST(MagicEffectsApi, ReadsEveryEffectInOrder) {
  const auto plugin = fo4::read_plugin(effects_plugin(), "Fx.esp");
  const auto effects = fo4::forms::read_magic_effects(plugin, record_of(plugin, "000800:Fx.esp"));
  ASSERT_EQ(effects.size(), 2u);
  EXPECT_EQ(effects[0].effect, key("000801:Fx.esp"));
  EXPECT_FLOAT_EQ(effects[0].magnitude, 1.5f);
  EXPECT_EQ(effects[0].area, 2u);
  EXPECT_EQ(effects[0].duration, 3u);
  EXPECT_EQ(effects[1].effect, key("000802:Fx.esp"));
  EXPECT_EQ(effects[1].duration, 10u);
  EXPECT_TRUE(fo4::forms::read_magic_effects(plugin, record_of(plugin, "000811:Fx.esp")).empty());
  EXPECT_THROW(static_cast<void>(fo4::forms::read_magic_effects(plugin, record_of(plugin, "000830:Fx.esp"))),
               std::runtime_error);
  EXPECT_THROW(static_cast<void>(fo4::forms::magic_effect_count(plugin, record_of(plugin, "000841:Fx.esp"))),
               std::runtime_error);
}

TEST(MagicEffectsApi, AddSetAndRemoveSurviveSaveAndReload) {
  auto plugin = fo4::read_plugin(effects_plugin(), "Fx.esp");
  std::size_t index = 99;
  ASSERT_EQ(fo4::forms::add_magic_effect(plugin, key("000811:Fx.esp"), {key("000802:Fx.esp"), 4.0f, 1u, 6u}, &index),
            fo4::forms::MagicEffectWrite::written);
  EXPECT_EQ(index, 0u);
  ASSERT_EQ(fo4::forms::set_magic_effect(plugin, key("000800:Fx.esp"), 1, {key("000801:Fx.esp"), 9.0f, 4u, 1u}),
            fo4::forms::MagicEffectWrite::written);
  ASSERT_EQ(fo4::forms::remove_magic_effect(plugin, key("000800:Fx.esp"), 0), fo4::forms::MagicEffectWrite::written);

  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Fx.esp");
  const auto spell = fo4::forms::read_magic_effects(reread, record_of(reread, "000800:Fx.esp"));
  ASSERT_EQ(spell.size(), 1u);
  EXPECT_EQ(spell[0].effect, key("000801:Fx.esp"));
  EXPECT_FLOAT_EQ(spell[0].magnitude, 9.0f);
  EXPECT_EQ(spell[0].area, 4u);
  const auto potion = fo4::forms::read_magic_effects(reread, record_of(reread, "000811:Fx.esp"));
  ASSERT_EQ(potion.size(), 1u);
  EXPECT_EQ(potion[0].effect, key("000802:Fx.esp"));
  EXPECT_EQ(potion[0].duration, 6u);
}

TEST_P(MagicEffectsApiRefusal, RefusesWithoutMutation) {
  const auto& refusal = GetParam();
  auto plugin = fo4::read_plugin(effects_plugin(), "Fx.esp");
  const auto before = fo4::write_plugin(plugin);
  const fo4::forms::MagicEffectEntry entry{key(refusal.effect), 1.0f, 0u, 0u};
  EXPECT_EQ(fo4::forms::add_magic_effect(plugin, key(refusal.record), entry), refusal.add);
  EXPECT_EQ(fo4::forms::set_magic_effect(plugin, key(refusal.record), refusal.index, entry), refusal.set);
  EXPECT_EQ(fo4::forms::remove_magic_effect(plugin, key(refusal.record), refusal.index), refusal.remove);
  if (refusal.add != fo4::forms::MagicEffectWrite::written) {
    EXPECT_EQ(fo4::write_plugin(plugin), before);
  }
}

INSTANTIATE_TEST_SUITE_P(
    Statuses, MagicEffectsApiRefusal,
    testing::Values(
        Refusal{"MissingRecord", "000999:Fx.esp", 0, "000801:Fx.esp", fo4::forms::MagicEffectWrite::record_missing,
                fo4::forms::MagicEffectWrite::record_missing, fo4::forms::MagicEffectWrite::record_missing},
        Refusal{"NoEffectHost", "000830:Fx.esp", 0, "000801:Fx.esp", fo4::forms::MagicEffectWrite::unsupported_record,
                fo4::forms::MagicEffectWrite::unsupported_record, fo4::forms::MagicEffectWrite::unsupported_record},
        Refusal{"BrokenBlock", "000841:Fx.esp", 0, "000801:Fx.esp", fo4::forms::MagicEffectWrite::unexpected_layout,
                fo4::forms::MagicEffectWrite::unexpected_layout, fo4::forms::MagicEffectWrite::unexpected_layout},
        Refusal{"NotAnEffect", "000800:Fx.esp", 2, "000860:Fx.esp",
                fo4::forms::MagicEffectWrite::effect_not_magic_effect, fo4::forms::MagicEffectWrite::index_out_of_range,
                fo4::forms::MagicEffectWrite::index_out_of_range}),
    [](const testing::TestParamInfo<Refusal>& info) { return std::string(info.param.name); });
