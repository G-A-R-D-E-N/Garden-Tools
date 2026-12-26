#include "esm_test_helpers.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/archive/ba2.hpp"
#include "fo4/c_api_env.h"
#include "fo4/c_api_materials.h"
#include "fo4/environment/material_swap.hpp"
#include "fo4/environment/strings.hpp"
#include "fo4/localization/strings.hpp"
#include <cctype>
#include <chrono>
#include <filesystem>
#include <fstream>

namespace sec_test_environment_strings {
using fo4::test::esm::sig; using fo4::test::esm::u32_bytes; using fo4::test::esm::zstr;
namespace {
struct Sub {
  std::string signature;
  std::vector<std::byte> data;
};
struct Rec {
  std::string signature;
  std::uint32_t form_id{0};
  std::vector<Sub> subrecords;
};
std::vector<std::byte> bytes_of(std::string_view text) {
  std::vector<std::byte> out;
  for (const char ch : text) out.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  return out;
}
std::vector<std::byte> make_plugin(std::uint32_t tes4_flags, const std::vector<std::string>& masters, const std::vector<Rec>& records) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", tes4_flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(records.size()));
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto& master : masters) {
    fo4::test::write_subrecord(out, "MAST", zstr(master));
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  for (const auto& record : records) {
    const auto group = fo4::test::begin_group(out, record.signature, 0);
    const auto header = fo4::test::begin_record(out, record.signature, 0, record.form_id);
    for (const auto& sub : record.subrecords) fo4::test::write_subrecord(out, sub.signature, sub.data);
    fo4::test::end_record(out, header);
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}
fo4::localization::LocalizedStringTable table(fo4::localization::StringTableKind kind, std::vector<std::pair<std::uint32_t, std::string>> rows) {
  fo4::localization::LocalizedStringTable out;
  out.kind = kind;
  for (auto& [id, text] : rows) out.entries.push_back({id, bytes_of(text)});
  return out;
}
class StringsEnvironmentTest : public ::testing::Test {
protected:
  void SetUp() override {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    root_ = std::filesystem::temp_directory_path() / ("radicle_strings_" + std::to_string(id));
    strings_ = root_ / "Strings";
    std::filesystem::create_directories(strings_);
    paths_ = {
        write("Base.esm", make_plugin(0x81, {}, {{"WRLD", 0x800, {{"FULL", u32_bytes(0x10)}}}, {"NPC_", 0x801, {{"FULL", u32_bytes(0x99)}}},
                                       {"ARMO", 0x802, {{"FULL", u32_bytes(0x10)}, {"DESC", u32_bytes(0x20)}}},
                                       {"STAT", 0x803, {{"FULL", u32_bytes(0x1)}, {"EDID", zstr("Bad")}}}})),
        write("Patch.esp", make_plugin(0x80, {"Base.esm"}, {{"WRLD", 0x800, {{"FULL", u32_bytes(0x11)}}}})), write("Inline.esp", make_plugin(0, {"Base.esm"},
                                        {{"NPC_", 0x801, {{"FULL", zstr("Inline Name")}}}, {"STAT", 0x01000900, {{"EDID", zstr("NoName")}}}})), };
    using fo4::localization::StringTableKind;
    fo4::localization::write_string_table_file( table(StringTableKind::strings, {{0x10, "Commonwealth"}}), strings_ / "base_EN.strings");
    fo4::localization::write_string_table_file( table(StringTableKind::dlstrings, {{0x20, "Caf\xE9 armor"}}), strings_ / "Base_en.DLSTRINGS");
    fo4::localization::write_string_table_file( table(StringTableKind::strings, {{0x10, "Commonwealth (de)"}}), strings_ / "Base_de.STRINGS");
    fo4::localization::write_string_table_file( table(StringTableKind::strings, {{0x11, "Patched Commonwealth"}}), strings_ / "Patch_en.STRINGS");
  }
  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }
  std::filesystem::path write(std::string_view name, const std::vector<std::byte>& bytes) {
    const auto path = root_ / std::string(name);
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.close();
    if (!stream) throw std::runtime_error("cannot write " + path.string());
    return path;
  }
  std::filesystem::path root_;
  std::filesystem::path strings_;
  std::vector<std::filesystem::path> paths_;
};
class AssetStringsTest : public StringsEnvironmentTest {
protected:
  void SetUp() override {
    StringsEnvironmentTest::SetUp();
    using fo4::localization::StringTableKind;
    mod_ = root_ / "ModB";
    std::filesystem::create_directories(mod_ / "Strings");
    fo4::localization::write_string_table_file(table(StringTableKind::strings, {{0x10, "Mod B world"}}), mod_ / "Strings" / "Base_en.STRINGS");
    fo4::localization::write_string_table_file(table(StringTableKind::strings, {{0x11, "Mod B patch"}}), mod_ / "Strings" / "Patch_en.STRINGS");
    fo4::archive::Ba2GeneralArchive archive;
    const auto add = [&](std::string_view path, StringTableKind kind, std::uint32_t id, std::string_view text) {
      fo4::archive::Ba2GeneralEntry entry;
      entry.path = std::string(path);
      entry.chunks.push_back(fo4::archive::make_stored_ba2_chunk( fo4::localization::write_string_table(table(kind, {{id, std::string(text)}}))));
      archive.entries.push_back(std::move(entry));
    };
    add("Strings\\Patch_fr.STRINGS", StringTableKind::strings, 0x11, "Patched French");
    add("Strings\\Base_en.ILSTRINGS", StringTableKind::ilstrings, 0x30, "Archived il");
    add("Strings\\Base_en.STRINGS", StringTableKind::strings, 0x10, "Archived world");
    archive_ = root_ / "Assets - Main.ba2";
    fo4::archive::write_ba2_general_file(archive, archive_);
  }
  fo4::archive::AssetResolver open() const {
    const std::vector<std::filesystem::path> roots{mod_, root_};
    const std::vector<std::filesystem::path> archives{archive_};
    return fo4::archive::AssetResolver::open_roots(roots, archives);
  }
  std::filesystem::path mod_;
  std::filesystem::path archive_;
};
fo4::FormKey key(std::string_view plugin, std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename(plugin), fo4::LocalFormId{local}};
}
}  // namespace
TEST(StringSource, FollowsXEditFieldRules) {
  using fo4::env::StringSource;
  EXPECT_EQ(fo4::env::string_source(sig("ARMO"), sig("DESC")), StringSource::dl);
  EXPECT_EQ(fo4::env::string_source(sig("LSCR"), sig("DESC")), StringSource::normal);
  EXPECT_EQ(fo4::env::string_source(sig("QUST"), sig("CNAM")), StringSource::dl);
  EXPECT_EQ(fo4::env::string_source(sig("BOOK"), sig("CNAM")), StringSource::dl);
  EXPECT_EQ(fo4::env::string_source(sig("NPC_"), sig("CNAM")), StringSource::normal);
  EXPECT_EQ(fo4::env::string_source(sig("INFO"), sig("NAM1")), StringSource::il);
  EXPECT_EQ(fo4::env::string_source(sig("INFO"), sig("RNAM")), StringSource::normal);
  EXPECT_EQ(fo4::env::string_source(sig("WRLD"), sig("FULL")), StringSource::normal);
  EXPECT_EQ(fo4::env::string_source_extension(StringSource::il), "ILSTRINGS");
}
TEST_F(StringsEnvironmentTest, LoadsTablesPerPluginAndLanguage) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto tables = fo4::env::StringTables::load(env, strings_, "en");
  using fo4::env::StringSource;
  ASSERT_NE(tables.table_path(0, StringSource::normal), nullptr);
  EXPECT_EQ(tables.table_path(0, StringSource::normal)->filename(), "base_EN.strings");
  EXPECT_NE(tables.table_path(0, StringSource::dl), nullptr);
  EXPECT_EQ(tables.table_path(0, StringSource::il), nullptr);
  EXPECT_EQ(tables.table_path(2, StringSource::normal), nullptr);
  EXPECT_EQ(tables.table_path(9, StringSource::normal), nullptr);
  EXPECT_EQ(tables.lookup(0, StringSource::normal, 0x10), std::optional<std::string_view>{"Commonwealth"});
  EXPECT_EQ(tables.lookup(0, StringSource::dl, 0x20), std::optional<std::string_view>{"Caf\xE9 armor"});
  EXPECT_FALSE(tables.lookup(0, StringSource::dl, 0x10).has_value());
  EXPECT_FALSE(tables.lookup(1, StringSource::normal, 0x10).has_value());
  const auto german = fo4::env::StringTables::load(env, strings_, "de");
  EXPECT_EQ(german.lookup(0, StringSource::normal, 0x10), std::optional<std::string_view>{"Commonwealth (de)"});
  EXPECT_FALSE(german.lookup(1, StringSource::normal, 0x11).has_value());
}
TEST_F(StringsEnvironmentTest, ResolvesNamesInTheOwningPluginsTable) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto tables = fo4::env::StringTables::load(env, strings_, "en");
  const auto world = env.versions(key("Base.esm", 0x800));
  ASSERT_EQ(world.size(), 2u);
  EXPECT_EQ(tables.resolve_name(env, world[0]), std::optional<std::string_view>{"Commonwealth"});
  EXPECT_EQ(tables.resolve_name(env, world[1]), std::optional<std::string_view>{"Patched Commonwealth"});
  EXPECT_EQ(tables.resolve_name(env, *env.winner(key("Base.esm", 0x801))), std::optional<std::string_view>{"Inline Name"});
  EXPECT_FALSE(tables.resolve_name(env, env.versions(key("Base.esm", 0x801))[0]).has_value());
  EXPECT_FALSE(tables.resolve_name(env, *env.winner(key("Base.esm", 0x803))).has_value());
  EXPECT_FALSE(tables.resolve_name(env, *env.winner(key("Inline.esp", 0x900))).has_value());
}
TEST_F(StringsEnvironmentTest, PluginTablesResolveLooseThenArchivesAndSkipNonLocalized) {
  const auto env = fo4::env::Environment::load(paths_);
  const std::vector<std::filesystem::path> dirs{strings_};
  const auto base = fo4::env::load_plugin_string_tables(dirs, env.plugin(0), "en");
  ASSERT_EQ(base.size(), 2u);
  EXPECT_EQ(base[0].source, fo4::env::StringSource::normal);
  EXPECT_TRUE(base[0].archive.empty());
  EXPECT_EQ(base[0].path.filename(), "base_EN.strings");
  EXPECT_EQ(base[1].source, fo4::env::StringSource::dl);
  fo4::archive::Ba2GeneralEntry entry;
  entry.path = "Strings\\Patch_fr.STRINGS";
  entry.chunks.push_back(fo4::archive::make_stored_ba2_chunk(fo4::localization::write_string_table(
      table(fo4::localization::StringTableKind::strings, {{0x11, "Patched French"}}))));
  fo4::archive::Ba2GeneralArchive archive;
  archive.entries.push_back(std::move(entry));
  fo4::archive::write_ba2_general_file(archive, root_ / "Patch - Main.ba2");
  const std::vector<std::filesystem::path> archives{root_ / "Patch - Main.ba2"};
  const auto assets = fo4::archive::AssetResolver::open(root_, archives);
  const auto french = fo4::env::load_plugin_string_tables(dirs, env.plugin(1), "fr", &assets);
  ASSERT_EQ(french.size(), 1u);
  EXPECT_EQ(french[0].archive, "Patch - Main.ba2");
  EXPECT_EQ(french[0].path.filename(), "Patch_fr.STRINGS");
  EXPECT_EQ(french[0].table.entries.size(), 1u);
  EXPECT_TRUE(fo4::env::load_plugin_string_tables(dirs, env.plugin(1), "fr").empty());
  fo4::localization::write_string_table_file( table(fo4::localization::StringTableKind::strings, {{0x10, "Inline"}}), strings_ / "Inline_en.STRINGS");
  EXPECT_TRUE(fo4::env::load_plugin_string_tables(dirs, env.plugin(2), "en").empty());
}
// Detects: allocation snapshots must retain the exact bytes parsed from loose and archive-backed tables when either source later changes.
TEST_F(StringsEnvironmentTest, PluginTableSnapshotsRetainParsedLooseAndArchiveBytes) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto archived_bytes = fo4::localization::write_string_table( table(fo4::localization::StringTableKind::ilstrings, {{0x30, "Archive original"}}));
  fo4::archive::Ba2GeneralEntry entry;
  entry.path = "Strings\\Base_en.ILSTRINGS";
  entry.chunks.push_back(fo4::archive::make_stored_ba2_chunk(archived_bytes));
  fo4::archive::Ba2GeneralArchive archive;
  archive.entries.push_back(std::move(entry));
  const auto archive_path = root_ / "Base - Main.ba2";
  fo4::archive::write_ba2_general_file(archive, archive_path);
  const std::vector<std::filesystem::path> archives{archive_path};
  const auto assets = fo4::archive::AssetResolver::open(root_, archives);
  const std::vector<std::filesystem::path> dirs{strings_};
  const auto snapshots = fo4::env::load_plugin_string_table_snapshots(dirs, env.plugin(0), "en", &assets);
  ASSERT_EQ(snapshots.size(), 3u);
  const auto original_loose = snapshots[0].bytes;
  EXPECT_EQ(fo4::localization::read_string_table(original_loose, fo4::localization::StringTableKind::strings) .entries[0].text, bytes_of("Commonwealth"));
  EXPECT_EQ(snapshots[2].bytes, archived_bytes);
  EXPECT_EQ(snapshots[2].resolved.archive, "Base - Main.ba2");
  fo4::localization::write_string_table_file( table(fo4::localization::StringTableKind::strings, {{0x10, "Changed"}}), strings_ / "base_EN.strings");
  EXPECT_EQ(snapshots[0].bytes, original_loose);
  EXPECT_EQ(snapshots[0].resolved.table.entries[0].text, bytes_of("Commonwealth"));
}
TEST_F(StringsEnvironmentTest, PluginTablesPreferTheEarliestDirectoryAndFallBackToLaterOnes) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto second = root_ / "Strings2";
  std::filesystem::create_directories(second);
  using fo4::localization::StringTableKind;
  fo4::localization::write_string_table_file(table(StringTableKind::strings, {{0x10, "Second"}}), second / "Base_en.STRINGS");
  fo4::localization::write_string_table_file(table(StringTableKind::ilstrings, {{0x30, "Only second"}}), second / "Base_en.ILSTRINGS");
  const std::vector<std::filesystem::path> strings_first{strings_, second};
  const auto first = fo4::env::load_plugin_string_tables(strings_first, env.plugin(0), "en");
  ASSERT_EQ(first.size(), 3u);
  EXPECT_EQ(first[0].source, fo4::env::StringSource::normal);
  EXPECT_EQ(first[0].path.parent_path(), strings_);
  EXPECT_EQ(first[0].table.entries[0].text, bytes_of("Commonwealth"));
  EXPECT_EQ(first[1].source, fo4::env::StringSource::dl);
  EXPECT_EQ(first[1].path.parent_path(), strings_);
  EXPECT_EQ(first[2].source, fo4::env::StringSource::il);
  EXPECT_EQ(first[2].path.parent_path(), second);
  const std::vector<std::filesystem::path> second_first{second, strings_};
  const auto reversed = fo4::env::load_plugin_string_tables(second_first, env.plugin(0), "en");
  ASSERT_EQ(reversed.size(), 3u);
  EXPECT_EQ(reversed[0].path.parent_path(), second);
  EXPECT_EQ(reversed[0].table.entries[0].text, bytes_of("Second"));
  EXPECT_EQ(reversed[1].path.parent_path(), strings_);
  EXPECT_EQ(reversed[2].path.parent_path(), second);
}
TEST_F(StringsEnvironmentTest, LooseTableShadowsAnArchiveCopyOfTheSameName) {
  const auto env = fo4::env::Environment::load(paths_);
  fo4::archive::Ba2GeneralEntry entry;
  entry.path = "Strings\\Base_en.STRINGS";
  entry.chunks.push_back(fo4::archive::make_stored_ba2_chunk(fo4::localization::write_string_table(
      table(fo4::localization::StringTableKind::strings, {{0x10, "Archived"}}))));
  fo4::archive::Ba2GeneralArchive archive;
  archive.entries.push_back(std::move(entry));
  fo4::archive::write_ba2_general_file(archive, root_ / "Shadow - Main.ba2");
  const std::vector<std::filesystem::path> archives{root_ / "Shadow - Main.ba2"};
  const auto assets = fo4::archive::AssetResolver::open(root_, archives);
  const std::vector<std::filesystem::path> loose_dirs{strings_};
  const auto loose = fo4::env::load_plugin_string_tables(loose_dirs, env.plugin(0), "en", &assets);
  ASSERT_FALSE(loose.empty());
  EXPECT_TRUE(loose[0].archive.empty());
  EXPECT_EQ(loose[0].path.filename(), "base_EN.strings");
  EXPECT_EQ(loose[0].table.entries[0].text, bytes_of("Commonwealth"));
  const std::vector<std::filesystem::path> none;
  const auto archived = fo4::env::load_plugin_string_tables(none, env.plugin(0), "en", &assets);
  ASSERT_EQ(archived.size(), 1u);
  EXPECT_EQ(archived[0].archive, "Shadow - Main.ba2");
  EXPECT_EQ(archived[0].table.entries[0].text, bytes_of("Archived"));
}
TEST_F(AssetStringsTest, LoadFromAssetsTakesEachTableFromTheHighestRootThenArchives) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto assets = open();
  const auto tables = fo4::env::StringTables::load_from_assets(env, "en", assets);
  using fo4::env::StringSource;
  EXPECT_EQ(tables.language(), "en");
  ASSERT_NE(tables.table_path(0, StringSource::normal), nullptr);
  EXPECT_EQ(tables.table_path(0, StringSource::normal)->parent_path().parent_path(), mod_);
  EXPECT_EQ(tables.lookup(0, StringSource::normal, 0x10), std::optional<std::string_view>{"Mod B world"});
  ASSERT_NE(tables.table_path(0, StringSource::dl), nullptr);
  EXPECT_EQ(tables.table_path(0, StringSource::dl)->parent_path().parent_path(), root_);
  EXPECT_EQ(tables.lookup(0, StringSource::dl, 0x20), std::optional<std::string_view>{"Caf\xE9 armor"});
  ASSERT_NE(tables.table_path(0, StringSource::il), nullptr);
  EXPECT_EQ(tables.table_path(0, StringSource::il)->filename(), "Base_en.ILSTRINGS");
  EXPECT_EQ(tables.lookup(0, StringSource::il, 0x30), std::optional<std::string_view>{"Archived il"});
  EXPECT_EQ(tables.lookup(1, StringSource::normal, 0x11), std::optional<std::string_view>{"Mod B patch"});
  EXPECT_EQ(tables.table_path(1, StringSource::dl), nullptr);
  EXPECT_EQ(tables.table_path(1, StringSource::il), nullptr);
  EXPECT_FALSE(tables.lookup(1, StringSource::dl, 0x20).has_value());
  EXPECT_EQ(tables.table_path(2, StringSource::normal), nullptr);
  const auto world = env.versions(key("Base.esm", 0x800));
  ASSERT_EQ(world.size(), 2u);
  EXPECT_EQ(tables.resolve_name(env, world[0]), std::optional<std::string_view>{"Mod B world"});
  EXPECT_EQ(tables.resolve_name(env, world[1]), std::optional<std::string_view>{"Mod B patch"});
}
TEST_F(AssetStringsTest, LoadFromAssetsRootOrderDecidesTheWinner) {
  const auto env = fo4::env::Environment::load(paths_);
  const std::vector<std::filesystem::path> roots{root_, mod_};
  const std::vector<std::filesystem::path> archives{archive_};
  const auto assets = fo4::archive::AssetResolver::open_roots(roots, archives);
  const auto tables = fo4::env::StringTables::load_from_assets(env, "en", assets);
  EXPECT_EQ(tables.lookup(0, fo4::env::StringSource::normal, 0x10), std::optional<std::string_view>{"Commonwealth"});
  EXPECT_EQ(tables.lookup(1, fo4::env::StringSource::normal, 0x11), std::optional<std::string_view>{"Patched Commonwealth"});
}
TEST_F(AssetStringsTest, LoadFromAssetsLooseBeatsAnArchiveCopyAndLanguagesStaySeparate) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto assets = open();
  using fo4::env::StringSource;
  const auto english = fo4::env::StringTables::load_from_assets(env, "en", assets);
  EXPECT_EQ(english.lookup(0, StringSource::normal, 0x10), std::optional<std::string_view>{"Mod B world"});
  const auto german = fo4::env::StringTables::load_from_assets(env, "de", assets);
  EXPECT_EQ(german.language(), "de");
  EXPECT_EQ(german.lookup(0, StringSource::normal, 0x10), std::optional<std::string_view>{"Commonwealth (de)"});
  EXPECT_EQ(german.table_path(0, StringSource::dl), nullptr);
  EXPECT_EQ(german.table_path(1, StringSource::normal), nullptr);
  const auto french = fo4::env::StringTables::load_from_assets(env, "fr", assets);
  ASSERT_NE(french.table_path(1, StringSource::normal), nullptr);
  EXPECT_EQ(french.table_path(1, StringSource::normal)->filename(), "Patch_fr.STRINGS");
  EXPECT_EQ(french.lookup(1, StringSource::normal, 0x11), std::optional<std::string_view>{"Patched French"});
  EXPECT_EQ(french.table_path(0, StringSource::normal), nullptr);
  const auto none = fo4::env::StringTables::load_from_assets(env, "ja", assets);
  EXPECT_EQ(none.table_path(0, StringSource::normal), nullptr);
  EXPECT_EQ(none.table_path(1, StringSource::normal), nullptr);
}
TEST_F(AssetStringsTest, LoadFromAssetsWithNoRootsOrArchivesYieldsNoTables) {
  const auto env = fo4::env::Environment::load(paths_);
  const std::vector<std::filesystem::path> roots{root_ / "Nope"};
  const std::vector<std::filesystem::path> archives;
  const auto assets = fo4::archive::AssetResolver::open_roots(roots, archives);
  const auto tables = fo4::env::StringTables::load_from_assets(env, "en", assets);
  EXPECT_EQ(tables.table_path(0, fo4::env::StringSource::normal), nullptr);
  EXPECT_FALSE(tables.resolve_name(env, env.versions(key("Base.esm", 0x800))[0]).has_value());
}
TEST_F(AssetStringsTest, LoadFromAssetsRejectsBadLanguagesAndMalformedTables) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto assets = open();
  for (const auto* language : {"", "../en", "e n"}) {
    EXPECT_THROW(fo4::env::StringTables::load_from_assets(env, language, assets), fo4::env::EnvironmentError) << language;
  }
  write("ModB/Strings/Base_en.ILSTRINGS", {std::byte{1}, std::byte{0}});
  EXPECT_THROW(fo4::env::StringTables::load_from_assets(env, "en", assets), fo4::env::EnvironmentError);
  EXPECT_NO_THROW(fo4::env::StringTables::load_from_assets(env, "de", assets));
}
TEST_F(AssetStringsTest, DirectoryLoadIgnoresTheResolversLooseRoots) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto assets = open();
  const auto tables = fo4::env::StringTables::load(env, strings_, "en", &assets);
  using fo4::env::StringSource;
  EXPECT_EQ(tables.lookup(0, StringSource::normal, 0x10), std::optional<std::string_view>{"Commonwealth"});
  EXPECT_EQ(tables.lookup(1, StringSource::normal, 0x11), std::optional<std::string_view>{"Patched Commonwealth"});
  EXPECT_EQ(tables.lookup(0, StringSource::il, 0x30), std::optional<std::string_view>{"Archived il"});
}
TEST_F(StringsEnvironmentTest, MissingDirectoryYieldsNoTables) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto tables = fo4::env::StringTables::load(env, root_ / "Nope", "en");
  EXPECT_EQ(tables.table_path(0, fo4::env::StringSource::normal), nullptr);
  EXPECT_FALSE(tables.resolve_name(env, env.versions(key("Base.esm", 0x800))[0]).has_value());
}
TEST_F(StringsEnvironmentTest, AStringsPathThatIsNotADirectoryIsReportedNotTreatedAsAbsent) {
  const auto env = fo4::env::Environment::load(paths_);
  EXPECT_THROW(fo4::env::StringTables::load(env, paths_.front(), "en"), fo4::env::EnvironmentError);
}
TEST_F(StringsEnvironmentTest, RejectsMalformedTablesAndLanguages) {
  const auto env = fo4::env::Environment::load(paths_);
  EXPECT_THROW(fo4::env::StringTables::load(env, strings_, ""), fo4::env::EnvironmentError);
  EXPECT_THROW(fo4::env::StringTables::load(env, strings_, "../en"), fo4::env::EnvironmentError);
  write("Strings/Base_en.ILSTRINGS", {std::byte{1}, std::byte{0}});
  EXPECT_THROW(fo4::env::StringTables::load(env, strings_, "en"), fo4::env::EnvironmentError);
  EXPECT_NO_THROW(fo4::env::StringTables::load(env, strings_, "de"));
}
TEST_F(StringsEnvironmentTest, PluginTablesRejectBadLanguagesAndMalformedTables) {
  const auto env = fo4::env::Environment::load(paths_);
  const std::vector<std::filesystem::path> dirs{strings_};
  for (const auto* language : {"", "../en", "e n"}) {
    EXPECT_THROW(fo4::env::load_plugin_string_tables(dirs, env.plugin(0), language), fo4::env::EnvironmentError) << language;
  }
  write("Strings/Base_en.ILSTRINGS", {std::byte{1}, std::byte{0}});
  try {
    fo4::env::load_plugin_string_tables(dirs, env.plugin(0), "en");
    ADD_FAILURE() << "malformed table loaded";
  } catch (const fo4::env::EnvironmentError& error) { EXPECT_NE(std::string_view(error.what()).find("malformed string table"), std::string_view::npos); }
  EXPECT_NO_THROW(fo4::env::load_plugin_string_tables(dirs, env.plugin(0), "de"));
}
TEST_F(StringsEnvironmentTest, HandlesNonAnsiFileNames) {
  const auto env = fo4::env::Environment::load(paths_);
  const std::u16string japanese{0x30C9, 0x30AD, 0x30E5, 0x30E1, 0x30F3, 0x30C8, '.', 't', 'x', 't'};
  std::ofstream(strings_ / std::filesystem::path(japanese)) << "x";
  const auto tables = fo4::env::StringTables::load(env, strings_, "en");
  EXPECT_EQ(tables.lookup(0, fo4::env::StringSource::normal, 0x10), std::optional<std::string_view>{"Commonwealth"});
  const auto cyrillic = root_ / std::filesystem::path(std::u16string{0x0421, 0x0442, 0x0440, 0x043E, 0x043A, 0x0438});
  std::filesystem::create_directories(cyrillic);
  std::ofstream(cyrillic / "Base_en.STRINGS", std::ios::binary) << '\x01';
  try {
    fo4::env::StringTables::load(env, cyrillic, "en");
    ADD_FAILURE() << "malformed table loaded";
  } catch (const fo4::env::EnvironmentError& error) {
    EXPECT_NE(std::string_view(error.what()).find("\xD0\xA1\xD1\x82\xD1\x80\xD0\xBE\xD0\xBA\xD0\xB8"), std::string_view::npos);
  }
}
TEST_F(StringsEnvironmentTest, CApiResolvesStrings) {
  std::vector<std::string> utf8;
  for (const auto& path : paths_) utf8.push_back(path.string());
  std::vector<const char*> raw;
  for (const auto& path : utf8) raw.push_back(path.c_str());
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(raw.data(), raw.size(), &env), RADICLE_STATUS_OK);
  radicle_string_source source{};
  EXPECT_EQ(radicle_string_source_for("INFO", "NAM1", &source), RADICLE_STATUS_OK);
  EXPECT_EQ(source, RADICLE_STRING_SOURCE_IL);
  EXPECT_EQ(radicle_string_source_for("INFO", "NAM", &source), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_strings* strings = nullptr;
  EXPECT_EQ(radicle_strings_load_with_assets(env, strings_.string().c_str(), "e/n", nullptr, &strings), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(strings, nullptr);
  ASSERT_EQ(radicle_strings_load_with_assets(env, strings_.string().c_str(), "en", nullptr, &strings), RADICLE_STATUS_OK);
  const char* path = nullptr;
  ASSERT_EQ(radicle_strings_table_path(strings, 0, RADICLE_STRING_SOURCE_DL, &path), RADICLE_STATUS_OK);
  EXPECT_EQ(std::filesystem::path(path).filename(), "Base_en.DLSTRINGS");
  EXPECT_EQ(radicle_strings_table_path(strings, 2, RADICLE_STRING_SOURCE_NORMAL, &path), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(path, nullptr);
  EXPECT_EQ(radicle_strings_table_path(strings, 3, RADICLE_STRING_SOURCE_NORMAL, &path), RADICLE_STATUS_INVALID_ARGUMENT);
  const char* text = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_strings_lookup(strings, 0, RADICLE_STRING_SOURCE_DL, 0x20, &text, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(std::string_view(text, size), "Caf\xE9 armor");
  EXPECT_EQ(text[size], '\0');
  EXPECT_EQ(radicle_strings_lookup(strings, 0, RADICLE_STRING_SOURCE_NORMAL, 0x99, &text, &size), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(text, nullptr);
  EXPECT_EQ(radicle_strings_lookup(strings, 0, static_cast<radicle_string_source>(7), 0x20, &text, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  const radicle_record* world = nullptr;
  ASSERT_EQ(radicle_env_winner(env, {"Base.esm", 0x800}, &world), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_strings_resolve_name(strings, world, &text, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(std::string_view(text, size), "Patched Commonwealth");
  const radicle_record* unnamed = nullptr;
  ASSERT_EQ(radicle_env_winner(env, {"Inline.esp", 0x900}, &unnamed), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_strings_resolve_name(strings, unnamed, &text, nullptr), RADICLE_STATUS_NOT_FOUND);
  radicle_strings_destroy(strings);
  radicle_env_destroy(env);
}
TEST_F(AssetStringsTest, CApiLoadsStringsFromAssets) {
  std::vector<std::string> utf8;
  for (const auto& path : paths_) utf8.push_back(path.string());
  std::vector<const char*> raw;
  for (const auto& path : utf8) raw.push_back(path.c_str());
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(raw.data(), raw.size(), &env), RADICLE_STATUS_OK);
  const auto mod = mod_.string();
  const auto root = root_.string();
  const auto archive = archive_.string();
  const char* roots[] = {mod.c_str(), root.c_str()};
  const char* archives[] = {archive.c_str()};
  radicle_assets* assets = nullptr;
  ASSERT_EQ(radicle_assets_open_roots(roots, 2, archives, 1, &assets), RADICLE_STATUS_OK);
  radicle_strings* strings = nullptr;
  EXPECT_EQ(radicle_strings_load_from_assets(nullptr, "en", assets, &strings), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_strings_load_from_assets(env, nullptr, assets, &strings), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_strings_load_from_assets(env, "en", nullptr, &strings), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_strings_load_from_assets(env, "en", assets, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_strings_load_with_assets(env, nullptr, "en", assets, &strings), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_strings_load_from_assets(env, "e/n", assets, &strings), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(strings, nullptr);
  ASSERT_EQ(radicle_strings_load_from_assets(env, "en", assets, &strings), RADICLE_STATUS_OK);
  const char* text = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_strings_lookup(strings, 0, RADICLE_STRING_SOURCE_NORMAL, 0x10, &text, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(std::string_view(text, size), "Mod B world");
  ASSERT_EQ(radicle_strings_lookup(strings, 0, RADICLE_STRING_SOURCE_IL, 0x30, &text, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(std::string_view(text, size), "Archived il");
  const char* path = nullptr;
  ASSERT_EQ(radicle_strings_table_path(strings, 0, RADICLE_STRING_SOURCE_DL, &path), RADICLE_STATUS_OK);
  EXPECT_EQ(std::filesystem::path(path).parent_path().parent_path(), root_);
  std::string dl_name = std::filesystem::path(path).filename().string();
  for (auto& ch : dl_name) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  EXPECT_EQ(dl_name, "base_en.dlstrings");
  EXPECT_EQ(radicle_strings_table_path(strings, 1, RADICLE_STRING_SOURCE_DL, &path), RADICLE_STATUS_NOT_FOUND);
  radicle_strings_destroy(strings);
  radicle_assets_destroy(assets);
  radicle_env_destroy(env);
}
}  // namespace sec_test_environment_strings

namespace sec_test_environment_material_swap {
using fo4::test::esm::zstr;
namespace {
struct Sub {
  std::string signature;
  std::vector<std::byte> data;
};
struct Rec {
  std::string signature;
  std::uint32_t form_id{0};
  std::vector<Sub> subrecords;
};
std::vector<std::byte> word(std::uint32_t value) {
  fo4::test::ByteWriter out;
  out.u32(value);
  return out.bytes;
}
std::vector<std::byte> real(float value) {
  fo4::test::ByteWriter out;
  out.f32(value);
  return out.bytes;
}
std::vector<std::byte> make_plugin(const std::vector<Rec>& records) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0x900, 1.0f, 0x1);
  for (const auto& record : records) {
    const auto group = fo4::test::begin_group(out, record.signature, 0);
    const auto header = fo4::test::begin_record(out, record.signature, 0, record.form_id);
    for (const auto& sub : record.subrecords) fo4::test::write_subrecord(out, sub.signature, sub.data);
    fo4::test::end_record(out, header);
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}
std::vector<Rec> fixture() {
  return {
      {"MSWP", 0x800, {{"EDID", zstr("RustSwap")}, {"FNAM", zstr("Props")},
        {"BNAM", zstr("Props\\Box.BGSM")}, {"SNAM", zstr("Props\\BoxRust.BGSM")}, {"CNAM", real(0.5f)},
        {"BNAM", zstr("Props\\Lid.BGSM")}, {"SNAM", zstr("Props\\LidRust.BGSM")}, {"BNAM", zstr("Props\\Hinge.BGSM")}}},
      {"MSWP", 0x801, {{"SNAM", zstr("Props\\Orphan.BGSM")}}}, {"MSWP", 0x802, {{"BNAM", zstr("Props\\Box.BGSM")}, {"CNAM", {std::byte{0}, std::byte{0}}}}},
      {"STAT", 0x810, {{"MODL", zstr("Props\\Box.nif")}, {"MODS", word(0x800)}}}, {"STAT", 0x811, {{"MODL", zstr("Props\\Box.nif")}}},
      {"STAT", 0x812, {{"MODS", word(0x800)}}}, {"ARMO", 0x820, {{"MOD2", zstr("Male.nif")}, {"MO2S", word(0x800)},
                       {"MOD4", zstr("Female.nif")}, {"MO4S", word(0x801)}}}, {"ARMO", 0x821, {{"MOD4", zstr("Female.nif")}, {"MO4S", word(0x801)}}},
      {"ARMO", 0x822, {{"MOD2", zstr("Male.nif")}, {"MODC", real(0.75f)}, {"MOD4", zstr("Female.nif")}, {"MODC", real(0.125f)}}},
      {"ARMO", 0x823, {{"MOD2", zstr("Male.nif")}, {"MOD4", zstr("Female.nif")}, {"MODC", real(0.125f)}}},
      {"ARMO", 0x824, {{"MOD4", zstr("Female.nif")}, {"MODC", real(0.125f)}}},
      {"STAT", 0x813, {{"MODL", zstr("Props\\Box.nif")}, {"MODC", real(0.25f)}, {"MODS", word(0x800)}}},
      {"STAT", 0x814, {{"MODL", zstr("Props\\Box.nif")}, {"MODC", {std::byte{0}, std::byte{0}}}}}, {"STAT", 0x815, {{"MODC", real(0.5f)}}},
      {"SCOL", 0x816, {{"MODL", zstr("SCOL\\Swaps.esm\\CM00000816.NIF")}, {"MODC", real(0.375f)}, {"MODS", word(0x800)}}},
      {"REFR", 0x830, {{"NAME", word(0x811)}, {"XMSP", word(0x800)}}}, {"REFR", 0x831, {{"NAME", word(0x810)}}},
      {"REFR", 0x832, {{"NAME", word(0x810)}, {"XMSP", word(0x800)}, {"XMSP", word(0x801)}}}, };
}
class MaterialSwapTest : public ::testing::Test {
protected:
  void SetUp() override {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    root_ = std::filesystem::temp_directory_path() / ("radicle_material_swap_" + std::to_string(id));
    std::filesystem::create_directories(root_);
    path_ = root_ / "Swaps.esm";
    const auto data = make_plugin(fixture());
    std::ofstream stream(path_, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  }
  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }
  std::filesystem::path root_;
  std::filesystem::path path_;
};
fo4::FormKey key(std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Swaps.esm"), fo4::LocalFormId{local}};
}
}  // namespace
TEST_F(MaterialSwapTest, DecodesSubstitutionsInOrder) {
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  const auto swap = fo4::env::decode_material_swap(env, *env.winner(key(0x800)));
  ASSERT_EQ(swap.size(), 3u);
  EXPECT_EQ(swap[0].original_material, "Props\\Box.BGSM");
  EXPECT_EQ(swap[0].replacement_material, std::optional<std::string_view>{"Props\\BoxRust.BGSM"});
  EXPECT_EQ(swap[0].color_remapping_index, std::optional<float>{0.5f});
  EXPECT_EQ(swap[1].replacement_material, std::optional<std::string_view>{"Props\\LidRust.BGSM"});
  EXPECT_FALSE(swap[1].color_remapping_index.has_value());
  EXPECT_EQ(swap[2].original_material, "Props\\Hinge.BGSM");
  EXPECT_FALSE(swap[2].replacement_material.has_value());
  EXPECT_THROW(fo4::env::decode_material_swap(env, *env.winner(key(0x801))), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_material_swap(env, *env.winner(key(0x802))), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_material_swap(env, *env.winner(key(0x810))), fo4::env::WorldDecodeError);
}
TEST_F(MaterialSwapTest, FindsReferenceAndModelSwaps) {
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  EXPECT_EQ(fo4::env::primary_model_material_swap(env, *env.winner(key(0x810))), key(0x800));
  EXPECT_FALSE(fo4::env::primary_model_material_swap(env, *env.winner(key(0x811))).has_value());
  EXPECT_FALSE(fo4::env::primary_model_material_swap(env, *env.winner(key(0x812))).has_value());
  EXPECT_EQ(fo4::env::primary_model_material_swap(env, *env.winner(key(0x820))), key(0x800));
  EXPECT_EQ(fo4::env::primary_model_material_swap(env, *env.winner(key(0x821))), key(0x801));
  EXPECT_EQ(fo4::env::placed_material_swap(env, *env.winner(key(0x830))), key(0x800));
  EXPECT_FALSE(fo4::env::placed_material_swap(env, *env.winner(key(0x831))).has_value());
  EXPECT_THROW(fo4::env::placed_material_swap(env, *env.winner(key(0x832))), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::placed_material_swap(env, *env.winner(key(0x810))), fo4::env::WorldDecodeError);
}
TEST_F(MaterialSwapTest, ReadsThePrimaryModelColorRemappingIndex) {
  const std::vector<std::filesystem::path> paths{path_};
  const auto env = fo4::env::Environment::load(paths);
  EXPECT_EQ(fo4::env::primary_model_color_remapping_index(env, *env.winner(key(0x813))), std::optional<float>{0.25f});
  EXPECT_FALSE(fo4::env::primary_model_color_remapping_index(env, *env.winner(key(0x810))).has_value());
  EXPECT_FALSE(fo4::env::primary_model_color_remapping_index(env, *env.winner(key(0x815))).has_value());
  EXPECT_EQ(fo4::env::primary_model_color_remapping_index(env, *env.winner(key(0x822))), std::optional<float>{0.75f});
  EXPECT_FALSE(fo4::env::primary_model_color_remapping_index(env, *env.winner(key(0x821))).has_value());
  EXPECT_FALSE(fo4::env::primary_model_color_remapping_index(env, *env.winner(key(0x823))).has_value());
  EXPECT_EQ(fo4::env::primary_model_color_remapping_index(env, *env.winner(key(0x824))), std::optional<float>{0.125f});
  EXPECT_THROW(fo4::env::primary_model_color_remapping_index(env, *env.winner(key(0x814))), fo4::env::WorldDecodeError);
  EXPECT_EQ(fo4::env::primary_model_material_swap(env, *env.winner(key(0x816))), key(0x800));
  EXPECT_EQ(fo4::env::primary_model_color_remapping_index(env, *env.winner(key(0x816))), std::optional<float>{0.375f});
}
TEST_F(MaterialSwapTest, CApiDecodesAndFrees) {
  const auto path = path_.string();
  const char* plugins[] = {path.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(plugins, 1, &env), RADICLE_STATUS_OK);
  const radicle_record* record = nullptr;
  ASSERT_EQ(radicle_env_winner(env, {"Swaps.esm", 0x800}, &record), RADICLE_STATUS_OK);
  radicle_material_swap* swap = nullptr;
  ASSERT_EQ(radicle_material_swap_decode(env, record, &swap), RADICLE_STATUS_OK);
  ASSERT_EQ(swap->substitution_count, 3u);
  EXPECT_STREQ(swap->substitutions[0].original_material, "Props\\Box.BGSM");
  EXPECT_STREQ(swap->substitutions[0].replacement_material, "Props\\BoxRust.BGSM");
  EXPECT_EQ(swap->substitutions[0].has_color_remapping_index, 1);
  EXPECT_EQ(swap->substitutions[2].replacement_material, nullptr);
  radicle_material_swap_free(swap);
  radicle_form_key out{};
  ASSERT_EQ(radicle_env_winner(env, {"Swaps.esm", 0x830}, &record), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_placed_reference_material_swap(env, record, &out), RADICLE_STATUS_OK);
  EXPECT_STREQ(out.plugin, "Swaps.esm");
  EXPECT_EQ(out.local_id, 0x800u);
  ASSERT_EQ(radicle_env_winner(env, {"Swaps.esm", 0x811}, &record), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_record_primary_model_material_swap(env, record, &out), RADICLE_STATUS_OK);
  EXPECT_EQ(out.plugin, nullptr);
  float index = 0.0f;
  ASSERT_EQ(radicle_env_winner(env, {"Swaps.esm", 0x813}, &record), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_record_primary_model_color_remapping_index(env, record, &index), RADICLE_STATUS_OK);
  EXPECT_EQ(index, 0.25f);
  ASSERT_EQ(radicle_env_winner(env, {"Swaps.esm", 0x811}, &record), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_record_primary_model_color_remapping_index(env, record, &index), RADICLE_STATUS_NOT_FOUND);
  ASSERT_EQ(radicle_env_winner(env, {"Swaps.esm", 0x814}, &record), RADICLE_STATUS_OK);
  EXPECT_NE(radicle_record_primary_model_color_remapping_index(env, record, &index), RADICLE_STATUS_OK);
  radicle_env_destroy(env);
}
}  // namespace sec_test_environment_material_swap
