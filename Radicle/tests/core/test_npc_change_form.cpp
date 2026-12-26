#include "core_test_common.hpp"
#include "fo4/save/npc_change_form.hpp"
#include "fo4/save/save_file.hpp"

#include <zlib.h>

namespace {

using fo4::save::ChangeFormCompression;
using fo4::save::ChangeFormHeader;
using fo4::save::ChangeFormOverride;
using fo4::save::ChangeFormPayloadStatus;
using fo4::save::NpcAppearanceDecodeStatus;
using fo4::save::PlayerChangeFormRole;
using fo4::save::SaveFile;
using fo4::save::SaveFileOverrides;

struct SyntheticChangeForm {
  std::array<std::uint8_t, 3> ref_id{0U, 0U, 0U};
  std::uint32_t change_flags{0U};
  std::uint8_t form_type{0U};
  std::uint8_t length_size_code{0U};
  std::uint8_t version{68U};
  std::uint32_t uncompressed_length{0U};
  std::vector<std::byte> payload;
};

std::vector<std::byte> zlib_compress_bytes(std::span<const std::byte> data) {
  uLongf bound = compressBound(static_cast<uLong>(data.size()));
  std::vector<std::byte> packed(static_cast<std::size_t>(bound));
  const int rc = compress2(reinterpret_cast<Bytef*>(packed.data()), &bound,
                           reinterpret_cast<const Bytef*>(data.data()),
                           static_cast<uLong>(data.size()), Z_DEFAULT_COMPRESSION);
  EXPECT_EQ(rc, Z_OK);
  packed.resize(static_cast<std::size_t>(bound));
  return packed;
}

void write_cf_len(std::vector<std::byte>& out, std::uint8_t code, std::uint32_t value) {
  if (code == 0U) {
    fo4::test::core_common::put_u8(out, value);
  } else if (code == 1U) {
    fo4::test::core_common::put_u16(out, value);
  } else {
    fo4::test::core_common::put_u32(out, value);
  }
}

std::vector<std::byte> build_fos(const std::vector<SyntheticChangeForm>& forms,
                                 const std::vector<std::uint32_t>& form_ids) {
  std::vector<std::byte> header;
  fo4::test::core_common::put_u32(header, fo4::save::k_save_version);
  fo4::test::core_common::put_u32(header, 1U);
  fo4::test::core_common::put_wstring(header, "Nate");
  fo4::test::core_common::put_u32(header, 10U);
  fo4::test::core_common::put_wstring(header, "Sanctuary");
  fo4::test::core_common::put_wstring(header, "000.01.00");
  fo4::test::core_common::put_wstring(header, "HumanRace");
  fo4::test::core_common::put_u16(header, 0U);
  fo4::test::core_common::put_f32(header, 0.0F);
  fo4::test::core_common::put_f32(header, 100.0F);
  fo4::test::core_common::put_u64(header, 0ULL);
  fo4::test::core_common::put_u32(header, 0U);
  fo4::test::core_common::put_u32(header, 0U);

  std::vector<std::byte> plugins;
  fo4::test::core_common::put_u8(plugins, 1U);
  fo4::test::core_common::put_wstring(plugins, "Fallout4.esm");

  std::vector<std::byte> file;
  for (const char ch : std::string("FO4_SAVEGAME")) {
    fo4::test::core_common::put_u8(file, static_cast<unsigned char>(ch));
  }
  fo4::test::core_common::put_u32(file, static_cast<std::uint32_t>(header.size()));
  file.insert(file.end(), header.begin(), header.end());
  fo4::test::core_common::put_u8(file, 68U);
  fo4::test::core_common::put_wstring(file, "1.10.163");
  fo4::test::core_common::put_u32(file, static_cast<std::uint32_t>(plugins.size()));
  file.insert(file.end(), plugins.begin(), plugins.end());

  const std::size_t loc_offset = file.size();
  for (std::size_t i = 0; i < 25U; ++i) {
    fo4::test::core_common::put_u32(file, 0U);
  }

  const auto gd1_offset = static_cast<std::uint32_t>(file.size());
  const auto gd2_offset = static_cast<std::uint32_t>(file.size());
  const auto cf_offset = static_cast<std::uint32_t>(file.size());
  for (const auto& cf : forms) {
    fo4::test::core_common::put_u8(file, cf.ref_id[0]);
    fo4::test::core_common::put_u8(file, cf.ref_id[1]);
    fo4::test::core_common::put_u8(file, cf.ref_id[2]);
    fo4::test::core_common::put_u32(file, cf.change_flags);
    fo4::test::core_common::put_u8(file, static_cast<std::uint8_t>(((cf.length_size_code & 0x03U) << 6) | (cf.form_type & 0x3FU)));
    fo4::test::core_common::put_u8(file, cf.version);
    write_cf_len(file, cf.length_size_code, static_cast<std::uint32_t>(cf.payload.size()));
    write_cf_len(file, cf.length_size_code, cf.uncompressed_length);
    file.insert(file.end(), cf.payload.begin(), cf.payload.end());
  }

  const auto gd3_offset = static_cast<std::uint32_t>(file.size());
  const auto formid_offset = static_cast<std::uint32_t>(file.size());
  fo4::test::core_common::put_u32(file, static_cast<std::uint32_t>(form_ids.size()));
  for (const std::uint32_t fid : form_ids) {
    fo4::test::core_common::put_u32(file, fid);
  }

  fo4::test::core_common::patch_u32(file, loc_offset + 0U, formid_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 4U, 0U);
  fo4::test::core_common::patch_u32(file, loc_offset + 8U, gd1_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 12U, gd2_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 16U, cf_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 20U, gd3_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 24U, 0U);
  fo4::test::core_common::patch_u32(file, loc_offset + 28U, 0U);
  fo4::test::core_common::patch_u32(file, loc_offset + 32U, 0U);
  fo4::test::core_common::patch_u32(file, loc_offset + 36U, static_cast<std::uint32_t>(forms.size()));
  return file;
}

}  // namespace

TEST(NpcChangeForm, ExtractsUncompressedAndZlibPayloads) {
  const std::vector<std::byte> plain{std::byte{0x10}, std::byte{0x20}, std::byte{0x30}, std::byte{0x40}};
  const std::vector<std::byte> repeated(64U, std::byte{0x5A});
  const auto packed = zlib_compress_bytes(repeated);

  SyntheticChangeForm raw_cf;
  raw_cf.ref_id = {0x40U, 0x00U, 0x07U};
  raw_cf.change_flags = fo4::save::k_change_form_flag_form_flags;
  raw_cf.form_type = 9U;
  raw_cf.payload = plain;

  SyntheticChangeForm zlib_cf;
  zlib_cf.ref_id = {0x40U, 0x00U, 0x14U};
  zlib_cf.change_flags = 0x00000002U;
  zlib_cf.form_type = 1U;
  zlib_cf.uncompressed_length = static_cast<std::uint32_t>(repeated.size());
  zlib_cf.payload = packed;

  const auto bytes = build_fos({raw_cf, zlib_cf}, {});
  SaveFile save;
  std::string error;
  ASSERT_TRUE(fo4::save::parse_save_file(bytes, save, error)) << error;
  ASSERT_EQ(save.change_forms.size(), 2U);

  const auto p0 = fo4::save::extract_change_form_payload(bytes, save.change_forms[0]);
  EXPECT_TRUE(p0.ok());
  EXPECT_EQ(p0.compression, ChangeFormCompression::Uncompressed);
  EXPECT_EQ(p0.bytes, plain);

  const auto p1 = fo4::save::extract_change_form_payload(bytes, save.change_forms[1]);
  EXPECT_TRUE(p1.ok());
  EXPECT_EQ(p1.compression, ChangeFormCompression::Zlib);
  EXPECT_EQ(p1.bytes, repeated);
}

TEST(NpcChangeForm, RejectsInvalidCompressionExpansionBoundsAndTruncation) {
  const std::vector<std::byte> raw{std::byte{0xDE}, std::byte{0xAD}, std::byte{0xBE}, std::byte{0xEF}};

  ChangeFormHeader oob;
  oob.data_offset = raw.size();
  oob.stored_length = 4U;
  const auto r_oob = fo4::save::extract_change_form_payload(raw, oob);
  EXPECT_EQ(r_oob.status, ChangeFormPayloadStatus::OutOfBounds);

  ChangeFormHeader empty_comp;
  empty_comp.data_offset = 0U;
  empty_comp.stored_length = 0U;
  empty_comp.uncompressed_length = 16U;
  const auto r_empty = fo4::save::extract_change_form_payload(raw, empty_comp);
  EXPECT_EQ(r_empty.status, ChangeFormPayloadStatus::EmptyCompressedStream);

  ChangeFormHeader bomb;
  bomb.data_offset = 0U;
  bomb.stored_length = 4U;
  bomb.uncompressed_length = 100000U;
  const auto r_bomb = fo4::save::extract_change_form_payload(raw, bomb);
  EXPECT_EQ(r_bomb.status, ChangeFormPayloadStatus::ExpansionLimitExceeded);

  ChangeFormHeader bad_codec;
  bad_codec.data_offset = 0U;
  bad_codec.stored_length = 4U;
  bad_codec.uncompressed_length = 8U;
  const auto r_bad = fo4::save::extract_change_form_payload(raw, bad_codec);
  EXPECT_EQ(r_bad.status, ChangeFormPayloadStatus::UnsupportedOrInvalidCompression);

  const std::vector<std::byte> text(32U, std::byte{0x41});
  const auto packed = zlib_compress_bytes(text);
  ChangeFormHeader wrong_len;
  wrong_len.data_offset = 0U;
  wrong_len.stored_length = static_cast<std::uint32_t>(packed.size());
  wrong_len.uncompressed_length = 16U;
  const auto r_mismatch = fo4::save::extract_change_form_payload(packed, wrong_len);
  EXPECT_EQ(r_mismatch.status, ChangeFormPayloadStatus::UnsupportedOrInvalidCompression);
}

TEST(NpcChangeForm, InspectsPlayerBaseAndReferenceChangeForms) {
  const std::vector<std::byte> base_body(12U, std::byte{0x22});
  const std::vector<std::byte> ref_plain(48U, std::byte{0x33});

  SyntheticChangeForm ref_cf;
  ref_cf.ref_id = {0x40U, 0x00U, 0x14U};
  ref_cf.change_flags = 0x00000010U;
  ref_cf.form_type = 1U;
  ref_cf.uncompressed_length = static_cast<std::uint32_t>(ref_plain.size());
  ref_cf.payload = zlib_compress_bytes(ref_plain);

  SyntheticChangeForm base_cf;
  base_cf.ref_id = {0x40U, 0x00U, 0x07U};
  base_cf.change_flags = fo4::save::k_change_form_flag_form_flags | 0x00000008U;
  base_cf.form_type = 9U;
  base_cf.payload = base_body;

  const auto bytes = build_fos({ref_cf, base_cf}, {});
  SaveFile save;
  std::string error;
  ASSERT_TRUE(fo4::save::parse_save_file(bytes, save, error)) << error;

  const auto candidates = fo4::save::inspect_player_change_forms(bytes, save);
  ASSERT_EQ(candidates.size(), 2U);
  EXPECT_EQ(candidates[0].form_id, fo4::save::k_player_base_form_id);
  EXPECT_EQ(candidates[0].role, PlayerChangeFormRole::BaseNpc);
  EXPECT_EQ(candidates[0].change_form_index, 1U);
  EXPECT_TRUE(candidates[0].has_form_flags_bit);
  EXPECT_EQ(candidates[0].payload_size, base_body.size());
  EXPECT_EQ(candidates[0].compression, ChangeFormCompression::Uncompressed);

  EXPECT_EQ(candidates[1].form_id, fo4::save::k_player_ref_form_id);
  EXPECT_EQ(candidates[1].role, PlayerChangeFormRole::PlayerReference);
  EXPECT_EQ(candidates[1].change_form_index, 0U);
  EXPECT_FALSE(candidates[1].has_form_flags_bit);
  EXPECT_EQ(candidates[1].payload_size, ref_plain.size());
  EXPECT_EQ(candidates[1].compression, ChangeFormCompression::Zlib);
}

TEST(NpcChangeForm, DecodeAppearanceFailsClosedWithExplicitDiagnostics) {
  SyntheticChangeForm empty_cf;
  empty_cf.ref_id = {0x40U, 0x00U, 0x07U};
  empty_cf.change_flags = 0U;
  empty_cf.form_type = 9U;

  SyntheticChangeForm bad_comp_cf;
  bad_comp_cf.ref_id = {0x00U, 0x00U, 0x01U};
  bad_comp_cf.change_flags = 0x00000004U;
  bad_comp_cf.form_type = 9U;
  bad_comp_cf.uncompressed_length = 24U;
  bad_comp_cf.payload = {std::byte{0x01}, std::byte{0x02}, std::byte{0x03}};

  SyntheticChangeForm valid_cf;
  valid_cf.ref_id = {0x40U, 0x00U, 0x14U};
  valid_cf.change_flags = 0x00000021U;
  valid_cf.form_type = 1U;
  valid_cf.payload = {std::byte{0xAA}, std::byte{0xBB}, std::byte{0xCC}, std::byte{0xDD}};

  const auto bytes = build_fos({empty_cf, bad_comp_cf, valid_cf}, {0x01000800U});
  SaveFile save;
  std::string error;
  ASSERT_TRUE(fo4::save::parse_save_file(bytes, save, error)) << error;

  const auto missing = fo4::save::decode_npc_change_form_appearance(bytes, save, 0x00009999U);
  EXPECT_FALSE(missing.ok());
  EXPECT_EQ(missing.status, NpcAppearanceDecodeStatus::NotFound);

  const auto empty = fo4::save::decode_npc_change_form_appearance(bytes, save, fo4::save::k_player_base_form_id);
  EXPECT_FALSE(empty.ok());
  EXPECT_EQ(empty.status, NpcAppearanceDecodeStatus::EmptyPayload);

  const auto bad_comp = fo4::save::decode_npc_change_form_appearance(bytes, save, 0x01000800U);
  EXPECT_FALSE(bad_comp.ok());
  EXPECT_EQ(bad_comp.status, NpcAppearanceDecodeStatus::UnsupportedCompression);

  const auto unverified = fo4::save::decode_npc_change_form_appearance(bytes, save, fo4::save::k_player_ref_form_id);
  EXPECT_FALSE(unverified.ok());
  EXPECT_EQ(unverified.status, NpcAppearanceDecodeStatus::LayoutUnverified);
  ASSERT_TRUE(unverified.candidate.has_value());
  EXPECT_EQ(unverified.extracted_payload, valid_cf.payload);
  EXPECT_NE(unverified.diagnostic.find("#2226"), std::string::npos) << unverified.diagnostic;
  EXPECT_NE(unverified.diagnostic.find("0x00000014"), std::string::npos) << unverified.diagnostic;
}

TEST(NpcChangeForm, SerializeSaveFileRoundTripsChangeFormOverrideAndLengthCodes) {
  SyntheticChangeForm cf;
  cf.ref_id = {0x40U, 0x00U, 0x07U};
  cf.change_flags = 0x00000001U;
  cf.form_type = 9U;
  cf.length_size_code = 0U;
  cf.version = 68U;
  cf.payload = {std::byte{0x01}, std::byte{0x02}};

  const auto original = build_fos({cf}, {0x00000007U});
  SaveFile save;
  std::string error;
  ASSERT_TRUE(fo4::save::parse_save_file(original, save, error)) << error;

  SaveFileOverrides overrides;
  ChangeFormOverride replacement;
  replacement.change_flags = 0x000000FFU;
  replacement.version = 69U;
  replacement.uncompressed_length = 0U;
  replacement.payload.assign(300U, std::byte{0x7E});
  overrides.change_form_replacements.emplace(0U, replacement);

  std::vector<std::byte> rewritten;
  ASSERT_TRUE(fo4::save::serialize_save_file(original, save, overrides, rewritten, error)) << error;

  SaveFile reparsed;
  ASSERT_TRUE(fo4::save::parse_save_file(rewritten, reparsed, error)) << error;
  ASSERT_EQ(reparsed.change_forms.size(), 1U);
  EXPECT_EQ(reparsed.change_forms[0].change_flags, 0x000000FFU);
  EXPECT_EQ(reparsed.change_forms[0].version, 69U);
  EXPECT_EQ(reparsed.change_forms[0].length_size_code, 1U);
  EXPECT_EQ(reparsed.change_forms[0].stored_length, 300U);
  EXPECT_EQ(reparsed.form_id_array, (std::vector<std::uint32_t>{0x00000007U}));

  const auto extracted = fo4::save::extract_change_form_payload(rewritten, reparsed.change_forms[0]);
  EXPECT_TRUE(extracted.ok());
  EXPECT_EQ(extracted.bytes, replacement.payload);

  SaveFileOverrides bad_index;
  bad_index.change_form_replacements.emplace(5U, replacement);
  EXPECT_FALSE(fo4::save::serialize_save_file(original, save, bad_index, rewritten, error));

  SaveFileOverrides bad_type;
  ChangeFormOverride invalid_type = replacement;
  invalid_type.form_type = 0x40U;
  bad_type.change_form_replacements.emplace(0U, invalid_type);
  EXPECT_FALSE(fo4::save::serialize_save_file(original, save, bad_type, rewritten, error));
}
