#include "dialogue_writer_fixture.hpp"
#include "fo4/forms/dialogue.hpp"
#include "fo4/forms/dialogue_read.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace fo4::test::dialogue;

Bytes branch_plugin(bool with_children) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto quests = fo4::test::begin_group(out, "QUST", 0);
  record(out, "QUST", k_quest, {{"EDID", zstr("Quest")}});
  if (with_children) {
    const auto children = child_group(out, k_quest, 10);
    record(out, "DLBR", k_dlbr, {{"EDID", zstr("Branch")}, {"TNAM", words({3})}, {"DNAM", words({1})},
                                 {"SNAM", words({k_topic})}});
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
