#include "material_asset_test_support.hpp"
#include "corruption_harness.hpp"
#include "plugin_bytes.hpp"
#include "fo4/archive/ba2_reader.hpp"
#include <algorithm>
#include <limits>
#include <memory>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "fo4/archive/ba2.hpp"
#include "fo4/archive/ba2_hash.hpp"
#include "fo4/archive/ba2_texture.hpp"
#include "fo4/archive/texture_scan.hpp"
#include "fo4/texture/dds.hpp"
#include "temp_dir.hpp"
#include "fo4/c_api_env.h"
#include "fo4/c_api_image_tools.h"
#include "fo4/texture/image.hpp"
#include "fo4/texture/palette.hpp"
#include "fo4/texture/png.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <array>
#include <cstdlib>

TEST(Ba2Texture, RejectsArraysAndVolumesButAcceptsSingleSurfacesAndCubemaps) {
  const auto format = fo4::texture::lookup_format(71);
  ASSERT_TRUE(format.has_value());
  for (const auto& layout : {fo4::texture::DdsInfo{4, 4, 1, false, 1, 1, 148, *format},
                             fo4::texture::DdsInfo{4, 4, 1, true, 6, 1, 148, *format},
                             fo4::texture::DdsInfo{4, 4, 1, false, 2, 1, 148, *format},
                             fo4::texture::DdsInfo{4, 4, 1, true, 12, 1, 148, *format}}) {
    auto bytes = fo4::texture::build_dds_header(layout);
    bytes.resize(bytes.size() + static_cast<std::size_t>(layout.array_size * layout.depth) * 8);
    if (layout.depth == 1 && (layout.array_size == 1 || (layout.is_cube_map && layout.array_size == 6))) {
      EXPECT_NO_THROW(fo4::archive::build_ba2_texture_entry("textures/test.dds", bytes, false));
    } else {
      EXPECT_THROW(fo4::archive::build_ba2_texture_entry("textures/test.dds", bytes, false), fo4::archive::Ba2Error);
    }
  }
  auto volume = fo4::texture::build_dds_header(fo4::texture::DdsInfo{4, 4, 1, false, 1, 1, 148, *format});
  volume[24] = 2;
  volume[114] = 0x20;
  volume.resize(volume.size() + 16);
  EXPECT_THROW(fo4::archive::build_ba2_texture_entry("textures/test.dds", volume, false), fo4::archive::Ba2Error);
}

namespace {

using fo4::archive::Ba2Error;
using fo4::archive::Ba2Hashes;
using fo4::archive::Ba2TextureArchive;
using fo4::archive::Ba2TextureChunk;
using fo4::archive::Ba2TextureEntry;
using fo4::archive::Ba2TextureInfo;

std::vector<std::byte> bytes_of(std::string_view text) {
  std::vector<std::byte> out;
  out.reserve(text.size());
  for (const unsigned char ch : text) {
    out.push_back(static_cast<std::byte>(ch));
  }
  return out;
}

std::vector<std::byte> repeated(std::size_t count, std::uint8_t value) {
  return std::vector<std::byte>(count, static_cast<std::byte>(value));
}

std::uint32_t read_u32(const std::vector<std::byte>& data, std::size_t offset) {
  return std::to_integer<std::uint32_t>(data[offset]) |
         (std::to_integer<std::uint32_t>(data[offset + 1]) << 8u) |
         (std::to_integer<std::uint32_t>(data[offset + 2]) << 16u) |
         (std::to_integer<std::uint32_t>(data[offset + 3]) << 24u);
}

}

TEST(Ba2Hash, Crc32MatchesKnownValues) {
  EXPECT_EQ(fo4::archive::ba2_crc32(bytes_of("leather")), 0xB465C424u);
  EXPECT_EQ(fo4::archive::ba2_crc32(bytes_of("test")), 0xF93BA110u);
  EXPECT_EQ(fo4::archive::ba2_crc32(bytes_of("textures\\armor")), 0x055583E3u);

  const auto hashes = fo4::archive::compute_ba2_hashes("Textures\\Armor\\Leather.dds");
  EXPECT_EQ(hashes.name, 0xB465C424u);
  EXPECT_EQ(hashes.directory, 0x055583E3u);
  EXPECT_EQ(hashes.extension, 0x00736464u);
}

TEST(Ba2Hash, NormalizesSeparatorsCaseAndTrims) {
  EXPECT_EQ(fo4::archive::normalize_ba2_path("Textures//Armor/Leather.DDS"),
            "textures\\\\armor\\leather.dds");
  EXPECT_EQ(fo4::archive::normalize_ba2_path("\\Textures\\Armor\\"), "textures\\armor");
  EXPECT_EQ(fo4::archive::normalize_ba2_path(""), ".");
  EXPECT_EQ(fo4::archive::normalize_ba2_path(std::string(300, 'a')), ".");
}

TEST(Ba2Hash, DropsDotComponents) {
  EXPECT_EQ(fo4::archive::normalize_ba2_path(".\\Textures/./Armor/."), "textures\\armor");
  EXPECT_EQ(fo4::archive::normalize_ba2_path("./."), ".");
  EXPECT_EQ(fo4::archive::normalize_ba2_path("a./.b"), "a.\\.b");
  EXPECT_EQ(fo4::archive::compute_ba2_hashes("Textures/./Armor/Leather.dds").directory, 0x055583E3u);
}

TEST(Ba2Texture, RoundTripStoredAndCompressed) {
  for (const std::uint32_t version : {1u, 7u, 8u}) {
    SCOPED_TRACE(version);
    Ba2TextureArchive archive;
    archive.version = version;

    Ba2TextureEntry stored;
    stored.name_hash = 0xB465C424u;
    stored.extension_hash = 0x00736464u;
    stored.directory_hash = 0x055583E3u;
    stored.path = "textures\\armor\\leather.dds";
    stored.texture = {64, 256, 9, 71, 0, 8};
    stored.chunks.push_back(fo4::archive::make_stored_ba2_texture_chunk(bytes_of("stored-data")));

    Ba2TextureEntry compressed;
    compressed.name_hash = 0x9E6C1278u;
    compressed.extension_hash = 0x00736464u;
    compressed.directory_hash = 0x055583E3u;
    compressed.path = "textures\\armor\\main.dds";
    compressed.texture = {16, 16, 5, 98, 0, 8};
    const auto payload = repeated(4096, 0xAB);
    auto chunk = fo4::archive::make_compressed_ba2_texture_chunk(payload);
    chunk.mip_first = 0;
    chunk.mip_last = 2;
    compressed.chunks.push_back(std::move(chunk));

    archive.entries.push_back(std::move(stored));
    archive.entries.push_back(std::move(compressed));

    const auto serialized = fo4::archive::write_ba2_texture(archive);

    const auto read = fo4::archive::read_ba2_texture(serialized);
    EXPECT_EQ(read.version, version);
    EXPECT_TRUE(read.has_string_table);
    ASSERT_EQ(read.entries.size(), 2u);

    EXPECT_EQ(read.entries[0].path, "textures\\armor\\leather.dds");
    EXPECT_EQ(read.entries[0].name_hash, 0xB465C424u);
    EXPECT_EQ(read.entries[0].texture.height, 64u);
    EXPECT_EQ(read.entries[0].texture.width, 256u);
    EXPECT_EQ(read.entries[0].texture.mip_count, 9u);
    EXPECT_EQ(read.entries[0].texture.dxgi_format, 71u);
    EXPECT_EQ(read.entries[0].texture.tile_mode, 8u);
    ASSERT_EQ(read.entries[0].chunks.size(), 1u);
    EXPECT_FALSE(read.entries[0].chunks[0].compressed);
    EXPECT_EQ(read.entries[0].chunks[0].data, bytes_of("stored-data"));

    ASSERT_EQ(read.entries[1].chunks.size(), 1u);
    EXPECT_TRUE(read.entries[1].chunks[0].compressed);
    EXPECT_EQ(read.entries[1].chunks[0].mip_first, 0u);
    EXPECT_EQ(read.entries[1].chunks[0].mip_last, 2u);
    EXPECT_EQ(read.entries[1].chunks[0].decompressed_size, 4096u);
  }
}

TEST(Ba2Texture, CubemapFlagSurvivesRebuildAndMarksDdsHeader) {
  for (const std::uint32_t version : {1u, 7u, 8u}) {
    SCOPED_TRACE(version);
    Ba2TextureArchive archive;
    archive.version = version;

    Ba2TextureEntry cube;
    cube.name_hash = 0xB465C424u;
    cube.extension_hash = 0x00736464u;
    cube.directory_hash = 0x055583E3u;
    cube.path = "textures\\armor\\sky.dds";
    cube.texture = {4, 4, 1, 98, 0x1, 8};
    const auto payload = repeated(96, 0x5A);
    cube.chunks.push_back(fo4::archive::make_stored_ba2_texture_chunk(payload));
    archive.entries.push_back(std::move(cube));

    const auto read = fo4::archive::read_ba2_texture(fo4::archive::write_ba2_texture(archive));
    ASSERT_EQ(read.entries.size(), 1u);
    EXPECT_EQ(read.entries[0].texture.flags & 0x1u, 0x1u);

    const auto extracted = fo4::archive::extract_ba2_texture_entry(read.entries[0]);
    ASSERT_EQ(extracted.size(), 148u + payload.size());
    EXPECT_EQ(read_u32(extracted, 112), 0xFE00u);
    EXPECT_EQ(read_u32(extracted, 136), 0x4u);
    EXPECT_EQ(std::vector<std::byte>(extracted.begin() + 148, extracted.end()), payload);

    const auto reread = fo4::archive::read_ba2_texture(fo4::archive::write_ba2_texture(read));
    ASSERT_EQ(reread.entries.size(), 1u);
    EXPECT_EQ(reread.entries[0].texture.flags, read.entries[0].texture.flags);
    EXPECT_EQ(fo4::archive::extract_ba2_texture_entry(reread.entries[0]), extracted);
  }
}

TEST(Ba2Texture, ExtractConcatenatesNonTextureChunks) {
  Ba2TextureEntry entry;
  entry.path = "data\\x.bin";
  entry.texture = {4, 4, 1, 71, 0, 8};
  entry.chunks.push_back(fo4::archive::make_stored_ba2_texture_chunk(bytes_of("abc")));
  const auto payload = repeated(512, 0x11);
  entry.chunks.push_back(fo4::archive::make_compressed_ba2_texture_chunk(payload));

  const auto extracted = fo4::archive::extract_ba2_texture_entry(entry);
  ASSERT_EQ(extracted.size(), 3u + 512u);
  EXPECT_EQ(std::string(reinterpret_cast<const char*>(extracted.data()), 3), "abc");
  EXPECT_EQ(extracted[3], static_cast<std::byte>(0x11));
  EXPECT_EQ(extracted.back(), static_cast<std::byte>(0x11));
}

struct DdsHeaderCase {
  const char* name;
  const char* path;
  Ba2TextureInfo texture;
  std::size_t header_size;
  std::size_t payload_size;
  std::vector<std::pair<std::size_t, std::uint32_t>> fields;
};

class Ba2TextureDdsHeader : public testing::TestWithParam<DdsHeaderCase> {};

TEST_P(Ba2TextureDdsHeader, RebuildsHeaderFromTextureInfo) {
  const auto& param = GetParam();
  SCOPED_TRACE(param.name);
  Ba2TextureEntry entry;
  entry.path = param.path;
  entry.texture = param.texture;
  const auto payload = repeated(param.payload_size, 0x5A);
  entry.chunks.push_back(fo4::archive::make_stored_ba2_texture_chunk(payload));

  const auto extracted = fo4::archive::extract_ba2_texture_entry(entry);
  ASSERT_EQ(extracted.size(), param.header_size + payload.size());
  for (const auto& [offset, value] : param.fields) {
    EXPECT_EQ(read_u32(extracted, offset), value);
  }
  EXPECT_EQ(std::vector<std::byte>(extracted.begin() + static_cast<std::ptrdiff_t>(param.header_size),
                                   extracted.end()),
            payload);
}

INSTANTIATE_TEST_SUITE_P(
    Formats, Ba2TextureDdsHeader,
    testing::Values(
        DdsHeaderCase{"Dx10Metadata", "textures\\x.dds", {4, 4, 1, 98, 0, 8}, 148, 16,
                      {{0, 0x20534444u}, {4, 124u}, {12, 4u}, {16, 4u}, {28, 1u}, {84, 0x30315844u},
                       {128, 98u}}},
        DdsHeaderCase{"Bc7LinearSizeNonMultipleOf4", "textures\\x.dds", {10, 6, 1, 98, 0, 8}, 148, 96,
                      {{8, 0xA1007u}, {20, 96u}}},
        DdsHeaderCase{"Bc1SrgbHalfArea", "textures\\x.dds", {10, 6, 1, 72, 0, 8}, 148, 48,
                      {{8, 0xA1007u}, {20, 48u}}},
        DdsHeaderCase{"UnlistedDx10BitsPerPixel", "textures\\x.dds", {10, 6, 1, 10, 0, 8}, 148, 4096,
                      {{8, 0x2100Fu}, {20, 48u}, {128, 10u}}},
        DdsHeaderCase{"ClassicBc1", "textures\\x.dds", {4, 8, 1, 71, 0, 8}, 128, 16,
                      {{8, 0xA1007u}, {20, 16u}, {76, 32u}, {80, 0x4u}, {84, 0x31545844u},
                       {108, 0x1000u}}},
        DdsHeaderCase{"Dxt5FourCcForBc3", "textures\\x.dds", {4, 8, 1, 77, 0, 8}, 128, 32,
                      {{20, 32u}, {84, 0x35545844u}}},
        DdsHeaderCase{"BgraPixelMasksDx9", "textures\\x.dds", {4, 8, 1, 87, 0, 8}, 128, 512,
                      {{8, 0x2100Fu}, {20, 32u}, {80, 0x41u}, {88, 32u}, {92, 0xFF0000u},
                       {104, 0xFF000000u}}},
        DdsHeaderCase{"SingleMipDx9CubemapComplex", "textures\\sky.dds", {4, 4, 1, 71, 0x1, 8}, 128, 48,
                      {{108, 0x1008u}, {112, 0xFE00u}}}),
    [](const testing::TestParamInfo<DdsHeaderCase>& info) { return std::string(info.param.name); });

TEST(Ba2Texture, BlocksRoundSurfaceLinearSize) {
  Ba2TextureEntry entry;
  entry.path = "textures\\x.dds";
  entry.texture = {2, 2, 1, 71, 0, 8};
  entry.chunks.push_back(fo4::archive::make_stored_ba2_texture_chunk(repeated(8, 0x33)));

  const auto extracted = fo4::archive::extract_ba2_texture_entry(entry);
  EXPECT_EQ(read_u32(extracted, 20), 8u);

  entry.texture = {5, 5, 1, 71, 0, 8};
  entry.chunks.clear();
  entry.chunks.push_back(fo4::archive::make_stored_ba2_texture_chunk(repeated(32, 0x33)));
  EXPECT_EQ(read_u32(fo4::archive::extract_ba2_texture_entry(entry), 20), 32u);
}

TEST(Ba2Texture, ExtractRejectsPayloadShorterThanDeclaredSurfaces) {
  Ba2TextureEntry entry;
  entry.path = "textures\\x.dds";
  entry.texture = {4, 4, 1, 98, 0, 8};
  entry.chunks.push_back(fo4::archive::make_stored_ba2_texture_chunk(repeated(8, 0x44)));

  EXPECT_THROW(fo4::archive::extract_ba2_texture_entry(entry), Ba2Error);
}

TEST(Ba2Texture, ExtractLeavesAlreadyCompleteDdsPayloadAlone) {
  Ba2TextureEntry entry;
  entry.path = "textures\\x.dds";
  entry.texture = {4, 4, 1, 71, 0, 8};
  auto payload = repeated(148, 0);
  payload[0] = std::byte{'D'};
  payload[1] = std::byte{'D'};
  payload[2] = std::byte{'S'};
  payload[3] = std::byte{' '};
  entry.chunks.push_back(fo4::archive::make_stored_ba2_texture_chunk(payload));

  EXPECT_EQ(fo4::archive::extract_ba2_texture_entry(entry), payload);
}

TEST(Ba2Texture, ExtractReturnsNonDdsPayloadUnchanged) {
  Ba2TextureEntry entry;
  entry.path = "textures\\x.bin";
  entry.texture = {4, 4, 1, 98, 0, 8};
  const auto payload = repeated(8, 0x5A);
  entry.chunks.push_back(fo4::archive::make_stored_ba2_texture_chunk(payload));

  EXPECT_EQ(fo4::archive::extract_ba2_texture_entry(entry), payload);
}

TEST(Ba2Texture, FindIsCaseAndSeparatorInsensitive) {
  Ba2TextureArchive archive;
  Ba2TextureEntry entry;
  entry.path = "Textures\\Armor\\Leather.dds";
  archive.entries.push_back(std::move(entry));

  EXPECT_NE(fo4::archive::find_ba2_texture_entry(archive, "textures/armor/leather.dds"), nullptr);
  EXPECT_NE(fo4::archive::find_ba2_texture_entry(archive, "TEXTURES\\ARMOR\\LEATHER.DDS"), nullptr);
  EXPECT_EQ(fo4::archive::find_ba2_texture_entry(archive, "textures\\armor\\iron.dds"), nullptr);
}

// Invariant: a "." alias stored ahead of an entry must not answer for that entry's own name.
TEST(Ba2Texture, FindPrefersTheExactStoredNameOverADotAlias) {
  Ba2TextureArchive textures;
  fo4::archive::Ba2GeneralArchive general;
  for (const char* path : {"a/./b.bin", "a/b.bin"}) {
    Ba2TextureEntry texture;
    texture.path = path;
    textures.entries.push_back(std::move(texture));
    fo4::archive::Ba2GeneralEntry file;
    file.path = path;
    general.entries.push_back(std::move(file));
  }

  EXPECT_EQ(fo4::archive::find_ba2_texture_entry(textures, "a/b.bin"), &textures.entries[1]);
  EXPECT_EQ(fo4::archive::find_ba2_general_entry(general, "a/b.bin"), &general.entries[1]);
  EXPECT_EQ(fo4::archive::find_ba2_general_entry(general, "A\\B.BIN"), &general.entries[0]);
}

TEST(Ba2Texture, RejectsMissingMagic) {
  std::vector<std::byte> data(64, std::byte{0});
  EXPECT_THROW(fo4::archive::read_ba2_texture(data), Ba2Error);
}

class Ba2TextureUnprovenVersion : public testing::TestWithParam<std::uint32_t> {};

TEST_P(Ba2TextureUnprovenVersion, RejectsOnWriteAndRead) {
  Ba2TextureArchive archive;
  archive.version = GetParam();
  Ba2TextureEntry entry;
  entry.path = "textures\\x.dds";
  entry.texture = {4, 4, 1, 71, 0, 8};
  entry.chunks.push_back(fo4::archive::make_stored_ba2_texture_chunk(bytes_of("data")));
  archive.entries.push_back(std::move(entry));

  EXPECT_THROW(fo4::archive::write_ba2_texture(archive), Ba2Error);

  std::vector<std::byte> header;
  auto u32 = [&](std::uint32_t value) {
    header.push_back(static_cast<std::byte>(value & 0xFFu));
    header.push_back(static_cast<std::byte>((value >> 8u) & 0xFFu));
    header.push_back(static_cast<std::byte>((value >> 16u) & 0xFFu));
    header.push_back(static_cast<std::byte>((value >> 24u) & 0xFFu));
  };
  u32(0x58445442u);
  u32(GetParam());
  u32(0x30315844u);
  u32(0);
  u32(0);
  u32(0);
  EXPECT_THROW(fo4::archive::read_ba2_texture(header), Ba2Error);
}

INSTANTIATE_TEST_SUITE_P(UnprovenVersions, Ba2TextureUnprovenVersion,
                         testing::Values(0u, 2u, 3u, 9u, 0xFFFFFFFFu));

TEST(Ba2Texture, RejectsGeneralArchiveContent) {
  std::vector<std::byte> data;
  auto u32 = [&](std::uint32_t value) {
    data.push_back(static_cast<std::byte>(value & 0xFFu));
    data.push_back(static_cast<std::byte>((value >> 8u) & 0xFFu));
    data.push_back(static_cast<std::byte>((value >> 16u) & 0xFFu));
    data.push_back(static_cast<std::byte>((value >> 24u) & 0xFFu));
  };
  auto u64 = [&](std::uint64_t value) {
    u32(static_cast<std::uint32_t>(value & 0xFFFFFFFFull));
    u32(static_cast<std::uint32_t>(value >> 32u));
  };
  u32(0x58445442u);
  u32(1);
  u32(0x4C524E47u);
  u32(0);
  u64(0);
  EXPECT_THROW(fo4::archive::read_ba2_texture(data), Ba2Error);
}

TEST(Ba2Texture, RejectsBadSentinel) {
  Ba2TextureArchive archive;
  Ba2TextureEntry entry;
  entry.path = "textures\\x.dds";
  entry.texture = {4, 4, 1, 71, 0, 8};
  entry.chunks.push_back(fo4::archive::make_stored_ba2_texture_chunk(bytes_of("data")));
  archive.entries.push_back(std::move(entry));

  auto serialized = fo4::archive::write_ba2_texture(archive);
  ASSERT_GE(serialized.size(), 72u);
  serialized[68] = std::byte{0x00};
  serialized[69] = std::byte{0x00};
  serialized[70] = std::byte{0x00};
  serialized[71] = std::byte{0x00};
  EXPECT_THROW(fo4::archive::read_ba2_texture(serialized), Ba2Error);
}

TEST(Ba2Texture, ExtractRejectsCompressedChunkBeyondZlibBound) {
  Ba2TextureEntry entry;
  entry.path = "textures\\x.dds";
  Ba2TextureChunk chunk;
  chunk.data = repeated(8, 0);
  chunk.decompressed_size = 1u << 30;
  chunk.compressed = true;
  entry.chunks.push_back(std::move(chunk));
  try {
    static_cast<void>(fo4::archive::extract_ba2_texture_entry(entry));
    FAIL() << "expected 1 GiB claim from 8 packed bytes to fail";
  } catch (const Ba2Error& error) {
    EXPECT_NE(std::string(error.what()).find("expansion bound"), std::string::npos);
  }
}


namespace {

constexpr std::uint32_t k_magic = 0x58445442u;
constexpr std::uint32_t k_gnrl = 0x4C524E47u;
constexpr std::uint32_t k_chunk_sentinel = 0xBAADF00Du;

void u64(fo4::test::ByteWriter& out, std::uint64_t value) {
  out.u32(static_cast<std::uint32_t>(value));
  out.u32(static_cast<std::uint32_t>(value >> 32));
}

fo4::test::ByteWriter header(std::uint32_t file_count,
                             std::uint64_t string_table_offset) {
  fo4::test::ByteWriter out;
  out.u32(k_magic);
  out.u32(1);
  out.u32(k_gnrl);
  out.u32(file_count);
  u64(out, string_table_offset);
  return out;
}

void entry_header(fo4::test::ByteWriter& out, std::uint8_t chunk_count) {
  out.u32(0);
  out.u32(0);
  out.u32(0);
  out.u8(0);
  out.u8(chunk_count);
  out.u16(0x10);
}

}

TEST(Ba2Hardening, ForgedHugeFileCountFailsBeforeEntryAllocation) {
  const auto out = header(std::numeric_limits<std::uint32_t>::max(), 0);
  EXPECT_THROW(
      static_cast<void>(fo4::archive::read_ba2_general(out.bytes)),
      fo4::archive::Ba2Error);
}

TEST(Ba2Hardening, TruncatedChunkTableUsesBa2ErrorContract) {
  auto out = header(1, 0);
  entry_header(out, 255);
  EXPECT_THROW(
      static_cast<void>(fo4::archive::read_ba2_general(out.bytes)),
      fo4::archive::Ba2Error);
}

TEST(Ba2Hardening, TruncatedStringTableUsesBa2ErrorContract) {
  auto out = header(1, 40);
  entry_header(out, 0);
  ASSERT_EQ(out.bytes.size(), 40u);

  try {
    static_cast<void>(fo4::archive::read_ba2_general(out.bytes));
    FAIL() << "expected truncated BA2 string table to fail";
  } catch (const fo4::archive::Ba2Error& error) {
    EXPECT_NE(std::string(error.what()).find("BA2 parse error"), std::string::npos);
  } catch (...) {
    FAIL() << "truncated BA2 escaped the Ba2Error API contract";
  }
}

TEST(Ba2Hardening, CompressedChunkBeyondZlibBoundFailsBeforeAllocation) {
  auto out = header(1, 0);
  entry_header(out, 1);
  u64(out, 60);
  out.u32(8);
  out.u32(1u << 30);
  out.u32(k_chunk_sentinel);
  out.u32(0);
  out.u32(0);
  const auto archive = fo4::archive::read_ba2_general(out.bytes);
  try {
    static_cast<void>(fo4::archive::extract_ba2_general_entry(archive.entries.at(0)));
    FAIL() << "expected 1 GiB claim from 8 packed bytes to fail";
  } catch (const fo4::archive::Ba2Error& error) {
    EXPECT_NE(std::string(error.what()).find("expansion bound"), std::string::npos);
  }
}

namespace {

std::vector<std::byte> sweep_payload(std::size_t size, std::uint8_t fill) {
  return std::vector<std::byte>(size, std::byte{fill});
}

std::vector<std::byte> general_sample() {
  fo4::archive::Ba2GeneralArchive archive;
  archive.entries.push_back(ba2_fixture::general("meshes\\a.nif", "stored payload"));
  archive.entries.push_back(ba2_fixture::general("scripts\\b.pex", std::string(96, 'Z'), true));
  auto two_chunks = ba2_fixture::general("interface\\c.bin", "head");
  two_chunks.chunks.push_back(fo4::archive::make_compressed_ba2_chunk(sweep_payload(64, 0x33)));
  archive.entries.push_back(std::move(two_chunks));
  return fo4::archive::write_ba2_general(archive);
}

std::vector<std::byte> texture_sample() {
  fo4::archive::Ba2TextureArchive archive;
  fo4::archive::Ba2TextureEntry entry;
  entry.path = "textures\\t.dds";
  entry.texture = {4, 4, 1, 71, 0, 8};
  entry.chunks.push_back(fo4::archive::make_stored_ba2_texture_chunk(sweep_payload(16, 0x5A)));
  archive.entries.push_back(entry);
  entry.path = "textures\\u.dds";
  entry.chunks.clear();
  entry.chunks.push_back(fo4::archive::make_compressed_ba2_texture_chunk(sweep_payload(128, 0x11)));
  archive.entries.push_back(std::move(entry));
  return fo4::archive::write_ba2_texture(archive);
}

}


TEST(Ba2Hardening, CorruptedGeneralArchivesStayInsideTheBa2ErrorContract) {
  const auto stats = fo4::test::expect_closed_under_corruption<fo4::archive::Ba2Error>(
      general_sample(), 24, [](const std::vector<std::byte>& bytes) {
        const auto archive = fo4::archive::read_ba2_general(bytes);
        for (const auto& entry : archive.entries) {
          static_cast<void>(fo4::archive::extract_ba2_general_entry(entry));
          static_cast<void>(fo4::archive::find_ba2_general_entry(archive, entry.path));
        }
      });
  EXPECT_GT(stats.rejected, 0u);
}


TEST(Ba2Hardening, CorruptedTextureArchivesStayInsideTheBa2ErrorContract) {
  const auto stats = fo4::test::expect_closed_under_corruption<fo4::archive::Ba2Error>(
      texture_sample(), 24, [](const std::vector<std::byte>& bytes) {
        const auto archive = fo4::archive::read_ba2_texture(bytes);
        for (const auto& entry : archive.entries) {
          static_cast<void>(fo4::archive::extract_ba2_texture_entry(entry));
        }
      });
  EXPECT_GT(stats.rejected, 0u);
}

namespace {

class VectorSource final : public fo4::archive::Ba2ByteSource {
public:
  explicit VectorSource(std::vector<std::byte> bytes) : bytes_(std::move(bytes)) {}
  std::uint64_t size() const noexcept override { return bytes_.size(); }
  void read(std::uint64_t offset, std::span<std::byte> out) const override {
    if (offset > bytes_.size() || out.size() > bytes_.size() - offset) {
      throw fo4::archive::Ba2Error("test source truncated");
    }
    std::copy_n(bytes_.begin() + static_cast<std::ptrdiff_t>(offset), out.size(), out.begin());
  }

private:
  std::vector<std::byte> bytes_;
};

void open_and_extract_every_entry(const std::vector<std::byte>& bytes) {
  const auto snapshot = fo4::archive::Ba2Snapshot::open(std::make_shared<VectorSource>(bytes));
  for (std::size_t i = 0; i < snapshot.entries().size(); ++i) {
    static_cast<void>(snapshot.extract(i, 1u << 20));
    static_cast<void>(snapshot.find(snapshot.entries()[i].path));
  }
}

}


TEST(Ba2Hardening, CorruptedArchivesStayInsideTheBa2ErrorContractThroughTheSnapshotReader) {
  for (const auto& sample : {general_sample(), texture_sample()}) {
    const auto stats = fo4::test::expect_closed_under_corruption<fo4::archive::Ba2Error>(
        sample, 24, open_and_extract_every_entry);
    EXPECT_GT(stats.rejected, 0u);
  }
}

TEST(Ba2Hardening, MaxDdsHeaderSizeDoesNotThrowOrTerminateOnOverflowDimensions) {
  fo4::archive::Ba2TextureInfo dx9{};
  dx9.dxgi_format = 77;
  dx9.width = 65535;
  dx9.height = 65535;
  EXPECT_EQ(fo4::archive::ba2_texture_max_dds_header_size(dx9, "textures/huge.dds"), 128u);
  EXPECT_EQ(fo4::archive::ba2_texture_max_dds_header_size(dx9, "textures/huge.txt"), 0u);

  fo4::archive::Ba2TextureInfo dx10{};
  dx10.dxgi_format = 98;
  dx10.width = 65535;
  dx10.height = 65535;
  EXPECT_EQ(fo4::archive::ba2_texture_max_dds_header_size(dx10, "textures/huge.dds"), 148u);
}

namespace {

using fo4::archive::TextureFinding;
using fo4::archive::TextureSeverity;

void put_u32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
  for (int i = 0; i < 4; ++i) bytes[offset + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(value >> (8 * i));
}

fo4::texture::DdsInfo layout(std::uint8_t dxgi, int width, int height, int mips, bool cube = false) {
  const auto format = fo4::texture::lookup_format(dxgi);
  return fo4::texture::DdsInfo{width, height, mips, cube, cube ? 6 : 1, 1, 148, *format};
}

std::vector<std::uint8_t> header_of(const fo4::texture::DdsInfo& info) { return fo4::texture::build_dds_header(info); }

std::uint64_t whole_size(const fo4::texture::DdsInfo& info) {
  return static_cast<std::uint64_t>(info.data_offset) + static_cast<std::uint64_t>(info.payload_size());
}

std::vector<std::uint8_t> whole_dds(const fo4::texture::DdsInfo& info) {
  auto bytes = header_of(info);
  bytes.resize(static_cast<std::size_t>(whole_size(info)), 0x55);
  return bytes;
}

std::vector<TextureFinding> scan_whole(const std::vector<std::uint8_t>& bytes, std::string_view path = "textures/t_d.dds",
                                       const fo4::archive::TextureScanOptions& options = {}) {
  return fo4::archive::scan_dds_header(std::span(bytes).first(std::min<std::size_t>(bytes.size(), 148)), bytes.size(), path,
                                       options);
}

std::vector<std::uint8_t> legacy_header(std::uint32_t four_cc, std::uint32_t width, std::uint32_t height) {
  std::vector<std::uint8_t> bytes(128, 0);
  put_u32(bytes, 0, 0x20534444U);
  put_u32(bytes, 4, 124);
  put_u32(bytes, 12, height);
  put_u32(bytes, 16, width);
  put_u32(bytes, 28, 1);
  put_u32(bytes, 76, 32);
  put_u32(bytes, 80, 0x4U);
  put_u32(bytes, 84, four_cc);
  return bytes;
}

const TextureFinding* find_code(const std::vector<TextureFinding>& findings, std::string_view code) {
  for (const auto& finding : findings) {
    if (finding.code == code) return &finding;
  }
  return nullptr;
}

}

// Must catch: a rule that fires on a healthy BC7 texture with a full mip chain would bury real problems in noise.
TEST(TextureScan, HealthyTextureHasNoFindings) {
  EXPECT_TRUE(scan_whole(whole_dds(layout(98, 256, 256, 9))).empty());
  EXPECT_TRUE(scan_whole(whole_dds(layout(71, 2, 2, 2))).empty());
}

// Must catch: an unreadable header must be reported as a finding instead of aborting the whole scan.
TEST(TextureScan, BrokenHeadersAndUnknownFormatsAreErrors) {
  const std::vector<std::uint8_t> text{'N', 'O', 'P', 'E'};
  const auto garbage = fo4::archive::scan_dds_header(text, text.size(), "textures/a.dds");
  ASSERT_EQ(garbage.size(), 1u);
  EXPECT_EQ(garbage[0].code, "DDS_INVALID_HEADER");
  EXPECT_EQ(garbage[0].severity, TextureSeverity::error);

  const auto unknown = legacy_header(0x44434241U, 4, 4);
  const auto unknown_findings = scan_whole(unknown);
  ASSERT_NE(find_code(unknown_findings, "DDS_UNSUPPORTED_FORMAT"), nullptr);
  EXPECT_EQ(find_code(unknown_findings, "DDS_UNSUPPORTED_FORMAT")->severity, TextureSeverity::error);

  auto dx10_cut = legacy_header(0x30315844U, 4, 4);
  EXPECT_NE(find_code(scan_whole(dx10_cut), "DDS_INVALID_HEADER"), nullptr);

  auto bgr24 = legacy_header(0, 4, 4);
  put_u32(bgr24, 80, 0x40U);
  put_u32(bgr24, 88, 24);
  put_u32(bgr24, 92, 0xFF0000U);
  put_u32(bgr24, 96, 0xFF00U);
  put_u32(bgr24, 100, 0xFFU);
  bgr24.resize(128 + 48);
  EXPECT_NE(find_code(scan_whole(bgr24), "DDS_UNSUPPORTED_FORMAT"), nullptr);
}

// Must catch: premultiplied DXT2/DXT4 and 16-bit packed textures slipping through as normal textures.
TEST(TextureScan, LegacyFormatsWarn) {
  auto dxt2 = legacy_header(0x32545844U, 4, 4);
  dxt2.resize(128 + 16);
  const auto findings = scan_whole(dxt2);
  ASSERT_NE(find_code(findings, "DDS_LEGACY_FORMAT"), nullptr);
  EXPECT_EQ(find_code(findings, "DDS_LEGACY_FORMAT")->severity, TextureSeverity::warning);
  EXPECT_NE(find_code(scan_whole(whole_dds(layout(85, 16, 16, 5))), "DDS_LEGACY_FORMAT"), nullptr);
  EXPECT_EQ(find_code(scan_whole(whole_dds(layout(77, 16, 16, 5))), "DDS_LEGACY_FORMAT"), nullptr);
}

// Must catch: a block-compressed size that is not a multiple of 4 (a crash risk) being reported as the milder power-of-two warning, or sizes 1 and 2 being flagged.
TEST(TextureScan, BlockCompressedSizesAreChecked) {
  const auto unaligned = scan_whole(whole_dds(layout(71, 102, 100, 1)));
  ASSERT_NE(find_code(unaligned, "DDS_NOT_BLOCK_ALIGNED"), nullptr);
  EXPECT_EQ(find_code(unaligned, "DDS_NOT_BLOCK_ALIGNED")->severity, TextureSeverity::error);
  EXPECT_EQ(find_code(unaligned, "DDS_NOT_POWER_OF_TWO"), nullptr);

  const auto npot = scan_whole(whole_dds(layout(71, 100, 100, 1)));
  ASSERT_NE(find_code(npot, "DDS_NOT_POWER_OF_TWO"), nullptr);
  EXPECT_EQ(find_code(npot, "DDS_NOT_POWER_OF_TWO")->severity, TextureSeverity::warning);
  EXPECT_EQ(find_code(npot, "DDS_NOT_BLOCK_ALIGNED"), nullptr);

  EXPECT_EQ(find_code(scan_whole(whole_dds(layout(28, 100, 100, 1))), "DDS_NOT_POWER_OF_TWO"), nullptr);
  EXPECT_EQ(find_code(scan_whole(whole_dds(layout(71, 4, 1, 1))), "DDS_NOT_BLOCK_ALIGNED"), nullptr);
}

// Must catch: single-mip, truncated and over-long mip chains all collapsing into one message, and UI textures being flagged for having no mips.
TEST(TextureScan, MipChainsAreChecked) {
  EXPECT_NE(find_code(scan_whole(whole_dds(layout(71, 256, 256, 1))), "DDS_NO_MIPMAPS"), nullptr);
  EXPECT_EQ(find_code(scan_whole(whole_dds(layout(71, 256, 256, 1)), "textures/interface/hud.dds"), "DDS_NO_MIPMAPS"),
            nullptr);
  EXPECT_NE(find_code(scan_whole(whole_dds(layout(71, 256, 256, 5))), "DDS_MIP_CHAIN_INCOMPLETE"), nullptr);
  EXPECT_EQ(find_code(scan_whole(whole_dds(layout(71, 256, 256, 7))), "DDS_MIP_CHAIN_INCOMPLETE"), nullptr);

  const auto too_many = scan_whole(whole_dds(layout(71, 256, 256, 10)));
  ASSERT_NE(find_code(too_many, "DDS_MIP_COUNT_MISMATCH"), nullptr);
  EXPECT_EQ(find_code(too_many, "DDS_MIP_COUNT_MISMATCH")->severity, TextureSeverity::error);

  auto flags = whole_dds(layout(71, 256, 256, 9));
  put_u32(flags, 108, 0x1000);
  put_u32(flags, 8, 0x1 | 0x2 | 0x4 | 0x1000 | 0x80000);
  EXPECT_NE(find_code(scan_whole(flags), "DDS_MIP_FLAGS_MISMATCH"), nullptr);
}

// Must catch: a cubemap whose face bits, DX10 flag or aspect ratio disagree reaching the game, where it renders black or crashes.
TEST(TextureScan, CubemapFlagsMustAgree) {
  const auto good = whole_dds(layout(71, 64, 64, 7, true));
  EXPECT_EQ(find_code(scan_whole(good), "DDS_CUBEMAP_INCONSISTENT"), nullptr);

  auto missing_faces = good;
  put_u32(missing_faces, 112, 0x200 | 0x8000);
  EXPECT_NE(find_code(scan_whole(missing_faces), "DDS_CUBEMAP_INCONSISTENT"), nullptr);

  auto dx10_flag = good;
  put_u32(dx10_flag, 136, 0);
  EXPECT_NE(find_code(scan_whole(dx10_flag), "DDS_CUBEMAP_INCONSISTENT"), nullptr);

  const auto wide = scan_whole(whole_dds(layout(71, 64, 32, 6, true)));
  ASSERT_NE(find_code(wide, "DDS_CUBEMAP_INCONSISTENT"), nullptr);
  EXPECT_EQ(find_code(wide, "DDS_CUBEMAP_INCONSISTENT")->severity, TextureSeverity::error);
}

// Must catch: a file cut short, or carrying bytes the header does not describe, passing the scan, and a header-only read losing the file length.
TEST(TextureScan, FileLengthIsComparedWithTheHeader) {
  const auto info = layout(71, 64, 64, 7);
  auto cut = whole_dds(info);
  cut.resize(cut.size() - 10);
  const auto truncated = scan_whole(cut);
  ASSERT_NE(find_code(truncated, "DDS_DATA_TRUNCATED"), nullptr);
  EXPECT_EQ(find_code(truncated, "DDS_DATA_TRUNCATED")->severity, TextureSeverity::error);

  auto padded = whole_dds(info);
  padded.resize(padded.size() + 8);
  const auto trailing = scan_whole(padded);
  ASSERT_NE(find_code(trailing, "DDS_DATA_TRAILING"), nullptr);
  EXPECT_EQ(find_code(trailing, "DDS_DATA_TRAILING")->severity, TextureSeverity::warning);

  const auto header = header_of(info);
  EXPECT_TRUE(fo4::archive::scan_dds_header(header, whole_size(info), "textures/t_d.dds").empty());
}

// Must catch: a header linear size or row pitch that contradicts the pixel data, which tools use to find the next mip.
TEST(TextureScan, PitchAndLinearSizeAreChecked) {
  auto linear = whole_dds(layout(71, 64, 64, 7));
  put_u32(linear, 20, 12345);
  EXPECT_NE(find_code(scan_whole(linear), "DDS_PITCH_MISMATCH"), nullptr);

  auto pitch = whole_dds(layout(28, 64, 64, 7));
  put_u32(pitch, 8, 0x1 | 0x2 | 0x4 | 0x1000 | 0x8 | 0x20000);
  put_u32(pitch, 20, 16);
  EXPECT_NE(find_code(scan_whole(pitch), "DDS_PITCH_MISMATCH"), nullptr);
}

// Must catch: the size threshold being ignored or hard-coded, and a huge texture forcing the scan to hold its pixels.
TEST(TextureScan, LargeTexturesFollowTheThreshold) {
  const auto info = layout(71, 8192, 8192, 14);
  const auto header = header_of(info);
  const auto size = whole_size(info);
  const auto large = fo4::archive::scan_dds_header(header, size, "textures/t_d.dds");
  ASSERT_NE(find_code(large, "DDS_LARGE_TEXTURE"), nullptr);
  EXPECT_EQ(find_code(large, "DDS_LARGE_TEXTURE")->severity, TextureSeverity::warning);

  fo4::archive::TextureScanOptions raised;
  raised.large_dimension = 8192;
  EXPECT_EQ(find_code(fo4::archive::scan_dds_header(header, size, "textures/t_d.dds", raised), "DDS_LARGE_TEXTURE"), nullptr);
  raised.large_dimension = 0;
  EXPECT_EQ(find_code(fo4::archive::scan_dds_header(header, size, "textures/t_d.dds", raised), "DDS_LARGE_TEXTURE"), nullptr);
}

// Must catch: a normal map saved as BC7 or an RGBA format (wrong channels and memory use) passing, or a correct BC5/BC1 one being flagged.
TEST(TextureScan, NormalMapsExpectBc5OrBc1) {
  EXPECT_NE(find_code(scan_whole(whole_dds(layout(98, 64, 64, 7)), "textures/a/rock_n.dds"), "DDS_NORMAL_MAP_FORMAT"), nullptr);
  EXPECT_NE(find_code(scan_whole(whole_dds(layout(28, 64, 64, 7)), "Textures\\A\\Rock_N.DDS"), "DDS_NORMAL_MAP_FORMAT"), nullptr);
  EXPECT_EQ(find_code(scan_whole(whole_dds(layout(83, 64, 64, 7)), "textures/a/rock_n.dds"), "DDS_NORMAL_MAP_FORMAT"), nullptr);
  EXPECT_EQ(find_code(scan_whole(whole_dds(layout(71, 64, 64, 7)), "textures/a/rock_n.dds"), "DDS_NORMAL_MAP_FORMAT"), nullptr);
  EXPECT_EQ(find_code(scan_whole(whole_dds(layout(98, 64, 64, 7)), "textures/a/rock_d.dds"), "DDS_NORMAL_MAP_FORMAT"), nullptr);
}

namespace {

fo4::archive::Ba2EntryInfo ba2_entry(std::uint8_t dxgi, std::uint16_t size, std::uint8_t mips,
                                     std::vector<std::pair<int, int>> ranges, bool cube = false) {
  const auto format = fo4::texture::lookup_format(dxgi);
  fo4::archive::Ba2EntryInfo entry;
  entry.path = "textures/t_d.dds";
  entry.texture = {size, size, mips, dxgi, static_cast<std::uint8_t>(cube ? 1 : 0), 8};
  for (const auto& [first, last] : ranges) {
    std::uint64_t bytes = 0;
    for (int mip = first; mip <= last; ++mip) bytes += static_cast<std::uint64_t>(fo4::texture::mip_size(*format, size >> mip, size >> mip));
    if (cube) bytes *= 6;
    entry.chunks.push_back({0, 0, static_cast<std::uint32_t>(bytes), static_cast<std::uint16_t>(first), static_cast<std::uint16_t>(last)});
  }
  return entry;
}

}

// Must catch: a DX10 entry whose chunks disagree with its own info (short data crashes extraction, bad ranges break streaming) being accepted.
TEST(TextureScan, Ba2EntryChunksMustMatchTheInfo) {
  EXPECT_TRUE(fo4::archive::scan_ba2_texture_entry(ba2_entry(71, 256, 9, {{0, 0}, {1, 1}, {2, 8}}), "a.ba2").empty());
  EXPECT_TRUE(fo4::archive::scan_ba2_texture_entry(ba2_entry(71, 64, 7, {{0, 6}}, true), "a.ba2").empty());

  auto short_data = ba2_entry(71, 256, 9, {{0, 0}, {1, 1}, {2, 8}});
  short_data.chunks.back().unpacked_size -= 8;
  const auto short_findings = fo4::archive::scan_ba2_texture_entry(short_data, "a.ba2");
  ASSERT_NE(find_code(short_findings, "BA2_CHUNK_SIZE_MISMATCH"), nullptr);
  EXPECT_EQ(find_code(short_findings, "BA2_CHUNK_SIZE_MISMATCH")->severity, TextureSeverity::error);
  EXPECT_EQ(short_findings[0].archive, "a.ba2");

  auto long_data = ba2_entry(71, 256, 9, {{0, 0}, {1, 1}, {2, 8}});
  long_data.chunks.back().unpacked_size += 8;
  EXPECT_EQ(find_code(fo4::archive::scan_ba2_texture_entry(long_data, "a.ba2"), "BA2_CHUNK_SIZE_MISMATCH")->severity,
            TextureSeverity::warning);

  auto swapped = ba2_entry(71, 256, 9, {{0, 0}, {1, 1}, {2, 8}});
  std::swap(swapped.chunks[0].unpacked_size, swapped.chunks[1].unpacked_size);
  EXPECT_EQ(find_code(fo4::archive::scan_ba2_texture_entry(swapped, "a.ba2"), "BA2_CHUNK_SIZE_MISMATCH")->severity,
            TextureSeverity::warning);

  const auto gap = fo4::archive::scan_ba2_texture_entry(ba2_entry(71, 256, 9, {{0, 0}, {2, 8}}), "a.ba2");
  EXPECT_NE(find_code(gap, "BA2_CHUNK_MIP_RANGE"), nullptr);

  auto console = ba2_entry(71, 256, 9, {{0, 8}});
  console.texture.tile_mode = 0;
  EXPECT_NE(find_code(fo4::archive::scan_ba2_texture_entry(console, "a.ba2"), "BA2_DX10_NON_PC_TILE_MODE"), nullptr);
}

// Must catch: zero dimensions, no chunks, a missing or private DXGI id and the shared header rules not running on BA2 entries.
TEST(TextureScan, Ba2EntryInfoGetsTheSameRulesAsLooseFiles) {
  auto empty = ba2_entry(71, 256, 9, {{0, 8}});
  empty.chunks.clear();
  EXPECT_NE(find_code(fo4::archive::scan_ba2_texture_entry(empty, "a.ba2"), "BA2_TEXTURE_INFO_INVALID"), nullptr);

  auto unknown = ba2_entry(71, 256, 9, {{0, 8}});
  unknown.texture.dxgi_format = 130;
  EXPECT_NE(find_code(fo4::archive::scan_ba2_texture_entry(unknown, "a.ba2"), "DDS_UNSUPPORTED_FORMAT"), nullptr);
  unknown.texture.dxgi_format = 0xF0;
  EXPECT_NE(find_code(fo4::archive::scan_ba2_texture_entry(unknown, "a.ba2"), "DDS_UNSUPPORTED_FORMAT"), nullptr);

  auto odd = ba2_entry(71, 100, 1, {{0, 0}});
  EXPECT_NE(find_code(fo4::archive::scan_ba2_texture_entry(odd, "a.ba2"), "DDS_NOT_POWER_OF_TWO"), nullptr);

  auto too_many = ba2_entry(71, 256, 9, {{0, 8}});
  too_many.texture.mip_count = 12;
  EXPECT_NE(find_code(fo4::archive::scan_ba2_texture_entry(too_many, "a.ba2"), "DDS_MIP_COUNT_MISMATCH"), nullptr);

  auto normal = ba2_entry(98, 64, 7, {{0, 6}});
  normal.path = "textures/rock_n.dds";
  EXPECT_NE(find_code(fo4::archive::scan_ba2_texture_entry(normal, "a.ba2"), "DDS_NORMAL_MAP_FORMAT"), nullptr);
}

// Must catch: the folder walk missing loose files or archives, reporting in OS order, not stopping at the findings cap, or aborting on a broken archive.
TEST(TextureScan, ScansFoldersLooseFilesAndArchivesInOrder) {
  fo4::test::TempDir temp("radicle_texture_scan");
  const auto write_file = [&](const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  };
  const auto good = whole_dds(layout(71, 64, 64, 7));
  auto cut = good;
  cut.resize(cut.size() - 4);
  write_file(temp.path / "textures" / "b_good.dds", good);
  write_file(temp.path / "textures" / "a_cut.dds", cut);
  write_file(temp.path / "readme.txt", {'x'});

  fo4::archive::Ba2TextureArchive archive;
  auto entry = fo4::archive::build_ba2_texture_entry("textures/in_ba2_d.dds", good, false);
  entry.texture.tile_mode = 0;
  archive.entries.push_back(std::move(entry));
  fo4::archive::write_ba2_texture_file(archive, temp.path / "Mod - Textures.ba2");
  write_file(temp.path / "Broken.ba2", {'n', 'o', 'p', 'e'});

  const std::vector<std::filesystem::path> roots{temp.path};
  const auto result = fo4::archive::scan_textures(roots);
  EXPECT_EQ(result.textures_scanned, 3u);
  EXPECT_EQ(result.archives_scanned, 1u);
  EXPECT_EQ(result.errors, 2u);
  EXPECT_EQ(result.warnings, 1u);
  EXPECT_FALSE(result.truncated);
  ASSERT_EQ(result.findings.size(), 3u);
  EXPECT_EQ(result.findings[0].code, "BA2_UNREADABLE");
  EXPECT_EQ(result.findings[1].code, "BA2_DX10_NON_PC_TILE_MODE");
  EXPECT_NE(result.findings[1].path.find("in_ba2_d.dds"), std::string::npos);
  EXPECT_EQ(result.findings[2].code, "DDS_DATA_TRUNCATED");

  fo4::archive::TextureScanOptions capped;
  capped.max_findings = 1;
  const auto limited = fo4::archive::scan_textures(roots, capped);
  EXPECT_EQ(limited.findings.size(), 1u);
  EXPECT_TRUE(limited.truncated);
  EXPECT_EQ(limited.errors, 2u);

  fo4::archive::TextureScanOptions loose_only;
  loose_only.archives = false;
  EXPECT_EQ(fo4::archive::scan_textures(roots, loose_only).archives_scanned, 0u);
  const std::vector<std::filesystem::path> single{temp.path / "textures" / "a_cut.dds"};
  EXPECT_EQ(fo4::archive::scan_textures(single).errors, 1u);
}

TEST(TextureScan, ReportsAnUnreadableRootAndStillScansTheOthers) {
  fo4::test::TempDir temp("radicle_texture_scan_root");
  const auto good = whole_dds(layout(71, 64, 64, 7));
  {
    std::ofstream out(temp.path / "ok.dds", std::ios::binary);
    out.write(reinterpret_cast<const char*>(good.data()), static_cast<std::streamsize>(good.size()));
  }

  const auto missing = temp.path / "not_there";
  const std::vector<std::filesystem::path> roots{missing, temp.path};
  const auto result = fo4::archive::scan_textures(roots);
  EXPECT_EQ(result.textures_scanned, 1u);
  EXPECT_EQ(result.errors, 1u);
  ASSERT_EQ(result.findings.size(), 1u);
  EXPECT_EQ(result.findings[0].code, "SCAN_ROOT_UNREADABLE");
  EXPECT_EQ(result.findings[0].severity, fo4::archive::TextureSeverity::error);
  EXPECT_EQ(result.findings[0].path, missing.string());
}

namespace {

using fo4::texture::RgbaImage;
using Rgba = std::array<std::uint8_t, 4>;

RgbaImage image_of(std::uint32_t width, std::uint32_t height, const std::vector<Rgba>& colours) {
  RgbaImage image{width, height, {}};
  for (std::size_t i = 0; i < std::size_t{width} * height; ++i) {
    const auto& colour = colours[i % colours.size()];
    image.pixels.insert(image.pixels.end(), colour.begin(), colour.end());
  }
  return image;
}

RgbaImage halves(const Rgba& left, const Rgba& right) {
  RgbaImage image{8, 8, {}};
  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 8; ++x) {
      const auto& colour = x < 4 ? left : right;
      image.pixels.insert(image.pixels.end(), colour.begin(), colour.end());
    }
  }
  return image;
}

const std::vector<Rgba> k_shades{{80, 10, 10, 255},    {120, 20, 20, 255},  {10, 90, 10, 255},
                                 {20, 140, 20, 128},   {10, 10, 100, 255},  {20, 20, 160, 255},
                                 {200, 200, 200, 255}, {240, 240, 240, 255}};

void put_be32(std::vector<std::uint8_t>& out, std::uint32_t value) {
  for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<std::uint8_t>(value >> shift));
}

void put_chunk(std::vector<std::uint8_t>& out, const std::string& type, const std::vector<std::uint8_t>& data) {
  put_be32(out, static_cast<std::uint32_t>(data.size()));
  out.insert(out.end(), type.begin(), type.end());
  out.insert(out.end(), data.begin(), data.end());
  put_be32(out, 0);
}

std::vector<std::uint8_t> png_of(std::uint32_t width, std::uint32_t height, std::uint8_t depth, std::uint8_t colour,
                                 std::uint8_t interlace, const std::vector<std::uint8_t>& rows,
                                 const std::vector<std::uint8_t>& palette = {},
                                 const std::vector<std::uint8_t>& alpha = {}) {
  std::vector<std::uint8_t> header;
  put_be32(header, width);
  put_be32(header, height);
  header.insert(header.end(), {depth, colour, 0, 0, interlace});
  const auto size = static_cast<std::uint16_t>(rows.size());
  std::vector<std::uint8_t> stored{0x78, 0x01, 0x01, static_cast<std::uint8_t>(size), static_cast<std::uint8_t>(size >> 8),
                                   static_cast<std::uint8_t>(~size), static_cast<std::uint8_t>(~size >> 8)};
  stored.insert(stored.end(), rows.begin(), rows.end());
  std::uint32_t low = 1;
  std::uint32_t high = 0;
  for (const auto byte : rows) {
    low = (low + byte) % 65521;
    high = (high + low) % 65521;
  }
  put_be32(stored, (high << 16) | low);
  std::vector<std::uint8_t> png{137, 80, 78, 71, 13, 10, 26, 10};
  put_chunk(png, "IHDR", header);
  if (!palette.empty()) put_chunk(png, "PLTE", palette);
  if (!alpha.empty()) put_chunk(png, "tRNS", alpha);
  put_chunk(png, "IDAT", stored);
  put_chunk(png, "IEND", {});
  return png;
}

}  // namespace

// Detects: a remap whose green channel does not address the gradient columns holding that pixel's colour, or a lost alpha.
TEST(ImagePalette, OriginalRowRebuildsTheSourceAndItsAlpha) {
  const auto source = image_of(8, 8, k_shades);
  const auto textures = fo4::texture::generate_palette(source, {});
  ASSERT_EQ(textures.scales.size(), 1u);
  EXPECT_EQ(textures.gradient.width, 256u);
  EXPECT_EQ(textures.gradient.height, 4u);
  const auto rebuilt = fo4::texture::apply_palette(textures.remap, textures.gradient, textures.scales[0]);
  EXPECT_EQ(rebuilt.pixels, source.pixels);
}

// Detects: a variant tinting zones it was not given, or a scale that samples a neighbouring variant's row.
TEST(ImagePalette, VariantTintsOnlyItsZoneOnItsOwnRow) {
  const auto source = halves({200, 30, 30, 255}, {30, 30, 200, 255});
  fo4::texture::PaletteSettings settings;
  settings.zones = 2;
  const auto plain = fo4::texture::generate_palette(source, settings);
  ASSERT_EQ(plain.zones.size(), 2u);
  std::uint8_t left = 0xFF;
  for (const auto& zone : plain.zones) {
    if (zone.colour == std::array<std::uint8_t, 3>{200, 30, 30}) left = zone.id;
  }
  ASSERT_NE(left, 0xFF);

  fo4::texture::PaletteVariant variant;
  variant.name = "Green";
  variant.colours[left] = std::array<std::uint8_t, 3>{30, 200, 30};
  settings.variants.push_back(variant);
  const auto textures = fo4::texture::generate_palette(source, settings);
  ASSERT_EQ(textures.scales.size(), 2u);
  EXPECT_DOUBLE_EQ(textures.scales[0], 0.25);
  EXPECT_DOUBLE_EQ(textures.scales[1], 0.75);
  EXPECT_EQ(fo4::texture::apply_palette(textures.remap, textures.gradient, 0.25).pixels, source.pixels);
  EXPECT_EQ(fo4::texture::apply_palette(textures.remap, textures.gradient, 0.75).pixels,
            halves({30, 200, 30, 255}, {30, 30, 200, 255}).pixels);
}

// Detects: banded rows keeping source shading, or a smooth row jumping between zones instead of blending.
TEST(ImagePalette, BandedIsFlatPerZoneAndSmoothBlendsAcross) {
  const auto source = halves({200, 30, 30, 255}, {30, 30, 200, 255});
  fo4::texture::PaletteSettings settings;
  settings.zones = 2;
  settings.style = fo4::texture::GradientStyle::banded;
  const auto banded = fo4::texture::generate_palette(source, settings).gradient;
  const auto red = [](const RgbaImage& image, std::uint32_t column) { return image.pixels[column * 4]; };
  EXPECT_EQ(red(banded, 0), red(banded, 127));
  EXPECT_EQ(red(banded, 128), red(banded, 255));
  EXPECT_EQ(std::abs(red(banded, 127) - red(banded, 128)), 170);
  settings.style = fo4::texture::GradientStyle::smooth;
  const auto smooth = fo4::texture::generate_palette(source, settings).gradient;
  EXPECT_EQ(red(smooth, 0), red(banded, 0));
  EXPECT_EQ(red(smooth, 255), red(banded, 255));
  EXPECT_LE(std::abs(red(smooth, 127) - red(smooth, 128)), 2);
}

// Detects: a flood fill crossing a colour border, or erase failing to restore the zone under a brush stroke.
TEST(ImagePalette, ManualZonesFollowBrushFloodAndErase) {
  using Edit = fo4::texture::PaletteEdit;
  const auto source = halves({200, 30, 30, 255}, {30, 200, 30, 255});
  fo4::texture::PaletteSettings settings;
  settings.manual = true;
  settings.edits = {{Edit::Kind::flood, 2, 0.1, 0.1, 0.0, 0.02}, {Edit::Kind::brush, 5, 0.75, 0.5, 0.0, 0.0}};
  const auto painted = fo4::texture::generate_palette(source, settings);
  ASSERT_EQ(painted.zones.size(), 3u);
  EXPECT_EQ(painted.zones[0].id, 0);
  EXPECT_EQ(painted.zones[0].pixels, 31u);
  EXPECT_EQ(painted.zones[1].id, 2);
  EXPECT_EQ(painted.zones[1].pixels, 32u);
  EXPECT_EQ(painted.zones[2].id, 5);
  EXPECT_EQ(painted.zones[2].pixels, 1u);

  settings.edits.push_back({Edit::Kind::erase, 0, 0.75, 0.5, 0.0, 0.0});
  const auto erased = fo4::texture::generate_palette(source, settings);
  ASSERT_EQ(erased.zones.size(), 2u);
  EXPECT_EQ(erased.zones[0].pixels, 32u);
  EXPECT_LT(erased.zones[0].last_index, erased.zones[1].first_index);
}

// Detects: a downscale that skips source texels, or a filter that shifts a flat colour.
TEST(ImageResize, BoxAveragesAndLanczosKeepsAFlatColour) {
  const auto checker = image_of(2, 2, {{0, 0, 0, 255}, {255, 255, 255, 255}});
  const auto averaged = fo4::texture::resize_image(checker, 1, 1, fo4::texture::ResizeFilter::box);
  EXPECT_EQ(averaged.pixels, (std::vector<std::uint8_t>{128, 128, 128, 255}));
  const auto flat = image_of(16, 8, {{12, 200, 77, 40}});
  const auto up = fo4::texture::resize_image(flat, 33, 17, fo4::texture::ResizeFilter::lanczos);
  EXPECT_EQ(up.pixels, image_of(33, 17, {{12, 200, 77, 40}}).pixels);
}

// Detects: a quantizer returning more colours than asked for, or rewriting alpha.
TEST(ImageQuantize, StaysWithinTheColourCountAndKeepsAlpha) {
  const auto source = image_of(8, 8, k_shades);
  const auto reduced = fo4::texture::quantize_image(source, 3);
  EXPECT_LE(fo4::texture::count_colours(reduced), 3u);
  EXPECT_GE(fo4::texture::count_colours(reduced), 2u);
  for (std::size_t at = 3; at < source.pixels.size(); at += 4) EXPECT_EQ(reduced.pixels[at], source.pixels[at]);
}

// Detects: a DDS or PNG written by the tools that reads back with other pixels, or BC1 silently dropping alpha.
TEST(ImageFiles, DdsAndPngRoundTrip) {
  const auto source = image_of(8, 4, k_shades);
  const auto dds = fo4::texture::write_dds(source, 28, true, false);
  const auto from_dds = fo4::texture::load_image(dds);
  EXPECT_EQ(from_dds.dxgi, 28);
  EXPECT_EQ(from_dds.mip_count, 4);
  EXPECT_EQ(from_dds.image.pixels, source.pixels);
  const auto png = fo4::texture::encode_png_rgba(source.pixels, source.width, source.height);
  const auto from_png = fo4::texture::load_image(png);
  EXPECT_EQ(from_png.dxgi, 0);
  EXPECT_EQ(from_png.image.pixels, source.pixels);
  EXPECT_ANY_THROW(fo4::texture::write_dds(source, 71, false, false));
}

// Detects: a BC7 block with a wrong anchor index or bit layout, which decodes to another ramp, or opaque alpha dropping below 255.
TEST(ImageFiles, Bc7KeepsAFallingRampAndOpaqueAlpha) {
  fo4::texture::RgbaImage source{8, 8, {}};
  for (int i = 0; i < 64; ++i) {
    const auto value = static_cast<std::uint8_t>(255 - i * 4);
    source.pixels.insert(source.pixels.end(), {value, value, value, 255});
  }
  const auto back = fo4::texture::load_image(fo4::texture::write_dds(source, 98, false, false));
  EXPECT_EQ(back.dxgi, 98);
  EXPECT_EQ(fo4::texture::matching_output_format(back.dxgi, true), 98);
  ASSERT_EQ(back.image.pixels.size(), source.pixels.size());
  for (std::size_t at = 0; at < source.pixels.size(); ++at) {
    if (at % 4 == 3) {
      EXPECT_EQ(back.image.pixels[at], 255);
    } else {
      EXPECT_NEAR(back.image.pixels[at], source.pixels[at], 6);
    }
  }
}

// Detects: packed palette indices read from the wrong bits, or their tRNS alpha dropped.
TEST(ImageFiles, ReadsATwoBitPalettePng) {
  const auto png = png_of(4, 1, 2, 3, 0, {0, 0x1B}, {10, 11, 12, 20, 21, 22, 30, 31, 32, 40, 41, 42}, {0, 128});
  const auto image = fo4::texture::load_image(png).image;
  EXPECT_EQ(image.pixels, (std::vector<std::uint8_t>{10, 11, 12, 0, 20, 21, 22, 128, 30, 31, 32, 255, 40, 41, 42, 255}));
}

// Detects: an Adam7 pass placing its pixels at the wrong coordinates.
TEST(ImageFiles, ReadsAnInterlacedPng) {
  const auto png = png_of(3, 3, 8, 0, 1, {0, 0, 0, 20, 0, 60, 80, 0, 10, 0, 70, 0, 30, 40, 50});
  const auto image = fo4::texture::load_image(png).image;
  ASSERT_EQ(image.pixels.size(), 36u);
  for (std::size_t i = 0; i < 9; ++i) EXPECT_EQ(image.pixels[i * 4], i * 10);
}

// Detects: part offsets that do not slice the returned blob into the files they name, or an upscale not skipped.
TEST(ImageToolsAbi, PaletteListsSliceableFilesAndProcessSkipsUpscales) {
  const auto source = image_of(8, 8, k_shades);
  const auto png = fo4::texture::encode_png_rgba(source.pixels, source.width, source.height);
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  char* info = nullptr;
  ASSERT_EQ(radicle_image_palette(png.data(), png.size(), R"({"preview_size":8})", &bytes, &size, &info),
            RADICLE_STATUS_OK);
  const auto report = nlohmann::json::parse(info);
  std::vector<std::string> names;
  std::size_t end = 0;
  for (const auto& part : report["parts"]) {
    names.push_back(part["name"].get<std::string>());
    const auto offset = part["offset"].get<std::size_t>();
    const auto length = part["size"].get<std::size_t>();
    ASSERT_EQ(offset, end);
    ASSERT_LE(offset + length, size);
    EXPECT_EQ(fo4::texture::load_image({bytes + offset, length}).image.width, names.back() == "gradient" ? 256u : 8u);
    end = offset + length;
  }
  EXPECT_EQ(end, size);
  EXPECT_EQ(names, (std::vector<std::string>{"remap", "gradient", "preview_source", "preview_zones", "preview_variant_0"}));
  radicle_free_bytes(bytes);
  radicle_free_text(info);

  ASSERT_EQ(radicle_image_process(png.data(), png.size(), R"({"max_side":16,"no_upscale":true})", &bytes, &size, &info),
            RADICLE_STATUS_OK);
  EXPECT_TRUE(nlohmann::json::parse(info)["skipped"].get<bool>());
  EXPECT_EQ(size, 0u);
  radicle_free_bytes(bytes);
  radicle_free_text(info);
  EXPECT_EQ(radicle_image_process(png.data(), png.size(), R"({"filter":"cubic"})", &bytes, &size, &info),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

// Detects: one unreadable file aborting the whole report, or counts not summed across files.
TEST(ImageToolsAbi, ColourReportSumsFilesAndListsFailures) {
  const auto file = std::filesystem::temp_directory_path() / "radicle_image_tools_colours.png";
  const auto png = fo4::texture::encode_png_rgba(image_of(2, 2, {{255, 0, 0, 255}}).pixels, 2, 2);
  std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(png.data()),
                                              static_cast<std::streamsize>(png.size()));
  const auto name = file.string();
  const auto missing = name + ".missing";
  const std::array<const char*, 3> paths{name.c_str(), missing.c_str(), name.c_str()};
  char* json = nullptr;
  const auto status = radicle_image_colour_report_json(nullptr, paths.data(), paths.size(), 5, &json);
  std::filesystem::remove(file);
  ASSERT_EQ(status, RADICLE_STATUS_OK);
  const auto report = nlohmann::json::parse(json);
  radicle_free_text(json);
  EXPECT_EQ(report["files"].get<int>(), 2);
  EXPECT_EQ(report["pixels"].get<int>(), 8);
  EXPECT_EQ(report["unique_colours"].get<int>(), 1);
  EXPECT_EQ(report["top"][0]["colour"].get<std::string>(), "#ff0000");
  ASSERT_EQ(report["failed"].size(), 1u);
}

TEST(ImageToolsAbi, ColourReportReadsEntriesInsideABa2) {
  const auto png = fo4::texture::encode_png_rgba(image_of(2, 2, {{0, 0, 255, 255}}).pixels, 2, 2);
  fo4::archive::Ba2GeneralEntry entry;
  entry.path = "Textures\\icons\\blue.png";
  const auto hashes = fo4::archive::compute_ba2_hashes(entry.path);
  entry.name_hash = hashes.name;
  entry.extension_hash = hashes.extension;
  entry.directory_hash = hashes.directory;
  entry.chunks.push_back(fo4::archive::make_stored_ba2_chunk(std::as_bytes(std::span(png))));
  fo4::archive::Ba2GeneralArchive archive;
  archive.entries.push_back(std::move(entry));
  const auto packed = fo4::archive::write_ba2_general_v1(archive);
  const auto file = std::filesystem::temp_directory_path() / "radicle_image_tools_colours.ba2";
  std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(packed.data()),
                                              static_cast<std::streamsize>(packed.size()));
  const auto name = file.string();
  const std::array<const char*, 2> paths{"textures/icons/blue.png", "textures/icons/none.png"};
  char* json = nullptr;
  const auto status = radicle_image_colour_report_json(name.c_str(), paths.data(), paths.size(), 5, &json);
  std::filesystem::remove(file);
  ASSERT_EQ(status, RADICLE_STATUS_OK);
  const auto report = nlohmann::json::parse(json);
  radicle_free_text(json);
  EXPECT_EQ(report["files"].get<int>(), 1);
  EXPECT_EQ(report["pixels"].get<int>(), 4);
  EXPECT_EQ(report["top"][0]["colour"].get<std::string>(), "#0000ff");
  ASSERT_EQ(report["failed"].size(), 1u);
}

TEST(ImageToolsAbi, AutoFormatCanFollowTheTextureAPngCameFrom) {
  const auto png = fo4::texture::encode_png_rgba(image_of(8, 8, k_shades).pixels, 8, 8);
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  char* info = nullptr;
  ASSERT_EQ(radicle_image_process(png.data(), png.size(), R"({"container":"dds","like_dxgi":98,"mips":false})", &bytes,
                                  &size, &info),
            RADICLE_STATUS_OK);
  const auto written = fo4::texture::load_image({bytes, size});
  const auto report = nlohmann::json::parse(info);
  radicle_free_bytes(bytes);
  radicle_free_text(info);
  EXPECT_EQ(written.dxgi, 98);
  EXPECT_EQ(written.mip_count, 1);
  EXPECT_EQ(report["source_dxgi"].get<int>(), 0);
}
