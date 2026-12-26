#include "core_test_common.hpp"
#include "fo4/core/error.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "real_data_build.hpp"
#include "temp_data_dir.hpp"
#include "real_data.hpp"
#include "official_masters.hpp"
#include <nlohmann/json.hpp>
#include <zlib.h>
#include <iostream>
#include <random>
#include "fo4/c_api.h"
#include "temp_dir.hpp"
#include "fo4/plugin/maintenance.hpp"
namespace sec_test_compression {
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
}  // namespace sec_test_compression
namespace sec_test_tes4_header_setters {
namespace {
std::vector<std::byte> make_tes4(std::uint32_t flags, bool has_master) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  if (has_master) {
    fo4::test::write_subrecord(out, "MAST", std::string_view{"Base.esm\0", 9});
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  return out.bytes;
}
std::vector<std::byte> make_tes4_with_ignored_subrecords() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::ByteWriter ofst;
  ofst.u32(0x0B0A0908u);
  fo4::test::write_subrecord(out, "OFST", ofst.bytes);
  fo4::test::ByteWriter dele;
  dele.u8(0x01);
  fo4::test::write_subrecord(out, "DELE", dele.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Base.esm\0", 9});
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::ByteWriter scrn;
  scrn.u32(0xDEADBEEFu);
  fo4::test::write_subrecord(out, "SCRN", scrn.bytes);
  fo4::test::ByteWriter tnam;
  tnam.u32(0x4Eu);
  tnam.u32(0x00000B02u);
  fo4::test::write_subrecord(out, "TNAM", tnam.bytes);
  fo4::test::ByteWriter intv;
  intv.u32(7);
  fo4::test::write_subrecord(out, "INTV", intv.bytes);
  fo4::test::ByteWriter incc;
  incc.u32(0xDEADBEEFu);
  fo4::test::write_subrecord(out, "INCC", incc.bytes);
  fo4::test::end_record(out, tes4);
  return out.bytes;
}
std::vector<std::byte> subrecord_bytes(const fo4::Plugin& plugin, std::string_view signature) {
  for (const auto& sub : plugin.tes4.subrecords) {
    if (sub.signature.to_string() == signature) {
      return sub.data;
    }
  }
  return {};
}
std::vector<std::string> subrecord_names(const fo4::Plugin& plugin) {
  std::vector<std::string> names;
  for (const auto& sub : plugin.tes4.subrecords) {
    names.push_back(sub.signature.to_string());
  }
  return names;
}
fo4::Plugin round_trip(const fo4::Plugin& plugin) {
  return fo4::read_plugin(fo4::write_plugin(plugin), "Header.esp");
}
using fo4::test::TempDir;
std::filesystem::path write_source(const TempDir& dir, const std::string& name, std::uint32_t flags,
                                   bool has_master) {
  const auto path = dir.path / name;
  const auto bytes = make_tes4(flags, has_master);
  std::ofstream stream(path, std::ios::binary | std::ios::trunc);
  stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  return path;
}
}  // namespace
TEST(Tes4Header, AuthorSetAndReplaceRoundTrip) {
  auto plugin = fo4::read_plugin(make_tes4(0, false), "Header.esp");
  plugin = fo4::set_plugin_author(std::move(plugin), "Nomad");
  auto reloaded = round_trip(plugin);
  EXPECT_EQ(reloaded.header.author, "Nomad");
  EXPECT_EQ(subrecord_names(reloaded), (std::vector<std::string>{"HEDR", "CNAM"}));
  plugin = fo4::set_plugin_author(std::move(reloaded), "Nomad");
  reloaded = round_trip(plugin);
  EXPECT_EQ(reloaded.header.author, "Nomad");
  EXPECT_EQ(subrecord_names(reloaded), (std::vector<std::string>{"HEDR", "CNAM"}));
}
TEST(Tes4Header, DescriptionSetReplaceAndClear) {
  auto plugin = fo4::read_plugin(make_tes4(0, false), "Header.esp");
  plugin = fo4::set_plugin_description(std::move(plugin), "First");
  EXPECT_EQ(round_trip(plugin).header.description, "First");
  plugin = fo4::set_plugin_description(std::move(plugin), "Second");
  auto reloaded = round_trip(plugin);
  EXPECT_EQ(reloaded.header.description, "Second");
  plugin = fo4::set_plugin_description(std::move(reloaded), "");
  reloaded = round_trip(plugin);
  EXPECT_TRUE(reloaded.header.description.empty());
  EXPECT_EQ(subrecord_names(reloaded), (std::vector<std::string>{"HEDR"}));
}
TEST(Tes4Header, InsertsCnamBeforeSnamBeforeMast) {
  auto description_first = fo4::read_plugin(make_tes4(0, true), "Header.esp");
  description_first = fo4::set_plugin_description(std::move(description_first), "Desc");
  description_first = fo4::set_plugin_author(std::move(description_first), "Auth");
  const auto reloaded = round_trip(description_first);
  EXPECT_EQ(subrecord_names(reloaded),
            (std::vector<std::string>{"HEDR", "CNAM", "SNAM", "MAST", "DATA"}));
  ASSERT_EQ(reloaded.header.masters.size(), 1u);
  EXPECT_EQ(reloaded.header.author, "Auth");
  EXPECT_EQ(reloaded.header.description, "Desc");
  auto author_first = fo4::read_plugin(make_tes4(0, true), "Header.esp");
  author_first = fo4::set_plugin_author(std::move(author_first), "Auth");
  author_first = fo4::set_plugin_description(std::move(author_first), "Desc");
  EXPECT_EQ(subrecord_names(round_trip(author_first)),
            (std::vector<std::string>{"HEDR", "CNAM", "SNAM", "MAST", "DATA"}));
}
TEST(Tes4Header, RejectsEmbeddedNulAndUnrepresentableText) {
  auto plugin = fo4::read_plugin(make_tes4(0, false), "Header.esp");
  const std::string_view with_nul{"Ab\0Cd", 5};
  const std::string_view unrepresentable{"\xE7\x8C\xAB"};
  EXPECT_THROW(static_cast<void>(fo4::set_plugin_author(plugin, with_nul)), std::invalid_argument);
  EXPECT_THROW(static_cast<void>(fo4::set_plugin_description(plugin, unrepresentable)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(fo4::set_plugin_author(plugin, unrepresentable)),
               std::invalid_argument);
}
TEST(Tes4Header, AuthorAndDescriptionAreZstringsOnLocalizedPlugin) {
  auto plugin = fo4::read_plugin(make_tes4(0x80, false), "Header.esp");
  plugin = fo4::set_plugin_author(std::move(plugin), "Nomad");
  plugin = fo4::set_plugin_description(std::move(plugin), "Desc");
  const auto reloaded = round_trip(plugin);
  EXPECT_TRUE(reloaded.header.tes4_flags.is_localized());
  EXPECT_EQ(reloaded.header.author, "Nomad");
  EXPECT_EQ(reloaded.header.description, "Desc");
  EXPECT_EQ(subrecord_names(reloaded), (std::vector<std::string>{"HEDR", "CNAM", "SNAM"}));
}
TEST(Tes4Header, MasterFlagSetAndClearKeepsSmallFile) {
  auto plugin = fo4::read_plugin(make_tes4(0x200, false), "Flagged.esp");
  plugin = fo4::set_plugin_master_flag(std::move(plugin), true);
  EXPECT_TRUE(plugin.header.tes4_flags.is_master());
  EXPECT_TRUE(plugin.tes4.header.flags.is_master());
  auto reloaded = round_trip(plugin);
  EXPECT_TRUE(reloaded.header.tes4_flags.is_master());
  EXPECT_TRUE(reloaded.header.tes4_flags.is_small_file());
  plugin = fo4::set_plugin_master_flag(std::move(reloaded), false);
  reloaded = round_trip(plugin);
  EXPECT_FALSE(reloaded.header.tes4_flags.is_master());
  EXPECT_FALSE(reloaded.tes4.header.flags.is_master());
  EXPECT_TRUE(reloaded.header.tes4_flags.is_small_file());
}
TEST(Tes4Header, LocalizedFlagSetClearAndIndependentOfMaster) {
  auto plugin = fo4::read_plugin(make_tes4(0x200, false), "Flagged.esp");
  plugin = fo4::set_plugin_localized_flag(std::move(plugin), true);
  EXPECT_TRUE(plugin.header.tes4_flags.is_localized());
  EXPECT_TRUE(plugin.tes4.header.flags.is_localized());
  EXPECT_TRUE(plugin.header.tes4_flags.is_small_file());
  plugin = fo4::set_plugin_localized_flag(std::move(plugin), true);
  EXPECT_TRUE(plugin.header.tes4_flags.is_localized());
  plugin = fo4::set_plugin_master_flag(std::move(plugin), true);
  EXPECT_TRUE(plugin.header.tes4_flags.is_master());
  EXPECT_TRUE(plugin.header.tes4_flags.is_localized());
  auto reloaded = round_trip(plugin);
  EXPECT_TRUE(reloaded.header.tes4_flags.is_localized());
  EXPECT_TRUE(reloaded.header.tes4_flags.is_master());
  EXPECT_TRUE(reloaded.header.tes4_flags.is_small_file());
  reloaded = fo4::set_plugin_localized_flag(std::move(reloaded), false);
  EXPECT_FALSE(reloaded.header.tes4_flags.is_localized());
  EXPECT_FALSE(reloaded.tes4.header.flags.is_localized());
  EXPECT_TRUE(reloaded.header.tes4_flags.is_master());
  const auto cleared = round_trip(reloaded);
  EXPECT_FALSE(cleared.header.tes4_flags.is_localized());
  EXPECT_FALSE(cleared.tes4.header.flags.is_localized());
  EXPECT_TRUE(cleared.header.tes4_flags.is_master());
}
TEST(Tes4Header, KeepsTnamScrnOfstAndDeleAcrossTextSetters) {
  auto plugin = fo4::read_plugin(make_tes4_with_ignored_subrecords(), "Header.esp");
  const auto ofst = subrecord_bytes(plugin, "OFST");
  const auto dele = subrecord_bytes(plugin, "DELE");
  const auto scrn = subrecord_bytes(plugin, "SCRN");
  const auto tnam = subrecord_bytes(plugin, "TNAM");
  EXPECT_EQ(ofst.size(), 4u);
  EXPECT_EQ(dele.size(), 1u);
  EXPECT_EQ(scrn.size(), 4u);
  EXPECT_EQ(tnam.size(), 8u);
  EXPECT_EQ(plugin.header.intv.value_or(0), 7u);
  EXPECT_EQ(plugin.header.incc.value_or(0), 0xDEADBEEFu);
  plugin = fo4::set_plugin_author(std::move(plugin), "Nomad");
  plugin = fo4::set_plugin_description(std::move(plugin), "Desc");
  const auto reloaded = round_trip(plugin);
  EXPECT_EQ(subrecord_names(reloaded),
            (std::vector<std::string>{"HEDR", "OFST", "DELE", "CNAM", "SNAM", "MAST", "DATA",
                                      "SCRN", "TNAM", "INTV", "INCC"}));
  EXPECT_EQ(subrecord_bytes(reloaded, "OFST"), ofst);
  EXPECT_EQ(subrecord_bytes(reloaded, "DELE"), dele);
  EXPECT_EQ(subrecord_bytes(reloaded, "SCRN"), scrn);
  EXPECT_EQ(subrecord_bytes(reloaded, "TNAM"), tnam);
  EXPECT_EQ(reloaded.header.author, "Nomad");
  EXPECT_EQ(reloaded.header.description, "Desc");
  EXPECT_EQ(reloaded.header.intv.value_or(0), 7u);
  ASSERT_EQ(reloaded.header.masters.size(), 1u);
  EXPECT_EQ(reloaded.header.masters.front().key.filename(), "Base.esm");
}
TEST(Tes4Header, ClearedMasterOnEslIsRestoredByPathSave) {
  auto plugin = fo4::read_plugin(make_tes4(0x201, false), "Flagged.esl");
  plugin = fo4::set_plugin_master_flag(std::move(plugin), false);
  const auto path_saved = fo4::read_plugin(fo4::write_plugin(plugin, "Flagged.esl"), "Flagged.esl");
  EXPECT_TRUE(path_saved.header.tes4_flags.is_master());
  const auto unsaved = fo4::read_plugin(fo4::write_plugin(plugin), "Flagged.esl");
  EXPECT_FALSE(unsaved.header.tes4_flags.is_master());
}
TEST(Tes4HeaderCApi, SetsAuthorAndDescriptionThroughTheHandle) {
  TempDir dir;
  const auto source = write_source(dir, "Header.esp", 0, false).string();
  const auto out = (dir.path / "Out.esp").string();
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(source.c_str(), &plugin), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_NE(plugin, nullptr);
  ASSERT_EQ(radicle_plugin_set_author(plugin, "Nomad"), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_plugin_set_description(plugin, "Desc"), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(radicle_plugin_write_file(plugin, out.c_str()), RADICLE_STATUS_OK)
      << radicle_last_error();
  radicle_plugin_destroy(plugin);
  const auto reloaded = fo4::read_plugin_file(out);
  EXPECT_EQ(reloaded.header.author, "Nomad");
  EXPECT_EQ(reloaded.header.description, "Desc");
}
TEST(Tes4HeaderCApi, CopiesHeaderSubrecordsThroughTheHandle) {
  TempDir dir;
  const auto source = write_source(dir, "Header.esp", 0, false).string();
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(source.c_str(), &plugin), RADICLE_STATUS_OK)
      << radicle_last_error();
  size_t count = 0;
  ASSERT_EQ(radicle_plugin_header_subrecord_count(plugin, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 1u);
  std::uint8_t signature[4] = {};
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  std::int32_t extended = 0;
  ASSERT_EQ(radicle_plugin_header_copy_subrecord(plugin, 0, signature, &bytes, &size, &extended),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(std::string(reinterpret_cast<const char*>(signature), 4), "HEDR");
  EXPECT_EQ(size, 12u);
  radicle_free_bytes(bytes);
  EXPECT_EQ(radicle_plugin_header_copy_subrecord(plugin, count, signature, &bytes, &size, &extended),
            RADICLE_STATUS_NOT_FOUND);
  radicle_plugin_destroy(plugin);
}
TEST(Tes4HeaderCApi, SetsMasterFlagThroughTheHandle) {
  TempDir dir;
  const auto source = write_source(dir, "Header.esp", 0x200, false).string();
  const auto out = (dir.path / "Out.esp").string();
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(source.c_str(), &plugin), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(radicle_plugin_set_master_flag(plugin, 1), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_plugin_write_file(plugin, out.c_str()), RADICLE_STATUS_OK)
      << radicle_last_error();
  radicle_plugin_destroy(plugin);
  const auto reloaded = fo4::read_plugin_file(out);
  EXPECT_TRUE(reloaded.header.tes4_flags.is_master());
  EXPECT_TRUE(reloaded.header.tes4_flags.is_small_file());
}
TEST(Tes4HeaderCApi, SetsLocalizedFlagThroughTheHandle) {
  TempDir dir;
  const auto source = write_source(dir, "Header.esp", 0x200, false).string();
  const auto out = (dir.path / "Out.esp").string();
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(source.c_str(), &plugin), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(radicle_plugin_set_localized_flag(plugin, 1), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(radicle_plugin_write_file(plugin, out.c_str()), RADICLE_STATUS_OK)
      << radicle_last_error();
  radicle_plugin_destroy(plugin);
  const auto reloaded = fo4::read_plugin_file(out);
  EXPECT_TRUE(reloaded.header.tes4_flags.is_localized());
  EXPECT_TRUE(reloaded.header.tes4_flags.is_small_file());
}
TEST(Tes4HeaderCApi, RejectsBadArgumentsAndLeavesPluginUnchanged) {
  TempDir dir;
  const auto source = write_source(dir, "Header.esp", 0, false).string();
  const auto out = (dir.path / "Out.esp").string();
  EXPECT_EQ(radicle_plugin_set_author(nullptr, "Nomad"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_description(nullptr, "Desc"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_master_flag(nullptr, 1), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_localized_flag(nullptr, 1), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(source.c_str(), &plugin), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(radicle_plugin_set_author(plugin, "Nomad"), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(radicle_plugin_set_author(plugin, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_author(plugin, "\xE7\x8C\xAB"), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_plugin_write_file(plugin, out.c_str()), RADICLE_STATUS_OK)
      << radicle_last_error();
  radicle_plugin_destroy(plugin);
  EXPECT_EQ(fo4::read_plugin_file(out).header.author, "Nomad");
}
TEST(Tes4HeaderCApi, UnrepresentableDescriptionMapsToInvalidArgumentAndPluginStaysUsable) {
  TempDir dir;
  const auto source = write_source(dir, "Header.esp", 0, false).string();
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(source.c_str(), &plugin), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(radicle_plugin_set_description(plugin, "\xE7\x8C\xAB"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_FALSE(std::string(radicle_last_error()).empty());
  EXPECT_EQ(radicle_plugin_set_description(plugin, "Desc"), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_plugin_destroy(plugin);
}
TEST(Tes4HeaderCApi, RefusesALocalizedFlagChangeThatWouldMisreadExistingText) {
  TempDir dir;
  const auto source = (dir.path / "Header.esp").string();
  const auto out = (dir.path / "Out.esp").string();
  for (const auto& [flags, full, conflict] :
       {std::tuple{std::uint32_t{0}, std::string_view{"Widget\0", 7}, "inline text"},
        std::tuple{std::uint32_t{0x80}, std::string_view{"\x01\0\0\0", 4}, "string ID"}}) {
    auto bytes = make_tes4(flags, false);
    fo4::test::ByteWriter body;
    const auto group = fo4::test::begin_group(body, "MISC", 0);
    const auto record = fo4::test::begin_record(body, "MISC", 0, 0x800u);
    fo4::test::write_subrecord(body, "FULL", full);
    fo4::test::end_record(body, record);
    fo4::test::end_group(body, group);
    bytes.insert(bytes.end(), body.bytes.begin(), body.bytes.end());
    std::ofstream(source, std::ios::binary | std::ios::trunc)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    const bool localized = flags != 0;
    radicle_plugin* plugin = nullptr;
    ASSERT_EQ(radicle_plugin_read_file(source.c_str(), &plugin), RADICLE_STATUS_OK) << radicle_last_error();
    EXPECT_EQ(radicle_plugin_set_localized_flag(plugin, localized ? 0 : 1), RADICLE_STATUS_INVALID_ARGUMENT);
    const std::string error = radicle_last_error();
    EXPECT_NE(error.find(conflict), std::string::npos) << error;
    EXPECT_NE(error.find("nothing was changed"), std::string::npos) << error;
    EXPECT_EQ(radicle_plugin_set_localized_flag(plugin, localized ? 1 : 0), RADICLE_STATUS_OK)
        << radicle_last_error();
    ASSERT_EQ(radicle_plugin_write_file(plugin, out.c_str()), RADICLE_STATUS_OK) << radicle_last_error();
    radicle_plugin_destroy(plugin);
    EXPECT_EQ(fo4::read_plugin_file(out).header.tes4_flags.is_localized(), localized);
  }
}
}  // namespace sec_test_tes4_header_setters
namespace sec_test_master_usage {
namespace {
fo4::Plugin plugin_with_three_masters() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  for (const std::string_view master : {std::string_view{"Fallout4.esm\0", 13},
                                        std::string_view{"Unused.esp\0", 11},
                                        std::string_view{"Linked.esp\0", 11}}) {
    fo4::test::write_subrecord(out, "MAST", master);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  const auto override_record = fo4::test::begin_record(out, "MISC", 0, 0x00012345);
  fo4::test::end_record(out, override_record);
  const auto own = fo4::test::begin_record(out, "MISC", 0, 0x03000800);
  fo4::test::ByteWriter ksiz;
  ksiz.u32(1);
  fo4::test::write_subrecord(out, "KSIZ", ksiz.bytes);
  fo4::test::ByteWriter kwda;
  kwda.u32(0x02000ABC);
  fo4::test::write_subrecord(out, "KWDA", kwda.bytes);
  fo4::test::end_record(out, own);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Patch.esp");
}
}  // namespace
TEST(MasterUsage, CountsOverridesAndLinksPerMaster) {
  auto plugin = plugin_with_three_masters();
  const auto usage = fo4::scan_master_usage(plugin);
  ASSERT_EQ(usage.references.size(), 3u);
  EXPECT_EQ(usage.references[0], 1u);
  EXPECT_EQ(usage.references[1], 0u);
  EXPECT_EQ(usage.references[2], 1u);
  EXPECT_TRUE(usage.complete());
}
TEST(MasterUsage, DroppingUnusedMasterKeepsEveryLink) {
  auto plugin = plugin_with_three_masters();
  const auto kept = fo4::used_masters(plugin, fo4::scan_master_usage(plugin));
  ASSERT_EQ(kept.size(), 2u);
  EXPECT_EQ(kept[0].key.filename(), "Fallout4.esm");
  EXPECT_EQ(kept[1].key.filename(), "Linked.esp");
  const auto cleaned = fo4::remap_plugin_masters(plugin, kept);
  const auto reread = fo4::read_plugin(fo4::write_plugin(cleaned), "Patch.esp");
  ASSERT_EQ(reread.header.masters.size(), 2u);
  EXPECT_NE(fo4::find_record(reread, fo4::FormKey::parse("012345:Fallout4.esm")), nullptr);
  const auto* own = fo4::find_record(reread, fo4::FormKey::parse("000800:Patch.esp"));
  ASSERT_NE(own, nullptr);
  const auto usage = fo4::scan_master_usage(reread);
  EXPECT_EQ(usage.references[1], 1u);
}
}  // namespace sec_test_master_usage
