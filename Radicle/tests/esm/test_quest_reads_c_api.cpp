#include "esm_test_helpers.hpp"
#include "fo4/c_api_quest.h"
#include "fo4/seq/seq.hpp"
#include "test_dialogue_writer_c_api_fixture.hpp"

namespace sec_test_quest_reads_c_api {
using namespace test_dialogue_writer_c_api_shared;

namespace {
using Bytes = std::vector<std::byte>;

void write_bytes(const std::filesystem::path& file, const Bytes& bytes) {
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

radicle_env* load(const std::vector<std::string>& paths) {
  std::vector<const char*> raw;
  for (const auto& path : paths) raw.push_back(path.c_str());
  radicle_env* env = nullptr;
  EXPECT_EQ(radicle_env_load(raw.data(), raw.size(), &env), RADICLE_STATUS_OK) << radicle_last_error();
  return env;
}

Bytes override_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", fo4::test::zstr(k_plugin));
  fo4::test::ByteWriter master_data;
  master_data.u32(0);
  master_data.u32(0);
  fo4::test::write_subrecord(out, "DATA", master_data.bytes);
  fo4::test::end_record(out, tes4);
  const auto quests = fo4::test::begin_group(out, "QUST", 0);
  fo4::test::ByteWriter dnam;
  dnam.u16(1);
  for (int i = 0; i < 5; ++i) dnam.u16(0);
  record(out, "QUST", k_quest, {{"EDID", fo4::test::zstr("QuestOverride")}, {"DNAM", dnam.bytes}});
  fo4::test::end_group(out, quests);
  return out.bytes;
}

radicle_condition_spec stage_spec() {
  radicle_condition_spec spec{};
  spec.function = "GetStage";
  spec.compare = ">=";
  spec.value = 10.0;
  spec.param1.form = rkey(k_quest);
  return spec;
}

std::string last_column(const char* row) {
  const std::string text(row);
  return text.substr(text.rfind('\t') + 1);
}
}  // namespace

TEST_F(DialogueWriterCApi, QuestDialogueJoinListsBranchesAndTopicsFromAnOpenPluginSnapshot) {
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin), RADICLE_STATUS_OK);
  const radicle_form_key quest = rkey(k_quest);
  radicle_dialogue_branch_spec branch_spec{};
  branch_spec.editor_id = "JoinBranch";
  branch_spec.category = 1;
  branch_spec.flags = 5;
  radicle_form_key branch{}, topic{};
  ASSERT_EQ(radicle_plugin_create_dialogue_branch(plugin, quest, &branch_spec, &branch), RADICLE_STATUS_OK);
  radicle_dialogue_topic_spec topic_spec{};
  topic_spec.editor_id = "JoinTopic";
  topic_spec.name = "Join";
  topic_spec.priority = 50.0f;
  topic_spec.has_branch = 1;
  topic_spec.branch = branch;
  ASSERT_EQ(radicle_plugin_create_dialogue_topic(plugin, quest, &topic_spec, &topic), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_dialogue_branch_start(plugin, branch, topic), RADICLE_STATUS_OK);

  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_from_plugin(plugin, &env), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_record** branches = nullptr;
  const radicle_record** topics = nullptr;
  size_t branch_count = 0, topic_count = 0;
  ASSERT_EQ(radicle_env_quest_dialogue(env, quest, &branches, &branch_count, &topics, &topic_count), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(branch_count, 1u);
  EXPECT_EQ(topic_count, 2u);

  radicle_dialogue_branch_info info{};
  ASSERT_EQ(radicle_dialogue_branch_decode(env, branches[0], &info), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(info.quest.local_id, k_quest);
  EXPECT_EQ(info.has_category, 1);
  EXPECT_EQ(info.category, 1u);
  EXPECT_EQ(info.has_flags, 1);
  EXPECT_EQ(info.flags, 5u);
  EXPECT_EQ(info.start_topic.local_id, topic.local_id);
  EXPECT_NE(radicle_dialogue_branch_decode(env, topics[0], &info), RADICLE_STATUS_OK);

  size_t in_branch = 0;
  for (size_t i = 0; i < topic_count; ++i) {
    radicle_dialogue_topic_info topic_info{};
    ASSERT_EQ(radicle_dialogue_topic_get_info(env, topics[i], &topic_info), RADICLE_STATUS_OK);
    if (topic_info.branch.plugin != nullptr && topic_info.branch.local_id == branch.local_id) ++in_branch;
  }
  EXPECT_EQ(in_branch, 1u);
  radicle_free_record_array(branches);
  radicle_free_record_array(topics);

  const radicle_record** none_b = nullptr;
  const radicle_record** none_t = nullptr;
  size_t none_bc = 7, none_tc = 7;
  EXPECT_EQ(radicle_env_quest_dialogue(env, rkey(k_bare), &none_b, &none_bc, &none_t, &none_tc), RADICLE_STATUS_OK);
  EXPECT_EQ(none_bc, 0u);
  EXPECT_EQ(none_tc, 0u);
  EXPECT_EQ(none_b, nullptr);
  EXPECT_NE(radicle_env_quest_dialogue(nullptr, quest, &none_b, &none_bc, &none_t, &none_tc), RADICLE_STATUS_OK);
  radicle_env_destroy(env);
  radicle_plugin_destroy(plugin);
}

TEST_F(DialogueWriterCApi, SceneExtrasReportIndexNotesAndDistanceOverrides) {
  auto original = read(build());
  fo4::visit_records(original, [&](fo4::Record& record) {
    if (record.form_key != key(k_scene)) return;
    record.subrecords.push_back(fo4::Subrecord{sig("CNAM"), f32s({750.0f}), false});
    record.subrecords.push_back(fo4::Subrecord{sig("ACTV"), f32s({1250.0f}), false});
    record.original_range.clear();
    original.original_range.clear();
  });
  const auto edited = (root.path / "out" / k_plugin).string();
  const auto bytes = fo4::write_plugin(original);
  write_bytes(edited, bytes);
  radicle_env* env = load({edited});
  ASSERT_NE(env, nullptr);
  const radicle_record* scene = nullptr;
  ASSERT_EQ(radicle_env_winner(env, rkey(k_scene), &scene), RADICLE_STATUS_OK);
  radicle_scene_extras extras{};
  ASSERT_EQ(radicle_scene_extras_decode(env, scene, &extras), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(extras.has_index, 1);
  EXPECT_EQ(extras.index, 0u);
  EXPECT_EQ(extras.has_notes, 1);
  ASSERT_NE(extras.notes, nullptr);
  EXPECT_STREQ(extras.notes, "note");
  EXPECT_EQ(extras.has_camera_distance_override, 1);
  EXPECT_FLOAT_EQ(extras.camera_distance_override, 750.0f);
  EXPECT_EQ(extras.has_dialogue_distance_override, 1);
  EXPECT_FLOAT_EQ(extras.dialogue_distance_override, 1250.0f);

  const radicle_record* bare = nullptr;
  ASSERT_EQ(radicle_env_winner(env, rkey(k_template), &bare), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_scene_extras_decode(env, bare, &extras), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(extras.has_notes, 0);
  EXPECT_EQ(extras.notes, nullptr);
  EXPECT_EQ(extras.has_camera_distance_override, 0);
  EXPECT_EQ(extras.has_dialogue_distance_override, 0);
  radicle_env_destroy(env);
}

TEST(QuestReadsCApi, ClassicFieldNamesMatchTheStoredCodes) {
  EXPECT_STREQ(radicle_fragment_event_name(1), "OnBegin");
  EXPECT_STREQ(radicle_fragment_event_name(2), "OnEnd");
  EXPECT_STREQ(radicle_fragment_event_name(4), "OnChange");
  EXPECT_EQ(radicle_fragment_event_name(3), nullptr);
  EXPECT_STREQ(radicle_scene_phase_fragment_field(1), "startFragment");
  EXPECT_STREQ(radicle_scene_phase_fragment_field(2), "completionFragment");
  EXPECT_EQ(radicle_scene_phase_fragment_field(0), nullptr);
  EXPECT_STREQ(radicle_scene_fragment_field(0), "beginFragment");
  EXPECT_STREQ(radicle_scene_fragment_field(1), "endFragment");
  EXPECT_STREQ(radicle_scene_action_seconds_field(0, 1), "loopingMax");
  EXPECT_STREQ(radicle_scene_action_seconds_field(0, 0), "loopingMin");
  EXPECT_STREQ(radicle_scene_action_seconds_field(6, 1), "loopingMax");
  EXPECT_EQ(radicle_scene_action_seconds_field(6, 0), nullptr);
  EXPECT_STREQ(radicle_scene_action_seconds_field(2, 1), "timerMax");
  EXPECT_STREQ(radicle_scene_action_seconds_field(2, 0), "timerMin");
  EXPECT_EQ(radicle_scene_action_seconds_field(1, 1), nullptr);
  EXPECT_STREQ(radicle_scene_action_head_tracking_field(0), "headtracking");
  EXPECT_STREQ(radicle_scene_action_head_tracking_field(3), "npcHeadtracking");
  EXPECT_STREQ(radicle_scene_action_head_tracking_field(5), "npcHeadtracking");
  EXPECT_EQ(radicle_scene_action_head_tracking_field(2), nullptr);
}

TEST(QuestReadsCApi, ConditionDescribeReportsOperatorFlagsRunOnAndParameterTypes) {
  radicle_condition rows[4]{};
  rows[0].flags_byte = 0x60;
  rows[0].comparison_raw = 0x41200000u;
  rows[0].function = 58;
  rows[0].unknown3 = -1;
  rows[1].flags_byte = static_cast<uint8_t>((5u << 5) | 0x01u | 0x04u);
  rows[1].function = 576;
  rows[1].run_on = 2;
  rows[2].flags_byte = static_cast<uint8_t>(6u << 5);
  rows[2].function = 0xFFFF;
  rows[3].flags_byte = static_cast<uint8_t>(0x02u | 0x08u | 0x10u);
  rows[3].function = 58;
  radicle_condition_description out[4]{};
  ASSERT_EQ(radicle_condition_describe(rows, 4, out), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_STREQ(out[0].function_name, "GetStage");
  EXPECT_EQ(out[0].compare_operator, 3);
  EXPECT_STREQ(out[0].compare_symbol, ">=");
  EXPECT_DOUBLE_EQ(out[0].comparison, 10.0);
  EXPECT_STREQ(out[0].run_on_name, "Subject");
  EXPECT_STREQ(out[0].param1_type, "quest");
  EXPECT_EQ(out[0].param2_type, nullptr);
  EXPECT_EQ(out[0].or_next, 0);
  EXPECT_EQ(out[1].compare_operator, 5);
  EXPECT_STREQ(out[1].compare_symbol, "<=");
  EXPECT_EQ(out[1].or_next, 1);
  EXPECT_EQ(out[1].use_global, 1);
  EXPECT_EQ(out[1].event_data, 1);
  EXPECT_STREQ(out[1].run_on_name, "Reference");
  EXPECT_EQ(out[2].function_name, nullptr);
  EXPECT_EQ(out[2].compare_operator, 6);
  EXPECT_EQ(out[2].compare_symbol, nullptr);
  EXPECT_EQ(out[3].uses_aliases, 1);
  EXPECT_EQ(out[3].pack_data, 1);
  EXPECT_EQ(out[3].swap_subject_target, 1);
  EXPECT_NE(radicle_condition_describe(nullptr, 1, out), RADICLE_STATUS_OK);
}

TEST_F(DialogueWriterCApi, ConditionSpecWritesRootAndScopedConditionsOnSceneAndInfo) {
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin), RADICLE_STATUS_OK);
  const auto spec = stage_spec();
  radicle_condition_write_status status{};
  ASSERT_EQ(radicle_plugin_set_conditions_from_spec(plugin, rkey(k_scene), nullptr, &spec, 1, &status), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(status, RADICLE_CONDITION_UPDATED);
  ASSERT_EQ(radicle_plugin_set_conditions_from_spec(plugin, rkey(k_scene), "Phases[1].Start Conditions", &spec, 1, &status),
            RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(status, RADICLE_CONDITION_UPDATED);
  radicle_condition_spec global = stage_spec();
  global.function = "GetGlobalValue";
  global.param1.form = rkey(k_glob);
  global.use_global = 1;
  global.global = rkey(k_glob);
  global.or_next = 1;
  ASSERT_EQ(radicle_plugin_set_conditions_from_spec(plugin, rkey(k_info), nullptr, &global, 1, &status), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(status, RADICLE_CONDITION_UPDATED);

  radicle_condition_spec bad = stage_spec();
  bad.function = "NoSuchFunction";
  EXPECT_EQ(radicle_plugin_set_conditions_from_spec(plugin, rkey(k_scene), nullptr, &bad, 1, &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  bad = stage_spec();
  bad.param1.form = radicle_form_key{"Elsewhere.esp", 0x800};
  EXPECT_EQ(radicle_plugin_set_conditions_from_spec(plugin, rkey(k_scene), nullptr, &bad, 1, &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  bad = stage_spec();
  bad.compare = "=>";
  EXPECT_EQ(radicle_plugin_set_conditions_from_spec(plugin, rkey(k_scene), nullptr, &bad, 1, &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  bad = stage_spec();
  bad.run_on = "Nobody";
  EXPECT_EQ(radicle_plugin_set_conditions_from_spec(plugin, rkey(k_scene), nullptr, &bad, 1, &status),
            RADICLE_STATUS_INVALID_ARGUMENT);

  const auto output = (root.path / "out" / k_plugin).string();
  ASSERT_EQ(radicle_plugin_write_file(plugin, output.c_str()), RADICLE_STATUS_OK);
  radicle_plugin_destroy(plugin);
  radicle_env* env = load({output});
  ASSERT_NE(env, nullptr);
  const radicle_record* scene = nullptr;
  ASSERT_EQ(radicle_env_winner(env, rkey(k_scene), &scene), RADICLE_STATUS_OK);
  const radicle_condition_list* list = nullptr;
  ASSERT_EQ(radicle_record_conditions(env, scene, nullptr, &list), RADICLE_STATUS_OK);
  ASSERT_EQ(list->count, 1u);
  EXPECT_EQ(list->rows[0].function, 58u);
  EXPECT_EQ(list->rows[0].flags_byte, 0x60u);
  EXPECT_EQ(list->rows[0].comparison_raw, 0x41200000u);
  EXPECT_EQ(list->rows[0].param1, 0x800);
  EXPECT_EQ(list->rows[0].run_on, 0u);
  EXPECT_EQ(list->rows[0].unknown3, -1);
  radicle_condition_list_free(list);
  ASSERT_EQ(radicle_record_conditions(env, scene, "Phases[1].Start Conditions", &list), RADICLE_STATUS_OK);
  ASSERT_EQ(list->count, 1u);
  EXPECT_EQ(list->rows[0].function, 58u);
  radicle_condition_list_free(list);
  ASSERT_EQ(radicle_record_conditions(env, scene, "Phases[1].Completion Conditions", &list), RADICLE_STATUS_OK);
  EXPECT_EQ(list->count, 0u);
  radicle_condition_list_free(list);

  const radicle_record* info = nullptr;
  ASSERT_EQ(radicle_env_winner(env, rkey(k_info), &info), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_record_conditions(env, info, nullptr, &list), RADICLE_STATUS_OK);
  ASSERT_EQ(list->count, 1u);
  EXPECT_EQ(list->rows[0].function, 74u);
  EXPECT_EQ(list->rows[0].flags_byte, 0x65u);
  EXPECT_EQ(list->rows[0].comparison_raw, k_glob);
  EXPECT_EQ(list->rows[0].param1, static_cast<int32_t>(k_glob));
  radicle_condition_list_free(list);
  radicle_env_destroy(env);
}

TEST_F(DialogueWriterCApi, VersionInPluginAndRecordVariantsReadTheChosenQuestVersion) {
  const auto over = (root.path / "out" / "Over.esp").string();
  write_bytes(over, override_plugin());
  radicle_env* env = load({path.string(), over});
  ASSERT_NE(env, nullptr);
  const radicle_record* winner = nullptr;
  ASSERT_EQ(radicle_env_winner(env, rkey(k_quest), &winner), RADICLE_STATUS_OK);
  const radicle_record* base = nullptr;
  const radicle_record* top = nullptr;
  ASSERT_EQ(radicle_env_version_in_plugin(env, rkey(k_quest), k_plugin, &base), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_env_version_in_plugin(env, rkey(k_quest), "Over.esp", &top), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_NE(base, winner);
  EXPECT_EQ(top, winner);
  const radicle_record* missing = base;
  EXPECT_EQ(radicle_env_version_in_plugin(env, rkey(k_quest), "Nope.esp", &missing), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(missing, nullptr);
  EXPECT_EQ(radicle_env_version_in_plugin(env, rkey(k_topic), "Over.esp", &missing), RADICLE_STATUS_NOT_FOUND);

  char** rows = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_quest_runtime_rows_record(env, base, &rows, &count), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_GE(count, 1u);
  EXPECT_EQ(last_column(rows[0]), "0");
  radicle_free_string_array(rows, count);
  ASSERT_EQ(radicle_quest_runtime_rows_record(env, top, &rows, &count), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_GE(count, 1u);
  EXPECT_EQ(last_column(rows[0]), "1");
  radicle_free_string_array(rows, count);
  ASSERT_EQ(radicle_quest_runtime_rows_env(env, rkey(k_quest), &rows, &count), RADICLE_STATUS_OK);
  ASSERT_GE(count, 1u);
  EXPECT_EQ(last_column(rows[0]), "1");
  radicle_free_string_array(rows, count);

  radicle_quest_property* properties = nullptr;
  ASSERT_EQ(radicle_quest_runtime_properties_record(env, base, &properties, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0u);
  radicle_free_quest_properties(properties, count);
  radicle_quest_structure* structure = nullptr;
  ASSERT_EQ(radicle_quest_structure_read_record(env, base, &structure), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_NE(structure, nullptr);
  radicle_quest_structure_destroy(structure);

  const radicle_record* topic = nullptr;
  ASSERT_EQ(radicle_env_winner(env, rkey(k_topic), &topic), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_quest_runtime_rows_record(env, topic, &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(rows, nullptr);
  structure = nullptr;
  EXPECT_EQ(radicle_quest_structure_read_record(env, topic, &structure), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(structure, nullptr);
  radicle_env_destroy(env);
}

}  // namespace sec_test_quest_reads_c_api
