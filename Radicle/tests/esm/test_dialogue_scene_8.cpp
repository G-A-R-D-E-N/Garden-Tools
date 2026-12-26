#include "esm_test_helpers.hpp"
#include "fo4/plugin/vmad_writer.hpp"
#include "test_dialogue_writer_c_api_fixture.hpp"

#include <nlohmann/json.hpp>

namespace sec_test_dialogue_writer_c_api_p8 {
using namespace test_dialogue_writer_c_api_shared;
using nlohmann::json;

namespace {

json take_json(std::uint8_t* bytes, std::size_t size) {
  std::string text;
  if (bytes != nullptr) text.assign(reinterpret_cast<const char*>(bytes), size);
  radicle_free_bytes(bytes);
  return json::parse(text);
}

}  // namespace

TEST_F(DialogueWriterCApi, SceneMovesReorderPhasesAndActionsAndMapStatuses) {
  const auto file = path.string();
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(file.c_str(), &plugin), RADICLE_STATUS_OK);
  const radicle_form_key scene = rkey(k_scene), quest = rkey(k_quest);
  ASSERT_EQ(radicle_plugin_insert_scene_phase(plugin, scene, 1, "Middle"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_move_scene_phase(plugin, scene, 0, 2), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(radicle_plugin_move_scene_phase(plugin, scene, 1, 1), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_move_scene_phase(plugin, scene, 0, 9), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_move_scene_phase(plugin, scene, 9, 0), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_move_scene_phase(plugin, rkey(0x8FF), 0, 1), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_move_scene_phase(plugin, quest, 0, 1), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_move_scene_phase(nullptr, scene, 0, 1), RADICLE_STATUS_INVALID_ARGUMENT);

  ASSERT_EQ(radicle_plugin_write_file(plugin, file.c_str()), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_plugin_destroy(plugin);
  const char* paths[] = {file.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_record* record = nullptr;
  ASSERT_EQ(radicle_env_winner(env, scene, &record), RADICLE_STATUS_OK);
  const radicle_scene_info* decoded = nullptr;
  ASSERT_EQ(radicle_scene_decode(env, record, &decoded), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(decoded->phase_count, 3u);
  EXPECT_STREQ(decoded->phases[0].name, "Middle");
  EXPECT_STREQ(decoded->phases[1].name, "");
  EXPECT_STREQ(decoded->phases[2].name, "Start");
  radicle_scene_free(decoded);
  radicle_env_destroy(env);
}

TEST_F(DialogueWriterCApi, ScenePhaseMoveRemapsStartSceneEntriesThatTargetTheScene) {
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin), RADICLE_STATUS_OK);
  const radicle_form_key scene = rkey(k_scene);
  ASSERT_EQ(radicle_plugin_insert_scene_phase(plugin, scene, 1, "Middle"), RADICLE_STATUS_OK);
  size_t actions = 0;
  ASSERT_EQ(radicle_plugin_scene_group_count(plugin, scene, RADICLE_SCENE_PART_ACTION, &actions), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_insert_scene_action(plugin, scene, actions, 4), RADICLE_STATUS_OK) << radicle_last_error();
  for (uint16_t phase = 0; phase < 3; ++phase) {
    radicle_scene_start_entry_spec spec{};
    spec.scene = scene;
    spec.phase_index = phase;
    ASSERT_EQ(radicle_plugin_insert_scene_start_scene(plugin, scene, actions, phase, &spec), RADICLE_STATUS_OK)
        << radicle_last_error();
  }
  ASSERT_EQ(radicle_plugin_move_scene_phase(plugin, scene, 0, 2), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_scene_start_entries* entries = nullptr;
  ASSERT_EQ(radicle_plugin_scene_start_scenes(plugin, scene, actions, &entries), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(entries->count, 3u);
  EXPECT_EQ(entries->entries[0].phase_index, 2);
  EXPECT_EQ(entries->entries[1].phase_index, 0);
  EXPECT_EQ(entries->entries[2].phase_index, 1);
  radicle_scene_start_entries_free(entries);
  radicle_plugin_destroy(plugin);
}

// Regression: a move must be refused when an unreadable scene still names the moved scene.
TEST_F(DialogueWriterCApi, ScenePhaseMoveIsRefusedWhenAReferringSceneIsUnreadable) {
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin), RADICLE_STATUS_OK);
  const radicle_form_key scene = rkey(k_scene);
  size_t actions = 0;
  ASSERT_EQ(radicle_plugin_scene_group_count(plugin, scene, RADICLE_SCENE_PART_ACTION, &actions), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_insert_scene_action(plugin, scene, actions, 4), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_scene_start_entry_spec entry{};
  entry.scene = scene;
  ASSERT_EQ(radicle_plugin_insert_scene_start_scene(plugin, scene, actions, 0, &entry), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(radicle_plugin_insert_scene_phase(plugin, scene, 1, "Middle"), RADICLE_STATUS_OK);
  radicle_scene_spec spec{};
  spec.editor_id = "Referring scene";
  radicle_form_key added{};
  ASSERT_EQ(radicle_plugin_create_scene(plugin, rkey(k_quest), &spec, &added), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto added_id = added.local_id;
  ASSERT_EQ(radicle_plugin_write_file(plugin, path.string().c_str()), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_plugin_destroy(plugin);

  auto saved = fo4::read_plugin_file(path);
  const fo4::FormKey target{saved.key, fo4::LocalFormId{k_scene}};
  const auto* source = fo4::find_record(saved, target);
  const auto* other = fo4::find_record(saved, fo4::FormKey{saved.key, fo4::LocalFormId{added_id}});
  ASSERT_NE(source, nullptr);
  ASSERT_NE(other, nullptr);
  auto& referring = const_cast<fo4::Record&>(*other);
  referring.subrecords = source->subrecords;
  referring.subrecords.push_back(fo4::Subrecord{fo4::sig("NEXT"), {}});
  EXPECT_THROW(fo4::move_scene_phase(saved, target, 0, 1), fo4::schema::ScalarError);
}

TEST_F(DialogueWriterCApi, SceneActionMoveRenumbersAndMapsStatuses) {
  const auto file = path.string();
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(file.c_str(), &plugin), RADICLE_STATUS_OK);
  const radicle_form_key scene = rkey(k_scene);
  ASSERT_EQ(radicle_plugin_insert_scene_action(plugin, scene, 1, 2), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_scene_action_name(plugin, scene, 1, "Inserted"), RADICLE_STATUS_OK);
  size_t count = 0;
  ASSERT_EQ(radicle_plugin_scene_group_count(plugin, scene, RADICLE_SCENE_PART_ACTION, &count), RADICLE_STATUS_OK);
  ASSERT_GE(count, 2u);
  EXPECT_EQ(radicle_plugin_move_scene_action(plugin, scene, 1, 0), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(radicle_plugin_move_scene_action(plugin, scene, 0, count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_move_scene_action(plugin, rkey(0x8FF), 0, 1), RADICLE_STATUS_NOT_FOUND);

  ASSERT_EQ(radicle_plugin_write_file(plugin, file.c_str()), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_plugin_destroy(plugin);
  const char* paths[] = {file.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_record* record = nullptr;
  ASSERT_EQ(radicle_env_winner(env, scene, &record), RADICLE_STATUS_OK);
  const radicle_scene_info* decoded = nullptr;
  ASSERT_EQ(radicle_scene_decode(env, record, &decoded), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(decoded->action_count, count);
  EXPECT_STREQ(decoded->actions[0].name, "Inserted");
  for (size_t index = 0; index < decoded->action_count; ++index) {
    ASSERT_EQ(decoded->actions[index].has_index, 1);
    EXPECT_EQ(decoded->actions[index].index, decoded->actions[0].index + index);
  }
  radicle_scene_free(decoded);
  radicle_env_destroy(env);
}

TEST_F(DialogueWriterCApi, BulkTopicSplitsLinesAndLeavesThePluginUntouchedOnFailure) {
  const auto file = path.string();
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(file.c_str(), &plugin), RADICLE_STATUS_OK);
  radicle_dialogue_topic_spec spec{};
  spec.editor_id = "BulkTopic";
  spec.name = "Bulk";
  spec.priority = 50.0f;
  const auto original = bytes_of(plugin);
  const std::string long_line = "First sentence here. Second sentence follows right after it. Third one ends the line!";
  const auto lines = json::array({"Short line.", long_line}).dump();
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_plugin_create_dialogue_topic_bulk(plugin, rkey(k_quest), &spec, lines.c_str(), 40, &bytes, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto created = take_json(bytes, size);
  EXPECT_NE(bytes_of(plugin), original);
  ASSERT_EQ(created["infos"].size(), 2u);
  EXPECT_EQ(created["infos"][0]["responses"], (json::array({"Short line."})));
  const auto& split = created["infos"][1]["responses"];
  ASSERT_GE(split.size(), 2u);
  EXPECT_EQ(split[0], "First sentence here.");
  for (const auto& piece : split) EXPECT_LE(piece.get<std::string>().size(), 40u);

  const auto before = bytes_of(plugin);
  EXPECT_EQ(radicle_plugin_create_dialogue_topic_bulk(plugin, rkey(k_quest), &spec, R"(["fine","   "])", 40, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bytes, nullptr);
  EXPECT_EQ(bytes_of(plugin), before);
  EXPECT_EQ(radicle_plugin_create_dialogue_topic_bulk(plugin, rkey(k_quest), &spec, "[]", 40, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_create_dialogue_topic_bulk(plugin, rkey(k_quest), &spec, lines.c_str(), 5000, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_create_dialogue_topic_bulk(plugin, rkey(k_quest), &spec, R"(["fine",2])", 40, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_create_dialogue_topic_bulk(plugin, rkey(0x8FF), &spec, lines.c_str(), 40, &bytes, &size),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(bytes_of(plugin), before);
  radicle_plugin_destroy(plugin);
}

TEST_F(DialogueWriterCApi, ExportThenImportRoundTripsEditedResponseText) {
  const auto file = path.string();
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(file.c_str(), &plugin), RADICLE_STATUS_OK);
  author_topic_with_two_infos(plugin);
  ASSERT_EQ(radicle_plugin_write_file(plugin, file.c_str()), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_plugin_destroy(plugin);

  const char* paths[] = {file.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_env_export_dialogue(env, 0, nullptr, nullptr, nullptr, &bytes, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto exported = take_json(bytes, size);
  EXPECT_EQ(exported["plugin"], k_plugin);
  EXPECT_GE(exported["rows"].get<size_t>(), 2u);
  EXPECT_EQ(exported["missingVoice"], exported["rows"]);
  ASSERT_EQ(exported["lines"].size(), exported["rows"].get<size_t>());
  EXPECT_FALSE(exported["lines"][0]["fuzFound"].get<bool>());
  EXPECT_TRUE(exported["lines"][0]["lipPath"].is_string());
  EXPECT_TRUE(exported["lines"][0]["filename"].get<std::string>().ends_with(
      "_" + std::to_string(exported["lines"][0]["response"].get<int>())));
  const auto info_key = exported["lines"][0]["infoFormKey"].get<std::string>();
  auto text = exported["text"].get<std::string>();
  const auto at = text.find("Hello, friend");
  ASSERT_NE(at, std::string::npos);

  const auto quest = rkey(k_quest);
  ASSERT_EQ(radicle_env_export_dialogue(env, 0, &quest, nullptr, nullptr, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_json(bytes, size)["rows"], exported["rows"]);
  EXPECT_EQ(radicle_env_export_dialogue(env, 3, nullptr, nullptr, nullptr, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bytes, nullptr);
  radicle_env_destroy(env);

  text.replace(at, std::string("Hello, friend").size(), "Greetings, friend");
  ASSERT_EQ(radicle_plugin_read_file(file.c_str(), &plugin), RADICLE_STATUS_OK);
  const auto untouched = bytes_of(plugin);
  const auto info = rkey(static_cast<std::uint32_t>(std::stoul(info_key, nullptr, 16)));
  ASSERT_EQ(radicle_plugin_info_voice_paths(plugin, info, "MaleEvenToned", nullptr, nullptr, &bytes, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto voice = take_json(bytes, size);
  ASSERT_FALSE(voice["paths"].empty());
  EXPECT_NE(voice["paths"][0].get<std::string>().find("MaleEvenToned"), std::string::npos);
  EXPECT_EQ(radicle_plugin_info_voice_paths(plugin, quest, "MaleEvenToned", nullptr, nullptr, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_info_voice_paths(plugin, info, "MaleEvenToned", nullptr, "xwm", &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_plugin_import_dialogue(plugin, text.c_str(), 0, &bytes, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  auto report = take_json(bytes, size);
  EXPECT_EQ(report["applied"], 1u);
  EXPECT_FALSE(report["staged"].get<bool>());
  EXPECT_EQ(bytes_of(plugin), untouched);

  ASSERT_EQ(radicle_plugin_import_dialogue(plugin, text.c_str(), 1, &bytes, &size), RADICLE_STATUS_OK);
  report = take_json(bytes, size);
  EXPECT_EQ(report["applied"], 1u);
  EXPECT_TRUE(report["staged"].get<bool>());
  EXPECT_NE(bytes_of(plugin), untouched);
  ASSERT_EQ(radicle_plugin_import_dialogue(plugin, text.c_str(), 1, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_json(bytes, size)["applied"], 0u);

  EXPECT_EQ(radicle_plugin_import_dialogue(plugin, "", 1, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_import_dialogue(nullptr, text.c_str(), 1, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_plugin_destroy(plugin);
}

}  // namespace sec_test_dialogue_writer_c_api_p8
