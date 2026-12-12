#include <fo4/papyrus/source_summary.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <string>

namespace {

using fo4::papyrus::SourceSummary;
using fo4::papyrus::summarizeSource;

const fo4::papyrus::SummaryEvent* findEvent(const SourceSummary& summary, const std::string& name, const std::string& state) {
  for (const auto& event : summary.events) {
    if (event.name == name && event.state == state) return &event;
  }
  return nullptr;
}

}  // namespace

TEST(PapyrusSourceSummary, ReadsHeaderImportsPropertiesStatesAndFunctions) {
  const SourceSummary summary = summarizeSource(
      "Scriptname Summary:Probe extends ObjectReference\n"
      "Import Utility\n"
      "Int Property Count Auto\n"
      "Int Property Total AutoReadOnly\n"
      "Function Helper()\n"
      "EndFunction\n"
      "Auto State Busy\n"
      "  Function Tick()\n"
      "  EndFunction\n"
      "EndState\n");
  ASSERT_TRUE(summary.ok);
  EXPECT_EQ(summary.name, "Summary:Probe");
  EXPECT_EQ(summary.extends, "ObjectReference");
  EXPECT_EQ(summary.autoState, "Busy");
  ASSERT_EQ(summary.imports.size(), 1u);
  EXPECT_EQ(summary.imports[0], "Utility");
  ASSERT_EQ(summary.properties.size(), 2u);
  EXPECT_TRUE(summary.properties[0].isAuto);
  ASSERT_EQ(summary.states.size(), 1u);
  EXPECT_EQ(summary.states[0], "Busy");
  ASSERT_EQ(summary.functions.size(), 2u);
  EXPECT_EQ(summary.functions[0].name, "Helper");
  EXPECT_EQ(summary.functions[0].state, "");
  EXPECT_EQ(summary.functions[1].name, "Tick");
  EXPECT_EQ(summary.functions[1].state, "Busy");
}

TEST(PapyrusSourceSummary, FullPropertyIsNotAutoAndListsItsAccessors) {
  const SourceSummary summary = summarizeSource(
      "ScriptName Mixed extends Quest\n"
      "Float Property Speed Hidden\n"
      "  Float Function Get()\n"
      "    Return 1.0\n"
      "  EndFunction\n"
      "  Function Set(Float value)\n"
      "  EndFunction\n"
      "EndProperty\n"
      "Bool Property Flag = true Auto Conditional\n");
  ASSERT_TRUE(summary.ok);
  ASSERT_EQ(summary.properties.size(), 2u);
  EXPECT_EQ(summary.properties[0].name, "Speed");
  EXPECT_FALSE(summary.properties[0].isAuto);
  EXPECT_EQ(summary.properties[1].name, "Flag");
  EXPECT_TRUE(summary.properties[1].isAuto);
  ASSERT_EQ(summary.functions.size(), 2u);
  EXPECT_EQ(summary.functions[0].name, "Speed.Get");
  EXPECT_EQ(summary.functions[1].name, "Speed.Set");
}

TEST(PapyrusSourceSummary, EventCatalogKeepsParametersStatesAndCustomEvents) {
  const SourceSummary summary = summarizeSource(
      "ScriptName Actor extends ObjectReference\n"
      "Event OnDeath(Actor akKiller)\n"
      "EndEvent\n"
      "Event Actor.OnDying(Actor akKiller)\n"
      "EndEvent\n"
      "CustomEvent Ping\n"
      "Function Helper()\n"
      "EndFunction\n"
      "State Dead\n"
      "  Event OnBeginState(String oldState)\n"
      "  EndEvent\n"
      "EndState\n");
  ASSERT_TRUE(summary.ok);
  ASSERT_EQ(summary.events.size(), 4u);

  const auto* death = findEvent(summary, "OnDeath", "");
  ASSERT_NE(death, nullptr);
  EXPECT_FALSE(death->isCustom);
  ASSERT_EQ(death->parameters.size(), 1u);
  EXPECT_EQ(death->parameters[0].type, "Actor");
  EXPECT_EQ(death->parameters[0].name, "akKiller");

  EXPECT_NE(findEvent(summary, "Actor.OnDying", ""), nullptr);

  const auto* ping = findEvent(summary, "Ping", "");
  ASSERT_NE(ping, nullptr);
  EXPECT_TRUE(ping->isCustom);
  EXPECT_TRUE(ping->parameters.empty());

  const auto* begin = findEvent(summary, "OnBeginState", "Dead");
  ASSERT_NE(begin, nullptr);
  ASSERT_EQ(begin->parameters.size(), 1u);
  EXPECT_EQ(begin->parameters[0].type, "String");

  std::size_t eventFunctions = 0;
  for (const auto& function : summary.functions) {
    if (function.isEvent) ++eventFunctions;
  }
  EXPECT_EQ(eventFunctions, 4u);
}

TEST(PapyrusSourceSummary, KeepsSourceCaseOfPrimitiveParameterTypes) {
  const SourceSummary summary = summarizeSource(
      "ScriptName ObjectReference extends Form\n"
      "Event OnPackageEnd(Form[] akItems, Int aiCount, STRING asText)\n"
      "EndEvent\n");
  ASSERT_TRUE(summary.ok);
  ASSERT_EQ(summary.events.size(), 1u);
  ASSERT_EQ(summary.events[0].parameters.size(), 3u);
  EXPECT_EQ(summary.events[0].parameters[0].type, "Form");
  EXPECT_TRUE(summary.events[0].parameters[0].isArray);
  EXPECT_EQ(summary.events[0].parameters[1].type, "Int");
  EXPECT_FALSE(summary.events[0].parameters[1].isArray);
  EXPECT_EQ(summary.events[0].parameters[2].type, "STRING");
}

TEST(PapyrusSourceSummary, NativeFlagsAndSourceOrderAreKept) {
  const SourceSummary summary = summarizeSource(
      "ScriptName Mixed extends Quest\n"
      "Function Alpha(String Text, Var[] Items) Global Native\n"
      "Event OnInit()\n"
      "EndEvent\n"
      "Function Beta()\n"
      "EndFunction\n");
  ASSERT_TRUE(summary.ok);
  ASSERT_EQ(summary.functions.size(), 3u);
  EXPECT_EQ(summary.functions[0].name, "Alpha");
  EXPECT_TRUE(summary.functions[0].isNative);
  EXPECT_EQ(summary.functions[1].name, "OnInit");
  EXPECT_TRUE(summary.functions[1].isEvent);
  EXPECT_EQ(summary.functions[2].name, "Beta");
  EXPECT_FALSE(summary.functions[2].isNative);
}

TEST(PapyrusSourceSummary, RepeatedStateNamesAreMerged) {
  const SourceSummary summary = summarizeSource(
      "ScriptName Repeat extends Quest\n"
      "Auto State Idle\n"
      "  Function Wake()\n"
      "  EndFunction\n"
      "EndState\n"
      "State Idle\n"
      "EndState\n"
      "State Active\n"
      "  Function Wake()\n"
      "  EndFunction\n"
      "EndState\n");
  ASSERT_TRUE(summary.ok);
  ASSERT_EQ(summary.states.size(), 2u);
  EXPECT_EQ(summary.states[0], "Idle");
  EXPECT_EQ(summary.states[1], "Active");
  EXPECT_EQ(summary.autoState, "Idle");
}

TEST(PapyrusSourceSummary, ReportsTheFirstErrorWithItsPosition) {
  const SourceSummary summary = summarizeSource("ScriptName Odd\nInt x = 1 #\n");
  EXPECT_FALSE(summary.ok);
  EXPECT_EQ(summary.errorLine, 2);
  EXPECT_FALSE(summary.errorMessage.empty());
  EXPECT_TRUE(summary.events.empty());
  EXPECT_TRUE(summary.functions.empty());
}

TEST(PapyrusSourceSummary, ReportsTheEarliestErrorWhenALexerErrorComesLater) {
  const SourceSummary summary =
      summarizeSource("ScriptName Odd\nEvent OnX(\nEndEvent\nFunction A()\nEndFunction\nString s = \"unterminated\n");
  EXPECT_FALSE(summary.ok);
  EXPECT_LE(summary.errorLine, 3);
}

TEST(PapyrusSourceSummary, UnbalancedBlocksAreRejected) {
  for (const char* text : {
           "ScriptName Broken\nEvent OnX(\n",
           "ScriptName Broken\nFunction A()\n",
           "ScriptName Broken\nState Busy\n  Function A()\n  EndFunction\n",
           "ScriptName Broken\nEndFunction\n",
           "ScriptName Broken\nEndState\n",
           "ScriptName Broken\nFloat Property P\n  Float Function Get()\n    Return 1.0\n  EndFunction\n",
       }) {
    const SourceSummary summary = summarizeSource(text);
    EXPECT_FALSE(summary.ok) << text;
    EXPECT_GT(summary.errorLine, 0) << text;
  }
}

TEST(PapyrusSourceSummary, LexerEdgeCases) {
  EXPECT_FALSE(summarizeSource("ScriptName Odd\nString s = \"unterminated\n").ok);
  EXPECT_FALSE(summarizeSource("ScriptName Odd\n{ unterminated doc comment\n").ok);
  EXPECT_FALSE(summarizeSource("ScriptName Odd\n;/ unterminated block comment\n").ok);

  const SourceSummary commented = summarizeSource(
      "ScriptName Commented extends Quest ; trailing\n"
      ";/ block\n"
      "Function Hidden()\n"
      "EndFunction /;\n"
      "{ doc comment }\n"
      "Function Shown() ; after\n"
      "EndFunction\n");
  ASSERT_TRUE(commented.ok);
  ASSERT_EQ(commented.functions.size(), 1u);
  EXPECT_EQ(commented.functions[0].name, "Shown");

  const SourceSummary continued = summarizeSource(
      "ScriptName Continued extends Quest\n"
      "Function Wide(Int a, \\\n"
      "    Int b)\n"
      "EndFunction\n");
  ASSERT_TRUE(continued.ok);
  ASSERT_EQ(continued.functions.size(), 1u);
  EXPECT_EQ(continued.functions[0].name, "Wide");
}

TEST(PapyrusSourceSummary, HeaderlessSourceIsRejected) {
  EXPECT_FALSE(summarizeSource("Function NoHeader()\nEndFunction\n").ok);
}

TEST(PapyrusSourceSummary, ModeratelyNestedExpressionsParse) {
  std::string text = "ScriptName Deep extends Quest\nInt Function F()\n  Return ";
  const int depth = 100;
  text.append(depth, '(');
  text += "1";
  text.append(depth, ')');
  text += "\nEndFunction\n";
  const SourceSummary summary = summarizeSource(text);
  ASSERT_TRUE(summary.ok) << summary.errorMessage;
  ASSERT_EQ(summary.functions.size(), 1u);
  EXPECT_EQ(summary.functions[0].name, "F");
}

TEST(PapyrusSourceSummary, ModeratelyNestedBlocksParse) {
  std::string text = "ScriptName Deep extends Quest\nFunction F()\n";
  const int depth = 100;
  for (int i = 0; i < depth; ++i) text += "If true\n";
  for (int i = 0; i < depth; ++i) text += "EndIf\n";
  text += "EndFunction\n";
  const SourceSummary summary = summarizeSource(text);
  ASSERT_TRUE(summary.ok) << summary.errorMessage;
  ASSERT_EQ(summary.functions.size(), 1u);
}
