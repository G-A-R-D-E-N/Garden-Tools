#include "ba2_fixture.hpp"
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
#include "fo4/texture/dds.hpp"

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
