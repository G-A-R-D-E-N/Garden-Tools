#include "core_real_common.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/binary/cursor.hpp"
#include "real_data_build.hpp"
#include "real_data_plugins.hpp"
#include "real_data.hpp"
#include "official_masters.hpp"
#include <cctype>
#include <cmath>
#include "hedr_count.hpp"
#include "plugin_bytes.hpp"
#include "real_sample_plugin.hpp"
#include "temp_data_dir.hpp"
#include <iostream>
#include "fo4/loadorder/load_order_files.hpp"
namespace sec_test_header_versions_real {
namespace {
using fo4::test::kOfficialMasters;
std::vector<std::byte> file_bytes(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  std::vector<std::byte> out(static_cast<std::size_t>(in.tellg()));
  in.seekg(0);
  in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
  return out;
}
std::string property_key(const std::string& name) {
  std::string key;
  for (const char ch : name) {
    key += std::isalnum(static_cast<unsigned char>(ch)) ? ch : '_';
  }
  return key;
}
}  // namespace
TEST(HeaderVersionsReal, ReadsEveryOfficialMasterAndEslHeaderAndRewritesItIdentically) {
  const auto* data_dir = ::fo4::test::fo4_data_dir_cstr();
  if (data_dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  const std::filesystem::path dir{data_dir};
  record_game_build(detect_game_build(dir));
  for (const auto* master : kOfficialMasters) {
    if (!std::filesystem::exists(dir / master)) {
      GTEST_SKIP() << "missing official master: " << (dir / master);
    }
  }
  for (const auto& name : installed_master_and_cc_plugins(dir)) {
    SCOPED_TRACE(name);
    const auto path = dir / name;
    auto plugin = fo4::read_plugin_file(path);
    EXPECT_EQ(plugin.tes4.header.signature, fo4::sig_tes4);
    EXPECT_TRUE(std::isfinite(plugin.header.version));
    const auto key = property_key(name);
    RecordProperty(key + "_form_version", std::to_string(plugin.tes4.header.form_version));
    RecordProperty(key + "_hedr_version_x100",
                   std::to_string(std::lround(plugin.header.version * 100.0f)));
    RecordProperty(key + "_flags", std::to_string(plugin.header.tes4_flags.value()));
    RecordProperty(key + "_next_object_id", std::to_string(plugin.header.next_form_id));
    const auto original = file_bytes(path);
    const auto bytes = fo4::write_plugin(plugin);
    ASSERT_EQ(bytes.size(), original.size());
    EXPECT_EQ(std::memcmp(bytes.data(), original.data(), bytes.size()), 0);
  }
}
}  // namespace sec_test_header_versions_real
namespace sec_test_hedr_count_real {
// Detects: explicit repair must write the recursive count and leave all other bytes unchanged on official masters.
TEST(HedrCountReal, ExplicitRepairWritesTheRebuiltCountAndCleanSavesStayByteExact) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) {
    GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  }
  record_game_build(detect_game_build(dir));
  const std::map<std::string, std::int64_t> expectedExcess{
      {"Fallout4.esm", 80196},      {"DLCCoast.esm", 0},          {"DLCNukaWorld.esm", 0},
      {"DLCRobot.esm", 0},          {"DLCworkshop01.esm", 0},     {"DLCworkshop02.esm", 0},
      {"DLCworkshop03.esm", 0}};
  int files = 0;
  for (const auto& [name, excess] : expectedExcess) {
    const auto path = std::filesystem::path{dir} / name;
    if (!std::filesystem::exists(path)) continue;
    ++files;
    auto plugin = fo4::read_plugin_file(path);
    const auto original = fo4::plugin_original_bytes(plugin);
    const std::vector<std::byte> originalBytes(original.begin(), original.end());
    EXPECT_EQ(static_cast<std::int64_t>(fo4::test::stored_hedr_count(originalBytes)) -
                  static_cast<std::int64_t>(fo4::test::rebuilt_hedr_count(plugin)),
              excess)
        << name;
    EXPECT_EQ(fo4::write_plugin(plugin), originalBytes) << name << ": clean write changed";
    fo4::repair_hedr_record_count(plugin);
    const auto written = fo4::write_plugin(plugin);
    EXPECT_EQ(fo4::test::stored_hedr_count(written), fo4::test::rebuilt_hedr_count(plugin)) << name;
    EXPECT_TRUE(fo4::test::hedr_count_only_difference(written, originalBytes, plugin)) << name;
  }
  if (files == 0) GTEST_SKIP() << "no official masters found under " << dir;
}
}  // namespace sec_test_hedr_count_real
namespace sec_test_text_export_real {
namespace {
class TextExportReal : public testing::TestWithParam<const char*> {};
constexpr std::array<const char*, 6> kDlcMasters{"DLCRobot.esm",       "DLCworkshop01.esm", "DLCCoast.esm",
                                                 "DLCworkshop02.esm", "DLCworkshop03.esm", "DLCNukaWorld.esm"};
static_assert(kDlcMasters.size() + 1 == fo4::test::kOfficialMasters.size());
std::filesystem::path installed_data_dir() {
  const auto* data_dir = ::fo4::test::fo4_data_dir_cstr();
  if (data_dir == nullptr) return {};
  record_game_build(detect_game_build(data_dir));
  return data_dir;
}
}  // namespace
TEST_P(TextExportReal, OfficialMasterRoundTripsToCanonicalBytes) {
  const auto dir = installed_data_dir();
  if (dir.empty()) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  const std::string name = GetParam();
  if (!std::filesystem::exists(dir / name)) GTEST_SKIP() << "missing official master: " << (dir / name);
  const auto plugin = fo4::read_plugin_file(dir / name);
  const auto expected = fo4::test::original_bytes(plugin);
  for (const bool schema_labels : {false, true}) {
    fo4::test::TempDataDir scratch;
    const auto rebuilt = fo4::write_plugin(fo4::import_plugin_text(
        fo4::export_plugin_text(plugin, scratch.path(), fo4::TextExportOptions{schema_labels})));
    EXPECT_TRUE(rebuilt == expected) << name << (schema_labels ? " with schema labels" : "") << " differs from the shipped file";
  }
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, TextExportReal, testing::ValuesIn(kDlcMasters));
TEST(TextExportSampleReal, FalloutMasterSampleKeepsCompressedRecordsByteIdentical) {
  const auto dir = installed_data_dir();
  if (dir.empty()) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  if (!std::filesystem::exists(dir / "Fallout4.esm")) GTEST_SKIP() << "missing official master: " << (dir / "Fallout4.esm");
  const auto master = fo4::read_plugin_file(dir / "Fallout4.esm");
  const auto sample = fo4::test::make_sample(
      master,
      [](const fo4::Record& record) {
        if (record.compressed) return true;
        return std::ranges::any_of(record.subrecords,
                                   [](const fo4::Subrecord& sub) { return sub.extended_size; });
      },
      50);
  const auto expected = fo4::write_plugin(fo4::test::canonical_plugin(sample));
  fo4::test::TempDataDir scratch;
  const auto rebuilt = fo4::write_plugin(
      fo4::import_plugin_text(fo4::export_plugin_text(sample, scratch.path())));
  EXPECT_TRUE(rebuilt == expected) << "Fallout4.esm sample";
  const auto out = fo4::read_plugin(rebuilt, master.path);
  const fo4::RecordIndex shipped{master};
  std::size_t compressed_total = 0;
  std::size_t identical = 0;
  for (const auto* record : fo4::collect_records(out)) {
    if (!record->compressed) continue;
    ++compressed_total;
    const auto* original = shipped.find(record->form_key);
    ASSERT_NE(original, nullptr) << record->form_key.to_string();
    if (fo4::test::record_original_bytes(out, *record) == fo4::test::record_original_bytes(master, *original)) {
      ++identical;
    }
  }
  ASSERT_GT(compressed_total, 0u);
  std::cout << "Fallout4.esm sample: " << identical << " of " << compressed_total
            << " compressed records byte-identical to the shipped bytes\n";
}
}  // namespace sec_test_text_export_real
namespace sec_test_load_order_real {
namespace {
namespace loadorder = fo4::loadorder;
const std::vector<std::string> k_official_table{
    "DLCRobot.esm",         "DLCworkshop01.esm",          "DLCCoast.esm",
    "DLCworkshop02.esm",    "DLCworkshop03.esm",          "DLCNukaWorld.esm",
    "DLCUltraHighResolution.esm", "DLCDummy10thAnniversary.esm"};
}  // namespace
TEST(LoadOrderReal, InstalledDataFollowsFallout4OfficialThenCccOrder) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) {
    GTEST_SKIP() << "set FO4_DATA_DIR to run the installed load order check";
  }
  const std::filesystem::path data{dir};
  const auto build = detect_game_build(data);
  record_game_build(build);
  const auto table = build.release == GameRelease::AE ? loadorder::OfficialTable::ae : loadorder::OfficialTable::og_ng;
  const auto official_count = table == loadorder::OfficialTable::ae ? k_official_table.size() : k_official_table.size() - 1;
  const auto ccc_path = data / ".." / "Fallout4.ccc";
  const auto ccc = std::filesystem::is_regular_file(ccc_path) ? loadorder::read_ccc(ccc_path) : std::vector<std::string>{};
  const auto order = loadorder::assemble_load_order(data, loadorder::PluginList{}, ccc, table);
  const bool has_missing_master = std::any_of(order.findings.begin(), order.findings.end(),
                                              [](const auto& finding) { return finding.code == "missing_master"; });
  if (!has_missing_master) {
    EXPECT_FALSE(order.failed);
  }
  std::vector<std::string> names;
  for (const auto& entry : order.entries) names.push_back(lowered_name(entry.name));
  const auto index_of = [&](const std::string& name) -> std::ptrdiff_t {
    const auto found = std::find(names.begin(), names.end(), lowered_name(name));
    return found == names.end() ? -1 : found - names.begin();
  };
  ASSERT_GE(index_of("Fallout4.esm"), 0);
  EXPECT_EQ(index_of("Fallout4.esm"), 0);
  std::ptrdiff_t last = index_of("Fallout4.esm");
  for (std::size_t i = 0; i < official_count; ++i) {
    const auto at = index_of(k_official_table[i]);
    if (at < 0) continue;
    EXPECT_GT(at, last) << k_official_table[i];
    last = at;
  }
  for (const auto& name : ccc) {
    const auto at = index_of(name);
    if (at < 0) continue;
    EXPECT_GT(at, last) << name;
    last = at;
  }
}
}  // namespace sec_test_load_order_real
namespace sec_test_hedr_count_real_ext {
namespace {
std::uint64_t recursive_hedr_count(const fo4::Plugin& plugin) {
  const auto records = fo4::collect_records(plugin);
  const auto non_tes4 = std::count_if(records.begin(), records.end(), [](const fo4::Record* r) {
    return r->header.signature != fo4::sig_tes4;
  });
  return static_cast<std::uint64_t>(non_tes4) + fo4::collect_groups(plugin).size();
}
std::uint32_t rebuilt_hedr_count(fo4::Plugin& plugin) {
  fo4::repair_hedr_record_count(plugin);
  const auto written = fo4::write_plugin(plugin);
  fo4::binary::Cursor cursor{written};
  cursor.read_signature();
  const auto payload_size = cursor.read_u32();
  cursor.seek(0);
  return fo4::read_plugin(cursor.read_bytes(fo4::k_record_header_size + payload_size),
                          plugin.path).header.record_count;
}
std::string lower_extension(const std::filesystem::path& path) {
  auto ext = path.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext;
}
std::vector<std::filesystem::path> official_hedr_samples(const std::filesystem::path& dir) {
  std::vector<std::filesystem::path> out;
  for (const char* name : fo4::test::kOfficialMasters) {
    const auto path = dir / name;
    if (std::filesystem::exists(path)) out.push_back(path);
  }
  std::vector<std::filesystem::path> light;
  for (const auto& entry : std::filesystem::directory_iterator{
           dir, std::filesystem::directory_options::skip_permission_denied}) {
    if (entry.is_regular_file() && lower_extension(entry.path()) == ".esl") {
      light.push_back(entry.path());
    }
  }
  std::sort(light.begin(), light.end());
  out.insert(out.end(), light.begin(), light.end());
  return out;
}
}  // namespace
TEST(HedrCount, OfficialMastersAndLightPluginsRebuildTheRecursiveCountWhenPresent) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) {
    GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  }
  record_game_build(detect_game_build(dir));
  const auto paths = official_hedr_samples(dir);
  if (paths.empty()) GTEST_SKIP() << "no official masters or .esl files under " << dir;
  for (const auto& path : paths) {
    SCOPED_TRACE(path.filename().string());
    auto plugin = fo4::read_plugin_file(path);
    const auto expected = recursive_hedr_count(plugin);
    RecordProperty(path.stem().string() + "_stored_count", std::to_string(plugin.header.record_count));
    RecordProperty(path.stem().string() + "_recursive_count", std::to_string(expected));
    EXPECT_EQ(rebuilt_hedr_count(plugin), expected);
  }
}
}  // namespace sec_test_hedr_count_real_ext
