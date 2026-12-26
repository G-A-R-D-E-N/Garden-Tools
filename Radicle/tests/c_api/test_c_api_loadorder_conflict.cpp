#include "c_api_test_common.hpp"
#include "fo4/c_api_conflict.h"
#include "fo4/c_api_loadorder.h"
#include "fo4/c_api_plugin_ops.h"
#include "plugin_bytes.hpp"
#include "temp_data_dir.hpp"

namespace part_test_c_api_loadorder {
namespace {

using fo4::test::TempDataDir;

std::vector<std::byte> bytes_of(const std::string& text) {
  std::vector<std::byte> bytes;
  for (const char ch : text) bytes.push_back(static_cast<std::byte>(ch));
  return bytes;
}

std::vector<std::string> take_strings(char** strings, std::size_t count) {
  std::vector<std::string> out;
  for (std::size_t i = 0; i < count; ++i) out.emplace_back(strings[i]);
  radicle_free_string_array(strings, count);
  return out;
}

}  // namespace

TEST(CApiLoadOrder, NullArgumentsAreInvalid) {
  char** rows = nullptr;
  std::size_t count = 0;
  EXPECT_EQ(radicle_plugin_list_read(nullptr, &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_list_read("plugins.txt", nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_list_read("plugins.txt", &rows, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_ccc_read(nullptr, &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_ccc_read("Fallout4.ccc", nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_ccc_read("Fallout4.ccc", &rows, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);

  char** findings = nullptr;
  std::size_t finding_count = 0;
  std::int32_t failed = 0;
  EXPECT_EQ(radicle_load_order_assemble(nullptr, nullptr, nullptr, RADICLE_OFFICIAL_TABLE_OG_NG, &rows, &count,
                                        &findings, &finding_count, &failed),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_load_order_assemble("Data", nullptr, nullptr, RADICLE_OFFICIAL_TABLE_OG_NG, &rows, &count,
                                        &findings, &finding_count, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiLoadOrder, MissingDataDirIsAnIoErrorAndOutputsAreZeroed) {
  TempDataDir data;
  char* sentinel_row = nullptr;
  char* sentinel_finding = nullptr;
  char** rows = &sentinel_row;
  std::size_t count = 99;
  char** findings = &sentinel_finding;
  std::size_t finding_count = 99;
  std::int32_t failed = 7;
  const auto path = (data.path() / "missing").string();
  EXPECT_EQ(radicle_load_order_assemble(path.c_str(), nullptr, nullptr, RADICLE_OFFICIAL_TABLE_OG_NG, &rows, &count,
                                        &findings, &finding_count, &failed),
            RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(rows, nullptr);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(findings, nullptr);
  EXPECT_EQ(finding_count, 0u);
  EXPECT_EQ(failed, 0);
}

TEST(CApiLoadOrder, NonDirectoryDataDirIsIoError) {
  TempDataDir data;
  data.write("plain.txt", bytes_of("not a directory"), 1);
  const auto file = (data.path() / "plain.txt").string();

  char* sentinel_row = nullptr;
  char* sentinel_finding = nullptr;
  char** rows = &sentinel_row;
  std::size_t count = 99;
  char** findings = &sentinel_finding;
  std::size_t finding_count = 99;
  std::int32_t failed = 7;
  EXPECT_EQ(radicle_load_order_assemble(file.c_str(), nullptr, nullptr, RADICLE_OFFICIAL_TABLE_OG_NG, &rows,
                                        &count, &findings, &finding_count, &failed),
            RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(rows, nullptr);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(findings, nullptr);
  EXPECT_EQ(finding_count, 0u);
  EXPECT_EQ(failed, 0);
}

TEST(CApiLoadOrder, MissingPluginListIsIoErrorWithClearedOutputs) {
  TempDataDir data;
  const auto missing = (data.path() / "missing.txt").string();
  const auto path = data.path().string();

  char* sentinel_row = nullptr;
  char* sentinel_finding = nullptr;
  char** rows = &sentinel_row;
  std::size_t count = 99;
  EXPECT_EQ(radicle_plugin_list_read(missing.c_str(), &rows, &count), RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(rows, nullptr);
  EXPECT_EQ(count, 0u);

  rows = &sentinel_row;
  count = 99;
  char** findings = &sentinel_finding;
  std::size_t finding_count = 99;
  std::int32_t failed = 7;
  EXPECT_EQ(radicle_load_order_assemble(path.c_str(), missing.c_str(), nullptr, RADICLE_OFFICIAL_TABLE_OG_NG, &rows,
                                        &count, &findings, &finding_count, &failed),
            RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(rows, nullptr);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(findings, nullptr);
  EXPECT_EQ(finding_count, 0u);
  EXPECT_EQ(failed, 0);
}

TEST(CApiLoadOrder, PluginListAndCccRowsAreFreedWithStringArrayFree) {
  TempDataDir data;
  data.write("plugins.txt", bytes_of("*Mod.esp\r\nGone.esp\r\n"), 1);
  data.write("Fallout4.ccc", bytes_of("\xEF\xBB\xBF" "cc_a.esl\r\n"), 2);

  char** rows = nullptr;
  std::size_t count = 0;
  const auto list = (data.path() / "plugins.txt").string();
  ASSERT_EQ(radicle_plugin_list_read(list.c_str(), &rows, &count), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(take_strings(rows, count), (std::vector<std::string>{"Mod.esp\t1\t1", "Gone.esp\t0\t2"}));

  const auto ccc = (data.path() / "Fallout4.ccc").string();
  ASSERT_EQ(radicle_ccc_read(ccc.c_str(), &rows, &count), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(take_strings(rows, count), (std::vector<std::string>{"\xC3\xAF\xC2\xBB\xC2\xBF" "cc_a.esl"}));
}

TEST(CApiLoadOrder, AssembleRowsAndFindingsAreFreedWithStringArrayFree) {
  TempDataDir data;
  data.write("Fallout4.esm", fo4::test::make_tes4_plugin(0x1, 1.0f, {}), 1);
  data.write("Mod.esp", fo4::test::make_tes4_plugin(0, 1.0f, {"Fallout4.esm"}), 2);
  data.write("plugins.txt", bytes_of("*Mod.esp\r\nGone.esp\r\n"), 3);
  const auto path = data.path().string();
  const auto list = (data.path() / "plugins.txt").string();

  char** rows = nullptr;
  std::size_t row_count = 0;
  char** findings = nullptr;
  std::size_t finding_count = 0;
  std::int32_t failed = 9;
  ASSERT_EQ(radicle_load_order_assemble(path.c_str(), list.c_str(), nullptr, RADICLE_OFFICIAL_TABLE_AE, &rows,
                                        &row_count, &findings, &finding_count, &failed),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(failed, 0);
  EXPECT_EQ(take_strings(rows, row_count), (std::vector<std::string>{"Fallout4.esm\t1\t1\t0", "Mod.esp\t1\t0\t0"}));
  const auto finding_rows = take_strings(findings, finding_count);
  ASSERT_EQ(finding_rows.size(), 1u);
  EXPECT_EQ(finding_rows[0].rfind("missing_file\tGone.esp\t", 0), 0u);
}

TEST(CApiLoadOrder, MissingCccIsIoErrorWithClearedOutputs) {
  TempDataDir data;
  const auto missing = (data.path() / "missing.ccc").string();
  const auto path = data.path().string();

  char* sentinel_row = nullptr;
  char** names = &sentinel_row;
  std::size_t count = 99;
  EXPECT_EQ(radicle_ccc_read(missing.c_str(), &names, &count), RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(names, nullptr);
  EXPECT_EQ(count, 0u);
  EXPECT_GT(std::strlen(radicle_last_error()), 0u);

  char** rows = &sentinel_row;
  count = 99;
  char* sentinel_finding = nullptr;
  char** findings = &sentinel_finding;
  std::size_t finding_count = 99;
  std::int32_t failed = 7;
  EXPECT_EQ(radicle_load_order_assemble(path.c_str(), nullptr, missing.c_str(), RADICLE_OFFICIAL_TABLE_OG_NG, &rows,
                                        &count, &findings, &finding_count, &failed),
            RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(rows, nullptr);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(findings, nullptr);
  EXPECT_EQ(finding_count, 0u);
  EXPECT_EQ(failed, 0);
}

TEST(CApiLoadOrder, AssembleHonoursCccPathAndOfficialTable) {
  TempDataDir data;
  data.write("Fallout4.esm", fo4::test::make_tes4_plugin(0x1, 1.0f, {}), 1);
  data.write("DLCDummy10thAnniversary.esm", fo4::test::make_tes4_plugin(0x1, 1.0f, {}), 2);
  data.write("cc_a.esl", fo4::test::make_tes4_plugin(0x201, 1.0f, {}), 3);
  data.write("Fallout4.ccc", bytes_of("cc_a.esl\r\n"), 4);
  const auto path = data.path().string();
  const auto ccc = (data.path() / "Fallout4.ccc").string();

  char** rows = nullptr;
  std::size_t row_count = 0;
  char** findings = nullptr;
  std::size_t finding_count = 0;
  std::int32_t failed = 9;
  ASSERT_EQ(radicle_load_order_assemble(path.c_str(), nullptr, ccc.c_str(), RADICLE_OFFICIAL_TABLE_OG_NG, &rows,
                                        &row_count, &findings, &finding_count, &failed),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(failed, 0);
  EXPECT_EQ(take_strings(rows, row_count),
            (std::vector<std::string>{"cc_a.esl\t1\t1\t1", "Fallout4.esm\t1\t1\t0",
                                      "DLCDummy10thAnniversary.esm\t0\t1\t0"}));
  EXPECT_TRUE(take_strings(findings, finding_count).empty());

  rows = nullptr;
  row_count = 0;
  findings = nullptr;
  finding_count = 0;
  failed = 9;
  ASSERT_EQ(radicle_load_order_assemble(path.c_str(), nullptr, ccc.c_str(), RADICLE_OFFICIAL_TABLE_AE, &rows,
                                        &row_count, &findings, &finding_count, &failed),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(failed, 0);
  EXPECT_EQ(take_strings(rows, row_count),
            (std::vector<std::string>{"DLCDummy10thAnniversary.esm\t1\t1\t0", "cc_a.esl\t1\t1\t1",
                                      "Fallout4.esm\t1\t1\t0"}));
  EXPECT_TRUE(take_strings(findings, finding_count).empty());
}

TEST(CApiLoadOrder, AssembleSurfacesTheFailedFlagWithStatusOk) {
  TempDataDir data;
  data.write("A.esm", fo4::test::make_tes4_plugin(0x1, 1.0f, {"B.esm"}), 1);
  data.write("B.esm", fo4::test::make_tes4_plugin(0x1, 1.0f, {"A.esm"}), 2);
  const auto path = data.path().string();

  char** rows = nullptr;
  std::size_t row_count = 0;
  char** findings = nullptr;
  std::size_t finding_count = 0;
  std::int32_t failed = 0;
  ASSERT_EQ(radicle_load_order_assemble(path.c_str(), nullptr, nullptr, RADICLE_OFFICIAL_TABLE_OG_NG, &rows,
                                        &row_count, &findings, &finding_count, &failed),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(failed, 1);
  EXPECT_EQ(take_strings(rows, row_count).size(), 2u);
  const auto finding_rows = take_strings(findings, finding_count);
  ASSERT_EQ(finding_rows.size(), 1u);
  EXPECT_EQ(finding_rows[0].rfind("hoist_cycle\t", 0), 0u);
}

namespace {

void write_bytes(const std::filesystem::path& file, const std::string& text) {
  std::filesystem::create_directories(file.parent_path());
  std::ofstream out{file, std::ios::binary};
  out << text;
}

}  // namespace

TEST(CApiLoadOrder, Mo2ProfileRowsRootsAndPluginPathsFollowTheInstance) {
  TempDataDir root;
  write_bytes(root.path() / "ModOrganizer.ini", "selected_profile=Test\nbase_directory=%BASE_DIR%\n");
  write_bytes(root.path() / "profiles" / "Test" / "modlist.txt", "+Mod\n-Off\n");
  write_bytes(root.path() / "profiles" / "Test" / "plugins.txt", "*Ex.esp\n");
  write_bytes(root.path() / "mods" / "Mod" / "Ex.esp", "");
  const auto instance = root.path().string();

  char** mod_rows = nullptr;
  std::size_t mod_count = 0;
  char** plugin_rows = nullptr;
  std::size_t plugin_count = 0;
  ASSERT_EQ(radicle_mo2_profile_read(instance.c_str(), nullptr, &mod_rows, &mod_count, &plugin_rows, &plugin_count),
            RADICLE_STATUS_OK);
  EXPECT_EQ(take_strings(mod_rows, mod_count), (std::vector<std::string>{"Mod\t1\t0", "Off\t0\t0"}));
  EXPECT_EQ(take_strings(plugin_rows, plugin_count), (std::vector<std::string>{"Ex.esp\t1\t1"}));

  char** roots = nullptr;
  std::size_t root_count = 0;
  ASSERT_EQ(radicle_mo2_asset_roots(instance.c_str(), "Test", &roots, &root_count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_strings(roots, root_count),
            (std::vector<std::string>{(root.path() / "mods" / "Mod").string(), (root.path() / "overwrite").string()}));

  // Regression: a plugin list that could not be read took every MO2 asset folder with it.
  std::filesystem::remove(root.path() / "profiles" / "Test" / "plugins.txt");
  ASSERT_EQ(radicle_mo2_asset_roots(instance.c_str(), "Test", &roots, &root_count), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(take_strings(roots, root_count).size(), 2U);
  write_bytes(root.path() / "profiles" / "Test" / "plugins.txt", "*Ex.esp\n");

  char** paths = nullptr;
  std::size_t path_count = 0;
  ASSERT_EQ(radicle_mo2_plugin_paths(instance.c_str(), "Test", &paths, &path_count), RADICLE_STATUS_OK);
  EXPECT_EQ(take_strings(paths, path_count),
            (std::vector<std::string>{"ex.esp\t" + (root.path() / "mods" / "Mod" / "Ex.esp").string()}));

  char* sentinel = nullptr;
  char** empty_rows = &sentinel;
  std::size_t empty_count = 9;
  char** empty_plugins = &sentinel;
  std::size_t empty_plugin_count = 9;
  EXPECT_EQ(radicle_mo2_profile_read(instance.c_str(), "", &empty_rows, &empty_count, &empty_plugins, &empty_plugin_count),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(empty_rows, nullptr);
  EXPECT_EQ(empty_count, 0u);
  EXPECT_EQ(empty_plugins, nullptr);
  EXPECT_EQ(empty_plugin_count, 0u);

  empty_rows = &sentinel;
  empty_count = 9;
  EXPECT_EQ(radicle_mo2_asset_roots(instance.c_str(), "", &empty_rows, &empty_count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(empty_rows, nullptr);
  EXPECT_EQ(empty_count, 0u);

  empty_rows = &sentinel;
  empty_count = 9;
  EXPECT_EQ(radicle_mo2_plugin_paths(instance.c_str(), "", &empty_rows, &empty_count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(empty_rows, nullptr);
  EXPECT_EQ(empty_count, 0u);
}

TEST(CApiLoadOrder, Mo2MissingPluginsTxtIsIoErrorWithClearedOutputs) {
  TempDataDir root;
  write_bytes(root.path() / "ModOrganizer.ini", "selected_profile=Test\n");
  const auto instance = root.path().string();

  char* sentinel = nullptr;
  char** mod_rows = &sentinel;
  std::size_t mod_count = 9;
  char** plugin_rows = &sentinel;
  std::size_t plugin_count = 9;
  EXPECT_EQ(radicle_mo2_profile_read(instance.c_str(), nullptr, &mod_rows, &mod_count, &plugin_rows, &plugin_count),
            RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(mod_rows, nullptr);
  EXPECT_EQ(mod_count, 0u);
  EXPECT_EQ(plugin_rows, nullptr);
  EXPECT_EQ(plugin_count, 0u);
}

TEST(CApiLoadOrder, Mo2ActivePluginPathsFollowImplicitMastersThenActiveRows) {
  char** official = nullptr;
  std::size_t official_count = 0;
  ASSERT_EQ(radicle_official_plugins(RADICLE_OFFICIAL_TABLE_OG_NG, &official, &official_count), RADICLE_STATUS_OK);
  const auto official_names = take_strings(official, official_count);
  ASSERT_FALSE(official_names.empty());

  TempDataDir root;
  const auto game = root.path() / "Stock Game";
  write_bytes(root.path() / "ModOrganizer.ini", "selected_profile=Test\n");
  write_bytes(root.path() / "profiles" / "Test" / "modlist.txt", "+Mod\n");
  write_bytes(root.path() / "profiles" / "Test" / "plugins.txt",
              "*Ex.esp\nOff.esp\n*Missing.esp\n*club.esl\n*ex.esp\n");
  write_bytes(game / "Data" / "Fallout4.esm", "");
  write_bytes(game / "Data" / official_names.front(), "");
  write_bytes(game / "Data" / "Club.esl", "");
  write_bytes(game / "Game.ccc", "Club.esl\n");
  write_bytes(root.path() / "mods" / "Mod" / "Ex.esp", "");
  write_bytes(root.path() / "mods" / "Mod" / "Off.esp", "");
  const auto instance = root.path().string();

  char** paths = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_mo2_active_plugin_paths(instance.c_str(), "Test", RADICLE_OFFICIAL_TABLE_OG_NG, &paths, &count),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto rows = take_strings(paths, count);
  ASSERT_EQ(rows.size(), 4u);
  EXPECT_EQ(std::filesystem::path(rows[0]).filename(), "Fallout4.esm");
  EXPECT_EQ(std::filesystem::path(rows[1]).filename(), official_names.front());
  EXPECT_EQ(std::filesystem::path(rows[2]).filename(), "Club.esl");
  EXPECT_EQ(rows[3], (root.path() / "mods" / "Mod" / "Ex.esp").string());

  char* sentinel = nullptr;
  char** refused = &sentinel;
  std::size_t refused_count = 9;
  EXPECT_EQ(radicle_mo2_active_plugin_paths(instance.c_str(), "", RADICLE_OFFICIAL_TABLE_OG_NG, &refused,
                                            &refused_count),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(refused, nullptr);
  EXPECT_EQ(refused_count, 0u);
  EXPECT_EQ(radicle_mo2_active_plugin_paths(instance.c_str(), "Test", static_cast<radicle_official_table>(99), &refused,
                                            &refused_count),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_mo2_active_plugin_paths(nullptr, "Test", RADICLE_OFFICIAL_TABLE_OG_NG, &refused, &refused_count),
            RADICLE_STATUS_INVALID_ARGUMENT);

#ifndef _WIN32
  // Regression: a Creation Club list that could not be looked up was passed over, so its plugins read as missing.
  std::filesystem::create_symlink(game / "Loop.ccc", game / "Loop.ccc");
  EXPECT_EQ(
      radicle_mo2_active_plugin_paths(instance.c_str(), "Test", RADICLE_OFFICIAL_TABLE_OG_NG, &refused, &refused_count),
      RADICLE_STATUS_IO_ERROR);
  std::filesystem::remove(game / "Loop.ccc");

  // Regression: a configured Data folder that could not be looked up gave way to the stock folder.
  const auto broken = root.path() / "Broken";
  std::filesystem::create_directory(broken);
  std::filesystem::create_symlink(broken / "Data", broken / "Data");
  write_bytes(root.path() / "ModOrganizer.ini", "selected_profile=Test\ngamePath=" + broken.string() + "\n");
  EXPECT_EQ(
      radicle_mo2_active_plugin_paths(instance.c_str(), "Test", RADICLE_OFFICIAL_TABLE_OG_NG, &refused, &refused_count),
      RADICLE_STATUS_IO_ERROR);

  // Regression: an unlisted game folder hid its differently spelled Data folder, and the stock one stood in.
  const auto locked_game = root.path() / "Locked";
  write_bytes(locked_game / "data" / "Fallout4.esm", "");
  write_bytes(root.path() / "ModOrganizer.ini", "selected_profile=Test\ngamePath=" + locked_game.string() + "\n");
  std::filesystem::permissions(locked_game, std::filesystem::perms::owner_exec);
  std::error_code listing;
  std::filesystem::directory_iterator{locked_game, listing};
  if (listing) {
    EXPECT_EQ(radicle_mo2_active_plugin_paths(instance.c_str(), "Test", RADICLE_OFFICIAL_TABLE_OG_NG, &refused,
                                              &refused_count),
              RADICLE_STATUS_IO_ERROR);
  }
  std::filesystem::permissions(locked_game, std::filesystem::perms::owner_all);
  write_bytes(root.path() / "ModOrganizer.ini", "selected_profile=Test\n");
#endif

  // Regression: a profile without modlist.txt enabled no mod, so every mod read as missing.
  std::filesystem::remove(root.path() / "profiles" / "Test" / "modlist.txt");
  EXPECT_EQ(
      radicle_mo2_active_plugin_paths(instance.c_str(), "Test", RADICLE_OFFICIAL_TABLE_OG_NG, &refused, &refused_count),
      RADICLE_STATUS_IO_ERROR);
  EXPECT_NE(std::string{radicle_last_error()}.find("mod list"), std::string::npos);
  write_bytes(root.path() / "profiles" / "Test" / "modlist.txt", "+Mod\n");

  // Regression: a mod list or mod folder that cannot be read gave a shortened list, so installed mods read as missing.
  for (const auto& locked : {root.path() / "profiles" / "Test" / "modlist.txt", root.path() / "mods" / "Mod"}) {
    const bool folder = std::filesystem::is_directory(locked);
    std::filesystem::permissions(locked, std::filesystem::perms::none);
    std::error_code denied;
    [[maybe_unused]] const auto listing =
        folder ? std::filesystem::directory_iterator{locked, denied} : std::filesystem::directory_iterator{};
    if (folder ? static_cast<bool>(denied) : !std::ifstream{locked}) {
      EXPECT_EQ(radicle_mo2_active_plugin_paths(instance.c_str(), "Test", RADICLE_OFFICIAL_TABLE_OG_NG, &refused,
                                                &refused_count),
                RADICLE_STATUS_IO_ERROR)
          << locked;
    }
    std::filesystem::permissions(locked, std::filesystem::perms::owner_all);
  }

  // Regression: an instance whose mods folder is gone gave only the game's plugins, so every mod read as missing.
  std::filesystem::remove_all(root.path() / "mods");
  EXPECT_EQ(
      radicle_mo2_active_plugin_paths(instance.c_str(), "Test", RADICLE_OFFICIAL_TABLE_OG_NG, &refused, &refused_count),
      RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(refused_count, 0u);
  EXPECT_NE(std::string{radicle_last_error()}.find("mods folder"), std::string::npos);
}

TEST(CApiLoadOrder, Mo2InstanceReadFindsAStockGameFolderData) {
  TempDataDir root;
  write_bytes(root.path() / "ModOrganizer.ini", "selected_profile=Test\n");
  write_bytes(root.path() / "Stock Game" / "Data" / "Fallout4.esm", "");
  const auto instance = root.path().string();

  char** fields = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_mo2_instance_read(instance.c_str(), &fields, &count), RADICLE_STATUS_OK);
  const auto values = take_strings(fields, count);
  ASSERT_EQ(values.size(), 7u);
  EXPECT_EQ(values[2], (root.path() / "Stock Game" / "Data").string());
}

#ifndef _WIN32

TEST(CApiLoadOrder, Mo2InstanceReadTranslatesWineZDrivePathsWithoutATranslator) {
  TempDataDir root;
  const auto game = root.path() / "home" / "u" / "Fallout 4";
  auto wine = "Z:" + game.generic_string();
  std::replace(wine.begin(), wine.end(), '/', '\\');
  std::string escaped;
  for (const char ch : wine) {
    escaped += ch;
    if (ch == '\\') escaped += '\\';
  }
  write_bytes(root.path() / "inst" / "ModOrganizer.ini", "gamePath=@ByteArray(" + escaped + ")\n");
  write_bytes(game / "Data" / "Fallout4.esm", "");
  const auto instance = (root.path() / "inst").string();

  char** fields = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_mo2_instance_read(instance.c_str(), &fields, &count), RADICLE_STATUS_OK);
  const auto values = take_strings(fields, count);
  ASSERT_EQ(values.size(), 7u);
  EXPECT_EQ(values[1], game.string());
  EXPECT_EQ(values[2], (game / "Data").string());
}

#endif

TEST(CApiLoadOrder, OfficialPluginsListsTheDlcMastersOfEachTable) {
  char** names = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_official_plugins(RADICLE_OFFICIAL_TABLE_OG_NG, &names, &count), RADICLE_STATUS_OK);
  const auto og = take_strings(names, count);
  ASSERT_EQ(og.size(), 7u);
  EXPECT_EQ(og.front(), "DLCRobot.esm");
  EXPECT_EQ(og.back(), "DLCUltraHighResolution.esm");

  ASSERT_EQ(radicle_official_plugins(RADICLE_OFFICIAL_TABLE_AE, &names, &count), RADICLE_STATUS_OK);
  const auto ae = take_strings(names, count);
  ASSERT_EQ(ae.size(), 8u);
  EXPECT_TRUE(std::equal(og.begin(), og.end(), ae.begin()));
  EXPECT_EQ(ae.back(), "DLCDummy10thAnniversary.esm");
}

TEST(CApiLoadOrder, OfficialPluginsRejectsNullOutputs) {
  char** names = nullptr;
  std::size_t count = 99;
  EXPECT_EQ(radicle_official_plugins(RADICLE_OFFICIAL_TABLE_AE, nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_official_plugins(RADICLE_OFFICIAL_TABLE_AE, &names, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}
}  // namespace part_test_c_api_loadorder

namespace part_test_c_api_conflict {
namespace {

constexpr std::string_view k_dest_health_100{"\x64\0\0\0\x01\0\0\0", 8};
constexpr std::string_view k_dest_health_200{"\xC8\0\0\0\x01\0\0\0", 8};

std::vector<std::byte> u32_bytes(std::uint32_t value) {
  fo4::test::ByteWriter data;
  data.u32(value);
  return data.bytes;
}

template <class Fill>
std::vector<std::byte> make_record_plugin(std::string_view sig, bool with_master, Fill&& fill) {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(
      0, 1.0f, with_master ? std::vector<std::string>{"Base.esm"} : std::vector<std::string>{});
  const auto group = fo4::test::begin_group(out, sig, 0);
  const auto record = fo4::test::begin_record(out, sig, 0, 0x800);
  fill(out);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}

std::vector<std::byte> plugin_with_misc(std::string_view payload, bool with_master) {
  return make_record_plugin("MISC", with_master, [&](fo4::test::ByteWriter& out) {
    fo4::test::write_subrecord(out, "EDID", std::string_view{"Thing\0", 6});
    fo4::test::write_subrecord(out, "DEST", payload);
  });
}

std::string write_file(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
  std::ofstream(path, std::ios::binary)
      .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  const auto text = path.u8string();
  return {text.begin(), text.end()};
}

bool has_row(char** rows, size_t count, std::string_view expected) {
  for (size_t index = 0; index < count; ++index) {
    if (std::string_view{rows[index]} == expected) return true;
  }
  return false;
}

std::string row_with_prefix(char** rows, size_t count, std::string_view prefix) {
  for (size_t index = 0; index < count; ++index) {
    const std::string_view row{rows[index]};
    if (row.starts_with(prefix)) return std::string{row};
  }
  return {};
}

void expect_classified_rows(std::string_view tag,
                            const std::vector<std::pair<const char*, std::vector<std::byte>>>& plugins,
                            const std::vector<std::string>& expected_rows) {
  const auto root = std::filesystem::temp_directory_path() /
                    ("radicle_c_conflict_" + std::string(tag) + "_" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::create_directories(root);
  std::vector<std::string> storage;
  std::vector<const char*> paths;
  for (const auto& [name, bytes] : plugins) storage.push_back(write_file(root / name, bytes));
  for (const auto& path : storage) paths.push_back(path.c_str());
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths.data(), paths.size(), &env), RADICLE_STATUS_OK);
  char** rows = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_env_classify_conflicts(env, &rows, &count), RADICLE_STATUS_OK);
  for (const auto& expected : expected_rows) EXPECT_TRUE(has_row(rows, count, expected)) << expected;
  radicle_free_string_array(rows, count);
  radicle_env_destroy(env);
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
}

}  // namespace

TEST(CApiConflict, BenignCountAndDefaultSubrecordsPropagateBenignPriority) {
  const auto three_way = [](std::string_view tag, std::string_view sub, auto make_plugin) {
    SCOPED_TRACE(tag);
    expect_classified_rows(
        tag,
        {{"Base.esm", make_plugin(0, false)}, {"Middle.esp", make_plugin(1, true)}, {"Patch.esp", make_plugin(2, true)}},
        {"000800:Base.esm\trecord\t\tbenign\tmaster,benign,benign",
         "000800:Base.esm\tsubrecord\t" + std::string(sub) + "\tbenign\tmaster,benign,benign"});
  };
  const auto simple_u32 = [&](std::string_view tag, std::string_view rec, std::string_view edid, std::string_view sub) {
    three_way(tag, sub, [=](int i, bool m) {
      return make_record_plugin(rec, m, [&](auto& out) {
        fo4::test::write_subrecord(out, "EDID", edid);
        fo4::test::write_subrecord(out, sub, u32_bytes(static_cast<std::uint32_t>(i + 1)));
      });
    });
  };
  const auto simple_u8 = [&](std::string_view tag, std::string_view rec, std::string_view edid, std::string_view sub) {
    three_way(tag, sub, [=](int i, bool m) {
      const char v = static_cast<char>(i + 1);
      return make_record_plugin(rec, m, [&](auto& out) {
        fo4::test::write_subrecord(out, "EDID", edid);
        fo4::test::write_subrecord(out, sub, std::string_view{&v, 1});
      });
    });
  };

  simple_u8("count", "LVLI", std::string_view{"List\0", 5}, "LLCT");
  simple_u8("idlc", "IDLM", std::string_view{"Idle\0", 5}, "IDLC");
  simple_u32("citc", "SMBN", std::string_view{"Branch\0", 7}, "CITC");
  simple_u32("ksiz", "MISC", std::string_view{"Thing\0", 6}, "KSIZ");
  three_way("flst", "EDID", [](int i, bool m) {
    const std::string_view names[] = {{"ListA\0", 6}, {"ListB\0", 6}, {"ListC\0", 6}};
    return make_record_plugin("FLST", m, [&](auto& out) { fo4::test::write_subrecord(out, "EDID", names[i]); });
  });
  three_way("obte", "OBTE", [](int i, bool m) {
    return make_record_plugin("ARMO", m, [&](auto& out) {
      fo4::test::write_subrecord(out, "EDID", std::string_view{"Armor\0", 6});
      fo4::test::write_subrecord(out, "OBTE", u32_bytes(static_cast<std::uint32_t>(i + 1)));
      fo4::test::write_subrecord(out, "STOP", std::string_view{});
    });
  });
  three_way("cs2h", "CS2H", [](int i, bool m) {
    return make_record_plugin("NPC_", m, [&](auto& out) {
      fo4::test::write_subrecord(out, "EDID", std::string_view{"Actor\0", 6});
      fo4::test::write_subrecord(out, "CS2H", u32_bytes(static_cast<std::uint32_t>(i + 1)));
      fo4::test::write_subrecord(out, "CS2E", std::string_view{});
      fo4::test::write_subrecord(out, "CS2F", std::string_view{"\0", 1});
    });
  });
  three_way("alias", "KSIZ", [](int i, bool m) {
    return make_record_plugin("QUST", m, [&](auto& out) {
      fo4::test::write_subrecord(out, "EDID", std::string_view{"Quest\0", 6});
      fo4::test::write_subrecord(out, "ANAM", u32_bytes(2));
      fo4::test::write_subrecord(out, "ALST", u32_bytes(1));
      fo4::test::write_subrecord(out, "ALID", std::string_view{"Alias\0", 6});
      fo4::test::write_subrecord(out, "FNAM", u32_bytes(0));
      fo4::test::write_subrecord(out, "KSIZ", u32_bytes(static_cast<std::uint32_t>(i + 1)));
      fo4::test::write_subrecord(out, "ALED", std::string_view{});
    });
  });
}

TEST(CApiConflict, AddedPlacedLocationReferenceUsesBenignPriority) {
  const auto make_refr = [](bool added, bool with_master) {
    return make_record_plugin("REFR", with_master, [&](auto& out) {
      fo4::test::write_subrecord(out, "EDID", std::string_view{"Placed\0", 7});
      if (added) fo4::test::write_subrecord(out, "XLRL", std::string_view{"\0\0\0\0", 4});
    });
  };
  expect_classified_rows(
      "xlrl", {{"Base.esm", make_refr(false, false)}, {"Patch.esp", make_refr(true, true)}},
      {"000800:Base.esm\trecord\t\tbenign\tmaster,identical_to_master",
       "000800:Base.esm\tsubrecord\tXLRL\tbenign\tunknown,identical_to_master"});
}

TEST(CApiConflict, ClassifiesRecordSubrecordAndFieldRows) {
  const auto root = std::filesystem::temp_directory_path() /
                    ("radicle_c_conflict_" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::create_directories(root);
  const auto base = write_file(root / "Base.esm", plugin_with_misc(k_dest_health_100, false));
  const auto patch = write_file(root / "Patch.esp", plugin_with_misc(k_dest_health_200, true));
  const char* paths[] = {base.c_str(), patch.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 2, &env), RADICLE_STATUS_OK) << radicle_last_error();

  char** rows = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_env_classify_conflicts(env, &rows, &count), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_NE(rows, nullptr);

  EXPECT_TRUE(has_row(rows, count, "000800:Base.esm\trecord\t\toverride\tmaster,override"));
  EXPECT_TRUE(has_row(rows, count, "000800:Base.esm\tsubrecord\tDEST\toverride\tmaster,override"));
  EXPECT_TRUE(
      has_row(rows, count, "000800:Base.esm\tsubrecord\tEDID\tno_conflict\tmaster,identical_to_master"));
  EXPECT_TRUE(has_row(
      rows, count, "000800:Base.esm\tfield\tMISC\\DestructionHealth\toverride\tmaster,override"));
  EXPECT_TRUE(has_row(
      rows, count, "000800:Base.esm\tfield\tMISC\\DestructionStageCount\tno_conflict\tmaster,identical_to_master"));
  EXPECT_EQ(row_with_prefix(rows, count, "000800:Base.esm\tfield\tMISC\\DestructionResistanceValue"), "");
  radicle_free_string_array(rows, count);

  EXPECT_EQ(radicle_env_classify_conflicts(nullptr, &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_classify_conflicts(env, nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_classify_conflicts(env, &rows, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_env_destroy(env);
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
}

TEST(CApiConflict, ARecordOnePluginDefinesIsOnlyOne) {
  const auto root = std::filesystem::temp_directory_path() /
                    ("radicle_c_conflict_one_" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::create_directories(root);
  const auto base = write_file(root / "Base.esm", plugin_with_misc(k_dest_health_100, false));
  const char* paths[] = {base.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();

  char** rows = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_env_classify_conflicts(env, &rows, &count), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(count, 6u);
  EXPECT_TRUE(has_row(rows, count, "000800:Base.esm\trecord\t\tonly_one\tonly_one"));
  EXPECT_TRUE(has_row(rows, count, "000800:Base.esm\tfield\tMISC\\DestructionHealth\tonly_one\tonly_one"));
  radicle_free_string_array(rows, count);

  radicle_env_destroy(env);
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
}

TEST(CApiConflict, ModGroupHidesMarkTheMiddleVersionAndAreReported) {
  const auto root = std::filesystem::temp_directory_path() /
                    ("radicle_c_modgroups_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::create_directories(root);
  const std::vector<std::pair<const char*, std::vector<std::byte>>> plugins{
      {"Base.esm", plugin_with_misc(k_dest_health_100, false)},
      {"One.esp", plugin_with_misc(k_dest_health_200, true)},
      {"Two.esp", plugin_with_misc(k_dest_health_100, true)},
      {"Last.esp", plugin_with_misc(k_dest_health_200, true)}};
  std::vector<std::string> storage;
  std::vector<const char*> paths;
  for (const auto& [name, bytes] : plugins) storage.push_back(write_file(root / name, bytes));
  for (const auto& path : storage) paths.push_back(path.c_str());
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths.data(), paths.size(), &env), RADICLE_STATUS_OK);

  char** rows = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_env_classify_conflicts_with_mod_groups(env, "[Pair]\nOne.esp\nTwo.esp\n", &rows, &count),
            RADICLE_STATUS_OK);
  const auto record = row_with_prefix(rows, count, "000800:Base.esm\trecord\t");
  EXPECT_NE(record.find("master,hidden_by_modgroup,"), std::string::npos) << record;
  radicle_free_string_array(rows, count);

  ASSERT_EQ(radicle_env_classify_conflicts_with_mod_groups(env, "[Other]\nOne.esp\nMissing.esp\n", &rows, &count),
            RADICLE_STATUS_OK);
  EXPECT_EQ(row_with_prefix(rows, count, "000800:Base.esm\trecord\t").find("hidden_by_modgroup"), std::string::npos);
  radicle_free_string_array(rows, count);

  ASSERT_EQ(radicle_env_check_mod_groups(env, "[Pair]\nOne.esp\nTwo.esp\n[Bad]\nOne.esp\nMissing.esp\n", &rows, &count),
            RADICLE_STATUS_OK);
  EXPECT_TRUE(has_row(rows, count, "group\tPair\t1\t2"));
  EXPECT_TRUE(has_row(rows, count, "group\tBad\t0\t1"));
  EXPECT_FALSE(row_with_prefix(rows, count, "message\tBad\terror\t").empty());
  radicle_free_string_array(rows, count);

  EXPECT_EQ(radicle_env_check_mod_groups(env, nullptr, &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(env);
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
}

TEST(CApiConflict, ReferenceRemapListRowsAndMessages) {
  char** rows = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_parse_reference_remap_list("from,to\n000800:A.esp,000801:B.esp\nbad\n", &rows, &count),
            RADICLE_STATUS_OK);
  ASSERT_EQ(count, 2u);
  EXPECT_TRUE(has_row(rows, count, "entry\t2\t000800:A.esp\t000801:B.esp\t\t\t"));
  EXPECT_FALSE(row_with_prefix(rows, count, "message\tSkipping line 3").empty());
  radicle_free_string_array(rows, count);
  EXPECT_EQ(radicle_parse_reference_remap_list(nullptr, &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
}
}  // namespace part_test_c_api_conflict
