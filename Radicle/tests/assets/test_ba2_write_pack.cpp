#include "material_asset_test_support.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/archive/ba2_reader.hpp"
#include "fo4/archive/ba2_hash.hpp"
#include "fo4/archive/ba2_texture.hpp"
#include "fo4/c_api_env.h"
#include "fo4/texture/dds.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace test_ba2_write_suite {

namespace {

using ba2_fixture::Ba2ReaderTest;
using ba2_fixture::bytes_of;
using ba2_fixture::general;
using ba2_fixture::text_of;

using fo4::archive::Ba2GeneralArchive;
using fo4::archive::Ba2Reader;

}  // namespace

TEST_F(Ba2ReaderTest, CApiWritesGeneralArchivesThatReadBack) {
  const std::string big(4096, 'm');
  const radicle_ba2_file files[] = {
      {"Meshes\\Gun.nif", reinterpret_cast<const uint8_t*>("gun"), 3},
      {"Materials\\Gun.bgsm", reinterpret_cast<const uint8_t*>(big.data()), big.size()},
      {"Empty.txt", nullptr, 0}};
  uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_ba2_write_general(files, 3, 1, 1, &bytes, &size), RADICLE_STATUS_OK);
  const std::vector<std::byte> written(reinterpret_cast<const std::byte*>(bytes),
                                       reinterpret_cast<const std::byte*>(bytes) + size);
  radicle_free_bytes(bytes);

  const auto path = write_file(data() / "Written.ba2", written);
  const auto reader = Ba2Reader::open(path);
  ASSERT_EQ(reader.entries().size(), 3u);
  EXPECT_EQ(text_of(reader.extract(*reader.find("meshes/gun.nif"))), "gun");
  EXPECT_EQ(reader.extract(*reader.find("materials/gun.bgsm")).size(), 4096u);
  EXPECT_EQ(reader.entries()[1].name_hash, fo4::archive::compute_ba2_hashes("Materials\\Gun.bgsm").name);

  ASSERT_EQ(radicle_ba2_write_general(files, 3, 8, 0, &bytes, &size), RADICLE_STATUS_OK);
  radicle_free_bytes(bytes);
  EXPECT_EQ(radicle_ba2_write_general(files, 3, 5, 0, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bytes, nullptr);
  const radicle_ba2_file no_path[] = {{nullptr, nullptr, 0}};
  EXPECT_EQ(radicle_ba2_write_general(no_path, 1, 1, 0, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_ba2_write_general(nullptr, 1, 1, 0, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(Ba2ReaderTest, CApiWritesPinnedBytesForOneGeneralEntry) {
  const char payload[] = "x";
  const radicle_ba2_file files[] = {{"a.txt", reinterpret_cast<const uint8_t*>(payload), 1}};
  uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_ba2_write_general(files, 1, 1, 0, &bytes, &size), RADICLE_STATUS_OK);
  const std::vector<uint8_t> got(bytes, bytes + size);
  const std::vector<std::byte> written(reinterpret_cast<const std::byte*>(bytes),
                                       reinterpret_cast<const std::byte*>(bytes) + size);
  radicle_free_bytes(bytes);

  const std::vector<uint8_t> expected = {
      0x42, 0x54, 0x44, 0x58, 0x01, 0x00, 0x00, 0x00, 0x47, 0x4E, 0x52, 0x4C,
      0x01, 0x00, 0x00, 0x00, 0x3D, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0xCE, 0x51, 0xB5, 0x3A, 0x74, 0x78, 0x74, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x01, 0x10, 0x00, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x0D, 0xF0, 0xAD, 0xBA,
      0x78, 0x05, 0x00, 0x61, 0x2E, 0x74, 0x78, 0x74,
  };
  EXPECT_EQ(got, expected);

  const auto reader = Ba2Reader::open(write_file(data() / "Pinned.ba2", written));
  ASSERT_EQ(reader.entries().size(), 1u);
  EXPECT_EQ(reader.entries()[0].name_hash, 0x3AB551CEu);
  EXPECT_EQ(text_of(reader.extract(*reader.find("a.txt"))), "x");
}

TEST_F(Ba2ReaderTest, CApiWritesVersionSevenGeneralArchives) {
  const char payload[] = "x";
  const radicle_ba2_file files[] = {{"a.txt", reinterpret_cast<const uint8_t*>(payload), 1}};
  uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_ba2_write_general(files, 1, 7, 0, &bytes, &size), RADICLE_STATUS_OK);
  const std::vector<std::byte> written(reinterpret_cast<const std::byte*>(bytes),
                                       reinterpret_cast<const std::byte*>(bytes) + size);
  radicle_free_bytes(bytes);

  const auto reader = Ba2Reader::open(write_file(data() / "Seven.ba2", written));
  EXPECT_EQ(reader.version(), 7u);
  EXPECT_EQ(text_of(reader.extract(*reader.find("a.txt"))), "x");
}

TEST_F(Ba2ReaderTest, CApiWritesHeaderOnlyArchiveForZeroEntries) {
  uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_ba2_write_general(nullptr, 0, 1, 0, &bytes, &size), RADICLE_STATUS_OK);
  const std::vector<uint8_t> got(bytes, bytes + size);
  const std::vector<std::byte> written(reinterpret_cast<const std::byte*>(bytes),
                                       reinterpret_cast<const std::byte*>(bytes) + size);
  radicle_free_bytes(bytes);

  const std::vector<uint8_t> expected = {0x42, 0x54, 0x44, 0x58, 0x01, 0x00, 0x00, 0x00,
                                         0x47, 0x4E, 0x52, 0x4C, 0x00, 0x00, 0x00, 0x00,
                                         0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
  EXPECT_EQ(got, expected);

  const auto reader = Ba2Reader::open(write_file(data() / "Empty.ba2", written));
  EXPECT_EQ(reader.version(), 1u);
  EXPECT_TRUE(reader.entries().empty());
}

TEST_F(Ba2ReaderTest, CApiWriteGeneralReportsCallerErrorsAsInvalidArgument) {
  const char payload[] = "x";
  const auto buffer = reinterpret_cast<const uint8_t*>(payload);
  uint8_t* bytes = nullptr;
  size_t size = 0;

  const radicle_ba2_file files[] = {{"Meshes\\Gun.nif", buffer, 1}};
  const auto refuse = [&](const radicle_ba2_file* entries, size_t count, uint32_t version) {
    bytes = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(1));
    size = 7;
    EXPECT_EQ(radicle_ba2_write_general(entries, count, version, 0, &bytes, &size),
              RADICLE_STATUS_INVALID_ARGUMENT);
    EXPECT_EQ(bytes, nullptr);
    EXPECT_EQ(size, 0u);
  };

  refuse(files, 1, 5);
  EXPECT_STREQ(radicle_last_error(), "unsupported BA2 general version 5; supported GNRL versions are 1, 7 and 8");
  refuse(files, 1, 0);

  const radicle_ba2_file trailing[] = {{"Meshes\\", buffer, 1}};
  const radicle_ba2_file separator[] = {{"\\", buffer, 1},
                                        {"/", buffer, 1},
                                        {"Meshes/", buffer, 1}};
  const radicle_ba2_file non_1252[] = {{"Meshes\\\xC4\x80.nif", buffer, 1},
                                       {"Meshes\\\xFF.nif", buffer, 1}};
  refuse(trailing, 1, 1);
  for (const auto& entry : separator) refuse(&entry, 1, 1);
  for (const auto& entry : non_1252) refuse(&entry, 1, 1);
  const radicle_ba2_file dot_paths[] = {{".", buffer, 1}, {"\\.", buffer, 1}};
  for (const auto& entry : dot_paths) refuse(&entry, 1, 1);

  // Constraint: the 259-byte fixture must carry a directory so both hashes stay non-zero.
  const std::string at_hash_limit(260, 'a');
  const std::string under_hash_limit = "Meshes\\" + std::string(252, 'a');
  ASSERT_EQ(under_hash_limit.size(), 259u);
  const radicle_ba2_file too_long[] = {{at_hash_limit.c_str(), buffer, 1}};
  const radicle_ba2_file longest[] = {{under_hash_limit.c_str(), buffer, 1}};
  refuse(too_long, 1, 1);
  ASSERT_EQ(radicle_ba2_write_general(longest, 1, 1, 0, &bytes, &size), RADICLE_STATUS_OK);
  const std::vector<std::byte> written(reinterpret_cast<const std::byte*>(bytes),
                                       reinterpret_cast<const std::byte*>(bytes) + size);
  radicle_free_bytes(bytes);
  bytes = nullptr;
  size = 0;

  const auto hashes = fo4::archive::compute_ba2_hashes(under_hash_limit);
  EXPECT_NE(hashes.name, 0u);
  EXPECT_NE(hashes.directory, 0u);
  const auto longest_reader = Ba2Reader::open(write_file(data() / "Longest.ba2", written));
  ASSERT_EQ(longest_reader.entries().size(), 1u);
  EXPECT_EQ(longest_reader.entries()[0].name_hash, hashes.name);
  EXPECT_EQ(longest_reader.entries()[0].directory_hash, hashes.directory);

#if SIZE_MAX > 0xFFFFFFFFu
  const radicle_ba2_file oversized[] = {{"Meshes\\Gun.nif", buffer, size_t{1} << 32}};
  refuse(oversized, 1, 1);
  refuse(files, size_t{1} << 32, 1);
#endif

  ASSERT_EQ(radicle_ba2_write_general(files, 1, 1, 0, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_NE(bytes, nullptr);
  radicle_free_bytes(bytes);
}

TEST_F(Ba2ReaderTest, WritersRefuseNamesTheGameCannotHash) {
  const char payload[] = "x";
  for (const auto* path : {"Meshes\\Caf\xC3\xA9.nif", "Caf\xC3\xA9\\a.nif", "Meshes\\a.n\xC3\xA9"}) {
    const radicle_ba2_file files[] = {{path, reinterpret_cast<const uint8_t*>(payload), 1}};
    uint8_t* bytes = nullptr;
    size_t size = 0;
    EXPECT_EQ(radicle_ba2_write_general(files, 1, 1, 0, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT) << path;
    EXPECT_EQ(bytes, nullptr);
    fo4::archive::Ba2Packer packer({});
    EXPECT_THROW(packer.add(path, std::as_bytes(std::span(payload, 1))), fo4::archive::Ba2Error) << path;
  }
}

TEST_F(Ba2ReaderTest, CApiWritesTheCppGeneralBytesAndReadsThemBack) {
  const std::string mesh = "high";
  const std::string material(4096, 'm');
  const radicle_ba2_file files[] = {
      {"Meshes\\Shared.nif", reinterpret_cast<const uint8_t*>(mesh.data()), mesh.size()},
      {"Materials\\Gun.bgsm", reinterpret_cast<const uint8_t*>(material.data()), material.size()}};

  Ba2GeneralArchive expected;
  expected.entries = {general("Meshes\\Shared.nif", mesh), general("Materials\\Gun.bgsm", material)};

  uint8_t* out = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_ba2_write_general(files, 2, 1, 0, &out, &size), RADICLE_STATUS_OK);
  const auto* begin = reinterpret_cast<const std::byte*>(out);
  const std::vector<std::byte> written(begin, begin + size);
  radicle_free_bytes(out);
  EXPECT_EQ(written, fo4::archive::write_ba2_general(expected));

  const auto path = write_file(data() / "Abi - Main.ba2", written);
  radicle_ba2* ba2 = nullptr;
  ASSERT_EQ(radicle_ba2_open(path.string().c_str(), &ba2), RADICLE_STATUS_OK);
  radicle_ba2_info info{};
  ASSERT_EQ(radicle_ba2_get_info(ba2, &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.kind, RADICLE_BA2_GENERAL);
  EXPECT_EQ(info.version, 1u);
  EXPECT_EQ(info.has_name_table, 1);
  EXPECT_EQ(info.entry_count, 2u);
  radicle_ba2_entry_info entry{};
  ASSERT_EQ(radicle_ba2_get_entry(ba2, 1, &entry), RADICLE_STATUS_OK);
  EXPECT_STREQ(entry.path, "Materials\\Gun.bgsm");
  EXPECT_EQ(entry.unpacked_size, 4096u);
  EXPECT_EQ(entry.name_hash, 0xB5DA1C49u);
  EXPECT_EQ(entry.extension_hash, 0x6D736762u);
  EXPECT_EQ(entry.directory_hash, 0x7D1E021Bu);
  size_t index = 9;
  ASSERT_EQ(radicle_ba2_find(ba2, "materials/GUN.bgsm", &index), RADICLE_STATUS_OK);
  EXPECT_EQ(index, 1u);
  ASSERT_EQ(radicle_ba2_extract(ba2, 0, &out, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(std::string(reinterpret_cast<const char*>(out), size), mesh);
  radicle_free_bytes(out);
  radicle_ba2_close(ba2);

  ASSERT_EQ(radicle_ba2_write_general(files, 2, 1, 1, &out, &size), RADICLE_STATUS_OK);
  const auto* packed_begin = reinterpret_cast<const std::byte*>(out);
  const std::vector<std::byte> packed(packed_begin, packed_begin + size);
  radicle_free_bytes(out);
  Ba2GeneralArchive packed_expected;
  packed_expected.entries = {general("Meshes\\Shared.nif", mesh, true), general("Materials\\Gun.bgsm", material, true)};
  EXPECT_EQ(packed, fo4::archive::write_ba2_general(packed_expected));
  EXPECT_LT(packed.size(), written.size());

  const auto packed_path = write_file(data() / "Abi - Packed.ba2", packed);
  ASSERT_EQ(radicle_ba2_open(packed_path.string().c_str(), &ba2), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_ba2_extract(ba2, 1, &out, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(std::string(reinterpret_cast<const char*>(out), size), material);
  radicle_free_bytes(out);
  radicle_ba2_close(ba2);
}

TEST_F(Ba2ReaderTest, CApiWriteRefusesBadEntriesAndClearsOutputs) {
  const std::string payload = "x";
  const auto* bytes = reinterpret_cast<const uint8_t*>(payload.data());
  const std::string longest(259, 'a');
  const std::string too_long(260, 'a');
  const radicle_ba2_file longest_ok[] = {{longest.c_str(), bytes, 1}};
  const radicle_ba2_file null_path[] = {{nullptr, bytes, 1}};
  const radicle_ba2_file empty_path[] = {{"", bytes, 1}};
  const radicle_ba2_file too_long_path[] = {{too_long.c_str(), bytes, 1}};
  const radicle_ba2_file null_bytes[] = {{"Meshes\\A.nif", nullptr, 1}};
  const radicle_ba2_file duplicate[] = {{"Meshes\\A.nif", bytes, 1}, {"meshes/a.NIF", bytes, 1}};
  const radicle_ba2_file unmappable[] = {{"Meshes\\\xE4\xB8\xAD.nif", bytes, 1}};
  const radicle_ba2_file backslash[] = {{"\\", bytes, 1}};
  const radicle_ba2_file slashes[] = {{"///", bytes, 1}};
  const radicle_ba2_file trailing_separator[] = {{"Meshes\\", bytes, 1}};

  uint8_t sentinel = 0;
  uint8_t* out = nullptr;
  size_t size = 0;
  const auto refused = [&](const radicle_ba2_file* files, size_t count) {
    out = &sentinel;
    size = 7;
    EXPECT_EQ(radicle_ba2_write_general(files, count, 1, 0, &out, &size), RADICLE_STATUS_INVALID_ARGUMENT);
    EXPECT_EQ(out, nullptr);
    EXPECT_EQ(size, 0u);
  };
  refused(null_path, 1);
  refused(empty_path, 1);
  refused(too_long_path, 1);
  refused(null_bytes, 1);
  refused(duplicate, 2);
  refused(unmappable, 1);
  refused(backslash, 1);
  refused(slashes, 1);
  refused(trailing_separator, 1);
  refused(nullptr, 1);
  out = &sentinel;
  size = 7;
  EXPECT_EQ(radicle_ba2_write_general(longest_ok, 1, 2, 0, &out, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(out, nullptr);
  EXPECT_EQ(size, 0u);
  size = 7;
  EXPECT_EQ(radicle_ba2_write_general(longest_ok, 1, 1, 0, nullptr, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(size, 0u);

  ASSERT_EQ(radicle_ba2_write_general(longest_ok, 1, 1, 0, &out, &size), RADICLE_STATUS_OK);
  EXPECT_GT(size, 0u);
  radicle_free_bytes(out);
}

TEST_F(Ba2ReaderTest, CApiWriteEmptyFileListMatchesTheCppEmptyArchive) {
  uint8_t* out = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_ba2_write_general(nullptr, 0, 1, 0, &out, &size), RADICLE_STATUS_OK);
  const auto* begin = reinterpret_cast<const std::byte*>(out);
  const std::vector<std::byte> written(begin, begin + size);
  radicle_free_bytes(out);
  const Ba2GeneralArchive empty{};
  EXPECT_EQ(written, fo4::archive::write_ba2_general(empty));
}

namespace {

std::uint32_t bc_surface_bytes(std::uint32_t width, std::uint32_t height, std::uint32_t block_bytes) {
  return ((width + 3) / 4) * ((height + 3) / 4) * block_bytes;
}

std::vector<std::uint8_t> patterned(std::size_t count, std::uint8_t seed) {
  std::vector<std::uint8_t> out(count);
  for (std::size_t i = 0; i < count; ++i) out[i] = static_cast<std::uint8_t>(seed + i / 64);
  return out;
}

std::vector<std::uint8_t> dx10_dds(std::uint8_t dxgi,
                                   int width,
                                   int height,
                                   int mip_count,
                                   bool cube,
                                   const std::vector<std::uint8_t>& payload) {
  const auto format = fo4::texture::lookup_format(dxgi);
  const fo4::texture::DdsInfo info{width, height, mip_count, cube, cube ? 6 : 1, 1, 148, *format};
  auto bytes = fo4::texture::build_dds_header(info);
  bytes.insert(bytes.end(), payload.begin(), payload.end());
  return bytes;
}

fo4::archive::Ba2TextureArchive write_textures_and_read(const std::vector<radicle_ba2_file>& files,
                                                        uint32_t version,
                                                        int32_t compress) {
  uint8_t* bytes = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_ba2_write_textures(files.data(), files.size(), version, compress, &bytes, &size),
            RADICLE_STATUS_OK);
  const auto* begin = reinterpret_cast<const std::byte*>(bytes);
  const std::vector<std::byte> written(begin, begin + size);
  radicle_free_bytes(bytes);
  return fo4::archive::read_ba2_texture(written);
}

std::pair<std::uint16_t, std::uint16_t> mips_of(const fo4::archive::Ba2TextureChunk& chunk) {
  return {chunk.mip_first, chunk.mip_last};
}

}  // namespace

TEST(Ba2TextureWrite, CApiWritesDx10ArchivesWithMipChunksThatExtractToTheSourcePayload) {
  std::uint32_t chain = 0;
  for (std::uint32_t mip = 0; mip < 11; ++mip) chain += bc_surface_bytes(1024u >> mip, 1024u >> mip, 8);
  const auto payload = patterned(chain, 3);
  const auto dds = dx10_dds(71, 1024, 1024, 11, false, payload);
  const auto small = dx10_dds(71, 4, 4, 1, false, patterned(8, 9));

  for (const int32_t compress : {0, 1}) {
    const std::vector<radicle_ba2_file> files = {{"Textures\\Big_d.dds", dds.data(), dds.size()},
                                                 {"textures/Small_d.DDS", small.data(), small.size()}};
    const auto archive = write_textures_and_read(files, 8, compress);
    ASSERT_EQ(archive.version, 8u);
    ASSERT_EQ(archive.entries.size(), 2u);

    const auto& big = archive.entries[0];
    const auto hashes = fo4::archive::compute_ba2_hashes("Textures\\Big_d.dds");
    EXPECT_EQ(big.name_hash, hashes.name);
    EXPECT_EQ(big.directory_hash, hashes.directory);
    EXPECT_EQ(big.texture.width, 1024u);
    EXPECT_EQ(big.texture.height, 1024u);
    EXPECT_EQ(big.texture.mip_count, 11u);
    EXPECT_EQ(big.texture.dxgi_format, 71u);
    EXPECT_EQ(big.texture.flags, 0u);
    EXPECT_EQ(big.texture.tile_mode, 8u);
    ASSERT_EQ(big.chunks.size(), 3u);
    EXPECT_EQ(mips_of(big.chunks[0]), std::make_pair(std::uint16_t{0}, std::uint16_t{0}));
    EXPECT_EQ(mips_of(big.chunks[1]), std::make_pair(std::uint16_t{1}, std::uint16_t{1}));
    EXPECT_EQ(mips_of(big.chunks[2]), std::make_pair(std::uint16_t{2}, std::uint16_t{10}));
    EXPECT_EQ(big.chunks[0].decompressed_size, bc_surface_bytes(1024, 1024, 8));
    EXPECT_EQ(big.chunks[0].compressed, compress != 0);

    const auto extracted = fo4::archive::extract_ba2_texture_entry(big);
    ASSERT_EQ(extracted.size(), 128u + payload.size());
    EXPECT_TRUE(std::equal(payload.begin(), payload.end(),
                           reinterpret_cast<const std::uint8_t*>(extracted.data()) + 128));

    const auto& tiny = archive.entries[1];
    ASSERT_EQ(tiny.chunks.size(), 1u);
    EXPECT_EQ(tiny.chunks[0].decompressed_size, 8u);
    EXPECT_EQ(tiny.texture.mip_count, 1u);
  }
}

TEST(Ba2TextureWrite, CApiKeepsEveryCubemapFaceInOneChunk) {
  std::uint32_t chain = 0;
  for (std::uint32_t mip = 0; mip < 3; ++mip) chain += bc_surface_bytes(8u >> mip, 8u >> mip, 16);
  const auto payload = patterned(static_cast<std::size_t>(chain) * 6, 5);
  const auto dds = dx10_dds(77, 8, 8, 3, true, payload);

  const std::vector<radicle_ba2_file> files = {{"Textures\\Sky_e.dds", dds.data(), dds.size()}};
  const auto archive = write_textures_and_read(files, 1, 0);
  ASSERT_EQ(archive.entries.size(), 1u);
  const auto& cube = archive.entries[0];
  EXPECT_EQ(cube.texture.flags, 1u);
  ASSERT_EQ(cube.chunks.size(), 1u);
  EXPECT_EQ(mips_of(cube.chunks[0]), std::make_pair(std::uint16_t{0}, std::uint16_t{2}));
  EXPECT_EQ(cube.chunks[0].decompressed_size, payload.size());
  EXPECT_EQ(cube.chunks[0].data.size(), payload.size());
}

TEST(Ba2TextureWrite, CApiRefusesInputsThatCannotBecomeDx10Entries) {
  const auto good = dx10_dds(71, 8, 8, 1, false, patterned(32, 1));
  const auto truncated = dx10_dds(71, 8, 8, 1, false, patterned(31, 1));
  auto padded = dx10_dds(28, 4, 4, 1, false, patterned(80, 1));
  padded[8] = 0x0F;
  padded[20] = 20;
  std::vector<std::uint8_t> rgb24(128 + 48, 0);
  const auto put = [&](std::size_t at, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) rgb24[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
  };
  put(0, 0x20534444u);
  put(4, 124u);
  put(12, 4);
  put(16, 4);
  put(28, 1);
  put(80, 0x40u);
  put(88, 24u);
  put(92, 0xFF0000u);
  put(96, 0xFF00u);
  put(100, 0xFFu);

  uint8_t* bytes = nullptr;
  size_t size = 0;
  const auto write_one = [&](const char* path, const std::vector<std::uint8_t>& data, uint32_t version) {
    const radicle_ba2_file file{path, data.data(), data.size()};
    return radicle_ba2_write_textures(&file, 1, version, 0, &bytes, &size);
  };
  ASSERT_EQ(write_one("Textures\\a.dds", good, 1), RADICLE_STATUS_OK);
  radicle_free_bytes(bytes);
  EXPECT_EQ(write_one("Textures\\a.png", good, 1), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(write_one("Textures\\a.dds", truncated, 1), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(write_one("Textures\\a.dds", padded, 1), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(write_one("Textures\\a.dds", rgb24, 1), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(write_one("Textures\\a.dds", good, 5), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bytes, nullptr);

  const radicle_ba2_file twice[] = {{"Textures\\a.dds", good.data(), good.size()},
                                    {"textures/A.DDS", good.data(), good.size()}};
  EXPECT_EQ(radicle_ba2_write_textures(twice, 2, 1, 0, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_ba2_write_textures(nullptr, 1, 1, 0, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(Ba2TextureWrite, V1CompatibilityStampingAndXboxTileModeValidation) {
  Ba2GeneralArchive general_archive;
  general_archive.version = 8u;
  fo4::archive::Ba2GeneralEntry g_entry;
  g_entry.path = "Scripts\\Mod.pex";
  const auto g_hashes = fo4::archive::compute_ba2_hashes(g_entry.path);
  g_entry.name_hash = g_hashes.name;
  g_entry.extension_hash = g_hashes.extension;
  g_entry.directory_hash = g_hashes.directory;
  g_entry.chunks.push_back(fo4::archive::make_stored_ba2_chunk(bytes_of("pex")));
  general_archive.entries.push_back(std::move(g_entry));

  const auto gen_diags = fo4::archive::validate_ba2_general_for_target(general_archive);
  ASSERT_EQ(gen_diags.size(), 1u);
  EXPECT_EQ(gen_diags[0].code, "BA2_NON_V1_VERSION");

  const auto v1_general_bytes = fo4::archive::write_ba2_general_v1(general_archive);
  const auto v1_general = fo4::archive::read_ba2_general(v1_general_bytes);
  EXPECT_EQ(v1_general.version, 1u);
  EXPECT_TRUE(fo4::archive::validate_ba2_general_for_target(v1_general).empty());

  const auto dds = dx10_dds(71, 4, 4, 1, false, patterned(8, 3));
  fo4::archive::Ba2TextureArchive tex_archive;
  tex_archive.version = 8u;
  auto pc_entry = fo4::archive::build_ba2_texture_entry("Textures\\PcLinear_d.dds", dds, false);
  auto xbox_entry = fo4::archive::build_ba2_texture_entry("Textures\\XboxTiled_d.dds", dds, false);
  xbox_entry.texture.tile_mode = 0u;
  EXPECT_TRUE(fo4::archive::has_pc_linear_tile_mode(pc_entry));
  EXPECT_FALSE(fo4::archive::has_pc_linear_tile_mode(xbox_entry));
  tex_archive.entries.push_back(std::move(pc_entry));
  tex_archive.entries.push_back(std::move(xbox_entry));

  const auto pc_diags =
      fo4::archive::validate_ba2_texture_for_target(tex_archive, fo4::archive::Ba2PackTarget::pc);
  bool saw_v1_warn = false;
  bool saw_tile_warn = false;
  for (const auto& d : pc_diags) {
    if (d.code == "BA2_NON_V1_VERSION") saw_v1_warn = true;
    if (d.code == "BA2_DX10_NON_PC_TILE_MODE" && d.entry_path == "Textures\\XboxTiled_d.dds") {
      saw_tile_warn = true;
    }
  }
  EXPECT_TRUE(saw_v1_warn);
  EXPECT_TRUE(saw_tile_warn);

  const auto xbox_diags =
      fo4::archive::validate_ba2_texture_for_target(tex_archive, fo4::archive::Ba2PackTarget::xbox);
  const bool saw_xbox_linear = std::any_of(
      xbox_diags.begin(), xbox_diags.end(), [](const fo4::archive::Ba2PackDiagnostic& d) {
        return d.code == "BA2_DX10_PC_TILE_MODE_ON_XBOX" &&
               d.entry_path == "Textures\\PcLinear_d.dds";
      });
  EXPECT_TRUE(saw_xbox_linear);

  const auto v1_tex_bytes = fo4::archive::write_ba2_texture_v1(tex_archive);
  const auto v1_tex = fo4::archive::read_ba2_texture(v1_tex_bytes);
  EXPECT_EQ(v1_tex.version, 1u);
}

}  // namespace test_ba2_write_suite

namespace test_ba2_pack_suite {

namespace {

using ba2_fixture::Ba2ReaderTest;
using ba2_fixture::bytes_of;
using ba2_fixture::general;
using ba2_fixture::text_of;
using namespace fo4::archive;

std::vector<std::byte> noise(std::size_t size, std::uint32_t seed) {
  std::vector<std::byte> out(size);
  std::uint32_t state = seed * 2654435761u + 1u;
  for (auto& byte : out) {
    state = state * 1664525u + 1013904223u;
    byte = static_cast<std::byte>(state >> 24u);
  }
  return out;
}

Ba2PackOptions general(bool share, std::uint64_t split = 0) {
  Ba2PackOptions options;
  options.share_data = share;
  options.split_bytes = split;
  return options;
}

}  // namespace

TEST_F(Ba2ReaderTest, SharedDataStoresIdenticalContentOnce) {
  const auto same = noise(4096, 1);
  const auto other = noise(4096, 2);
  const auto build = [&](bool share) {
    Ba2Packer packer(general(share));
    packer.add("sound\\voice\\a.xwm", same);
    packer.add("sound\\voice\\b.xwm", same);
    packer.add("meshes\\c.nif", other);
    return packer.finish();
  };
  const auto plain = build(false);
  const auto shared = build(true);
  ASSERT_EQ(plain.size(), 1u);
  ASSERT_EQ(shared.size(), 1u);
  EXPECT_EQ(plain[0].shared_chunks, 0u);
  EXPECT_EQ(shared[0].shared_chunks, 1u);
  EXPECT_EQ(shared[0].shared_bytes, 4096u);
  EXPECT_EQ(plain[0].bytes.size() - shared[0].bytes.size(), 4096u);

  const auto path = write_file(data() / "Shared.ba2", shared[0].bytes);
  const auto reader = Ba2Reader::open(path);
  ASSERT_EQ(reader.entries().size(), 3u);
  EXPECT_EQ(reader.extract(*reader.find("sound/voice/a.xwm")), same);
  EXPECT_EQ(reader.extract(*reader.find("sound/voice/b.xwm")), same);
  EXPECT_EQ(reader.extract(*reader.find("meshes/c.nif")), other);
  EXPECT_EQ(reader.entries()[0].chunks[0].offset, reader.entries()[1].chunks[0].offset);

  const auto full = read_ba2_general(shared[0].bytes);
  EXPECT_EQ(extract_ba2_general_entry(full.entries[1]), same);
  const auto summary = summarize_ba2(reader);
  EXPECT_EQ(summary.shared_chunks, 1u);
  EXPECT_EQ(summary.entry_count, 3u);
  EXPECT_EQ(summary.version, 1u);
  EXPECT_EQ(summary.packed_bytes, 8192u);
}

TEST_F(Ba2ReaderTest, FullReaderAcceptsAManyTimesSharedChunk) {
  const auto same = noise(1000, 3);
  Ba2Packer packer(general(true));
  for (int i = 0; i < 5; ++i) packer.add("meshes\\f" + std::to_string(i) + ".nif", same, Ba2Compression::stored);
  const auto parts = packer.finish();
  EXPECT_NO_THROW(read_ba2_general(parts[0].bytes, 1200));
}

TEST_F(Ba2ReaderTest, SplitsAtTheCapAndEveryPartReadsBack) {
  std::vector<std::vector<std::byte>> payloads;
  Ba2Packer packer(general(true, 5000));
  for (int i = 0; i < 12; ++i) {
    payloads.push_back(noise(1500, 10 + i));
    packer.add("meshes\\m" + std::to_string(i) + ".nif", payloads.back(), Ba2Compression::stored);
  }
  const auto parts = packer.finish();
  ASSERT_GT(parts.size(), 2u);
  std::size_t files = 0;
  for (std::size_t p = 0; p < parts.size(); ++p) {
    EXPECT_LE(parts[p].bytes.size(), 5000u);
    files += parts[p].file_count;
    const auto path = write_file(data() / ba2_split_path("Mod - Main.ba2", p), parts[p].bytes);
    const auto reader = Ba2Reader::open(path);
    EXPECT_EQ(reader.entries().size(), parts[p].file_count);
  }
  EXPECT_EQ(files, 12u);
  EXPECT_EQ(ba2_split_path("Mod - Main.ba2", 0).string(), "Mod - Main.ba2");
  EXPECT_EQ(ba2_split_path("Mod - Main.ba2", 1).string(), "Mod - Main2.ba2");
  EXPECT_EQ(ba2_split_path("Mod - Main.ba2", 2).string(), "Mod - Main3.ba2");

  for (int i = 0; i < 12; ++i) {
    bool found = false;
    for (std::size_t p = 0; p < parts.size() && !found; ++p) {
      const auto reader = Ba2Reader::open(data() / ba2_split_path("Mod - Main.ba2", p));
      if (const auto at = reader.find("meshes/m" + std::to_string(i) + ".nif")) {
        EXPECT_EQ(reader.extract(*at), payloads[static_cast<std::size_t>(i)]);
        found = true;
      }
    }
    EXPECT_TRUE(found);
  }
}

TEST_F(Ba2ReaderTest, AnEntryLargerThanTheCapGetsAPartOfItsOwn) {
  Ba2Packer packer(general(false, 1000));
  packer.add("a.txt", noise(100, 1), Ba2Compression::stored);
  packer.add("big.bin", noise(4000, 2), Ba2Compression::stored);
  packer.add("b.txt", noise(100, 3), Ba2Compression::stored);
  const auto parts = packer.finish();
  ASSERT_EQ(parts.size(), 3u);
  EXPECT_EQ(parts[1].file_count, 1u);
}

TEST_F(Ba2ReaderTest, SoundAndStringFilesStayStoredUnlessFuzOrHkx) {
  EXPECT_FALSE(ba2_path_should_compress("Sound\\Voice\\Fallout4.esm\\npc\\a.xwm"));
  EXPECT_FALSE(ba2_path_should_compress("music/theme.xwm"));
  EXPECT_FALSE(ba2_path_should_compress("strings\\mod_en.strings"));
  EXPECT_TRUE(ba2_path_should_compress("sound\\voice\\a.fuz"));
  EXPECT_TRUE(ba2_path_should_compress("sound\\voice\\a.hkx"));
  EXPECT_TRUE(ba2_path_should_compress("meshes\\a.nif"));
  EXPECT_TRUE(ba2_path_should_compress("soundtrack\\a.txt"));

  const std::string text(4000, 'z');
  Ba2Packer packer(general(false));
  packer.add("sound\\fx\\a.wav", bytes_of(text));
  packer.add("sound\\voice\\a.fuz", bytes_of(text));
  packer.add("meshes\\a.nif", bytes_of(text));
  packer.add("sound\\fx\\forced.wav", bytes_of(text), Ba2Compression::deflate);
  packer.add("meshes\\raw.nif", bytes_of(text), Ba2Compression::stored);
  const auto parts = packer.finish();
  const auto path = write_file(data() / "Rules.ba2", parts[0].bytes);
  const auto reader = Ba2Reader::open(path);
  const auto packed = [&](const char* name) { return reader.entries()[*reader.find(name)].chunks[0].packed_size != 0; };
  EXPECT_FALSE(packed("sound/fx/a.wav"));
  EXPECT_TRUE(packed("sound/voice/a.fuz"));
  EXPECT_TRUE(packed("meshes/a.nif"));
  EXPECT_TRUE(packed("sound/fx/forced.wav"));
  EXPECT_FALSE(packed("meshes/raw.nif"));
}

TEST_F(Ba2ReaderTest, TextureArchivesCompressUnlessTheOptionAndTheFileSayStored) {
  const auto format = fo4::texture::lookup_format(71);
  ASSERT_TRUE(format.has_value());
  auto dds = fo4::texture::build_dds_header(fo4::texture::DdsInfo{256, 256, 1, false, 1, 1, 148, *format});
  dds.resize(dds.size() + 32768);
  const std::span<const std::byte> view(reinterpret_cast<const std::byte*>(dds.data()), dds.size());

  const auto packed_chunks = [&](bool compress, Ba2Compression mode) {
    Ba2PackOptions options;
    options.kind = Ba2Kind::texture;
    options.compress = compress;
    Ba2Packer packer(options);
    packer.add("textures/a_d.dds", view, mode);
    const auto path = write_file(data() / "Tex.ba2", packer.finish()[0].bytes);
    return Ba2Reader::open(path).entries()[0].chunks[0].packed_size != 0;
  };
  EXPECT_TRUE(packed_chunks(true, Ba2Compression::automatic));
  EXPECT_TRUE(packed_chunks(false, Ba2Compression::automatic));
  EXPECT_TRUE(packed_chunks(false, Ba2Compression::deflate));
  EXPECT_TRUE(packed_chunks(true, Ba2Compression::stored));
  EXPECT_FALSE(packed_chunks(false, Ba2Compression::stored));
}

TEST_F(Ba2ReaderTest, RepackReplacesAddsAndRemovesInsideAnArchive) {
  Ba2Packer packer(general(true));
  packer.add("meshes\\a.nif", bytes_of("alpha"));
  packer.add("meshes\\b.nif", bytes_of("bravo"));
  packer.add("meshes\\c.nif", bytes_of("charlie"));
  const auto source = write_file(data() / "Source.ba2", packer.finish()[0].bytes);

  std::vector<Ba2Edit> edits;
  edits.push_back({"Meshes/B.nif", bytes_of("BRAVO2"), Ba2Compression::automatic});
  edits.push_back({"meshes\\a.nif", std::nullopt, Ba2Compression::automatic});
  edits.push_back({"meshes\\d.nif", bytes_of("delta"), Ba2Compression::automatic});
  const auto parts = repack_ba2(source, edits, general(true));
  ASSERT_EQ(parts.size(), 1u);
  const auto output = write_file(data() / "Source.ba2", parts[0].bytes);
  const auto reader = Ba2Reader::open(output);
  ASSERT_EQ(reader.entries().size(), 3u);
  EXPECT_FALSE(reader.find("meshes/a.nif"));
  EXPECT_EQ(text_of(reader.extract(*reader.find("meshes/b.nif"))), "BRAVO2");
  EXPECT_EQ(text_of(reader.extract(*reader.find("meshes/c.nif"))), "charlie");
  EXPECT_EQ(text_of(reader.extract(*reader.find("meshes/d.nif"))), "delta");
  EXPECT_LT(*reader.find("meshes/b.nif"), *reader.find("meshes/c.nif"));

  const std::vector<Ba2Edit> missing{{"meshes\\nope.nif", std::nullopt, Ba2Compression::automatic}};
  EXPECT_THROW(repack_ba2(output, missing, general(true)), std::invalid_argument);
  const std::vector<Ba2Edit> twice{{"meshes/c.nif", std::nullopt, Ba2Compression::automatic},
                                   {"Meshes/C.nif", std::nullopt, Ba2Compression::automatic}};
  EXPECT_THROW(repack_ba2(output, twice, general(true)), std::invalid_argument);
}

// Detects: removing one path also deleting a second entry that only normalizes to the same name.
TEST_F(Ba2ReaderTest, RepackRemovalNeverDropsADotComponentTwin) {
  const auto twins = write_general("Twins.ba2", {general("meshes\\.\\x.nif", "dotted"),
                                                 general("meshes\\x.nif", "plain"), general("meshes\\b.nif", "bravo")});
  const std::vector<Ba2Edit> remove{{"Meshes/X.nif", std::nullopt, Ba2Compression::automatic}};
  const auto parts = repack_ba2(twins, remove, general(true));
  ASSERT_EQ(parts.size(), 1u);
  const auto reader = Ba2Reader::open(write_file(data() / "Kept.ba2", parts[0].bytes));
  ASSERT_EQ(reader.entries().size(), 2u);
  EXPECT_EQ(reader.entries()[0].path, "meshes\\.\\x.nif");
  EXPECT_EQ(text_of(reader.extract(0)), "dotted");
  EXPECT_EQ(text_of(reader.extract(*reader.find("meshes/b.nif"))), "bravo");

  const auto unnamed =
      write_general("Unnamed.ba2", {general("meshes\\.\\x.nif", "one"), general("meshes\\.\\.\\x.nif", "two")});
  EXPECT_THROW(repack_ba2(unnamed, remove, general(true)), std::invalid_argument);

  const auto doubled = write_general("Doubled.ba2", {general("meshes\\x.nif", "one"), general("Meshes\\X.nif", "two"),
                                                     general("meshes\\b.nif", "bravo")});
  const auto cleared = repack_ba2(doubled, remove, general(true));
  ASSERT_EQ(cleared.size(), 1u);
  EXPECT_EQ(Ba2Reader::open(write_file(data() / "Cleared.ba2", cleared[0].bytes)).entries().size(), 1u);
}

// Detects: an unfollowable symlinked file or folder being left out of a listing without an error.
TEST_F(Ba2ReaderTest, ListingRefusesAnUnreadableSymlinkInsteadOfOmittingIt) {
#ifdef _WIN32
  GTEST_SKIP() << "folder permission bits are POSIX only";
#else
  write_file(data() / "meshes" / "a.nif", bytes_of("a"));
  const auto locked = data().parent_path() / "Locked";
  write_file(locked / "b.nif", bytes_of("b"));
  std::filesystem::create_directories(locked / "textures");
  std::filesystem::create_symlink(data().parent_path() / "Gone", data() / "meshes" / "dangling.nif");
  std::filesystem::create_directory_symlink(locked / "textures", data() / "textures");
  const auto resolver = fo4::archive::AssetResolver::open_roots(std::vector<std::filesystem::path>{data()}, {});

  std::filesystem::permissions(locked, std::filesystem::perms::none);
  std::error_code probe;
  const std::filesystem::directory_iterator probe_it(locked, probe);
  if (!probe) {
    std::filesystem::permissions(locked, std::filesystem::perms::owner_all);
    GTEST_SKIP() << "running with rights that ignore folder permissions";
  }
  std::size_t beside = 0;
  EXPECT_NO_THROW(beside = resolver.list("meshes", ".nif", true).size());
  EXPECT_EQ(beside, 1u);
  EXPECT_THROW(static_cast<void>(resolver.list("textures", "", true)), fo4::archive::Ba2Error);
  std::filesystem::create_symlink(locked / "b.nif", data() / "meshes" / "b.nif");
  EXPECT_THROW(static_cast<void>(resolver.list("meshes", ".nif", true)), fo4::archive::Ba2Error);
  std::filesystem::permissions(locked, std::filesystem::perms::owner_all);
#endif
}

TEST_F(Ba2ReaderTest, FindsIdenticalFilesByContent) {
  const auto same = noise(300, 7);
  Ba2Packer packer(general(false));
  packer.add("a\\one.bin", same);
  packer.add("a\\two.bin", noise(300, 8));
  packer.add("b\\three.bin", same);
  packer.add("b\\four.bin", bytes_of("x"));
  packer.add("b\\five.bin", same);
  const auto path = write_file(data() / "Dups.ba2", packer.finish()[0].bytes);
  const auto groups = find_identical_entries(Ba2Reader::open(path));
  ASSERT_EQ(groups.size(), 1u);
  EXPECT_EQ(groups[0].size, 300u);
  EXPECT_EQ(groups[0].entries, (std::vector<std::size_t>{0, 2, 4}));
}

TEST_F(Ba2ReaderTest, PackerRefusesDuplicatePathsAndBadVersions) {
  Ba2Packer packer(general(true));
  packer.add("meshes\\a.nif", bytes_of("x"));
  EXPECT_THROW(packer.add("MESHES/a.nif", bytes_of("y")), Ba2Error);
  EXPECT_THROW(packer.add("", bytes_of("y")), Ba2Error);
  Ba2PackOptions bad;
  bad.version = 5;
  EXPECT_THROW(Ba2Packer{bad}, Ba2Error);
}

namespace {

radicle_ba2_pack_options c_options(int32_t share, uint64_t split) {
  return {RADICLE_BA2_GENERAL, 1u, 1, share, split};
}

std::vector<std::byte> c_part_bytes(const radicle_ba2_pack* pack, std::size_t index) {
  radicle_ba2_pack_part part{};
  EXPECT_EQ(radicle_ba2_pack_get_part(pack, index, &part), RADICLE_STATUS_OK);
  const auto* begin = reinterpret_cast<const std::byte*>(part.bytes);
  return std::vector<std::byte>(begin, begin + part.size);
}

}  // namespace

TEST_F(Ba2ReaderTest, CApiPackSharesDataAndRejectsBadInput) {
  const auto same = noise(4096, 7);
  const auto* raw = reinterpret_cast<const uint8_t*>(same.data());
  const radicle_ba2_pack_file files[] = {{"a/one.bin", raw, same.size(), RADICLE_BA2_COMPRESS_STORED},
                                         {"a/two.bin", raw, same.size(), RADICLE_BA2_COMPRESS_STORED}};
  const auto shared = c_options(1, 0);
  const auto unshared = c_options(0, 0);
  radicle_ba2_pack* a = nullptr;
  radicle_ba2_pack* b = nullptr;
  ASSERT_EQ(radicle_ba2_pack_files(files, 2, &shared, &a), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_ba2_pack_files(files, 2, &unshared, &b), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_ba2_pack_part_count(a), 1u);
  radicle_ba2_pack_part part{};
  ASSERT_EQ(radicle_ba2_pack_get_part(a, 0, &part), RADICLE_STATUS_OK);
  EXPECT_EQ(part.file_count, 2u);
  EXPECT_EQ(part.shared_chunks, 1u);
  EXPECT_EQ(part.shared_bytes, same.size());
  EXPECT_EQ(c_part_bytes(b, 0).size() - c_part_bytes(a, 0).size(), same.size());

  const auto reader = Ba2Reader::open(write_file(data() / "CPack.ba2", c_part_bytes(a, 0)));
  EXPECT_EQ(reader.extract(*reader.find("a/one.bin")), same);
  EXPECT_EQ(reader.extract(*reader.find("a/two.bin")), same);
  EXPECT_EQ(radicle_ba2_pack_get_part(a, 1, &part), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_ba2_pack_destroy(a);
  radicle_ba2_pack_destroy(b);

  radicle_ba2_pack* none = nullptr;
  auto bad_version = shared;
  bad_version.version = 5;
  EXPECT_EQ(radicle_ba2_pack_files(files, 2, &bad_version, &none), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(none, nullptr);
  const radicle_ba2_pack_file twice[] = {{"a.bin", raw, 4, RADICLE_BA2_COMPRESS_AUTO},
                                         {"A.BIN", raw, 4, RADICLE_BA2_COMPRESS_AUTO}};
  EXPECT_EQ(radicle_ba2_pack_files(twice, 2, &shared, &none), RADICLE_STATUS_INVALID_ARGUMENT);
  const radicle_ba2_pack_file unknown[] = {{"a.bin", raw, 4, static_cast<radicle_ba2_compression>(9)}};
  EXPECT_EQ(radicle_ba2_pack_files(unknown, 1, &shared, &none), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_ba2_pack_files(files, 2, nullptr, &none), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_ba2_pack_files(files, 2, &shared, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(Ba2ReaderTest, CApiPackSplitsAtTheCapAndPartsReadBack) {
  std::vector<std::vector<std::byte>> blobs;
  std::vector<std::string> names;
  std::vector<radicle_ba2_pack_file> files;
  for (std::uint32_t i = 0; i < 6; ++i) {
    blobs.push_back(noise(3000, 100 + i));
    names.push_back("meshes/m" + std::to_string(i) + ".bin");
  }
  for (std::size_t i = 0; i < blobs.size(); ++i) {
    files.push_back({names[i].c_str(), reinterpret_cast<const uint8_t*>(blobs[i].data()), blobs[i].size(),
                     RADICLE_BA2_COMPRESS_STORED});
  }
  const auto options = c_options(1, 8000);
  radicle_ba2_pack* pack = nullptr;
  ASSERT_EQ(radicle_ba2_pack_files(files.data(), files.size(), &options, &pack), RADICLE_STATUS_OK);
  const auto parts = radicle_ba2_pack_part_count(pack);
  ASSERT_GT(parts, 1u);
  std::size_t seen = 0;
  for (std::size_t i = 0; i < parts; ++i) {
    const auto bytes = c_part_bytes(pack, i);
    EXPECT_LE(bytes.size(), 8000u);
    const auto reader = Ba2Reader::open(write_file(data() / ("CSplit" + std::to_string(i) + ".ba2"), bytes));
    for (std::size_t j = 0; j < blobs.size(); ++j) {
      if (const auto index = reader.find(names[j])) {
        EXPECT_EQ(reader.extract(*index), blobs[j]);
        ++seen;
      }
    }
  }
  EXPECT_EQ(seen, blobs.size());
  radicle_ba2_pack_destroy(pack);
}

TEST_F(Ba2ReaderTest, CApiRepackRemovesANameTheWritersRefuse) {
  Ba2GeneralArchive archive;
  archive.entries = {general("Meshes\\Caf\xC3\xA9.nif", "bad"), general("Meshes\\b.nif", "good")};
  const auto path = write_file(data() / "Bad.ba2", fo4::archive::write_ba2_general(archive));

  const radicle_ba2_edit edits[] = {{"Meshes\\Caf\xC3\xA9.nif", nullptr, 0, 1, RADICLE_BA2_COMPRESS_AUTO}};
  const auto options = c_options(0, 0);
  radicle_ba2_pack* edited = nullptr;
  const radicle_ba2_edit added[] = {{"Meshes\\Caf\xC3\xA9.nif", nullptr, 0, 0, RADICLE_BA2_COMPRESS_AUTO}};
  EXPECT_EQ(radicle_ba2_repack(path.string().c_str(), added, 1, &options, &edited), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find(added[0].path), std::string::npos);
  ASSERT_EQ(radicle_ba2_repack(path.string().c_str(), edits, 1, &options, &edited), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto reader = Ba2Reader::open(write_file(data() / "Clean.ba2", c_part_bytes(edited, 0)));
  radicle_ba2_pack_destroy(edited);
  EXPECT_EQ(reader.entries().size(), 1u);
  EXPECT_EQ(text_of(reader.extract(*reader.find("meshes/b.nif"))), "good");
}

TEST_F(Ba2ReaderTest, CApiRepackSummaryAndIdenticalReport) {
  const auto same = noise(2048, 9);
  const auto* raw = reinterpret_cast<const uint8_t*>(same.data());
  const radicle_ba2_pack_file files[] = {{"x/a.bin", raw, same.size(), RADICLE_BA2_COMPRESS_STORED},
                                         {"x/b.bin", raw, same.size(), RADICLE_BA2_COMPRESS_STORED},
                                         {"x/c.bin", raw, 100, RADICLE_BA2_COMPRESS_STORED}};
  const auto unshared = c_options(0, 0);
  radicle_ba2_pack* pack = nullptr;
  ASSERT_EQ(radicle_ba2_pack_files(files, 3, &unshared, &pack), RADICLE_STATUS_OK);
  const auto path = write_file(data() / "CInfo.ba2", c_part_bytes(pack, 0));
  radicle_ba2_pack_destroy(pack);

  radicle_ba2* ba2 = nullptr;
  ASSERT_EQ(radicle_ba2_open(path.string().c_str(), &ba2), RADICLE_STATUS_OK);
  radicle_ba2_summary summary{};
  ASSERT_EQ(radicle_ba2_get_summary(ba2, &summary), RADICLE_STATUS_OK);
  EXPECT_EQ(summary.kind, RADICLE_BA2_GENERAL);
  EXPECT_EQ(summary.version, 1u);
  EXPECT_EQ(summary.entry_count, 3u);
  EXPECT_EQ(summary.chunk_count, 3u);
  EXPECT_EQ(summary.stored_chunks, 3u);
  EXPECT_EQ(summary.shared_chunks, 0u);

  radicle_ba2_identical* groups = nullptr;
  ASSERT_EQ(radicle_ba2_find_identical(ba2, &groups), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_ba2_identical_count(groups), 1u);
  radicle_ba2_identical_group group{};
  ASSERT_EQ(radicle_ba2_identical_get(groups, 0, &group), RADICLE_STATUS_OK);
  EXPECT_EQ(group.size, same.size());
  EXPECT_EQ(group.entry_count, 2u);
  radicle_ba2_identical_destroy(groups);
  radicle_ba2_close(ba2);

  const auto replacement = bytes_of("new");
  const radicle_ba2_edit edits[] = {
      {"x/a.bin", reinterpret_cast<const uint8_t*>(replacement.data()), replacement.size(), 0, RADICLE_BA2_COMPRESS_STORED},
      {"x/b.bin", nullptr, 0, 1, RADICLE_BA2_COMPRESS_AUTO},
      {"x/d.txt", reinterpret_cast<const uint8_t*>(replacement.data()), replacement.size(), 0, RADICLE_BA2_COMPRESS_AUTO}};
  const auto shared = c_options(1, 0);
  radicle_ba2_pack* edited = nullptr;
  ASSERT_EQ(radicle_ba2_repack(path.string().c_str(), edits, 3, &shared, &edited), RADICLE_STATUS_OK);
  const auto reader = Ba2Reader::open(write_file(data() / "CEdited.ba2", c_part_bytes(edited, 0)));
  radicle_ba2_pack_destroy(edited);
  EXPECT_EQ(reader.entries().size(), 3u);
  EXPECT_EQ(text_of(reader.extract(*reader.find("x/a.bin"))), "new");
  EXPECT_EQ(text_of(reader.extract(*reader.find("x/d.txt"))), "new");
  EXPECT_FALSE(reader.find("x/b.bin").has_value());

  const radicle_ba2_edit missing[] = {{"x/none.bin", nullptr, 0, 1, RADICLE_BA2_COMPRESS_AUTO}};
  EXPECT_EQ(radicle_ba2_repack(path.string().c_str(), missing, 1, &shared, &edited), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_ba2_repack(nullptr, edits, 3, &shared, &edited), RADICLE_STATUS_INVALID_ARGUMENT);

  int32_t compress = -1;
  ASSERT_EQ(radicle_ba2_path_should_compress("sound/fx/a.wav", &compress), RADICLE_STATUS_OK);
  EXPECT_EQ(compress, 0);
  ASSERT_EQ(radicle_ba2_path_should_compress("sound/fx/a.fuz", &compress), RADICLE_STATUS_OK);
  EXPECT_EQ(compress, 1);
  ASSERT_EQ(radicle_ba2_path_should_compress("meshes/a.nif", &compress), RADICLE_STATUS_OK);
  EXPECT_EQ(compress, 1);
}

}  // namespace test_ba2_pack_suite
