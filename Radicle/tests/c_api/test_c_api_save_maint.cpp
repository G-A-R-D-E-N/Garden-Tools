#include "c_api_test_common.hpp"
#include "fo4/c_api_itpo.h"
#include "fo4/c_api_maintenance.h"
#include "fo4/c_api_save.h"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/save/save_file.hpp"
#include "plugin_bytes.hpp"
#include "record_flags_fixture.hpp"
#include <initializer_list>

namespace part_test_c_api_save {
namespace {

struct Spec {
  std::string player_name{"Nora"};
  std::string location{"Diamond City"};
  std::string playtime{"1d.2h.3m"};
  std::string race{"HumanRace"};
  std::uint32_t version{15};
  std::uint32_t width{2};
  std::uint32_t height{3};
  std::vector<std::string> plugins{"Fallout4.esm", "DLCRobot.esm"};
  std::vector<std::string> light_plugins{"Mod.esl"};
  bool light_block{true};
};

struct HeaderDeleter {
  void operator()(radicle_save_header* header) const { radicle_save_header_free(header); }
};

using HeaderPtr = std::unique_ptr<radicle_save_header, HeaderDeleter>;

void put_u8(std::vector<std::uint8_t>& out, std::uint32_t value) { out.push_back(static_cast<std::uint8_t>(value)); }

void put_u16(std::vector<std::uint8_t>& out, std::uint32_t value) {
  put_u8(out, value & 0xFFU);
  put_u8(out, (value >> 8) & 0xFFU);
}

void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
  put_u16(out, value & 0xFFFFU);
  put_u16(out, value >> 16);
}

void put_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
  put_u32(out, static_cast<std::uint32_t>(value & 0xFFFFFFFFULL));
  put_u32(out, static_cast<std::uint32_t>(value >> 32));
}

void put_f32(std::vector<std::uint8_t>& out, float value) {
  std::uint32_t bits{};
  std::memcpy(&bits, &value, sizeof(bits));
  put_u32(out, bits);
}

void put_wstring(std::vector<std::uint8_t>& out, const std::string& text) {
  put_u16(out, static_cast<std::uint32_t>(text.size()));
  for (const char ch : text) put_u8(out, static_cast<unsigned char>(ch));
}

std::uint8_t pixel_byte(std::size_t index) { return static_cast<std::uint8_t>(index * 7U + 1U); }

std::vector<std::uint8_t> build(const Spec& spec) {
  std::vector<std::uint8_t> header;
  put_u32(header, spec.version);
  put_u32(header, 7);
  put_wstring(header, spec.player_name);
  put_u32(header, 12);
  put_wstring(header, spec.location);
  put_wstring(header, spec.playtime);
  put_wstring(header, spec.race);
  put_u16(header, 1);
  put_f32(header, 12.5F);
  put_f32(header, 300.0F);
  put_u64(header, 0x01DD26F9A3BF2C30ULL);
  put_u32(header, spec.width);
  put_u32(header, spec.height);

  std::vector<std::uint8_t> plugins;
  put_u8(plugins, static_cast<std::uint32_t>(spec.plugins.size()));
  for (const auto& name : spec.plugins) put_wstring(plugins, name);
  if (spec.light_block) {
    put_u16(plugins, static_cast<std::uint32_t>(spec.light_plugins.size()));
    for (const auto& name : spec.light_plugins) put_wstring(plugins, name);
  }

  std::vector<std::uint8_t> file;
  for (const char ch : std::string("FO4_SAVEGAME")) put_u8(file, static_cast<unsigned char>(ch));
  put_u32(file, static_cast<std::uint32_t>(header.size()));
  file.insert(file.end(), header.begin(), header.end());
  for (std::size_t i = 0; i < std::size_t{spec.width} * spec.height * 4U; ++i) put_u8(file, pixel_byte(i));
  put_u8(file, 68);
  put_wstring(file, "1.10.984");
  put_u32(file, static_cast<std::uint32_t>(plugins.size()));
  file.insert(file.end(), plugins.begin(), plugins.end());
  return file;
}

HeaderPtr parse_ok(const std::vector<std::uint8_t>& bytes) {
  radicle_save_header* raw = nullptr;
  EXPECT_EQ(radicle_save_header_parse(bytes.data(), bytes.size(), &raw), RADICLE_STATUS_OK) << radicle_last_error();
  return HeaderPtr(raw);
}

std::string plugin_name(const radicle_save_header* header, radicle_plugin_kind kind, std::size_t index) {
  const char* name = nullptr;
  EXPECT_EQ(radicle_save_header_plugin(header, kind, index, &name), RADICLE_STATUS_OK) << radicle_last_error();
  return name == nullptr ? std::string() : std::string(name);
}

}  // namespace

TEST(CApiSave, RoundTripsEveryField) {
  Spec spec;
  spec.player_name = "Nora\xE9";
  spec.location = "Caf\x80";
  const auto bytes = build(spec);
  const auto header = parse_ok(bytes);
  ASSERT_NE(header.get(), nullptr);
  radicle_save_header_info info{};
  ASSERT_EQ(radicle_save_header_get_info(header.get(), &info), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(info.version, 15U);
  EXPECT_EQ(info.save_number, 7U);
  EXPECT_STREQ(info.player_name, "Nora\xC3\xA9");
  EXPECT_EQ(info.level, 12U);
  EXPECT_STREQ(info.location, "Caf\xE2\x82\xAC");
  EXPECT_STREQ(info.playtime, "1d.2h.3m");
  EXPECT_STREQ(info.race, "HumanRace");
  EXPECT_EQ(info.sex, 1U);
  EXPECT_EQ(info.current_xp, 12.5F);
  EXPECT_EQ(info.required_xp, 300.0F);
  EXPECT_EQ(info.filetime, 0x01DD26F9A3BF2C30ULL);
  EXPECT_EQ(info.screenshot_width, 2U);
  EXPECT_EQ(info.screenshot_height, 3U);
  EXPECT_EQ(info.form_version, 68U);
  EXPECT_STREQ(info.game_version, "1.10.984");
  EXPECT_EQ(info.plugin_count, 2U);
  EXPECT_EQ(info.light_plugin_count, 1U);
  EXPECT_EQ(plugin_name(header.get(), RADICLE_PLUGIN_FULL, 0), "Fallout4.esm");
  EXPECT_EQ(plugin_name(header.get(), RADICLE_PLUGIN_FULL, 1), "DLCRobot.esm");
  EXPECT_EQ(plugin_name(header.get(), RADICLE_PLUGIN_LIGHT, 0), "Mod.esl");
  ASSERT_EQ(info.screenshot_size, 24U);
  ASSERT_NE(info.screenshot, nullptr);
  for (std::size_t i = 0; i < info.screenshot_size; ++i) EXPECT_EQ(info.screenshot[i], pixel_byte(i)) << i;
}

TEST(CApiSave, HandleSurvivesTheCallersBuffer) {
  auto bytes = build(Spec{});
  const auto header = parse_ok(bytes);
  ASSERT_NE(header.get(), nullptr);
  radicle_save_header_info info{};
  ASSERT_EQ(radicle_save_header_get_info(header.get(), &info), RADICLE_STATUS_OK);
  EXPECT_FALSE(info.screenshot >= bytes.data() && info.screenshot < bytes.data() + bytes.size());
  std::fill(bytes.begin(), bytes.end(), std::uint8_t{0xCC});
  ASSERT_EQ(info.screenshot_size, 24U);
  for (std::size_t i = 0; i < info.screenshot_size; ++i) EXPECT_EQ(info.screenshot[i], pixel_byte(i)) << i;
  EXPECT_STREQ(info.player_name, "Nora");
  EXPECT_EQ(plugin_name(header.get(), RADICLE_PLUGIN_FULL, 0), "Fallout4.esm");
}

TEST(CApiSave, EmptyListsAndScreenshot) {
  Spec spec;
  spec.plugins.clear();
  spec.light_block = false;
  spec.width = 0;
  const auto header = parse_ok(build(spec));
  ASSERT_NE(header.get(), nullptr);
  radicle_save_header_info info{};
  ASSERT_EQ(radicle_save_header_get_info(header.get(), &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.plugin_count, 0U);
  EXPECT_EQ(info.light_plugin_count, 0U);
  EXPECT_EQ(info.screenshot, nullptr);
  EXPECT_EQ(info.screenshot_size, 0U);
  EXPECT_EQ(info.screenshot_height, 3U);
}

TEST(CApiSave, PluginGetterChecksKindAndIndex) {
  const auto header = parse_ok(build(Spec{}));
  ASSERT_NE(header.get(), nullptr);
  const char* name = reinterpret_cast<const char*>(0x1);
  EXPECT_EQ(radicle_save_header_plugin(header.get(), RADICLE_PLUGIN_FULL, 2, &name), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(name, nullptr);
  EXPECT_NE(std::string(radicle_last_error()).find("out of range"), std::string::npos);
  EXPECT_EQ(radicle_save_header_plugin(header.get(), RADICLE_PLUGIN_LIGHT, 1, &name), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_save_header_plugin(header.get(), static_cast<radicle_plugin_kind>(7), 0, &name),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(name, nullptr);
}

TEST(CApiSave, ParseFailureLeavesOutNullWithAnError) {
  const std::vector<std::uint8_t> garbage(64, 0x41);
  auto* out = reinterpret_cast<radicle_save_header*>(0x1);
  EXPECT_EQ(radicle_save_header_parse(garbage.data(), garbage.size(), &out), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(out, nullptr);
  EXPECT_NE(std::string(radicle_last_error()).find("bad magic"), std::string::npos) << radicle_last_error();

  out = reinterpret_cast<radicle_save_header*>(0x1);
  EXPECT_EQ(radicle_save_header_parse(nullptr, 0, &out), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(out, nullptr);
  EXPECT_NE(std::string(radicle_last_error()).find("bad magic"), std::string::npos) << radicle_last_error();

  Spec spec;
  spec.version = 14;
  const auto old = build(spec);
  out = reinterpret_cast<radicle_save_header*>(0x1);
  EXPECT_EQ(radicle_save_header_parse(old.data(), old.size(), &out), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(out, nullptr);
  EXPECT_NE(std::string(radicle_last_error()).find("unsupported save version 14"), std::string::npos)
      << radicle_last_error();
}

TEST(CApiSave, EveryTruncationFailsCleanly) {
  const auto bytes = build(Spec{});
  for (std::size_t length = 0; length < bytes.size(); ++length) {
    auto* out = reinterpret_cast<radicle_save_header*>(0x1);
    ASSERT_EQ(radicle_save_header_parse(bytes.data(), length, &out), RADICLE_STATUS_PARSE_ERROR) << length;
    EXPECT_EQ(out, nullptr) << length;
    EXPECT_STRNE(radicle_last_error(), "") << length;
  }
}

// Detects a missing null check; a bad argument must be INVALID_ARGUMENT, not a crash or a parse error.
TEST(CApiSave, NullArgumentsAreInvalid) {
  const auto bytes = build(Spec{});
  auto* out = reinterpret_cast<radicle_save_header*>(0x1);
  EXPECT_EQ(radicle_save_header_parse(nullptr, 5, &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(out, nullptr);
  EXPECT_EQ(radicle_save_header_parse(bytes.data(), bytes.size(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);

  const auto header = parse_ok(bytes);
  ASSERT_NE(header.get(), nullptr);
  radicle_save_header_info info{};
  info.player_name = "stale";
  const char* name = nullptr;
  EXPECT_EQ(radicle_save_header_get_info(nullptr, &info), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(info.player_name, nullptr);
  EXPECT_EQ(radicle_save_header_get_info(header.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_save_header_plugin(nullptr, RADICLE_PLUGIN_FULL, 0, &name), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_save_header_plugin(header.get(), RADICLE_PLUGIN_FULL, 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiSave, FreeAcceptsNull) {
  radicle_save_header_free(nullptr);
  SUCCEED();
}
}  // namespace part_test_c_api_save

namespace part_test_c_api_save_markers {
namespace {

void put_u8(std::vector<std::byte>& out, std::uint32_t value) { out.push_back(static_cast<std::byte>(value & 0xFFU)); }

void put_u16(std::vector<std::byte>& out, std::uint32_t value) {
  put_u8(out, value & 0xFFU);
  put_u8(out, (value >> 8) & 0xFFU);
}

void put_u32(std::vector<std::byte>& out, std::uint32_t value) {
  put_u16(out, value & 0xFFFFU);
  put_u16(out, value >> 16);
}

void put_u64(std::vector<std::byte>& out, std::uint64_t value) {
  put_u32(out, static_cast<std::uint32_t>(value & 0xFFFFFFFFULL));
  put_u32(out, static_cast<std::uint32_t>(value >> 32));
}

void put_f32(std::vector<std::byte>& out, float value) {
  std::uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  put_u32(out, bits);
}

void put_wstring(std::vector<std::byte>& out, const std::string& text) {
  put_u16(out, static_cast<std::uint32_t>(text.size()));
  for (const char ch : text) put_u8(out, static_cast<unsigned char>(ch));
}

void patch_u32(std::vector<std::byte>& out, std::size_t offset, std::uint32_t value) {
  out[offset] = static_cast<std::byte>(value & 0xFFU);
  out[offset + 1] = static_cast<std::byte>((value >> 8) & 0xFFU);
  out[offset + 2] = static_cast<std::byte>((value >> 16) & 0xFFU);
  out[offset + 3] = static_cast<std::byte>((value >> 24) & 0xFFU);
}

struct ChangeForm {
  std::uint8_t ref_id[3]{0, 0, 0};
  std::uint32_t change_flags{0};
  std::uint8_t form_type{0};
  std::vector<std::byte> extras;
};

std::vector<std::byte> refr_body(const std::vector<std::byte>& extras, bool with_form_flags) {
  std::vector<std::byte> body(with_form_flags ? 40U : 34U, std::byte{0});
  body.insert(body.end(), extras.begin(), extras.end());
  return body;
}

std::vector<std::uint8_t> build_save(const std::vector<ChangeForm>& forms) {
  std::vector<std::byte> header;
  put_u32(header, fo4::save::k_save_version);
  put_u32(header, 1U);
  put_wstring(header, "Nate");
  put_u32(header, 1U);
  put_wstring(header, "Sanctuary Hills");
  put_wstring(header, "0d.0h.2m");
  put_wstring(header, "HumanRace");
  put_u16(header, 0U);
  put_f32(header, 0.0F);
  put_f32(header, 0.0F);
  put_u64(header, 0x01DD26F9A3BF2C30ULL);
  put_u32(header, 1U);
  put_u32(header, 1U);

  std::vector<std::byte> plugins;
  put_u8(plugins, 1U);
  put_wstring(plugins, "Fallout4.esm");

  std::vector<std::byte> file;
  for (const char ch : std::string("FO4_SAVEGAME")) put_u8(file, static_cast<unsigned char>(ch));
  put_u32(file, static_cast<std::uint32_t>(header.size()));
  file.insert(file.end(), header.begin(), header.end());
  put_u32(file, 0x11223344U);
  put_u8(file, 68U);
  put_wstring(file, "1.10.984");
  put_u32(file, static_cast<std::uint32_t>(plugins.size()));
  file.insert(file.end(), plugins.begin(), plugins.end());

  const std::size_t loc_offset = file.size();
  for (std::size_t i = 0; i < 25U; ++i) put_u32(file, 0U);

  const auto gd1_offset = static_cast<std::uint32_t>(file.size());
  put_u32(file, fo4::save::k_global_data_type_globals);
  put_u32(file, 4U);
  put_u32(file, 0xDEADBEEFU);

  const auto gd2_offset = static_cast<std::uint32_t>(file.size());

  const auto cf_offset = static_cast<std::uint32_t>(file.size());
  for (const auto& form : forms) {
    put_u8(file, form.ref_id[0]);
    put_u8(file, form.ref_id[1]);
    put_u8(file, form.ref_id[2]);
    put_u32(file, form.change_flags);
    put_u8(file, form.form_type);
    put_u8(file, 68U);
    put_u8(file, static_cast<std::uint32_t>(form.extras.size()));
    put_u8(file, 0U);
    file.insert(file.end(), form.extras.begin(), form.extras.end());
  }

  const auto gd3_offset = static_cast<std::uint32_t>(file.size());

  const auto formid_offset = static_cast<std::uint32_t>(file.size());
  put_u32(file, 4U);
  put_u32(file, 0x00072A48U);
  put_u32(file, 0x0009F272U);
  put_u32(file, 0x00082138U);
  put_u32(file, 0x00100000U);

  patch_u32(file, loc_offset + 0U, formid_offset);
  patch_u32(file, loc_offset + 8U, gd1_offset);
  patch_u32(file, loc_offset + 12U, gd2_offset);
  patch_u32(file, loc_offset + 16U, cf_offset);
  patch_u32(file, loc_offset + 20U, gd3_offset);
  patch_u32(file, loc_offset + 24U, 1U);
  patch_u32(file, loc_offset + 36U, static_cast<std::uint32_t>(forms.size()));

  std::vector<std::uint8_t> out(file.size());
  std::memcpy(out.data(), file.data(), file.size());
  return out;
}

std::vector<ChangeForm> marker_forms() {
  std::vector<ChangeForm> forms;
  ChangeForm discovered;
  discovered.ref_id[2] = 0x01U;
  discovered.change_flags = 0x82000001U;
  discovered.extras = refr_body({std::byte{0x02}, std::byte{0x2C}, std::byte{0x03}}, true);
  forms.push_back(discovered);

  ChangeForm name_only;
  name_only.ref_id[2] = 0x02U;
  name_only.change_flags = 0x82000000U;
  name_only.extras = refr_body({std::byte{0x02}, std::byte{0x2C}, std::byte{0x08}}, false);
  forms.push_back(name_only);

  ChangeForm other_extra;
  other_extra.ref_id[2] = 0x03U;
  other_extra.change_flags = 0x82000000U;
  other_extra.extras = refr_body({std::byte{0x02}, std::byte{0x88}, std::byte{0x00}}, false);
  forms.push_back(other_extra);

  ChangeForm actor;
  actor.ref_id[2] = 0x04U;
  actor.change_flags = 0x82000000U;
  actor.form_type = 1U;
  actor.extras = refr_body({std::byte{0x02}, std::byte{0x2C}, std::byte{0x03}}, false);
  forms.push_back(actor);
  return forms;
}

struct MarkersDeleter {
  void operator()(radicle_save_markers* markers) const { radicle_save_markers_free(markers); }
};

using MarkersPtr = std::unique_ptr<radicle_save_markers, MarkersDeleter>;

MarkersPtr open_ok(const std::vector<std::uint8_t>& bytes) {
  radicle_save_markers* raw = nullptr;
  EXPECT_EQ(radicle_save_markers_open(bytes.data(), bytes.size(), &raw), RADICLE_STATUS_OK) << radicle_last_error();
  return MarkersPtr(raw);
}

radicle_save_map_marker lookup(const radicle_save_markers* markers, std::uint32_t form_id, std::int32_t expect_found) {
  radicle_save_map_marker marker{};
  std::int32_t found = -1;
  EXPECT_EQ(radicle_save_markers_lookup(markers, form_id, &marker, &found), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(found, expect_found) << form_id;
  return marker;
}

}  // namespace

TEST(CApiSaveMarkers, AnswersPerMarkerWithoutTheCallerRefindingIt) {
  const auto bytes = build_save(marker_forms());
  const auto markers = open_ok(bytes);
  ASSERT_NE(markers.get(), nullptr);

  std::size_t count = 99;
  ASSERT_EQ(radicle_save_markers_count(markers.get(), &count), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(count, 2U);

  radicle_save_map_marker first{};
  ASSERT_EQ(radicle_save_markers_at(markers.get(), 0, &first), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(first.form_id, 0x00072A48U);
  EXPECT_EQ(first.flags, 0x03U);
  EXPECT_EQ(first.visible, 1);
  EXPECT_EQ(first.can_travel_to, 1);
  EXPECT_EQ(first.discovered, 1);

  radicle_save_map_marker second{};
  ASSERT_EQ(radicle_save_markers_at(markers.get(), 1, &second), RADICLE_STATUS_OK);
  EXPECT_EQ(second.form_id, 0x0009F272U);
  EXPECT_EQ(second.flags, 0x08U);
  EXPECT_EQ(second.visible, 0);
  EXPECT_EQ(second.can_travel_to, 0);
  EXPECT_EQ(second.discovered, 0);
}

TEST(CApiSaveMarkers, LookupFindsKnownIdsAndReportsUnknownOnes) {
  const auto markers = open_ok(build_save(marker_forms()));
  ASSERT_NE(markers.get(), nullptr);

  const auto known = lookup(markers.get(), 0x0009F272U, 1);
  EXPECT_EQ(known.form_id, 0x0009F272U);
  EXPECT_EQ(known.flags, 0x08U);
  EXPECT_EQ(known.visible, 0);

  const auto skipped = lookup(markers.get(), 0x00082138U, 0);
  EXPECT_EQ(skipped.form_id, 0U);
  EXPECT_EQ(skipped.flags, 0U);
  EXPECT_EQ(skipped.discovered, 0);
  lookup(markers.get(), 0x00100000U, 0);
}

TEST(CApiSaveMarkers, HandleSurvivesTheCallersBuffer) {
  auto bytes = build_save(marker_forms());
  const auto markers = open_ok(bytes);
  ASSERT_NE(markers.get(), nullptr);
  std::fill(bytes.begin(), bytes.end(), std::uint8_t{0xCC});

  const auto known = lookup(markers.get(), 0x00072A48U, 1);
  EXPECT_EQ(known.flags, 0x03U);
  EXPECT_EQ(known.discovered, 1);
}

TEST(CApiSaveMarkers, BadInputFailsCleanly) {
  const std::vector<std::uint8_t> garbage(64, 0x41);
  auto* out = reinterpret_cast<radicle_save_markers*>(0x1);
  EXPECT_EQ(radicle_save_markers_open(garbage.data(), garbage.size(), &out), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(out, nullptr);
  EXPECT_STRNE(radicle_last_error(), "");

  out = reinterpret_cast<radicle_save_markers*>(0x1);
  EXPECT_EQ(radicle_save_markers_open(nullptr, 0, &out), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(out, nullptr);

  const auto bytes = build_save(marker_forms());
  EXPECT_EQ(radicle_save_markers_open(nullptr, 5, &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_save_markers_open(bytes.data(), bytes.size(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiSaveMarkers, NullAndRangeArgumentsAreInvalid) {
  const auto markers = open_ok(build_save(marker_forms()));
  ASSERT_NE(markers.get(), nullptr);

  radicle_save_map_marker marker{};
  marker.form_id = 7;
  std::int32_t found = 1;
  std::size_t count = 9;
  EXPECT_EQ(radicle_save_markers_count(nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(count, 0U);
  EXPECT_EQ(radicle_save_markers_count(markers.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_save_markers_at(markers.get(), 2, &marker), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(marker.form_id, 0U);
  EXPECT_NE(std::string(radicle_last_error()).find("out of range"), std::string::npos);
  EXPECT_EQ(radicle_save_markers_at(nullptr, 0, &marker), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_save_markers_at(markers.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  found = 1;
  EXPECT_EQ(radicle_save_markers_lookup(markers.get(), 0x00072A48U, &marker, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(found, 1);
  EXPECT_EQ(radicle_save_markers_lookup(nullptr, 0x00072A48U, &marker, &found), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_save_markers_free(nullptr);
}
}  // namespace part_test_c_api_save_markers

namespace part_test_c_api_maintenance {
namespace {

std::vector<std::byte> plugin_bytes(std::initializer_list<std::string_view> masters,
                                    std::initializer_list<std::pair<std::uint32_t, std::uint32_t>> keywords) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(keywords.size()));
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
  for (const auto& [form_id, flags] : keywords) {
    const auto record = fo4::test::begin_record(out, "KYWD", flags, form_id);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"Kw\0", 3});
    fo4::test::end_record(out, record);
  }
  fo4::test::end_group(out, group);
  return out.bytes;
}

std::string write_file(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
  std::ofstream(path, std::ios::binary)
      .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  const auto text = path.u8string();
  return {text.begin(), text.end()};
}

std::vector<std::string> take(char** strings, size_t count) {
  std::vector<std::string> out(strings, strings + count);
  radicle_free_string_array(strings, count);
  return out;
}

}  // namespace

TEST(CApiMaintenance, ReportsItmDeletedAndUnusedMasters) {
  const auto root = std::filesystem::temp_directory_path() /
                    ("radicle_c_maintenance_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::create_directories(root);
  const auto base = write_file(root / "Base.esm", plugin_bytes({}, {{0x000800, 0}}));
  const auto unused = write_file(root / "Unused.esm", plugin_bytes({}, {{0x000800, 0}}));
  const auto patch = write_file(root / "Patch.esp",
                                plugin_bytes({"Base.esm", "Unused.esm"}, {{0x00000800, 0}, {0x02000900, 0x20}}));
  const char* paths[] = {base.c_str(), unused.c_str(), patch.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 3, &env), RADICLE_STATUS_OK) << radicle_last_error();

  char** strings = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_env_identical_to_master(env, "Patch.esp", 0, &strings, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take(strings, count), std::vector<std::string>{"000800:Base.esm\tKYWD\tBase.esm"});

  radicle_plugin* handle = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(patch.c_str(), &handle), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_plugin_remove_identical_to_master(handle, env, &strings, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take(strings, count), std::vector<std::string>{"000800:Base.esm\tKYWD\tBase.esm"});
  ASSERT_EQ(radicle_plugin_remove_identical_to_master(handle, env, &strings, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(take(strings, count), std::vector<std::string>{});
  radicle_plugin_destroy(handle);

  ASSERT_EQ(radicle_plugin_read_file(patch.c_str(), &handle), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_plugin_set_localized_flag(handle, 1), RADICLE_STATUS_OK) << radicle_last_error();
  int32_t localized = 0;
  ASSERT_EQ(radicle_plugin_is_localized(handle, &localized), RADICLE_STATUS_OK);
  EXPECT_EQ(localized, 1);
  EXPECT_EQ(radicle_plugin_remove_identical_to_master(handle, env, &strings, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(radicle_plugin_is_localized(handle, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_plugin_destroy(handle);

  size_t records = 0, references = 0, navmeshes = 0;
  ASSERT_EQ(radicle_env_deleted_counts(env, "Patch.esp", &records, &references, &navmeshes), RADICLE_STATUS_OK);
  EXPECT_EQ(records, 1u);
  EXPECT_EQ(references, 0u);

  int32_t complete = 0;
  ASSERT_EQ(radicle_env_unused_masters(env, "Patch.esp", &strings, &count, &complete), RADICLE_STATUS_OK);
  EXPECT_EQ(complete, 1);
  EXPECT_EQ(take(strings, count), std::vector<std::string>{"Unused.esm"});

  EXPECT_EQ(radicle_env_unused_masters(env, "Missing.esp", &strings, &count, &complete), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_env_deleted_counts(env, nullptr, &records, &references, &navmeshes),
            RADICLE_STATUS_INVALID_ARGUMENT);
  size_t native = 0, out_of_range = 0, capacity = 0;
  ASSERT_EQ(radicle_env_esl_eligibility(env, "Patch.esp", &native, &out_of_range, &capacity), RADICLE_STATUS_OK);
  EXPECT_EQ(native, 1u);
  EXPECT_EQ(out_of_range, 0u);
  EXPECT_EQ(capacity, 0xFFEu);

  radicle_env_destroy(env);
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
}

TEST(CApiMaintenance, EslEligibilityMatchesTheTargetFloorForMasterlessPlugins) {
  const auto root = std::filesystem::temp_directory_path() /
                    ("radicle_c_esl_floor_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::create_directories(root);
  const auto base = write_file(root / "Base.esm", plugin_bytes({}, {{0x000800, 0}}));
  const auto masterless = write_file(root / "Masterless.esp", plugin_bytes({}, {{0x000700, 0}, {0x000800, 0}}));
  const auto mastered = write_file(root / "Mastered.esp", plugin_bytes({"Base.esm"}, {{0x01000700, 0}, {0x01000000, 0}}));
  const char* paths[] = {base.c_str(), masterless.c_str(), mastered.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 3, &env), RADICLE_STATUS_OK) << radicle_last_error();

  size_t native = 0, out_of_range = 0, capacity = 0;
  ASSERT_EQ(radicle_env_esl_eligibility(env, "Masterless.esp", &native, &out_of_range, &capacity), RADICLE_STATUS_OK);
  EXPECT_EQ(native, 2u);
  EXPECT_EQ(out_of_range, 1u);
  EXPECT_EQ(capacity, 0x800u);

  ASSERT_EQ(radicle_env_esl_eligibility(env, "Mastered.esp", &native, &out_of_range, &capacity), RADICLE_STATUS_OK);
  EXPECT_EQ(native, 2u);
  EXPECT_EQ(out_of_range, 1u);
  EXPECT_EQ(capacity, 0xFFEu);

  radicle_env_destroy(env);
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
}

TEST(CApiMaintenance, UndeletesNameOnlyReferenceFromItsMasterAndSkipsNavmeshPlugins) {
  const std::string name{'\x01', '\x08', '\0', '\0'};
  const auto master = fo4::test::build_plugin(fo4::test::CellPlugin{
      .name = "Fallout4.esm",
      .ref_subs = {{"NAME", name}, {"DATA", fo4::test::position_data(1.0f, 2.0f, 3.0f)}},
  });
  auto patch = fo4::test::build_plugin(fo4::test::CellPlugin{
      .name = "Patch.esp",
      .masters = {"Fallout4.esm"},
      .cell_form = 0x01000900,
      .ref_flags = fo4::RecordFlags::deleted,
      .ref_subs = {{"NAME", name}},
  });
  fo4::test::ByteWriter navmesh;
  const auto group = fo4::test::begin_group(navmesh, "NAVM", 0);
  fo4::test::put_record(navmesh, "NAVM", fo4::RecordFlags::deleted, 0x802, {});
  fo4::test::end_group(navmesh, group);
  patch.insert(patch.end(), navmesh.bytes.begin(), navmesh.bytes.end());

  fo4::test::TempDataDir dir;
  dir.write("Fallout4.esm", master, 1);
  dir.write("Patch.esp", patch, 2);
  const auto base_path = (dir.path() / "Fallout4.esm").string();
  const auto patch_path = (dir.path() / "Patch.esp").string();
  const char* paths[] = {base_path.c_str(), patch_path.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 2, &env), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(patch_path.c_str(), &plugin), RADICLE_STATUS_OK) << radicle_last_error();

  radicle_undelete_counts counts{};
  ASSERT_EQ(radicle_plugin_undelete_and_disable_references(plugin, env, 1, &counts), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(counts.navmeshes, 1u);
  EXPECT_EQ(counts.undeleted, 0u);

  ASSERT_EQ(radicle_plugin_undelete_and_disable_references(plugin, env, 0, &counts), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(counts.undeleted, 1u);
  EXPECT_EQ(counts.non_reference, 1u);
  EXPECT_EQ(counts.incomplete, 0u);

  uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_plugin_write_bytes(plugin, &bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const std::vector<std::byte> written(reinterpret_cast<const std::byte*>(bytes),
                                       reinterpret_cast<const std::byte*>(bytes) + size);
  radicle_free_bytes(bytes);
  const auto reread = fo4::read_plugin(written, "Patch.esp");
  const auto* record = fo4::find_record(reread, fo4::FormKey::parse("000800:Fallout4.esm"));
  ASSERT_NE(record, nullptr);
  EXPECT_FALSE(record->header.flags.is_deleted());
  EXPECT_TRUE(record->header.flags.test(fo4::RecordFlags::initially_disabled));
  const auto transform = fo4::forms::decode_placed_reference(reread, *record)->transform;
  EXPECT_FLOAT_EQ(transform.x, 1.0f);
  EXPECT_FLOAT_EQ(transform.z, -30000.0f);

  radicle_plugin_destroy(plugin);
  radicle_env_destroy(env);
}
}  // namespace part_test_c_api_maintenance
