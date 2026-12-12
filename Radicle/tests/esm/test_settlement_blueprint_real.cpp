#include "fo4/environment/environment.hpp"
#include "fo4/forms/settlement_blueprint.hpp"
#include "real_data.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <filesystem>
#include <string>

// Must catch: a blueprint item id that names a placed reference instead of a base object, which would map nothing in a real load order.
TEST(SettlementBlueprintReal, WorkshopItemIdsAreBaseRecordsInTheMasterPlugin) {
  FO4_REQUIRE_DATA_DIR(data_dir, "set FO4_DATA_DIR to installed Fallout 4 data");
  const auto master = std::filesystem::path{data_dir} / "Fallout4.esm";
  if (!std::filesystem::exists(master)) GTEST_SKIP() << "Fallout4.esm is not in FO4_DATA_DIR";
  const std::filesystem::path paths[] = {master};
  const auto env = fo4::env::Environment::load(paths);

  nlohmann::json items = nlohmann::json::array();
  for (const char* id : {"14FBCD", "12EA9B", "157FEB"}) {
    items.push_back({{"name", id}, {"plugin_name", "Fallout4.esm"}, {"FormID", id}, {"posX", 0.0}, {"posY", 0.0},
                     {"posZ", 0.0}, {"rotX", 0.0}, {"rotY", 0.0}, {"rotZ", 0.0}});
  }
  const auto blueprint = fo4::forms::parse_settlement_blueprint(nlohmann::json{{"items", items}}.dump());
  for (const auto& entry : blueprint.items) {
    const auto* winner = env.winner(fo4::FormKey{env.plugins()[0].key, fo4::LocalFormId{static_cast<std::uint32_t>(std::stoul(entry.form_id, nullptr, 16))}});
    ASSERT_NE(winner, nullptr) << entry.form_id;
    const auto signature = winner->record->header.signature.to_string();
    EXPECT_EQ(signature, "FURN") << entry.form_id;
  }
}
