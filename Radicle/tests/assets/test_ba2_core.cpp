#include "material_asset_test_support.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/archive/ba2.hpp"
#include "fo4/archive/ba2_reader.hpp"
#include "fo4/archive/ba2_texture.hpp"
#include "fo4/material/material_file.hpp"
#include "fo4/nif/shader.hpp"
#include "fo4/nif/nif_write.hpp"
#include "fo4/texture/dds.hpp"
#include "material_file_builder.hpp"
#include "plugin_bytes.hpp"
#include "temp_data_dir.hpp"
#include "temp_dir.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace test_ba2_suite {

namespace {

std::vector<std::byte> bytes(std::string_view text) {
  std::vector<std::byte> out;
  out.reserve(text.size());
  for (const char ch : text) {
    out.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
  }
  return out;
}

void u64(fo4::test::ByteWriter& out, std::uint64_t value) {
  out.u32(static_cast<std::uint32_t>(value & 0xFFFFFFFFull));
  out.u32(static_cast<std::uint32_t>(value >> 32u));
}

fo4::test::ByteWriter header(std::uint32_t version, std::uint32_t tag,
                             std::uint32_t count, std::uint64_t strings) {
  fo4::test::ByteWriter out;
  out.u32(0x58445442u);  // BTDX
  out.u32(version);
  out.u32(tag);
  out.u32(count);
  u64(out, strings);
  return out;
}

}  // namespace

TEST(Ba2General, RoundTripsStoredCompressedAndMultiChunkEntries) {
  const auto first = bytes("mesh payload");
  std::string repeated(4096, 'A');
  repeated.replace(1000, 16, "compressed-data!");
  const auto second = bytes(repeated);
  const auto third_a = bytes("first chunk/");
  const auto third_b = bytes("second chunk");

  fo4::archive::Ba2GeneralArchive archive;
  archive.version = 1;
  archive.has_string_table = true;
  archive.entries = {
      {0x11111111u, 0x22222222u, 0x33333333u, 0x7Fu,
       "Meshes\\Weapons\\One.nif",
       {fo4::archive::make_stored_ba2_chunk(first)}},
      {0x44444444u, 0x55555555u, 0x66666666u, 0x12u,
       "Scripts\\Compressed.pex",
       {fo4::archive::make_compressed_ba2_chunk(second)}},
      {0x77777777u, 0x88888888u, 0x99999999u, 0x34u,
       "Interface\\Combined.bin",
       {fo4::archive::make_stored_ba2_chunk(third_a),
        fo4::archive::make_compressed_ba2_chunk(third_b)}}};

  ASSERT_TRUE(archive.entries[1].chunks[0].compressed);

  const auto encoded = fo4::archive::write_ba2_general(archive);
  const auto reread = fo4::archive::read_ba2_general(encoded);

  ASSERT_EQ(reread.version, 1u);
  ASSERT_TRUE(reread.has_string_table);
  ASSERT_EQ(reread.entries.size(), 3u);

  EXPECT_EQ(reread.entries[0].name_hash, 0x11111111u);
  EXPECT_EQ(reread.entries[0].extension_hash, 0x22222222u);
  EXPECT_EQ(reread.entries[0].directory_hash, 0x33333333u);
  EXPECT_EQ(reread.entries[0].unknown, 0x7Fu);
  EXPECT_EQ(reread.entries[0].path, "Meshes\\Weapons\\One.nif");
  EXPECT_EQ(fo4::archive::extract_ba2_general_entry(reread.entries[0]), first);

  EXPECT_TRUE(reread.entries[1].chunks[0].compressed);
  EXPECT_EQ(fo4::archive::extract_ba2_general_entry(reread.entries[1]), second);

  auto combined = third_a;
  combined.insert(combined.end(), third_b.begin(), third_b.end());
  EXPECT_EQ(reread.entries[2].chunks.size(), 2u);
  EXPECT_EQ(fo4::archive::extract_ba2_general_entry(reread.entries[2]), combined);

  const auto* found = fo4::archive::find_ba2_general_entry(
      reread, "meshes/weapons/ONE.NIF");
  ASSERT_NE(found, nullptr);
  EXPECT_EQ(found->name_hash, 0x11111111u);
}

TEST(Ba2General, StoredChunkSizeMismatchIsRejectedOnExtraction) {
  fo4::archive::Ba2GeneralEntry entry;
  entry.path = "bad.bin";
  entry.chunks.push_back({bytes("three"), 99u, false});
  EXPECT_THROW(fo4::archive::extract_ba2_general_entry(entry), fo4::archive::Ba2Error);
}

TEST(Ba2General, ArchiveWithoutStringTablePreservesHashesAndLeavesPathsUnknown) {
  fo4::archive::Ba2GeneralArchive archive;
  archive.has_string_table = false;
  archive.entries = {
      {1u, 2u, 3u, 4u, "not-serialized.txt",
       {fo4::archive::make_stored_ba2_chunk(bytes("payload"))}}};

  const auto reread = fo4::archive::read_ba2_general(
      fo4::archive::write_ba2_general(archive));
  ASSERT_EQ(reread.entries.size(), 1u);
  EXPECT_FALSE(reread.has_string_table);
  EXPECT_TRUE(reread.entries[0].path.empty());
  EXPECT_EQ(reread.entries[0].name_hash, 1u);
  EXPECT_EQ(reread.entries[0].extension_hash, 2u);
  EXPECT_EQ(reread.entries[0].directory_hash, 3u);
  EXPECT_EQ(reread.entries[0].unknown, 4u);
  EXPECT_EQ(fo4::archive::extract_ba2_general_entry(reread.entries[0]), bytes("payload"));
}

TEST(Ba2General, RoundTripsNextGenVersions7And8) {
  const std::string payload(2048, 'B');
  for (const std::uint32_t version : {7u, 8u}) {
    fo4::archive::Ba2GeneralArchive archive;
    archive.version = version;
    archive.entries = {
        {0x11111111u, 0x22222222u, 0x33333333u, 0x7Fu,
         "Meshes\\Weapons\\NextGen.nif",
         {fo4::archive::make_compressed_ba2_chunk(bytes(payload))}},
    };

    const auto reread = fo4::archive::read_ba2_general(
        fo4::archive::write_ba2_general(archive));
    EXPECT_EQ(reread.version, version);
    ASSERT_EQ(reread.entries.size(), 1u);
    EXPECT_EQ(reread.entries[0].path, "Meshes\\Weapons\\NextGen.nif");
    ASSERT_TRUE(reread.entries[0].chunks[0].compressed);
    EXPECT_EQ(reread.entries[0].chunks[0].decompressed_size, 2048u);
    EXPECT_EQ(fo4::archive::extract_ba2_general_entry(reread.entries[0]), bytes(payload));
  }
}

class Ba2GeneralUnprovenVersion : public testing::TestWithParam<std::uint32_t> {};

TEST_P(Ba2GeneralUnprovenVersion, RejectsOnReadAndWrite) {
  auto unproven = header(GetParam(), 0x4C524E47u, 0u, 0u);
  EXPECT_THROW(fo4::archive::read_ba2_general(unproven.bytes), fo4::archive::Ba2Error);

  fo4::archive::Ba2GeneralArchive archive;
  archive.version = GetParam();
  EXPECT_THROW(fo4::archive::write_ba2_general(archive), fo4::archive::Ba2Error);
}

INSTANTIATE_TEST_SUITE_P(UnprovenVersions, Ba2GeneralUnprovenVersion,
                         testing::Values(0u, 2u, 3u, 9u, 0xFFFFFFFFu));

TEST(Ba2General, RejectsDx10TagInGeneralReader) {
  auto dx10 = header(1u, 0x30315844u, 0u, 0u);
  EXPECT_THROW(fo4::archive::read_ba2_general(dx10.bytes), fo4::archive::Ba2Error);
}

TEST(Ba2General, RejectsBadChunkSentinelBeforeReadingPayload) {
  constexpr std::uint64_t data_offset = 24u + 16u + 20u;
  constexpr std::uint64_t strings_offset = data_offset + 3u;
  auto out = header(1u, 0x4C524E47u, 1u, strings_offset);

  out.u32(0x10u);
  out.u32(0x20u);
  out.u32(0x30u);
  out.u8(0);
  out.u8(1);
  out.u16(0x10u);
  u64(out, data_offset);
  out.u32(0u);
  out.u32(3u);
  out.u32(0xDEADBEEFu);
  out.raw("abc");
  out.u16(5u);
  out.raw("a.bin");

  EXPECT_THROW(fo4::archive::read_ba2_general(out.bytes), fo4::archive::Ba2Error);
}

TEST(Ba2General, RejectsChunkRangesOutsideArchive) {
  constexpr std::uint64_t data_offset = 0x1000u;
  auto out = header(1u, 0x4C524E47u, 1u, 0u);

  out.u32(1u);
  out.u32(2u);
  out.u32(3u);
  out.u8(0);
  out.u8(1);
  out.u16(0x10u);
  u64(out, data_offset);
  out.u32(0u);
  out.u32(4u);
  out.u32(0xBAADF00Du);

  EXPECT_THROW(fo4::archive::read_ba2_general(out.bytes), fo4::archive::Ba2Error);
}

namespace {

using fo4::archive::Ba2GeneralArchive;
using fo4::archive::Ba2GeneralEntry;
using fo4::archive::Ba2Reader;

std::vector<std::byte> bytes_of(std::string_view text) {
  std::vector<std::byte> out;
  for (const char ch : text) out.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  return out;
}

std::string text_of(const std::vector<std::byte>& bytes) {
  return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

Ba2GeneralEntry general_entry(std::string path, std::string_view payload) {
  Ba2GeneralEntry entry;
  entry.path = std::move(path);
  entry.chunks.push_back(fo4::archive::make_stored_ba2_chunk(bytes_of(payload)));
  return entry;
}

std::string long_name(std::string_view tail) {
  return "Meshes\\" + std::string(290, 'a') + std::string(tail);
}

using fo4::test::TempDir;

}  // namespace

TEST(Ba2LongNames, DistinctLongNamesKeepSeparateEntries) {
  const TempDir dir;
  const auto path = dir.path / "Long.ba2";
  Ba2GeneralArchive archive;
  archive.has_string_table = true;
  archive.entries = {
      general_entry(long_name("_one.nif"), "one"),
      general_entry(long_name("_two.nif"), "two"),
      general_entry("Meshes\\Normal.nif", "normal"),
  };
  fo4::archive::write_ba2_general_file(archive, path);

  const auto reader = Ba2Reader::open(path);
  ASSERT_EQ(reader.entries().size(), 3u);
  EXPECT_EQ(reader.find(long_name("_one.nif")), std::optional<std::size_t>{0});
  EXPECT_EQ(reader.find(long_name("_two.nif")), std::optional<std::size_t>{1});
  EXPECT_EQ(reader.find("meshes/normal.NIF"), std::optional<std::size_t>{2});
  EXPECT_EQ(text_of(reader.extract(1)), "two");
}

TEST(Ba2LongNames, TextureLookupKeepsDistinctLongNames) {
  fo4::archive::Ba2TextureArchive archive;
  for (const auto& name : {long_name("_one.dds"), long_name("_two.dds")}) {
    fo4::archive::Ba2TextureEntry entry;
    entry.path = name;
    archive.entries.push_back(entry);
  }
  EXPECT_EQ(fo4::archive::find_ba2_texture_entry(archive, long_name("_two.dds")),
            &archive.entries[1]);
}

namespace {

using ba2_fixture::Ba2ReaderTest;
using ba2_fixture::general;
using fo4::archive::Ba2TextureArchive;
using fo4::archive::Ba2TextureEntry;

constexpr std::uint32_t k_magic = 0x58445442u;
constexpr std::uint32_t k_gnrl = 0x4C524E47u;

std::vector<std::byte> header_bytes(std::uint32_t magic, std::uint32_t tag) {
  fo4::test::ByteWriter out;
  out.u32(magic);
  out.u32(1);
  out.u32(tag);
  return out.bytes;
}

TEST_F(Ba2ReaderTest, OpenBa2ReadsGeneralArchive) {
  const auto path = write_general("open.ba2", {general("meshes/a.nif", "payload")});
  const auto archive = fo4::archive::open_ba2(path);
  ASSERT_TRUE(std::holds_alternative<fo4::archive::Ba2GeneralArchive>(archive));
  EXPECT_EQ(std::get<fo4::archive::Ba2GeneralArchive>(archive).entries.size(), 1u);
}

TEST_F(Ba2ReaderTest, OpenBa2RejectsNonBa2Extension) {
  const auto path = write_file(data() / "open.bsa", header_bytes(k_magic, k_gnrl));
  try {
    fo4::archive::open_ba2(path);
    FAIL() << "expected std::invalid_argument";
  } catch (const std::invalid_argument& error) {
    EXPECT_NE(std::string(error.what()).find(".ba2 files only"), std::string::npos);
  }
}

TEST_F(Ba2ReaderTest, OpenBa2AcceptsUppercaseBa2Extension) {
  const auto path = write_general("open.BA2", {general("meshes/a.nif", "payload")});
  const auto archive = fo4::archive::open_ba2(path);
  ASSERT_TRUE(std::holds_alternative<fo4::archive::Ba2GeneralArchive>(archive));
}

TEST_F(Ba2ReaderTest, OpenBa2RejectsMissingFile) {
  EXPECT_THROW(fo4::archive::open_ba2(data() / "missing.ba2"), std::invalid_argument);
}

TEST_F(Ba2ReaderTest, OpenBa2RejectsTruncatedHeader) {
  auto bytes = header_bytes(k_magic, k_gnrl);
  bytes.resize(6);
  EXPECT_THROW(fo4::archive::open_ba2(write_file(data() / "short.ba2", bytes)), std::invalid_argument);
}

TEST_F(Ba2ReaderTest, OpenBa2RejectsBadMagic) {
  const auto path = write_file(data() / "magic.ba2", header_bytes(0x12345678u, k_gnrl));
  EXPECT_THROW(fo4::archive::open_ba2(path), std::invalid_argument);
}

TEST_F(Ba2ReaderTest, OpenBa2RejectsUnsupportedContentTag) {
  const auto path = write_file(data() / "tag.ba2", header_bytes(k_magic, 0x30303030u));
  try {
    fo4::archive::open_ba2(path);
    FAIL() << "expected std::invalid_argument";
  } catch (const std::invalid_argument& error) {
    const std::string message(error.what());
    EXPECT_NE(message.find("unsupported BA2 content format 0x"), std::string::npos);
    EXPECT_NE(message.find("0x30303030"), std::string::npos);
  }
}

TEST_F(Ba2ReaderTest, OpenBa2RejectsEntriesWithoutStringTable) {
  const auto path = write_general("nameless.ba2", {general("meshes/a.nif", "payload")}, false);
  try {
    fo4::archive::open_ba2(path);
    FAIL() << "expected std::invalid_argument";
  } catch (const std::invalid_argument& error) {
    EXPECT_NE(std::string(error.what()).find("no string table"), std::string::npos);
  }
}

TEST_F(Ba2ReaderTest, OpenBa2ReadsTextureArchive) {
  Ba2TextureArchive archive;
  Ba2TextureEntry entry;
  entry.path = "Textures\\Rock_d.dds";
  entry.texture = {4, 8, 1, 71, 0, 8};
  entry.chunks.push_back(fo4::archive::make_stored_ba2_texture_chunk(std::vector<std::byte>(16, std::byte{0x5A})));
  archive.entries.push_back(entry);
  const auto path = data() / "textures.ba2";
  fo4::archive::write_ba2_texture_file(archive, path);

  const auto opened = fo4::archive::open_ba2(path);
  ASSERT_TRUE(std::holds_alternative<fo4::archive::Ba2TextureArchive>(opened));
  EXPECT_EQ(std::get<fo4::archive::Ba2TextureArchive>(opened).entries.size(), 1u);
}

TEST_F(Ba2ReaderTest, OpenBa2RejectsDx10EntriesWithoutStringTable) {
  Ba2TextureArchive archive;
  archive.has_string_table = false;
  Ba2TextureEntry entry;
  entry.name_hash = 0x11111111u;
  entry.extension_hash = 0x00736464u;
  entry.directory_hash = 0x22222222u;
  entry.texture = {4, 8, 1, 71, 0, 8};
  entry.chunks.push_back(fo4::archive::make_stored_ba2_texture_chunk(std::vector<std::byte>(16, std::byte{0x5A})));
  archive.entries.push_back(entry);
  const auto path = data() / "nameless-textures.ba2";
  fo4::archive::write_ba2_texture_file(archive, path);
  try {
    fo4::archive::open_ba2(path);
    FAIL() << "expected std::invalid_argument";
  } catch (const std::invalid_argument& error) {
    EXPECT_NE(std::string(error.what()).find("no string table"), std::string::npos);
  }
}

}

}  // namespace test_ba2_suite

namespace test_load_order_report_suite {

namespace {

using fo4::nif::HealthPluginInput;
using fo4::nif::HealthRow;
using fo4::nif::HealthSeverity;

fo4::archive::AssetResolver open_dir(const fo4::test::TempDataDir& dir) {
  const std::vector<std::filesystem::path> roots{dir.path()};
  const std::vector<std::filesystem::path> no_archives{};
  return fo4::archive::AssetResolver::open_roots(roots, no_archives);
}

const HealthRow* find_row(const fo4::nif::LoadOrderHealthReport& report, const std::string& code,
                          const std::string& plugin) {
  for (const auto& row : report.rows) {
    if (row.code == code && row.plugin == plugin) return &row;
  }
  return nullptr;
}

std::vector<std::byte> dds_bytes(bool with_payload) {
  const auto format = fo4::texture::lookup_format(71);
  const auto header = fo4::texture::build_dds_header(fo4::texture::DdsInfo{4, 4, 1, false, 1, 1, 148, *format});
  std::vector<std::byte> out;
  for (const auto byte : header) out.push_back(static_cast<std::byte>(byte));
  if (with_payload) out.resize(out.size() + 8);
  return out;
}

// Invariant: fails when a master that is absent or loads after its dependent was not reported, or was sorted below warnings.
TEST(LoadOrderReport, FlagsMissingMastersAndMastersAfterTheirDependents) {
  fo4::test::TempDataDir dir;
  dir.write("placeholder.txt", {std::byte{0}}, 0);
  const auto resolver = open_dir(dir);
  const std::vector<HealthPluginInput> plugins{
      {"Fallout4.esm", false, {}, {}},
      {"Early.esp", false, {"Late.esp", "Gone.esp", "Fallout4.esm"}, {"Meshes/absent.nif"}},
      {"Late.esp", false, {"Fallout4.esm"}, {}},
  };
  const auto report = fo4::nif::build_load_order_report(plugins, resolver);

  const auto* missing = find_row(report, "MISSING_MASTER", "Early.esp");
  ASSERT_NE(missing, nullptr);
  EXPECT_EQ(missing->severity, HealthSeverity::error);
  EXPECT_EQ(missing->examples, std::vector<std::string>{"Gone.esp"});
  const auto* late = find_row(report, "MASTER_AFTER_DEPENDENT", "Early.esp");
  ASSERT_NE(late, nullptr);
  EXPECT_EQ(late->count, 1u);
  EXPECT_EQ(find_row(report, "MISSING_MASTER", "Late.esp"), nullptr);
  EXPECT_EQ(find_row(report, "MASTER_AFTER_DEPENDENT", "Late.esp"), nullptr);
  ASSERT_NE(find_row(report, "ASSET_MISSING", "Early.esp"), nullptr);
  EXPECT_EQ(report.errors, 2u);
  EXPECT_EQ(report.warnings, 1u);
  EXPECT_EQ(report.rows.back().severity, HealthSeverity::warning);
}

// Invariant: fails when the meter counted light plugins as full, or the archive limit claimed a default value.
TEST(LoadOrderReport, CountsPluginKindsAndAppliesConfiguredLimits) {
  fo4::test::TempDataDir dir;
  dir.write("placeholder.txt", {std::byte{0}}, 0);
  const auto resolver = open_dir(dir);
  const std::vector<HealthPluginInput> plugins{
      {"A.esp", false, {}, {}}, {"B.esp", false, {}, {}}, {"C.esp", false, {}, {}}, {"L.esl", true, {}, {}}};

  const auto defaults = fo4::nif::build_load_order_report(plugins, resolver);
  EXPECT_EQ(defaults.counts.full_plugins, 3u);
  EXPECT_EQ(defaults.counts.light_plugins, 1u);
  EXPECT_EQ(defaults.limits.full_plugins, 254u);
  EXPECT_EQ(defaults.limits.light_plugins, 4096u);
  EXPECT_EQ(defaults.limits.ba2_archives, 0u);
  EXPECT_TRUE(defaults.rows.empty());

  fo4::nif::HealthOptions tight;
  tight.limits.full_plugins = 2;
  tight.limits.light_plugins = 1;
  const auto report = fo4::nif::build_load_order_report(plugins, resolver, tight);
  const auto* full = find_row(report, "LIMIT_FULL_PLUGINS", "");
  ASSERT_NE(full, nullptr);
  EXPECT_EQ(full->severity, HealthSeverity::error);
  const auto* light = find_row(report, "LIMIT_LIGHT_PLUGINS", "");
  ASSERT_NE(light, nullptr);
  EXPECT_EQ(light->severity, HealthSeverity::warning);
}

// Invariant: fails when a broken model or truncated texture was summarized as healthy, or a healthy texture was flagged.
TEST(LoadOrderReport, SummarizesBadNifAndDdsPerPlugin) {
  fo4::test::TempDataDir dir;
  dir.write("meshes/bad.nif", {std::byte{1}, std::byte{2}, std::byte{3}}, 0);
  dir.write("textures/good.dds", dds_bytes(true), 0);
  dir.write("textures/short.dds", dds_bytes(false), 0);
  const auto resolver = open_dir(dir);
  const std::vector<HealthPluginInput> plugins{
      {"Art.esp", false, {}, {"Meshes/bad.nif", "Textures/good.dds", "Textures/short.dds"}}};

  const auto report = fo4::nif::build_load_order_report(plugins, resolver);
  const auto* nif = find_row(report, "NIF_LINT_FAILED", "Art.esp");
  ASSERT_NE(nif, nullptr);
  EXPECT_EQ(nif->count, 1u);
  const auto* dds = find_row(report, "DDS_PROBLEM", "Art.esp");
  ASSERT_NE(dds, nullptr);
  EXPECT_EQ(dds->count, 1u);
  EXPECT_NE(dds->examples.front().find("short.dds"), std::string::npos);
  EXPECT_EQ(find_row(report, "ASSET_MISSING", "Art.esp"), nullptr);

  fo4::nif::HealthOptions hooked;
  hooked.dds_probe = [](std::string_view, std::span<const std::byte>) { return std::string("hook says no"); };
  const auto hooked_report = fo4::nif::build_load_order_report(plugins, resolver, hooked);
  EXPECT_EQ(find_row(hooked_report, "DDS_PROBLEM", "Art.esp")->count, 2u);
}

// Invariant: fails when with no data roots every asset was reported missing instead of the checks being skipped.
TEST(LoadOrderReport, SkipsAssetChecksWithoutDataRoots) {
  const std::vector<std::filesystem::path> none{};
  const auto resolver = fo4::archive::AssetResolver::open_roots(none, none);
  const std::vector<HealthPluginInput> plugins{{"A.esp", false, {}, {"Meshes/a.nif"}}};
  const auto report = fo4::nif::build_load_order_report(plugins, resolver);
  EXPECT_NE(find_row(report, "NO_DATA_ROOTS", ""), nullptr);
  EXPECT_EQ(find_row(report, "ASSET_MISSING", "A.esp"), nullptr);
}

// Invariant: fails when the per-plugin NIF or DDS cap stopped counting skipped files, an unusable path was reported missing, or a texture two plugins share was probed twice.
TEST(LoadOrderReport, CapsLintPerPluginReportsUnusablePathsAndProbesSharedAssetsOnce) {
  fo4::test::TempDataDir dir;
  dir.write("meshes/a.nif", {std::byte{1}, std::byte{2}, std::byte{3}}, 0);
  dir.write("meshes/b.nif", {std::byte{1}, std::byte{2}, std::byte{3}}, 0);
  dir.write("textures/a.dds", dds_bytes(true), 0);
  dir.write("textures/b.dds", dds_bytes(true), 0);
  const auto resolver = open_dir(dir);
  const std::vector<HealthPluginInput> plugins{
      {"First.esp", false, {}, {"Meshes/a.nif", "Meshes/b.nif", "Textures/a.dds", "Textures/b.dds", "..\\evil.nif"}},
      {"Second.esp", false, {}, {"Textures/a.dds"}}};

  std::size_t probes = 0;
  fo4::nif::HealthOptions options;
  options.max_nifs_per_plugin = 1;
  options.max_dds_per_plugin = 1;
  options.dds_probe = [&probes](std::string_view, std::span<const std::byte>) {
    ++probes;
    return std::string("hook says no");
  };
  const auto report = fo4::nif::build_load_order_report(plugins, resolver, options);

  const auto* nif = find_row(report, "NIF_LINT_FAILED", "First.esp");
  ASSERT_NE(nif, nullptr);
  EXPECT_EQ(nif->count, 1u);
  const auto* nif_skipped = find_row(report, "NIF_LINT_SKIPPED", "First.esp");
  ASSERT_NE(nif_skipped, nullptr);
  EXPECT_EQ(nif_skipped->severity, HealthSeverity::info);
  EXPECT_EQ(nif_skipped->count, 1u);
  const auto* dds_skipped = find_row(report, "DDS_SKIPPED", "First.esp");
  ASSERT_NE(dds_skipped, nullptr);
  EXPECT_EQ(dds_skipped->count, 1u);
  const auto* unusable = find_row(report, "ASSET_PATH_UNUSABLE", "First.esp");
  ASSERT_NE(unusable, nullptr);
  EXPECT_EQ(unusable->examples, std::vector<std::string>{"..\\evil.nif"});
  EXPECT_EQ(find_row(report, "ASSET_MISSING", "First.esp"), nullptr);

  const auto* first_dds = find_row(report, "DDS_PROBLEM", "First.esp");
  ASSERT_NE(first_dds, nullptr);
  EXPECT_EQ(first_dds->count, 1u);
  const auto* second_dds = find_row(report, "DDS_PROBLEM", "Second.esp");
  ASSERT_NE(second_dds, nullptr);
  EXPECT_EQ(second_dds->count, 1u);
  EXPECT_EQ(probes, 1u);
}

// Invariant: fails when a texture or material named only inside a model or material went unchecked, or a limit of 0 still skipped files.
TEST(LoadOrderReport, ChecksTexturesAndMaterialsNamedInsideModelsAndMaterials) {
  fo4::test::TempDataDir dir;
  fo4::nif::ImportOptions import;
  import.material = "Materials\\Rock.bgsm";
  import.tex_diffuse = "textures\\rock_d.dds";
  dir.write("meshes/rock.nif", fo4::nif::import_obj("o quad\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n", import), 0);
  auto material = fo4::material::read_material_file(fo4::test::material_bgsm({.version = 2}));
  std::vector<std::string> slots;
  for (const auto& field : material.fields) {
    if (std::holds_alternative<std::string>(field.value) && field.name.ends_with("Texture")) slots.push_back(field.name);
  }
  for (const auto& slot : slots) ASSERT_TRUE(fo4::material::set_text(material, slot, ""));
  ASSERT_TRUE(fo4::material::set_text(material, "DiffuseTexture", "Textures\\rock_short.dds"));
  ASSERT_TRUE(fo4::material::set_text(material, "NormalTexture", "textures\\gone_n.dds"));
  dir.write("materials/rock.bgsm", fo4::material::write_material_file(material), 0);
  dir.write("materials/bad.bgsm", {std::byte{1}, std::byte{2}}, 0);
  dir.write("textures/rock_short.dds", dds_bytes(false), 0);
  const auto resolver = open_dir(dir);
  const std::vector<HealthPluginInput> plugins{{"Rock.esp", false, {}, {"Meshes/rock.nif", "Materials/bad.bgsm"}}};

  fo4::nif::HealthOptions every;
  every.max_nifs_per_plugin = 0;
  every.max_dds_per_plugin = 0;
  const auto report = fo4::nif::build_load_order_report(plugins, resolver, every);

  const auto* nested = find_row(report, "NESTED_ASSET_MISSING", "Rock.esp");
  ASSERT_NE(nested, nullptr);
  EXPECT_EQ(nested->severity, HealthSeverity::warning);
  EXPECT_EQ(nested->count, 2u);
  const auto mentions = [&](std::string_view text) {
    return std::any_of(nested->examples.begin(), nested->examples.end(),
                       [&](const std::string& example) { return example.find(text) != std::string::npos; });
  };
  EXPECT_TRUE(mentions("rock_d.dds"));
  EXPECT_TRUE(mentions("gone_n.dds"));
  const auto* dds = find_row(report, "DDS_PROBLEM", "Rock.esp");
  ASSERT_NE(dds, nullptr);
  EXPECT_NE(dds->examples.front().find("rock_short.dds"), std::string::npos);
  const auto* bad = find_row(report, "MATERIAL_PROBLEM", "Rock.esp");
  ASSERT_NE(bad, nullptr);
  EXPECT_NE(bad->examples.front().find("bad.bgsm"), std::string::npos);
  EXPECT_EQ(find_row(report, "NIF_LINT_SKIPPED", "Rock.esp"), nullptr);
  EXPECT_EQ(find_row(report, "DDS_SKIPPED", "Rock.esp"), nullptr);
  EXPECT_EQ(find_row(report, "ASSET_MISSING", "Rock.esp"), nullptr);
}

}  // namespace

// Invariant: fails when the report stops telling its caller how far it got, or ends without reporting every plugin done.
TEST(LoadOrderReport, ReportsProgressBeforeEachPluginAndAtTheEnd) {
  fo4::test::TempDataDir dir;
  dir.write("placeholder.txt", {std::byte{0}}, 0);
  const auto resolver = open_dir(dir);
  const std::vector<HealthPluginInput> plugins{{"Fallout4.esm", false, {}, {}}, {"Mod.esp", false, {"Fallout4.esm"}, {}}};
  std::vector<std::pair<std::size_t, std::size_t>> seen;
  fo4::nif::HealthOptions options;
  options.progress = [&](std::size_t done, std::size_t total) { seen.emplace_back(done, total); };
  fo4::nif::build_load_order_report(plugins, resolver, options);
  const std::vector<std::pair<std::size_t, std::size_t>> expected{{0, 2}, {1, 2}, {2, 2}};
  EXPECT_EQ(seen, expected);
}

}  // namespace test_load_order_report_suite
