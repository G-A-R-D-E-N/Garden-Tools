#include "fo4/c_api_conflict.h"
#include "fo4/c_api_plugin_ops.h"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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
