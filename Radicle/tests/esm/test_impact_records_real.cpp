#include "fo4/forms/impact_records.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "official_masters.hpp"
#include "real_data.hpp"
#include "real_data_build.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <string>
#include <vector>

TEST(ImpactRecordsRealData, DecodesEveryShippedIpctAndIpds) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) {
    GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  }
  record_game_build(detect_game_build(dir));

  std::size_t impacts = 0;
  std::size_t sets = 0;
  std::size_t pairs = 0;
  std::size_t decals = 0;
  std::vector<std::string> failures;
  int files = 0;

  for (const char* name : fo4::test::kOfficialMasters) {
    const auto path = std::filesystem::path{dir} / name;
    if (!std::filesystem::exists(path)) continue;
    ++files;
    const auto plugin = fo4::read_plugin_file(path);

    for (const auto* record : fo4::collect_records(plugin)) {
      const auto signature = record->header.signature.to_string();
      try {
        if (signature == "IPCT") {
          const auto impact = fo4::forms::decode_impact(plugin, record->form_key);
          ++impacts;
          if (impact.decal) ++decals;
          if (impact.effect_orientation > 2 || impact.sound_level > 4 || impact.impact_result > 4) {
            failures.push_back(std::string{name} + " " + record->form_key.to_string() +
                               ": enum out of range");
          }
        } else if (signature == "IPDS") {
          const auto set = fo4::forms::decode_impact_data_set(plugin, record->form_key);
          ++sets;
          pairs += set.impacts.size();
        }
      } catch (const std::exception& e) {
        failures.push_back(std::string{name} + " " + record->form_key.to_string() + " " +
                           signature + ": " + e.what());
      }
    }
  }

  if (files == 0) GTEST_SKIP() << "no official masters found under " << dir;
  for (std::size_t i = 0; i < failures.size() && i < 25; ++i) ADD_FAILURE() << failures[i];
  EXPECT_TRUE(failures.empty()) << failures.size() << " record(s) failed to decode";

  EXPECT_GT(impacts, 0u);
  EXPECT_GT(sets, 0u);
  EXPECT_GT(pairs, 0u);
  EXPECT_GT(decals, 0u);
}
