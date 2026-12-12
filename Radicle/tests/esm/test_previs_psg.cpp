#include "fo4/core/error.hpp"
#include "fo4/previs/csg.hpp"
#include "fo4/previs/psg.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {

using fo4::previs::CsgRow;
using fo4::previs::PsgFile;

constexpr std::uint32_t k_desc_24_low = 0x05430206u;
constexpr std::uint32_t k_desc_24_high = 0x0003B000u;
constexpr std::size_t k_stride = 24;

CsgRow row_of(std::uint32_t offset, std::uint32_t low, std::uint32_t high, std::uint32_t vertices,
              std::uint32_t indices) {
  CsgRow row{};
  const std::uint32_t fields[5] = {offset, low, high, vertices, indices};
  std::memcpy(row.bytes.data(), fields, sizeof fields);
  return row;
}

std::vector<std::byte> patterned(std::size_t length, std::uint32_t seed) {
  std::vector<std::byte> bytes(length);
  for (std::size_t i = 0; i < length; ++i) bytes[i] = static_cast<std::byte>((i * 7u + seed + (i >> 9u)) & 0xFFu);
  return bytes;
}

// Constraint: the first mesh must span the 64 KiB chunk boundary, so the stream needs two chunks.
PsgFile two_mesh_psg() {
  PsgFile psg;
  const std::uint32_t first_vertices = 3000;
  const std::uint32_t first_indices = 300;
  const std::uint32_t second_vertices = 10;
  const std::uint32_t second_indices = 6;
  const std::size_t first_bytes = first_vertices * k_stride + first_indices * 2u;
  const std::size_t second_bytes = second_vertices * k_stride + second_indices * 2u;
  psg.rows.push_back(row_of(0, k_desc_24_low, k_desc_24_high, first_vertices, first_indices));
  psg.rows.push_back(row_of(static_cast<std::uint32_t>(first_bytes), k_desc_24_low, k_desc_24_high, second_vertices,
                            second_indices));
  psg.stream = patterned(first_bytes + second_bytes, 5);
  return psg;
}

}  // namespace

TEST(PrevisPsg, WritesAndParsesTheHeaderRowsAndStream) {
  const auto psg = two_mesh_psg();
  const auto bytes = fo4::previs::write_psg(psg);
  ASSERT_GE(bytes.size(), fo4::previs::k_psg_header_bytes);
  EXPECT_EQ(std::memcmp(bytes.data(), "bpsg", 4), 0);
  std::uint32_t rows = 0;
  std::memcpy(&rows, bytes.data() + 4, 4);
  EXPECT_EQ(rows, 2u);
  EXPECT_EQ(bytes.size(), fo4::previs::k_psg_header_bytes + 2 * fo4::previs::k_csg_row_bytes + psg.stream.size());
  const auto parsed = fo4::previs::parse_psg(bytes);
  ASSERT_EQ(parsed.rows.size(), 2u);
  EXPECT_EQ(parsed.rows[1].bytes, psg.rows[1].bytes);
  EXPECT_EQ(parsed.stream, psg.stream);
  EXPECT_TRUE(fo4::previs::validate_psg(bytes).empty());
}

TEST(PrevisPsg, CompressingKeepsTheRowsAndDeflatesTheStreamInSixtyFourKibChunks) {
  const auto psg = two_mesh_psg();
  const auto csg_bytes = fo4::previs::compress_psg(fo4::previs::write_psg(psg));
  EXPECT_TRUE(fo4::previs::validate_csg(csg_bytes).empty());
  const auto csg = fo4::previs::parse_csg(csg_bytes);
  ASSERT_EQ(csg.rows.size(), 2u);
  EXPECT_EQ(csg.rows[0].bytes, psg.rows[0].bytes);
  EXPECT_EQ(csg.rows[1].bytes, psg.rows[1].bytes);
  const std::size_t chunks = (psg.stream.size() + fo4::previs::k_csg_inflated_chunk_max - 1) /
                             fo4::previs::k_csg_inflated_chunk_max;
  ASSERT_EQ(csg.chunks.size(), chunks);
  EXPECT_GE(chunks, 2u);
  EXPECT_EQ(fo4::previs::inflate_csg_stream(csg), psg.stream);
  EXPECT_EQ(std::memcmp(csg_bytes.data(), "bcsg", 4), 0);
}

TEST(PrevisPsg, RefusesAWrongMagicATruncatedFileAndANoGeometryFile) {
  auto bytes = fo4::previs::write_psg(two_mesh_psg());
  auto wrong = bytes;
  wrong[0] = static_cast<std::byte>('x');
  EXPECT_FALSE(fo4::previs::validate_psg(wrong).empty());
  EXPECT_THROW(fo4::previs::compress_psg(wrong), fo4::parse_error);

  const std::vector<std::byte> truncated(bytes.begin(), bytes.begin() + 20);
  EXPECT_FALSE(fo4::previs::validate_psg(truncated).empty());
  const std::vector<std::byte> shorter(bytes.begin(), bytes.begin() + 4);
  EXPECT_THROW(fo4::previs::parse_psg(shorter), fo4::parse_error);

  EXPECT_FALSE(fo4::previs::validate_psg(fo4::previs::write_psg(PsgFile{})).empty());
}

TEST(PrevisPsg, RefusesRowsThatDoNotChainOrDoNotCoverTheStream) {
  auto gap = two_mesh_psg();
  gap.rows[1] = row_of(7, k_desc_24_low, k_desc_24_high, 10, 6);
  const auto gap_issues = fo4::previs::validate_psg(fo4::previs::write_psg(gap));
  ASSERT_FALSE(gap_issues.empty());
  EXPECT_NE(gap_issues.front().find("row 1"), std::string::npos);
  EXPECT_THROW(fo4::previs::compress_psg(fo4::previs::write_psg(gap)), fo4::parse_error);

  auto longer = two_mesh_psg();
  longer.stream.push_back(std::byte{0});
  EXPECT_FALSE(fo4::previs::validate_psg(fo4::previs::write_psg(longer)).empty());

  auto shorter = two_mesh_psg();
  shorter.stream.pop_back();
  EXPECT_FALSE(fo4::previs::validate_psg(fo4::previs::write_psg(shorter)).empty());
}

TEST(PrevisPsg, AnUnmeasuredDescriptorEndsTheLayoutCheckWithoutAVerdict) {
  PsgFile psg;
  psg.rows.push_back(row_of(0, 0x00000001u, 0x00000000u, 4, 3));
  psg.stream = patterned(64, 1);
  const auto bytes = fo4::previs::write_psg(psg);
  EXPECT_TRUE(fo4::previs::validate_psg(bytes).empty());
  const auto csg = fo4::previs::parse_csg(fo4::previs::compress_psg(bytes));
  EXPECT_EQ(fo4::previs::inflate_csg_stream(csg), psg.stream);
}

TEST(PrevisPsg, CompressingAConvertedStreamReproducesBuildCsgChunks) {
  const auto psg = two_mesh_psg();
  const auto chunks = fo4::previs::deflate_csg_stream(psg.stream);
  const auto csg = fo4::previs::parse_csg(fo4::previs::compress_psg(fo4::previs::write_psg(psg)));
  EXPECT_EQ(csg.chunks, chunks);
}
