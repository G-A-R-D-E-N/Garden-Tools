#include "fo4/c_api.h"
#include "fo4/c_api_save.h"
#include "fo4/save/save_file.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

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
