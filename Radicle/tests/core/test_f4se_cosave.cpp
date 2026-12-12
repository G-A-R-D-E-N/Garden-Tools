#include "fo4/save/f4se_cosave.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using fo4::save::F4seCosave;

void put_u8(std::vector<std::byte>& out, std::uint32_t value) {
  out.push_back(static_cast<std::byte>(value & 0xFFU));
}

void put_u32(std::vector<std::byte>& out, std::uint32_t value) {
  put_u8(out, value & 0xFFU);
  put_u8(out, (value >> 8) & 0xFFU);
  put_u8(out, (value >> 16) & 0xFFU);
  put_u8(out, (value >> 24) & 0xFFU);
}

constexpr std::uint32_t make_tag(char a, char b, char c, char d) {
  return static_cast<std::uint32_t>(static_cast<unsigned char>(a)) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(b)) << 8) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(c)) << 16) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(d)) << 24);
}

std::vector<std::byte> build_chunk(std::uint32_t type,
                                   std::uint32_t version,
                                   const std::vector<std::uint8_t>& payload) {
  std::vector<std::byte> out;
  put_u32(out, type);
  put_u32(out, version);
  put_u32(out, static_cast<std::uint32_t>(payload.size()));
  for (const std::uint8_t b : payload) {
    put_u8(out, b);
  }
  return out;
}

std::vector<std::byte> build_synthetic_cosave() {
  std::vector<std::byte> file;
  put_u8(file, 'F');
  put_u8(file, '4');
  put_u8(file, 'S');
  put_u8(file, 'E');
  put_u32(file, fo4::save::k_f4se_cosave_format_version);
  put_u32(file, 0x00060170U);
  put_u32(file, 0x010A0A30U);
  put_u32(file, 2U);

  const auto chunk0 = build_chunk(make_tag('M', 'O', 'D', 'S'), 1U, {0x01, 0x02, 0x03});
  const auto chunk1 = build_chunk(make_tag('L', 'M', 'O', 'D'), 2U, {0xAA, 0xBB});
  put_u32(file, 0x00000000U);
  put_u32(file, 2U);
  put_u32(file, static_cast<std::uint32_t>(chunk0.size() + chunk1.size()));
  file.insert(file.end(), chunk0.begin(), chunk0.end());
  file.insert(file.end(), chunk1.begin(), chunk1.end());

  const auto chunk2 = build_chunk(make_tag('D', 'A', 'T', 'A'), 5U, {0xDE, 0xAD, 0xBE, 0xEF});
  put_u32(file, make_tag('M', 'C', 'M', '4'));
  put_u32(file, 1U);
  put_u32(file, static_cast<std::uint32_t>(chunk2.size()));
  file.insert(file.end(), chunk2.begin(), chunk2.end());

  return file;
}

}  // namespace

TEST(F4seCosave, ParsesHeaderPluginsAndChunkDirectory) {
  const auto bytes = build_synthetic_cosave();
  F4seCosave cosave;
  std::string error;
  ASSERT_TRUE(fo4::save::parse_f4se_cosave(bytes, cosave, error)) << error;

  EXPECT_EQ(cosave.format_version, 1U);
  EXPECT_EQ(cosave.f4se_version, 0x00060170U);
  EXPECT_EQ(cosave.runtime_version, 0x010A0A30U);
  EXPECT_EQ(cosave.plugin_count, 2U);
  ASSERT_EQ(cosave.plugins.size(), 2U);

  const auto* f4se_internal = cosave.find_plugin(0U);
  ASSERT_NE(f4se_internal, nullptr);
  ASSERT_EQ(f4se_internal->chunks.size(), 2U);
  EXPECT_EQ(F4seCosave::format_tag(f4se_internal->chunks[0].type), "MODS");
  EXPECT_EQ(f4se_internal->chunks[0].version, 1U);
  const auto mods_bytes = F4seCosave::chunk_bytes(bytes, f4se_internal->chunks[0]);
  ASSERT_EQ(mods_bytes.size(), 3U);
  EXPECT_EQ(std::to_integer<std::uint8_t>(mods_bytes[0]), 0x01U);
  EXPECT_EQ(std::to_integer<std::uint8_t>(mods_bytes[2]), 0x03U);

  const auto* mcm = cosave.find_plugin(make_tag('M', 'C', 'M', '4'));
  ASSERT_NE(mcm, nullptr);
  EXPECT_EQ(F4seCosave::format_tag(mcm->uid), "MCM4");
  ASSERT_EQ(mcm->chunks.size(), 1U);
  EXPECT_EQ(F4seCosave::format_tag(mcm->chunks[0].type), "DATA");
  EXPECT_EQ(mcm->chunks[0].version, 5U);
  EXPECT_EQ(F4seCosave::chunk_bytes(bytes, mcm->chunks[0]).size(), 4U);
  EXPECT_EQ(F4seCosave::format_tag(0x00000000U), "0x00000000");
}

TEST(F4seCosave, RejectsBadMagicTruncatedHeaderAndLengthOverruns) {
  F4seCosave cosave;
  std::string error;

  const std::vector<std::byte> bad_magic = {std::byte{'S'}, std::byte{'K'}, std::byte{'S'}, std::byte{'E'}};
  EXPECT_FALSE(fo4::save::parse_f4se_cosave(bad_magic, cosave, error));
  EXPECT_NE(error.find("bad magic"), std::string::npos) << error;

  auto truncated = build_synthetic_cosave();
  truncated.resize(truncated.size() - 2U);
  EXPECT_FALSE(fo4::save::parse_f4se_cosave(truncated, cosave, error));
  EXPECT_NE(error.find("exceeds"), std::string::npos) << error;

  std::vector<std::byte> huge_count;
  put_u8(huge_count, 'F');
  put_u8(huge_count, '4');
  put_u8(huge_count, 'S');
  put_u8(huge_count, 'E');
  put_u32(huge_count, 1U);
  put_u32(huge_count, 1U);
  put_u32(huge_count, 1U);
  put_u32(huge_count, 0x7FFFFFFFU);
  EXPECT_FALSE(fo4::save::parse_f4se_cosave(huge_count, cosave, error));
  EXPECT_NE(error.find("exceeds"), std::string::npos) << error;
}
