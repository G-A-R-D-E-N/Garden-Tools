#include "fo4/save/map_markers.hpp"
#include "fo4/save/save_file.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

std::vector<std::filesystem::path> collect_fos_saves(const std::filesystem::path& root) {
  std::vector<std::filesystem::path> saves;
  if (std::filesystem::is_directory(root)) {
    for (const auto& entry : std::filesystem::directory_iterator(root)) {
      if (entry.is_regular_file() && entry.path().extension() == ".fos") {
        saves.push_back(entry.path());
      }
    }
  } else {
    saves.push_back(root);
  }
  std::sort(saves.begin(), saves.end());
  return saves;
}

}  // namespace

TEST(SaveMapMarkersReal, ReadsTheMarkerFlagsOfEverySave) {
  const char* location = std::getenv("RADICLE_FO4_SAVE_PATH");
  if (location == nullptr || *location == '\0') {
    GTEST_SKIP() << "set RADICLE_FO4_SAVE_PATH to a .fos file or a Saves folder";
  }
  const auto saves = collect_fos_saves(location);
  if (saves.empty()) {
    GTEST_SKIP() << "RADICLE_FO4_SAVE_PATH holds no .fos save";
  }
  std::size_t discovered_total = 0;
  for (const auto& path : saves) {
    SCOPED_TRACE(path.filename().string());
    std::ifstream stream(path, std::ios::binary);
    ASSERT_TRUE(stream.is_open());
    std::vector<char> raw((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    std::vector<std::byte> bytes(raw.size());
    std::transform(raw.begin(), raw.end(), bytes.begin(), [](char ch) { return static_cast<std::byte>(ch); });

    fo4::save::SaveFile save;
    std::string error;
    ASSERT_TRUE(fo4::save::parse_save_file_structure(bytes, save, error)) << error;

    const auto markers = fo4::save::read_saved_map_markers(bytes, save);
    ASSERT_FALSE(markers.empty());
    for (const auto& marker : markers) {
      EXPECT_NE(marker.form_id, 0U);
      if (marker.discovered()) {
        ++discovered_total;
      }
    }
  }
  RecordProperty("discovered_markers", std::to_string(discovered_total));
}
