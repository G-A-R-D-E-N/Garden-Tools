#include "fo4/archive/ba2.hpp"
#include "fo4/material/material_file.hpp"
#include "fo4/material/material_json.hpp"
#include "real_data_build.hpp"
#include "real_data.hpp"

#include <gtest/gtest.h>

#include <cctype>
#include <cstddef>
#include <filesystem>
#include <string>

namespace {

std::string lower_extension(const std::string& path) {
  std::string extension = std::filesystem::path(path).extension().string();
  for (auto& ch : extension) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return extension;
}

}  // namespace

TEST(MaterialJsonRealData, RoundTripsEveryVanillaMaterialThroughJsonByteIdentically) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  record_game_build(detect_game_build(dir));
  const auto archive_path = std::filesystem::path(dir) / "Fallout4 - Materials.ba2";
  if (!std::filesystem::exists(archive_path)) {
    GTEST_SKIP() << "Fallout4 - Materials.ba2 is not in FO4_DATA_DIR";
  }

  const auto archive = fo4::archive::read_ba2_general_file(archive_path);
  std::size_t checked = 0;
  for (const auto& entry : archive.entries) {
    const auto extension = lower_extension(entry.path);
    if (extension != ".bgsm" && extension != ".bgem") {
      continue;
    }
    const auto bytes = fo4::archive::extract_ba2_general_entry(entry);
    const auto json = fo4::material::to_json(fo4::material::read_material_file(bytes));
    const auto back = fo4::material::material_from_json(json);
    EXPECT_TRUE(fo4::material::write_material_file(back) == bytes) << entry.path;
    ++checked;
  }
  EXPECT_GT(checked, 0u);
  RecordProperty("materials_checked", std::to_string(checked));
}
