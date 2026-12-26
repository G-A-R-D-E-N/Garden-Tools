#include "c_api_test_common.hpp"
#include "fo4/anim/face_emotions.hpp"
#include "fo4/c_api_sound.h"
#include "fo4/core/error.hpp"
#include "temp_data_dir.hpp"

#include <bit>
#include <limits>

namespace part_test_c_api_face_emotions {
namespace {

using fo4::anim::k_face_emotions_slot_count;

const std::vector<std::string> k_names{"AnimFaceArchetypeAlpha", "AlphaAnims2", "Beta"};
constexpr std::uint32_t k_record_counts[] = {0, 2, 2, 3};

float weight_at(std::size_t row, std::size_t slot) {
  return static_cast<float>(row * k_face_emotions_slot_count + slot) / 256.0f;
}

void put_u32(std::vector<std::byte>& out, std::uint32_t value) {
  for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::byte>((value >> (8 * i)) & 0xFFu));
}

void put_u32_at(std::vector<std::byte>& out, std::size_t offset, std::uint32_t value) {
  for (int i = 0; i < 4; ++i) out[offset + static_cast<std::size_t>(i)] = static_cast<std::byte>((value >> (8 * i)) & 0xFFu);
}

struct Layout {
  std::size_t weights_offset{0};
  std::size_t offsets_offset{0};
  std::size_t records_offset{0};
};

Layout layout_of(const std::vector<std::byte>& bytes) {
  Layout layout;
  layout.weights_offset = std::to_integer<std::size_t>(bytes[16]) | (std::to_integer<std::size_t>(bytes[17]) << 8);
  layout.offsets_offset = layout.weights_offset + k_names.size() * k_face_emotions_slot_count * 4;
  layout.records_offset = layout.offsets_offset + (k_names.size() + 1) * 4;
  return layout;
}

std::vector<std::byte> build_file() {
  std::vector<std::byte> out;
  std::size_t names_size = 0;
  for (const auto& name : k_names) names_size += name.size() + 1;
  const auto weights_offset = static_cast<std::uint32_t>((20 + names_size + 3) & ~std::size_t{3});
  put_u32(out, 0x57A7FACEu);
  put_u32(out, 2);
  put_u32(out, 24);
  put_u32(out, static_cast<std::uint32_t>(k_names.size()));
  put_u32(out, weights_offset);
  for (const auto& name : k_names) {
    for (const char c : name) out.push_back(static_cast<std::byte>(c));
    out.push_back(std::byte{0});
  }
  out.resize(weights_offset, std::byte{0});
  for (std::size_t row = 0; row < k_names.size(); ++row) {
    for (std::size_t slot = 0; slot < k_face_emotions_slot_count; ++slot) {
      put_u32(out, std::bit_cast<std::uint32_t>(weight_at(row, slot)));
    }
  }
  for (const auto count : k_record_counts) put_u32(out, count);
  for (std::size_t i = 0; i < k_record_counts[3] * 6; ++i) put_u32(out, static_cast<std::uint32_t>(0x100 + i));
  return out;
}

void expect_parse_error(const std::vector<std::byte>& bytes) {
  EXPECT_THROW(fo4::anim::parse_face_emotions(bytes), fo4::parse_error);
}

TEST(FaceEmotions, ParsesNamesAndRowMajorWeights) {
  const auto emotions = fo4::anim::parse_face_emotions(build_file());
  ASSERT_EQ(emotions.names, k_names);
  ASSERT_EQ(emotions.weights.size(), k_names.size() * k_face_emotions_slot_count);
  for (std::size_t row = 0; row < k_names.size(); ++row) {
    const auto values = emotions.row(row);
    for (std::size_t slot = 0; slot < k_face_emotions_slot_count; ++slot) EXPECT_EQ(values[slot], weight_at(row, slot));
  }
}

TEST(FaceEmotions, AcceptsAFileWithNoRows) {
  std::vector<std::byte> bytes;
  put_u32(bytes, 0x57A7FACEu);
  put_u32(bytes, 2);
  put_u32(bytes, 24);
  put_u32(bytes, 0);
  put_u32(bytes, 20);
  put_u32(bytes, 0);
  const auto emotions = fo4::anim::parse_face_emotions(bytes);
  EXPECT_TRUE(emotions.names.empty());
  EXPECT_TRUE(emotions.weights.empty());
}

TEST(FaceEmotions, EveryTruncationIsAParseError) {
  const auto bytes = build_file();
  for (std::size_t size = 0; size < bytes.size(); ++size) {
    expect_parse_error(std::vector<std::byte>(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(size)));
  }
}

TEST(FaceEmotions, ATrailingByteIsAParseError) {
  auto bytes = build_file();
  bytes.push_back(std::byte{0});
  expect_parse_error(bytes);
}

TEST(FaceEmotions, HeaderFieldsAreChecked) {
  for (const std::size_t offset : {std::size_t{0}, std::size_t{4}, std::size_t{8}}) {
    auto bytes = build_file();
    bytes[offset] = static_cast<std::byte>(std::to_integer<int>(bytes[offset]) ^ 0x01);
    expect_parse_error(bytes);
  }
}

TEST(FaceEmotions, ARowCountPastTheFileIsAParseError) {
  auto bytes = build_file();
  put_u32_at(bytes, 12, 0xFFFFFFFFu);
  expect_parse_error(bytes);
}

TEST(FaceEmotions, AWeightOffsetInsideTheHeaderIsAParseError) {
  auto bytes = build_file();
  put_u32_at(bytes, 16, 8);
  expect_parse_error(bytes);
}

TEST(FaceEmotions, NameTableFaultsAreParseErrors) {
  auto trailing = build_file();
  trailing[layout_of(trailing).weights_offset - 1] = std::byte{1};
  expect_parse_error(trailing);

  auto split = build_file();
  const auto weights_offset = layout_of(split).weights_offset;
  for (std::size_t i = 20; i < weights_offset; ++i) split[i] = std::byte{'x'};
  expect_parse_error(split);
}

TEST(FaceEmotions, ANonFiniteWeightIsAParseError) {
  auto bytes = build_file();
  put_u32_at(bytes, layout_of(bytes).weights_offset + 8, std::bit_cast<std::uint32_t>(std::numeric_limits<float>::quiet_NaN()));
  expect_parse_error(bytes);
}

TEST(FaceEmotions, RecordOffsetsMustAscendFromZero) {
  auto first = build_file();
  put_u32_at(first, layout_of(first).offsets_offset, 1);
  expect_parse_error(first);

  auto descending = build_file();
  put_u32_at(descending, layout_of(descending).offsets_offset + 8, 1);
  expect_parse_error(descending);
}

TEST(FaceEmotions, RecordBlockMustMatchTheFileSize) {
  auto bytes = build_file();
  put_u32_at(bytes, layout_of(bytes).offsets_offset + 12, 4);
  expect_parse_error(bytes);
}

TEST(CApiFaceEmotions, DecodeCopiesNamesAndWeights) {
  const auto bytes = build_file();
  radicle_face_emotions* emotions = nullptr;
  ASSERT_EQ(radicle_face_emotions_decode(fo4::capi_test::as_u8(bytes), bytes.size(), &emotions), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_NE(emotions, nullptr);
  ASSERT_EQ(emotions->row_count, k_names.size());
  ASSERT_EQ(emotions->slot_count, k_face_emotions_slot_count);
  for (std::size_t row = 0; row < k_names.size(); ++row) {
    EXPECT_STREQ(emotions->names[row], k_names[row].c_str());
    for (std::size_t slot = 0; slot < k_face_emotions_slot_count; ++slot) {
      EXPECT_EQ(emotions->weights[row * emotions->slot_count + slot], weight_at(row, slot));
    }
  }
  radicle_face_emotions_free(emotions);
}

TEST(CApiFaceEmotions, DecodeRejectsBadInput) {
  const auto bytes = build_file();
  radicle_face_emotions* emotions = reinterpret_cast<radicle_face_emotions*>(1);
  EXPECT_EQ(radicle_face_emotions_decode(nullptr, bytes.size(), &emotions), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(emotions, nullptr);
  EXPECT_EQ(radicle_face_emotions_decode(fo4::capi_test::as_u8(bytes), 0, &emotions), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_face_emotions_decode(fo4::capi_test::as_u8(bytes), bytes.size(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_face_emotions_decode(fo4::capi_test::as_u8(bytes), bytes.size() - 1, &emotions), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(emotions, nullptr);
  radicle_face_emotions_free(nullptr);
}

TEST(CApiFaceEmotions, ReadFindsTheLooseFile) {
  fo4::test::TempDataDir dir;
  dir.write("Misc/FaceEmotions.bin", build_file(), 0);
  const std::string root = dir.path().string();
  const char* roots[] = {root.c_str()};
  radicle_assets* assets = nullptr;
  ASSERT_EQ(radicle_assets_open_roots(roots, 1, nullptr, 0, &assets), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_face_emotions* emotions = nullptr;
  ASSERT_EQ(radicle_face_emotions_read(assets, &emotions), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(emotions->row_count, k_names.size());
  EXPECT_STREQ(emotions->names[2], "Beta");
  radicle_face_emotions_free(emotions);
  radicle_assets_destroy(assets);
}

TEST(CApiFaceEmotions, ReadReportsAMissingFile) {
  fo4::test::TempDataDir dir;
  const std::string root = dir.path().string();
  const char* roots[] = {root.c_str()};
  radicle_assets* assets = nullptr;
  ASSERT_EQ(radicle_assets_open_roots(roots, 1, nullptr, 0, &assets), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_face_emotions* emotions = reinterpret_cast<radicle_face_emotions*>(1);
  EXPECT_EQ(radicle_face_emotions_read(assets, &emotions), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(emotions, nullptr);
  EXPECT_EQ(radicle_face_emotions_read(nullptr, &emotions), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_assets_destroy(assets);
}

}  // namespace

}  // namespace part_test_c_api_face_emotions
