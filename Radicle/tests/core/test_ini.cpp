#include "fo4/c_api.h"
#include "fo4/c_api_loadorder.h"
#include "fo4/core/ini.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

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
