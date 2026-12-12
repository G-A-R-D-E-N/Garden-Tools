#include "fo4/environment/environment.hpp"
#include "fo4/forms/gameplay_rules.hpp"
#include "real_data.hpp"
#include "real_data_build.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <optional>
#include <string_view>

namespace {

using fo4::forms::PlayerBaseStats;

std::optional<std::filesystem::path> master_path() {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) return std::nullopt;
  record_game_build(detect_game_build(dir));
  auto path = std::filesystem::path(dir) / "Fallout4.esm";
  if (!std::filesystem::exists(path)) return std::nullopt;
  return path;
}

std::optional<float> raw_subrecord_float(const fo4::env::Environment& env,
                                         std::string_view editor_id,
                                         fo4::Signature signature,
                                         fo4::Signature subrecord) {
  const auto* ref = env.find_by_editor_id(editor_id, signature);
  if (ref == nullptr || ref->record == nullptr) return std::nullopt;
  for (const auto& sub : ref->record->subrecords) {
    if (sub.signature != subrecord || sub.data.size() != 4U) continue;
    float value = 0.0F;
    std::memcpy(&value, sub.data.data(), sizeof(value));
    return value;
  }
  return std::nullopt;
}

struct SettingCase {
  const char* editor_id;
  std::optional<float> PlayerBaseStats::* slot;
  float expected;
};

}  // namespace

TEST(PlayerBaseStatsReal, ReadsTheShippedFallout4HealthAndActionPointSettings) {
  const auto path = master_path();
  if (!path) GTEST_SKIP() << "set FO4_DATA_DIR for read-only official coverage";
  const std::filesystem::path paths[] = {*path};
  const auto env = fo4::env::Environment::load(paths);

  const auto stats = fo4::forms::player_base_stats(env);
  const auto gmst = fo4::Signature::from_string("GMST");
  const auto data = fo4::Signature::from_string("DATA");

  const SettingCase cases[] = {
      {"fHealthDataValue1", &PlayerBaseStats::health_data_value, 1.1F},
      {"fHealthEnduranceOffset", &PlayerBaseStats::health_endurance_offset, 2.5F},
      {"fPCHealthLevelBonus", &PlayerBaseStats::pc_health_level_bonus, 0.0F},
      {"fAVDHealthStartEndMult", &PlayerBaseStats::health_start_end_mult, 5.0F},
      {"fAVDActionPointsBase", &PlayerBaseStats::action_points_setting_base, 60.0F},
      {"fAVDActionPointsMult", &PlayerBaseStats::action_points_setting_mult, 10.0F},
  };
  for (const auto& entry : cases) {
    SCOPED_TRACE(entry.editor_id);
    const auto& slot = stats.*(entry.slot);
    ASSERT_TRUE(slot.has_value());
    EXPECT_FLOAT_EQ(*slot, entry.expected);
    const auto raw = raw_subrecord_float(env, entry.editor_id, gmst, data);
    ASSERT_TRUE(raw.has_value());
    EXPECT_EQ(*raw, *slot);
  }
  EXPECT_EQ(stats.settings_found, 6U);

  const auto avif = fo4::Signature::from_string("AVIF");
  const auto nam0 = fo4::Signature::from_string("NAM0");
  ASSERT_TRUE(stats.health_default_value.has_value());
  ASSERT_TRUE(stats.action_points_default_value.has_value());
  EXPECT_FLOAT_EQ(*stats.health_default_value, 0.0F);
  EXPECT_FLOAT_EQ(*stats.action_points_default_value, 0.0F);
  const auto health_raw = raw_subrecord_float(env, "Health", avif, nam0);
  const auto action_points_raw = raw_subrecord_float(env, "ActionPoints", avif, nam0);
  ASSERT_TRUE(health_raw.has_value());
  ASSERT_TRUE(action_points_raw.has_value());
  EXPECT_EQ(*health_raw, *stats.health_default_value);
  EXPECT_EQ(*action_points_raw, *stats.action_points_default_value);

  EXPECT_TRUE(env.find_by_editor_id("fPlayerHealthBase", gmst) == nullptr);
  EXPECT_TRUE(env.find_by_editor_id("fPlayerHealthPerLevelBase", gmst) == nullptr);
  EXPECT_TRUE(env.find_by_editor_id("fPlayerActionPointsBase", gmst) == nullptr);
}
