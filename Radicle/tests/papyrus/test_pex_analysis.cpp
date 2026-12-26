#include "fo4/pex/pex.hpp"
#include "fo4/pex_analysis/script_set.hpp"
#include "papyrus_test_helpers.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using fo4::pex::PexFile;
using fo4::pex::PexFunction;
using fo4::pex::PexInstruction;
using fo4::pex::PexObject;
using fo4::pex::PexProperty;
using fo4::pex::PexState;
using fo4::pex::PexValue;
using fo4::pex::PexValueType;
using fo4::pex::PexVariable;
using fo4::pex_analysis::PexAccessKind;
using fo4::pex_analysis::PexAnalysisStatus;
using fo4::pex_analysis::PexCallKind;
using fo4::pex_analysis::PexFunctionRef;
using fo4::pex_analysis::PexFunctionSlot;

namespace {

using fo4::papyrus_test_helpers::computedWhileFunction;

constexpr std::uint8_t kAssign = 13;
constexpr std::uint8_t kJmp = 20;
constexpr std::uint8_t kJmpF = 22;
constexpr std::uint8_t kCallMethod = 23;
constexpr std::uint8_t kCallParent = 24;
constexpr std::uint8_t kCallStatic = 25;
constexpr std::uint8_t kReturn = 26;
constexpr std::uint8_t kPropGet = 28;
constexpr std::uint8_t kPropSet = 29;
constexpr std::uint8_t kArrayLength = 31;
constexpr std::uint8_t kArrayGetElement = 32;
constexpr std::uint8_t kArrayFindElement = 34;
constexpr std::uint8_t kStructGet = 38;
constexpr std::uint8_t kArrayFindStruct = 40;
constexpr std::uint8_t kArrayRemove = 45;
constexpr std::uint8_t kArrayGetAllMatchingStructs = 47;

PexValue identifier(std::string name) {
  PexValue value;
  value.type = PexValueType::Identifier;
  value.str = std::move(name);
  return value;
}

PexValue integer(std::int32_t number) {
  PexValue value;
  value.type = PexValueType::Integer;
  value.int_ = number;
  return value;
}

PexValue text(std::string value) {
  PexValue result;
  result.type = PexValueType::String;
  result.str = std::move(value);
  return result;
}

PexValue none() { return PexValue{}; }

PexInstruction step(std::uint8_t opcode, std::vector<PexValue> args) {
  PexInstruction instruction;
  instruction.opCode = opcode;
  instruction.args = std::move(args);
  return instruction;
}

PexFunction function(std::string name, std::vector<PexInstruction> instructions) {
  PexFunction result;
  result.name = std::move(name);
  result.instructions = std::move(instructions);
  return result;
}

PexObject object(std::string name, std::vector<PexState> states) {
  PexObject result;
  result.name = std::move(name);
  result.parentClassName = "ObjectReference";
  result.autoStateName = "";
  result.states = std::move(states);
  return result;
}

PexState state(std::string name, std::vector<PexFunction> functions) {
  PexState result;
  result.name = std::move(name);
  result.functions = std::move(functions);
  return result;
}


PexFunction diamondFunction() {
  return function("Diamond", {
                                  step(kAssign, {identifier("::temp1"), identifier("Count")}),
                                  step(kJmpF, {identifier("::temp1"), integer(3)}),
                                  step(kAssign, {identifier("Result"), integer(1)}),
                                  step(kJmp, {integer(2)}),
                                  step(kAssign, {identifier("Result"), integer(2)}),
                                  step(kReturn, {none()}),
                              });
}

}

TEST(PexAnalysis, CfgSplitsStraightLineAndIfDiamond) {
  const auto cfg = fo4::pex_analysis::build_cfg(diamondFunction());
  ASSERT_EQ(cfg.status, PexAnalysisStatus::Ok);
  ASSERT_EQ(cfg.blocks.size(), 5u);
  EXPECT_EQ(cfg.exitBlock, 4u);
  EXPECT_EQ(cfg.blocks[0].first, 0u);
  EXPECT_EQ(cfg.blocks[0].count, 2u);
  EXPECT_EQ(cfg.blocks[0].successors, (std::vector<std::size_t>{2u, 1u}));
  EXPECT_EQ(cfg.blocks[1].successors, (std::vector<std::size_t>{3u}));
  EXPECT_EQ(cfg.blocks[3].successors, (std::vector<std::size_t>{}));
  EXPECT_TRUE(cfg.loops.empty());
  EXPECT_TRUE(cfg.unreachableBlocks.empty());
  for (std::size_t b = 0; b < cfg.exitBlock; ++b) EXPECT_TRUE(cfg.blocks[b].reachable);
  EXPECT_EQ(cfg.blocks[cfg.exitBlock].first, 6u);
  EXPECT_EQ(cfg.blocks[cfg.exitBlock].count, 0u);
  EXPECT_FALSE(cfg.blocks[cfg.exitBlock].reachable);
}

TEST(PexAnalysis, CfgFindsWhileLoopBackEdge) {
  const auto cfg = fo4::pex_analysis::build_cfg(computedWhileFunction());
  ASSERT_EQ(cfg.status, PexAnalysisStatus::Ok);
  ASSERT_EQ(cfg.loops.size(), 1u);
  EXPECT_EQ(cfg.loops[0].headerInstruction, 1u);
  EXPECT_EQ(cfg.loops[0].backEdgeInstruction, 5u);
  EXPECT_TRUE(cfg.blocks[cfg.loops[0].headerBlock].isLoopHeader);
  EXPECT_EQ(cfg.blocks[cfg.loops[0].headerBlock].predecessors,
            (std::vector<std::size_t>{0u, cfg.loops[0].latchBlock}));
  EXPECT_TRUE(cfg.unreachableBlocks.empty());
}

TEST(PexAnalysis, CfgReportsUnreachableBlockAfterReturn) {
  const auto cfg = fo4::pex_analysis::build_cfg(
      function("Dead", {
                           step(kReturn, {none()}),
                           step(kAssign, {identifier("Count"), integer(1)}),
                           step(kReturn, {none()}),
                       }));
  ASSERT_EQ(cfg.status, PexAnalysisStatus::Ok);
  ASSERT_EQ(cfg.unreachableBlocks.size(), 1u);
  const auto dead = cfg.unreachableBlocks.front();
  EXPECT_EQ(cfg.blocks[dead].first, 1u);
  EXPECT_FALSE(cfg.blocks[dead].reachable);
  EXPECT_TRUE(cfg.blocks[0].reachable);
}

TEST(PexAnalysis, CfgRejectsJumpTargetOutOfRange) {
  const auto forward = fo4::pex_analysis::build_cfg(
      function("Bad", {step(kJmp, {integer(5)}), step(kReturn, {none()})}));
  EXPECT_EQ(forward.status, PexAnalysisStatus::JumpTargetOutOfRange);
  EXPECT_EQ(forward.errorInstruction, 0u);
  EXPECT_EQ(forward.errorTarget, 5);

  const auto backward = fo4::pex_analysis::build_cfg(
      function("Bad", {step(kJmp, {integer(-3)}), step(kReturn, {none()})}));
  EXPECT_EQ(backward.status, PexAnalysisStatus::JumpTargetOutOfRange);
  EXPECT_EQ(backward.errorTarget, -3);
  EXPECT_TRUE(backward.blocks.empty());
}

TEST(PexAnalysis, CfgRejectsJumpWithoutIntegerOperand) {
  const auto malformed = fo4::pex_analysis::build_cfg(
      function("Bad", {step(kJmp, {}), step(kReturn, {none()})}));
  EXPECT_EQ(malformed.status, PexAnalysisStatus::MalformedInstruction);
  EXPECT_EQ(malformed.errorInstruction, 0u);

  const auto conditional = fo4::pex_analysis::build_cfg(function(
      "Bad", {step(kJmpF, {identifier("::temp1")}), step(kReturn, {none()})}));
  EXPECT_EQ(conditional.status, PexAnalysisStatus::MalformedInstruction);
}

TEST(PexAnalysis, DisassemblesIfElseDiamondWithoutLabels) {
  const auto result = fo4::pex_analysis::disassemble_function(diamondFunction());
  ASSERT_EQ(result.status, PexAnalysisStatus::Ok);
  EXPECT_TRUE(result.structured);
  EXPECT_NE(result.text.find("if (::temp1) {"), std::string::npos);
  EXPECT_NE(result.text.find("} else {"), std::string::npos);
  EXPECT_NE(result.text.find("2: assign Result 1"), std::string::npos);
  EXPECT_NE(result.text.find("4: assign Result 2"), std::string::npos);
  EXPECT_EQ(result.text.find("L4:"), std::string::npos);
  EXPECT_EQ(result.text.find("3: jmp 2"), std::string::npos);
}

TEST(PexAnalysis, DisassemblesWhileLoopWithVariableCondition) {
  const auto result = fo4::pex_analysis::disassemble_function(function(
      "Spin", {
                  step(kAssign, {identifier("::temp2"), integer(1)}),
                  step(kJmpF, {identifier("::temp2"), integer(4)}),
                  step(kCallMethod, {identifier("Work"), identifier("self"),
                                     identifier("::nonevar")}),
                  step(kAssign, {identifier("::temp2"), integer(0)}),
                  step(kJmp, {integer(-3)}),
                  step(kReturn, {none()}),
              }));
  ASSERT_EQ(result.status, PexAnalysisStatus::Ok);
  EXPECT_TRUE(result.structured);
  EXPECT_NE(result.text.find("while (::temp2) {"), std::string::npos);
  EXPECT_NE(result.text.find("2: callmethod Work self ::nonevar"), std::string::npos);
  EXPECT_NE(result.text.find("5: return none"), std::string::npos);
  EXPECT_EQ(result.text.find("4: jmp"), std::string::npos);
}

TEST(PexAnalysis, DisassemblyFallsBackToLabelsAndGotoStyle) {
  const auto dead = fo4::pex_analysis::disassemble_function(
      function("Dead", {
                           step(kReturn, {none()}),
                           step(kAssign, {identifier("Count"), integer(1)}),
                           step(kReturn, {none()}),
                       }));
  ASSERT_EQ(dead.status, PexAnalysisStatus::Ok);
  EXPECT_FALSE(dead.structured);
  EXPECT_NE(dead.text.find("; unreachable"), std::string::npos);
  EXPECT_NE(dead.text.find("1: assign Count 1"), std::string::npos);

  const auto branch = fo4::pex_analysis::disassemble_function(function(
      "Goto", {step(kJmp, {integer(1)}), step(kReturn, {none()}), step(kReturn, {none()})}));
  ASSERT_EQ(branch.status, PexAnalysisStatus::Ok);
  EXPECT_FALSE(branch.structured);
  EXPECT_NE(branch.text.find("L1:"), std::string::npos);
}

TEST(PexAnalysis, DisassemblyResolvesStringTableNames) {
  const auto result = fo4::pex_analysis::disassemble_function(function(
      "Loader", {step(kCallStatic, {identifier("game"), identifier("GetFormFromFile"),
                                    identifier("::temp30"), text("Fallout4.esm")}),
                 step(kReturn, {none()})}));
  ASSERT_EQ(result.status, PexAnalysisStatus::Ok);
  EXPECT_NE(result.text.find("callstatic game GetFormFromFile ::temp30 \"Fallout4.esm\""),
            std::string::npos);
}

TEST(PexAnalysis, DisassemblyReportsOutOfRangeJumpAsStatus) {
  const auto result = fo4::pex_analysis::disassemble_function(
      function("Bad", {step(kJmp, {integer(5)}), step(kReturn, {none()})}));
  EXPECT_EQ(result.status, PexAnalysisStatus::JumpTargetOutOfRange);
  EXPECT_FALSE(result.structured);
  EXPECT_NE(result.text.find("jump target out of range"), std::string::npos);
  EXPECT_NE(result.text.find("target 5"), std::string::npos);
}

TEST(PexAnalysis, CallGraphResolvesSelfStaticAndRecursiveCalls) {
  auto caller = function("OnInit", {
                                        step(kCallMethod, {identifier("Helper"),
                                                           identifier("self"),
                                                           identifier("::nonevar")}),
                                        step(kCallStatic, {identifier("BetaScript"),
                                                           identifier("Ping"),
                                                           identifier("::nonevar")}),
                                        step(kReturn, {none()}),
                                    });
  auto helper = function("Helper", {
                                        step(kCallMethod, {identifier("OnInit"),
                                                           identifier("self"),
                                                           identifier("::nonevar")}),
                                        step(kReturn, {none()}),
                                    });
  auto ping = function("Ping", {step(kReturn, {none()})});
  auto idle = function("Idle", {step(kReturn, {none()})});
  ping.isNative = true;

  PexFile alpha;
  alpha.sourceFileName = "AlphaScript.psc";
  alpha.objects.push_back(object("AlphaScript", {state("", {caller, helper, idle})}));
  PexFile beta;
  beta.sourceFileName = "BetaScript.psc";
  beta.objects.push_back(object("BetaScript", {state("", {ping})}));

  const std::vector<const PexFile*> files{&alpha, &beta};
  const auto graph = fo4::pex_analysis::build_call_graph(files);

  ASSERT_EQ(graph.calls.size(), 3u);
  EXPECT_EQ(graph.unresolvedCalls, 0u);
  EXPECT_EQ(graph.nativeCalls, 1u);

  const auto& helperCall = graph.calls[0];
  EXPECT_EQ(helperCall.kind, PexCallKind::Method);
  EXPECT_TRUE(helperCall.selfTarget);
  EXPECT_TRUE(helperCall.resolved);
  EXPECT_EQ(helperCall.target.fileIndex, 0u);
  EXPECT_EQ(helperCall.target.functionName, "Helper");
  EXPECT_EQ(helperCall.instructionIndex, 0u);

  const auto& staticCall = graph.calls[1];
  EXPECT_EQ(staticCall.kind, PexCallKind::Static);
  EXPECT_TRUE(staticCall.resolved);
  EXPECT_EQ(staticCall.target.fileIndex, 1u);
  EXPECT_EQ(staticCall.target.objectName, "BetaScript");
  EXPECT_TRUE(staticCall.nativeTarget);

  const auto& recursive = graph.calls[2];
  EXPECT_TRUE(recursive.resolved);
  EXPECT_EQ(recursive.target.functionName, "OnInit");
  EXPECT_EQ(recursive.caller.functionName, "Helper");

  ASSERT_EQ(graph.roots.size(), 1u);
  EXPECT_EQ(graph.roots[0].functionName, "Idle");
  EXPECT_EQ(graph.roots[0].fileIndex, 0u);
}

TEST(PexAnalysis, CallGraphKeepsUnresolvedAndParentCalls) {
  auto caller = function("OnActivate", {
                                           step(kCallMethod, {identifier("Missing"),
                                                              identifier("::temp1"),
                                                              identifier("::nonevar")}),
                                           step(kCallMethod, {identifier("Setup"),
                                                              identifier("Player"),
                                                              identifier("::nonevar")}),
                                           step(kReturn, {none()}),
                                       });
  PexObject host = object("TerminalScript", {state("", {caller})});
  PexVariable player;
  player.name = "Player";
  player.type = "Actor";
  host.variables.push_back(player);

  PexFile file;
  file.sourceFileName = "TerminalScript.psc";
  file.objects.push_back(host);

  const std::vector<const PexFile*> files{&file};
  const auto graph = fo4::pex_analysis::build_call_graph(files);
  ASSERT_EQ(graph.calls.size(), 2u);
  EXPECT_EQ(graph.calls[0].kind, PexCallKind::Method);
  EXPECT_FALSE(graph.calls[0].resolved);
  EXPECT_EQ(graph.calls[0].objectName, "::temp1");
  EXPECT_EQ(graph.unresolvedCalls, 2u);
  EXPECT_EQ(graph.calls[1].objectName, "Actor");
  EXPECT_FALSE(graph.calls[1].resolved);
}

TEST(PexAnalysis, CallGraphReportsPropertyAndVariableAccesses) {
  PexObject host = object("CounterScript", {state("", {function("OnInit", {
      step(kAssign, {identifier("Count"), integer(5)}),
      step(kPropGet, {identifier("Total"), identifier("self"), identifier("::temp1")}),
      step(kAssign, {identifier("::temp1"), identifier("Count")}),
      step(kReturn, {none()}),
  })})});
  PexVariable count;
  count.name = "Count";
  count.type = "Int";
  host.variables.push_back(count);
  PexProperty total;
  total.name = "Total";
  total.type = "Int";
  host.properties.push_back(total);

  PexFile file;
  file.sourceFileName = "CounterScript.psc";
  file.objects.push_back(host);

  const std::vector<const PexFile*> files{&file};
  const auto graph = fo4::pex_analysis::build_call_graph(files);
  ASSERT_EQ(graph.scripts.size(), 1u);
  const auto& accesses = graph.scripts[0].accesses;
  ASSERT_EQ(accesses.size(), 3u);
  EXPECT_EQ(accesses[0].name, "Count");
  EXPECT_FALSE(accesses[0].isProperty);
  EXPECT_EQ(accesses[0].kind, PexAccessKind::Write);
  EXPECT_EQ(accesses[0].instructionIndex, 0u);
  EXPECT_TRUE(accesses[1].isProperty);
  EXPECT_EQ(accesses[1].name, "Total");
  EXPECT_EQ(accesses[1].kind, PexAccessKind::Read);
  EXPECT_EQ(accesses[2].name, "Count");
  EXPECT_EQ(accesses[2].kind, PexAccessKind::Read);
}

TEST(PexAnalysis, CallGraphMarksArrayAndPropertyResultOperandsAsWrites) {
  PexObject host = object("ListScript", {state("", {function("OnInit", {
      step(kArrayLength, {identifier("Count"), identifier("Items")}),
      step(kArrayGetElement, {identifier("Found"), identifier("Items"), identifier("Count")}),
      step(kArrayFindElement, {identifier("Items"), identifier("Slot"), identifier("Found"),
                               integer(0)}),
      step(kPropGet, {identifier("Total"), identifier("self"), identifier("Count")}),
      step(kPropSet, {identifier("Total"), identifier("Items"), identifier("Count")}),
      step(kArrayRemove, {identifier("Items"), identifier("Count"), identifier("Slot")}),
      step(kStructGet, {identifier("Found"), identifier("Items"), text("Count")}),
      step(kArrayFindStruct, {identifier("Items"), identifier("Slot"), text("Count"),
                              identifier("Found"), integer(0)}),
      step(kArrayGetAllMatchingStructs, {identifier("Items"), identifier("Slot"), text("Count"),
                                         identifier("Found"), identifier("Count")}),
      step(kReturn, {none()}),
  })})});
  for (const char* name : {"Count", "Items", "Found", "Slot"}) {
    PexVariable variable;
    variable.name = name;
    variable.type = "Int";
    host.variables.push_back(variable);
  }
  PexProperty total;
  total.name = "Total";
  total.type = "Int";
  host.properties.push_back(total);

  PexFile file;
  file.sourceFileName = "ListScript.psc";
  file.objects.push_back(host);

  const std::vector<const PexFile*> files{&file};
  const auto graph = fo4::pex_analysis::build_call_graph(files);
  ASSERT_EQ(graph.scripts.size(), 1u);
  const auto& accesses = graph.scripts[0].accesses;
  ASSERT_EQ(accesses.size(), 24u);
  EXPECT_EQ(accesses[0].name, "Count");
  EXPECT_EQ(accesses[0].kind, PexAccessKind::Write);
  EXPECT_EQ(accesses[2].name, "Found");
  EXPECT_EQ(accesses[2].kind, PexAccessKind::Write);
  EXPECT_EQ(accesses[6].name, "Slot");
  EXPECT_EQ(accesses[6].kind, PexAccessKind::Write);
  EXPECT_EQ(accesses[9].name, "Count");
  EXPECT_EQ(accesses[9].kind, PexAccessKind::Write);
  EXPECT_EQ(accesses[9].instructionIndex, 3u);
  EXPECT_EQ(accesses[10].name, "Items");
  EXPECT_EQ(accesses[10].kind, PexAccessKind::Read);
  EXPECT_EQ(accesses[10].instructionIndex, 4u);
  EXPECT_EQ(accesses[11].name, "Count");
  EXPECT_EQ(accesses[11].kind, PexAccessKind::Read);
  EXPECT_EQ(accesses[14].name, "Slot");
  EXPECT_EQ(accesses[14].kind, PexAccessKind::Read);
  EXPECT_EQ(accesses[14].instructionIndex, 5u);
  EXPECT_EQ(accesses[15].name, "Found");
  EXPECT_EQ(accesses[15].kind, PexAccessKind::Write);
  EXPECT_EQ(accesses[15].instructionIndex, 6u);
  EXPECT_EQ(accesses[16].name, "Items");
  EXPECT_EQ(accesses[16].kind, PexAccessKind::Read);
  EXPECT_EQ(accesses[18].name, "Slot");
  EXPECT_EQ(accesses[18].kind, PexAccessKind::Write);
  EXPECT_EQ(accesses[18].instructionIndex, 7u);
  EXPECT_EQ(accesses[19].name, "Found");
  EXPECT_EQ(accesses[19].kind, PexAccessKind::Read);
  EXPECT_EQ(accesses[20].name, "Items");
  EXPECT_EQ(accesses[20].kind, PexAccessKind::Read);
  EXPECT_EQ(accesses[20].instructionIndex, 8u);
  EXPECT_EQ(accesses[21].name, "Slot");
  EXPECT_EQ(accesses[21].kind, PexAccessKind::Write);
  EXPECT_EQ(accesses[22].name, "Found");
  EXPECT_EQ(accesses[22].kind, PexAccessKind::Read);
  EXPECT_EQ(accesses[23].name, "Count");
  EXPECT_EQ(accesses[23].kind, PexAccessKind::Read);
}

TEST(PexAnalysis, CallGraphIgnoresPropertyNamesOnAnotherReceiver) {
  PexObject host = object("MirrorScript", {state("", {function("OnInit", {
      step(kPropGet, {identifier("Total"), identifier("Other"), identifier("::temp1")}),
      step(kPropSet, {identifier("Total"), identifier("Other"), identifier("Count")}),
      step(kPropSet, {identifier("Total"), identifier("self"), identifier("Count")}),
      step(kReturn, {none()}),
  })})});
  for (const char* name : {"Count", "Other"}) {
    PexVariable variable;
    variable.name = name;
    variable.type = "Int";
    host.variables.push_back(variable);
  }
  PexProperty total;
  total.name = "Total";
  total.type = "Int";
  host.properties.push_back(total);

  PexFile file;
  file.sourceFileName = "MirrorScript.psc";
  file.objects.push_back(host);

  const std::vector<const PexFile*> files{&file};
  const auto graph = fo4::pex_analysis::build_call_graph(files);
  ASSERT_EQ(graph.scripts.size(), 1u);
  const auto& accesses = graph.scripts[0].accesses;
  ASSERT_EQ(accesses.size(), 5u);
  EXPECT_EQ(accesses[0].name, "Other");
  EXPECT_EQ(accesses[1].name, "Other");
  EXPECT_EQ(accesses[2].name, "Count");
  EXPECT_EQ(accesses[3].name, "Total");
  EXPECT_EQ(accesses[3].kind, PexAccessKind::Write);
  EXPECT_EQ(accesses[3].instructionIndex, 2u);
  EXPECT_EQ(accesses[4].name, "Count");
}

TEST(PexAnalysis, CallGraphResolvesInheritedMethodsThroughParentClasses) {
  auto setup = function("Setup", {step(kReturn, {none()})});
  setup.isNative = true;
  auto reset = function("Reset", {step(kReturn, {none()})});
  auto onInit = function("OnInit", {
      step(kCallMethod, {identifier("setup"), identifier("self"), identifier("::nonevar")}),
      step(kCallMethod, {identifier("Reset"), identifier("Who"), identifier("::nonevar")}),
      step(kCallParent, {identifier("Reset"), identifier("::nonevar")}),
      step(kCallStatic, {identifier("Leaf"), identifier("Reset"), identifier("::nonevar")}),
      step(kReturn, {none()}),
  });

  PexObject base = object("Base", {state("", {setup, reset})});
  base.parentClassName = "";
  PexObject middle = object("Middle", {});
  middle.parentClassName = "base";
  PexObject leaf = object("Leaf", {state("", {onInit})});
  leaf.parentClassName = "Middle";
  PexVariable who;
  who.name = "Who";
  who.type = "Middle";
  leaf.variables.push_back(who);

  PexFile parents;
  parents.objects.push_back(base);
  parents.objects.push_back(middle);
  PexFile child;
  child.objects.push_back(leaf);

  const std::vector<const PexFile*> files{&parents, &child};
  const auto graph = fo4::pex_analysis::build_call_graph(files);
  ASSERT_EQ(graph.calls.size(), 4u);
  EXPECT_EQ(graph.unresolvedCalls, 1u);
  EXPECT_EQ(graph.nativeCalls, 1u);
  for (std::size_t i = 0; i < 3; ++i) {
    EXPECT_TRUE(graph.calls[i].resolved);
    EXPECT_EQ(graph.calls[i].target.fileIndex, 0u);
    EXPECT_EQ(graph.calls[i].target.objectName, "Base");
  }
  EXPECT_EQ(graph.calls[0].objectName, "Leaf");
  EXPECT_EQ(graph.calls[1].objectName, "Middle");
  EXPECT_FALSE(graph.calls[3].resolved);
  ASSERT_EQ(graph.roots.size(), 1u);
  EXPECT_EQ(graph.roots[0].functionName, "OnInit");

  const auto catalogue = fo4::pex_analysis::build_native_catalogue(files, &graph);
  ASSERT_EQ(catalogue.entries.size(), 1u);
  EXPECT_EQ(catalogue.entries[0].callSites, 1u);
  EXPECT_EQ(catalogue.calledEntries, 1u);
}

TEST(PexAnalysis, CallGraphKeepsStateOverridesOutOfTheRoots) {
  auto poke = function("Poke", {step(kReturn, {none()})});
  auto press = function("Press", {
      step(kCallMethod, {identifier("Poke"), identifier("self"), identifier("::nonevar")}),
      step(kReturn, {none()}),
  });

  PexObject base = object("Base", {state("", {poke}), state("Busy", {poke})});
  base.parentClassName = "";
  PexObject child = object("Child", {state("", {poke, press}), state("Jammed", {poke})});
  child.parentClassName = "Base";

  PexFile file;
  file.objects.push_back(base);
  file.objects.push_back(child);

  const std::vector<const PexFile*> files{&file};
  const auto graph = fo4::pex_analysis::build_call_graph(files);
  ASSERT_EQ(graph.calls.size(), 1u);
  EXPECT_TRUE(graph.calls[0].resolved);
  EXPECT_EQ(graph.calls[0].target.objectName, "Child");
  EXPECT_EQ(graph.calls[0].target.stateName, "");
  ASSERT_EQ(graph.roots.size(), 2u);
  EXPECT_EQ(graph.roots[0].objectName, "Base");
  EXPECT_EQ(graph.roots[0].stateName, "");
  EXPECT_EQ(graph.roots[0].functionName, "Poke");
  EXPECT_EQ(graph.roots[1].functionName, "Press");
}

TEST(PexAnalysis, CallGraphStopsOnAParentCycle) {
  auto caller = function("OnInit", {
      step(kCallMethod, {identifier("Missing"), identifier("self"), identifier("::nonevar")}),
      step(kReturn, {none()}),
  });
  PexObject first = object("First", {state("", {caller})});
  first.parentClassName = "Second";
  PexObject second = object("Second", {});
  second.parentClassName = "First";

  PexFile file;
  file.objects.push_back(first);
  file.objects.push_back(second);

  const std::vector<const PexFile*> files{&file};
  const auto graph = fo4::pex_analysis::build_call_graph(files);
  ASSERT_EQ(graph.calls.size(), 1u);
  EXPECT_FALSE(graph.calls[0].resolved);
  EXPECT_EQ(graph.unresolvedCalls, 1u);
}

TEST(PexAnalysis, CallGraphFollowsTheParentOfTheDeclaringObject) {
  auto poke = function("Poke", {step(kReturn, {none()})});
  auto onInit = function("OnInit", {
      step(kCallMethod, {identifier("Poke"), identifier("Target"), identifier("::nonevar")}),
      step(kReturn, {none()}),
  });

  PexObject bare = object("Twin", {});
  bare.parentClassName = "Wrong";
  PexObject declaring = object("Twin", {state("Busy", {poke})});
  declaring.parentClassName = "Correct";
  PexObject wrong = object("Wrong", {state("", {poke})});
  wrong.parentClassName = "";
  PexObject correct = object("Correct", {state("", {poke})});
  correct.parentClassName = "";
  PexObject caller = object("Caller", {state("", {onInit})});
  caller.parentClassName = "";
  PexVariable target;
  target.name = "Target";
  target.type = "Twin";
  caller.variables.push_back(target);

  PexFile first;
  first.objects.push_back(bare);
  first.objects.push_back(wrong);
  first.objects.push_back(correct);
  first.objects.push_back(caller);
  PexFile second;
  second.objects.push_back(declaring);

  const std::vector<const PexFile*> files{&first, &second};
  const auto graph = fo4::pex_analysis::build_call_graph(files);
  ASSERT_EQ(graph.calls.size(), 1u);
  EXPECT_TRUE(graph.calls[0].resolved);
  EXPECT_EQ(graph.calls[0].target.objectName, "Correct");
}

TEST(PexAnalysis, NativeCatalogueCountsCallsOnALaterDuplicateDeclaration) {
  auto ping = function("Ping", {});
  ping.isNative = true;
  auto run = function("Run", {
      step(kCallMethod, {identifier("Ping"), identifier("self"), identifier("::nonevar")}),
      step(kReturn, {none()}),
  });

  PexObject game = object("Game", {state("Busy", {ping}), state("", {ping, run})});
  game.parentClassName = "";

  PexFile file;
  file.objects.push_back(game);

  const std::vector<const PexFile*> files{&file};
  const auto graph = fo4::pex_analysis::build_call_graph(files);
  const auto catalogue = fo4::pex_analysis::build_native_catalogue(files, &graph);
  ASSERT_EQ(catalogue.entries.size(), 1u);
  EXPECT_EQ(catalogue.entries[0].callSites, 1u);
  EXPECT_EQ(catalogue.calledEntries, 1u);
}

TEST(PexAnalysis, SummaryReportsEventsTransitionsAndProperties) {
  auto onActivate = function("OnActivate", {
                                                step(kCallMethod, {identifier("GoToState"),
                                                                   identifier("self"),
                                                                   identifier("::nonevar"),
                                                                   text("Busy")}),
                                                step(kCallMethod, {identifier("GoToState"),
                                                                   identifier("self"),
                                                                   identifier("::nonevar"),
                                                                   identifier("NextState")}),
                                                step(kPropGet, {identifier("Total"),
                                                                identifier("self"),
                                                                identifier("::temp1")}),
                                                step(kAssign, {identifier("Count"),
                                                               integer(1)}),
                                                step(kReturn, {none()}),
                                            });
  auto onInit = function("OnInit", {step(kReturn, {none()})});

  PexObject host =
      object("StateScript", {state("", {onActivate}), state("Busy", {onInit})});
  PexVariable count;
  count.name = "Count";
  count.type = "Int";
  host.variables.push_back(count);
  PexProperty total;
  total.name = "Total";
  total.type = "Int";
  host.properties.push_back(total);

  PexFile file;
  file.sourceFileName = "StateScript.psc";
  file.objects.push_back(host);

  const std::vector<const PexFile*> files{&file};
  const auto graph = fo4::pex_analysis::build_call_graph(files);
  const auto summary = fo4::pex_analysis::summarize_script(graph, 0, file);

  ASSERT_EQ(summary.objects.size(), 1u);
  const auto& entry = summary.objects[0];
  EXPECT_EQ(entry.name, "StateScript");
  ASSERT_EQ(entry.events.size(), 2u);
  EXPECT_EQ(entry.events[0].function.functionName, "OnActivate");
  EXPECT_EQ(entry.events[0].calls, (std::vector<std::string>{"GoToState"}));
  EXPECT_EQ(entry.events[1].function.stateName, "Busy");

  ASSERT_EQ(entry.transitions.size(), 2u);
  EXPECT_EQ(entry.transitions[0].targetState, "Busy");
  EXPECT_TRUE(entry.transitions[0].literal);
  EXPECT_TRUE(entry.transitions[0].knownState);
  EXPECT_EQ(entry.transitions[1].targetState, "NextState");
  EXPECT_FALSE(entry.transitions[1].literal);
  EXPECT_FALSE(entry.transitions[1].knownState);
  EXPECT_EQ(entry.referencedProperties, (std::vector<std::string>{"Total"}));
  EXPECT_EQ(entry.writtenVariables, (std::vector<std::string>{"Count"}));
}

TEST(PexAnalysis, FragmentResolutionMapsStageToPexFunction) {
  PexFile file;
  file.sourceFileName = "QF_Test.psc";
  file.objects.push_back(object("QF_Test", {state("", {function("Fragment_Stage_0010",
                                                              {step(kReturn, {none()})})})}));

  fo4::QuestVmadFragment hit;
  hit.stage = 10;
  hit.stage_index = 0;
  hit.script = "QF_Test";
  hit.function = "Fragment_Stage_0010";
  fo4::QuestVmadFragment miss;
  miss.stage = 20;
  miss.script = "QF_Test";
  miss.function = "Fragment_Stage_0020";
  fo4::QuestVmadFragment other;
  other.stage = 30;
  other.script = "QF_Absent";
  other.function = "Fragment_Stage_0030";
  const std::vector<fo4::QuestVmadFragment> fragments{hit, miss, other};

  const auto targets = fo4::pex_analysis::resolve_fragments(file, fragments);
  ASSERT_EQ(targets.size(), 3u);
  EXPECT_TRUE(targets[0].scriptFound);
  EXPECT_TRUE(targets[0].functionFound);
  EXPECT_EQ(targets[0].stage, 10u);
  EXPECT_EQ(targets[0].target.objectName, "QF_Test");
  EXPECT_EQ(targets[0].target.functionName, "Fragment_Stage_0010");
  EXPECT_EQ(fo4::pex_analysis::pex_function_at(file, targets[0].target)->name,
            "Fragment_Stage_0010");

  EXPECT_TRUE(targets[1].scriptFound);
  EXPECT_FALSE(targets[1].functionFound);
  EXPECT_EQ(targets[1].target.slot, PexFunctionSlot::State);
  EXPECT_EQ(targets[1].target.objectIndex, fo4::pex_analysis::kNoIndex);

  EXPECT_FALSE(targets[2].scriptFound);
  EXPECT_FALSE(targets[2].functionFound);
  EXPECT_EQ(targets[2].script, "QF_Absent");
}

TEST(PexAnalysis, FunctionRefPointsAtHandlerAndStateFunctions) {
  PexObject host = object("HandlerScript", {state("", {function("OnInit",
                                                               {step(kReturn, {none()})})})});
  PexProperty total;
  total.name = "Total";
  total.type = "Int";
  total.flags = 0x03;
  total.readHandler = function("get_Total", {step(kReturn, {none()})});
  total.writeHandler = function("set_Total", {step(kReturn, {none()})});
  host.properties.push_back(total);

  PexFile file;
  file.objects.push_back(host);

  const std::vector<const PexFile*> files{&file};
  const auto graph = fo4::pex_analysis::build_call_graph(files);
  ASSERT_EQ(graph.scripts[0].functions.size(), 3u);

  const PexFunctionRef& readRef = graph.scripts[0].functions[1];
  EXPECT_EQ(readRef.slot, PexFunctionSlot::PropertyRead);
  EXPECT_EQ(readRef.functionName, "Total");
  ASSERT_NE(fo4::pex_analysis::pex_function_at(file, readRef), nullptr);
  EXPECT_EQ(fo4::pex_analysis::pex_function_at(file, readRef)->name, "get_Total");

  const PexFunctionRef& writeRef = graph.scripts[0].functions[2];
  EXPECT_EQ(writeRef.slot, PexFunctionSlot::PropertyWrite);
  EXPECT_EQ(fo4::pex_analysis::pex_function_at(file, writeRef)->name, "set_Total");
  EXPECT_EQ(fo4::pex_analysis::pex_function_at(file, graph.scripts[0].functions[0])->name,
            "OnInit");
}
