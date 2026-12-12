#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <fo4/papyrus/parser.hpp>
#include <fo4/papyrus/quest_fragment_source.hpp>

namespace {

using fo4::papyrus::Parser;
using fo4::papyrus::QuestFragmentAction;
using fo4::papyrus::QuestFragmentActionKind;
using fo4::papyrus::isManagedQuestFragmentSource;
using fo4::papyrus::removeQuestFragmentSource;
using fo4::papyrus::updateQuestFragmentSource;

QuestFragmentAction act(QuestFragmentActionKind kind, std::uint16_t value) {
  QuestFragmentAction action;
  action.kind = kind;
  action.value = value;
  return action;
}

bool contains(const std::string& text, const char* needle) { return text.find(needle) != std::string::npos; }

}

TEST(PapyrusQuestFragmentSource, UpdatesOneStageWithoutDroppingOtherStages) {
  const std::vector<QuestFragmentAction> actions{act(QuestFragmentActionKind::Display, 0),
                                                 act(QuestFragmentActionKind::Complete, 1),
                                                 act(QuestFragmentActionKind::SetStage, 20)};
  const auto first = updateQuestFragmentSource({}, "QF_Test", 10, 0, actions);
  ASSERT_TRUE(first.has_value());
  EXPECT_FALSE(Parser::parse(*first).hasErrors());
  EXPECT_TRUE(contains(*first, "SetObjectiveDisplayed(0)"));
  EXPECT_TRUE(contains(*first, "SetObjectiveCompleted(1)"));
  EXPECT_TRUE(contains(*first, "SetStage(20)"));
  const auto second = updateQuestFragmentSource(*first, "QF_Test", 20, 0, actions);
  ASSERT_TRUE(second.has_value());
  const auto changed =
      updateQuestFragmentSource(*second, "QF_Test", 10, 0, {act(QuestFragmentActionKind::SetStage, 30)});
  ASSERT_TRUE(changed.has_value());
  EXPECT_TRUE(contains(*changed, "Fragment_Stage_0020_Item_00"));
  EXPECT_TRUE(contains(*changed, "SetStage(20)"));
  EXPECT_TRUE(contains(*changed, "SetStage(30)"));
}

TEST(PapyrusQuestFragmentSource, RefusesUnownedOrAmbiguousScripts) {
  const std::vector<QuestFragmentAction> actions{act(QuestFragmentActionKind::SetStage, 20)};
  EXPECT_FALSE(updateQuestFragmentSource("Scriptname QF_Test Extends Quest\n", "QF_Test", 10, 0, actions));
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test\nFunction Evil()", 10, 0, actions));
  EXPECT_FALSE(updateQuestFragmentSource({}, "Function", 10, 0, actions));
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0, {}));
  const auto source = updateQuestFragmentSource({}, "QF_Test", 10, 0, actions);
  ASSERT_TRUE(source.has_value());
  EXPECT_FALSE(updateQuestFragmentSource(*source, "QF_Other", 10, 0, actions));
  EXPECT_FALSE(updateQuestFragmentSource(*source + "Function Broken(\n", "QF_Test", 10, 0, actions));
  const auto typed = std::string("; GardenTools managed quest fragments\n") +
                     "Scriptname QF_Test Extends Quest Hidden Const\nInt Function Fragment_Stage_0010_Item_00()\n"
                     "Return 7\nEndFunction\n";
  EXPECT_FALSE(updateQuestFragmentSource(typed, "QF_Test", 10, 0, actions));
}

TEST(PapyrusQuestFragmentSource, AcceptsNamespacedScriptNamesOnly) {
  const std::vector<QuestFragmentAction> actions{act(QuestFragmentActionKind::SetStage, 20)};
  EXPECT_TRUE(updateQuestFragmentSource({}, "Fragments:Quests:QF_Test", 10, 0, actions).has_value());
  EXPECT_FALSE(updateQuestFragmentSource({}, ":QF_Test", 10, 0, actions).has_value());
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test:", 10, 0, actions).has_value());
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF Test", 10, 0, actions).has_value());
}

TEST(PapyrusQuestFragmentSource, EmitsObjectiveFlagsOnlyWhenGiven) {
  const auto plain = updateQuestFragmentSource(
      {}, "QF_Flags", 10, 0, {act(QuestFragmentActionKind::Display, 3), act(QuestFragmentActionKind::Complete, 4)});
  ASSERT_TRUE(plain.has_value());
  EXPECT_TRUE(contains(*plain, "SetObjectiveDisplayed(3)\n"));
  EXPECT_TRUE(contains(*plain, "SetObjectiveCompleted(4)\n"));
  auto hide = act(QuestFragmentActionKind::Display, 5);
  hide.visible = false;
  const auto hidden = updateQuestFragmentSource({}, "QF_Flags", 10, 0, {hide});
  ASSERT_TRUE(hidden.has_value());
  EXPECT_TRUE(contains(*hidden, "SetObjectiveDisplayed(5, false, false)\n"));
  auto force = act(QuestFragmentActionKind::Display, 6);
  force.force = true;
  const auto forced = updateQuestFragmentSource({}, "QF_Flags", 10, 0, {force});
  ASSERT_TRUE(forced.has_value());
  EXPECT_TRUE(contains(*forced, "SetObjectiveDisplayed(6, true, true)\n"));
  auto uncomplete = act(QuestFragmentActionKind::Complete, 7);
  uncomplete.completed = false;
  const auto reopened = updateQuestFragmentSource({}, "QF_Flags", 10, 0, {uncomplete});
  ASSERT_TRUE(reopened.has_value());
  EXPECT_TRUE(contains(*reopened, "SetObjectiveCompleted(7, false)\n"));
  auto done = act(QuestFragmentActionKind::Complete, 8);
  done.completed = true;
  const auto completed = updateQuestFragmentSource({}, "QF_Flags", 10, 0, {done});
  ASSERT_TRUE(completed.has_value());
  EXPECT_TRUE(contains(*completed, "SetObjectiveCompleted(8, true)\n"));
}

TEST(PapyrusQuestFragmentSource, RefusesObjectiveFlagsOnTheWrongActionKind) {
  auto displayCompleted = act(QuestFragmentActionKind::Display, 1);
  displayCompleted.completed = true;
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Flags", 10, 0, {displayCompleted}).has_value());
  auto completeVisible = act(QuestFragmentActionKind::Complete, 1);
  completeVisible.visible = true;
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Flags", 10, 0, {completeVisible}).has_value());
  auto completeForce = act(QuestFragmentActionKind::Complete, 1);
  completeForce.force = false;
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Flags", 10, 0, {completeForce}).has_value());
  auto stageFlag = act(QuestFragmentActionKind::SetStage, 20);
  stageFlag.completed = true;
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Flags", 10, 0, {stageFlag}).has_value());
}

TEST(PapyrusQuestFragmentSource, RemovesOneManagedFunctionAndRefusesUnmanagedSource) {
  const std::vector<QuestFragmentAction> actions{act(QuestFragmentActionKind::SetStage, 20)};
  const auto first = updateQuestFragmentSource({}, "QF_Test", 10, 0, actions);
  ASSERT_TRUE(first.has_value());
  const auto both = updateQuestFragmentSource(*first, "QF_Test", 20, 0, actions);
  ASSERT_TRUE(both.has_value());
  ASSERT_TRUE(isManagedQuestFragmentSource(*both));
  const auto removed = removeQuestFragmentSource(*both, "QF_Test", 10, 0);
  ASSERT_TRUE(removed.has_value());
  EXPECT_FALSE(contains(*removed, "Fragment_Stage_0010_Item_00"));
  EXPECT_TRUE(contains(*removed, "SetStage(20)"));
  EXPECT_FALSE(Parser::parse(*removed).hasErrors());
  EXPECT_FALSE(removeQuestFragmentSource(*removed, "QF_Test", 10, 0).has_value());
  EXPECT_FALSE(removeQuestFragmentSource("Scriptname QF_Test Extends Quest\n", "QF_Test", 10, 0).has_value());
  EXPECT_FALSE(isManagedQuestFragmentSource("Scriptname QF_Test Extends Quest\n"));
}

TEST(PapyrusQuestFragmentSource, WritesFreeFormCodeWithKmyQuest) {
  auto code = act(QuestFragmentActionKind::Code, 0);
  code.code = "kmyQuest.StartTimer(5.0)\r\nIf Game.GetPlayer().IsInCombat()\r\n  SetStage(30)\r\nEndIf\r\n\r\n";
  code.kmyQuest = "MyQuestScript";
  const auto source =
      updateQuestFragmentSource({}, "QF_Test", 10, 0, {act(QuestFragmentActionKind::SetStage, 20), code});
  ASSERT_TRUE(source.has_value()) << source.error();
  EXPECT_FALSE(Parser::parse(*source).hasErrors());
  EXPECT_TRUE(contains(*source, "    Quest __temp = self as Quest\n"
                                "    MyQuestScript kmyQuest = __temp as MyQuestScript\n"
                                "    SetStage(20)\n"
                                "    kmyQuest.StartTimer(5.0)\n"
                                "    If Game.GetPlayer().IsInCombat()\n"
                                "      SetStage(30)\n"
                                "    EndIf\n"
                                "EndFunction\n"));
  EXPECT_FALSE(contains(*source, "\r"));
}

// Detects: fragment code that closes the fragment and declares other members, does not parse, or carries fields of another action.
TEST(PapyrusQuestFragmentSource, RefusesCodeThatLeavesTheFragmentBody) {
  const auto codeAction = [](std::string text) {
    auto action = act(QuestFragmentActionKind::Code, 0);
    action.code = std::move(text);
    return action;
  };
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0, {codeAction("EndFunction\nFunction Evil()\n")}));
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0, {codeAction("EndFunction\nInt Property P Auto\nFunction G()\n")}));
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0, {codeAction("If true\n")}));
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0, {codeAction("  \n\t\n")}));
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0, {codeAction(std::string("A()\0B()", 7))}));
  auto withFlag = codeAction("SetStage(5)");
  withFlag.visible = true;
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0, {withFlag}));
  auto badType = codeAction("SetStage(5)");
  badType.kmyQuest = "My Quest";
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0, {badType}));
  auto first = codeAction("SetStage(5)");
  first.kmyQuest = "ScriptA";
  auto second = codeAction("SetStage(6)");
  second.kmyQuest = "ScriptB";
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0, {first, second}));
  auto stray = act(QuestFragmentActionKind::SetStage, 5);
  stray.code = "SetStage(6)";
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0, {stray}));
  EXPECT_FALSE(updateQuestFragmentSource({}, "QF_Test", 10, 0,
                                         {codeAction(std::string(fo4::papyrus::kMaxQuestFragmentCode + 1, 'A'))}));
}

TEST(PapyrusQuestFragmentSource, WritesTopicInfoBeginAndEndFragments) {
  using fo4::papyrus::isManagedTopicInfoFragmentSource;
  using fo4::papyrus::updateTopicInfoFragmentSource;
  const auto first = updateTopicInfoFragmentSource({}, "TIF_Test_00000800", true, "kmyQuest.SetStage(20)",
                                                   std::string("MyQuestScript"));
  ASSERT_TRUE(first.has_value()) << first.error();
  EXPECT_TRUE(isManagedTopicInfoFragmentSource(*first));
  EXPECT_FALSE(isManagedQuestFragmentSource(*first));
  const auto parsed = Parser::parse(*first);
  EXPECT_FALSE(parsed.hasErrors());
  ASSERT_TRUE(parsed.extends.has_value());
  EXPECT_EQ(*parsed.extends, "TopicInfo");
  EXPECT_TRUE(contains(*first, "Function Fragment_End(ObjectReference akSpeakerRef)\n"
                               "    Actor akSpeaker = akSpeakerRef as Actor\n"
                               "    MyQuestScript kmyQuest = GetOwningQuest() as MyQuestScript\n"
                               "    kmyQuest.SetStage(20)\n"
                               "EndFunction\n"));
  const auto both = updateTopicInfoFragmentSource(*first, "TIF_Test_00000800", false, "akSpeaker.EvaluatePackage()", {});
  ASSERT_TRUE(both.has_value()) << both.error();
  const auto replaced = updateTopicInfoFragmentSource(*both, "TIF_Test_00000800", true, "GetOwningQuest().SetStage(30)", {});
  ASSERT_TRUE(replaced.has_value()) << replaced.error();
  EXPECT_TRUE(contains(*replaced, "akSpeaker.EvaluatePackage()"));
  EXPECT_TRUE(contains(*replaced, "GetOwningQuest().SetStage(30)"));
  EXPECT_FALSE(contains(*replaced, "SetStage(20)"));
  EXPECT_FALSE(contains(*replaced, "kmyQuest"));
}

// Detects: a topic info fragment written into a quest fragment script, an unmanaged script, or around code that leaves the function body.
TEST(PapyrusQuestFragmentSource, RefusesTopicInfoFragmentsOutsideTheirOwnScript) {
  using fo4::papyrus::updateTopicInfoFragmentSource;
  const auto quest = updateQuestFragmentSource({}, "TIF_Test", 10, 0, {act(QuestFragmentActionKind::SetStage, 20)});
  ASSERT_TRUE(quest.has_value());
  EXPECT_FALSE(updateTopicInfoFragmentSource(*quest, "TIF_Test", true, "SetStage(5)", {}));
  EXPECT_FALSE(updateTopicInfoFragmentSource("Scriptname TIF_Test Extends TopicInfo Hidden Const\n", "TIF_Test", true,
                                             "SetStage(5)", {}));
  EXPECT_FALSE(updateTopicInfoFragmentSource({}, "TIF_Test", true, "EndFunction\nFunction Evil()", {}));
  EXPECT_FALSE(updateTopicInfoFragmentSource({}, "TIF_Test", true, "   ", {}));
  EXPECT_FALSE(updateTopicInfoFragmentSource({}, "TIF_Test", true, "SetStage(5)", std::string("Bad Type")));
  EXPECT_FALSE(updateTopicInfoFragmentSource({}, "TIF Test", true, "SetStage(5)", {}));
  const auto info = updateTopicInfoFragmentSource({}, "TIF_Test", true, "SetStage(5)", {});
  ASSERT_TRUE(info.has_value());
  EXPECT_FALSE(updateQuestFragmentSource(*info, "TIF_Test", 10, 0, {act(QuestFragmentActionKind::SetStage, 20)}));
}

TEST(PapyrusQuestFragmentSource, WritesSceneAndPackageFragmentsInTheirOwnShapes) {
  using fo4::papyrus::RecordFragmentKind;
  using fo4::papyrus::isManagedRecordFragmentSource;
  using fo4::papyrus::packageFragmentFunction;
  using fo4::papyrus::sceneFragmentFunction;
  using fo4::papyrus::updateRecordFragmentSource;
  EXPECT_EQ(sceneFragmentFunction(std::nullopt, false), "Fragment_Begin");
  EXPECT_EQ(sceneFragmentFunction(0u, true), "Fragment_Phase_01_End");
  EXPECT_EQ(sceneFragmentFunction(11u, false), "Fragment_Phase_12_Begin");
  EXPECT_EQ(packageFragmentFunction(2), "Fragment_Change");
  const auto scene = updateRecordFragmentSource(RecordFragmentKind::Scene, {}, "SF_Test_00000900",
                                                sceneFragmentFunction(1u, true), "kmyQuest.SetStage(40)",
                                                std::string("MyQuestScript"));
  ASSERT_TRUE(scene.has_value()) << scene.error();
  EXPECT_TRUE(isManagedRecordFragmentSource(RecordFragmentKind::Scene, *scene));
  EXPECT_FALSE(isManagedRecordFragmentSource(RecordFragmentKind::Package, *scene));
  EXPECT_TRUE(contains(*scene, "Scriptname SF_Test_00000900 Extends Scene Hidden Const\n"));
  EXPECT_TRUE(contains(*scene, "Function Fragment_Phase_02_End()\n"
                               "    MyQuestScript kmyQuest = GetOwningQuest() as MyQuestScript\n"
                               "    kmyQuest.SetStage(40)\n"
                               "EndFunction\n"));
  const auto both = updateRecordFragmentSource(RecordFragmentKind::Scene, *scene, "SF_Test_00000900",
                                               sceneFragmentFunction(std::nullopt, false), "GetOwningQuest().Stop()", {});
  ASSERT_TRUE(both.has_value()) << both.error();
  EXPECT_TRUE(contains(*both, "kmyQuest.SetStage(40)"));
  EXPECT_TRUE(contains(*both, "Function Fragment_Begin()\n    GetOwningQuest().Stop()\nEndFunction\n"));
  EXPECT_FALSE(Parser::parse(*both).hasErrors());

  const auto package = updateRecordFragmentSource(RecordFragmentKind::Package, {}, "PF_Test_00000A00",
                                                  packageFragmentFunction(1), "akActor.EvaluatePackage()", {});
  ASSERT_TRUE(package.has_value()) << package.error();
  EXPECT_TRUE(contains(*package, "Scriptname PF_Test_00000A00 Extends Package Hidden Const\n"));
  EXPECT_TRUE(contains(*package, "Function Fragment_End(Actor akActor)\n    akActor.EvaluatePackage()\nEndFunction\n"));
}

// Detects: a scene or package fragment written into another kind's managed script, under a bad function name, or into an unmanaged script.
TEST(PapyrusQuestFragmentSource, RefusesSceneAndPackageFragmentsOutsideTheirOwnScript) {
  using fo4::papyrus::RecordFragmentKind;
  using fo4::papyrus::updateRecordFragmentSource;
  const auto scene = updateRecordFragmentSource(RecordFragmentKind::Scene, {}, "SF_Test", "Fragment_End", "Stop()", {});
  ASSERT_TRUE(scene.has_value()) << scene.error();
  EXPECT_FALSE(updateRecordFragmentSource(RecordFragmentKind::Package, *scene, "SF_Test", "Fragment_End", "Stop()", {}));
  EXPECT_FALSE(updateRecordFragmentSource(RecordFragmentKind::Scene, "Scriptname SF_Test Extends Scene Hidden Const\n",
                                          "SF_Test", "Fragment_End", "Stop()", {}));
  EXPECT_FALSE(updateRecordFragmentSource(RecordFragmentKind::Scene, {}, "SF_Test", "Fragment End", "Stop()", {}));
  EXPECT_FALSE(updateRecordFragmentSource(RecordFragmentKind::Scene, {}, "SF_Test", "", "Stop()", {}));
  EXPECT_FALSE(updateRecordFragmentSource(RecordFragmentKind::Package, {}, "PF_Test", "Fragment_End",
                                          "EndFunction\nFunction Evil()", {}));
}

TEST(PapyrusQuestFragmentSource, WritesTerminalAndPerkFragmentsWithoutKmyQuest) {
  using fo4::papyrus::RecordFragmentKind;
  using fo4::papyrus::isManagedRecordFragmentSource;
  using fo4::papyrus::perkFragmentFunction;
  using fo4::papyrus::terminalFragmentFunction;
  using fo4::papyrus::updateRecordFragmentSource;
  EXPECT_EQ(terminalFragmentFunction(3), "Fragment_Terminal_03");
  EXPECT_EQ(terminalFragmentFunction(120), "Fragment_Terminal_120");
  EXPECT_EQ(perkFragmentFunction(0), "Fragment_Entry_00");
  const auto terminal = updateRecordFragmentSource(RecordFragmentKind::Terminal, {}, "TERM_Test_00000800",
                                                   terminalFragmentFunction(3), "akTerminalRef.Lock()", {});
  ASSERT_TRUE(terminal) << terminal.error();
  EXPECT_TRUE(isManagedRecordFragmentSource(RecordFragmentKind::Terminal, *terminal));
  EXPECT_FALSE(isManagedRecordFragmentSource(RecordFragmentKind::Perk, *terminal));
  EXPECT_TRUE(contains(*terminal, "Scriptname TERM_Test_00000800 Extends Terminal Hidden Const\n"));
  EXPECT_TRUE(contains(*terminal, "Function Fragment_Terminal_03(ObjectReference akTerminalRef)\n    akTerminalRef.Lock()\nEndFunction\n"));
  const auto perk = updateRecordFragmentSource(RecordFragmentKind::Perk, {}, "PRKF_Test_00000900",
                                               perkFragmentFunction(1), "akActor.AddItem(akTargetRef)", {});
  ASSERT_TRUE(perk) << perk.error();
  EXPECT_TRUE(contains(*perk, "Scriptname PRKF_Test_00000900 Extends Perk Hidden Const\n"));
  EXPECT_TRUE(contains(*perk, "Function Fragment_Entry_01(ObjectReference akTargetRef, Actor akActor)\n"));
  EXPECT_FALSE(updateRecordFragmentSource(RecordFragmentKind::Terminal, {}, "TERM_Test", "Fragment_Terminal_01",
                                          "akTerminalRef.Lock()", std::string("MyQuest")));
  EXPECT_FALSE(updateRecordFragmentSource(RecordFragmentKind::Perk, *terminal, "TERM_Test_00000800",
                                          "Fragment_Entry_00", "akActor.Kill()", {}));
}
