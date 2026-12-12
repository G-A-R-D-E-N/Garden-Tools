#include "dialogue_writer_fixture.hpp"
#include "fo4/forms/scene_read.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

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
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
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
      {"EDID", zstr("Payloads")}, {"FNAM", halves({1})},
      {"ANAM", halves({0})}, {"NAM0", zstr("")}, {"ALID", halves({0})},
      {"DATA", words({0xFFFFFFFF})}, {"HTID", words({7})}, {"HTID", words({9})}, {"DTID", words({4})},
      {"DMIN", halves({1})}, {"DEMO", words({2})}, {"DEVA", words({60})}, {"DTGT", words({0xFFFFFFFF})},
      {"SCQS", halves({3, 4})}, {"LCEP", words({k_template})}, {"INTT", halves({2})}, {"LCEP", words({k_scene})},
      {"ANAM", {}},
      {"ANAM", halves({6})}, {"NAM0", zstr("")}, {"ALID", words({0})},
      {"HTID", words({k_sndr})},
      {"ANAM", {}},
      {"CNAM", f32s({2.5f})}, {"ACTV", f32s({4.0f})}, {"PNAM", halves({1})},
  }));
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
