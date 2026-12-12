#include "fo4/papyrus/save_state.hpp"
#include "fo4/save/papyrus_section.hpp"
#include "fo4/save/save_file.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {

using fo4::save::PapyrusSectionHeader;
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

std::vector<std::byte> build_papyrus_section_v2() {
  std::vector<std::byte> sec;
  put_u16(sec, 2U);
  const std::vector<std::string> strings = {"QuestScript", "Quest", "iStage", "Int"};
  put_u32(sec, static_cast<std::uint32_t>(strings.size()));
  for (const auto& s : strings) {
    put_wstring(sec, s);
  }
  put_u32(sec, 1U);
  put_u32(sec, 0U);
  put_u32(sec, 1U);
  put_u32(sec, 1U);
  put_u32(sec, 2U);
  put_u32(sec, 3U);

  put_u32(sec, 2U);
  put_u32(sec, 1001U);
  put_u32(sec, 0U);
  put_u16(sec, 0x0001U);
  put_u16(sec, 0x0000U);
  put_u8(sec, 0x40U);
  put_u8(sec, 0x01U);
  put_u8(sec, 0x23U);
  put_u8(sec, 1U);
  put_u32(sec, 1002U);
  put_u32(sec, 0U);
  put_u16(sec, 0x0002U);
  put_u16(sec, 0x0004U);
  put_u8(sec, 0x80U);
  put_u8(sec, 0x00U);
  put_u8(sec, 0x05U);
  put_u8(sec, 0U);
  return sec;
}

std::vector<std::byte> build_synthetic_fos(bool include_papyrus = true,
                                           std::uint8_t change_form_len_code = 0U) {
  std::vector<std::byte> header;
  put_u32(header, fo4::save::k_save_version);
  put_u32(header, 42U);
  put_wstring(header, "Nate");
  put_u32(header, 18U);
  put_wstring(header, "Sanctuary Hills");
  put_wstring(header, "0d.5h.12m");
  put_wstring(header, "HumanRace");
  put_u16(header, 0U);
  put_f32(header, 250.0F);
  put_f32(header, 500.0F);
  put_u64(header, 0x01DD26F9A3BF2C30ULL);
  put_u32(header, 1U);
  put_u32(header, 1U);

  std::vector<std::byte> plugins;
  put_u8(plugins, 2U);
  put_wstring(plugins, "Fallout4.esm");
  put_wstring(plugins, "DLCCoast.esm");
  put_u16(plugins, 1U);
  put_wstring(plugins, "ccBGSFO4001.esl");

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
  put_u32(file, 100U);
  put_u32(file, 2U);
  put_u16(file, 0xCAFEU);

  const auto cf_offset = static_cast<std::uint32_t>(file.size());
  put_u8(file, 0x40U);
  put_u8(file, 0x00U);
  put_u8(file, 0x14U);
  put_u32(file, 0x00000003U);
  put_u8(file, static_cast<std::uint8_t>((0U << 6) | 15U));
  put_u8(file, 68U);
  put_u8(file, 3U);
  put_u8(file, 0U);
  put_u8(file, 0xAAU);
  put_u8(file, 0xBBU);
  put_u8(file, 0xCCU);

  put_u8(file, 0x80U);
  put_u8(file, 0x01U);
  put_u8(file, 0x02U);
  put_u32(file, 0x000000F0U);
  put_u8(file, static_cast<std::uint8_t>((change_form_len_code << 6) | 22U));
  put_u8(file, 68U);
  if (change_form_len_code == 0U) {
    put_u8(file, 2U);
    put_u8(file, 16U);
  } else if (change_form_len_code == 1U) {
    put_u16(file, 2U);
    put_u16(file, 16U);
  } else if (change_form_len_code == 2U) {
    put_u32(file, 2U);
    put_u32(file, 16U);
  }
  put_u8(file, 0x11U);
  put_u8(file, 0x22U);

  const auto gd3_offset = static_cast<std::uint32_t>(file.size());
  std::uint32_t gd3_count = 0U;
  if (include_papyrus) {
    const auto papyrus_bytes = build_papyrus_section_v2();
    put_u32(file, fo4::save::k_global_data_type_papyrus);
    put_u32(file, static_cast<std::uint32_t>(papyrus_bytes.size()));
    file.insert(file.end(), papyrus_bytes.begin(), papyrus_bytes.end());
    gd3_count = 1U;
  }

  const auto formid_offset = static_cast<std::uint32_t>(file.size());
  put_u32(file, 3U);
  put_u32(file, 0x00000014U);
  put_u32(file, 0x01000800U);
  put_u32(file, 0xFE000001U);

  patch_u32(file, loc_offset + 0U, formid_offset);
  patch_u32(file, loc_offset + 4U, 0U);
  patch_u32(file, loc_offset + 8U, gd1_offset);
  patch_u32(file, loc_offset + 12U, gd2_offset);
  patch_u32(file, loc_offset + 16U, cf_offset);
  patch_u32(file, loc_offset + 20U, gd3_offset);
  patch_u32(file, loc_offset + 24U, 1U);
  patch_u32(file, loc_offset + 28U, 1U);
  patch_u32(file, loc_offset + 32U, gd3_count);
  patch_u32(file, loc_offset + 36U, 2U);

  return file;
}

}  // namespace

TEST(SaveFile, ParsesExpandedTablesChangeFormsAndPapyrusHeader) {
  const auto bytes = build_synthetic_fos(true, 1U);
  SaveFile save;
  std::string error;
  ASSERT_TRUE(fo4::save::parse_save_file(bytes, save, error)) << error;

  EXPECT_EQ(save.header.player_name, "Nate");
  EXPECT_EQ(save.header.plugins.size(), 2U);
  EXPECT_EQ(save.header.light_plugins.size(), 1U);
  EXPECT_EQ(save.header.light_plugins[0], "ccBGSFO4001.esl");

  ASSERT_EQ(save.global_data_table_1.size(), 1U);
  EXPECT_EQ(save.global_data_table_1[0].type, fo4::save::k_global_data_type_globals);
  EXPECT_EQ(SaveFile::global_data_bytes(bytes, save.global_data_table_1[0]).size(), 4U);

  ASSERT_EQ(save.global_data_table_2.size(), 1U);
  EXPECT_EQ(save.global_data_table_2[0].type, 100U);

  ASSERT_EQ(save.global_data_table_3.size(), 1U);
  EXPECT_EQ(save.global_data_table_3[0].type, fo4::save::k_global_data_type_papyrus);

  ASSERT_EQ(save.form_id_array.size(), 3U);
  EXPECT_EQ(save.form_id_array[0], 0x00000014U);
  EXPECT_EQ(save.form_id_array[2], 0xFE000001U);

  ASSERT_EQ(save.change_forms.size(), 2U);
  EXPECT_EQ(save.change_forms[0].ref_id_type(), 1U);
  EXPECT_EQ(save.change_forms[0].ref_id_value(), 0x000014U);
  EXPECT_EQ(save.change_forms[0].form_type, 15U);
  EXPECT_FALSE(save.change_forms[0].is_compressed());
  EXPECT_EQ(SaveFile::change_form_bytes(bytes, save.change_forms[0]).size(), 3U);

  EXPECT_EQ(save.change_forms[1].ref_id_type(), 2U);
  EXPECT_EQ(save.change_forms[1].form_type, 22U);
  EXPECT_TRUE(save.change_forms[1].is_compressed());
  EXPECT_EQ(save.change_forms[1].uncompressed_length, 16U);
  EXPECT_EQ(SaveFile::change_form_bytes(bytes, save.change_forms[1]).size(), 2U);

  ASSERT_TRUE(save.papyrus_header.has_value());
  EXPECT_EQ(save.papyrus_header->header_version, 2U);
  EXPECT_EQ(save.papyrus_header->string_count, 4U);
  EXPECT_EQ(save.papyrus_header->script_count, 1U);
  ASSERT_EQ(save.papyrus_header->scripts.size(), 1U);
  EXPECT_EQ(save.papyrus_header->scripts[0].name, "QuestScript");
  EXPECT_EQ(save.papyrus_header->scripts[0].type, "Quest");
  EXPECT_EQ(save.papyrus_header->scripts[0].member_count, 1U);
  EXPECT_EQ(save.papyrus_header->instance_count, 2U);
  ASSERT_EQ(save.papyrus_header->instances.size(), 2U);
  EXPECT_EQ(save.papyrus_header->instances[0].id, 1001U);
  EXPECT_EQ(save.papyrus_header->instances[0].script_name, "QuestScript");
  EXPECT_EQ(save.papyrus_header->instances[1].used, 0U);
}

TEST(SaveFile, FindChangeFormsResolvesEveryRefIdKind) {
  const auto bytes = build_synthetic_fos(false, 0U);
  SaveFile save;
  std::string error;
  ASSERT_TRUE(fo4::save::parse_save_file(bytes, save, error)) << error;

  EXPECT_EQ(fo4::save::find_change_forms(save, 0x00000014U), (std::vector<std::size_t>{0U}));
  EXPECT_EQ(fo4::save::find_change_forms(save, 0xFF000102U), (std::vector<std::size_t>{1U}));
  EXPECT_TRUE(fo4::save::find_change_forms(save, 0x00000102U).empty());
  EXPECT_TRUE(fo4::save::find_change_forms(save, 0x00000007U).empty());

  fo4::save::ChangeFormHeader indexed = save.change_forms[0];
  indexed.ref_id = {0x00U, 0x00U, 0x02U};
  fo4::save::ChangeFormHeader past_array = save.change_forms[0];
  past_array.ref_id = {0x00U, 0x00U, 0x09U};
  fo4::save::ChangeFormHeader reserved_kind = save.change_forms[0];
  reserved_kind.ref_id = {0xC0U, 0x00U, 0x01U};
  save.change_forms.push_back(indexed);
  save.change_forms.push_back(past_array);
  save.change_forms.push_back(reserved_kind);

  EXPECT_EQ(fo4::save::find_change_forms(save, 0x01000800U), (std::vector<std::size_t>{2U}));
  EXPECT_EQ(fo4::save::find_change_forms(save, 0x00000014U), (std::vector<std::size_t>{0U}));
  EXPECT_TRUE(fo4::save::find_change_forms(save, 0U).empty());
}

TEST(SaveFile, Supports4ByteChangeFormLengthsAndMissingPapyrusSection) {
  const auto bytes = build_synthetic_fos(false, 2U);
  SaveFile save;
  std::string error;
  ASSERT_TRUE(fo4::save::parse_save_file(bytes, save, error)) << error;
  EXPECT_FALSE(save.papyrus_header.has_value());
  ASSERT_EQ(save.change_forms.size(), 2U);
  EXPECT_EQ(save.change_forms[1].length_size_code, 2U);
  EXPECT_EQ(save.change_forms[1].stored_length, 2U);
  EXPECT_EQ(save.change_forms[1].uncompressed_length, 16U);
}

TEST(SaveFile, RejectsInvalidChangeFormLengthCodeAndTruncatedPayload) {
  const auto invalid_code = build_synthetic_fos(false, 3U);
  SaveFile save;
  std::string error;
  EXPECT_FALSE(fo4::save::parse_save_file(invalid_code, save, error));
  EXPECT_NE(error.find("size code"), std::string::npos) << error;

  auto truncated = build_synthetic_fos(true, 0U);
  truncated.resize(truncated.size() - 6U);
  EXPECT_FALSE(fo4::save::parse_save_file(truncated, save, error));
}

TEST(PapyrusBinarySection, BridgeInPapyrusNamespaceParsesAndRejectsBadCounts) {
  const auto sec = build_papyrus_section_v2();
  fo4::papyrus::BinarySaveSectionHeader header;
  std::string error;
  ASSERT_TRUE(fo4::papyrus::parseBinarySaveSectionHeader(sec, header, error)) << error;
  EXPECT_EQ(header.script_count, 1U);
  EXPECT_EQ(header.instance_count, 2U);

  std::vector<std::byte> bogus;
  put_u16(bogus, 2U);
  put_u32(bogus, 0x0FFFFFFFU);
  PapyrusSectionHeader out;
  EXPECT_FALSE(fo4::save::parse_papyrus_section_header(bogus, out, error));
  EXPECT_NE(error.find("exceeds"), std::string::npos) << error;
}
