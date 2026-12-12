#include "fo4/environment/region.hpp"
#include "fo4/forms/region_edit.hpp"
#include "env_node_fixture.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace {

using namespace fo4::test::envnode;
using fo4::forms::RegionEdit;
using fo4::forms::RegionEditEntry;
using fo4::forms::RegionEditStatus;

std::vector<std::byte> rdat(std::uint32_t type, std::uint8_t override_value, std::uint8_t priority) {
  const std::uint32_t second = static_cast<std::uint32_t>(override_value) | (static_cast<std::uint32_t>(priority) << 8);
  return bytes_of({type, second});
}

std::vector<std::byte> region_base() {
  const auto region = rec(
      "REGN", 0x820,
      {{"EDID", zstring("TestRegion")},
       {"RCLR", {std::byte{0x10}, std::byte{0x20}, std::byte{0x30}, std::byte{0x7F}}},
       {"WNAM", bytes_of({0x800})},
       {"RPLI", bytes_of({40})},
       {"RPLD", floats({0.0f, 0.0f, 100.0f, 0.0f, 100.0f, 100.0f})},
       {"ANAM", floats({1.5f})},
       {"RDAT", rdat(3, 1, 40)},
       {"ICON", zstring("Textures/Region.dds")},
       {"RDWT", [] {
          auto out = bytes_of({0x810, 50, 0x811});
          return out;
        }()},
       {"RDAT", rdat(5, 0, 90)}});
  return make_plugin({}, {top("WRLD", {rec("WRLD", 0x800, {{"EDID", zstring("World")}})}),
                          top("WTHR", {rec("WTHR", 0x810, {{"EDID", zstring("Weather")}})}),
                          top("GLOB", {rec("GLOB", 0x811, {{"EDID", zstring("Global")}})}),
                          top("SNDR", {rec("SNDR", 0x812, {{"EDID", zstring("Sound")}})}),
                          top("MUSC", {rec("MUSC", 0x813, {{"EDID", zstring("Music")}})}),
                          top("STAT", {rec("STAT", 0x815, {{"EDID", zstring("Static")}})}),
                          top("REGN", {region})});
}

std::vector<std::byte> patch_bytes() { return make_plugin({"Base.esm"}, {}); }

const fo4::Subrecord* find_sub(const fo4::Record& record, const char* signature, std::size_t nth = 0) {
  const auto wanted = fo4::Signature::from_string(signature);
  for (const auto& sub : record.subrecords) {
    if (sub.signature == wanted && nth-- == 0) return &sub;
  }
  return nullptr;
}

std::vector<std::string> signatures(const fo4::Record& record) {
  std::vector<std::string> out;
  for (const auto& sub : record.subrecords) out.emplace_back(sub.signature.view());
  return out;
}

const fo4::FormKey k_region = fo4::FormKey::parse("000820:Base.esm");

fo4::env::RegionArea square(float size, std::uint32_t falloff) {
  fo4::env::RegionArea area;
  area.edge_falloff = falloff;
  area.points = {{0.0f, 0.0f}, {size, 0.0f}, {size, size}, {0.0f, size}};
  return area;
}

}  // namespace

TEST(RegionEdit, ColourAndAreasEditLeaveTheEntryBlockByteIdentical) {
  const auto base = fo4::read_plugin(region_base(), "Base.esm");
  auto patch = fo4::read_plugin(patch_bytes(), "Patch.esp");
  const fo4::Plugin* order[] = {&base};
  const auto env = fo4::env::Environment::borrow(order);

  RegionEdit edit;
  edit.map_color = fo4::env::ByteColor{1, 2, 3};
  edit.areas = std::vector<fo4::env::RegionArea>{square(500.0f, 9), square(50.0f, 0)};
  ASSERT_EQ(fo4::forms::edit_region(patch, env, k_region, edit).status, RegionEditStatus::edited);

  const auto* record = fo4::find_record(patch, k_region);
  ASSERT_NE(record, nullptr);
  const auto* clr = find_sub(*record, "RCLR");
  ASSERT_NE(clr, nullptr);
  EXPECT_EQ(std::to_integer<int>(clr->data[0]), 1);
  EXPECT_EQ(std::to_integer<int>(clr->data[2]), 3);
  EXPECT_EQ(std::to_integer<int>(clr->data[3]), 0x7F);

  const std::vector<std::string> expected{"EDID", "RCLR", "WNAM", "RPLI", "RPLD", "RPLI", "RPLD", "RDAT", "ICON", "RDWT", "RDAT"};
  EXPECT_EQ(signatures(*record), expected);
  const auto* rpld = find_sub(*record, "RPLD", 0);
  ASSERT_NE(rpld, nullptr);
  EXPECT_EQ(rpld->data.size(), 32u);

  const auto* original = env.winner(k_region);
  ASSERT_NE(original, nullptr);
  const auto* before = find_sub(*original->record, "RDWT");
  const auto* after = find_sub(*record, "RDWT");
  ASSERT_NE(before, nullptr);
  ASSERT_NE(after, nullptr);
  EXPECT_EQ(before->data.size(), after->data.size());
  EXPECT_EQ(std::memcmp(before->data.data(), after->data.data(), before->data.size()), 0);
}

TEST(RegionEdit, EntriesRewriteCarriesUnmodelledSubrecordsAndDecodesBack) {
  const auto base = fo4::read_plugin(region_base(), "Base.esm");
  auto patch = fo4::read_plugin(patch_bytes(), "Patch.esp");
  const fo4::Plugin* order[] = {&base};
  const auto env = fo4::env::Environment::borrow(order);

  RegionEditEntry weather;
  weather.source = 0;
  weather.type = 3;
  weather.override_value = 1;
  weather.priority = 70;
  weather.weathers.push_back({fo4::FormKey::parse("000810:Base.esm"), 25, std::nullopt});
  RegionEditEntry sound;
  sound.type = 7;
  sound.music = fo4::FormKey::parse("000813:Base.esm");
  sound.sounds.push_back({fo4::FormKey::parse("000812:Base.esm"), 2, 0.5f});
  RegionEditEntry map;
  map.type = 4;
  map.map_name = std::string("Wasteland");
  RegionEdit edit;
  edit.entries = std::vector<RegionEditEntry>{weather, sound, map};
  ASSERT_EQ(fo4::forms::edit_region(patch, env, k_region, edit).status, RegionEditStatus::edited);

  const auto* record = fo4::find_record(patch, k_region);
  ASSERT_NE(record, nullptr);
  const std::vector<std::string> expected{"EDID", "RCLR", "WNAM", "RPLI", "RPLD", "ANAM", "RDAT", "ICON", "RDWT",
                                          "RDAT", "RDMO", "RDSA", "RDAT", "RDMP"};
  EXPECT_EQ(signatures(*record), expected);

  const fo4::Plugin* after_order[] = {&base, &patch};
  const auto after_env = fo4::env::Environment::borrow(after_order);
  const auto* winner = after_env.winner(k_region);
  ASSERT_NE(winner, nullptr);
  const auto decoded = fo4::env::decode_region(after_env, *winner);
  ASSERT_EQ(decoded.entries.size(), 3u);
  EXPECT_EQ(decoded.entries[0].priority, 70);
  ASSERT_EQ(decoded.entries[0].weathers.size(), 1u);
  EXPECT_EQ(decoded.entries[0].weathers[0].chance, 25u);
  EXPECT_FALSE(decoded.entries[0].weathers[0].global.has_value());
  ASSERT_EQ(decoded.entries[1].sounds.size(), 1u);
  EXPECT_EQ(decoded.entries[1].sounds[0].chance, 0.5f);
  EXPECT_EQ(decoded.entries[2].map_name.text, "Wasteland");
  ASSERT_EQ(decoded.areas.size(), 1u);
  EXPECT_EQ(decoded.areas[0].unknown_anam, 1.5f);
}

TEST(RegionEdit, RefusalsLeaveThePatchUntouched) {
  const auto base = fo4::read_plugin(region_base(), "Base.esm");
  auto patch = fo4::read_plugin(patch_bytes(), "Patch.esp");
  const fo4::Plugin* order[] = {&base};
  const auto env = fo4::env::Environment::borrow(order);

  RegionEdit short_area;
  short_area.areas = std::vector<fo4::env::RegionArea>{fo4::env::RegionArea{0, {{0.0f, 0.0f}, {1.0f, 1.0f}}, std::nullopt}};
  EXPECT_EQ(fo4::forms::edit_region(patch, env, k_region, short_area).status, RegionEditStatus::invalid_value);

  RegionEdit not_finite;
  auto bad = square(10.0f, 0);
  bad.points[1].x = std::numeric_limits<float>::quiet_NaN();
  not_finite.areas = std::vector<fo4::env::RegionArea>{bad};
  EXPECT_EQ(fo4::forms::edit_region(patch, env, k_region, not_finite).status, RegionEditStatus::invalid_value);

  RegionEditEntry mismatched;
  mismatched.type = 2;
  mismatched.weathers.push_back({fo4::FormKey::parse("000810:Base.esm"), 1, std::nullopt});
  RegionEdit wrong_payload;
  wrong_payload.entries = std::vector<RegionEditEntry>{mismatched};
  EXPECT_EQ(fo4::forms::edit_region(patch, env, k_region, wrong_payload).status, RegionEditStatus::invalid_value);

  RegionEditEntry wrong_target;
  wrong_target.type = 3;
  wrong_target.weathers.push_back({fo4::FormKey::parse("000815:Base.esm"), 1, std::nullopt});
  RegionEdit wrong_link;
  wrong_link.entries = std::vector<RegionEditEntry>{wrong_target};
  EXPECT_EQ(fo4::forms::edit_region(patch, env, k_region, wrong_link).status, RegionEditStatus::target_type_not_allowed);

  RegionEditEntry orphan;
  orphan.source = 9;
  orphan.type = 5;
  RegionEdit bad_source;
  bad_source.entries = std::vector<RegionEditEntry>{orphan};
  EXPECT_EQ(fo4::forms::edit_region(patch, env, k_region, bad_source).status, RegionEditStatus::invalid_value);

  RegionEdit wrong_world;
  wrong_world.worldspace = fo4::FormKey::parse("000815:Base.esm");
  EXPECT_EQ(fo4::forms::edit_region(patch, env, k_region, wrong_world).status, RegionEditStatus::target_type_not_allowed);

  EXPECT_EQ(fo4::find_record(patch, k_region), nullptr);
}

TEST(RegionEdit, MissingAndNonRegionRecordsAreNamed) {
  const auto base = fo4::read_plugin(region_base(), "Base.esm");
  auto patch = fo4::read_plugin(patch_bytes(), "Patch.esp");
  const fo4::Plugin* order[] = {&base};
  const auto env = fo4::env::Environment::borrow(order);
  RegionEdit edit;
  edit.map_color = fo4::env::ByteColor{1, 2, 3};
  EXPECT_EQ(fo4::forms::edit_region(patch, env, fo4::FormKey::parse("000999:Base.esm"), edit).status,
            RegionEditStatus::region_missing);
  EXPECT_EQ(fo4::forms::edit_region(patch, env, fo4::FormKey::parse("000815:Base.esm"), edit).status,
            RegionEditStatus::not_a_region);
}
