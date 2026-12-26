#include "esm_test_helpers.hpp"
#include "test_dialogue_authoring_fixture.hpp"
#include <exception>

namespace sec_test_dialogue_authoring_p1 {
using namespace test_dialogue_authoring_shared;
TEST(DialogueAuthoring, CreatesQuestChildrenGroupRightAfterQuestWhenMissing) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto result = fo4::forms::create_dialogue_branch(plugin, quest_key(), branch_spec());
  EXPECT_EQ(result.status, fo4::forms::DialogueAuthorStatus::ok);
  EXPECT_EQ(top_labels(plugin), std::vector<std::string>{"QUST"});
  ASSERT_EQ(plugin.groups.size(), 1u);
  EXPECT_EQ(child_tags(plugin.groups[0]), (std::vector<std::string>{"QUST", "GRUP10"}));
  const auto* children = find_group(plugin, fo4::GroupType::quest_children, 0x00000800u);
  ASSERT_NE(children, nullptr);
  EXPECT_EQ(child_tags(*children), std::vector<std::string>{"DLBR"});
  EXPECT_EQ(child_key(*children, 0), result.key);
}
TEST(DialogueAuthoring, PlacesTopicAfterLastTopicGroupAndBeforeScene) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true, topic_pair_and_scene), "Q.esp");
  const auto result = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec());
  EXPECT_EQ(result.status, fo4::forms::DialogueAuthorStatus::ok);
  EXPECT_EQ(top_labels(plugin), std::vector<std::string>{"QUST"});
  const auto* children = find_group(plugin, fo4::GroupType::quest_children, 0x00000800u);
  ASSERT_NE(children, nullptr);
  EXPECT_EQ(child_tags(*children), (std::vector<std::string>{"DIAL", "GRUP7", "DIAL", "SCEN"}));
  EXPECT_EQ(child_key(*children, 2), result.key);
  EXPECT_EQ(find_group(plugin, fo4::GroupType::topic_children, result.key.local().value()), nullptr);
  const auto* dial = fo4::find_record(plugin, result.key);
  ASSERT_NE(dial, nullptr);
  EXPECT_EQ(u32_of(*dial, "TIFC"), 0u);
}
TEST(DialogueAuthoring, PlacesBranchBeforeFirstTopic) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true, one_topic), "Q.esp");
  const auto result = fo4::forms::create_dialogue_branch(plugin, quest_key(), branch_spec());
  EXPECT_EQ(result.status, fo4::forms::DialogueAuthorStatus::ok);
  const auto* children = find_group(plugin, fo4::GroupType::quest_children, 0x00000800u);
  ASSERT_NE(children, nullptr);
  EXPECT_EQ(child_tags(*children), (std::vector<std::string>{"DLBR", "DIAL"}));
  EXPECT_EQ(child_key(*children, 0), result.key);
}
TEST(DialogueAuthoring, FirstInfoCreatesAdjacentTopicGroupAndNullPnam) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto topic = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec());
  ASSERT_EQ(topic.status, fo4::forms::DialogueAuthorStatus::ok);
  const auto info = fo4::forms::create_dialogue_info(plugin, topic.key, info_spec());
  EXPECT_EQ(info.status, fo4::forms::DialogueAuthorStatus::ok);
  const auto* children = find_group(plugin, fo4::GroupType::quest_children, 0x00000800u);
  ASSERT_NE(children, nullptr);
  EXPECT_EQ(child_tags(*children), (std::vector<std::string>{"DIAL", "GRUP7"}));
  const auto* topic_group = find_group(plugin, fo4::GroupType::topic_children, topic.key.local().value());
  ASSERT_NE(topic_group, nullptr);
  EXPECT_EQ(child_tags(*topic_group), std::vector<std::string>{"INFO"});
  EXPECT_EQ(child_key(*topic_group, 0), info.key);
  const auto* dial = fo4::find_record(plugin, topic.key);
  ASSERT_NE(dial, nullptr);
  EXPECT_EQ(u32_of(*dial, "TIFC"), 1u);
  const auto* first = fo4::find_record(plugin, info.key);
  ASSERT_NE(first, nullptr);
  EXPECT_EQ(u32_of(*first, "PNAM"), 0u);
}
TEST(DialogueAuthoring, SecondInfoAppendsLastAndChainsPnamToFirst) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto topic = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec());
  const auto first = fo4::forms::create_dialogue_info(plugin, topic.key, info_spec());
  const auto second = fo4::forms::create_dialogue_info(plugin, topic.key, info_spec());
  EXPECT_EQ(second.status, fo4::forms::DialogueAuthorStatus::ok);
  const auto* topic_group = find_group(plugin, fo4::GroupType::topic_children, topic.key.local().value());
  ASSERT_NE(topic_group, nullptr);
  EXPECT_EQ(child_tags(*topic_group), (std::vector<std::string>{"INFO", "INFO"}));
  EXPECT_EQ(child_key(*topic_group, 0), first.key);
  EXPECT_EQ(child_key(*topic_group, 1), second.key);
  const auto* dial = fo4::find_record(plugin, topic.key);
  ASSERT_NE(dial, nullptr);
  EXPECT_EQ(u32_of(*dial, "TIFC"), 2u);
  const auto* later = fo4::find_record(plugin, second.key);
  ASSERT_NE(later, nullptr);
  EXPECT_EQ(u32_of(*later, "PNAM"), first.key.local().value());
}
TEST(DialogueAuthoring, RemovingMiddleInfoRelinksNextPnamAndLowersTifc) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto topic = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec());
  const auto first = fo4::forms::create_dialogue_info(plugin, topic.key, info_spec());
  const auto middle = fo4::forms::create_dialogue_info(plugin, topic.key, info_spec());
  const auto last = fo4::forms::create_dialogue_info(plugin, topic.key, info_spec());
  EXPECT_EQ(fo4::forms::remove_dialogue_info(plugin, middle.key), fo4::forms::DialogueAuthorStatus::ok);
  EXPECT_EQ(fo4::find_record(plugin, middle.key), nullptr);
  const auto* topic_group = find_group(plugin, fo4::GroupType::topic_children, topic.key.local().value());
  ASSERT_NE(topic_group, nullptr);
  EXPECT_EQ(child_tags(*topic_group), (std::vector<std::string>{"INFO", "INFO"}));
  EXPECT_EQ(child_key(*topic_group, 0), first.key);
  EXPECT_EQ(child_key(*topic_group, 1), last.key);
  const auto* dial = fo4::find_record(plugin, topic.key);
  ASSERT_NE(dial, nullptr);
  EXPECT_EQ(u32_of(*dial, "TIFC"), 2u);
  const auto* relinked = fo4::find_record(plugin, last.key);
  ASSERT_NE(relinked, nullptr);
  EXPECT_EQ(u32_of(*relinked, "PNAM"), first.key.local().value());
}
TEST(DialogueAuthoring, RemovingFirstInfoNullsNextPnamAndLowersTifc) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto topic = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec());
  const auto first = fo4::forms::create_dialogue_info(plugin, topic.key, info_spec());
  const auto second = fo4::forms::create_dialogue_info(plugin, topic.key, info_spec());
  EXPECT_EQ(fo4::forms::remove_dialogue_info(plugin, first.key), fo4::forms::DialogueAuthorStatus::ok);
  EXPECT_EQ(fo4::find_record(plugin, first.key), nullptr);
  const auto* topic_group = find_group(plugin, fo4::GroupType::topic_children, topic.key.local().value());
  ASSERT_NE(topic_group, nullptr);
  EXPECT_EQ(child_tags(*topic_group), std::vector<std::string>{"INFO"});
  EXPECT_EQ(child_key(*topic_group, 0), second.key);
  const auto* dial = fo4::find_record(plugin, topic.key);
  ASSERT_NE(dial, nullptr);
  EXPECT_EQ(u32_of(*dial, "TIFC"), 1u);
  const auto* relinked = fo4::find_record(plugin, second.key);
  ASSERT_NE(relinked, nullptr);
  EXPECT_EQ(u32_of(*relinked, "PNAM"), 0u);
}
TEST(DialogueAuthoring, RemovingLastInfoErasesTopicGroup) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto topic = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec());
  const auto info = fo4::forms::create_dialogue_info(plugin, topic.key, info_spec());
  ASSERT_NE(find_group(plugin, fo4::GroupType::topic_children, topic.key.local().value()), nullptr);
  EXPECT_EQ(fo4::forms::remove_dialogue_info(plugin, info.key), fo4::forms::DialogueAuthorStatus::ok);
  EXPECT_EQ(find_group(plugin, fo4::GroupType::topic_children, topic.key.local().value()), nullptr);
  const auto* children = find_group(plugin, fo4::GroupType::quest_children, 0x00000800u);
  ASSERT_NE(children, nullptr);
  EXPECT_EQ(child_tags(*children), std::vector<std::string>{"DIAL"});
  const auto* dial = fo4::find_record(plugin, topic.key);
  ASSERT_NE(dial, nullptr);
  EXPECT_EQ(u32_of(*dial, "TIFC"), 0u);
}
TEST(DialogueAuthoring, SetBranchStartWritesTopicIntoBranchSnam) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto branch = fo4::forms::create_dialogue_branch(plugin, quest_key(), branch_spec());
  const auto topic = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec());
  EXPECT_EQ(fo4::forms::set_dialogue_branch_start(plugin, branch.key, topic.key), fo4::forms::DialogueAuthorStatus::ok);
  const auto* record = fo4::find_record(plugin, branch.key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(u32_of(*record, "SNAM"), topic.key.local().value());
}
TEST(DialogueAuthoring, BranchAndTopicMustShareQuest) {
  auto plugin = fo4::read_plugin(two_quest_plugin(), "Q.esp");
  const auto quest_a = fo4::FormKey::parse("000800:Q.esp");
  const auto quest_b = fo4::FormKey::parse("000801:Q.esp");
  const auto branch = fo4::forms::create_dialogue_branch(plugin, quest_a, branch_spec());
  ASSERT_EQ(branch.status, fo4::forms::DialogueAuthorStatus::ok);
  const auto before = fo4::write_plugin(plugin);
  auto cross = topic_spec();
  cross.branch = branch.key;
  EXPECT_EQ(fo4::forms::create_dialogue_topic(plugin, quest_b, cross).status, fo4::forms::DialogueAuthorStatus::structure_invalid);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
  EXPECT_EQ(fo4::forms::create_dialogue_topic(plugin, quest_a, cross).status, fo4::forms::DialogueAuthorStatus::ok);
  const auto other = fo4::forms::create_dialogue_topic(plugin, quest_b, topic_spec());
  ASSERT_EQ(other.status, fo4::forms::DialogueAuthorStatus::ok);
  const auto before_start = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::forms::set_dialogue_branch_start(plugin, branch.key, other.key), fo4::forms::DialogueAuthorStatus::structure_invalid);
  EXPECT_EQ(fo4::write_plugin(plugin), before_start);
}
TEST(DialogueAuthoring, SetBranchStartRejectsMissingTopicAndWritesNothing) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto branch = fo4::forms::create_dialogue_branch(plugin, quest_key(), branch_spec());
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::forms::set_dialogue_branch_start( plugin, branch.key, fo4::FormKey::parse("000A00:Q.esp")), fo4::forms::DialogueAuthorStatus::topic_missing);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(DialogueAuthoring, MissingQuestReturnsQuestMissingAndWritesNothing) {
  auto plugin = fo4::read_plugin(quest_plugin({}, false), "Q.esp");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::forms::create_dialogue_branch(plugin, quest_key(), branch_spec()).status, fo4::forms::DialogueAuthorStatus::quest_missing);
  EXPECT_EQ(fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec()).status, fo4::forms::DialogueAuthorStatus::quest_missing);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(DialogueAuthoring, MasterOwnedQuestIsRefusedAsNotLocal) {
  auto plugin = fo4::read_plugin(quest_plugin({"Base.esm"}, false), "Q.esp");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::forms::create_dialogue_branch( plugin, fo4::FormKey::parse("000800:Base.esm"), branch_spec()) .status,
            fo4::forms::DialogueAuthorStatus::not_local);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(DialogueAuthoring, ThreeCharSubtypeIsRefusedAsInvalidArgument) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto before = fo4::write_plugin(plugin);
  auto spec = topic_spec();
  spec.subtype_name = "GRE";
  EXPECT_EQ(fo4::forms::create_dialogue_topic(plugin, quest_key(), spec).status, fo4::forms::DialogueAuthorStatus::invalid_argument);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(DialogueAuthoring, EmbeddedNulInEditorIdIsRefusedAndWritesNothing) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto before = fo4::write_plugin(plugin);
  auto topic = topic_spec();
  topic.editor_id = std::string("Bad\0Topic", 9);
  EXPECT_EQ(fo4::forms::create_dialogue_topic(plugin, quest_key(), topic).status, fo4::forms::DialogueAuthorStatus::invalid_argument);
  auto branch = branch_spec();
  branch.editor_id = std::string("Bad\0Branch", 10);
  EXPECT_EQ(fo4::forms::create_dialogue_branch(plugin, quest_key(), branch).status, fo4::forms::DialogueAuthorStatus::invalid_argument);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(DialogueAuthoring, ResponseTextAndConditionSurviveWriteAndRead) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto topic = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec());
  fo4::forms::DialogueInfoSpec spec;
  fo4::forms::DialogueResponseSpec response;
  response.text = "Hello there";
  spec.responses.push_back(response);
  fo4::CtdaCondition condition;
  condition.function = 72;
  condition.comparison_raw = 0x3f800000u;
  condition.reference = 0x800u;
  spec.conditions.push_back(condition);
  const auto info = fo4::forms::create_dialogue_info(plugin, topic.key, spec);
  ASSERT_EQ(info.status, fo4::forms::DialogueAuthorStatus::ok);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Q.esp");
  const auto* record = fo4::find_record(reread, info.key);
  ASSERT_NE(record, nullptr);
  const auto* text = find_subrecord(*record, "NAM1");
  ASSERT_NE(text, nullptr);
  EXPECT_EQ(text_of(*text), "Hello there");
  const auto* ctda = find_subrecord(*record, "CTDA");
  ASSERT_NE(ctda, nullptr);
  EXPECT_EQ(ctda->data, fo4::serialize_ctda_condition(condition));
  const auto* topic_group = find_group(reread, fo4::GroupType::topic_children, topic.key.local().value());
  ASSERT_NE(topic_group, nullptr);
  EXPECT_EQ(child_key(*topic_group, 0), info.key);
}
TEST(DialogueAuthoring, CreatedRecordsPassAuthoringPreflight) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto branch = fo4::forms::create_dialogue_branch(plugin, quest_key(), branch_spec());
  const auto topic = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec());
  const auto info = fo4::forms::create_dialogue_info(plugin, topic.key, info_spec());
  EXPECT_EQ(branch.status, fo4::forms::DialogueAuthorStatus::ok);
  EXPECT_EQ(topic.status, fo4::forms::DialogueAuthorStatus::ok);
  EXPECT_EQ(info.status, fo4::forms::DialogueAuthorStatus::ok);
  for (const auto& key : std::vector<fo4::FormKey>{branch.key, topic.key, info.key}) {
    for (const auto& issue : fo4::schema::preflight_authoring_record(plugin, key)) {
      if (issue.severity == fo4::schema::PreflightSeverity::error) { ADD_FAILURE() << key.to_string() << ' ' << issue.code << ' ' << issue.path; }
    }
  }
}
TEST(DialogueAuthoring, UpdateReplacesResponsesConditionsAndEnamAndKeepsTheRestOfTheChain) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto topic = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec());
  const auto first = fo4::forms::create_dialogue_info(plugin, topic.key, info_spec());
  const auto second = fo4::forms::create_dialogue_info(plugin, topic.key, info_spec());
  ASSERT_EQ(first.status, fo4::forms::DialogueAuthorStatus::ok);
  ASSERT_EQ(second.status, fo4::forms::DialogueAuthorStatus::ok);
  const auto topic_before = subrecords_of(*fo4::find_record(plugin, topic.key));
  const auto second_before = subrecords_of(*fo4::find_record(plugin, second.key));
  fo4::forms::DialogueInfoSpec spec;
  fo4::forms::DialogueResponseSpec response;
  response.text = "Changed";
  response.number = 2;
  spec.responses.push_back(response);
  spec.flags = 0x0200;
  spec.reset_hours = 24;
  fo4::CtdaCondition condition;
  condition.function = 72;
  condition.comparison_raw = 0x3f800000u;
  condition.reference = 0x800u;
  spec.conditions.push_back(condition);
  EXPECT_EQ(fo4::forms::update_dialogue_info(plugin, first.key, spec), fo4::forms::DialogueAuthorStatus::ok);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Q.esp");
  const auto* updated = fo4::find_record(reread, first.key);
  ASSERT_NE(updated, nullptr);
  EXPECT_EQ(sub_tags(*updated), (std::vector<std::string>{"ENAM", "PNAM", "TRDA", "NAM1", "NAM2", "NAM3", "NAM4", "CTDA", "NAM0", "INAM"}));
  EXPECT_EQ(u32_of(*updated, "ENAM"), 0x00180200u);
  EXPECT_EQ(u32_of(*updated, "PNAM"), 0u);
  EXPECT_EQ(text_of(*find_subrecord(*updated, "NAM1")), "Changed");
  const auto* trda = find_subrecord(*updated, "TRDA");
  ASSERT_NE(trda, nullptr);
  EXPECT_EQ(trda->data.at(4), std::byte{2});
  EXPECT_EQ(find_subrecord(*updated, "CTDA")->data, fo4::serialize_ctda_condition(condition));
  EXPECT_EQ(subrecords_of(*fo4::find_record(reread, topic.key)), topic_before);
  EXPECT_EQ(subrecords_of(*fo4::find_record(reread, second.key)), second_before);
  const auto* topic_group = find_group(reread, fo4::GroupType::topic_children, topic.key.local().value());
  ASSERT_NE(topic_group, nullptr);
  EXPECT_EQ(child_key(*topic_group, 0), first.key);
  EXPECT_EQ(child_key(*topic_group, 1), second.key);
}
TEST(DialogueAuthoring, UpdateKeepsHeadSubrecordsAndPlacesNewResponsesBeforeNam0Inam) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true, topic_with(rich_info)), "Q.esp");
  const auto key = fo4::FormKey::parse("000802:Q.esp");
  const auto before = subrecords_of(*fo4::find_record(plugin, key));
  fo4::forms::DialogueInfoSpec spec;
  for (const auto* text : {"New one", "New two"}) {
    fo4::forms::DialogueResponseSpec response;
    response.text = text;
    spec.responses.push_back(response);
  }
  EXPECT_EQ(fo4::forms::update_dialogue_info(plugin, key, spec), fo4::forms::DialogueAuthorStatus::ok);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Q.esp");
  const auto* updated = fo4::find_record(reread, key);
  ASSERT_NE(updated, nullptr);
  EXPECT_EQ(sub_tags(*updated), (std::vector<std::string>{"EDID", "ENAM", "TPIC", "PNAM", "DNAM", "GNAM", "IOVR", "TRDA",
                                      "NAM1", "NAM2", "NAM3", "NAM4", "TRDA", "NAM1", "NAM2", "NAM3", "NAM4", "NAM0", "INAM"}));
  const auto after = subrecords_of(*updated);
  EXPECT_EQ(after.front(), before.front());
  EXPECT_EQ(std::vector(after.begin() + 2, after.begin() + 7), std::vector(before.begin() + 2, before.begin() + 7));
  EXPECT_EQ(text_of(*find_subrecord(*updated, "NAM1")), "New one");
}
TEST(DialogueAuthoring, UpdateRefusesMasterOwnedInfoAndWritesNothing) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto topic = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec());
  ASSERT_EQ(topic.status, fo4::forms::DialogueAuthorStatus::ok);
  ASSERT_EQ(fo4::forms::create_dialogue_info(plugin, topic.key, info_spec()).status, fo4::forms::DialogueAuthorStatus::ok);
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::forms::update_dialogue_info( plugin, fo4::FormKey::parse("000802:Base.esm"), info_spec()), fo4::forms::DialogueAuthorStatus::not_local);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(DialogueAuthoring, UpdateOfMissingOrNonInfoKeyIsInfoMissingAndWritesNothing) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto topic = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec());
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::forms::update_dialogue_info(plugin, topic.key, info_spec()), fo4::forms::DialogueAuthorStatus::info_missing);
  EXPECT_EQ(fo4::forms::update_dialogue_info( plugin, fo4::FormKey::parse("000A00:Q.esp"), info_spec()), fo4::forms::DialogueAuthorStatus::info_missing);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(DialogueAuthoring, EditingResponsesPreservesIdleCameraAndWaitSubrecords) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true, topic_with(rich_info)), "Q.esp");
  const auto key = fo4::FormKey::parse("000802:Q.esp");
  fo4::forms::DialogueInfoPatch patch;
  fo4::forms::DialogueResponseSpec response;
  response.text = "New";
  patch.responses = std::vector<fo4::forms::DialogueResponseSpec>{response};
  EXPECT_EQ(fo4::forms::update_dialogue_info(plugin, key, patch), fo4::forms::DialogueAuthorStatus::ok);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Q.esp");
  const auto* updated = fo4::find_record(reread, key);
  ASSERT_NE(updated, nullptr);
  EXPECT_EQ(sub_tags(*updated), (std::vector<std::string>{"EDID", "ENAM", "TPIC", "PNAM", "DNAM", "GNAM", "IOVR", "TRDA",
                                      "NAM1", "NAM2", "NAM3", "NAM4", "SNAM", "LNAM", "TNAM", "SRAF", "WZMD", "CTDA", "NAM0", "INAM"}));
  EXPECT_EQ(text_of(*find_subrecord(*updated, "NAM1")), "New");
  EXPECT_EQ(text_of(*find_subrecord(*updated, "NAM3")), "Alternate");
  EXPECT_EQ(text_of(*find_subrecord(*updated, "NAM4")), "Lip");
}
TEST(DialogueAuthoring, ConditionsOnlyPatchKeepsResponsesFlagsAndResetHours) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true, topic_with(rich_info)), "Q.esp");
  const auto key = fo4::FormKey::parse("000802:Q.esp");
  auto expected = subrecords_of(*fo4::find_record(plugin, key));
  fo4::CtdaCondition condition;
  condition.function = 72;
  condition.comparison_raw = 0x3f800000u;
  condition.reference = 0x800u;
  fo4::forms::DialogueInfoPatch patch;
  patch.conditions = std::vector<fo4::CtdaCondition>{condition};
  EXPECT_EQ(fo4::forms::update_dialogue_info(plugin, key, patch), fo4::forms::DialogueAuthorStatus::ok);
  for (auto& [signature, data] : expected) { if (signature == "CTDA") data = fo4::serialize_ctda_condition(condition); }
  EXPECT_EQ(subrecords_of(*fo4::find_record(plugin, key)), expected);
}
TEST(DialogueAuthoring, FlagsOnlyPatchRewritesOnlyTheFlagsHalfOfEnam) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true, topic_with(rich_info)), "Q.esp");
  const auto key = fo4::FormKey::parse("000802:Q.esp");
  auto expected = subrecords_of(*fo4::find_record(plugin, key));
  fo4::forms::DialogueInfoPatch patch;
  patch.flags = std::uint16_t{0x0100};
  EXPECT_EQ(fo4::forms::update_dialogue_info(plugin, key, patch), fo4::forms::DialogueAuthorStatus::ok);
  for (auto& [signature, data] : expected) {
    if (signature == "ENAM") {
      data = {std::byte{0x00}, std::byte{0x01}, std::byte{0x05}, std::byte{0x00}};
    }
  }
  EXPECT_EQ(subrecords_of(*fo4::find_record(plugin, key)), expected);
}
TEST(DialogueAuthoring, EmptyPatchListsClearTheirRuns) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true, topic_with(rich_info)), "Q.esp");
  const auto key = fo4::FormKey::parse("000802:Q.esp");
  fo4::forms::DialogueInfoPatch patch;
  patch.responses = std::vector<fo4::forms::DialogueResponseSpec>{};
  patch.conditions = std::vector<fo4::CtdaCondition>{};
  EXPECT_EQ(fo4::forms::update_dialogue_info(plugin, key, patch), fo4::forms::DialogueAuthorStatus::ok);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Q.esp");
  const auto* updated = fo4::find_record(reread, key);
  ASSERT_NE(updated, nullptr);
  EXPECT_EQ(sub_tags(*updated), (std::vector<std::string>{"EDID", "ENAM", "TPIC", "PNAM", "DNAM", "GNAM", "IOVR", "NAM0", "INAM"}));
  EXPECT_EQ(u32_of(*updated, "ENAM"), 0x00050001u);
}
TEST(DialogueAuthoring, NewRunsGoBeforeTheFirstAfterConditionsSubrecordWhenNoOldRunExists) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true, topic_with(bare_info)), "Q.esp");
  const auto key = fo4::FormKey::parse("000802:Q.esp");
  fo4::forms::DialogueResponseSpec response;
  response.text = "Only";
  fo4::forms::DialogueInfoPatch responses;
  responses.responses = std::vector<fo4::forms::DialogueResponseSpec>{response};
  EXPECT_EQ(fo4::forms::update_dialogue_info(plugin, key, responses), fo4::forms::DialogueAuthorStatus::ok);
  EXPECT_EQ(sub_tags(*fo4::find_record(plugin, key)), (std::vector<std::string>{"ENAM", "PNAM", "TRDA", "NAM1", "NAM2", "NAM3", "NAM4", "RNAM",
                                      "NAM0", "INAM"}));
  fo4::CtdaCondition condition;
  condition.function = 72;
  condition.comparison_raw = 0x3f800000u;
  condition.reference = 0x800u;
  fo4::forms::DialogueInfoPatch conditions;
  conditions.conditions = std::vector<fo4::CtdaCondition>{condition};
  EXPECT_EQ(fo4::forms::update_dialogue_info(plugin, key, conditions), fo4::forms::DialogueAuthorStatus::ok);
  EXPECT_EQ(sub_tags(*fo4::find_record(plugin, key)), (std::vector<std::string>{"ENAM", "PNAM", "TRDA", "NAM1", "NAM2", "NAM3", "NAM4", "CTDA",
                                      "RNAM", "NAM0", "INAM"}));
}
TEST(DialogueAuthoring, NewRunsGoBeforeInamWhenInamIsTheOnlyTailSubrecord) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true, topic_with(inam_info)), "Q.esp");
  const auto key = fo4::FormKey::parse("000802:Q.esp");
  fo4::forms::DialogueResponseSpec response;
  response.text = "Only";
  fo4::forms::DialogueInfoPatch responses;
  responses.responses = std::vector<fo4::forms::DialogueResponseSpec>{response};
  EXPECT_EQ(fo4::forms::update_dialogue_info(plugin, key, responses), fo4::forms::DialogueAuthorStatus::ok);
  EXPECT_EQ(sub_tags(*fo4::find_record(plugin, key)), (std::vector<std::string>{"ENAM", "PNAM", "TRDA", "NAM1", "NAM2", "NAM3", "NAM4", "INAM"}));
  fo4::CtdaCondition condition;
  condition.function = 72;
  condition.comparison_raw = 0x3f800000u;
  condition.reference = 0x800u;
  fo4::forms::DialogueInfoPatch conditions;
  conditions.conditions = std::vector<fo4::CtdaCondition>{condition};
  EXPECT_EQ(fo4::forms::update_dialogue_info(plugin, key, conditions), fo4::forms::DialogueAuthorStatus::ok);
  EXPECT_EQ(sub_tags(*fo4::find_record(plugin, key)), (std::vector<std::string>{"ENAM", "PNAM", "TRDA", "NAM1", "NAM2", "NAM3", "NAM4", "CTDA", "INAM"}));
}
TEST(DialogueAuthoring, LocalizedResponseUpdatePreservesStringIdOnRoundTrip) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true, topic_with(localized_response_info), 0x80u), "Q.esp");
  const auto key = fo4::FormKey::parse("000802:Q.esp");
  fo4::forms::DialogueResponseSpec response;
  response.number = 1;
  response.script_notes = "Changed notes";
  fo4::forms::DialogueInfoPatch patch;
  patch.responses = std::vector<fo4::forms::DialogueResponseSpec>{response};
  ASSERT_EQ(fo4::forms::update_dialogue_info(plugin, key, patch), fo4::forms::DialogueAuthorStatus::ok);
  const auto saved = fo4::read_plugin(fo4::write_plugin(plugin), "Q.esp");
  const auto* record = fo4::find_record(saved, key);
  ASSERT_NE(record, nullptr);
  ASSERT_NE(find_subrecord(*record, "NAM1"), nullptr);
  EXPECT_EQ(u32_of(*record, "NAM1"), 0x12345678u);
  ASSERT_NE(find_subrecord(*record, "NAM2"), nullptr);
  EXPECT_EQ(text_of(*find_subrecord(*record, "NAM2")), "Changed notes");
}
TEST(DialogueAuthoring, DuplicateResponseNumbersReturnStructureInvalidWithoutWriting) {
  const auto key = fo4::FormKey::parse("000802:Q.esp");
  for (const bool duplicate_existing : {false, true}) {
    auto plugin = fo4::read_plugin(quest_plugin({}, true, topic_with( duplicate_existing ? duplicate_response_info : localized_response_info)), "Q.esp");
    const auto before = fo4::write_plugin(plugin);
    fo4::forms::DialogueResponseSpec response;
    response.number = 1;
    fo4::forms::DialogueInfoPatch patch;
    patch.flags = 3;
    patch.responses = duplicate_existing ? std::vector<fo4::forms::DialogueResponseSpec>{response}
                                         : std::vector<fo4::forms::DialogueResponseSpec>{response, response};
    EXPECT_EQ(fo4::forms::update_dialogue_info(plugin, key, patch), fo4::forms::DialogueAuthorStatus::structure_invalid);
    EXPECT_EQ(fo4::write_plugin(plugin), before);
  }
}
TEST(DialogueAuthoring, ShortResponseDataReturnsStructureInvalidWithoutWriting) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true, topic_with(short_response_info)), "Q.esp");
  const auto before = fo4::write_plugin(plugin);
  fo4::forms::DialogueResponseSpec response;
  response.number = 1;
  fo4::forms::DialogueInfoPatch patch;
  patch.flags = 3;
  patch.responses = std::vector<fo4::forms::DialogueResponseSpec>{response};
  EXPECT_EQ(fo4::forms::update_dialogue_info(plugin, fo4::FormKey::parse("000802:Q.esp"), patch), fo4::forms::DialogueAuthorStatus::structure_invalid);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(DialogueAuthoring, LocalizedPluginRefusesResponseTextAndWritesNothing) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true, {}, 0x80u), "Q.esp");
  fo4::forms::DialogueTopicSpec topic;
  topic.editor_id = "RadicleTopic";
  const auto dial = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic);
  ASSERT_EQ(dial.status, fo4::forms::DialogueAuthorStatus::ok);
  const auto info = fo4::forms::create_dialogue_info(plugin, dial.key, fo4::forms::DialogueInfoSpec{});
  ASSERT_EQ(info.status, fo4::forms::DialogueAuthorStatus::ok);
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::forms::create_dialogue_info(plugin, dial.key, info_spec()).status, fo4::forms::DialogueAuthorStatus::localized_unsupported);
  EXPECT_EQ(fo4::forms::update_dialogue_info(plugin, info.key, info_spec()), fo4::forms::DialogueAuthorStatus::localized_unsupported);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(DialogueAuthoring, CreateInfoWithSetStageOnEndWritesTheParentStageSubrecordBeforeNam0) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto topic = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec());
  ASSERT_EQ(topic.status, fo4::forms::DialogueAuthorStatus::ok);
  const auto info = fo4::forms::create_dialogue_info(plugin, topic.key, stage_info_spec({}, 30));
  ASSERT_EQ(info.status, fo4::forms::DialogueAuthorStatus::ok);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Q.esp");
  const auto* record = fo4::find_record(reread, info.key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(sub_tags(*record), (std::vector<std::string>{"ENAM", "PNAM", "TRDA", "NAM1", "NAM2", "NAM3", "NAM4", "TIQS", "NAM0", "INAM"}));
  EXPECT_EQ(find_subrecord(*record, "TIQS")->data, stage_pair(0xFFFF, 30));
}
TEST(DialogueAuthoring, CreateInfoWithSetStageOnBeginWritesTheParentStageSubrecord) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto topic = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec());
  const auto info = fo4::forms::create_dialogue_info(plugin, topic.key, stage_info_spec(25, {}));
  ASSERT_EQ(info.status, fo4::forms::DialogueAuthorStatus::ok);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Q.esp");
  const auto* record = fo4::find_record(reread, info.key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(find_subrecord(*record, "TIQS")->data, stage_pair(25, 0xFFFF));
}
TEST(DialogueAuthoring, CreateInfoWithBothStagesWritesTiqsAfterTheConditionRunAndBeforeNam0) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto topic = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec());
  auto spec = stage_info_spec(10, 40);
  fo4::CtdaCondition condition;
  condition.function = 72;
  condition.comparison_raw = 0x3f800000u;
  condition.reference = 0x800u;
  spec.conditions.push_back(condition);
  const auto info = fo4::forms::create_dialogue_info(plugin, topic.key, spec);
  ASSERT_EQ(info.status, fo4::forms::DialogueAuthorStatus::ok);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Q.esp");
  const auto* record = fo4::find_record(reread, info.key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(sub_tags(*record), (std::vector<std::string>{"ENAM", "PNAM", "TRDA", "NAM1", "NAM2", "NAM3", "NAM4", "CTDA", "TIQS", "NAM0", "INAM"}));
  EXPECT_EQ(find_subrecord(*record, "TIQS")->data, stage_pair(10, 40));
}
TEST(DialogueAuthoring, CreateInfoWithoutStagesWritesNoParentStageSubrecord) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto topic = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec());
  const auto info = fo4::forms::create_dialogue_info(plugin, topic.key, info_spec());
  ASSERT_EQ(info.status, fo4::forms::DialogueAuthorStatus::ok);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Q.esp");
  const auto* record = fo4::find_record(reread, info.key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(find_subrecord(*record, "TIQS"), nullptr);
}
TEST(DialogueAuthoring, UpdateSetsTheBeginHalfOfAnExistingTiqsAndKeepsTheEndHalf) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto topic = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec());
  const auto info = fo4::forms::create_dialogue_info(plugin, topic.key, stage_info_spec({}, 20));
  ASSERT_EQ(info.status, fo4::forms::DialogueAuthorStatus::ok);
  fo4::forms::DialogueInfoPatch begin;
  begin.set_stage_on_begin = 5;
  EXPECT_EQ(fo4::forms::update_dialogue_info(plugin, info.key, begin), fo4::forms::DialogueAuthorStatus::ok);
  auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Q.esp");
  const auto* record = fo4::find_record(reread, info.key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(sub_tags(*record), (std::vector<std::string>{"ENAM", "PNAM", "TRDA", "NAM1", "NAM2", "NAM3", "NAM4", "TIQS", "NAM0", "INAM"}));
  EXPECT_EQ(find_subrecord(*record, "TIQS")->data, stage_pair(5, 20));
  EXPECT_EQ(fo4::forms::update_dialogue_info(plugin, info.key, info_spec()), fo4::forms::DialogueAuthorStatus::ok);
  reread = fo4::read_plugin(fo4::write_plugin(plugin), "Q.esp");
  record = fo4::find_record(reread, info.key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(find_subrecord(*record, "TIQS")->data, stage_pair(5, 20));
}
TEST(DialogueAuthoring, UpdateReplacesOnlyTheStageHalfThatIsSet) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto topic = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec());
  const auto info = fo4::forms::create_dialogue_info(plugin, topic.key, stage_info_spec(10, 40));
  ASSERT_EQ(info.status, fo4::forms::DialogueAuthorStatus::ok);
  fo4::forms::DialogueInfoPatch end;
  end.set_stage_on_end = 30;
  EXPECT_EQ(fo4::forms::update_dialogue_info(plugin, info.key, end), fo4::forms::DialogueAuthorStatus::ok);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Q.esp");
  const auto* record = fo4::find_record(reread, info.key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(find_subrecord(*record, "TIQS")->data, stage_pair(10, 30));
  EXPECT_EQ(sub_tags(*record), (std::vector<std::string>{"ENAM", "PNAM", "TRDA", "NAM1", "NAM2", "NAM3", "NAM4", "TIQS", "NAM0", "INAM"}));
}
TEST(DialogueAuthoring, CreateInfoWithBothStagesNoneWritesNoParentStageSubrecord) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto topic = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec());
  const auto info = fo4::forms::create_dialogue_info(plugin, topic.key, stage_info_spec(0xFFFF, 0xFFFF));
  ASSERT_EQ(info.status, fo4::forms::DialogueAuthorStatus::ok);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Q.esp");
  const auto* record = fo4::find_record(reread, info.key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(find_subrecord(*record, "TIQS"), nullptr);
}
TEST(DialogueAuthoring, UpdateClearingBothStagesRemovesTheTiqsSubrecord) {
  auto plugin = fo4::read_plugin(quest_plugin({}, true), "Q.esp");
  const auto topic = fo4::forms::create_dialogue_topic(plugin, quest_key(), topic_spec());
  const auto info = fo4::forms::create_dialogue_info(plugin, topic.key, stage_info_spec(10, 40));
  ASSERT_EQ(info.status, fo4::forms::DialogueAuthorStatus::ok);
  fo4::forms::DialogueInfoPatch clear;
  clear.set_stage_on_begin = 0xFFFF;
  clear.set_stage_on_end = 0xFFFF;
  EXPECT_EQ(fo4::forms::update_dialogue_info(plugin, info.key, clear), fo4::forms::DialogueAuthorStatus::ok);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Q.esp");
  const auto* record = fo4::find_record(reread, info.key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(find_subrecord(*record, "TIQS"), nullptr);
  EXPECT_EQ(sub_tags(*record), (std::vector<std::string>{"ENAM", "PNAM", "TRDA", "NAM1", "NAM2", "NAM3", "NAM4", "NAM0", "INAM"}));
}
}  // namespace sec_test_dialogue_authoring_p1

namespace sec_test_info_response_bytes {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::zstr;
namespace {
using fo4::Signature;
constexpr std::string_view k_key = "000800:Patch.esp";
Bytes response(std::uint8_t number) {
  ByteWriter out;
  out.u32(0x810);
  out.u8(number);
  out.u32(0x811);
  out.u8(0xAB);
  out.u16(90);
  out.u32(0xFFFFFFFF);
  out.u32(42);
  return out.bytes;
}
Bytes make_plugin(std::initializer_list<std::byte> nam9) {
  ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {"Fallout4.esm"});
  const auto group = fo4::test::begin_group(out, "INFO", 0);
  const auto record = fo4::test::begin_record(out, "INFO", 0, 0x01000800u);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleInfo"));
  fo4::test::write_subrecord(out, "TRDA", response(1));
  for (const auto* member : {"NAM1", "NAM2", "NAM3", "NAM4"}) {
    fo4::test::write_subrecord(out, member, Bytes{std::byte{0}});
  }
  fo4::test::write_subrecord(out, "NAM9", Bytes(nam9));
  fo4::test::write_subrecord(out, "WZMD", Bytes{});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
fo4::schema::ScalarFieldDescriptor row() {
  const auto field = fo4::schema::scalar_field_descriptor( fo4::Signature::from_string("INFO"), "INFO\\ResponseBytes");
  EXPECT_TRUE(field.has_value());
  return field.value_or(fo4::schema::ScalarFieldDescriptor{});
}
Bytes nam9_payload(const fo4::Plugin& plugin, const fo4::FormKey& record_key) {
  const auto* record = fo4::find_record(plugin, record_key);
  EXPECT_NE(record, nullptr);
  if (record == nullptr) return {};
  for (const auto& subrecord : record->subrecords) { if (subrecord.signature == fo4::Signature::from_string("NAM9")) return subrecord.data; }
  return {};
}
std::string nam9_message(const fo4::Plugin& plugin, const fo4::FormKey& record_key) {
  const auto* record = fo4::find_record(plugin, record_key);
  EXPECT_NE(record, nullptr);
  if (record == nullptr) return {};
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature != fo4::Signature::from_string("NAM9")) continue;
    return fo4::schema::decode_scalar(subrecord.data, row().scalar);
  }
  return {};
}
std::optional<Bytes> subrecord_payload(const fo4::Plugin& plugin, const fo4::FormKey& record_key, Signature signature) {
  const auto* record = fo4::find_record(plugin, record_key);
  EXPECT_NE(record, nullptr);
  if (record == nullptr) return std::nullopt;
  for (const auto& subrecord : record->subrecords) { if (subrecord.signature == signature) return subrecord.data; }
  return std::nullopt;
}
std::vector<Signature> subrecord_signatures(const fo4::Plugin& plugin, const fo4::FormKey& record_key) {
  std::vector<Signature> out;
  const auto* record = fo4::find_record(plugin, record_key);
  EXPECT_NE(record, nullptr);
  if (record == nullptr) return out;
  for (const auto& subrecord : record->subrecords) out.push_back(subrecord.signature);
  return out;
}
template <typename Fn> std::string thrown_message(Fn&& fn) {
  try {
    fn();
  } catch (const std::exception& error) { return error.what(); }
  return {};
}
}  // namespace
// Constraint: the row must read the payload itself as lowercase hex; the regression this detects is a byte-array read that decodes as text or echoes the raw span.
TEST(InfoResponseBytes, ReadsThePayloadAsLowercaseHex) {
  auto plugin = fo4::read_plugin( make_plugin({std::byte{0xDE}, std::byte{0xAD}, std::byte{0xBE}, std::byte{0xEF}}), "Patch.esp");
  const auto record_key = fo4::FormKey::parse(k_key);
  const auto field = row();
  EXPECT_EQ(field.scalar.storage, fo4::schema::ScalarStorage::bytes);
  EXPECT_EQ(field.scalar.subrecord, fo4::Signature::from_string("NAM9"));
  EXPECT_EQ(nam9_message(plugin, record_key), "deadbeef");
  EXPECT_EQ(nam9_payload(plugin, record_key).size(), std::size_t{4});
  EXPECT_EQ(fo4::record_field_count(plugin, record_key, field), std::optional<std::size_t>{1});
}
TEST(InfoResponseBytes, SetReplacesTheWholePayloadAtEveryLength) {
  // Constraint: a bytes write must replace the payload rather than patch a fixed slot, so the length follows the value.
  auto plugin = fo4::read_plugin(make_plugin({std::byte{0xDE}, std::byte{0xAD}}), "Patch.esp");
  const auto record_key = fo4::FormKey::parse(k_key);
  const auto field = row();
  ASSERT_EQ(fo4::set_record_scalar(plugin, record_key, field, 0, "00112233"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(nam9_payload(plugin, record_key).size(), std::size_t{4});
  EXPECT_EQ(nam9_message(plugin, record_key), "00112233");
  auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(nam9_message(reread, record_key), "00112233");
  EXPECT_EQ(nam9_payload(reread, record_key).size(), std::size_t{4});
  ASSERT_EQ(fo4::set_record_scalar(reread, record_key, field, 0, "00"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(nam9_payload(reread, record_key).size(), std::size_t{1});
  EXPECT_EQ(nam9_message(reread, record_key), "00");
  ASSERT_EQ(fo4::set_record_scalar(reread, record_key, field, 0, ""), fo4::ScalarMutationStatus::updated);
  EXPECT_TRUE(nam9_payload(reread, record_key).empty());
  EXPECT_EQ(nam9_message(reread, record_key), "");
  const auto emptied = fo4::read_plugin(fo4::write_plugin(reread), "Patch.esp");
  EXPECT_TRUE(nam9_payload(emptied, record_key).empty());
  EXPECT_EQ(nam9_message(emptied, record_key), "");
}
TEST(InfoResponseBytes, RefusesMalformedHexWithTheExactMessages) {
  // Constraint: a malformed or odd-length hex value must be refused before it can truncate the payload or shift the bytes after the bad pair.
  auto plugin = fo4::read_plugin(make_plugin({std::byte{0xDE}, std::byte{0xAD}}), "Patch.esp");
  const auto record_key = fo4::FormKey::parse(k_key);
  const auto field = row();
  EXPECT_EQ(thrown_message([&] { fo4::set_record_scalar(plugin, record_key, field, 0, "0g"); }), "Response NAM9 bytes is not hexadecimal");
  EXPECT_EQ(thrown_message([&] { fo4::set_record_scalar(plugin, record_key, field, 0, "0"); }), "Response NAM9 bytes is not an even-length hex string");
  EXPECT_EQ(thrown_message([&] { fo4::set_record_scalar(plugin, record_key, field, 0, "abc"); }), "Response NAM9 bytes is not an even-length hex string");
  EXPECT_EQ(nam9_message(plugin, record_key), "dead");
  EXPECT_EQ(nam9_payload(plugin, record_key).size(), std::size_t{2});
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(nam9_message(reread, record_key), "dead");
}
// Constraint: a bytes write must leave the response grouping and its zero-byte marker alone; the regression this detects is a write that drops WZMD or breaks TRDA,NAM1..NAM4.
TEST(InfoResponseBytes, SetKeepsTheResponseShapeAndTheMarkerIntact) {
  auto plugin = fo4::read_plugin(make_plugin({}), "Patch.esp");
  const auto record_key = fo4::FormKey::parse(k_key);
  const auto field = row();
  const auto trda = Signature::from_string("TRDA");
  const auto nam9 = Signature::from_string("NAM9");
  ASSERT_EQ(fo4::set_record_scalar(plugin, record_key, field, 0, "cafebabe"), fo4::ScalarMutationStatus::updated);
  const std::vector<Signature> shape{Signature::from_string("EDID"), trda, Signature::from_string("NAM1"), Signature::from_string("NAM2"),
                                     Signature::from_string("NAM3"), Signature::from_string("NAM4"), nam9, Signature::from_string("WZMD")};
  EXPECT_EQ(subrecord_signatures(plugin, record_key), shape) << "the NAM9 write changed the response's member order";
  const auto prefix = subrecord_payload(plugin, record_key, trda);
  ASSERT_TRUE(prefix.has_value()) << "the NAM9 write dropped the TRDA prefix";
  EXPECT_EQ(*prefix, response(1)) << "the NAM9 write changed the TRDA prefix bytes";
  const auto marker = subrecord_payload(plugin, record_key, Signature::from_string("WZMD"));
  ASSERT_TRUE(marker.has_value()) << "the NAM9 write dropped the zero-byte WZMD marker";
  EXPECT_TRUE(marker->empty()) << "the zero-byte WZMD marker gained a payload";
  EXPECT_EQ(subrecord_payload(plugin, record_key, nam9), (std::optional<Bytes>{Bytes{std::byte{0xCA}, std::byte{0xFE}, std::byte{0xBA}, std::byte{0xBE}}}));
  const auto number = fo4::schema::scalar_field_descriptor( Signature::from_string("INFO"), "INFO\\ResponseNumber");
  ASSERT_TRUE(number.has_value());
  EXPECT_EQ(fo4::record_field_count(plugin, record_key, *number), std::optional<std::size_t>{1});
  EXPECT_EQ(fo4::set_record_scalar(plugin, record_key, *number, 0, "2"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(nam9_message(plugin, record_key), "cafebabe");
  EXPECT_EQ(subrecord_signatures(plugin, record_key), shape) << "a response-number write changed the member order after a NAM9 write";
}
}  // namespace sec_test_info_response_bytes
