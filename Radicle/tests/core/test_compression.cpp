#include "fo4/core/error.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/plugin/text_export.hpp"
#include "fo4/plugin/writer.hpp"
#include "plugin_bytes.hpp"
#include "real_data_build.hpp"
#include "temp_data_dir.hpp"
#include "real_data.hpp"
#include "official_masters.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <zlib.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <cstring>
#include <stdexcept>
#include <string>

namespace {

std::vector<std::byte> compressed_plugin(std::span<const std::byte> stream,
                                       std::uint32_t declared_size) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto grup = fo4::test::begin_group(out, "MISC", 0);
  const auto rec = fo4::test::begin_record(out, "MISC", fo4::RecordFlags::compressed, 0x00000801);
  out.u32(declared_size);
  out.raw(stream);
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grup);
  return out.bytes;
}


std::vector<std::byte> zlib_compress_at(std::span<const std::byte> data, int level) {
  uLongf size = compressBound(static_cast<uLong>(data.size()));
  std::vector<std::byte> out(size);
  const int rc = compress2(reinterpret_cast<Bytef*>(out.data()), &size,
                           reinterpret_cast<const Bytef*>(data.data()), static_cast<uLong>(data.size()), level);
  EXPECT_EQ(rc, Z_OK);
  out.resize(size);
  return out;
}

std::vector<std::byte> bulky_inner(std::string_view edid) {
  fo4::test::ByteWriter inner;
  fo4::test::write_subrecord(inner, "EDID", std::string{edid} + '\0');
  std::string text;
  for (int line = 0; line < 400; ++line) {
    text += "line " + std::to_string(line * 7919 % 1000) + " of the compressed record body\n";
  }
  fo4::test::write_subrecord(inner, "DESC", text);
  return inner.bytes;
}
}

TEST(Compression, RawDeflateAndGzipFramingLoadsUndecodable) {
  fo4::test::ByteWriter inner;
  fo4::test::write_subrecord(inner, "EDID", std::string_view{"Framing\0", 8});
  const auto zlib = fo4::test::zlib_compress(inner.bytes);
  ASSERT_GT(zlib.size(), 6u);
  const auto raw = std::span{zlib}.subspan(2, zlib.size() - 6);
  const auto declared = static_cast<std::uint32_t>(inner.size());
  const auto raw_plugin = fo4::read_plugin(compressed_plugin(raw, declared));
  const auto* raw_record = fo4::find_record(raw_plugin, fo4::RawFormId{0x00000801});
  ASSERT_NE(raw_record, nullptr);
  EXPECT_TRUE(raw_record->undecodable);

  fo4::test::ByteWriter gzip;
  for (const auto byte : {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 0, 255}) {
    gzip.u8(static_cast<std::uint8_t>(byte));
  }
  gzip.raw(raw);
  gzip.u32(static_cast<std::uint32_t>(crc32(
      0, reinterpret_cast<const Bytef*>(inner.bytes.data()), declared)));
  gzip.u32(declared);
  const auto gzip_plugin = fo4::read_plugin(compressed_plugin(gzip.bytes, declared));
  const auto* gzip_record = fo4::find_record(gzip_plugin, fo4::RawFormId{0x00000801});
  ASSERT_NE(gzip_record, nullptr);
  EXPECT_TRUE(gzip_record->undecodable);
  EXPECT_NO_THROW(fo4::read_plugin(compressed_plugin(zlib, declared)));
}

TEST(Compression, BadZlibChecksumLoadsUndecodable) {
  fo4::test::ByteWriter inner;
  fo4::test::write_subrecord(inner, "EDID", std::string_view{"Checksum\0", 9});
  auto stream = fo4::test::zlib_compress(inner.bytes);
  stream.back() ^= std::byte{1};
  auto plugin = fo4::read_plugin(compressed_plugin(
      stream, static_cast<std::uint32_t>(inner.size())));
  const auto* record = fo4::find_record(plugin, fo4::RawFormId{0x00000801});
  ASSERT_NE(record, nullptr);
  EXPECT_TRUE(record->undecodable);
}

TEST(Compression, ShortInflatedOutputLoadsUndecodable) {
  fo4::test::ByteWriter inner;
  fo4::test::write_subrecord(inner, "EDID", std::string_view{"Short\0", 6});
  const auto stream = fo4::test::zlib_compress(inner.bytes);
  const auto declared = static_cast<std::uint32_t>(inner.size() + 16);
  auto plugin = fo4::read_plugin(compressed_plugin(stream, declared));
  const auto* record = fo4::find_record(plugin, fo4::RawFormId{0x00000801});
  ASSERT_NE(record, nullptr);
  EXPECT_TRUE(record->undecodable);
  EXPECT_TRUE(record->subrecords.empty());
}

TEST(Compression, PayloadUnderFourBytesFailsThePluginRead) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::end_record(out, tes4);
  const auto grup = fo4::test::begin_group(out, "MISC", 0);
  const auto rec = fo4::test::begin_record(out, "MISC", fo4::RecordFlags::compressed, 0x00000801);
  out.u8(1);
  out.u8(2);
  out.u8(3);
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grup);
  EXPECT_THROW(static_cast<void>(fo4::read_plugin(out.bytes)), fo4::parse_error);
}

TEST(Compression, CompressedExtendedSubrecordPreservesPhysicalMarker) {
  fo4::test::ByteWriter inner;
  const std::vector<std::byte> payload(0x10000, std::byte{0x42});
  fo4::test::write_xxxx_subrecord(inner, "ZZZZ", payload);
  const auto bytes = compressed_plugin(fo4::test::zlib_compress(inner.bytes),
                                       static_cast<std::uint32_t>(inner.size()));
  auto plugin = fo4::read_plugin(bytes);
  const auto* record = fo4::find_record(plugin, fo4::RawFormId{0x00000801});
  ASSERT_NE(record, nullptr);
  ASSERT_EQ(record->subrecords.size(), 2u);
  EXPECT_EQ(record->subrecords[0].signature, fo4::sig_xxxx);
  EXPECT_TRUE(record->subrecords[1].extended_size);
  EXPECT_EQ(record->subrecords[1].data, payload);
  plugin.original_range.clear();
  EXPECT_EQ(fo4::write_plugin(plugin), bytes);
}

TEST(CompressionTextRoundTrip, CompressedRecordRebuildsToOriginalBytes) {
  fo4::test::ByteWriter inner;
  fo4::test::write_subrecord(inner, "EDID", std::string_view{"Compressed\0", 11});
  const auto bytes = compressed_plugin(fo4::test::zlib_compress(inner.bytes),
                                       static_cast<std::uint32_t>(inner.size()));
  const auto plugin = fo4::read_plugin(bytes, "Compressed.esp");
  fo4::test::TempDataDir scratch;
  const auto rebuilt = fo4::write_plugin(
      fo4::import_plugin_text(fo4::export_plugin_text(plugin, scratch.path())));
  EXPECT_EQ(rebuilt, bytes);
  EXPECT_EQ(rebuilt, fo4::write_plugin(fo4::test::canonical_plugin(plugin)));
}

TEST(CompressionTextRoundTrip, CompressedExtendedSubrecordRebuildsToOriginalBytes) {
  fo4::test::ByteWriter inner;
  const std::vector<std::byte> payload(0x10000, std::byte{0x42});
  fo4::test::write_xxxx_subrecord(inner, "ZZZZ", payload);
  const auto bytes = compressed_plugin(fo4::test::zlib_compress(inner.bytes),
                                       static_cast<std::uint32_t>(inner.size()));
  const auto plugin = fo4::read_plugin(bytes, "Extended.esp");
  fo4::test::TempDataDir scratch;
  const auto rebuilt = fo4::write_plugin(
      fo4::import_plugin_text(fo4::export_plugin_text(plugin, scratch.path())));
  EXPECT_EQ(rebuilt, bytes);
}

TEST(CompressionTextRoundTrip, RecordCompressedAtNonDefaultLevelRebuildsToOriginalBytes) {
  // An unchanged compressed record must keep its original bytes whatever zlib level made them.
  const auto inner = bulky_inner("Levels");
  const auto declared = static_cast<std::uint32_t>(inner.size());
  ASSERT_NE(zlib_compress_at(inner, Z_NO_COMPRESSION), fo4::test::zlib_compress(inner));
  for (const int level : {Z_NO_COMPRESSION, Z_BEST_SPEED, Z_BEST_COMPRESSION}) {
    SCOPED_TRACE(level);
    const auto bytes = compressed_plugin(zlib_compress_at(inner, level), declared);
    const auto plugin = fo4::read_plugin(bytes, "Levels.esp");
    fo4::test::TempDataDir scratch;
    const auto dir = fo4::export_plugin_text(plugin, scratch.path());
    const auto record = nlohmann::json::parse(fo4::test::folder_contents(dir).at("MISC/000801@Levels.esp.json"));
    ASSERT_TRUE(record.contains("compressed_payload"));
    EXPECT_EQ(record.at("compressed_payload").at("declared_size"), declared);
    const auto imported = fo4::import_plugin_text(dir);
    EXPECT_EQ(fo4::write_plugin(imported), bytes);
    fo4::test::TempDataDir second;
    EXPECT_EQ(fo4::test::folder_contents(fo4::export_plugin_text(imported, second.path())),
              fo4::test::folder_contents(dir));
  }
}

TEST(CompressionTextRoundTrip, EditedCompressedRecordIsRecompressedAtTheDefaultLevel) {
  // A record whose text was edited must be recompressed, never keep the stale compressed bytes.
  const auto inner = bulky_inner("Before");
  const auto bytes = compressed_plugin(zlib_compress_at(inner, Z_NO_COMPRESSION),
                                       static_cast<std::uint32_t>(inner.size()));
  const auto plugin = fo4::read_plugin(bytes, "Edit.esp");
  fo4::test::TempDataDir scratch;
  const auto dir = fo4::export_plugin_text(plugin, scratch.path());
  const auto file = dir / "MISC" / "000801@Edit.esp.json";
  nlohmann::json record;
  {
    std::ifstream in{file, std::ios::binary};
    record = nlohmann::json::parse(in);
  }
  ASSERT_EQ(record.at("subrecords").at(0).at("sig"), "EDID");
  record["subrecords"][0]["hex"] = "416674657200";
  {
    std::ofstream out{file, std::ios::binary | std::ios::trunc};
    out << record.dump(2) << "\n";
  }
  const auto rebuilt = fo4::write_plugin(fo4::import_plugin_text(dir));
  const auto edited = bulky_inner("After");
  EXPECT_NE(rebuilt, bytes);
  EXPECT_EQ(rebuilt, compressed_plugin(fo4::test::zlib_compress(edited), static_cast<std::uint32_t>(edited.size())));
}

TEST(CompressionTextRoundTrip, KeptCompressedPayloadIsRebuiltWhenAMasterShiftsItsLinks) {
  // Detects a stale imported payload written after a master change moved the record's own links.
  fo4::test::ByteWriter inner;
  fo4::test::write_subrecord(inner, "EDID", std::string_view{"Linked\0", 7});
  fo4::test::ByteWriter count;
  count.u32(1);
  fo4::test::write_subrecord(inner, "KSIZ", count.bytes);
  fo4::test::ByteWriter keyword;
  keyword.u32(0x00000802);
  fo4::test::write_subrecord(inner, "KWDA", keyword.bytes);
  const auto bytes = compressed_plugin(fo4::test::zlib_compress(inner.bytes),
                                       static_cast<std::uint32_t>(inner.size()));
  const auto plugin = fo4::read_plugin(bytes, "Linked.esp");
  fo4::test::TempDataDir scratch;
  const auto imported = fo4::import_plugin_text(fo4::export_plugin_text(plugin, scratch.path()));
  const std::vector<fo4::PluginKey> masters{fo4::PluginKey::from_filename("Fallout4.esm")};
  const auto expected = fo4::write_plugin(fo4::remap_plugin_masters(plugin, masters));
  const auto rebuilt = fo4::write_plugin(fo4::remap_plugin_masters(imported, masters));
  EXPECT_EQ(rebuilt, expected);
  const auto reread = fo4::read_plugin(rebuilt, "Linked.esp");
  const auto* record = fo4::find_record(reread, fo4::RawFormId{0x01000801});
  ASSERT_NE(record, nullptr);
  const auto* kwda = fo4::find_subrecord(*record, fo4::Signature::from_string("KWDA"));
  ASSERT_NE(kwda, nullptr);
  ASSERT_EQ(kwda->data.size(), 4u);
  std::uint32_t link = 0;
  std::memcpy(&link, kwda->data.data(), 4);
  EXPECT_EQ(link, 0x01000802u);
}

TEST(CompressionTextRoundTrip, UndecodableRecordIsRefusedAndWritesNothing) {
  fo4::test::ByteWriter inner;
  fo4::test::write_subrecord(inner, "EDID", std::string_view{"Checksum\0", 9});
  auto stream = fo4::test::zlib_compress(inner.bytes);
  stream.back() ^= std::byte{1};
  const auto plugin = fo4::read_plugin(
      compressed_plugin(stream, static_cast<std::uint32_t>(inner.size())), "Checksum.esp");
  const auto* record = fo4::find_record(plugin, fo4::RawFormId{0x00000801});
  ASSERT_NE(record, nullptr);
  ASSERT_TRUE(record->undecodable);
  fo4::test::TempDataDir scratch;
  EXPECT_THROW(static_cast<void>(fo4::export_plugin_text(plugin, scratch.path())),
               std::invalid_argument);
  EXPECT_TRUE(std::filesystem::is_empty(scratch.path()));
}

TEST(CompressionRealData, OfficialMastersUseZlibAndPreserveBytes) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  record_game_build(detect_game_build(dir));
  for (const auto* name : fo4::test::kOfficialMasters) {
    const auto path = std::filesystem::path{dir} / name;
    ASSERT_TRUE(std::filesystem::exists(path)) << name;
    auto plugin = fo4::read_plugin_file(path);
    std::size_t count = 0;
    for (const auto* record : fo4::collect_records(plugin)) {
      if (!record->compressed) continue;
      const auto bytes = fo4::record_original_bytes(plugin, *record);
      ASSERT_GT(bytes.size(), fo4::k_record_header_size + 6) << name;
      const auto cmf = std::to_integer<unsigned>(bytes[fo4::k_record_header_size + 4]);
      const auto flg = std::to_integer<unsigned>(bytes[fo4::k_record_header_size + 5]);
      EXPECT_EQ(cmf & 15u, 8u) << name;
      EXPECT_EQ((cmf * 256u + flg) % 31u, 0u) << name;
      ++count;
    }
    EXPECT_GT(count, 0u) << name;
    const auto expected = fo4::test::original_bytes(plugin);
    plugin.original_range.clear();
    EXPECT_EQ(fo4::write_plugin(plugin), expected) << name;
    std::cout << name << ": " << count << " compressed records\n";
  }
}

#include <cstdint>
#include <random>
#include <string>
#include <vector>

TEST(Compression, InflatesCompressedRecordAndKeepsOriginalBytes) {
  fo4::test::ByteWriter inner;
  fo4::test::write_subrecord(inner, "EDID", std::string_view{"Compressed\0", 11});

  const auto compressed = fo4::test::zlib_compress(inner.bytes);

  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::end_record(out, tes4);
  const auto grup = fo4::test::begin_group(out, "MISC", 0);
  const auto rec = fo4::test::begin_record(out, "MISC", fo4::RecordFlags::compressed, 0x01000801);
  out.u32(static_cast<std::uint32_t>(inner.bytes.size()));
  out.raw(compressed);
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grup);

  auto plugin = fo4::read_plugin(out.bytes);
  const auto* record = fo4::find_record(plugin, fo4::RawFormId{0x01000801});
  ASSERT_NE(record, nullptr);
  EXPECT_TRUE(record->compressed);
  EXPECT_EQ(record->uncompressed_size, inner.bytes.size());
  ASSERT_EQ(record->subrecords.size(), 1u);
  EXPECT_EQ(record->subrecords[0].signature, fo4::sig_edid);
  EXPECT_GT(fo4::test::record_original_bytes(plugin, *record).size(), inner.bytes.size());
}

TEST(Compression, CorruptCompressedPayloadLoadsUndecodable) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::end_record(out, tes4);
  const auto grup = fo4::test::begin_group(out, "MISC", 0);
  const auto rec = fo4::test::begin_record(out, "MISC", fo4::RecordFlags::compressed, 0x01000801);
  out.u32(32);
  out.raw(std::string_view{"not-zlib-data-at-all"});
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grup);

  auto plugin = fo4::read_plugin(out.bytes);
  const auto* record = fo4::find_record(plugin, fo4::RawFormId{0x01000801});
  ASSERT_NE(record, nullptr);
  EXPECT_TRUE(record->undecodable);
  EXPECT_TRUE(record->subrecords.empty());
}

TEST(Compression, OversizedDeclaredSizeLoadsUndecodable) {
  std::mt19937 rng{0x5EEDu};
  std::vector<std::byte> compressed(1'100'000);
  for (auto& byte : compressed) {
    byte = std::byte{static_cast<std::uint8_t>(rng())};
  }

  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::end_record(out, tes4);
  const auto grup = fo4::test::begin_group(out, "MISC", 0);
  const auto rec = fo4::test::begin_record(out, "MISC", fo4::RecordFlags::compressed, 0x01000801);
  out.u32(0x40000001u);
  out.raw(compressed);
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grup);

  auto plugin = fo4::read_plugin(out.bytes);
  const auto* record = fo4::find_record(plugin, fo4::RawFormId{0x01000801});
  ASSERT_NE(record, nullptr);
  EXPECT_TRUE(record->undecodable);
  EXPECT_TRUE(record->subrecords.empty());
}

TEST(Compression, EmptyStreamIsValidAndRequired) {
  const std::array<Bytef, 32> buffer{};
  uLongf size = static_cast<uLongf>(buffer.size());
  ASSERT_EQ(compress(const_cast<Bytef*>(buffer.data()), &size,
                     reinterpret_cast<const Bytef*>(""), 0), Z_OK);
  const std::vector<std::byte> empty_stream(
      reinterpret_cast<const std::byte*>(buffer.data()),
      reinterpret_cast<const std::byte*>(buffer.data()) + size);

  auto decoded = fo4::read_plugin(compressed_plugin(empty_stream, 0));
  const auto* decoded_record = fo4::find_record(decoded, fo4::RawFormId{0x00000801});
  ASSERT_NE(decoded_record, nullptr);
  EXPECT_FALSE(decoded_record->undecodable);
  EXPECT_TRUE(decoded_record->subrecords.empty());

  auto missing = fo4::read_plugin(compressed_plugin({}, 0));
  const auto* missing_record = fo4::find_record(missing, fo4::RawFormId{0x00000801});
  ASSERT_NE(missing_record, nullptr);
  EXPECT_TRUE(missing_record->undecodable);
}

TEST(Compression, RebuiltEmptyCompressedRecordWritesACompleteStream) {
  const std::array<Bytef, 32> buffer{};
  uLongf size = static_cast<uLongf>(buffer.size());
  ASSERT_EQ(compress(const_cast<Bytef*>(buffer.data()), &size,
                     reinterpret_cast<const Bytef*>(""), 0), Z_OK);
  const std::vector<std::byte> empty_stream(
      reinterpret_cast<const std::byte*>(buffer.data()),
      reinterpret_cast<const std::byte*>(buffer.data()) + size);

  auto plugin = fo4::read_plugin(compressed_plugin(empty_stream, 0));
  plugin.original_range.clear();
  const auto written = fo4::write_plugin(plugin);
  auto reread = fo4::read_plugin(written);
  const auto* record = fo4::find_record(reread, fo4::RawFormId{0x00000801});
  ASSERT_NE(record, nullptr);
  EXPECT_FALSE(record->undecodable);
  const auto bytes = fo4::test::record_original_bytes(reread, *record);
  ASSERT_GT(bytes.size(), fo4::k_record_header_size + 5u);
  EXPECT_EQ(std::to_integer<unsigned>(bytes[fo4::k_record_header_size + 4]) & 15u, 8u);
}

TEST(Compression, TrailingBytesAfterZlibStreamLoadsUndecodable) {
  fo4::test::ByteWriter inner;
  fo4::test::write_subrecord(inner, "EDID", std::string_view{"Suffix\0", 7});
  auto stream = fo4::test::zlib_compress(inner.bytes);
  ASSERT_FALSE(stream.empty());
  for (const char ch : std::string_view{"TRAILING"}) {
    stream.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  }

  auto plugin = fo4::read_plugin(compressed_plugin(stream, static_cast<std::uint32_t>(inner.size())));
  const auto* record = fo4::find_record(plugin, fo4::RawFormId{0x00000801});
  ASSERT_NE(record, nullptr);
  EXPECT_TRUE(record->undecodable);
}
