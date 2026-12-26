#include "core_real_common.hpp"
#include "fo4/save/save_file.hpp"
#include <cctype>
#include <iterator>
#include "fo4/save/papyrus_section.hpp"
namespace sec_test_save_header_real {
namespace {
constexpr std::uint32_t k_plausible_max_level = 9999;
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
      if (entry.is_regular_file() && has_fos_extension(entry.path())) {
        saves.push_back(entry.path());
      }
    }
  }
  std::sort(saves.begin(), saves.end());
  return saves;
}
}  // namespace
TEST(SaveHeaderReal, ParsesEveryRealSaveStructurally) {
  const char* location = std::getenv("RADICLE_FO4_SAVE_PATH");
  if (location == nullptr || *location == '\0') {
    GTEST_SKIP() << "set RADICLE_FO4_SAVE_PATH to a .fos file or a Saves folder";
  }
  const auto saves = collect_saves(location);
  if (saves.empty()) {
    GTEST_SKIP() << "RADICLE_FO4_SAVE_PATH holds no .fos save";
  }
  for (const auto& path : saves) {
    SCOPED_TRACE(path.filename().string());
    std::ifstream stream(path, std::ios::binary);
    ASSERT_TRUE(stream.is_open());
    std::vector<char> raw((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    std::vector<std::byte> bytes(raw.size());
    std::transform(raw.begin(), raw.end(), bytes.begin(), [](char ch) { return static_cast<std::byte>(ch); });
    fo4::save::SaveHeader header;
    std::string error;
    ASSERT_TRUE(fo4::save::parse_save_header(bytes, header, error)) << error;
    EXPECT_EQ(header.version, fo4::save::k_save_version);
    EXPECT_GE(header.level, 1U);
    EXPECT_LE(header.level, k_plausible_max_level);
    EXPECT_GT(header.filetime, 0U);
    EXPECT_EQ(header.screenshot.size(),
              std::size_t{header.screenshot_width} * header.screenshot_height * 4U);
    EXPECT_GE(header.screenshot.data(), bytes.data());
    EXPECT_LE(header.screenshot.data() + header.screenshot.size(), bytes.data() + bytes.size());
    EXPECT_FALSE(header.plugins.empty());
  }
  RecordProperty("saves_checked", std::to_string(saves.size()));
}
TEST(SaveHeaderReal, FindsThePlayerReferenceChangeForm) {
  const char* location = std::getenv("RADICLE_FO4_SAVE_PATH");
  if (location == nullptr || *location == '\0') {
    GTEST_SKIP() << "set RADICLE_FO4_SAVE_PATH to a .fos file or a Saves folder";
  }
  const auto saves = collect_saves(location);
  if (saves.empty()) {
    GTEST_SKIP() << "RADICLE_FO4_SAVE_PATH holds no .fos save";
  }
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
    EXPECT_FALSE(fo4::save::find_change_forms(save, 0x00000014U).empty());
  }
}
}  // namespace sec_test_save_header_real
namespace sec_test_save_map_markers_real {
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
}  // namespace sec_test_save_map_markers_real
namespace sec_test_papyrus_section_v3_real {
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
}  // namespace
TEST(PapyrusSectionV3Real, DecodesScriptsInstancesAndReferences) {
  const char* location = std::getenv("RADICLE_FO4_SAVE_PATH");
  if (location == nullptr || *location == '\0') {
    GTEST_SKIP() << "set RADICLE_FO4_SAVE_PATH to a .fos file or a Saves folder";
  }
  const auto saves = collect_saves(location);
  if (saves.empty()) GTEST_SKIP() << "RADICLE_FO4_SAVE_PATH holds no .fos save";
  std::size_t decoded = 0;
  for (const auto& path : saves) {
    SCOPED_TRACE(path.filename().string());
    std::ifstream stream(path, std::ios::binary);
    ASSERT_TRUE(stream.is_open());
    std::vector<char> raw((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    std::vector<std::byte> bytes(raw.size());
    std::transform(raw.begin(), raw.end(), bytes.begin(), [](char ch) { return static_cast<std::byte>(ch); });
    fo4::save::SaveFile save;
    std::string error;
    ASSERT_TRUE(fo4::save::parse_save_file(bytes, save, error)) << error;
    ASSERT_TRUE(save.papyrus.has_value());
    const auto& papyrus = *save.papyrus;
    if (papyrus.header_version != 3U) continue;
    ++decoded;
    EXPECT_GT(papyrus.strings.size(), 10000U);
    EXPECT_GT(papyrus.scripts.size(), 100U);
    EXPECT_GT(papyrus.instances.size(), 1000U);
    EXPECT_GT(papyrus.arrays.size(), 100U);
    EXPECT_FALSE(papyrus.trailing_data.empty());
    std::size_t named_instances = 0;
    for (const auto& instance : papyrus.instances) {
      if (!instance.script_name.empty()) ++named_instances;
    }
    EXPECT_EQ(named_instances, papyrus.instances.size());
    std::size_t script_like_defs = 0;
    for (const auto& def : papyrus.scripts) {
      if (def.name.size() > 6U && def.name.compare(def.name.size() - 6U, 6U, "Script") == 0) ++script_like_defs;
    }
    EXPECT_GT(script_like_defs, 10U);
    for (const auto& reference : papyrus.references) {
      EXPECT_FALSE(reference.type_name.empty());
    }
  }
  EXPECT_GT(decoded, 0U);
  RecordProperty("v3_saves_decoded", std::to_string(decoded));
}
}  // namespace sec_test_papyrus_section_v3_real
