#include "core_test_common.hpp"
#include "fo4/save/save_file.hpp"
#include <fo4/actor_state/actor_state.hpp>
#include <fo4/core/error.hpp>
#include <random>
#include "fo4/save/papyrus_section.hpp"
namespace sec_test_save_header {
namespace {
using fo4::save::SaveHeader;
struct Spec {
  std::uint32_t version{fo4::save::k_save_version};
  std::uint32_t save_number{7};
  std::string player_name{"Nora"};
  std::uint32_t level{12};
  std::string location{"Diamond City"};
  std::string playtime{"1d.2h.3m"};
  std::string race{"HumanRace"};
  std::uint16_t sex{1};
  float current_xp{12.5F};
  float required_xp{300.0F};
  std::uint64_t filetime{0x01DD26F9A3BF2C30ULL};
  std::uint32_t width{2};
  std::uint32_t height{3};
  std::uint8_t form_version{68};
  std::string game_version{"1.10.984"};
  std::vector<std::string> plugins{"Fallout4.esm", "DLCRobot.esm"};
  std::vector<std::string> light_plugins{"Mod.esl"};
  bool light_block{true};
  std::uint32_t header_padding{0};
  std::int32_t header_size_delta{0};
  std::int32_t plugin_size_delta{0};
};
constexpr std::size_t k_magic_size = 12;
constexpr std::size_t k_header_size_at = 12;
constexpr std::uint32_t k_built_pixel_limit = 64;
std::uint8_t pixel_byte(std::size_t index) { return static_cast<std::uint8_t>(index * 7U + 1U); }
std::vector<std::byte> build(const Spec& spec) {
  std::vector<std::byte> header;
  fo4::test::core_common::put_u32(header, spec.version);
  fo4::test::core_common::put_u32(header, spec.save_number);
  fo4::test::core_common::put_wstring(header, spec.player_name);
  fo4::test::core_common::put_u32(header, spec.level);
  fo4::test::core_common::put_wstring(header, spec.location);
  fo4::test::core_common::put_wstring(header, spec.playtime);
  fo4::test::core_common::put_wstring(header, spec.race);
  fo4::test::core_common::put_u16(header, spec.sex);
  fo4::test::core_common::put_f32(header, spec.current_xp);
  fo4::test::core_common::put_f32(header, spec.required_xp);
  fo4::test::core_common::put_u64(header, spec.filetime);
  fo4::test::core_common::put_u32(header, spec.width);
  fo4::test::core_common::put_u32(header, spec.height);
  for (std::uint32_t i = 0; i < spec.header_padding; ++i) {
    fo4::test::core_common::put_u8(header, 0xEE);
  }
  std::vector<std::byte> plugins;
  fo4::test::core_common::put_u8(plugins, static_cast<std::uint32_t>(spec.plugins.size()));
  for (const auto& name : spec.plugins) {
    fo4::test::core_common::put_wstring(plugins, name);
  }
  if (spec.light_block) {
    fo4::test::core_common::put_u16(plugins, static_cast<std::uint32_t>(spec.light_plugins.size()));
    for (const auto& name : spec.light_plugins) {
      fo4::test::core_common::put_wstring(plugins, name);
    }
  }
  std::vector<std::byte> file;
  for (const char ch : std::string("FO4_SAVEGAME")) {
    fo4::test::core_common::put_u8(file, static_cast<unsigned char>(ch));
  }
  fo4::test::core_common::put_u32(file, static_cast<std::uint32_t>(static_cast<std::int64_t>(header.size()) + spec.header_size_delta));
  file.insert(file.end(), header.begin(), header.end());
  const bool small = spec.width <= k_built_pixel_limit && spec.height <= k_built_pixel_limit;
  const std::size_t pixel_bytes = small ? std::size_t{spec.width} * spec.height * 4U : 0U;
  for (std::size_t i = 0; i < pixel_bytes; ++i) {
    fo4::test::core_common::put_u8(file, pixel_byte(i));
  }
  fo4::test::core_common::put_u8(file, spec.form_version);
  fo4::test::core_common::put_wstring(file, spec.game_version);
  fo4::test::core_common::put_u32(file, static_cast<std::uint32_t>(static_cast<std::int64_t>(plugins.size()) + spec.plugin_size_delta));
  file.insert(file.end(), plugins.begin(), plugins.end());
  return file;
}
bool parse(const std::vector<std::byte>& bytes, SaveHeader& out, std::string& error) {
  return fo4::save::parse_save_header(bytes, out, error);
}
}  // namespace
TEST(SaveHeader, RoundTripsEveryField) {
  Spec spec;
  spec.player_name = "Nora\xE9";
  spec.location = "Caf\x80";
  const auto bytes = build(spec);
  SaveHeader header;
  std::string error;
  ASSERT_TRUE(parse(bytes, header, error)) << error;
  EXPECT_EQ(header.version, 15U);
  EXPECT_EQ(header.save_number, 7U);
  EXPECT_EQ(header.player_name, "Nora\xC3\xA9");
  EXPECT_EQ(header.level, 12U);
  EXPECT_EQ(header.location, "Caf\xE2\x82\xAC");
  EXPECT_EQ(header.playtime, "1d.2h.3m");
  EXPECT_EQ(header.race, "HumanRace");
  EXPECT_EQ(header.sex, 1U);
  EXPECT_EQ(header.current_xp, 12.5F);
  EXPECT_EQ(header.required_xp, 300.0F);
  EXPECT_EQ(header.filetime, 0x01DD26F9A3BF2C30ULL);
  EXPECT_EQ(header.screenshot_width, 2U);
  EXPECT_EQ(header.screenshot_height, 3U);
  EXPECT_EQ(header.form_version, 68U);
  EXPECT_EQ(header.game_version, "1.10.984");
  EXPECT_EQ(header.plugins, (std::vector<std::string>{"Fallout4.esm", "DLCRobot.esm"}));
  EXPECT_EQ(header.light_plugins, (std::vector<std::string>{"Mod.esl"}));
  ASSERT_EQ(header.screenshot.size(), 24U);
  EXPECT_GE(header.screenshot.data(), bytes.data());
  EXPECT_LE(header.screenshot.data() + header.screenshot.size(), bytes.data() + bytes.size());
  for (std::size_t i = 0; i < header.screenshot.size(); ++i) {
    EXPECT_EQ(std::to_integer<std::uint8_t>(header.screenshot[i]), pixel_byte(i)) << i;
  }
}
// Detects a reader that requires the light-plugin block or mishandles its absence and an empty list.
TEST(SaveHeader, LightPluginBlockIsOptionalAndMayBeEmpty) {
  for (const bool block : {false, true}) {
    Spec spec;
    spec.light_block = block;
    spec.light_plugins.clear();
    SaveHeader header;
    std::string error;
    ASSERT_TRUE(parse(build(spec), header, error)) << error;
    EXPECT_EQ(header.plugins.size(), 2U);
    EXPECT_TRUE(header.light_plugins.empty());
  }
}
TEST(SaveHeader, AcceptsZeroPluginsAndZeroSizeScreenshot) {
  const std::pair<std::uint32_t, std::uint32_t> shapes[] = {{0, 0}, {0, 5}, {5, 0}};
  for (const auto& [width, height] : shapes) {
    Spec spec;
    spec.plugins.clear();
    spec.light_plugins.clear();
    spec.width = width;
    spec.height = height;
    SaveHeader header;
    std::string error;
    ASSERT_TRUE(parse(build(spec), header, error)) << error;
    EXPECT_TRUE(header.screenshot.empty());
    EXPECT_TRUE(header.plugins.empty());
    EXPECT_EQ(header.game_version, "1.10.984");
  }
}
TEST(SaveHeader, IgnoresBytesAfterThePluginList) {
  auto bytes = build(Spec{});
  bytes.insert(bytes.end(), 64, std::byte{0xAB});
  SaveHeader header;
  std::string error;
  ASSERT_TRUE(parse(bytes, header, error)) << error;
  EXPECT_EQ(header.plugins.size(), 2U);
  EXPECT_EQ(header.light_plugins.size(), 1U);
}
// Detects a field read that is not bounds-checked: every strict prefix of a valid save must fail cleanly.
TEST(SaveHeader, EveryTruncationPointFails) {
  const auto bytes = build(Spec{});
  for (std::size_t length = 0; length < bytes.size(); ++length) {
    SaveHeader header;
    header.level = 99;
    std::string error;
    EXPECT_FALSE(fo4::save::parse_save_header(std::span<const std::byte>(bytes.data(), length), header, error))
        << length;
    EXPECT_FALSE(error.empty()) << length;
    EXPECT_EQ(header.level, 99U) << length;
  }
}
TEST(SaveHeader, RejectsBadMagicAndEmptyInput) {
  for (std::size_t flip = 0; flip < k_magic_size; ++flip) {
    auto bytes = build(Spec{});
    bytes[flip] = static_cast<std::byte>(std::to_integer<unsigned>(bytes[flip]) ^ 0x20U);
    SaveHeader header;
    std::string error;
    ASSERT_FALSE(parse(bytes, header, error)) << flip;
    EXPECT_NE(error.find("bad magic"), std::string::npos) << error;
  }
  SaveHeader header;
  std::string error;
  EXPECT_FALSE(parse({}, header, error));
  EXPECT_NE(error.find("bad magic"), std::string::npos) << error;
}
TEST(SaveHeader, RejectsOversizedScreenshotDimensions) {
  const std::pair<std::uint32_t, std::uint32_t> shapes[] = {
      {fo4::save::k_max_screenshot_dimension + 1, 1},
      {1, fo4::save::k_max_screenshot_dimension + 1},
      {0xFFFFFFFFU, 0xFFFFFFFFU},
      {0, 0xFFFFFFFFU}};
  for (const auto& [width, height] : shapes) {
    Spec spec;
    spec.width = width;
    spec.height = height;
    SaveHeader header;
    std::string error;
    ASSERT_FALSE(parse(build(spec), header, error)) << width << "x" << height;
    EXPECT_NE(error.find("dimensions"), std::string::npos) << error;
  }
}
TEST(SaveHeader, RejectsScreenshotLargerThanTheFile) {
  Spec spec;
  spec.width = fo4::save::k_max_screenshot_dimension;
  spec.height = fo4::save::k_max_screenshot_dimension;
  SaveHeader header;
  std::string error;
  ASSERT_FALSE(parse(build(spec), header, error));
  EXPECT_NE(error.find("unexpected end of data"), std::string::npos) << error;
}
TEST(SaveHeader, RejectsUnsupportedVersions) {
  for (const std::uint32_t version : {0U, 11U, 14U, 16U, 0xFFFFFFFFU}) {
    Spec spec;
    spec.version = version;
    SaveHeader header;
    std::string error;
    ASSERT_FALSE(parse(build(spec), header, error)) << version;
    EXPECT_NE(error.find("unsupported save version " + std::to_string(version)), std::string::npos) << error;
  }
}
TEST(SaveHeader, RejectsHeaderSizeThatDisagreesWithItsFields) {
  for (const std::int32_t delta : {-1, 1}) {
    Spec spec;
    spec.header_size_delta = delta;
    SaveHeader header;
    std::string error;
    EXPECT_FALSE(parse(build(spec), header, error)) << delta;
  }
  auto bytes = build(Spec{});
  for (std::size_t i = 1; i < 4; ++i) {
    bytes[k_header_size_at + i] = std::byte{0xFF};
  }
  SaveHeader header;
  std::string error;
  EXPECT_FALSE(parse(bytes, header, error));
}
TEST(SaveHeader, RejectsPaddingInsideTheHeaderBlock) {
  Spec spec;
  spec.header_padding = 1;
  SaveHeader header;
  std::string error;
  ASSERT_FALSE(parse(build(spec), header, error));
  EXPECT_NE(error.find("header size"), std::string::npos) << error;
}
TEST(SaveHeader, RejectsPluginInfoSizeThatDisagreesWithItsEntries) {
  for (const std::int32_t delta : {-1, 1}) {
    Spec spec;
    spec.plugin_size_delta = delta;
    auto bytes = build(spec);
    bytes.push_back(std::byte{0});
    SaveHeader header;
    std::string error;
    EXPECT_FALSE(parse(bytes, header, error)) << delta;
  }
}
TEST(SaveHeader, RejectsPluginCountBeyondTheBlock) {
  Spec spec;
  spec.plugins = {"A.esm"};
  spec.light_block = false;
  auto bytes = build(spec);
  bytes[bytes.size() - (1 + 2 + 5)] = std::byte{200};
  SaveHeader header;
  std::string error;
  EXPECT_FALSE(parse(bytes, header, error));
}
}  // namespace sec_test_save_header
namespace sec_test_save_map_markers {
namespace {
using fo4::save::SaveFile;
struct ChangeFormFixture {
  std::array<std::uint8_t, 3> ref_id{0, 0, 0};
  std::uint32_t change_flags{0};
  std::uint8_t form_type{0};
  std::vector<std::byte> body;
};
std::vector<std::byte> build_save(const std::vector<ChangeFormFixture>& forms) {
  std::vector<std::byte> header;
  fo4::test::core_common::put_u32(header, fo4::save::k_save_version);
  fo4::test::core_common::put_u32(header, 1U);
  fo4::test::core_common::put_wstring(header, "Nate");
  fo4::test::core_common::put_u32(header, 1U);
  fo4::test::core_common::put_wstring(header, "Sanctuary Hills");
  fo4::test::core_common::put_wstring(header, "0d.0h.2m");
  fo4::test::core_common::put_wstring(header, "HumanRace");
  fo4::test::core_common::put_u16(header, 0U);
  fo4::test::core_common::put_f32(header, 0.0F);
  fo4::test::core_common::put_f32(header, 0.0F);
  fo4::test::core_common::put_u64(header, 0x01DD26F9A3BF2C30ULL);
  fo4::test::core_common::put_u32(header, 1U);
  fo4::test::core_common::put_u32(header, 1U);
  std::vector<std::byte> plugins;
  fo4::test::core_common::put_u8(plugins, 1U);
  fo4::test::core_common::put_wstring(plugins, "Fallout4.esm");
  std::vector<std::byte> file;
  for (const char ch : std::string("FO4_SAVEGAME")) {
    fo4::test::core_common::put_u8(file, static_cast<unsigned char>(ch));
  }
  fo4::test::core_common::put_u32(file, static_cast<std::uint32_t>(header.size()));
  file.insert(file.end(), header.begin(), header.end());
  fo4::test::core_common::put_u32(file, 0x11223344U);
  fo4::test::core_common::put_u8(file, 68U);
  fo4::test::core_common::put_wstring(file, "1.10.984");
  fo4::test::core_common::put_u32(file, static_cast<std::uint32_t>(plugins.size()));
  file.insert(file.end(), plugins.begin(), plugins.end());
  const std::size_t loc_offset = file.size();
  for (std::size_t i = 0; i < 25U; ++i) {
    fo4::test::core_common::put_u32(file, 0U);
  }
  const auto gd1_offset = static_cast<std::uint32_t>(file.size());
  fo4::test::core_common::put_u32(file, fo4::save::k_global_data_type_globals);
  fo4::test::core_common::put_u32(file, 4U);
  fo4::test::core_common::put_u32(file, 0xDEADBEEFU);
  const auto gd2_offset = static_cast<std::uint32_t>(file.size());
  const auto cf_offset = static_cast<std::uint32_t>(file.size());
  for (const auto& form : forms) {
    fo4::test::core_common::put_u8(file, form.ref_id[0]);
    fo4::test::core_common::put_u8(file, form.ref_id[1]);
    fo4::test::core_common::put_u8(file, form.ref_id[2]);
    fo4::test::core_common::put_u32(file, form.change_flags);
    fo4::test::core_common::put_u8(file, form.form_type);
    fo4::test::core_common::put_u8(file, 68U);
    fo4::test::core_common::put_u8(file, static_cast<std::uint32_t>(form.body.size()));
    fo4::test::core_common::put_u8(file, 0U);
    file.insert(file.end(), form.body.begin(), form.body.end());
  }
  const auto gd3_offset = static_cast<std::uint32_t>(file.size());
  const auto formid_offset = static_cast<std::uint32_t>(file.size());
  fo4::test::core_common::put_u32(file, 6U);
  fo4::test::core_common::put_u32(file, 0x00072A48U);
  fo4::test::core_common::put_u32(file, 0x0009F272U);
  fo4::test::core_common::put_u32(file, 0x00082138U);
  fo4::test::core_common::put_u32(file, 0x00100000U);
  fo4::test::core_common::put_u32(file, 0x00100001U);
  fo4::test::core_common::put_u32(file, 0x00100002U);
  fo4::test::core_common::patch_u32(file, loc_offset + 0U, formid_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 4U, 0U);
  fo4::test::core_common::patch_u32(file, loc_offset + 8U, gd1_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 12U, gd2_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 16U, cf_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 20U, gd3_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 24U, 1U);
  fo4::test::core_common::patch_u32(file, loc_offset + 28U, 0U);
  fo4::test::core_common::patch_u32(file, loc_offset + 32U, 0U);
  fo4::test::core_common::patch_u32(file, loc_offset + 36U, static_cast<std::uint32_t>(forms.size()));
  return file;
}
std::vector<std::byte> refr_body(const std::vector<std::byte>& extras, bool with_form_flags) {
  std::vector<std::byte> body(34U, std::byte{0});
  if (with_form_flags) {
    body.resize(40U, std::byte{0});
  }
  body.insert(body.end(), extras.begin(), extras.end());
  return body;
}
std::uint8_t hex_value(char ch) {
  if (ch >= '0' && ch <= '9') return static_cast<std::uint8_t>(ch - '0');
  return static_cast<std::uint8_t>((ch | 0x20) - 'a' + 10);
}
std::vector<std::byte> captured_refr_body() {
  static constexpr char k_hex[] =
      "40003c2fd8eb45f17332475231044400000000000000000000000040003c01000b00080c40004000082c038c0440028a";
  std::vector<std::byte> body;
  for (std::size_t i = 0; i + 1 < sizeof(k_hex); i += 2) {
    body.push_back(static_cast<std::byte>((hex_value(k_hex[i]) << 4) | hex_value(k_hex[i + 1])));
  }
  return body;
}
std::vector<ChangeFormFixture> marker_fixture_forms() {
  std::vector<ChangeFormFixture> forms;
  ChangeFormFixture discovered;
  discovered.ref_id = {0x00U, 0x00U, 0x01U};
  discovered.change_flags = 0x82000001U;
  discovered.form_type = 0U;
  discovered.body = refr_body({std::byte{0x02}, std::byte{0x2C}, std::byte{0x03}}, true);
  forms.push_back(discovered);
  ChangeFormFixture name_only;
  name_only.ref_id = {0x00U, 0x00U, 0x02U};
  name_only.change_flags = 0x82000000U;
  name_only.form_type = 0U;
  name_only.body = refr_body({std::byte{0x02}, std::byte{0x2C}, std::byte{0x08}}, false);
  forms.push_back(name_only);
  ChangeFormFixture other_extra;
  other_extra.ref_id = {0x00U, 0x00U, 0x03U};
  other_extra.change_flags = 0x82000000U;
  other_extra.form_type = 0U;
  other_extra.body = refr_body({std::byte{0x02}, std::byte{0x88}, std::byte{0x00}}, false);
  forms.push_back(other_extra);
  ChangeFormFixture no_extras;
  no_extras.ref_id = {0x00U, 0x00U, 0x04U};
  no_extras.change_flags = 0x80000000U;
  no_extras.form_type = 0U;
  no_extras.body = refr_body({}, false);
  forms.push_back(no_extras);
  ChangeFormFixture actor;
  actor.ref_id = {0x00U, 0x00U, 0x05U};
  actor.change_flags = 0x82000000U;
  actor.form_type = 1U;
  actor.body = refr_body({std::byte{0x02}, std::byte{0x2C}, std::byte{0x03}}, false);
  forms.push_back(actor);
  ChangeFormFixture truncated;
  truncated.ref_id = {0x00U, 0x00U, 0x06U};
  truncated.change_flags = 0x82000000U;
  truncated.form_type = 0U;
  truncated.body = refr_body({std::byte{0x02}, std::byte{0x2C}}, false);
  forms.push_back(truncated);
  return forms;
}
}  // namespace
TEST(SaveMapMarkers, ReadsTheFlagsOfTheFirstExtraDataEntry) {
  const auto bytes = build_save(marker_fixture_forms());
  SaveFile save;
  std::string error;
  ASSERT_TRUE(fo4::save::parse_save_file(bytes, save, error)) << error;
  const auto markers = fo4::save::read_saved_map_markers(bytes, save);
  ASSERT_EQ(markers.size(), 2U);
  EXPECT_EQ(markers[0].form_id, 0x00072A48U);
  EXPECT_EQ(markers[0].flags, 0x03U);
  EXPECT_TRUE(markers[0].visible());
  EXPECT_TRUE(markers[0].can_travel_to());
  EXPECT_TRUE(markers[0].discovered());
  EXPECT_EQ(markers[1].form_id, 0x0009F272U);
  EXPECT_EQ(markers[1].flags, 0x08U);
  EXPECT_FALSE(markers[1].visible());
  EXPECT_FALSE(markers[1].can_travel_to());
  EXPECT_FALSE(markers[1].discovered());
}
TEST(SaveMapMarkers, ReadsTheFlagsOfACapturedRealRefrBody) {
  const auto body = captured_refr_body();
  ASSERT_EQ(body.size(), 48U);
  ASSERT_EQ(body[40], std::byte{0x08});
  ASSERT_EQ(body[41], std::byte{static_cast<unsigned char>(fo4::save::k_extra_data_type_map_marker)});
  ChangeFormFixture marker;
  marker.ref_id = {0x00U, 0x00U, 0x01U};
  marker.change_flags = 0x82000001U;
  marker.form_type = 0U;
  marker.body = body;
  const auto bytes = build_save({marker});
  SaveFile save;
  std::string error;
  ASSERT_TRUE(fo4::save::parse_save_file(bytes, save, error)) << error;
  const auto markers = fo4::save::read_saved_map_markers(bytes, save);
  ASSERT_EQ(markers.size(), 1U);
  EXPECT_EQ(markers[0].form_id, 0x00072A48U);
  EXPECT_EQ(markers[0].flags, 0x03U);
  EXPECT_TRUE(markers[0].discovered());
}
TEST(SaveMapMarkers, SkipsFormsWithoutMapMarkerExtraData) {
  const auto bytes = build_save(marker_fixture_forms());
  SaveFile save;
  std::string error;
  ASSERT_TRUE(fo4::save::parse_save_file(bytes, save, error)) << error;
  EXPECT_FALSE(fo4::save::find_saved_map_marker(bytes, save, 0x00082138U).has_value());
  EXPECT_FALSE(fo4::save::find_saved_map_marker(bytes, save, 0x00100000U).has_value());
  EXPECT_FALSE(fo4::save::find_saved_map_marker(bytes, save, 0x00100001U).has_value());
  EXPECT_FALSE(fo4::save::find_saved_map_marker(bytes, save, 0x00100002U).has_value());
  const auto marker = fo4::save::find_saved_map_marker(bytes, save, 0x0009F272U);
  ASSERT_TRUE(marker.has_value());
  EXPECT_EQ(marker->flags, 0x08U);
}
}  // namespace sec_test_save_map_markers
namespace sec_test_actor_state {
namespace {
using namespace fo4::actor_state;
ActorStateRecord populated() {
  ActorStateRecord record;
  record.ref.form = {"Fallout4.esm", 0x00ABCDu};
  record.flags = kFlagEnabled | kFlagDead;
  record.cell = {"Fallout4.esm", 0x00012345u};
  record.transform = {{1.5f, -2.25f, 3.0f}, {0.0f, 90.0f, 0.5f}, 1.25f};
  record.inventory = {{{"Fallout4.esm", 0x0000000Fu}, 3}, {{"DLC01.esm", 0x00000010u}, -1}};
  record.actor_values = {{"Health", 25.0f}, {"Armor", -4.5f}};
  record.factions = {{{"Fallout4.esm", 0x0001C1F1u}, 2}};
  record.forced_package = {"Fallout4.esm", 0x0002B1E1u};
  record.combat_target = RefIdentity{RefKind::CreatedReference, {}, 77u, {"Fallout4.esm", 0x0000BEEFu},
                                     0x1122334455667788ull};
  record.bounty = 500;
  record.spawn_level = 42;
  return record;
}
void put_le32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
  for (std::size_t i = 0; i < 4; ++i) bytes[offset + i] = static_cast<std::uint8_t>((value >> (8 * i)) & 0xFFu);
}
}  // namespace
TEST(ActorStateCodecTest, PopulatedRecordRoundTripsAndReencodesByteIdentically) {
  const ActorStateRecord record = populated();
  const std::vector<std::uint8_t> bytes = encode(record);
  const ActorStateRecord decoded = decode(bytes);
  EXPECT_EQ(decoded, record);
  EXPECT_EQ(encode(decoded), bytes);
}
TEST(ActorStateCodecTest, EmptyAndZeroRecordRoundTrips) {
  ActorStateRecord record;
  record.flags = 0;
  record.transform.scale = 0.0f;
  record.spawn_level = 0;
  const std::vector<std::uint8_t> bytes = encode(record);
  EXPECT_EQ(decode(bytes), record);
  EXPECT_EQ(encode(decode(bytes)), bytes);
}
TEST(ActorStateCodecTest, UnknownTrailingFieldsSurviveDecodeAndReencode) {
  std::vector<std::uint8_t> bytes = encode(populated());
  const std::vector<std::uint8_t> appended = {0xDE, 0xAD, 0xBE};
  bytes.insert(bytes.end(), appended.begin(), appended.end());
  put_le32(bytes, 8, static_cast<std::uint32_t>(bytes.size() - kHeaderBytes));
  const ActorStateRecord decoded = decode(bytes);
  EXPECT_EQ(decoded.unknown_tail, appended);
  EXPECT_EQ(encode(decoded), bytes);
}
TEST(ActorStateCodecTest, RefusesBadHeadersWithAParseError) {
  const std::vector<std::uint8_t> good = encode(populated());
  std::vector<std::uint8_t> bad_magic = good;
  bad_magic[0] = 'X';
  EXPECT_THROW(decode(bad_magic), fo4::parse_error);
  std::vector<std::uint8_t> bad_version = good;
  put_le32(bad_version, 4, kFormatVersion + 1);
  EXPECT_THROW(decode(bad_version), fo4::parse_error);
  std::vector<std::uint8_t> size_mismatch = good;
  put_le32(size_mismatch, 8, static_cast<std::uint32_t>(good.size()));
  EXPECT_THROW(decode(size_mismatch), fo4::parse_error);
  const std::vector<std::uint8_t> short_header(good.begin(), good.begin() + 7);
  EXPECT_THROW(decode(short_header), fo4::parse_error);
  EXPECT_THROW(decode(std::span<const std::uint8_t>()), fo4::parse_error);
}
TEST(ActorStateCodecTest, EveryTruncatedPayloadIsRefusedWithinItsBounds) {
  const std::vector<std::uint8_t> good = encode(populated());
  for (std::size_t length = kHeaderBytes; length < good.size(); ++length) {
    std::vector<std::uint8_t> cut(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(length));
    put_le32(cut, 8, static_cast<std::uint32_t>(length - kHeaderBytes));
    EXPECT_THROW(decode(cut), fo4::parse_error) << "payload cut at " << (length - kHeaderBytes);
  }
}
TEST(ActorStateCodecTest, CorruptedBytesNeverEscapeAsAnyOtherException) {
  const std::vector<std::uint8_t> good = encode(populated());
  std::mt19937 rng(1);
  std::uniform_int_distribution<std::size_t> pick_offset(0, good.size() - 1);
  std::uniform_int_distribution<int> pick_byte(0, 255);
  std::uniform_int_distribution<int> pick_count(1, 3);
  int decoded_count = 0;
  int rejected = 0;
  for (int iteration = 0; iteration < 2000; ++iteration) {
    std::vector<std::uint8_t> mutated = good;
    const int flips = pick_count(rng);
    for (int flip = 0; flip < flips; ++flip) {
      mutated[pick_offset(rng)] = static_cast<std::uint8_t>(pick_byte(rng));
    }
    try {
      const ActorStateRecord decoded = decode(mutated);
      ++decoded_count;
      EXPECT_NO_THROW(encode(decoded)) << "iteration " << iteration;
    } catch (const fo4::parse_error&) {
      ++rejected;
    }
  }
  EXPECT_GT(rejected + decoded_count, 0);
}
TEST(ActorStateCodecTest, CreatedRefsWithDifferentSeedsKeepDistinctIdentities) {
  const FormKey base{"Fallout4.esm", 0x0000BEEFu};
  ActorStateRecord first;
  first.ref = RefIdentity{RefKind::CreatedReference, {}, 1001u, base, 7u};
  ActorStateRecord second;
  second.ref = RefIdentity{RefKind::CreatedReference, {}, 1002u, base, 8u};
  const ActorStateRecord first_back = decode(encode(first));
  const ActorStateRecord second_back = decode(encode(second));
  EXPECT_EQ(first_back.ref, first.ref);
  EXPECT_EQ(second_back.ref, second.ref);
  EXPECT_NE(first_back.ref, second_back.ref);
  EXPECT_EQ(first_back.ref.base, second_back.ref.base);
}
TEST(ActorStateCodecTest, EncodeRefusesValuesDecodeWouldNotAccept) {
  ActorStateRecord long_name;
  long_name.cell.plugin = std::string(kMaxStringBytes + 1, 'p');
  EXPECT_THROW(encode(long_name), std::invalid_argument);
  ActorStateRecord too_many;
  too_many.inventory.resize(kMaxListEntries + 1);
  EXPECT_THROW(encode(too_many), std::invalid_argument);
  ActorStateRecord nameless_with_id;
  nameless_with_id.forced_package.local_id = 5;
  EXPECT_THROW(encode(nameless_with_id), std::invalid_argument);
}
namespace {
ActorStateRecord golden_record() {
  ActorStateRecord record;
  record.ref.form = {"ab", 0x11u};
  record.flags = 5;
  record.transform.position = {1.0f, 0.0f, 0.0f};
  record.bounty = -2;
  record.spawn_level = 3;
  return record;
}
std::vector<std::uint8_t> golden_bytes() {
  return {
      0x52, 0x41, 0x53, 0x56, 0x01, 0x00, 0x00, 0x00, 0x6A, 0x00, 0x00, 0x00,
      0x00, 0x02, 0x00, 0x00, 0x00, 0x61, 0x62, 0x11, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3F, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3F, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0xFE, 0xFF, 0xFF, 0xFF, 0x03, 0x00,
  };
}
constexpr std::size_t kGoldenRefKindOffset = 12;
constexpr std::size_t kGoldenFirstStringLengthOffset = 13;
constexpr std::size_t kGoldenInventoryCountOffset = 83;
constexpr std::size_t kGoldenCombatPresenceOffset = 111;
}  // namespace
TEST(ActorStateCodecTest, VersionOneLayoutIsPinnedByteForByte) {
  EXPECT_EQ(encode(golden_record()), golden_bytes());
  EXPECT_EQ(decode(golden_bytes()), golden_record());
}
TEST(ActorStateCodecTest, OversizedPrefixesAndUnknownEnumValuesAreEachRefused) {
  const auto refused_with = [](std::size_t offset, std::uint32_t value, bool whole_word) {
    std::vector<std::uint8_t> bytes = golden_bytes();
    if (whole_word) {
      put_le32(bytes, offset, value);
    } else {
      bytes[offset] = static_cast<std::uint8_t>(value);
    }
    EXPECT_THROW(decode(bytes), fo4::parse_error) << "offset " << offset << " value " << value;
  };
  refused_with(kGoldenFirstStringLengthOffset, static_cast<std::uint32_t>(kMaxStringBytes + 1), true);
  refused_with(kGoldenFirstStringLengthOffset, 0xFFFFFFFFu, true);
  refused_with(kGoldenInventoryCountOffset, static_cast<std::uint32_t>(kMaxListEntries + 1), true);
  refused_with(kGoldenInventoryCountOffset, 0xFFFFFFFFu, true);
  refused_with(kGoldenCombatPresenceOffset, 2, false);
  refused_with(kGoldenRefKindOffset, 2, false);
}
TEST(ActorStateCodecTest, UnknownFlagBitsAreKeptAsWritten) {
  ActorStateRecord record = golden_record();
  record.flags = 0xFFFFFFF8u | kFlagDead;
  const std::vector<std::uint8_t> bytes = encode(record);
  EXPECT_EQ(decode(bytes).flags, record.flags);
  EXPECT_EQ(encode(decode(bytes)), bytes);
}
TEST(ActorStateCodecTest, EncodeRefusesAReferenceKindDecodeWouldNotAccept) {
  ActorStateRecord record = golden_record();
  record.ref.kind = static_cast<RefKind>(2);
  EXPECT_THROW(encode(record), std::invalid_argument);
  ActorStateRecord target = golden_record();
  target.combat_target = RefIdentity{};
  target.combat_target->kind = static_cast<RefKind>(7);
  EXPECT_THROW(encode(target), std::invalid_argument);
}
}  // namespace sec_test_actor_state
namespace sec_test_papyrus_section_v3 {
namespace {
namespace save = fo4::save;
std::vector<std::byte> build_section() {
  std::vector<std::byte> out;
  fo4::test::core_common::put_u16(out, 3U);
  const std::vector<std::string> strings = {"", "TestScript", "ObjectReference", "Bool", "::Test_var"};
  fo4::test::core_common::put_u32(out, static_cast<std::uint32_t>(strings.size()));
  for (const auto& text : strings) fo4::test::core_common::put_wstring(out, text);
  const std::uint32_t empty = 0;
  const std::uint32_t test_script = 1;
  const std::uint32_t object_reference = 2;
  const std::uint32_t bool_type = 3;
  const std::uint32_t test_var = 4;
  const std::uint32_t one_script = 1;
  const std::uint32_t one_struct = 1;
  const std::uint32_t one_member = 1;
  fo4::test::core_common::put_u32(out, one_script);
  fo4::test::core_common::put_u32(out, one_struct);
  fo4::test::core_common::put_u32(out, test_script);
  fo4::test::core_common::put_u32(out, object_reference);
  fo4::test::core_common::put_u32(out, one_member);
  fo4::test::core_common::put_u32(out, test_var);
  fo4::test::core_common::put_u32(out, bool_type);
  fo4::test::core_common::put_u32(out, test_script);
  fo4::test::core_common::put_u32(out, one_member);
  fo4::test::core_common::put_u32(out, test_var);
  fo4::test::core_common::put_u32(out, bool_type);
  fo4::test::core_common::put_u32(out, 1U);
  fo4::test::core_common::put_u64(out, 0x000000016F8D3A90ULL);
  fo4::test::core_common::put_u32(out, test_script);
  fo4::test::core_common::put_u16(out, 0x03U);
  fo4::test::core_common::put_u16(out, empty);
  fo4::test::core_common::put_u8(out, 1U);
  fo4::test::core_common::put_u8(out, 2U);
  fo4::test::core_common::put_u8(out, 3U);
  fo4::test::core_common::put_u8(out, 1U);
  fo4::test::core_common::put_u8(out, 0xAAU);
  fo4::test::core_common::put_u32(out, 1U);
  fo4::test::core_common::put_u64(out, 0x00000001721BBB20ULL);
  fo4::test::core_common::put_u32(out, test_script);
  fo4::test::core_common::put_u32(out, 1U);
  fo4::test::core_common::put_u64(out, 0x0000000133334444ULL);
  fo4::test::core_common::put_u32(out, test_script);
  fo4::test::core_common::put_u32(out, 1U);
  fo4::test::core_common::put_u64(out, 0x0000000155556666ULL);
  fo4::test::core_common::put_u8(out, 1U);
  fo4::test::core_common::put_u32(out, object_reference);
  fo4::test::core_common::put_u32(out, 3U);
  fo4::test::core_common::put_u32(out, 77U);
  fo4::test::core_common::put_u32(out, 1U);
  fo4::test::core_common::put_u32(out, 5U);
  fo4::test::core_common::put_u8(out, 2U);
  fo4::test::core_common::put_u8(out, 0xDEU);
  fo4::test::core_common::put_u8(out, 0xADU);
  fo4::test::core_common::put_u8(out, 0xBEU);
  fo4::test::core_common::put_u8(out, 0xEFU);
  return out;
}
}
TEST(PapyrusSectionV3, ReadsScriptsInstancesReferencesAndStrings) {
  const auto section = build_section();
  save::PapyrusSection parsed;
  std::string error;
  ASSERT_TRUE(save::parse_papyrus_section(section, parsed, error)) << error;
  EXPECT_EQ(parsed.header_version, 3U);
  ASSERT_EQ(parsed.strings.size(), 5U);
  EXPECT_EQ(parsed.strings[0], "");
  EXPECT_EQ(parsed.strings[1], "TestScript");
  ASSERT_EQ(parsed.scripts.size(), 1U);
  EXPECT_EQ(parsed.scripts[0].name, "TestScript");
  EXPECT_EQ(parsed.scripts[0].type, "ObjectReference");
  ASSERT_EQ(parsed.scripts[0].members.size(), 1U);
  EXPECT_EQ(parsed.scripts[0].members[0].name, "::Test_var");
  EXPECT_EQ(parsed.scripts[0].members[0].type, "Bool");
  ASSERT_EQ(parsed.instances.size(), 1U);
  EXPECT_EQ(parsed.instances[0].id, 0x000000016F8D3A90ULL);
  EXPECT_EQ(parsed.instances[0].script_name, "TestScript");
  EXPECT_EQ(parsed.instances[0].unknown_flags, 0x03U);
  EXPECT_EQ(parsed.instances[0].ref_id[2], 3U);
  EXPECT_EQ(parsed.instances[0].used, 1U);
  ASSERT_EQ(parsed.references.size(), 1U);
  EXPECT_EQ(parsed.references[0].id, 0x00000001721BBB20ULL);
  EXPECT_EQ(parsed.references[0].type_name, "TestScript");
  ASSERT_EQ(parsed.arrays.size(), 1U);
  EXPECT_EQ(parsed.arrays[0].id, 0x0000000155556666ULL);
  EXPECT_EQ(parsed.arrays[0].element_type, 1U);
  EXPECT_EQ(parsed.arrays[0].ref_type_name, "ObjectReference");
  EXPECT_EQ(parsed.arrays[0].length, 3U);
  EXPECT_EQ(parsed.next_runtime_id, 77U);
  ASSERT_EQ(parsed.active_threads.size(), 1U);
  EXPECT_EQ(parsed.active_threads[0].thread_id, 5U);
  ASSERT_EQ(parsed.trailing_data.size(), 4U);
  EXPECT_EQ(parsed.trailing_data[0], std::byte{0xDE});
  EXPECT_EQ(parsed.trailing_data[3], std::byte{0xEF});
}
TEST(PapyrusSectionV3, EveryTruncationFailsCleanly) {
  const auto section = build_section();
  const std::size_t tables_end = section.size() - 4U;
  for (std::size_t length = 0; length < tables_end; ++length) {
    save::PapyrusSection parsed;
    std::string error;
    EXPECT_FALSE(save::parse_papyrus_section(std::span<const std::byte>(section.data(), length), parsed, error))
        << length << " " << error;
  }
}
TEST(PapyrusSectionV3, RejectsStringIndexPastTheTable) {
  auto section = build_section();
  std::size_t offset = 2U;
  std::uint32_t string_count = 0;
  std::memcpy(&string_count, section.data() + offset, 4);
  offset += 4U;
  for (std::uint32_t i = 0; i < string_count; ++i) {
    std::uint16_t length = 0;
    std::memcpy(&length, section.data() + offset, 2);
    offset += 2U + length;
  }
  offset += 8U;
  section[offset] = std::byte{0xFF};
  section[offset + 1] = std::byte{0xFF};
  save::PapyrusSection parsed;
  std::string error;
  EXPECT_FALSE(save::parse_papyrus_section(section, parsed, error));
  EXPECT_NE(error.find("string table index out of range"), std::string::npos) << error;
}
}  // namespace sec_test_papyrus_section_v3
