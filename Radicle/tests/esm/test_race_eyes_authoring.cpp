#include "fo4/forms/race_eyes_authoring.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/scalar.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

std::vector<std::byte> empty_plugin(std::uint32_t flags = 0, std::uint16_t form_version = 131) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", flags, 0, form_version);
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

fo4::forms::RaceCreate basic_race() {
  fo4::forms::RaceCreate race;
  race.editor_id = "TestRace";
  race.full_name = "Test Race";
  race.description = "A race for tests";
  race.male_height = 1.0F;
  race.female_height = 0.95F;
  race.flags = 0x1;
  race.size = 1;
  race.acceleration_rate = 2.5F;
  return race;
}

fo4::forms::EyesCreate basic_eyes() {
  fo4::forms::EyesCreate eyes;
  eyes.editor_id = "TestEyes";
  eyes.full_name = "Test Eyes";
  eyes.icon = "eyes.dds";
  eyes.data_flags = 0x2;
  return eyes;
}

struct RefusalCase {
  const char* name;
  bool race;
  std::uint32_t plugin_flags;
  std::uint16_t form_version;
  std::string editor_id;
  std::uint32_t record_flags;
};

class RaceEyesAuthoringRefusal : public testing::TestWithParam<RefusalCase> {};

}

TEST(RaceEyesAuthoring, CreatesRaceWithDescriptionDataAndMarkersThatSurviveSave) {
  auto plugin = fo4::read_plugin(empty_plugin(), "Races.esp");
  const auto key = fo4::forms::create_race(plugin, basic_race());

  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Races.esp");
  EXPECT_EQ(row_text(reread, key, "RACE\\Description"), std::optional<std::string>("A race for tests"));
  EXPECT_EQ(row_text(reread, key, "RACE\\MaleHeight"), std::optional<std::string>("1"));
  EXPECT_EQ(row_text(reread, key, "RACE\\FemaleHeight"), std::optional<std::string>("0.949999988"));
  EXPECT_EQ(row_text(reread, key, "RACE\\Flags"), std::optional<std::string>("1"));
  EXPECT_EQ(row_text(reread, key, "RACE\\Size"), std::optional<std::string>("1"));
  EXPECT_EQ(row_text(reread, key, "RACE\\AccelerationRate"), std::optional<std::string>("2.5"));
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  std::size_t markers = 0;
  for (const auto& subrecord : record->subrecords) {
    const auto text = subrecord.signature.to_string();
    if (text == "NAM1" || text == "MNAM" || text == "FNAM" || text == "NAM3") ++markers;
  }
  EXPECT_EQ(markers, 6U);
}

TEST(RaceEyesAuthoring, CreatesEyesWithIconFlagsAndRecordFlagsThatSurviveSave) {
  auto plugin = fo4::read_plugin(empty_plugin(), "Eyes.esp");
  auto eyes = basic_eyes();
  eyes.record_flags = 0x800;
  const auto key = fo4::forms::create_eyes(plugin, eyes);

  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Eyes.esp");
  EXPECT_EQ(row_text(reread, key, "EYES\\Texture"), std::optional<std::string>("eyes.dds"));
  EXPECT_EQ(row_text(reread, key, "EYES\\Flags"), std::optional<std::string>("2"));
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(record->header.flags.value() & 0x800U, 0x800U);
}

TEST_P(RaceEyesAuthoringRefusal, ThrowsAndLeavesNoRecord) {
  const auto& c = GetParam();
  auto plugin = fo4::read_plugin(empty_plugin(c.plugin_flags, c.form_version), "Refuse.esp");
  const auto before = fo4::collect_records(plugin).size();
  if (c.race) {
    auto race = basic_race();
    race.editor_id = c.editor_id;
    EXPECT_THROW(fo4::forms::create_race(plugin, race), fo4::forms::RaceEyesAuthoringError);
  } else {
    auto eyes = basic_eyes();
    eyes.editor_id = c.editor_id;
    eyes.record_flags = c.record_flags;
    EXPECT_THROW(fo4::forms::create_eyes(plugin, eyes), fo4::forms::RaceEyesAuthoringError);
  }
  EXPECT_EQ(fo4::collect_records(plugin).size(), before);
}

INSTANTIATE_TEST_SUITE_P(
    Cases,
    RaceEyesAuthoringRefusal,
    testing::Values(RefusalCase{"RaceOldFormVersion", true, 0, 130, "OldRace", 0},
                    RefusalCase{"RaceEmbeddedNul", true, 0, 131, std::string("Bad\0Race", 8), 0},
                    RefusalCase{"RaceLocalizedPlugin", true, 0x80, 131, "LocalRace", 0},
                    RefusalCase{"EyesMasterFlag", false, 0, 131, "MasterEyes", 0x1},
                    RefusalCase{"EyesDeletedFlag", false, 0, 131, "DeletedEyes", 0x20},
                    RefusalCase{"EyesEmbeddedNul", false, 0, 131, std::string("Bad\0Eyes", 8), 0}),
    [](const testing::TestParamInfo<RefusalCase>& info) { return std::string(info.param.name); });
