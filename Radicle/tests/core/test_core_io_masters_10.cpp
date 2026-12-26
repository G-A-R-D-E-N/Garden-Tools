#include "core_test_common.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_loadorder.h"
#include "fo4/core/exe_settings.hpp"
#include "fo4/core/ini.hpp"
#include "fo4/plugin/maintenance.hpp"
#include "fo4/c_api_env.h"
#include "fo4/c_api_loose_plugins.h"
#include "fo4/core/error.hpp"
#include "temp_dir.hpp"
#include <bit>
#include <cstring>
#include <fstream>
#include <variant>
#include "temp_data_dir.hpp"
#include "real_data_build.hpp"
#include "real_data.hpp"
namespace sec_test_ini {
namespace {
using fo4::core::IniDocument;
struct IniDeleter {
  void operator()(radicle_ini* ini) const { radicle_ini_free(ini); }
};
using IniPtr = std::unique_ptr<radicle_ini, IniDeleter>;
class TempDir {
public:
  explicit TempDir(const std::string& suffix) {
    path_ = std::filesystem::temp_directory_path() / ("radicle_ini_test_" + suffix);
    std::filesystem::remove_all(path_);
    std::filesystem::create_directories(path_);
  }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path_, ec);
  }
  const std::filesystem::path& path() const { return path_; }
  void write_file(const std::string& name, const std::string& content) const {
    std::ofstream out(path_ / name, std::ios::binary);
    ASSERT_TRUE(out.is_open());
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    ASSERT_TRUE(out.good());
  }
private:
  std::filesystem::path path_;
};
}  // namespace
TEST(IniDocument, ParsesCaseInsensitiveSectionsCommentsBomAndTypedValues) {
  const std::string text =
      "\xEF\xBB\xBF"
      "; Fallout 4 base settings\r\n"
      "# Hash comment\n"
      "[General]\r\n"
      "sLanguage=en\r\n"
      "bAllowConsole = true\n"
      "uGridsToLoad = +5\n"
      "iNegative = -42\n"
      "fDefaultFOV = 85.5\n"
      "[Display]\n"
      "bFull Screen=0\n"
      "bBorderless=yes\n"
      "bVSync=off\n"
      "sBadInt=12abc\n"
      "sBadFloat=nan\n"
      "sBadBool=maybe\n";
  const IniDocument doc = IniDocument::parse(text);
  EXPECT_EQ(doc.section_count(), 2U);
  EXPECT_EQ(doc.entry_count(), 11U);
  EXPECT_TRUE(doc.has_section("general"));
  EXPECT_TRUE(doc.has("GENERAL", "slanguage"));
  EXPECT_EQ(doc.get_string("general", "SLANGUAGE"), "en");
  EXPECT_EQ(doc.get_string_or("General", "Missing", "fallback"), "fallback");
  EXPECT_EQ(doc.get_bool("general", "ballowconsole"), true);
  EXPECT_EQ(doc.get_int("general", "ugridstoload"), 5);
  EXPECT_EQ(doc.get_int("general", "inegative"), -42);
  ASSERT_TRUE(doc.get_float("general", "fdefaultfov").has_value());
  EXPECT_DOUBLE_EQ(*doc.get_float("general", "fdefaultfov"), 85.5);
  EXPECT_EQ(doc.get_bool("DISPLAY", "bfull screen"), false);
  EXPECT_EQ(doc.get_bool("display", "bborderless"), true);
  EXPECT_EQ(doc.get_bool("display", "bvsync"), false);
  EXPECT_FALSE(doc.get_int("Display", "sBadInt").has_value());
  EXPECT_FALSE(doc.get_float("Display", "sBadFloat").has_value());
  EXPECT_FALSE(doc.get_bool("Display", "sBadBool").has_value());
}
TEST(IniDocument, CascadesFallout4IniPrefsAndCustomOverrides) {
  TempDir dir("cascade");
  dir.write_file("Fallout4.ini",
                 "[General]\n"
                 "sLanguage=en\n"
                 "uGridsToLoad=5\n"
                 "[Archive]\n"
                 "bInvalidateOlderFiles=0\n");
  dir.write_file("Fallout4Prefs.ini",
                 "[Display]\n"
                 "iSize W=1920\n"
                 "iSize H=1080\n"
                 "[General]\n"
                 "uGridsToLoad=7\n");
  dir.write_file("Fallout4Custom.ini",
                 "[Archive]\n"
                 "bInvalidateOlderFiles=1\n"
                 "sResourceDataDirsFinal=\n");
  IniDocument doc;
  std::string error;
  ASSERT_TRUE(doc.load_fo4_cascade(dir.path(), error)) << error;
  EXPECT_EQ(doc.get_string("General", "sLanguage"), "en");
  EXPECT_EQ(doc.get_int("General", "uGridsToLoad"), 7);
  EXPECT_EQ(doc.get_int("Display", "iSize W"), 1920);
  EXPECT_EQ(doc.get_int("Display", "iSize H"), 1080);
  EXPECT_EQ(doc.get_bool("Archive", "bInvalidateOlderFiles"), true);
  EXPECT_EQ(doc.get_string("Archive", "sResourceDataDirsFinal"), "");
}
TEST(IniDocument, CascadeSkipsMissingCustomIni) {
  TempDir dir("missing_custom");
  dir.write_file("Fallout4.ini", "[General]\nsLanguage=fr\n");
  IniDocument doc;
  std::string error;
  ASSERT_TRUE(doc.load_fo4_cascade(dir.path(), error)) << error;
  EXPECT_EQ(doc.get_string("general", "slanguage"), "fr");
}
TEST(CApiIni, ParsesMergesAndReadsTypedValues) {
  const std::string base =
      "[General]\n"
      "sLanguage=en\n"
      "uGridsToLoad=5\n"
      "fScale=1.25\n"
      "bEnabled=1\n"
      "sInvalid=abc\n";
  const std::string custom =
      "[general]\n"
      "ugridstoload=9\n"
      "bEnabled=false\n";
  radicle_ini* raw = nullptr;
  ASSERT_EQ(radicle_ini_parse_text(base.data(), base.size(), &raw), RADICLE_STATUS_OK) << radicle_last_error();
  IniPtr ini(raw);
  ASSERT_EQ(radicle_ini_merge_text(ini.get(), custom.data(), custom.size()), RADICLE_STATUS_OK)
      << radicle_last_error();
  const char* lang = nullptr;
  ASSERT_EQ(radicle_ini_get_string(ini.get(), "GENERAL", "slanguage", &lang), RADICLE_STATUS_OK);
  EXPECT_STREQ(lang, "en");
  std::int64_t grids = 0;
  ASSERT_EQ(radicle_ini_get_int(ini.get(), "General", "uGridsToLoad", &grids), RADICLE_STATUS_OK);
  EXPECT_EQ(grids, 9);
  double scale = 0.0;
  ASSERT_EQ(radicle_ini_get_float(ini.get(), "General", "fScale", &scale), RADICLE_STATUS_OK);
  EXPECT_DOUBLE_EQ(scale, 1.25);
  std::int32_t enabled = 1;
  ASSERT_EQ(radicle_ini_get_bool(ini.get(), "General", "bEnabled", &enabled), RADICLE_STATUS_OK);
  EXPECT_EQ(enabled, 0);
  EXPECT_EQ(radicle_ini_get_string(ini.get(), "General", "NoSuchKey", &lang), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_ini_get_int(ini.get(), "General", "sInvalid", &grids), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_ini_get_float(ini.get(), "General", "sInvalid", &scale), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_ini_get_bool(ini.get(), "General", "sInvalid", &enabled), RADICLE_STATUS_PARSE_ERROR);
  std::size_t sections = 0;
  std::size_t entries = 0;
  ASSERT_EQ(radicle_ini_section_count(ini.get(), &sections), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_ini_entry_count(ini.get(), &entries), RADICLE_STATUS_OK);
  EXPECT_EQ(sections, 1U);
  EXPECT_EQ(entries, 5U);
}
TEST(CApiIni, LoadsFo4CascadeFromDirectory) {
  TempDir dir("c_api_cascade");
  dir.write_file("Fallout4.ini", "[Display]\niPresentInterval=1\n");
  dir.write_file("Fallout4Custom.ini", "[Display]\niPresentInterval=0\n");
  radicle_ini* raw = nullptr;
  const std::string dir_str = dir.path().string();
  ASSERT_EQ(radicle_ini_load_fo4_cascade(dir_str.c_str(), &raw), RADICLE_STATUS_OK) << radicle_last_error();
  IniPtr ini(raw);
  std::int32_t vsync = 1;
  ASSERT_EQ(radicle_ini_get_bool(ini.get(), "display", "ipresentinterval", &vsync), RADICLE_STATUS_OK);
  EXPECT_EQ(vsync, 0);
}
}  // namespace sec_test_ini
namespace sec_test_exe_settings {
namespace {
using fo4::core::ExeSettings;
using fo4::core::ExeSettingType;
constexpr std::uint64_t kBase = 0x140000000ULL;
constexpr std::size_t kRaw = 0x200;
constexpr std::uint32_t kRva = 0x1000;

struct FakeExe {
  std::vector<std::byte> bytes = std::vector<std::byte>(kRaw + 0x800);
  std::uint32_t next_text = 0x200;
  std::uint32_t next_object = 0x500;

  template <class T>
  void put(std::size_t offset, T value) {
    std::memcpy(bytes.data() + offset, &value, sizeof(T));
  }
  std::uint64_t text(const std::string& value) {
    const auto rva = next_text;
    std::memcpy(bytes.data() + kRaw + rva, value.c_str(), value.size() + 1);
    next_text += static_cast<std::uint32_t>(value.size() + 1);
    return kBase + kRva + rva;
  }
  std::uint64_t vtable(std::uint32_t at, const std::string& type_name) {
    std::memcpy(bytes.data() + kRaw + at + 16, type_name.c_str(), type_name.size() + 1);
    put<std::uint32_t>(kRaw + at + 0x80, 1);
    put<std::uint32_t>(kRaw + at + 0x80 + 12, kRva + at);
    put<std::uint32_t>(kRaw + at + 0x80 + 20, kRva + at + 0x80);
    put<std::uint64_t>(kRaw + at + 0xA0, kBase + kRva + at + 0x80);
    return kBase + kRva + at + 0xA8;
  }
  void object(std::uint64_t vtable_address, std::uint64_t value, const std::string& name) {
    put<std::uint64_t>(kRaw + next_object, vtable_address);
    put<std::uint64_t>(kRaw + next_object + 8, value);
    put<std::uint64_t>(kRaw + next_object + 16, text(name));
    next_object += 24;
  }
  FakeExe() {
    put<std::uint16_t>(0, 0x5a4d);
    put<std::uint32_t>(0x3c, 0x40);
    put<std::uint32_t>(0x40, 0x4550);
    put<std::uint16_t>(0x46, 1);
    put<std::uint16_t>(0x54, 0x70);
    put<std::uint16_t>(0x58, 0x20b);
    put<std::uint64_t>(0x58 + 24, kBase);
    put<std::uint32_t>(0xC8 + 8, 0x800);
    put<std::uint32_t>(0xC8 + 12, kRva);
    put<std::uint32_t>(0xC8 + 16, 0x800);
    put<std::uint32_t>(0xC8 + 20, kRaw);
    put<std::uint32_t>(0xC8 + 36, 0x40000040);
  }
};

std::vector<std::byte> sample_exe() {
  FakeExe exe;
  const auto game = exe.vtable(0, ".?AV?$SettingT@VGameSettingCollection@@@@");
  const auto other = exe.vtable(0x100 + 0x200, ".?AVSomethingElse@@");
  exe.object(game, std::bit_cast<std::uint32_t>(2.5F), "fMadeUpRange");
  exe.object(game, 0xFFFFFFF9ULL, "iMadeUpPenalty");
  exe.object(game, 1, "bMadeUpFlag");
  exe.object(game, exe.text("made up words"), "sMadeUpLabel:Section");
  exe.object(game, 3, "uMadeUpSame");
  exe.object(game, 3, "uMadeUpSame");
  exe.object(game, 4, "uMadeUpClash");
  exe.object(game, 5, "uMADEUPCLASH");
  exe.object(game, 4, "uMadeUpClash");
  exe.object(other, 9, "iMadeUpDecoy");
  return exe.bytes;
}

// Regression: wrong offsets, types or duplicate handling would hand the engine a wrong default.
TEST(ExeSettings, ReadsTypedDefaultsAndRefusesAmbiguousOrForeignObjects) {
  const auto settings = ExeSettings::parse(sample_exe());
  ASSERT_TRUE(settings);
  ASSERT_NE(settings->find("FMADEUPRANGE"), nullptr);
  EXPECT_EQ(settings->find("fMadeUpRange")->type, ExeSettingType::floating);
  EXPECT_EQ(settings->find("fMadeUpRange")->number, 2.5);
  ASSERT_NE(settings->find("iMadeUpPenalty"), nullptr);
  EXPECT_EQ(settings->find("iMadeUpPenalty")->number, -7.0);
  ASSERT_NE(settings->find("bMadeUpFlag"), nullptr);
  EXPECT_EQ(settings->find("bMadeUpFlag")->number, 1.0);
  ASSERT_NE(settings->find("sMadeUpLabel:Section"), nullptr);
  EXPECT_EQ(settings->find("sMadeUpLabel:Section")->text, "made up words");
  ASSERT_NE(settings->find("uMadeUpSame"), nullptr);
  EXPECT_EQ(settings->find("uMadeUpClash"), nullptr);
  EXPECT_EQ(settings->find("iMadeUpDecoy"), nullptr);
  EXPECT_EQ(settings->find("fMadeUpMissing"), nullptr);
}

// Regression: a damaged or foreign file must not be read past its end or yield values.
TEST(ExeSettings, RejectsFilesItCannotParse) {
  const auto whole = sample_exe();
  for (const std::size_t size : {std::size_t{0}, std::size_t{2}, std::size_t{0x50}, std::size_t{0xD0},
                                 kRaw, whole.size() - 1}) {
    EXPECT_FALSE(ExeSettings::parse(std::span(whole).first(size))) << size;
  }
  auto no_magic = whole;
  no_magic[0] = std::byte{0};
  EXPECT_FALSE(ExeSettings::parse(no_magic));
}

// Regression: the C ABI must report absence as NOT_FOUND and never leave a stale handle.
TEST(CApiExeSettings, LoadsAFileAndReportsMissingNames) {
  const fo4::test::TempDir dir("c_api_exe_settings");
  const auto exe = sample_exe();
  std::ofstream(dir.path / "game.exe", std::ios::binary)
      .write(reinterpret_cast<const char*>(exe.data()), static_cast<std::streamsize>(exe.size()));
  std::ofstream(dir.path / "text.exe", std::ios::binary) << "not an executable";
  radicle_exe_settings* handle = nullptr;
  EXPECT_EQ(radicle_exe_settings_load((dir.path / "text.exe").string().c_str(), &handle),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(handle, nullptr);
  ASSERT_EQ(radicle_exe_settings_load((dir.path / "game.exe").string().c_str(), &handle),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  radicle_exe_setting_type type{};
  double number = 0;
  const char* text = nullptr;
  ASSERT_EQ(radicle_exe_settings_get(handle, "iMadeUpPenalty", &type, &number, &text), RADICLE_STATUS_OK);
  EXPECT_EQ(type, RADICLE_EXE_SETTING_INT);
  EXPECT_EQ(number, -7.0);
  EXPECT_STREQ(text, "");
  EXPECT_EQ(radicle_exe_settings_get(handle, "fMadeUpMissing", &type, &number, &text),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_exe_settings_get(handle, nullptr, &type, &number, &text),
            RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_exe_settings_free(handle);
}
}  // namespace
}  // namespace sec_test_exe_settings
namespace sec_test_loose_plugins {
namespace {
using fo4::LoosePlugins;
using fo4::Plugin;
TEST(LoosePlugins, ReplaceReleasesDisplacedPlugin) {
  LoosePlugins plugins;
  auto previous = std::make_shared<Plugin>();
  const std::weak_ptr<Plugin> displaced = previous;
  plugins.replace("A.esp", previous);
  previous.reset();
  auto current = std::make_shared<Plugin>();
  plugins.replace("a.ESP", current);
  EXPECT_TRUE(displaced.expired());
  EXPECT_EQ(plugins.get("A.esp"), current);
}
TEST(LoosePlugins, ReplacingSamePluginKeepsItAlive) {
  LoosePlugins plugins;
  auto plugin = std::make_shared<Plugin>();
  plugins.replace("A.esp", plugin);
  plugins.replace("A.esp", plugin);
  EXPECT_EQ(plugins.get("A.esp"), plugin);
}
TEST(LoosePlugins, ReleaseRemovesAndReleasesPlugin) {
  LoosePlugins plugins;
  auto plugin = std::make_shared<Plugin>();
  const std::weak_ptr<Plugin> weak = plugin;
  plugins.replace("A.esp", plugin);
  plugin.reset();
  plugins.release("A.esp");
  EXPECT_FALSE(plugins.get("A.esp"));
  EXPECT_TRUE(weak.expired());
}
TEST(LoosePlugins, ReleaseKeepsEditablePluginAlive) {
  LoosePlugins plugins;
  auto plugin = std::make_shared<Plugin>();
  const std::weak_ptr<Plugin> weak = plugin;
  plugins.set_editable("A.esp", plugin);
  plugins.replace("A.esp", plugin);
  plugin.reset();
  plugins.release("A.esp");
  EXPECT_FALSE(weak.expired());
  EXPECT_FALSE(plugins.get("A.esp"));
  plugins.set_editable("A.esp", {});
  EXPECT_TRUE(weak.expired());
}
TEST(LoosePlugins, EditableHandoffReleasesOldOverlay) {
  LoosePlugins plugins;
  auto overlay = std::make_shared<Plugin>();
  const std::weak_ptr<Plugin> weak = overlay;
  plugins.replace("A.esp", overlay);
  overlay.reset();
  auto editable = std::make_shared<Plugin>();
  plugins.set_editable("A.esp", editable);
  plugins.replace("A.esp", editable);
  EXPECT_TRUE(weak.expired());
  EXPECT_EQ(plugins.get("A.esp"), editable);
}
TEST(LoosePlugins, ReleaseInvalidatesIndexBeforeReleasingPlugin) {
  bool destroyed_without_index = false;
  bool observe_destruction = false;
  LoosePlugins plugins;
  auto plugin = std::shared_ptr<Plugin>(new Plugin, [&](Plugin* value) {
    if (observe_destruction) destroyed_without_index = !plugins.has_index("A.esp");
    delete value;
  });
  const std::weak_ptr<Plugin> weak = plugin;
  plugins.replace("A.esp", plugin);
  plugins.index("A.esp");
  EXPECT_TRUE(plugins.has_index("A.esp"));
  plugin.reset();
  observe_destruction = true;
  EXPECT_NO_THROW(plugins.release("A.esp"));
  observe_destruction = false;
  EXPECT_FALSE(plugins.has_index("A.esp"));
  EXPECT_TRUE(weak.expired());
  EXPECT_TRUE(destroyed_without_index);
}
TEST(LoosePlugins, UnknownReleaseIsHarmless) {
  LoosePlugins plugins;
  EXPECT_NO_THROW(plugins.release("missing.esp"));
}
TEST(LoosePlugins, ReplacingPluginInvalidatesItsIndex) {
  LoosePlugins plugins;
  plugins.replace("A.esp", std::make_shared<Plugin>());
  plugins.index("A.esp");
  ASSERT_TRUE(plugins.has_index("A.esp"));
  plugins.replace("A.esp", std::make_shared<Plugin>());
  EXPECT_FALSE(plugins.has_index("A.esp"));
}
TEST(LoosePlugins, IndexSnapshotRemainsValidAfterRelease) {
  LoosePlugins plugins;
  plugins.replace("A.esp", std::make_shared<Plugin>());
  const auto index = plugins.index("A.esp");
  ASSERT_TRUE(index);
  plugins.release("A.esp");
  EXPECT_FALSE(plugins.has_index("A.esp"));
  EXPECT_TRUE(index->plugin().groups.empty());
}
TEST(LoosePluginsAbi, ReleaseRetainsEditableHandleAndDropsIndex) {
  radicle_loose_plugins* registry = nullptr;
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_loose_plugins_create(&registry), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_create("A.esp", &plugin), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_loose_plugins_set_editable(registry, "A.esp", plugin), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_loose_plugins_replace(registry, "A.esp", plugin), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_loose_plugins_index(registry, "A.esp"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_loose_plugins_release(registry, "a.ESP"), RADICLE_STATUS_OK);
  int32_t has_index = 1;
  EXPECT_EQ(radicle_loose_plugins_has_index(registry, "A.esp", &has_index), RADICLE_STATUS_OK);
  EXPECT_EQ(has_index, 0);
  uint8_t* bytes = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_plugin_write_bytes(plugin, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_GT(size, 0u);
  radicle_free_bytes(bytes);
  radicle_plugin_destroy(plugin);
  radicle_loose_plugins_destroy(registry);
}
TEST(LoosePlugins, DistinctFullNamesDoNotAliasBasename) {
  LoosePlugins plugins;
  auto path_plugin = std::make_shared<Plugin>();
  auto bare_plugin = std::make_shared<Plugin>();
  plugins.replace("folder/A.esp", path_plugin);
  plugins.replace("A.esp", bare_plugin);
  plugins.release("a.ESP");
  EXPECT_EQ(plugins.get("folder/a.ESP"), path_plugin);
  EXPECT_FALSE(plugins.get("A.esp"));
}
TEST(LoosePluginsAbi, RegistryRetainsPluginAfterCallerDestroysHandle) {
  radicle_loose_plugins* registry = nullptr;
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_loose_plugins_create(&registry), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_create("A.esp", &plugin), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_loose_plugins_replace(registry, "A.esp", plugin), RADICLE_STATUS_OK);
  radicle_plugin_destroy(plugin);
  plugin = nullptr;
  ASSERT_EQ(radicle_loose_plugins_get(registry, "a.ESP", &plugin), RADICLE_STATUS_OK);
  uint8_t* bytes = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_plugin_write_bytes(plugin, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_GT(size, 0u);
  radicle_free_bytes(bytes);
  radicle_plugin_destroy(plugin);
  radicle_loose_plugins_destroy(registry);
}
}
}  // namespace sec_test_loose_plugins
namespace sec_test_undecodable_record {
namespace {
constexpr std::uint32_t k_valid_compressed_id = 0x00000801;
constexpr std::uint32_t k_corrupt_id = 0x00000802;
constexpr std::uint32_t k_plain_id = 0x00000803;
std::vector<std::byte> not_zlib() {
  fo4::test::ByteWriter stream;
  stream.raw(std::string_view{"not-zlib-data-at-all"});
  return stream.bytes;
}
void add_compressed(fo4::test::ByteWriter& out, std::uint32_t form_id, std::uint32_t declared_size,
                    std::span<const std::byte> stream) {
  const auto rec = fo4::test::begin_record(out, "MISC", fo4::RecordFlags::compressed, form_id);
  out.u32(declared_size);
  out.raw(stream);
  fo4::test::end_record(out, rec);
}
std::vector<std::byte> mixed_plugin() {
  fo4::test::ByteWriter inner;
  fo4::test::write_subrecord(inner, "EDID", std::string_view{"Valid\0", 6});
  const auto zlib = fo4::test::zlib_compress(inner.bytes);
  const auto corrupt = not_zlib();
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::end_record(out, tes4);
  const auto grup = fo4::test::begin_group(out, "MISC", 0);
  add_compressed(out, k_corrupt_id, 32, corrupt);
  add_compressed(out, k_valid_compressed_id, static_cast<std::uint32_t>(inner.size()), zlib);
  const auto plain = fo4::test::begin_record(out, "MISC", 0, k_plain_id);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Plain\0", 6});
  fo4::test::end_record(out, plain);
  fo4::test::end_group(out, grup);
  return out.bytes;
}
using TempRoot = fo4::test::TempDir;
}  // namespace
TEST(UndecodableRecord, CorruptCompressedRecordLoadsWithRawBytesKept) {
  const auto bytes = mixed_plugin();
  auto plugin = fo4::read_plugin(bytes);
  const auto* record = fo4::find_record(plugin, fo4::RawFormId{k_corrupt_id});
  ASSERT_NE(record, nullptr);
  EXPECT_TRUE(record->undecodable);
  EXPECT_TRUE(record->compressed);
  EXPECT_TRUE(record->subrecords.empty());
  EXPECT_EQ(fo4::test::record_original_bytes(plugin, *record).size(),
            fo4::k_record_header_size + record->header.data_size);
}
TEST(UndecodableRecord, ValidSiblingsOfUndecodableRecordStillDecode) {
  auto plugin = fo4::read_plugin(mixed_plugin());
  for (const auto form_id : {k_valid_compressed_id, k_plain_id}) {
    const auto* record = fo4::find_record(plugin, fo4::RawFormId{form_id});
    ASSERT_NE(record, nullptr);
    EXPECT_FALSE(record->undecodable);
    ASSERT_EQ(record->subrecords.size(), 1u);
    EXPECT_EQ(record->subrecords[0].signature, fo4::sig_edid);
  }
}
TEST(UndecodableRecord, DirtyPluginWritesUndecodableRecordBytesUnchanged) {
  const auto bytes = mixed_plugin();
  auto plugin = fo4::read_plugin(bytes);
  const auto* record = fo4::find_record(plugin, fo4::RawFormId{k_corrupt_id});
  ASSERT_NE(record, nullptr);
  const auto raw = fo4::test::record_original_bytes(plugin, *record);
  plugin.original_range.clear();
  const auto written = fo4::write_plugin(plugin);
  EXPECT_NE(std::search(written.begin(), written.end(), raw.begin(), raw.end()), written.end());
  EXPECT_EQ(written, bytes);
}
TEST(UndecodableRecord, WriterRefusesUndecodableRecordWithoutOriginalBytes) {
  auto plugin = fo4::read_plugin(mixed_plugin());
  auto& record = std::get<fo4::Record>(plugin.groups.front().children.front());
  ASSERT_EQ(record.header.form_id.value(), k_corrupt_id);
  ASSERT_TRUE(record.undecodable);
  record.original_range.clear();
  plugin.original_range.clear();
  EXPECT_THROW(fo4::write_plugin(plugin), std::invalid_argument);
}
TEST(UndecodableRecord, RemapRefusesPluginWithUndecodableRecord) {
  const auto bytes = mixed_plugin();
  auto plugin = fo4::read_plugin(bytes);
  ASSERT_NE(fo4::find_record(plugin, fo4::RawFormId{k_corrupt_id}), nullptr);
  try {
    static_cast<void>(fo4::remap_plugin_masters(
        plugin, std::vector<fo4::PluginKey>{fo4::PluginKey::from_filename("Fallout4.esm")}));
    FAIL() << "remap accepted an undecodable record";
  } catch (const std::invalid_argument& error) {
    const std::string message = error.what();
    EXPECT_NE(message.find("1 undecodable record"), std::string::npos) << message;
    EXPECT_NE(message.find("000802:"), std::string::npos) << message;
  }
  EXPECT_EQ(fo4::test::original_bytes(plugin), bytes);
}
TEST(UndecodableRecord, CApiRemapRefusesUndecodableRecordWithInvalidArgument) {
  TempRoot root;
  const auto path = root.path / "Mixed.esp";
  const auto bytes = mixed_plugin();
  {
    std::ofstream out{path, std::ios::binary};
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
  }
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin), RADICLE_STATUS_OK)
      << radicle_last_error();
  const radicle_master_descriptor masters[] = {{"Fallout4.esm", RADICLE_PLUGIN_FULL}};
  EXPECT_EQ(radicle_plugin_remap_masters(plugin, masters, 1), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("undecodable record"), std::string::npos);
  radicle_plugin_destroy(plugin);
}
TEST(UndecodableRecord, CorruptCompressedTes4StillFailsThePlugin) {
  const auto corrupt = not_zlib();
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", fo4::RecordFlags::compressed, 0);
  out.u32(32);
  out.raw(corrupt);
  fo4::test::end_record(out, tes4);
  EXPECT_THROW(fo4::read_plugin(out.bytes), fo4::parse_error);
}
TEST(UndecodableRecord, DeclaredSizeBeyondExpansionBoundLoadsUndecodable) {
  const auto corrupt = not_zlib();
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::end_record(out, tes4);
  const auto grup = fo4::test::begin_group(out, "MISC", 0);
  add_compressed(out, k_corrupt_id, 0xFFFFFFFFu, corrupt);
  fo4::test::end_group(out, grup);
  auto plugin = fo4::read_plugin(out.bytes);
  const auto* record = fo4::find_record(plugin, fo4::RawFormId{k_corrupt_id});
  ASSERT_NE(record, nullptr);
  EXPECT_TRUE(record->undecodable);
}
}  // namespace sec_test_undecodable_record
namespace sec_test_writer {
namespace {
std::filesystem::path testdata(const char* name) {
  return std::filesystem::path{FO4_TESTDATA_DIR} / name;
}
}  // namespace
TEST(Writer, UnmodifiedFixturesAreByteIdentical) {
  for (const char* name : {"FW_HeatherSurvivalPatch.esp", "SlowTime.esp"}) {
    SCOPED_TRACE(name);
    auto plugin = fo4::read_plugin_file(testdata(name));
    const auto expected = fo4::test::original_bytes(plugin);
    plugin.original_range.clear();
    fo4::visit_records(plugin, [](auto& record) { record.original_range.clear(); });
    EXPECT_EQ(fo4::write_plugin(plugin), expected);
  }
}
TEST(Writer, TextRoundTripRebuildsCanonicalBytesAndReexportsIdentically) {
  for (const char* name : {"FW_HeatherSurvivalPatch.esp", "SlowTime.esp"}) {
    SCOPED_TRACE(name);
    const auto plugin = fo4::read_plugin_file(testdata(name));
    fo4::test::TempDataDir first;
    const auto first_dir = fo4::export_plugin_text(plugin, first.path());
    const auto imported = fo4::import_plugin_text(first_dir);
    EXPECT_EQ(fo4::write_plugin(imported), fo4::write_plugin(fo4::test::canonical_plugin(plugin)));
    EXPECT_EQ(fo4::write_plugin(imported), fo4::test::original_bytes(plugin));
    fo4::test::TempDataDir second;
    const auto second_dir = fo4::export_plugin_text(imported, second.path());
    EXPECT_EQ(fo4::test::folder_contents(second_dir), fo4::test::folder_contents(first_dir));
  }
}
TEST(Writer, RebuildsCompressedAndXxxxRecords) {
  std::vector<std::byte> payload(70000, std::byte{0xCD});
  fo4::test::ByteWriter inner;
  fo4::test::write_subrecord(inner, "EDID", std::string_view{"Zipped\0", 7});
  const auto compressed = fo4::test::zlib_compress(inner.bytes);
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, tes4);
  const auto g1 = fo4::test::begin_group(out, "MISC", 0);
  const auto zipped =
      fo4::test::begin_record(out, "MISC", fo4::RecordFlags::compressed, 0x01000800);
  out.u32(static_cast<std::uint32_t>(inner.bytes.size()));
  out.raw(compressed);
  fo4::test::end_record(out, zipped);
  fo4::test::end_group(out, g1);
  const auto g2 = fo4::test::begin_group(out, "STAT", 0);
  const auto big = fo4::test::begin_record(out, "STAT", 0, 0x01000801);
  fo4::test::write_xxxx_subrecord(out, "DATA", payload);
  fo4::test::end_record(out, big);
  fo4::test::end_group(out, g2);
  auto plugin = fo4::read_plugin(out.bytes, "rebuild.esp");
  for (auto& group : plugin.groups) {
    for (auto& child : group.children) {
      if (auto* record = std::get_if<fo4::Record>(&child)) {
        record->original_range.clear();
      }
    }
  }
  plugin.tes4.original_range.clear();
  plugin.original_range.clear();
  const auto written = fo4::write_plugin(plugin);
  const auto reread = fo4::read_plugin(written, "rebuild.esp");
  EXPECT_EQ(fo4::find_record(reread, fo4::RawFormId{0x01000800})->subrecords[0].signature,
            fo4::sig_edid);
  const auto* stat = fo4::find_record(reread, fo4::RawFormId{0x01000801});
  ASSERT_NE(stat, nullptr);
  ASSERT_GE(stat->subrecords.size(), 2u);
  EXPECT_EQ(stat->subrecords.back().data.size(), payload.size());
}
TEST(Writer, MasterRemovalRewritesRecordHeadersFromFormKeys) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"DLC01.esm\0", 10});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"RadiationOverhaul.esp\0", 22});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, tes4);
  const auto grup = fo4::test::begin_group(out, "KYWD", 0);
  const auto local = fo4::test::begin_record(out, "KYWD", 0, 0x03000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Local\0", 6});
  fo4::test::end_record(out, local);
  const auto over = fo4::test::begin_record(out, "KYWD", 0, 0x0200009A);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"FromRad\0", 8});
  fo4::test::end_record(out, over);
  fo4::test::end_group(out, grup);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  EXPECT_EQ(fo4::find_record(plugin, fo4::RawFormId{0x0200009A})->form_key,
            fo4::FormKey::parse("00009A:RadiationOverhaul.esp"));
  plugin = fo4::remap_plugin_masters(std::move(plugin),
                                     {fo4::PluginKey::from_filename("Fallout4.esm"),
                                      fo4::PluginKey::from_filename("RadiationOverhaul.esp")});
  EXPECT_EQ(plugin.header.masters.size(), 2u);
  EXPECT_EQ(plugin.header.masters[1].key,
            fo4::PluginKey::from_filename("RadiationOverhaul.esp"));
  const auto written = fo4::write_plugin(plugin);
  const auto reread = fo4::read_plugin(written, "Patch.esp");
  const auto* still_local =
      fo4::find_record(reread, fo4::FormKey::parse("000800:Patch.esp"));
  const auto* still_rad =
      fo4::find_record(reread, fo4::FormKey::parse("00009A:RadiationOverhaul.esp"));
  ASSERT_NE(still_local, nullptr);
  ASSERT_NE(still_rad, nullptr);
  EXPECT_EQ(still_local->header.form_id, fo4::RawFormId{0x02000800});
  EXPECT_EQ(still_rad->header.form_id, fo4::RawFormId{0x0100009A});
  EXPECT_EQ(fo4::find_record(reread, fo4::RawFormId{0x0200009A}), nullptr);
}
}  // namespace sec_test_writer
namespace sec_test_real_data_build {
namespace {
std::vector<std::byte> fixed_file_info(std::uint32_t file_version_ms, std::uint32_t file_version_ls) {
  std::vector<std::byte> bytes{std::byte{'M'}, std::byte{'Z'}, std::byte{0}};
  for (const auto word : {0xFEEF04BDu, 0x00010000u, file_version_ms, file_version_ls}) {
    for (int shift = 0; shift < 32; shift += 8) {
      bytes.push_back(std::byte{static_cast<std::uint8_t>((word >> shift) & 0xFFu)});
    }
  }
  return bytes;
}
std::vector<std::byte> version_1_11_240_0() { return fixed_file_info(0x0001000Bu, 0x00F00000u); }
std::vector<std::byte> version_1_10_163_0() { return fixed_file_info(0x0001000Au, 0x00A30000u); }
std::vector<std::byte> version_1_10_984_0() { return fixed_file_info(0x0001000Au, 0x03D80000u); }
void set_env(const char* name, const char* value) {
#ifdef _WIN32
  _putenv_s(name, value);
#else
  setenv(name, value, 1);
#endif
}
}  // namespace
TEST(RealDataBuild, ParsesFixedFileInfoVersion) {
  EXPECT_EQ(parse_file_version(version_1_11_240_0()), "1.11.240.0");
  EXPECT_EQ(parse_file_version(version_1_10_984_0()), "1.10.984.0");
}
TEST(RealDataBuild, AeBuildIsTheOnlyExactCountBuild) {
  const auto build = game_build_from_version(parse_file_version(version_1_11_240_0()));
  EXPECT_EQ(build.release, GameRelease::AE);
  EXPECT_TRUE(exact_counts_known(build));
}
TEST(RealDataBuild, OgBuildRecordsInsteadOfAsserting) {
  const auto build = game_build_from_version(parse_file_version(version_1_10_163_0()));
  EXPECT_EQ(build.release, GameRelease::OG);
  EXPECT_FALSE(exact_counts_known(build));
}
TEST(RealDataBuild, NgBuildsMapToNg) {
  const auto build = game_build_from_version(parse_file_version(version_1_10_984_0()));
  EXPECT_EQ(build.release, GameRelease::NG);
  EXPECT_FALSE(exact_counts_known(build));
  EXPECT_EQ(game_build_from_version("1.10.980.0").release, GameRelease::NG);
}
TEST(RealDataBuild, OtherBuildsAreUnknown) {
  const std::vector<std::byte> garbage{std::byte{0xBD}, std::byte{0x04}, std::byte{0xEF}, std::byte{0xFE}};
  EXPECT_EQ(parse_file_version(garbage), "");
  EXPECT_EQ(game_build_from_version(parse_file_version(garbage)).release, GameRelease::Unknown);
  EXPECT_EQ(game_build_from_version("1.10.162.0").release, GameRelease::Unknown);
  EXPECT_EQ(game_build_from_version("").release, GameRelease::Unknown);
}
TEST(RealDataBuild, MissingExeIsUnknown) {
  set_env("FO4_GAME_BUILD", "");
  const auto build = detect_game_build(std::filesystem::path{"no-such-folder-for-real-data-build"} / "Data");
  EXPECT_EQ(build.release, GameRelease::Unknown);
  EXPECT_FALSE(exact_counts_known(build));
}
TEST(RealDataBuild, DetectReadsFalloutExeNextToDataFolder) {
  set_env("FO4_GAME_BUILD", "");
  const auto root = std::filesystem::temp_directory_path() / "radicle-real-data-build-test";
  std::filesystem::create_directories(root / "Data");
  const auto bytes = version_1_11_240_0();
  {
    std::ofstream out{root / "Fallout4.exe", std::ios::binary};
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  const auto build = detect_game_build(root / "Data");
  std::filesystem::remove_all(root);
  EXPECT_EQ(build.file_version, "1.11.240.0");
  EXPECT_TRUE(exact_counts_known(build));
}
TEST(RealDataBuildReal, InstalledDataBuildIsKnown) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  const auto build = detect_game_build(dir);
  EXPECT_NE(build.release, GameRelease::Unknown)
      << "Fallout4.exe was not found next to the Data folder, or its version is not a known build";
  EXPECT_TRUE(exact_counts_known(build))
      << "exact counts are pinned to 1.11.240.0; re-check the pinned counts for the installed build, file version "
      << build.file_version;
}
TEST(RealDataBuild, EnvOverrideTakesPrecedence) {
  set_env("FO4_GAME_BUILD", "1.10.163.0");
  const auto og = detect_game_build(std::filesystem::path{"no-such-folder-for-real-data-build"} / "Data");
  EXPECT_EQ(og.file_version, "1.10.163.0");
  EXPECT_EQ(og.release, GameRelease::OG);
  EXPECT_FALSE(exact_counts_known(og));
  set_env("FO4_GAME_BUILD", "1.11.240.0");
  const auto ae = detect_game_build(std::filesystem::path{"no-such-folder-for-real-data-build"} / "Data");
  EXPECT_EQ(ae.release, GameRelease::AE);
  EXPECT_TRUE(exact_counts_known(ae));
  set_env("FO4_GAME_BUILD", "");
}
}  // namespace sec_test_real_data_build
