#include "fo4/c_api.h"
#include "fo4/c_api_save.h"
#include "fo4/save/save_file.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace {

bool has_fos_extension(const std::filesystem::path& path) {
  auto extension = path.extension().string();
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return extension == ".fos";
}

std::vector<std::filesystem::path> collect_saves(const std::filesystem::path& root) {
  std::vector<std::filesystem::path> saves;
  if (std::filesystem::is_regular_file(root)) {
    saves.push_back(root);
    return saves;
  }
  if (std::filesystem::is_directory(root)) {
    for (const auto& entry : std::filesystem::directory_iterator(root)) {
      if (entry.is_regular_file() && has_fos_extension(entry.path())) saves.push_back(entry.path());
    }
  }
  std::sort(saves.begin(), saves.end());
  return saves;
}

std::vector<std::uint8_t> read_bytes(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream.is_open()) return {};
  const std::vector<char> raw((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
  return std::vector<std::uint8_t>(raw.begin(), raw.end());
}

using MarkersPtr = std::unique_ptr<radicle_save_markers, void (*)(radicle_save_markers*)>;

}  // namespace

TEST(CApiSaveMarkersReal, OpensEverySaveAndCountsDiscoveredMarkers) {
  const char* location = std::getenv("RADICLE_FO4_SAVE_PATH");
  if (location == nullptr || *location == '\0') {
    GTEST_SKIP() << "set RADICLE_FO4_SAVE_PATH to a .fos file or a Saves folder";
  }
  const auto saves = collect_saves(location);
  if (saves.empty()) GTEST_SKIP() << "RADICLE_FO4_SAVE_PATH holds no .fos save";

  std::string summary;
  for (const auto& path : saves) {
    SCOPED_TRACE(path.filename().string());
    const auto bytes = read_bytes(path);
    ASSERT_FALSE(bytes.empty());

    radicle_save_markers* raw = nullptr;
    ASSERT_EQ(radicle_save_markers_open(bytes.data(), bytes.size(), &raw), RADICLE_STATUS_OK) << radicle_last_error();
    const MarkersPtr markers(raw, radicle_save_markers_free);
    ASSERT_NE(markers.get(), nullptr);

    std::size_t count = 0;
    ASSERT_EQ(radicle_save_markers_count(markers.get(), &count), RADICLE_STATUS_OK) << radicle_last_error();

    std::size_t discovered = 0;
    radicle_save_map_marker first_discovered{};
    for (std::size_t i = 0; i < count; ++i) {
      radicle_save_map_marker marker{};
      ASSERT_EQ(radicle_save_markers_at(markers.get(), i, &marker), RADICLE_STATUS_OK) << radicle_last_error();
      EXPECT_NE(marker.form_id, 0U);
      EXPECT_EQ(marker.visible, (marker.flags & 0x01U) != 0U ? 1 : 0);
      EXPECT_EQ(marker.can_travel_to, (marker.flags & 0x02U) != 0U ? 1 : 0);
      EXPECT_EQ(marker.discovered, (marker.flags & 0x03U) == 0x03U ? 1 : 0);
      if (marker.discovered == 0) continue;
      ++discovered;
      if (first_discovered.form_id == 0U) first_discovered = marker;
    }
    EXPECT_LE(discovered, count);

    fo4::save::SaveFile save;
    std::string error;
    ASSERT_TRUE(fo4::save::parse_save_file_structure(std::as_bytes(std::span(bytes)), save, error)) << error;
    std::size_t expected_discovered = 0;
    const auto expected = fo4::save::read_saved_map_markers(std::as_bytes(std::span(bytes)), save);
    for (const auto& marker : expected) {
      if (marker.discovered()) ++expected_discovered;
    }
    EXPECT_EQ(count, expected.size());
    EXPECT_EQ(discovered, expected_discovered);

    if (first_discovered.form_id != 0U) {
      radicle_save_map_marker found{};
      std::int32_t found_flag = 0;
      ASSERT_EQ(radicle_save_markers_lookup(markers.get(), first_discovered.form_id, &found, &found_flag),
                RADICLE_STATUS_OK) << radicle_last_error();
      EXPECT_EQ(found_flag, 1);
      EXPECT_EQ(found.flags, first_discovered.flags);
      EXPECT_EQ(found.discovered, 1);
    }

    summary += path.filename().string() + ": " + std::to_string(discovered) + " of " + std::to_string(count) + "\n";
  }
  RecordProperty("markers_per_save", summary);
}
