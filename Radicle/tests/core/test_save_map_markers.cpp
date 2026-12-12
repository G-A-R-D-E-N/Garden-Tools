#include "fo4/save/map_markers.hpp"
#include "fo4/save/save_file.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {

using fo4::save::SaveFile;

void put_u8(std::vector<std::byte>& out, std::uint32_t value) {
  out.push_back(static_cast<std::byte>(value & 0xFFU));
}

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
  for (const char ch : text) {
    put_u8(out, static_cast<unsigned char>(ch));
  }
}

void patch_u32(std::vector<std::byte>& out, std::size_t offset, std::uint32_t value) {
  out[offset] = static_cast<std::byte>(value & 0xFFU);
  out[offset + 1] = static_cast<std::byte>((value >> 8) & 0xFFU);
  out[offset + 2] = static_cast<std::byte>((value >> 16) & 0xFFU);
  out[offset + 3] = static_cast<std::byte>((value >> 24) & 0xFFU);
}

struct ChangeFormFixture {
  std::array<std::uint8_t, 3> ref_id{0, 0, 0};
  std::uint32_t change_flags{0};
  std::uint8_t form_type{0};
  std::vector<std::byte> body;
};

std::vector<std::byte> build_save(const std::vector<ChangeFormFixture>& forms) {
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
  for (const char ch : std::string("FO4_SAVEGAME")) {
    put_u8(file, static_cast<unsigned char>(ch));
  }
  put_u32(file, static_cast<std::uint32_t>(header.size()));
  file.insert(file.end(), header.begin(), header.end());
  put_u32(file, 0x11223344U);
  put_u8(file, 68U);
  put_wstring(file, "1.10.984");
  put_u32(file, static_cast<std::uint32_t>(plugins.size()));
  file.insert(file.end(), plugins.begin(), plugins.end());

  const std::size_t loc_offset = file.size();
  for (std::size_t i = 0; i < 25U; ++i) {
    put_u32(file, 0U);
  }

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
    put_u8(file, static_cast<std::uint32_t>(form.body.size()));
    put_u8(file, 0U);
    file.insert(file.end(), form.body.begin(), form.body.end());
  }

  const auto gd3_offset = static_cast<std::uint32_t>(file.size());

  const auto formid_offset = static_cast<std::uint32_t>(file.size());
  put_u32(file, 6U);
  put_u32(file, 0x00072A48U);
  put_u32(file, 0x0009F272U);
  put_u32(file, 0x00082138U);
  put_u32(file, 0x00100000U);
  put_u32(file, 0x00100001U);
  put_u32(file, 0x00100002U);

  patch_u32(file, loc_offset + 0U, formid_offset);
  patch_u32(file, loc_offset + 4U, 0U);
  patch_u32(file, loc_offset + 8U, gd1_offset);
  patch_u32(file, loc_offset + 12U, gd2_offset);
  patch_u32(file, loc_offset + 16U, cf_offset);
  patch_u32(file, loc_offset + 20U, gd3_offset);
  patch_u32(file, loc_offset + 24U, 1U);
  patch_u32(file, loc_offset + 28U, 0U);
  patch_u32(file, loc_offset + 32U, 0U);
  patch_u32(file, loc_offset + 36U, static_cast<std::uint32_t>(forms.size()));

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
