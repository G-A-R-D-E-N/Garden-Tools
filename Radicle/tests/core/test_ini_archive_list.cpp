#include "fo4/c_api.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_loadorder.h"
#include "fo4/io/path_text.hpp"
#include "fo4/loadorder/mo2_profile.hpp"
#include "temp_dir.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

void put(const std::filesystem::path& path, std::string_view text) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary) << text;
}

std::vector<std::string> take(char** strings, size_t count) {
  std::vector<std::string> out(strings, strings + count);
  radicle_free_string_array(strings, count);
  return out;
}

using fo4::loadorder::read_ini_archive_list;

TEST(IniArchiveList, ReadsTheArchiveListsAcrossTheCascade) {
  const fo4::test::TempDir dir("ini_archives");
  put(dir.path / "Fallout4.ini",
      "[Archive]\r\nsResourceArchive2List=Old.ba2\r\nsResourceArchiveList=A.ba2, B.ba2\r\n"
      "sResourceStartUpArchiveList=Start.ba2\r\nsResourceArchiveMemoryCacheList=Cache.ba2\r\n");
  put(dir.path / "Fallout4Custom.ini", "[Archive]\nsResourceArchive2List= MyUI.ba2,,\t C.ba2\n");
  EXPECT_EQ(read_ini_archive_list({}, {}, dir.path),
            (std::vector<std::string>{"Start.ba2", "A.ba2", "B.ba2", "MyUI.ba2", "C.ba2"}));
  EXPECT_TRUE(read_ini_archive_list({}, {}, dir.path / "absent").empty());
  EXPECT_TRUE(read_ini_archive_list({}, {}, {}).empty());
}

TEST(IniArchiveList, AnMo2ProfileWithLocalSettingsReplacesMyGames) {
  const fo4::test::TempDir dir("ini_archives_mo2");
  const auto instance = dir.path / "instance";
  const auto profile = instance / "profiles" / "Main";
  const auto my_games = dir.path / "mygames";
  put(instance / "ModOrganizer.ini", "[General]\nselected_profile=Main\n");
  put(profile / "settings.ini", "[General]\nLocalSettings=true\n");
  put(profile / "fallout4custom.ini", "[Archive]\nsResourceArchive2List=Profile.ba2\n");
  put(my_games / "Fallout4.ini", "[Archive]\nsResourceArchive2List=Documents.ba2\n");
  EXPECT_EQ(read_ini_archive_list(instance, {}, my_games), (std::vector<std::string>{"Profile.ba2"}));
  EXPECT_EQ(read_ini_archive_list(instance, "Main", my_games), (std::vector<std::string>{"Profile.ba2"}));
  put(profile / "settings.ini", "[General]\nLocalSettings=false\n");
  EXPECT_EQ(read_ini_archive_list(instance, {}, my_games), (std::vector<std::string>{"Documents.ba2"}));
}

TEST(CApiIniArchiveList, IniListedArchivesJoinTheLoadOrder) {
  const fo4::test::TempDir dir("ini_archives_c_api");
  const auto instance = dir.path / "instance";
  const auto profile = instance / "profiles" / "Main";
  const auto data = dir.path / "data";
  put(instance / "ModOrganizer.ini", "[General]\nselected_profile=Main\n");
  put(profile / "settings.ini", "[General]\nLocalSettings=true\n");
  put(profile / "Fallout4Custom.ini", "[Archive]\nsResourceArchive2List=MyUI.ba2\n");
  put(data / "MyUI.ba2", "x");

  const std::string instance_text = fo4::io::utf8(instance);
  char** names = nullptr;
  size_t name_count = 0;
  ASSERT_EQ(radicle_ini_archive_list(instance_text.c_str(), nullptr, &names, &name_count), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto ini = take(names, name_count);
  ASSERT_EQ(ini, (std::vector<std::string>{"MyUI.ba2"}));

  const std::string data_text = fo4::io::utf8(data);
  const char* roots[] = {data_text.c_str()};
  const char* listed[] = {ini[0].c_str()};
  char** order = nullptr;
  size_t order_count = 0;
  const radicle_string_list root_list{roots, 1};
  const radicle_string_list ini_list{listed, 1};
  const radicle_string_list no_plugins{nullptr, 0};
  ASSERT_EQ(radicle_archive_load_order_roots(&root_list, &ini_list, &no_plugins, &order, &order_count), RADICLE_STATUS_OK);
  const auto found = take(order, order_count);
  ASSERT_EQ(found.size(), 1u);
  EXPECT_EQ(std::filesystem::path(found[0]).filename(), "MyUI.ba2");
}

}  // namespace
