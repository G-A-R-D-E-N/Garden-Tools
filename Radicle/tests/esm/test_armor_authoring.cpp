#include "fo4/forms/armor_authoring.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/scalar.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

std::vector<std::byte> empty_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0, 131);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  return out.bytes;
}

std::optional<std::string> row_text(const fo4::Plugin& plugin, const fo4::FormKey& key, std::string_view row) {
  const auto* record = fo4::find_record(plugin, key);
  EXPECT_NE(record, nullptr);
  const auto field = fo4::schema::scalar_field_descriptor(row);
  EXPECT_TRUE(field.has_value());
  if (record == nullptr || !field) return std::nullopt;
  return fo4::record_scalar_text(plugin, *record, *field, 0);
}

struct RowCase {
  const char* name;
  const char* field;
  const char* row;
};

class ArmorAuthoringModelPath : public testing::TestWithParam<RowCase> {};

}

TEST(ArmorAuthoring, CreatesArmorWithModelsAndScalarsThatSurviveSave) {
  auto plugin = fo4::read_plugin(empty_plugin(), "Gear.esp");
  fo4::forms::ArmorCreate armor;
  armor.editor_id = "TestArmor";
  armor.male_world_model = "male.nif";
  armor.female_icon = "female.dds";
  armor.value = 12;
  armor.weight = 3.5F;
  armor.health = 20;
  const auto key = fo4::forms::create_armor(plugin, armor);

  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Gear.esp");
  EXPECT_EQ(row_text(reread, key, "ARMO\\MaleWorldModel"), std::optional<std::string>("male.nif"));
  EXPECT_EQ(row_text(reread, key, "ARMO\\FemaleIcon"), std::optional<std::string>("female.dds"));
  EXPECT_EQ(row_text(reread, key, "ARMO\\MaleIcon"), std::nullopt);
  EXPECT_EQ(row_text(reread, key, "ARMO\\Value"), std::optional<std::string>("12"));
  EXPECT_EQ(row_text(reread, key, "ARMO\\Weight"), std::optional<std::string>("3.5"));
  EXPECT_EQ(row_text(reread, key, "ARMO\\Health"), std::optional<std::string>("20"));
}

TEST(ArmorAuthoring, CreatesAddonAndRefusesBadSlidersAndEmbeddedNul) {
  auto plugin = fo4::read_plugin(empty_plugin(), "Gear.esp");
  fo4::forms::ArmorAddonCreate addon;
  addon.editor_id = "TestAddon";
  addon.male_biped_model = "biped.nif";
  addon.male_priority = 7;
  addon.male_weight_slider = 0x02;
  addon.weapon_adjust = 1.25F;
  const auto key = fo4::forms::create_armor_addon(plugin, addon);
  EXPECT_EQ(row_text(plugin, key, "ARMA\\BipedMaleModel"), std::optional<std::string>("biped.nif"));
  EXPECT_EQ(row_text(plugin, key, "ARMA\\MalePriority"), std::optional<std::string>("7"));
  EXPECT_EQ(row_text(plugin, key, "ARMA\\WeightSliderMale"), std::optional<std::string>("2"));
  EXPECT_EQ(row_text(plugin, key, "ARMA\\WeaponAdjust"), std::optional<std::string>("1.25"));

  const auto before = fo4::write_plugin(plugin);
  auto bad_slider = addon;
  bad_slider.female_weight_slider = 0x04;
  EXPECT_THROW(static_cast<void>(fo4::forms::create_armor_addon(plugin, bad_slider)),
               fo4::forms::ArmorAuthoringError);
  auto nul = addon;
  nul.female_biped_model = std::string("a\0b", 3);
  EXPECT_THROW(static_cast<void>(fo4::forms::create_armor_addon(plugin, nul)), fo4::forms::ArmorAuthoringError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}

TEST_P(ArmorAuthoringModelPath, MapsTheEditorFieldAndWritesItsRow) {
  const auto& param = GetParam();
  EXPECT_EQ(fo4::forms::armor_model_row(param.field), std::optional<std::string_view>(param.row));
  auto plugin = fo4::read_plugin(empty_plugin(), "Gear.esp");
  const auto key = std::string_view(param.field).starts_with("ARMO")
                       ? fo4::forms::create_armor(plugin, {})
                       : fo4::forms::create_armor_addon(plugin, {});
  EXPECT_EQ(fo4::forms::set_armor_model_path(plugin, key, param.field, "set.nif"),
            fo4::forms::ArmorModelWrite::written);
  EXPECT_EQ(row_text(plugin, key, param.row), std::optional<std::string>("set.nif"));
  EXPECT_EQ(fo4::forms::set_armor_model_path(plugin, fo4::FormKey::parse("000999:Gear.esp"), param.field, "x.nif"),
            fo4::forms::ArmorModelWrite::record_missing);
}

INSTANTIATE_TEST_SUITE_P(
    Fields, ArmorAuthoringModelPath,
    testing::Values(RowCase{"ArmoMaleWorld", "ARMO\\MaleWorldModel", "ARMO\\MaleWorldModel"},
                    RowCase{"ArmoFemaleMessageIcon", "ARMO\\FemaleMessageIcon", "ARMO\\FemaleMessageIcon"},
                    RowCase{"ArmaMaleBiped", "ARMA\\MaleBipedModel", "ARMA\\BipedMaleModel"},
                    RowCase{"ArmaFemaleFirstPerson", "ARMA\\FemaleFirstPersonModel", "ARMA\\FirstPersonFemaleModel"}),
    [](const testing::TestParamInfo<RowCase>& info) { return std::string(info.param.name); });

TEST(ArmorAuthoring, UnknownModelFieldIsNotMapped) {
  EXPECT_EQ(fo4::forms::armor_model_row("ARMO\\Value"), std::nullopt);
  auto plugin = fo4::read_plugin(empty_plugin(), "Gear.esp");
  const auto key = fo4::forms::create_armor(plugin, {});
  EXPECT_THROW(static_cast<void>(fo4::forms::set_armor_model_path(plugin, key, "ARMO\\Value", "1")),
               fo4::forms::ArmorAuthoringError);
}
