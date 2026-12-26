#include "esm_test_helpers.hpp"
#include "esm_dialogue_audio_fixture.hpp"
#include "test_dialogue_writer_c_api_fixture.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_dialogue.h"
#include "fo4/c_api_env.h"
#include "fo4/forms/dialogue.hpp"
#include "fo4/forms/scene.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/record_constraints.hpp"
#include <fstream>
#include <tuple>

namespace sec_test_scene_create {
namespace {
using namespace fo4::test::dialogue;
Bytes quest_only_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0x900, 1.0f, 0);
  const auto quests = fo4::test::begin_group(out, "QUST", 0);
  record(out, "QUST", k_quest, {{"EDID", zstr("Quest")}});
  fo4::test::end_group(out, quests);
  return out.bytes;
}
const fo4::Record* find(fo4::Plugin& plugin, std::uint32_t local) { return fo4::find_record(plugin, key(local)); }
const fo4::Group* quest_children(const fo4::Plugin& plugin) {
  for (const auto& group : plugin.groups) {
    if (group.header.group_type != 0) continue;
    for (const auto& child : group.children) {
      const auto* nested = std::get_if<fo4::Group>(&child);
      if (nested != nullptr && nested->header.group_type == 10 && nested->header.label_as_u32() == k_quest) { return nested; }
    }
  }
  return nullptr;
}
}  // namespace
TEST(SceneCreate, NewSceneCarriesEdidAndParentQuestLink) {
  auto plugin = read(build());
  const auto created = fo4::forms::create_scene(plugin, key(k_quest), "Encore");
  EXPECT_EQ(created, key(0x900));
  const auto* record = find(plugin, 0x900);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(record->header.signature, sig("SCEN"));
  ASSERT_EQ(record->subrecords.size(), 2u);
  EXPECT_EQ(record->subrecords[0].signature, sig("EDID"));
  EXPECT_EQ(record->subrecords[1].signature, sig("PNAM"));
  EXPECT_EQ(record->subrecords[1].data, words({k_quest}));
  const auto* children = quest_children(plugin);
  ASSERT_NE(children, nullptr);
  ASSERT_FALSE(children->children.empty());
  const auto* last = std::get_if<fo4::Record>(&children->children.back());
  ASSERT_NE(last, nullptr);
  EXPECT_EQ(last->form_key, created);
  const auto reloaded = reload(plugin);
  const auto* reread = fo4::find_record(reloaded, created);
  ASSERT_NE(reread, nullptr);
  ASSERT_EQ(reread->subrecords.size(), 2u);
  EXPECT_EQ(reread->subrecords[1].signature, sig("PNAM"));
  EXPECT_EQ(reread->subrecords[1].data, words({k_quest}));
}
TEST(SceneCreate, QuestWithoutChildrenGroupGainsAnAdjacentGroup) {
  auto plugin = read(quest_only_plugin());
  const auto created = fo4::forms::create_scene(plugin, key(k_quest), "Encore");
  EXPECT_EQ(created, key(0x900));
  ASSERT_EQ(plugin.groups.size(), 1u);
  const auto& top = plugin.groups.front();
  ASSERT_EQ(top.children.size(), 2u);
  const auto* quest = std::get_if<fo4::Record>(&top.children[0]);
  ASSERT_NE(quest, nullptr);
  EXPECT_EQ(quest->form_key, key(k_quest));
  const auto* children = std::get_if<fo4::Group>(&top.children[1]);
  ASSERT_NE(children, nullptr);
  EXPECT_EQ(children->header.group_type, 10);
  EXPECT_EQ(children->header.label_as_u32(), k_quest);
  ASSERT_EQ(children->children.size(), 1u);
  const auto* scene = std::get_if<fo4::Record>(&children->children[0]);
  ASSERT_NE(scene, nullptr);
  EXPECT_EQ(scene->form_key, created);
}
Bytes one_master_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  std::string master{"Base.esm"};
  master.push_back('\0');
  fo4::test::write_subrecord(out, "MAST", std::string_view{master});
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, tes4);
  const auto quests = fo4::test::begin_group(out, "QUST", 0);
  record(out, "QUST", 0x01000800, {{"EDID", zstr("Quest")}});
  fo4::test::end_group(out, quests);
  return out.bytes;
}
TEST(SceneCreate, ChildGroupLabelHoldsTheEncodedQuestFormId) {
  auto plugin = read(one_master_plugin());
  const auto created = fo4::forms::create_scene(plugin, key(k_quest), "Encore");
  const fo4::Group* children = nullptr;
  for (const auto& group : plugin.groups) {
    if (group.header.group_type != 0) continue;
    for (const auto& child : group.children) {
      const auto* nested = std::get_if<fo4::Group>(&child);
      if (nested != nullptr && nested->header.group_type == 10) children = nested;
    }
  }
  ASSERT_NE(children, nullptr);
  EXPECT_EQ(children->header.label_as_u32(), 0x01000800u);
  const auto reloaded = reload(plugin);
  const auto* reread = fo4::find_record(reloaded, created);
  ASSERT_NE(reread, nullptr);
}
Bytes two_quest_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0x900, 1.0f, 0);
  const auto quests = fo4::test::begin_group(out, "QUST", 0);
  record(out, "QUST", k_quest, {{"EDID", zstr("First")}});
  const auto first = child_group(out, k_quest, 10);
  record(out, "SCEN", 0x820, {{"EDID", zstr("Old")}, {"PNAM", words({k_quest})}});
  fo4::test::end_group(out, first);
  record(out, "QUST", 0x810, {{"EDID", zstr("Second")}});
  fo4::test::end_group(out, quests);
  return out.bytes;
}
TEST(SceneCreate, SceneForSecondQuestCreatesGroupBesideFirstQuestGroup) {
  auto plugin = read(two_quest_plugin());
  const auto created = fo4::forms::create_scene(plugin, key(0x810), "Encore");
  const fo4::Group* second = nullptr;
  for (const auto& group : plugin.groups) {
    if (group.header.group_type != 0) continue;
    for (const auto& child : group.children) {
      const auto* nested = std::get_if<fo4::Group>(&child);
      if (nested != nullptr && nested->header.group_type == 10 && nested->header.label_as_u32() == 0x810) { second = nested; }
    }
  }
  ASSERT_NE(second, nullptr);
  ASSERT_EQ(second->children.size(), 1u);
  const auto* scene = std::get_if<fo4::Record>(&second->children[0]);
  ASSERT_NE(scene, nullptr);
  EXPECT_EQ(scene->form_key, created);
}
Bytes both_quest_children_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0x900, 1.0f, 0);
  const auto quests = fo4::test::begin_group(out, "QUST", 0);
  record(out, "QUST", k_quest, {{"EDID", zstr("First")}});
  const auto first = child_group(out, k_quest, 10);
  record(out, "SCEN", 0x820, {{"EDID", zstr("Old")}, {"PNAM", words({k_quest})}});
  fo4::test::end_group(out, first);
  record(out, "QUST", 0x810, {{"EDID", zstr("Second")}});
  const auto second = child_group(out, 0x810, 10);
  record(out, "SCEN", 0x830, {{"EDID", zstr("Prior")}, {"PNAM", words({0x810})}});
  fo4::test::end_group(out, second);
  fo4::test::end_group(out, quests);
  return out.bytes;
}
TEST(SceneCreate, SceneForSecondQuestReusesItsExistingChildrenGroup) {
  auto plugin = read(both_quest_children_plugin());
  const auto created = fo4::forms::create_scene(plugin, key(0x810), "Encore");
  std::size_t children_groups = 0;
  const fo4::Group* second = nullptr;
  for (const auto& group : plugin.groups) {
    if (group.header.group_type != 0) continue;
    for (const auto& child : group.children) {
      const auto* nested = std::get_if<fo4::Group>(&child);
      if (nested == nullptr || nested->header.group_type != 10) continue;
      ++children_groups;
      if (nested->header.label_as_u32() == 0x810) second = nested;
    }
  }
  EXPECT_EQ(children_groups, 2u);
  ASSERT_NE(second, nullptr);
  ASSERT_EQ(second->children.size(), 2u);
  const auto* scene = std::get_if<fo4::Record>(&second->children[1]);
  ASSERT_NE(scene, nullptr);
  EXPECT_EQ(scene->form_key, created);
}
TEST(SceneCreate, RefusalsLeaveThePluginUnchanged) {
  auto plugin = read(build());
  const auto before = fo4::write_plugin(plugin);
  EXPECT_THROW(static_cast<void>(fo4::forms::create_scene(plugin, key(0x8FF), "Encore")), fo4::forms::SceneError);
  EXPECT_THROW(static_cast<void>(fo4::forms::create_scene(plugin, key(k_topic), "Encore")), fo4::forms::SceneError);
  EXPECT_THROW(static_cast<void>(fo4::forms::create_scene(plugin, key(k_quest), "")), fo4::forms::SceneError);
  EXPECT_THROW(static_cast<void>(fo4::forms::create_scene(plugin, key(k_quest), "Scene")), fo4::forms::SceneError);
  EXPECT_THROW(static_cast<void>(fo4::forms::create_scene(plugin, key(k_quest), "SCENE")), fo4::forms::SceneError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
namespace {
radicle_form_key rkey(std::uint32_t id) { return radicle_form_key{k_plugin, id}; }
class SceneCreateCApi : public testing::Test {
protected:
  void SetUp() override {
    std::filesystem::create_directories(root.path / "out");
    path = root.path / k_plugin;
    const auto bytes = build();
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  TempRoot root;
  std::filesystem::path path;
};
}  // namespace
TEST_F(SceneCreateCApi, CreateSceneMapsStatusesAndSurvivesReload) {
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin), RADICLE_STATUS_OK);
  const radicle_scene_spec encore{"Encore", 0, 0};
  radicle_form_key created{nullptr, 0};
  EXPECT_EQ(radicle_plugin_create_scene(plugin, rkey(k_quest), &encore, &created), RADICLE_STATUS_OK);
  EXPECT_STREQ(created.plugin, k_plugin);
  EXPECT_EQ(created.local_id, 0x900u);
  size_t phases = 99;
  EXPECT_EQ(radicle_plugin_scene_group_count(plugin, created, RADICLE_SCENE_PART_PHASE, &phases), RADICLE_STATUS_OK);
  EXPECT_EQ(phases, 0u);
  radicle_form_key refused{nullptr, 0};
  EXPECT_EQ(radicle_plugin_create_scene(plugin, rkey(0x8FF), &encore, &refused), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_create_scene(plugin, rkey(k_topic), &encore, &refused), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_create_scene(plugin, rkey(k_quest), nullptr, &refused), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_create_scene(plugin, rkey(k_quest), &encore, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_create_scene(nullptr, rkey(k_quest), &encore, &refused), RADICLE_STATUS_INVALID_ARGUMENT);
  // Constraint: created.plugin points into the plugin handle, so keep the ID before the handle goes.
  const auto created_local = created.local_id;
  const auto saved = (root.path / "out" / k_plugin).string();
  ASSERT_EQ(radicle_plugin_write_file(plugin, saved.c_str()), RADICLE_STATUS_OK);
  radicle_plugin_destroy(plugin);
  const char* paths[] = {saved.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_record* handle = nullptr;
  ASSERT_EQ(radicle_env_winner(env, rkey(created_local), &handle), RADICLE_STATUS_OK);
  const radicle_scene_info* decoded = nullptr;
  ASSERT_EQ(radicle_scene_decode(env, handle, &decoded), RADICLE_STATUS_OK);
  EXPECT_EQ(decoded->phase_count, 0u);
  EXPECT_EQ(decoded->parent_quest.local_id, k_quest);
  radicle_scene_free(decoded);
  radicle_env_destroy(env);
}
}  // namespace sec_test_scene_create

namespace sec_test_scene_read {
namespace {
using namespace fo4::test::dialogue;
std::string text_of(const fo4::Subrecord* subrecord) {
  if (subrecord == nullptr) return "<none>";
  std::string out(reinterpret_cast<const char*>(subrecord->data.data()), subrecord->data.size());
  if (!out.empty() && out.back() == '\0') out.pop_back();
  return out;
}
Bytes scene_plugin(const std::vector<Sub>& subs) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0x900, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, "SCEN", 0);
  record(out, "SCEN", k_scene, subs);
  fo4::test::end_group(out, group);
  return out.bytes;
}
}
TEST(SceneRead, DecodesPhasesActorsAndTail) {
  const auto plugin = read(build());
  const auto* record = fo4::find_record(plugin, key(k_scene));
  ASSERT_NE(record, nullptr);
  const auto scene = fo4::forms::read_scene(*record);
  ASSERT_TRUE(scene.has_value());
  ASSERT_TRUE(scene->flags.has_value());
  EXPECT_EQ(*scene->flags, 0x24u);
  ASSERT_EQ(scene->phases.size(), 2u);
  EXPECT_EQ(text_of(scene->phases[0].name), "Start");
  EXPECT_EQ(scene->phases[0].editor_width, 350u);
  EXPECT_EQ(scene->phases[0].flags, std::uint16_t{1});
  ASSERT_TRUE(scene->phases[0].quest_stages.has_value());
  EXPECT_EQ(scene->phases[0].quest_stages->on_start, -1);
  EXPECT_EQ(scene->phases[0].quest_stages->on_completion, 10);
  ASSERT_TRUE(scene->phases[0].start_conditions.has_value());
  EXPECT_TRUE(scene->phases[0].start_conditions->empty());
  EXPECT_EQ(text_of(scene->phases[1].name), "");
  EXPECT_FALSE(scene->phases[1].flags.has_value());
  ASSERT_TRUE(scene->phases[1].start_conditions.has_value());
  EXPECT_EQ(scene->phases[1].start_conditions->size(), 1u);
  ASSERT_TRUE(scene->phases[1].completion_conditions.has_value());
  EXPECT_TRUE(scene->phases[1].completion_conditions->empty());
  ASSERT_EQ(scene->actors.size(), 2u);
  EXPECT_EQ(scene->actors[0].alias, 0);
  EXPECT_EQ(scene->actors[0].flags, 2u);
  EXPECT_EQ(scene->actors[0].behavior_flags, 26u);
  EXPECT_EQ(scene->actors[1].alias, 1);
  EXPECT_EQ(scene->actors[1].flags, 0u);
  EXPECT_EQ(scene->parent_quest, k_quest);
  EXPECT_EQ(scene->template_scene, k_template);
  EXPECT_EQ(scene->last_action_index, 3u);
  EXPECT_EQ(scene->scene_index, 0u);
  EXPECT_EQ(text_of(scene->notes), "note");
  EXPECT_EQ(scene->fov_override, 60.0f);
  EXPECT_FALSE(scene->camera_distance_override.has_value());
  EXPECT_FALSE(scene->dialogue_distance_override.has_value());
}
TEST(SceneRead, DecodesActionHeadersPayloadsAndTopics) {
  const auto plugin = read(build());
  const auto* record = fo4::find_record(plugin, key(k_scene));
  ASSERT_NE(record, nullptr);
  const auto scene = fo4::forms::read_scene(*record);
  ASSERT_TRUE(scene.has_value());
  ASSERT_EQ(scene->actions.size(), 3u);
  const auto& dialogue = scene->actions[0];
  EXPECT_EQ(dialogue.type, 0u);
  EXPECT_EQ(dialogue.actor_alias, 0);
  EXPECT_EQ(dialogue.action_index, 1u);
  EXPECT_EQ(dialogue.flags, 0x8000u);
  EXPECT_EQ(dialogue.start_phase, 0u);
  EXPECT_EQ(dialogue.end_phase, 1u);
  EXPECT_EQ(dialogue.payload.looping_max, 1.0f);
  EXPECT_EQ(dialogue.payload.camera_fov, 1.0f);
  EXPECT_EQ(dialogue.payload.camera_rate_of_change, 2.0f);
  EXPECT_EQ(dialogue.topic_links, std::vector<std::uint32_t>{k_topic});
  EXPECT_FALSE(dialogue.payload_subrecords.empty());
  const auto& timer = scene->actions[1];
  EXPECT_EQ(timer.type, 2u);
  EXPECT_EQ(timer.actor_alias, -1);
  EXPECT_EQ(timer.action_index, 2u);
  EXPECT_EQ(timer.start_phase, 1u);
  EXPECT_EQ(timer.payload.timer_max, 5.0f);
  EXPECT_EQ(timer.payload.timer_min, 1.0f);
  EXPECT_TRUE(timer.topic_links.empty());
  const auto& package = scene->actions[2];
  EXPECT_EQ(package.type, 1u);
  EXPECT_EQ(package.actor_alias, 1);
  EXPECT_EQ(package.end_phase, 1u);
  EXPECT_TRUE(package.topic_links.empty());
}
TEST(SceneRead, ReadsPayloadListsAndLeavesShortFieldsUnset) {
  const auto plugin = read(scene_plugin({
      {"EDID", zstr("Payloads")}, {"FNAM", halves({1})}, {"ANAM", halves({0})}, {"NAM0", zstr("")}, {"ALID", halves({0})},
      {"DATA", words({0xFFFFFFFF})}, {"HTID", words({7})}, {"HTID", words({9})}, {"DTID", words({4})},
      {"DMIN", halves({1})}, {"DEMO", words({2})}, {"DEVA", words({60})}, {"DTGT", words({0xFFFFFFFF})},
      {"SCQS", halves({3, 4})}, {"LCEP", words({k_template})}, {"INTT", halves({2})}, {"LCEP", words({k_scene})}, {"ANAM", {}},
      {"ANAM", halves({6})}, {"NAM0", zstr("")}, {"ALID", words({0})}, {"HTID", words({k_sndr})}, {"ANAM", {}},
      {"CNAM", f32s({2.5f})}, {"ACTV", f32s({4.0f})}, {"PNAM", halves({1})}, }));
  const auto* record = fo4::find_record(plugin, key(k_scene));
  ASSERT_NE(record, nullptr);
  const auto read_result = fo4::forms::read_scene(*record);
  ASSERT_TRUE(read_result.has_value());
  const auto& scene = *read_result;
  EXPECT_FALSE(scene.flags.has_value());
  EXPECT_FALSE(scene.parent_quest.has_value());
  EXPECT_EQ(scene.camera_distance_override, 2.5f);
  EXPECT_EQ(scene.dialogue_distance_override, 4.0f);
  ASSERT_EQ(scene.actions.size(), 2u);
  const auto& first = scene.actions[0];
  EXPECT_FALSE(first.actor_alias.has_value());
  EXPECT_TRUE(first.topic_links.empty());
  EXPECT_EQ(first.payload.headtracking, (std::vector<std::int32_t>{7, 9}));
  EXPECT_EQ(first.payload.npc_headtracking, std::vector<std::int32_t>{4});
  EXPECT_FALSE(first.payload.looping_min.has_value());
  EXPECT_EQ(first.payload.emotion_type, 2u);
  EXPECT_EQ(first.payload.emotion_value, 60u);
  EXPECT_EQ(first.payload.dialogue_target_actor, -1);
  ASSERT_TRUE(first.payload.quest_stages.has_value());
  EXPECT_EQ(first.payload.quest_stages->on_start, 3);
  EXPECT_EQ(first.payload.quest_stages->on_completion, 4);
  ASSERT_EQ(first.payload.start_scenes.size(), 2u);
  EXPECT_EQ(first.payload.start_scenes[0].scene, k_template);
  EXPECT_EQ(first.payload.start_scenes[0].phase_index, std::uint16_t{2});
  EXPECT_EQ(first.payload.start_scenes[1].scene, k_scene);
  EXPECT_FALSE(first.payload.start_scenes[1].phase_index.has_value());
  const auto& radio = scene.actions[1];
  EXPECT_EQ(radio.type, 6u);
  EXPECT_TRUE(radio.payload.headtracking.empty());
  ASSERT_EQ(radio.payload_subrecords.size(), 1u);
  EXPECT_EQ(radio.payload_subrecords[0].signature, fo4::Signature::from_string("HTID"));
}
TEST(SceneRead, ReturnsNothingWhenTheGroupsDoNotMatch) {
  auto subs = scene();
  std::erase_if(subs, [](const Sub& sub) { return sub.first == "ANAM" && sub.second.empty(); });
  const auto plugin = read(scene_plugin(subs));
  const auto* record = fo4::find_record(plugin, key(k_scene));
  ASSERT_NE(record, nullptr);
  EXPECT_FALSE(fo4::forms::read_scene(*record).has_value());
}
}  // namespace sec_test_scene_read

namespace sec_test_dialogue_subrecords {
namespace {
using namespace fo4::test::dialogue;
using Add = fo4::SubrecordAddStatus;
using Remove = fo4::SubrecordRemoveStatus;
Add add(fo4::Plugin& plugin, std::uint32_t id, const char* name) { return fo4::add_record_subrecord(plugin, key(id), sig(name)); }
Remove remove(fo4::Plugin& plugin, std::uint32_t id, const char* name, std::size_t index = 0) {
  return fo4::remove_record_subrecord(plugin, key(id), sig(name), index);
}
bool has_issue(const fo4::Plugin& plugin, std::uint32_t id, const std::string& code) {
  for (const auto& issue : fo4::schema::preflight_authoring_record(plugin, key(id))) {
    if (issue.code == code) { return true; }
  }
  return false;
}
}
TEST(DialogueSubrecords, TopicOptionalSubrecordsFollowTheXEditOrder) {
  auto plugin = read(build());
  EXPECT_EQ(add(plugin, k_bare, "DATA"), Add::added);
  EXPECT_EQ(add(plugin, k_bare, "FULL"), Add::added);
  EXPECT_EQ(add(plugin, k_bare, "PNAM"), Add::already_present);
  EXPECT_EQ(order(plugin, k_bare), (Order{"EDID", "FULL", "PNAM", "DATA"}));
  EXPECT_EQ(payloads(plugin, k_bare, "DATA").at(0), words({0}));
  EXPECT_EQ(payloads(plugin, k_bare, "FULL").at(0), zstr(""));
  for (const char* unproven : {"BNAM", "KNAM", "SNAM"}) { EXPECT_EQ(add(plugin, k_bare, unproven), Add::no_default) << unproven; }
  for (const char* coupled : {"QNAM", "TIFC"}) {
    EXPECT_EQ(add(plugin, k_bare, coupled), Add::not_authorable) << coupled;
    EXPECT_EQ(remove(plugin, k_topic, coupled), Remove::not_authorable) << coupled;
  }
  EXPECT_EQ(remove(plugin, k_bare, "PNAM"), Remove::below_minimum);
  EXPECT_EQ(remove(plugin, k_topic, "KNAM"), Remove::removed);
  EXPECT_EQ(remove(plugin, k_topic, "FULL"), Remove::removed);
  EXPECT_EQ(remove(plugin, k_topic, "FULL"), Remove::absent);
  EXPECT_EQ(scalar(plugin, k_bare, "DIAL\\Category", 0, "3"), fo4::ScalarMutationStatus::updated);
  const auto reloaded = reload(plugin);
  EXPECT_TRUE(authoring_clean(reloaded, k_topic));
  EXPECT_TRUE(authoring_clean(reloaded, k_bare));
  const SavedEnvironment saved(reloaded);
  const auto bare = fo4::env::decode_dialogue_topic(saved.env(), saved.record(k_bare));
  ASSERT_TRUE(bare.data.has_value());
  EXPECT_EQ(bare.data->category, 3);
  EXPECT_EQ(bare.priority, 50.0f);
  EXPECT_FALSE(fo4::env::decode_dialogue_topic(saved.env(), saved.record(k_topic)).keyword.has_value());
}
TEST(DialogueSubrecords, LocalizedTopicCannotAddAnInlineName) {
  auto plugin = read(build(true));
  EXPECT_EQ(add(plugin, k_bare, "FULL"), Add::no_default);
  EXPECT_EQ(add(plugin, k_bare, "DATA"), Add::added);
  EXPECT_TRUE(fo4::schema::preflight_record(*fo4::find_record(plugin, key(k_topic)), true).empty());
  EXPECT_EQ(remove(plugin, k_topic, "DATA"), Remove::removed);
  EXPECT_EQ(add(plugin, k_topic, "DATA"), Add::added);
  EXPECT_EQ(payloads(plugin, k_topic, "FULL").at(0), words({7}));
}
TEST(DialogueSubrecords, InfoTopLevelSinglesAreAuthorableOnlyWithoutResponseGroups) {
  auto plugin = read(build());
  for (const char* name : {"IOVR", "NAM0", "RNAM", "INCC", "PNAM"}) { EXPECT_EQ(add(plugin, k_group, name), Add::added) << name; }
  EXPECT_EQ(order(plugin, k_group), (Order{"ENAM", "PNAM", "IOVR", "RNAM", "NAM0", "INCC", "INAM"}));
  EXPECT_EQ(payloads(plugin, k_group, "PNAM").at(0), words({0}));
  EXPECT_EQ(payloads(plugin, k_group, "INCC").at(0), words({0}));
  for (const char* unproven : {"VMAD", "TPIC", "DNAM", "GNAM", "ANAM", "TSCE", "INTV", "ALFA", "ONAM", "GREE", "TIQS", "MODQ"}) {
    EXPECT_EQ(add(plugin, k_group, unproven), Add::no_default) << unproven;
  }
  EXPECT_EQ(add(plugin, k_group, "CTDA"), Add::not_authorable);
  EXPECT_EQ(add(plugin, k_group, "TRDA"), Add::not_authorable);
  EXPECT_EQ(add(plugin, k_info, "IOVR"), Add::unknown_order);
  EXPECT_EQ(remove(plugin, k_group, "INAM"), Remove::removed);
  EXPECT_EQ(remove(plugin, k_group, "ENAM"), Remove::removed);
  EXPECT_EQ(add(plugin, k_group, "ENAM"), Add::added);
  EXPECT_EQ(remove(plugin, k_info, "ONAM"), Remove::removed);
  EXPECT_EQ(remove(plugin, k_info, "ALFA"), Remove::removed);
  for (const char* grouped : {"TRDA", "NAM1", "NAM2", "TNAM", "NAM9"}) { EXPECT_EQ(remove(plugin, k_info, grouped), Remove::not_authorable) << grouped; }
  EXPECT_EQ(remove(plugin, k_info, "CTDA"), Remove::not_authorable);
  const auto reloaded = reload(plugin);
  EXPECT_TRUE(authoring_clean(reloaded, k_info));
  EXPECT_TRUE(authoring_clean(reloaded, k_group));
  const SavedEnvironment saved(reloaded);
  const auto info = fo4::env::decode_dialogue_info(saved.env(), saved.record(k_info));
  EXPECT_EQ(info.responses.size(), 2u);
  EXPECT_EQ(info.conditions.size(), 1u);
  const auto group = fo4::env::decode_dialogue_info(saved.env(), saved.record(k_group));
  EXPECT_EQ(group.prompt.text, "");
  ASSERT_TRUE(group.data.has_value());
  EXPECT_EQ((*group.data)[0], 0);
}
TEST(DialogueSubrecords, SceneOnlyRemovesTopLevelSignaturesThatNoGroupReuses) {
  auto plugin = read(build());
  EXPECT_EQ(add(plugin, k_template, "NNAM"), Add::unknown_order);
  EXPECT_EQ(add(plugin, k_scene, "CNAM"), Add::no_default);
  EXPECT_EQ(remove(plugin, k_template, "VNAM"), Remove::removed);
  EXPECT_EQ(remove(plugin, k_scene, "XNAM"), Remove::removed);
  EXPECT_EQ(add(plugin, k_scene, "XNAM"), Add::unknown_order);
  EXPECT_EQ(remove(plugin, k_scene, "NNAM"), Remove::removed);
  EXPECT_EQ(remove(plugin, k_scene, "CNAM"), Remove::absent);
  for (const char* coupled : {"KSIZ", "KWDA"}) { EXPECT_EQ(remove(plugin, k_scene, coupled), Remove::not_authorable) << coupled; }
  for (const char* shared : {"FNAM", "PNAM", "INAM", "CRIS", "SCQS", "TNAM", "CTDA", "HNAM", "ALID", "ANAM"}) {
    EXPECT_EQ(remove(plugin, k_scene, shared), Remove::not_authorable) << shared;
  }
  const auto reloaded = reload(plugin);
  EXPECT_TRUE(authoring_clean(reloaded, k_scene));
  EXPECT_TRUE(authoring_clean(reloaded, k_template));
  const SavedEnvironment saved(reloaded);
  const auto scene = fo4::env::decode_scene(saved.env(), saved.record(k_scene));
  EXPECT_EQ(scene.actions.size(), 3u);
  EXPECT_EQ(scene.parent_quest, key(k_quest));
}
TEST(DialogueSubrecords, CreateIsRefusedBecauseDialogueRecordsLiveUnderQuestsAndTopics) {
  EXPECT_EQ(fo4::schema::record_authoring_constraint(sig("DIAL"))->placement, fo4::schema::RecordPlacement::quest_children);
  EXPECT_EQ(fo4::schema::record_authoring_constraint(sig("SCEN"))->placement, fo4::schema::RecordPlacement::quest_children);
  EXPECT_EQ(fo4::schema::record_authoring_constraint(sig("INFO"))->placement, fo4::schema::RecordPlacement::topic_children);
  auto plugin = read(build());
  const auto before = fo4::write_plugin(plugin);
  for (const char* signature : {"DIAL", "INFO", "SCEN"}) {
    EXPECT_EQ(fo4::create_record(plugin, sig(signature), "New").status, fo4::RecordCreateStatus::not_authorable) << signature;
    const auto rules = fo4::schema::authoring_subrecords(*fo4::schema::record_authoring_constraint(sig(signature)));
    EXPECT_EQ(fo4::create_record(plugin, sig(signature), "New", rules).status, fo4::RecordCreateStatus::not_authorable) << signature;
  }
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(DialogueSubrecords, PlacementOutsideQuestAndTopicChildrenIsReported) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0x900, 1.0f, 0);
  for (const char* signature : {"DIAL", "INFO", "SCEN"}) {
    const auto group = fo4::test::begin_group(out, signature, 0);
    const std::uint32_t id = signature[0] == 'D' ? 0x800u : signature[0] == 'I' ? 0x801u : 0x802u;
    record(out, signature, id, {{"EDID", zstr("Loose")}, {"PNAM", f32s({50.0f})}});
    fo4::test::end_group(out, group);
  }
  const auto loose = read(out.bytes);
  for (const std::uint32_t id : {0x800u, 0x801u, 0x802u}) { EXPECT_TRUE(has_issue(loose, id, "record_placement_invalid")) << id; }
  const auto placed = read(build());
  for (const auto id : {k_topic, k_info, k_scene}) { EXPECT_FALSE(has_issue(placed, id, "record_placement_invalid")) << id; }
}
}  // namespace sec_test_dialogue_subrecords

namespace sec_test_dialogue_read {
namespace {
using namespace fo4::test::dialogue;
Bytes branch_plugin(bool with_children) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0x900, 1.0f, 0);
  const auto quests = fo4::test::begin_group(out, "QUST", 0);
  record(out, "QUST", k_quest, {{"EDID", zstr("Quest")}});
  if (with_children) {
    const auto children = child_group(out, k_quest, 10);
    record(out, "DLBR", k_dlbr, {{"EDID", zstr("Branch")}, {"TNAM", words({3})}, {"DNAM", words({1})}, {"SNAM", words({k_topic})}});
    record(out, "DIAL", k_topic, {{"EDID", zstr("Topic")}, {"DATA", halves({0x0302})}});
    const auto infos = child_group(out, k_topic, 7);
    record(out, "INFO", k_info, {{"ENAM", halves({2})}, {"TIQS", halves({5})}});
    fo4::test::end_group(out, infos);
    record(out, "DIAL", k_bare, {{"EDID", zstr("Bare")}});
    fo4::test::end_group(out, children);
  }
  fo4::test::end_group(out, quests);
  return out.bytes;
}
std::string text_of(const fo4::Subrecord* subrecord) {
  if (subrecord == nullptr) return "<none>";
  std::string out(reinterpret_cast<const char*>(subrecord->data.data()), subrecord->data.size());
  if (!out.empty() && out.back() == '\0') out.pop_back();
  return out;
}
}
TEST(QuestDialogueRead, DecodesTopicsAndTheirInfos) {
  const auto plugin = read(build());
  const auto* quest = fo4::find_record(plugin, key(k_quest));
  ASSERT_NE(quest, nullptr);
  const auto dialogue = fo4::forms::read_quest_dialogue(plugin, *quest);
  EXPECT_TRUE(dialogue.branches.empty());
  ASSERT_EQ(dialogue.topics.size(), 2u);
  const auto& topic = dialogue.topics[0];
  ASSERT_NE(topic.record, nullptr);
  EXPECT_EQ(topic.record->header.form_id.value(), k_topic);
  EXPECT_EQ(topic.priority, 50.0f);
  EXPECT_EQ(topic.branch, k_dlbr);
  EXPECT_EQ(topic.keyword, k_kywd);
  EXPECT_EQ(topic.topic_flags, 1u);
  EXPECT_EQ(topic.category, 2u);
  EXPECT_EQ(topic.subtype, 0x0Eu);
  EXPECT_EQ(text_of(topic.subtype_name), "SCEN");
  EXPECT_EQ(text_of(topic.name), "Hello");
  ASSERT_EQ(topic.infos.size(), 2u);
  const auto& first = topic.infos[0];
  EXPECT_EQ(first.flags, 1u);
  EXPECT_EQ(first.reset_time_encoded, 0x200u);
  EXPECT_DOUBLE_EQ(first.reset_hours, 512.0 / fo4::forms::k_info_reset_units_per_hour);
  EXPECT_EQ(first.previous, 0u);
  ASSERT_TRUE(first.parent_stages.has_value());
  EXPECT_FALSE(first.parent_stages->on_begin.has_value());
  EXPECT_EQ(first.parent_stages->on_end, std::uint16_t{10});
  EXPECT_EQ(topic.infos[1].flags, 0x40u);
  EXPECT_FALSE(topic.infos[1].parent_stages.has_value());
  const auto& bare = dialogue.topics[1];
  EXPECT_EQ(bare.record->header.form_id.value(), k_bare);
  EXPECT_TRUE(bare.infos.empty());
  EXPECT_EQ(bare.name, nullptr);
}
TEST(QuestDialogueRead, DecodesBranchesAndShortFieldsAsZero) {
  const auto plugin = read(branch_plugin(true));
  const auto* quest = fo4::find_record(plugin, key(k_quest));
  ASSERT_NE(quest, nullptr);
  const auto dialogue = fo4::forms::read_quest_dialogue(plugin, *quest);
  ASSERT_EQ(dialogue.branches.size(), 1u);
  EXPECT_EQ(dialogue.branches[0].category, 3u);
  EXPECT_EQ(dialogue.branches[0].flags, 1u);
  EXPECT_EQ(dialogue.branches[0].topic, k_topic);
  ASSERT_EQ(dialogue.topics.size(), 2u);
  const auto& topic = dialogue.topics[0];
  EXPECT_EQ(topic.topic_flags, 2u);
  EXPECT_EQ(topic.category, 3u);
  EXPECT_EQ(topic.subtype, 0u);
  EXPECT_EQ(topic.priority, 0.0f);
  ASSERT_EQ(topic.infos.size(), 1u);
  EXPECT_EQ(topic.infos[0].flags, 2u);
  EXPECT_EQ(topic.infos[0].reset_time_encoded, 0u);
  EXPECT_FALSE(topic.infos[0].parent_stages.has_value());
  EXPECT_TRUE(dialogue.topics[1].infos.empty());
}
TEST(QuestDialogueRead, ReturnsNothingForAQuestWithoutChildren) {
  const auto plugin = read(branch_plugin(false));
  const auto* quest = fo4::find_record(plugin, key(k_quest));
  ASSERT_NE(quest, nullptr);
  const auto dialogue = fo4::forms::read_quest_dialogue(plugin, *quest);
  EXPECT_TRUE(dialogue.branches.empty());
  EXPECT_TRUE(dialogue.topics.empty());
}
}  // namespace sec_test_dialogue_read

namespace sec_test_scco {
using fo4::test::esm::u32_bytes;
namespace {
constexpr std::string_view k_plugin = "Scco.esp";
fo4::FormKey key(std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename(k_plugin), fo4::LocalFormId{local & 0xFFFFFF}};
}
std::vector<std::byte> xnam_bytes(std::int32_t x, std::int32_t y) {
  fo4::test::ByteWriter out;
  out.i32(x);
  out.i32(y);
  return out.bytes;
}
fo4::Plugin build_plugin(bool malformed_run) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 3, 0x900, 1.0f, 0);
  const auto scen_group = fo4::test::begin_group(out, "SCEN", 0);
  for (const std::uint32_t local : {0x801u, 0x802u}) {
    const auto scen = fo4::test::begin_record(out, "SCEN", 0, local);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"Scene\0", 6});
    fo4::test::end_record(out, scen);
  }
  fo4::test::end_group(out, scen_group);
  const auto scco_group = fo4::test::begin_group(out, "SCCO", 0);
  const auto scco = fo4::test::begin_record(out, "SCCO", 0, 0x800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Layout\0", 7});
  fo4::test::write_subrecord(out, "QNAM", u32_bytes(0x800));
  fo4::test::write_subrecord(out, "SNAM", u32_bytes(0x801));
  if (!malformed_run) fo4::test::write_subrecord(out, "XNAM", xnam_bytes(10, 20));
  fo4::test::write_subrecord(out, "VNAM", u32_bytes(1));
  fo4::test::write_subrecord(out, "XNAM", xnam_bytes(10, 20));
  fo4::test::end_record(out, scco);
  fo4::test::end_group(out, scco_group);
  return fo4::read_plugin(out.bytes, std::string(k_plugin));
}
std::vector<std::string> signatures(const fo4::Plugin& plugin, const fo4::FormKey& form) {
  std::vector<std::string> out;
  const auto* record = fo4::find_record(plugin, form);
  if (record == nullptr) return out;
  for (const auto& subrecord : record->subrecords) out.push_back(subrecord.signature.to_string());
  return out;
}
std::int32_t read_i32(const fo4::Subrecord& subrecord, std::size_t offset) {
  std::int32_t value = 0;
  std::memcpy(&value, subrecord.data.data() + offset, sizeof(value));
  return value;
}
TEST(SccoEdit, AddInsertsOneSnamXnamPairBeforeTheVnamMarker) {
  auto plugin = build_plugin(false);
  ASSERT_TRUE(fo4::forms::add_scco_scene(plugin, key(0x800), key(0x802), -5, 7));
  const std::vector<std::string> expected{"EDID", "QNAM", "SNAM", "XNAM", "SNAM", "XNAM", "VNAM", "XNAM"};
  EXPECT_EQ(signatures(plugin, key(0x800)), expected);
  const auto* record = fo4::find_record(plugin, key(0x800));
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(record->subrecords[4].data, u32_bytes(0x802));
  EXPECT_EQ(read_i32(record->subrecords[5], 0), -5);
  EXPECT_EQ(read_i32(record->subrecords[5], 4), 7);
}
TEST(SccoEdit, RemoveErasesOnlyThePairAndKeepsTheTail) {
  auto plugin = build_plugin(false);
  ASSERT_TRUE(fo4::forms::remove_scco_scene(plugin, key(0x800), 0));
  const std::vector<std::string> expected{"EDID", "QNAM", "VNAM", "XNAM"};
  EXPECT_EQ(signatures(plugin, key(0x800)), expected);
}
TEST(SccoEdit, MissingRecordOrPairReturnsFalseAndChangesNothing) {
  auto plugin = build_plugin(false);
  EXPECT_FALSE(fo4::forms::add_scco_scene(plugin, key(0x8FF), key(0x801), 0, 0));
  EXPECT_FALSE(fo4::forms::remove_scco_scene(plugin, key(0x8FF), 0));
  EXPECT_FALSE(fo4::forms::remove_scco_scene(plugin, key(0x800), 1));
  EXPECT_EQ(signatures(plugin, key(0x800)).size(), 6u);
}
TEST(SccoEdit, RefusalsThrowAndLeaveThePluginUntouched) {
  auto plugin = build_plugin(false);
  EXPECT_THROW(static_cast<void>(fo4::forms::add_scco_scene(plugin, key(0x800), key(0x8FF), 0, 0)), fo4::forms::SccoError);
  EXPECT_THROW(static_cast<void>(fo4::forms::add_scco_scene(plugin, key(0x800), key(0x800), 0, 0)), fo4::forms::SccoError);
  EXPECT_EQ(signatures(plugin, key(0x800)).size(), 6u);
  auto malformed = build_plugin(true);
  EXPECT_THROW(static_cast<void>(fo4::forms::add_scco_scene(malformed, key(0x800), key(0x801), 0, 0)), fo4::forms::SccoError);
  EXPECT_THROW(static_cast<void>(fo4::forms::remove_scco_scene(malformed, key(0x800), 0)), fo4::forms::SccoError);
}
}  // namespace
}  // namespace sec_test_scco
namespace sec_test_dialogue_writer_c_api_info_patch {
using namespace test_dialogue_writer_c_api_shared;
TEST_F(DialogueWriterCApi, PatchingAnInfoKeepsItsConditionsUnlessTheyAreSetAndRefusesBadArguments) {
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin), RADICLE_STATUS_OK);
  const auto authored = author_topic_with_two_infos(plugin);
  radicle_dialogue_response_spec response{};
  response.text = "Patched line";
  response.number = 2;
  response.camera_target_alias = -1;
  response.camera_location_alias = -1;
  radicle_dialogue_info_patch patch{};
  patch.has_flags = 1;
  patch.flags = 0x0100;
  patch.has_responses = 1;
  patch.responses = &response;
  patch.response_count = 1;
  patch.has_reset_time = 1;
  patch.reset_time_encoded = 48;
  patch.has_stage_on_begin = 1;
  patch.stage_on_begin = 10;
  patch.has_stage_on_end = 1;
  patch.stage_on_end = 20;
  EXPECT_EQ(radicle_plugin_patch_dialogue_info(plugin, rkey(authored.first), &patch), RADICLE_STATUS_OK) << radicle_last_error();
  std::filesystem::create_directories(root.path / "out" / "kept");
  std::filesystem::create_directories(root.path / "out" / "cleared");
  const auto kept = (root.path / "out" / "kept" / path.filename()).string();
  ASSERT_EQ(radicle_plugin_write_file(plugin, kept.c_str()), RADICLE_STATUS_OK) << radicle_last_error();
  patch = {};
  patch.has_conditions = 1;
  patch.has_stage_on_end = 1;
  patch.stage_on_end = 0xFFFF;
  EXPECT_EQ(radicle_plugin_patch_dialogue_info(plugin, rkey(authored.first), &patch), RADICLE_STATUS_OK) << radicle_last_error();
  const auto cleared = (root.path / "out" / "cleared" / path.filename()).string();
  ASSERT_EQ(radicle_plugin_write_file(plugin, cleared.c_str()), RADICLE_STATUS_OK) << radicle_last_error();
  const auto before = bytes_of(plugin);
  patch = {};
  patch.has_responses = 1;
  patch.response_count = 1;
  EXPECT_EQ(radicle_plugin_patch_dialogue_info(plugin, rkey(authored.first), &patch), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_patch_dialogue_info(nullptr, rkey(authored.first), &patch), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_patch_dialogue_info(plugin, rkey(authored.first), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bytes_of(plugin), before);
  radicle_plugin_destroy(plugin);
  const std::vector<std::byte> kept_stages{std::byte{10}, std::byte{0}, std::byte{20}, std::byte{0}};
  const std::vector<std::byte> cleared_stages{std::byte{10}, std::byte{0}, std::byte{0xFF}, std::byte{0xFF}};
  for (const auto& [file, conditions, stages] :
       {std::tuple{kept, 1u, kept_stages}, std::tuple{cleared, 0u, cleared_stages}}) {
    const auto saved = fo4::read_plugin_file(file);
    const auto* saved_info = fo4::find_record(saved, fo4::FormKey{saved.key, fo4::LocalFormId{authored.first}});
    ASSERT_NE(saved_info, nullptr) << file;
    std::vector<std::byte> saved_stages;
    for (const auto& sub : saved_info->subrecords) {
      if (sub.signature.to_string() == "TIQS") saved_stages = sub.data;
    }
    EXPECT_EQ(saved_stages, stages) << file;
    const char* paths[] = {file.c_str()};
    radicle_env* env = nullptr;
    ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
    const radicle_record* record = nullptr;
    const radicle_dialogue_info* info = nullptr;
    ASSERT_EQ(radicle_env_winner(env, rkey(authored.first), &record), RADICLE_STATUS_OK);
    ASSERT_EQ(radicle_dialogue_info_decode(env, record, &info), RADICLE_STATUS_OK) << radicle_last_error();
    ASSERT_EQ(info->condition_count, conditions) << file;
    if (conditions != 0) {
      EXPECT_EQ(info->conditions[0].function, 14);
    }
    EXPECT_EQ(info->flags, 0x0100) << file;
    EXPECT_EQ(info->reset_time_encoded, 48) << file;
    ASSERT_EQ(info->response_count, 1u);
    EXPECT_STREQ(info->responses[0].text.text, "Patched line");
    radicle_dialogue_info_free(info);
    radicle_env_destroy(env);
  }
}
}  // namespace sec_test_dialogue_writer_c_api_info_patch
