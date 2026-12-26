#include "fo4/c_api.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_loadorder.h"
#include "fo4/loadorder/load_order_files.hpp"
#include "temp_dir.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

void put(const std::filesystem::path& path) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary) << "x";
}

TEST(DataPluginFiles, ListsOnlyPluginFilesSortedAsSpelledOnDisk) {
  const fo4::test::TempDir dir("data_plugin_files");
  put(dir.path / "Fallout4.esm");
  put(dir.path / "zMod.ESP");
  put(dir.path / "Light.esl");
  put(dir.path / "Textures.ba2");
  put(dir.path / "readme.txt");
  put(dir.path / "Nested" / "Inner.esp");
  std::filesystem::create_directories(dir.path / "Folder.esm");
  EXPECT_EQ(fo4::loadorder::list_plugin_files(dir.path),
            (std::vector<std::string>{"Fallout4.esm", "Light.esl", "zMod.ESP"}));
}

TEST(DataPluginFiles, AMissingDirectoryIsEmpty) {
  const fo4::test::TempDir dir("data_plugin_files_missing");
  EXPECT_TRUE(fo4::loadorder::list_plugin_files(dir.path / "absent").empty());
}

TEST(DataPluginFiles, AFileInsteadOfADirectoryIsEmpty) {
  const fo4::test::TempDir dir("data_plugin_files_file");
  put(dir.path / "Data.esm");
  EXPECT_TRUE(fo4::loadorder::list_plugin_files(dir.path / "Data.esm").empty());
  EXPECT_TRUE(fo4::loadorder::list_plugin_files(dir.path / "Data.esm" / "below").empty());
}

TEST(CApiDataPluginFiles, ReturnsTheNamesAndRejectsNull) {
  const fo4::test::TempDir dir("data_plugin_files_c");
  put(dir.path / "A.esm");
  put(dir.path / "B.esp");
  char** names = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_data_plugin_files(dir.path.string().c_str(), &names, &count), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(count, 2u);
  EXPECT_STREQ(names[0], "A.esm");
  EXPECT_STREQ(names[1], "B.esp");
  radicle_free_string_array(names, count);
  EXPECT_EQ(radicle_data_plugin_files(nullptr, &names, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_data_plugin_files("x", nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_data_plugin_files("x", &names, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

}  // namespace
