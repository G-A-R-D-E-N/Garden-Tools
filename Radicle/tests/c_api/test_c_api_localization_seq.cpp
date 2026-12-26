#include "c_api_test_common.hpp"
#include "../../src/localization/string_table_rollback.hpp"
#include "fo4/c_api_localization.h"
#include "fo4/c_api_seq.h"
#include "fo4/localization/strings.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"
#include "temp_data_dir.hpp"
#include <nlohmann/json.hpp>
#include <iterator>

namespace part_test_c_api_localization {
namespace {

constexpr const char* kPlugin = "Localized.esp";
constexpr const char* kRaceKey = "000800:Localized.esp";
constexpr auto k_full = fo4::Signature::from_string("FULL");
constexpr auto k_desc = fo4::Signature::from_string("DESC");

using PluginPtr = std::unique_ptr<radicle_plugin, decltype(&radicle_plugin_destroy)>;
using TablesPtr = std::unique_ptr<radicle_localization_tables, decltype(&radicle_localization_tables_destroy)>;

std::vector<std::byte> zstr(std::string_view value) {
  std::vector<std::byte> out(value.size() + 1);
  for (std::size_t i = 0; i < value.size(); ++i) {
    out[i] = std::byte{static_cast<std::uint8_t>(value[i])};
  }
  return out;
}

std::vector<std::byte> words(std::uint32_t value) {
  std::vector<std::byte> out(4);
  std::memcpy(out.data(), &value, 4);
  return out;
}

std::vector<std::byte> race_plugin(std::uint32_t tes4_flags,
                                   const std::vector<std::byte>& full,
                                   const std::vector<std::byte>& desc) {
  fo4::test::ByteWriter out;
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x800);
  const auto tes4 = fo4::test::begin_record(out, "TES4", tes4_flags, 0);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);

  const auto races = fo4::test::begin_group(out, "RACE", 0);
  const auto race = fo4::test::begin_record(out, "RACE", 0, 0x800);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleRace"));
  fo4::test::write_subrecord(out, "FULL", full);
  fo4::test::write_subrecord(out, "DESC", desc);
  fo4::test::end_record(out, race);
  fo4::test::end_group(out, races);
  return out.bytes;
}

PluginPtr open_plugin(const std::filesystem::path& path) {
  const auto text = path.string();
  radicle_plugin* plugin = nullptr;
  EXPECT_EQ(radicle_plugin_read_file(text.c_str(), &plugin), RADICLE_STATUS_OK) << radicle_last_error();
  return PluginPtr(plugin, radicle_plugin_destroy);
}

PluginPtr open_fixture(fo4::test::TempDataDir& dir,
                       std::uint32_t tes4_flags,
                       const std::vector<std::byte>& full,
                       const std::vector<std::byte>& desc) {
  dir.write(kPlugin, race_plugin(tes4_flags, full, desc), 0);
  return open_plugin(dir.path() / kPlugin);
}

TablesPtr new_tables() {
  radicle_localization_tables* tables = nullptr;
  EXPECT_EQ(radicle_localization_tables_create(&tables), RADICLE_STATUS_OK);
  return TablesPtr(tables, radicle_localization_tables_destroy);
}

fo4::Plugin snapshot(const radicle_plugin* plugin) {
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_plugin_write_bytes(plugin, &bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
  std::vector<std::byte> copy(reinterpret_cast<std::byte*>(bytes), reinterpret_cast<std::byte*>(bytes) + size);
  radicle_free_bytes(bytes);
  return fo4::read_plugin(copy, kPlugin);
}

std::vector<std::byte> payload(const fo4::Plugin& plugin, fo4::Signature signature) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(kRaceKey));
  EXPECT_NE(record, nullptr);
  if (record == nullptr) return {};
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature == signature) return subrecord.data;
  }
  return {};
}

radicle_form_key race_key(std::uint32_t local = 0x800) { return radicle_form_key{kPlugin, local}; }

std::vector<std::byte> plugin_bytes(const radicle_plugin* plugin) {
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_plugin_write_bytes(plugin, &bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
  std::vector<std::byte> copy(reinterpret_cast<std::byte*>(bytes), reinterpret_cast<std::byte*>(bytes) + size);
  radicle_free_bytes(bytes);
  return copy;
}

void write_text_file(const std::filesystem::path& path, std::string_view text) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary) << text;
}

std::string read_text_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

using Kind = fo4::localization::StringTableKind;

std::filesystem::path sidecar(const std::filesystem::path& data, Kind kind) {
  return data / fo4::localization::string_table_path(kPlugin, kind, "en");
}

TablesPtr load_three_table_set(const std::filesystem::path& data) {
  const auto bytes = [](std::string_view text) {
    std::vector<std::byte> out;
    for (const char ch : text) out.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    return out;
  };
  fo4::localization::write_string_table_file({Kind::strings, {{1, bytes("Name")}}}, sidecar(data, Kind::strings));
  fo4::localization::write_string_table_file({Kind::dlstrings, {{2, bytes("Description")}}}, sidecar(data, Kind::dlstrings));
  fo4::localization::write_string_table_file({Kind::ilstrings, {{3, bytes("Info")}}}, sidecar(data, Kind::ilstrings));
  const auto text = data.string();
  radicle_localization_tables* raw = nullptr;
  EXPECT_EQ(radicle_localization_tables_load(text.c_str(), kPlugin, "en", &raw), RADICLE_STATUS_OK) << radicle_last_error();
  return TablesPtr(raw, radicle_localization_tables_destroy);
}

std::size_t staging_leftovers(const std::filesystem::path& directory) {
  std::size_t count = 0;
  for (const auto& entry : std::filesystem::directory_iterator(directory)) {
    if (entry.path().filename().string().find("radicle-") != std::string::npos) ++count;
  }
  return count;
}

}  // namespace

TEST(CApiLocalization, TablesCreateAndDestroyAcceptNull) {
  EXPECT_EQ(radicle_localization_tables_create(nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_localization_tables* tables = nullptr;
  ASSERT_EQ(radicle_localization_tables_create(&tables), RADICLE_STATUS_OK);
  ASSERT_NE(tables, nullptr);
  radicle_localization_tables_destroy(tables);
  radicle_localization_tables_destroy(nullptr);
}

TEST(CApiLocalization, LoadAndWriteRejectNullArguments) {
  radicle_localization_tables* tables = nullptr;
  EXPECT_EQ(radicle_localization_tables_load(nullptr, kPlugin, "en", &tables), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_localization_tables_load(".", nullptr, "en", &tables), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_localization_tables_load(".", kPlugin, nullptr, &tables), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_localization_tables_load(".", kPlugin, "en", nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(tables, nullptr);
  EXPECT_EQ(radicle_localization_tables_write(nullptr, ".", kPlugin, "en"), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiLocalization, LoadWithoutTableFilesYieldsEmptyTables) {
  fo4::test::TempDataDir dir;
  const auto data = dir.path().string();
  radicle_localization_tables* raw = nullptr;
  ASSERT_EQ(radicle_localization_tables_load(data.c_str(), kPlugin, "en", &raw), RADICLE_STATUS_OK);
  TablesPtr tables(raw, radicle_localization_tables_destroy);

  fo4::test::TempDataDir plugin_dir;
  auto plugin = open_fixture(plugin_dir, 0x80u, words(1), words(0));
  radicle_plugin_localization_result result{};
  EXPECT_EQ(radicle_plugin_delocalize(plugin.get(), tables.get(), &result), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(result.status, RADICLE_PLUGIN_LOCALIZATION_UNRESOLVED_STRING_ID);
}

TEST(CApiLocalization, LocalizeThenDelocalizeRestoresPayloads) {
  fo4::test::TempDataDir dir;
  auto plugin = open_fixture(dir, 0u, zstr("Race name"), zstr("Race description"));
  auto tables = new_tables();

  radicle_plugin_localization_result result{};
  ASSERT_EQ(radicle_plugin_localize(plugin.get(), tables.get(), &result), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(result.status, RADICLE_PLUGIN_LOCALIZATION_CONVERTED);
  EXPECT_EQ(result.converted, 2u);
  EXPECT_EQ(result.empty_text, 0u);
  const auto localized = snapshot(plugin.get());
  EXPECT_TRUE(localized.header.tes4_flags.is_localized());
  EXPECT_EQ(payload(localized, k_full), words(1));
  EXPECT_EQ(payload(localized, k_desc), words(1));

  ASSERT_EQ(radicle_plugin_delocalize(plugin.get(), tables.get(), &result), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(result.status, RADICLE_PLUGIN_LOCALIZATION_CONVERTED);
  EXPECT_EQ(result.converted, 2u);
  const auto restored = snapshot(plugin.get());
  EXPECT_FALSE(restored.header.tes4_flags.is_localized());
  EXPECT_EQ(payload(restored, k_full), zstr("Race name"));
  EXPECT_EQ(payload(restored, k_desc), zstr("Race description"));
}

TEST(CApiLocalization, WrittenTablesLoadBackForDelocalize) {
  fo4::test::TempDataDir dir;
  auto plugin = open_fixture(dir, 0u, zstr("Race name"), zstr("Race description"));
  auto tables = new_tables();
  radicle_plugin_localization_result result{};
  ASSERT_EQ(radicle_plugin_localize(plugin.get(), tables.get(), &result), RADICLE_STATUS_OK);

  const auto data = dir.path().string();
  ASSERT_EQ(radicle_localization_tables_write(tables.get(), data.c_str(), kPlugin, "en"), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_TRUE(std::filesystem::exists(
      dir.path() / fo4::localization::string_table_path(kPlugin, fo4::localization::StringTableKind::strings, "en")));
  EXPECT_TRUE(std::filesystem::exists(
      dir.path() / fo4::localization::string_table_path(kPlugin, fo4::localization::StringTableKind::dlstrings, "en")));

  radicle_localization_tables* raw = nullptr;
  ASSERT_EQ(radicle_localization_tables_load(data.c_str(), kPlugin, "en", &raw), RADICLE_STATUS_OK);
  TablesPtr loaded(raw, radicle_localization_tables_destroy);
  ASSERT_EQ(radicle_plugin_delocalize(plugin.get(), loaded.get(), &result), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(result.converted, 2u);
  const auto restored = snapshot(plugin.get());
  EXPECT_EQ(payload(restored, k_full), zstr("Race name"));
  EXPECT_EQ(payload(restored, k_desc), zstr("Race description"));
}

TEST(CApiLocalization, SetLocalizedStringAllocatesAnIdAndDelocalizesToText) {
  fo4::test::TempDataDir dir;
  auto plugin = open_fixture(dir, 0x80u, words(0), words(0));
  auto tables = new_tables();

  radicle_localized_value_status status = RADICLE_LOCALIZED_VALUE_RECORD_MISSING;
  ASSERT_EQ(radicle_plugin_set_localized_string(plugin.get(), race_key(), "FULL", 0, "New name", tables.get(), &status),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(status, RADICLE_LOCALIZED_VALUE_UPDATED);
  EXPECT_EQ(payload(snapshot(plugin.get()), k_full), words(1));

  radicle_plugin_localization_result result{};
  ASSERT_EQ(radicle_plugin_delocalize(plugin.get(), tables.get(), &result), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(result.converted, 2u);
  EXPECT_EQ(result.empty_text, 1u);
  const auto restored = snapshot(plugin.get());
  EXPECT_EQ(payload(restored, k_full), zstr("New name"));
  EXPECT_EQ(payload(restored, k_desc), zstr(""));
}

TEST(CApiLocalization, SetLocalizedStringRefusesWithStatuses) {
  fo4::test::TempDataDir dir;
  auto plugin = open_fixture(dir, 0x80u, words(0), words(0));
  auto tables = new_tables();
  radicle_localized_value_status status = RADICLE_LOCALIZED_VALUE_UPDATED;

  EXPECT_EQ(radicle_plugin_set_localized_string(plugin.get(), race_key(), "FULL", 0, "", tables.get(), &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(status, RADICLE_LOCALIZED_VALUE_EMPTY_TEXT);

  EXPECT_EQ(radicle_plugin_set_localized_string(plugin.get(), race_key(), "EDID", 0, "x", tables.get(), &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(status, RADICLE_LOCALIZED_VALUE_FIELD_NOT_LOCALIZED);

  EXPECT_EQ(radicle_plugin_set_localized_string(plugin.get(), race_key(), "FULL", 1, "x", tables.get(), &status),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(status, RADICLE_LOCALIZED_VALUE_SUBRECORD_MISSING);

  EXPECT_EQ(radicle_plugin_set_localized_string(plugin.get(), race_key(0x8FF), "FULL", 0, "x", tables.get(), &status),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(status, RADICLE_LOCALIZED_VALUE_RECORD_MISSING);

  EXPECT_EQ(radicle_plugin_set_localized_string(plugin.get(), race_key(), "FUL", 0, "x", tables.get(), &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_localized_string(plugin.get(), race_key(), "FULL", 0, "\xE4\xB8\x80", tables.get(), &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_localized_string(plugin.get(), race_key(), "FULL", 0, "x", tables.get(), nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(payload(snapshot(plugin.get()), k_full), words(0));

  fo4::test::TempDataDir plain_dir;
  auto plain = open_fixture(plain_dir, 0u, zstr("Race name"), zstr("Race description"));
  EXPECT_EQ(radicle_plugin_set_localized_string(plain.get(), race_key(), "FULL", 0, "x", tables.get(), &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(status, RADICLE_LOCALIZED_VALUE_PLUGIN_NOT_LOCALIZED);
}

TEST(CApiLocalization, LocalizeAndDelocalizeRefusals) {
  radicle_plugin_localization_result result{};

  fo4::test::TempDataDir localized_dir;
  auto localized = open_fixture(localized_dir, 0x80u, words(0), words(0));
  auto tables = new_tables();
  EXPECT_EQ(radicle_plugin_localize(localized.get(), tables.get(), &result), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(result.status, RADICLE_PLUGIN_LOCALIZATION_ALREADY_LOCALIZED);
  EXPECT_EQ(result.converted, 0u);
  EXPECT_EQ(radicle_plugin_localize(localized.get(), tables.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);

  fo4::test::TempDataDir unconvertible_dir;
  auto unconvertible = open_fixture(unconvertible_dir, 0u, zstr("Race name"),
                                    std::vector<std::byte>{std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}});
  const auto before = snapshot(unconvertible.get());
  EXPECT_EQ(radicle_plugin_localize(unconvertible.get(), tables.get(), &result), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(result.status, RADICLE_PLUGIN_LOCALIZATION_UNCONVERTIBLE_FIELD);
  EXPECT_EQ(result.converted, 0u);
  EXPECT_FALSE(snapshot(unconvertible.get()).header.tes4_flags.is_localized());
  EXPECT_EQ(payload(snapshot(unconvertible.get()), k_full), payload(before, k_full));

  fo4::test::TempDataDir plain_dir;
  auto plain = open_fixture(plain_dir, 0u, zstr("Race name"), zstr("Race description"));
  EXPECT_EQ(radicle_plugin_delocalize(plain.get(), tables.get(), &result), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(result.status, RADICLE_PLUGIN_LOCALIZATION_NOT_LOCALIZED);
  EXPECT_EQ(result.converted, 0u);

  fo4::test::TempDataDir bad_payload_dir;
  auto bad_payload = open_fixture(bad_payload_dir, 0x80u, zstr("Race name"), words(0));
  EXPECT_EQ(radicle_plugin_delocalize(bad_payload.get(), tables.get(), &result), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(result.status, RADICLE_PLUGIN_LOCALIZATION_UNCONVERTIBLE_FIELD);
  EXPECT_TRUE(snapshot(bad_payload.get()).header.tes4_flags.is_localized());

  fo4::test::TempDataDir missing_dir;
  auto missing = open_fixture(missing_dir, 0x80u, words(1), words(0));
  EXPECT_EQ(radicle_plugin_delocalize(missing.get(), tables.get(), &result), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(result.status, RADICLE_PLUGIN_LOCALIZATION_UNRESOLVED_STRING_ID);
  EXPECT_EQ(result.converted, 0u);
  EXPECT_TRUE(snapshot(missing.get()).header.tes4_flags.is_localized());
  EXPECT_EQ(payload(snapshot(missing.get()), k_full), words(1));
}

TEST(CApiLocalization, FailedLocalizeAndDelocalizeLeavePluginBytesAndTablesUnchanged) {
  radicle_plugin_localization_result result{};
  fo4::test::TempDataDir dir;
  auto unconvertible = open_fixture(dir, 0u, zstr("Race name"),
                                    std::vector<std::byte>{std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}});
  auto tables = new_tables();
  const auto before = plugin_bytes(unconvertible.get());
  EXPECT_EQ(radicle_plugin_localize(unconvertible.get(), tables.get(), &result), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(plugin_bytes(unconvertible.get()), before);
  const auto out = dir.path() / "out";
  const auto out_text = out.string();
  ASSERT_EQ(radicle_localization_tables_write(tables.get(), out_text.c_str(), kPlugin, "en"), RADICLE_STATUS_OK);
  EXPECT_FALSE(std::filesystem::exists(out / "Strings"));

  fo4::test::TempDataDir localized_dir;
  auto localized = open_fixture(localized_dir, 0x80u, words(1), words(0));
  const auto localized_before = plugin_bytes(localized.get());
  EXPECT_EQ(radicle_plugin_delocalize(localized.get(), tables.get(), &result), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(plugin_bytes(localized.get()), localized_before);
}

TEST(CApiLocalization, WriteKeepsExistingStringFilesForUnchangedEmptyTables) {
  fo4::test::TempDataDir dir;
  const auto strings_dir = dir.path() / "Strings";
  write_text_file(strings_dir / "Localized_en.DLSTRINGS", "existing dlstrings");
  write_text_file(strings_dir / "Localized_en.ILSTRINGS", "existing ilstrings");
  auto plugin = open_fixture(dir, 0x80u, words(0), words(0));
  auto tables = new_tables();
  radicle_localized_value_status status = RADICLE_LOCALIZED_VALUE_RECORD_MISSING;
  ASSERT_EQ(radicle_plugin_set_localized_string(plugin.get(), race_key(), "FULL", 0, "New name", tables.get(), &status),
            RADICLE_STATUS_OK)
      << radicle_last_error();

  const auto data = dir.path().string();
  ASSERT_EQ(radicle_localization_tables_write(tables.get(), data.c_str(), kPlugin, "en"), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_TRUE(std::filesystem::exists(
      dir.path() / fo4::localization::string_table_path(kPlugin, fo4::localization::StringTableKind::strings, "en")));
  EXPECT_EQ(read_text_file(strings_dir / "Localized_en.DLSTRINGS"), "existing dlstrings");
  EXPECT_EQ(read_text_file(strings_dir / "Localized_en.ILSTRINGS"), "existing ilstrings");
}

TEST(CApiLocalization, WriteReplacesAllThreeExistingSidecarsAndLeavesNoStagingFiles) {
  fo4::test::TempDataDir source;
  auto tables = load_three_table_set(source.path());

  fo4::test::TempDataDir dir;
  for (const auto kind : {Kind::strings, Kind::dlstrings, Kind::ilstrings}) {
    write_text_file(sidecar(dir.path(), kind), "old");
  }
  const auto data = dir.path().string();
  ASSERT_EQ(radicle_localization_tables_write(tables.get(), data.c_str(), kPlugin, "en"), RADICLE_STATUS_OK)
      << radicle_last_error();
  for (const auto kind : {Kind::strings, Kind::dlstrings, Kind::ilstrings}) {
    EXPECT_EQ(read_text_file(sidecar(dir.path(), kind)), read_text_file(sidecar(source.path(), kind)));
  }
  EXPECT_EQ(staging_leftovers(dir.path() / "Strings"), 0u);
}

TEST(CApiLocalization, WriteFailureAfterFirstSidecarRestoresTheWholeSet) {
  fo4::test::TempDataDir source;
  auto tables = load_three_table_set(source.path());

  fo4::test::TempDataDir dir;
  const auto strings = sidecar(dir.path(), Kind::strings);
  const auto dlstrings = sidecar(dir.path(), Kind::dlstrings);
  write_text_file(strings, "original strings");
  write_text_file(dlstrings / "keep.txt", "occupied");

  const auto data = dir.path().string();
  EXPECT_EQ(radicle_localization_tables_write(tables.get(), data.c_str(), kPlugin, "en"), RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(read_text_file(strings), "original strings");
  EXPECT_EQ(read_text_file(dlstrings / "keep.txt"), "occupied");
  EXPECT_FALSE(std::filesystem::exists(sidecar(dir.path(), Kind::ilstrings)));
  EXPECT_EQ(staging_leftovers(dir.path() / "Strings"), 0u);

  std::filesystem::remove_all(dlstrings);
  ASSERT_EQ(radicle_localization_tables_write(tables.get(), data.c_str(), kPlugin, "en"), RADICLE_STATUS_OK)
      << radicle_last_error();
  for (const auto kind : {Kind::strings, Kind::dlstrings, Kind::ilstrings}) {
    EXPECT_EQ(read_text_file(sidecar(dir.path(), kind)), read_text_file(sidecar(source.path(), kind)));
  }
  EXPECT_EQ(staging_leftovers(dir.path() / "Strings"), 0u);
}

TEST(CApiLocalization, FailedRollbackReportsBackupPath) {
  fo4::test::TempDataDir dir;
  const auto backup = dir.path() / "missing-backup";
  const auto destination = dir.path() / "original";
  const std::vector<fo4::localization::detail::StringTableRollback> steps{
      {destination, backup, false}};
  const auto error = fo4::localization::detail::rollback_string_tables(steps);
  EXPECT_NE(error.find(backup.string()), std::string::npos);
  EXPECT_NE(error.find(destination.string()), std::string::npos);
}

TEST(CApiLocalization, TablesRefuseLanguagesThatAreNotAsciiLetters) {
  fo4::test::TempDataDir dir;
  const auto data = dir.path().string();
  auto tables = new_tables();
  for (const char* language : {"../x", "", "e.n", "en1", "en/x", "\xC3\xA9"}) {
    radicle_localization_tables* raw = nullptr;
    EXPECT_EQ(radicle_localization_tables_load(data.c_str(), kPlugin, language, &raw), RADICLE_STATUS_INVALID_ARGUMENT)
        << language;
    EXPECT_EQ(raw, nullptr);
    EXPECT_EQ(radicle_localization_tables_write(tables.get(), data.c_str(), kPlugin, language),
              RADICLE_STATUS_INVALID_ARGUMENT)
        << language;
  }
  EXPECT_FALSE(std::filesystem::exists(dir.path() / "Strings"));
}

TEST(CApiLocalization, EnumerateStringTableEntriesAndBytes) {
  fo4::test::TempDataDir dir;
  const struct KindCase {
    Kind kind;
    radicle_string_source source;
    const char* name;
    const char* ext;
  } cases[] = {
      {Kind::strings, RADICLE_STRING_SOURCE_NORMAL, "STRINGS", "STRINGS"},
      {Kind::dlstrings, RADICLE_STRING_SOURCE_DL, "DLSTRINGS", "DLSTRINGS"},
      {Kind::ilstrings, RADICLE_STRING_SOURCE_IL, "ILSTRINGS", "ILSTRINGS"},
  };

  for (const auto& c : cases) {
    fo4::localization::LocalizedStringTable table{c.kind, {}};
    fo4::localization::insert_string(table, 1, "Alpha Sword");
    fo4::localization::insert_string(table, 2, "Beta Shield");
    fo4::localization::insert_string(table, 3, "alpha helm");
    const auto bytes = fo4::localization::write_string_table(table);
    const auto path = dir.path() / (std::string("Sample_en.") + c.ext);
    fo4::localization::write_string_table_file(table, path);

    char* raw_json = nullptr;
    ASSERT_EQ(radicle_string_table_entries_json(path.string().c_str(), c.source, nullptr, 0, 0, &raw_json),
              RADICLE_STATUS_OK)
        << radicle_last_error();
    const auto all = nlohmann::json::parse(raw_json);
    radicle_free_text(raw_json);
    EXPECT_EQ(all["kind"], c.name);
    EXPECT_EQ(all["total"], 3);
    EXPECT_EQ(all["returned"], 3);
    ASSERT_EQ(all["entries"].size(), 3u);
    EXPECT_EQ(all["entries"][0]["id"], 1u);
    EXPECT_EQ(all["entries"][0]["text"], "Alpha Sword");

    char* paged_json = nullptr;
    ASSERT_EQ(radicle_string_table_entries_json(path.string().c_str(), c.source, nullptr, 1, 1, &paged_json),
              RADICLE_STATUS_OK)
        << radicle_last_error();
    const auto paged = nlohmann::json::parse(paged_json);
    radicle_free_text(paged_json);
    EXPECT_EQ(paged["total"], 3);
    EXPECT_EQ(paged["offset"], 1);
    EXPECT_EQ(paged["returned"], 1);
    ASSERT_EQ(paged["entries"].size(), 1u);
    EXPECT_EQ(paged["entries"][0]["id"], 2u);
    EXPECT_EQ(paged["entries"][0]["text"], "Beta Shield");
    EXPECT_FALSE(paged.contains("truncated"));

    char* filtered_json = nullptr;
    ASSERT_EQ(radicle_string_table_bytes_entries_json(
                  reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), c.source, "ALPHA", 1, 1, &filtered_json),
              RADICLE_STATUS_OK)
        << radicle_last_error();
    const auto filtered = nlohmann::json::parse(filtered_json);
    radicle_free_text(filtered_json);
    EXPECT_EQ(filtered["total"], 2);
    EXPECT_EQ(filtered["offset"], 1);
    EXPECT_EQ(filtered["returned"], 1);
    ASSERT_EQ(filtered["entries"].size(), 1u);
    EXPECT_EQ(filtered["entries"][0]["id"], 3u);
    EXPECT_EQ(filtered["entries"][0]["text"], "alpha helm");
  }
}

TEST(CApiLocalization, EnumerateStringTableRejectsBadInputs) {
  fo4::test::TempDataDir dir;
  char* out_json = nullptr;
  EXPECT_EQ(radicle_string_table_entries_json(nullptr, RADICLE_STRING_SOURCE_NORMAL, nullptr, 0, 0, &out_json),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_string_table_entries_json("", RADICLE_STRING_SOURCE_NORMAL, nullptr, 0, 0, &out_json),
            RADICLE_STATUS_INVALID_ARGUMENT);
  const auto missing = (dir.path() / "Missing_en.STRINGS").string();
  EXPECT_EQ(radicle_string_table_entries_json(missing.c_str(), RADICLE_STRING_SOURCE_NORMAL, nullptr, 0, 0, &out_json),
            RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(radicle_string_table_bytes_entries_json(nullptr, 4, RADICLE_STRING_SOURCE_NORMAL, nullptr, 0, 0, &out_json),
            RADICLE_STATUS_INVALID_ARGUMENT);
  const uint8_t truncated[4] = {1, 0, 0, 0};
  EXPECT_EQ(radicle_string_table_bytes_entries_json(truncated, sizeof(truncated), RADICLE_STRING_SOURCE_NORMAL, nullptr,
                                                    0, 0, &out_json),
            RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_string_table_bytes_entries_json(truncated, sizeof(truncated),
                                                    static_cast<radicle_string_source>(99), nullptr, 0, 0, &out_json),
            RADICLE_STATUS_INVALID_ARGUMENT);
}
}  // namespace part_test_c_api_localization

namespace part_test_c_api_seq {
namespace {

std::vector<std::uint8_t> bytes(std::initializer_list<std::uint32_t> values) {
  std::vector<std::uint8_t> out;
  for (const auto value : values) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFFu));
  }
  return out;
}

class TempFile {
public:
  TempFile() {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    path_ = std::filesystem::temp_directory_path() /
            ("radicle_c_api_seq_" + std::to_string(id) + ".seq");
  }

  ~TempFile() {
    std::error_code error;
    std::filesystem::remove(path_, error);
  }

  const std::filesystem::path& path() const { return path_; }

  void write(const std::vector<std::uint8_t>& data) const {
    std::ofstream stream(path_, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  }

private:
  std::filesystem::path path_;
};

}

TEST(CApiSeq, ReportsEntriesAndRoundTrips) {
  const auto input = bytes({0x07000800u, 0x07000802u, 0x01001733u});
  radicle_seq* seq = nullptr;
  ASSERT_EQ(radicle_seq_parse(input.data(), input.size(), &seq), RADICLE_STATUS_OK)
      << radicle_last_error();

  size_t count = 0;
  ASSERT_EQ(radicle_seq_entry_count(seq, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 3u);

  const std::uint32_t expected[] = {0x07000800u, 0x07000802u, 0x01001733u};
  for (size_t index = 0; index < count; ++index) {
    std::uint32_t form_id = 0;
    ASSERT_EQ(radicle_seq_entry_form_id(seq, index, &form_id), RADICLE_STATUS_OK);
    EXPECT_EQ(form_id, expected[index]);
  }

  uint8_t* written = nullptr;
  size_t written_size = 0;
  ASSERT_EQ(radicle_seq_write_bytes(seq, &written, &written_size), RADICLE_STATUS_OK);
  ASSERT_EQ(written_size, input.size());
  ASSERT_NE(written, nullptr);
  EXPECT_EQ(std::memcmp(written, input.data(), input.size()), 0);
  radicle_free_bytes(written);

  radicle_seq_destroy(seq);
}

TEST(CApiSeq, EmptyInputIsAnEmptyList) {
  radicle_seq* seq = nullptr;
  ASSERT_EQ(radicle_seq_parse(nullptr, 0, &seq), RADICLE_STATUS_OK) << radicle_last_error();

  size_t count = 1;
  ASSERT_EQ(radicle_seq_entry_count(seq, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0u);

  uint8_t* written = reinterpret_cast<uint8_t*>(1);
  size_t written_size = 1;
  ASSERT_EQ(radicle_seq_write_bytes(seq, &written, &written_size), RADICLE_STATUS_OK);
  EXPECT_EQ(written, nullptr);
  EXPECT_EQ(written_size, 0u);

  radicle_seq_destroy(seq);
}

TEST(CApiSeq, ReadsFromFileAndRoundTrips) {
  const TempFile file;
  const auto input = bytes({0x00000010u, 0x0000000Fu});
  file.write(input);

  radicle_seq* seq = nullptr;
  ASSERT_EQ(radicle_seq_read_file(file.path().string().c_str(), &seq), RADICLE_STATUS_OK)
      << radicle_last_error();

  uint8_t* written = nullptr;
  size_t written_size = 0;
  ASSERT_EQ(radicle_seq_write_bytes(seq, &written, &written_size), RADICLE_STATUS_OK);
  ASSERT_EQ(written_size, input.size());
  EXPECT_EQ(std::memcmp(written, input.data(), input.size()), 0);
  radicle_free_bytes(written);

  radicle_seq_destroy(seq);
}

TEST(CApiSeq, PartialEntryReturnsParseError) {
  const std::vector<std::uint8_t> input(6, 0x41);
  radicle_seq* seq = nullptr;
  EXPECT_EQ(radicle_seq_parse(input.data(), input.size(), &seq), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(seq, nullptr);
  EXPECT_NE(std::strlen(radicle_last_error()), 0u);
}

TEST(CApiSeq, MissingFileReturnsIoError) {
  radicle_seq* seq = nullptr;
  EXPECT_EQ(radicle_seq_read_file("radicle_no_such_directory/no_such_file.seq", &seq),
            RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(seq, nullptr);
  EXPECT_NE(std::strlen(radicle_last_error()), 0u);
}

TEST(CApiSeq, NullArgumentsReturnInvalidArgument) {
  const auto input = bytes({0x07000800u});
  radicle_seq* seq = nullptr;
  size_t count = 0;
  std::uint32_t form_id = 0;
  uint8_t* out_bytes = nullptr;
  size_t out_size = 0;

  EXPECT_EQ(radicle_seq_parse(nullptr, input.size(), &seq), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_seq_parse(input.data(), input.size(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_seq_read_file(nullptr, &seq), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_seq_entry_count(nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_seq_entry_form_id(nullptr, 0, &form_id), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_seq_write_bytes(nullptr, &out_bytes, &out_size), RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_seq_destroy(nullptr);

  ASSERT_EQ(radicle_seq_parse(input.data(), input.size(), &seq), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_seq_entry_count(seq, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_seq_entry_form_id(seq, 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_seq_write_bytes(seq, nullptr, &out_size), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_seq_destroy(seq);
}

TEST(CApiSeq, OutOfRangeIndexReturnsInvalidArgument) {
  const auto input = bytes({0x07000800u});
  radicle_seq* seq = nullptr;
  ASSERT_EQ(radicle_seq_parse(input.data(), input.size(), &seq), RADICLE_STATUS_OK);

  size_t count = 0;
  ASSERT_EQ(radicle_seq_entry_count(seq, &count), RADICLE_STATUS_OK);

  std::uint32_t form_id = 0xFFFFFFFFu;
  EXPECT_EQ(radicle_seq_entry_form_id(seq, count, &form_id), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(form_id, 0u);

  radicle_seq_destroy(seq);
}
}  // namespace part_test_c_api_seq
