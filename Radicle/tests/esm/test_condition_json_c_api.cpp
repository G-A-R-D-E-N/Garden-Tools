#include "test_dialogue_writer_c_api_fixture.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <string>

namespace sec_test_condition_json_c_api {
using namespace test_dialogue_writer_c_api_shared;

std::string conditions_json(radicle_plugin* plugin, radicle_form_key record, const char* scope) {
  std::uint8_t* text = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_plugin_conditions_json(plugin, record, scope, &text, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  std::string out(reinterpret_cast<const char*>(text), size);
  radicle_free_bytes(text);
  return out;
}

TEST_F(DialogueWriterCApi, CapturedPhaseConditionsRestoreOntoAReAddedPhase) {
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin), RADICLE_STATUS_OK);
  const auto scene = rkey(k_scene);
  const char* list = "Phases[2].Completion Conditions";
  ASSERT_EQ(radicle_plugin_insert_scene_phase(plugin, scene, 2, "Last"), RADICLE_STATUS_OK);
  const radicle_condition row{0x20, 0x3F800000u, 42, 0, 0, 0, 0, 0, -1, nullptr, nullptr};
  radicle_condition_write_status status{};
  ASSERT_EQ(radicle_plugin_set_conditions(plugin, scene, list, &row, 1, &status), RADICLE_STATUS_OK);
  const auto captured = conditions_json(plugin, scene, list);

  ASSERT_EQ(radicle_plugin_remove_scene_phase(plugin, scene, 2), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_insert_scene_phase(plugin, scene, 2, "Last"), RADICLE_STATUS_OK);
  ASSERT_EQ(conditions_json(plugin, scene, list), "[]");
  ASSERT_EQ(radicle_plugin_set_conditions_json(plugin, scene, list, captured.c_str(), &status), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(status, RADICLE_CONDITION_UPDATED);
  EXPECT_EQ(conditions_json(plugin, scene, list), captured);
  radicle_plugin_destroy(plugin);
}

TEST_F(DialogueWriterCApi, ConditionJsonKeepsUntouchedRowsAndAppliesAnEdit) {
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin), RADICLE_STATUS_OK);
  const auto scene = rkey(k_scene);
  const char* list = "Phases[1].Start Conditions";
  const auto before = conditions_json(plugin, scene, list);
  radicle_condition_write_status status{};
  ASSERT_EQ(radicle_plugin_set_conditions_json(plugin, scene, list, before.c_str(), &status),
            RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(status, RADICLE_CONDITION_UNCHANGED);

  auto edited = nlohmann::json::parse(before);
  ASSERT_EQ(edited.size(), 1u);
  edited[0]["value"] = 5.0;
  ASSERT_EQ(radicle_plugin_set_conditions_json(plugin, scene, list, edited.dump().c_str(), &status),
            RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(status, RADICLE_CONDITION_UPDATED);
  const auto after = nlohmann::json::parse(conditions_json(plugin, scene, list));
  ASSERT_EQ(after.size(), 1u);
  EXPECT_EQ(after[0]["value"].get<double>(), 5.0);
  EXPECT_EQ(after[0]["function"], edited[0]["function"]);
  radicle_plugin_destroy(plugin);
}

TEST_F(DialogueWriterCApi, ConditionJsonRefusesRowsItCannotWrite) {
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin), RADICLE_STATUS_OK);
  const auto scene = rkey(k_scene);
  const char* list = "Phases[1].Start Conditions";
  const auto before = conditions_json(plugin, scene, list);
  radicle_condition_write_status status{};
  for (const char* rows : {R"([{"function":"GetStage","operator":"==","bogus":1}])",
                           R"([{"function":"GetStage","param1":"000800:Missing.esm"}])",
                           R"([{"function":"NoSuchFunction"}])"}) {
    EXPECT_EQ(radicle_plugin_set_conditions_json(plugin, scene, list, rows, &status),
              RADICLE_STATUS_INVALID_ARGUMENT) << rows;
    EXPECT_NE(std::string(radicle_last_error()).find("#1: "), std::string::npos) << radicle_last_error();
  }
  EXPECT_EQ(conditions_json(plugin, scene, list), before);
  radicle_plugin_destroy(plugin);
}

TEST(ConditionEditorCApi, ListsFunctionsRunOnsAndParameterEditors) {
  std::uint8_t* text = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_condition_editor_json(&text, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto document = nlohmann::json::parse(text, text + size);
  radicle_free_bytes(text);
  const auto holds = [&](const char* key, const char* value) {
    const auto& list = document.at(key);
    return std::find(list.begin(), list.end(), value) != list.end();
  };
  EXPECT_TRUE(holds("functions", "GetStage"));
  EXPECT_TRUE(holds("runOns", "Reference"));
  EXPECT_TRUE(document.at("params").contains("GetStage"));
}

}  // namespace sec_test_condition_json_c_api
