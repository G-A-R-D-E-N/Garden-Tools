#include <gtest/gtest.h>
#include <fo4/abc/abc.hpp>
#include <fo4/abc/decompile.hpp>
#include <fo4/abc/opcodes.hpp>
#include "abc_test_support.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace test_abc_decompile_structure {
namespace {

using fo4::abc::AbcCondRef;
using fo4::abc::AbcCondStep;
using fo4::abc::AbcDecompileIssue;
using fo4::abc::AbcDecompileStatus;
using fo4::abc::AbcException;
using fo4::abc::AbcNodeKind;
using fo4::abc::AbcStructure;
using fo4::test::CodeBuilder;
using fo4::test::decompile_fixture_file;
using fo4::test::make_exception;

struct Recovered {
  AbcDecompileStatus status{AbcDecompileStatus::Ok};
  AbcDecompileIssue issue;
  AbcStructure structure;
  std::string text;
};

Recovered recover(const CodeBuilder& code, const std::vector<AbcException>& exceptions = {}) {
  Recovered result;
  const fo4::abc::AbcFile file = decompile_fixture_file(code.bytes(), exceptions);
  result.status = fo4::abc::recover_structure(file, 0, result.structure, result.issue);
  result.text = fo4::abc::dump_structure(result.structure);
  return result;
}

void expect_step(const AbcCondStep& step, std::uint32_t block, AbcCondRef taken_kind,
                 std::uint32_t taken_step, AbcCondRef fall_kind, std::uint32_t fall_step) {
  EXPECT_EQ(step.block, block);
  EXPECT_EQ(step.taken_kind, taken_kind);
  EXPECT_EQ(step.taken_step, taken_step);
  EXPECT_EQ(step.fall_kind, fall_kind);
  EXPECT_EQ(step.fall_step, fall_step);
}

CodeBuilder& catch_prologue(CodeBuilder& code) {
  return code.op(fo4::test::kOpGetLocal0)
      .op(fo4::test::kOpPushScope)
      .op_u30(fo4::test::kOpNewCatch, 0)
      .op(fo4::test::kOpDup)
      .op_u30(fo4::test::kOpSetLocal, 5)
      .op(fo4::test::kOpDup)
      .op(fo4::test::kOpPushScope)
      .op(fo4::test::kOpSwap)
      .op_u30(fo4::test::kOpSetSlot, 1);
}

CodeBuilder try_catch_code() {
  CodeBuilder code;
  code.op_u30(fo4::test::kOpGetLex, fo4::test::kMultinameExternalInterface)
      .op(fo4::test::kOpPop)
      .branch(fo4::test::kOpJump, "AFTER")
      .label("HANDLER");
  catch_prologue(code)
      .stmt(1)
      .op(fo4::test::kOpPopScope)
      .op(fo4::test::kOpPopScope)
      .label("AFTER")
      .op(fo4::test::kOpReturnVoid);
  return code;
}

}  // namespace

TEST(AbcDecompileStructure, RecoversAnIfWithoutElse) {
  CodeBuilder code;
  code.op(fo4::test::kOpGetLocal1)
      .branch(fo4::test::kOpIfFalse, "END")
      .stmt(1)
      .label("END")
      .op(fo4::test::kOpReturnVoid);
  const Recovered result = recover(code);
  ASSERT_EQ(result.status, AbcDecompileStatus::Ok) << result.issue.message;
  EXPECT_TRUE(result.issue.ok());
  EXPECT_EQ(result.structure.body, 0u);
  EXPECT_EQ(result.text, "if(B0){B1} B2");
}

TEST(AbcDecompileStructure, RecoversAnIfElseWithTheJoinAfterBothArms) {
  CodeBuilder code;
  code.op(fo4::test::kOpGetLocal1)
      .branch(fo4::test::kOpIfFalse, "ELSE")
      .stmt(1)
      .branch(fo4::test::kOpJump, "END")
      .label("ELSE")
      .stmt(2)
      .label("END")
      .op(fo4::test::kOpReturnVoid);
  const Recovered result = recover(code);
  ASSERT_EQ(result.status, AbcDecompileStatus::Ok) << result.issue.message;
  EXPECT_EQ(result.text, "if(B0){B1}else{B2} B3");
}

TEST(AbcDecompileStructure, MergesAnAndChainIntoOneCondition) {
  CodeBuilder code;
  code.op(fo4::test::kOpGetLocal1)
      .branch(fo4::test::kOpIfFalse, "END")
      .op(fo4::test::kOpGetLocal2)
      .branch(fo4::test::kOpIfFalse, "END")
      .stmt(1)
      .label("END")
      .op(fo4::test::kOpReturnVoid);
  const Recovered result = recover(code);
  ASSERT_EQ(result.status, AbcDecompileStatus::Ok) << result.issue.message;
  EXPECT_EQ(result.text, "if(B0+B1){B2} B3");
  ASSERT_EQ(result.structure.root.size(), 2u);
  const auto& cond = result.structure.root[0].cond;
  ASSERT_EQ(cond.size(), 2u);
  expect_step(cond[0], 0, AbcCondRef::False, 0, AbcCondRef::Step, 1);
  expect_step(cond[1], 1, AbcCondRef::False, 0, AbcCondRef::True, 0);
}

TEST(AbcDecompileStructure, MergesAnOrChainWithTheFirstTestJumpingToTheBody) {
  CodeBuilder code;
  code.op(fo4::test::kOpGetLocal1)
      .branch(fo4::test::kOpIfTrue, "BODY")
      .op(fo4::test::kOpGetLocal2)
      .branch(fo4::test::kOpIfFalse, "END")
      .label("BODY")
      .stmt(1)
      .label("END")
      .op(fo4::test::kOpReturnVoid);
  const Recovered result = recover(code);
  ASSERT_EQ(result.status, AbcDecompileStatus::Ok) << result.issue.message;
  EXPECT_EQ(result.text, "if(B0+B1){B2} B3");
  const auto& cond = result.structure.root[0].cond;
  ASSERT_EQ(cond.size(), 2u);
  expect_step(cond[0], 0, AbcCondRef::True, 0, AbcCondRef::Step, 1);
  expect_step(cond[1], 1, AbcCondRef::False, 0, AbcCondRef::True, 0);
}

TEST(AbcDecompileStructure, RecoversAWhileLoopCompiledAsJumpToTest) {
  CodeBuilder code;
  code.branch(fo4::test::kOpJump, "COND")
      .label("LOOP")
      .op(fo4::test::kOpLabel)
      .stmt(1)
      .label("COND")
      .op(fo4::test::kOpGetLocal1)
      .branch(fo4::test::kOpIfTrue, "LOOP")
      .op(fo4::test::kOpReturnVoid);
  const Recovered result = recover(code);
  ASSERT_EQ(result.status, AbcDecompileStatus::Ok) << result.issue.message;
  EXPECT_EQ(result.text, "while(B2){B1} B3");
}

TEST(AbcDecompileStructure, RecoversADoWhileWhoseBodyAndTestShareOneBlock) {
  CodeBuilder code;
  code.label("LOOP")
      .op(fo4::test::kOpLabel)
      .stmt(1)
      .op(fo4::test::kOpGetLocal1)
      .branch(fo4::test::kOpIfTrue, "LOOP")
      .op(fo4::test::kOpReturnVoid);
  const Recovered result = recover(code);
  ASSERT_EQ(result.status, AbcDecompileStatus::Ok) << result.issue.message;
  EXPECT_EQ(result.text, "dowhile(B0){} B1");
}

TEST(AbcDecompileStructure, RecoversADoWhileWithAnInnerIf) {
  CodeBuilder code;
  code.label("LOOP")
      .op(fo4::test::kOpLabel)
      .op(fo4::test::kOpGetLocal2)
      .branch(fo4::test::kOpIfFalse, "SKIP")
      .stmt(1)
      .label("SKIP")
      .op(fo4::test::kOpGetLocal1)
      .branch(fo4::test::kOpIfTrue, "LOOP")
      .op(fo4::test::kOpReturnVoid);
  const Recovered result = recover(code);
  ASSERT_EQ(result.status, AbcDecompileStatus::Ok) << result.issue.message;
  EXPECT_EQ(result.text, "dowhile(B2){if(B0){B1}} B3");
}

TEST(AbcDecompileStructure, RecoversAnInfiniteLoopWithContinueAndBreak) {
  CodeBuilder code;
  code.label("LOOP")
      .op(fo4::test::kOpLabel)
      .op(fo4::test::kOpGetLocal1)
      .branch(fo4::test::kOpIfFalse, "CONT")
      .stmt(1)
      .branch(fo4::test::kOpJump, "OUT")
      .label("CONT")
      .stmt(2)
      .branch(fo4::test::kOpJump, "LOOP")
      .label("OUT")
      .op(fo4::test::kOpReturnVoid);
  const Recovered result = recover(code);
  ASSERT_EQ(result.status, AbcDecompileStatus::Ok) << result.issue.message;
  EXPECT_EQ(result.text, "loop{if(B0){}else{B2 continue} B1 break} B3");
}

TEST(AbcDecompileStructure, TrimsTheTrailingContinueOfAnIfElseInsideAWhile) {
  CodeBuilder code;
  code.branch(fo4::test::kOpJump, "COND")
      .label("LOOP")
      .op(fo4::test::kOpLabel)
      .op(fo4::test::kOpGetLocal2)
      .branch(fo4::test::kOpIfFalse, "ELSE")
      .stmt(1)
      .branch(fo4::test::kOpJump, "COND")
      .label("ELSE")
      .stmt(2)
      .label("COND")
      .op(fo4::test::kOpGetLocal1)
      .branch(fo4::test::kOpIfTrue, "LOOP")
      .op(fo4::test::kOpReturnVoid);
  const Recovered result = recover(code);
  ASSERT_EQ(result.status, AbcDecompileStatus::Ok) << result.issue.message;
  EXPECT_EQ(result.text, "while(B4){if(B1){B2}else{B3}} B5");
}

TEST(AbcDecompileStructure, RecoversASwitchWithBreakingCasesAndADefault) {
  CodeBuilder code;
  code.op(fo4::test::kOpGetLocal1)
      .lookupswitch("DEF", {"C0", "C1"})
      .label("C0")
      .stmt(1)
      .branch(fo4::test::kOpJump, "END")
      .label("C1")
      .stmt(2)
      .branch(fo4::test::kOpJump, "END")
      .label("DEF")
      .stmt(3)
      .label("END")
      .op(fo4::test::kOpReturnVoid);
  const Recovered result = recover(code);
  ASSERT_EQ(result.status, AbcDecompileStatus::Ok) << result.issue.message;
  EXPECT_EQ(result.text, "switch(B0){case[0]{B1 break} case[1]{B2 break} default{B3}} B4");
}

TEST(AbcDecompileStructure, GroupsCaseIndicesThatShareATargetAndTheDefault) {
  CodeBuilder code;
  code.op(fo4::test::kOpGetLocal1)
      .lookupswitch("C1", {"C0", "C1", "C1"})
      .label("C0")
      .stmt(1)
      .branch(fo4::test::kOpJump, "END")
      .label("C1")
      .stmt(2)
      .label("END")
      .op(fo4::test::kOpReturnVoid);
  const Recovered result = recover(code);
  ASSERT_EQ(result.status, AbcDecompileStatus::Ok) << result.issue.message;
  EXPECT_EQ(result.text, "switch(B0){case[0]{B1 break} case[1,2]+default{B2}} B3");

  CodeBuilder shared;
  shared.op(fo4::test::kOpGetLocal1)
      .lookupswitch("DEF", {"C0", "C0"})
      .label("C0")
      .stmt(1)
      .branch(fo4::test::kOpJump, "END")
      .label("DEF")
      .stmt(2)
      .label("END")
      .op(fo4::test::kOpReturnVoid);
  const Recovered second = recover(shared);
  ASSERT_EQ(second.status, AbcDecompileStatus::Ok) << second.issue.message;
  EXPECT_EQ(second.text, "switch(B0){case[0,1]{B1 break} default{B2}} B3");
}

TEST(AbcDecompileStructure, RecoversATryCatchWithTypedHandler) {
  const CodeBuilder code = try_catch_code();
  const std::size_t handler = code.offset_of("HANDLER");
  const Recovered result = recover(code, {make_exception(0, handler, handler)});
  ASSERT_EQ(result.status, AbcDecompileStatus::Ok) << result.issue.message;
  EXPECT_EQ(result.text, "try{B0}catch0{B1} B2");
  ASSERT_EQ(result.structure.root.size(), 2u);
  EXPECT_EQ(result.structure.root[0].kind, AbcNodeKind::Try);
  ASSERT_EQ(result.structure.root[0].catches.size(), 1u);
  EXPECT_EQ(result.structure.root[0].catches[0].exception, 0u);
}

TEST(AbcDecompileStructure, RecoversAShortCircuitAndOrOrAsAValueRegion) {
  CodeBuilder and_code;
  and_code.op(fo4::test::kOpGetLocal1)
      .op(fo4::test::kOpDup)
      .branch(fo4::test::kOpIfFalse, "J")
      .op(fo4::test::kOpPop)
      .op(fo4::test::kOpGetLocal2)
      .label("J")
      .op(fo4::test::kOpPop)
      .op(fo4::test::kOpReturnVoid);
  const Recovered and_result = recover(and_code);
  ASSERT_EQ(and_result.status, AbcDecompileStatus::Ok) << and_result.issue.message;
  EXPECT_EQ(and_result.text, "and(B0){B1/1} B2");
  EXPECT_EQ(and_result.structure.root[0].kind, AbcNodeKind::ShortCircuit);
  EXPECT_TRUE(and_result.structure.root[0].is_and);

  CodeBuilder or_code;
  or_code.op(fo4::test::kOpGetLocal1)
      .op(fo4::test::kOpDup)
      .branch(fo4::test::kOpIfTrue, "J")
      .op(fo4::test::kOpPop)
      .op(fo4::test::kOpGetLocal2)
      .label("J")
      .op(fo4::test::kOpPop)
      .op(fo4::test::kOpReturnVoid);
  const Recovered or_result = recover(or_code);
  ASSERT_EQ(or_result.status, AbcDecompileStatus::Ok) << or_result.issue.message;
  EXPECT_EQ(or_result.text, "or(B0){B1/1} B2");
  EXPECT_FALSE(or_result.structure.root[0].is_and);
}

TEST(AbcDecompileStructure, RecoversATernaryFromTheStackDepthAtTheJoin) {
  CodeBuilder code;
  code.op(fo4::test::kOpGetLocal1)
      .branch(fo4::test::kOpIfFalse, "ELSE")
      .pushbyte(1)
      .branch(fo4::test::kOpJump, "END")
      .label("ELSE")
      .pushbyte(2)
      .label("END")
      .op(fo4::test::kOpPop)
      .op(fo4::test::kOpReturnVoid);
  const Recovered result = recover(code);
  ASSERT_EQ(result.status, AbcDecompileStatus::Ok) << result.issue.message;
  EXPECT_EQ(result.text, "tern(B0){B1}else{B2} B3");
  EXPECT_EQ(result.structure.root[0].kind, AbcNodeKind::Ternary);
}

TEST(AbcDecompileStructure, ProducesTheSameTextOnEveryRun) {
  CodeBuilder code;
  code.branch(fo4::test::kOpJump, "COND")
      .label("LOOP")
      .op(fo4::test::kOpLabel)
      .op(fo4::test::kOpGetLocal2)
      .branch(fo4::test::kOpIfFalse, "ELSE")
      .stmt(1)
      .branch(fo4::test::kOpJump, "COND")
      .label("ELSE")
      .stmt(2)
      .label("COND")
      .op(fo4::test::kOpGetLocal1)
      .branch(fo4::test::kOpIfTrue, "LOOP")
      .op(fo4::test::kOpReturnVoid);
  const fo4::abc::AbcFile file = decompile_fixture_file(code.bytes());
  AbcStructure first;
  AbcStructure second;
  AbcDecompileIssue issue;
  ASSERT_EQ(fo4::abc::recover_structure(file, 0, first, issue), AbcDecompileStatus::Ok);
  ASSERT_EQ(fo4::abc::recover_structure(file, 0, second, issue), AbcDecompileStatus::Ok);
  EXPECT_EQ(fo4::abc::dump_structure(first), fo4::abc::dump_structure(second));
  EXPECT_FALSE(fo4::abc::dump_structure(first).empty());
}

TEST(AbcDecompileStructure, RefusesALoopWithTwoEntries) {
  CodeBuilder code;
  code.op(fo4::test::kOpGetLocal1)
      .branch(fo4::test::kOpIfTrue, "LB")
      .label("LA")
      .stmt(1)
      .branch(fo4::test::kOpJump, "LB")
      .label("LB")
      .stmt(2)
      .op(fo4::test::kOpGetLocal2)
      .branch(fo4::test::kOpIfTrue, "LA")
      .op(fo4::test::kOpReturnVoid);
  const Recovered result = recover(code);
  EXPECT_EQ(result.status, AbcDecompileStatus::IrreducibleFlow);
  EXPECT_EQ(result.issue.status, AbcDecompileStatus::IrreducibleFlow);
  EXPECT_NE(result.issue.message.find("irreducible"), std::string::npos);
  EXPECT_TRUE(result.structure.root.empty());
}

TEST(AbcDecompileStructure, RefusesALoopWithSeveralExits) {
  CodeBuilder code;
  code.label("LOOP")
      .op(fo4::test::kOpLabel)
      .op(fo4::test::kOpGetLocal1)
      .branch(fo4::test::kOpIfTrue, "OUT1")
      .op(fo4::test::kOpGetLocal2)
      .branch(fo4::test::kOpIfTrue, "OUT2")
      .branch(fo4::test::kOpJump, "LOOP")
      .label("OUT1")
      .stmt(1)
      .label("OUT2")
      .op(fo4::test::kOpReturnVoid);
  const Recovered result = recover(code);
  EXPECT_EQ(result.status, AbcDecompileStatus::UnstructuredFlow);
  EXPECT_EQ(result.issue.offset, 0u);
  EXPECT_NE(result.issue.message.find("several exits"), std::string::npos);
  EXPECT_TRUE(result.structure.root.empty());
}

TEST(AbcDecompileStructure, RefusesAFinallyOrCatchAllHandler) {
  const CodeBuilder code = try_catch_code();
  const std::size_t handler = code.offset_of("HANDLER");
  const Recovered result = recover(code, {make_exception(0, handler, handler, 0)});
  EXPECT_EQ(result.status, AbcDecompileStatus::UnsupportedTry);
  EXPECT_EQ(result.issue.offset, 0u);
  EXPECT_NE(result.issue.message.find("finally or catch-all"), std::string::npos);
}

TEST(AbcDecompileStructure, RefusesAHandlerWithoutTheCatchPrologue) {
  CodeBuilder code;
  code.op_u30(fo4::test::kOpGetLex, fo4::test::kMultinameExternalInterface)
      .op(fo4::test::kOpPop)
      .branch(fo4::test::kOpJump, "AFTER")
      .label("HANDLER")
      .op(fo4::test::kOpPop)
      .label("AFTER")
      .op(fo4::test::kOpReturnVoid);
  const std::size_t handler = code.offset_of("HANDLER");
  const Recovered result = recover(code, {make_exception(0, handler, handler)});
  EXPECT_EQ(result.status, AbcDecompileStatus::UnsupportedTry);
  EXPECT_EQ(result.issue.offset, handler);
  EXPECT_NE(result.issue.message.find("catch prologue"), std::string::npos);
}

TEST(AbcDecompileStructure, RefusesTryRangesThatOverlapWithoutNesting) {
  CodeBuilder code;
  code.op_u30(fo4::test::kOpGetLex, fo4::test::kMultinameExternalInterface)
      .op(fo4::test::kOpPop)
      .label("P3")
      .op_u30(fo4::test::kOpGetLex, fo4::test::kMultinameExternalInterface)
      .op(fo4::test::kOpPop)
      .label("P6")
      .op_u30(fo4::test::kOpGetLex, fo4::test::kMultinameExternalInterface)
      .op(fo4::test::kOpPop)
      .label("P9")
      .branch(fo4::test::kOpJump, "AFTER")
      .label("HANDLER")
      .op(fo4::test::kOpPop)
      .label("AFTER")
      .op(fo4::test::kOpReturnVoid);
  const std::size_t handler = code.offset_of("HANDLER");
  const Recovered result =
      recover(code, {make_exception(0, code.offset_of("P6"), handler),
                     make_exception(code.offset_of("P3"), code.offset_of("P9"), handler)});
  EXPECT_EQ(result.status, AbcDecompileStatus::UnsupportedTry);
  EXPECT_EQ(result.issue.offset, code.offset_of("P3"));
  EXPECT_NE(result.issue.message.find("overlap"), std::string::npos);
}

TEST(AbcDecompileStructure, RefusesAStatementBranchInsideAValueArm) {
  CodeBuilder code;
  code.op(fo4::test::kOpGetLocal1)
      .branch(fo4::test::kOpIfFalse, "ELSE")
      .op(fo4::test::kOpGetLocal2)
      .branch(fo4::test::kOpIfFalse, "SKIP")
      .stmt(3)
      .label("SKIP")
      .pushbyte(1)
      .branch(fo4::test::kOpJump, "END")
      .label("ELSE")
      .pushbyte(2)
      .label("END")
      .op(fo4::test::kOpPop)
      .op(fo4::test::kOpReturnVoid);
  const Recovered result = recover(code);
  EXPECT_EQ(result.status, AbcDecompileStatus::UnsupportedValueRegion);
  EXPECT_EQ(result.issue.offset, 5u);
  EXPECT_NE(result.issue.message.find("statement-level branch"), std::string::npos);
}

TEST(AbcDecompileStructure, RefusesAMissingBody) {
  CodeBuilder code;
  code.op(fo4::test::kOpReturnVoid);
  const fo4::abc::AbcFile file = decompile_fixture_file(code.bytes());
  AbcStructure structure;
  AbcDecompileIssue issue;
  EXPECT_EQ(fo4::abc::recover_structure(file, 99, structure, issue), AbcDecompileStatus::BodyNotFound);
  EXPECT_EQ(issue.status, AbcDecompileStatus::BodyNotFound);
}

TEST(AbcDecompileStructure, RefusesABodyThatFailsFlowVerification) {
  CodeBuilder code;
  code.op(fo4::test::kOpPop).op(fo4::test::kOpReturnVoid);
  const Recovered result = recover(code);
  EXPECT_EQ(result.status, AbcDecompileStatus::FlowRefused);
  EXPECT_NE(result.issue.message.find("stack underflow"), std::string::npos);
  EXPECT_EQ(result.issue.body, 0u);
}
} // namespace test_abc_decompile_structure

namespace test_abc_flow {
namespace {

using fo4::abc::AbcControlFlowGraph;
using fo4::abc::AbcEdgeKind;
using fo4::abc::AbcFlowIssue;
using fo4::abc::AbcFlowStatus;
using fo4::abc::AbcInstruction;
using fo4::abc::AbcOperandRole;
using fo4::abc::AbcStatus;

struct Built {
  AbcStatus decode{AbcStatus::Ok};
  AbcFlowStatus status{AbcFlowStatus::Ok};
  AbcFlowIssue issue;
  AbcControlFlowGraph graph;
  std::vector<AbcInstruction> instructions;
};

Built build(const std::vector<std::uint8_t>& code,
            const std::vector<std::uint32_t>& entries = {}) {
  Built built;
  built.decode = fo4::abc::decode_code(code, built.instructions);
  if (built.decode != AbcStatus::Ok) {
    built.status = AbcFlowStatus::DecodeFailed;
    return built;
  }
  built.status = fo4::abc::build_control_flow(built.instructions, entries, built.graph,
                                              built.issue);
  return built;
}

bool has_edge(const AbcControlFlowGraph& graph, std::size_t block, std::uint32_t target,
              AbcEdgeKind kind) {
  for (const auto& edge : graph.blocks[block].successors) {
    if (edge.target == target && edge.kind == kind) {
      return true;
    }
  }
  return false;
}

struct OperandCase {
  const char* name;
  AbcOperandRole role;
  std::vector<std::uint8_t> bytes;
};

}  // namespace

TEST(AbcFlow, SplitsAConditionalBranchIntoThreeBlocks) {
  const auto built = build({0x26, 0x12, 0x02, 0x00, 0x00, 0x24, 0x01, 0x47});
  ASSERT_EQ(built.decode, AbcStatus::Ok) << fo4::abc::status_name(built.decode);
  ASSERT_EQ(built.status, AbcFlowStatus::Ok) << built.issue.message;
  EXPECT_EQ(built.graph.code_len, 8u);
  ASSERT_EQ(built.graph.blocks.size(), 3u);
  EXPECT_EQ(built.graph.blocks[0].start_offset, 0u);
  EXPECT_EQ(built.graph.blocks[0].end_offset, 5u);
  EXPECT_TRUE(has_edge(built.graph, 0, 7, AbcEdgeKind::Branch)) << built.issue.message;
  EXPECT_TRUE(has_edge(built.graph, 0, 5, AbcEdgeKind::Fallthrough));
  for (const auto& block : built.graph.blocks) {
    EXPECT_TRUE(block.reachable) << "block " << block.index;
  }
  EXPECT_EQ(built.graph.unreachable_block_count(), 0u);
}

TEST(AbcFlow, MarksCodeAfterAReturnAsUnreachable) {
  const auto built = build({0x47, 0x24, 0x01, 0x47});
  ASSERT_EQ(built.status, AbcFlowStatus::Ok) << built.issue.message;
  ASSERT_EQ(built.graph.blocks.size(), 2u);
  EXPECT_TRUE(built.graph.blocks[0].reachable);
  EXPECT_FALSE(built.graph.blocks[1].reachable);
  EXPECT_EQ(built.graph.unreachable_block_count(), 1u);
}

TEST(AbcFlow, KeepsASelfJumpTerminating) {
  const auto built = build({0x10, 0xFC, 0xFF, 0xFF});
  ASSERT_EQ(built.status, AbcFlowStatus::Ok) << built.issue.message;
  ASSERT_EQ(built.graph.blocks.size(), 1u);
  ASSERT_EQ(built.graph.blocks[0].successors.size(), 1u);
  EXPECT_EQ(built.graph.blocks[0].successors[0].target, 0u);
  EXPECT_EQ(built.graph.blocks[0].successors[0].block, 0u);
  EXPECT_EQ(built.graph.blocks[0].successors[0].kind, AbcEdgeKind::Branch);
}

TEST(AbcFlow, RejectsABranchIntoTheMiddleOfAnInstruction) {
  const auto built = build({0x10, 0xFD, 0xFF, 0xFF, 0x47});
  EXPECT_EQ(built.status, AbcFlowStatus::TargetInsideInstruction);
  EXPECT_EQ(built.issue.offset, 0u);
  EXPECT_NE(built.issue.message.find("inside an instruction"), std::string::npos)
      << built.issue.message;
}

TEST(AbcFlow, RejectsAJumpPastTheLastInstruction) {
  const auto built = build({0x10, 0x01, 0x00, 0x00, 0x47});
  ASSERT_EQ(built.decode, AbcStatus::Ok) << "the decoder accepts a jump to the end of the body";
  EXPECT_EQ(built.status, AbcFlowStatus::TargetOutsideCode);
  EXPECT_EQ(built.issue.offset, 0u);
}

TEST(AbcFlow, ResolvesLookupSwitchTargetsFromTheOpcodeAddress) {
  const auto built = build({0x1B, 0x00, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x47});
  ASSERT_EQ(built.status, AbcFlowStatus::Ok) << built.issue.message;
  ASSERT_EQ(built.graph.blocks.size(), 2u);
  EXPECT_TRUE(has_edge(built.graph, 0, 0, AbcEdgeKind::Switch));
  EXPECT_TRUE(has_edge(built.graph, 0, 8, AbcEdgeKind::Switch));
  EXPECT_FALSE(has_edge(built.graph, 0, 8, AbcEdgeKind::Fallthrough));
}

TEST(AbcFlow, MarksAnExceptionEntryItsOwnBlock) {
  const auto built = build({0x47, 0x29, 0x47}, {1});
  ASSERT_EQ(built.status, AbcFlowStatus::Ok) << built.issue.message;
  ASSERT_EQ(built.graph.blocks.size(), 2u);
  EXPECT_EQ(built.graph.blocks[1].start_offset, 1u);
  EXPECT_TRUE(built.graph.blocks[1].reachable);
  EXPECT_EQ(built.graph.block_index_at(1), 1u);
  EXPECT_EQ(built.graph.block_index_at(2), fo4::abc::kNoFlowIndex);
}

TEST(AbcFlow, RejectsAnEntryThatIsNotAnInstructionStart) {
  const auto built = build({0x24, 0x01, 0x47}, {1});
  EXPECT_EQ(built.status, AbcFlowStatus::TargetOutsideCode);
  EXPECT_EQ(built.issue.offset, 1u);
}

TEST(AbcFlow, RejectsALayoutThatIsNotContiguous) {
  std::vector<AbcInstruction> code(2);
  code[0].offset = 0;
  code[0].opcode = 0x02;
  code[0].mnemonic = "nop";
  code[0].length = 1;
  code[1].offset = 4;
  code[1].opcode = 0x47;
  code[1].mnemonic = "returnvoid";
  code[1].length = 1;
  AbcControlFlowGraph graph;
  AbcFlowIssue issue;
  EXPECT_EQ(fo4::abc::build_control_flow(code, {}, graph, issue), AbcFlowStatus::InstructionLayout);
  EXPECT_EQ(issue.offset, 4u);
}

/* Invariant: every operand kind decodes to one instruction and re-encodes to the same bytes. */
TEST(AbcFlow, DecodesAndReencodesOneFixturePerOperandKind) {
  const std::vector<OperandCase> cases{
      {"none", AbcOperandRole::None, {0x02}},
      {"multiname", AbcOperandRole::Multiname, {0x60, 0x01}},
      {"string", AbcOperandRole::String, {0x2C, 0x01}},
      {"namespace", AbcOperandRole::Namespace, {0x31, 0x01}},
      {"method", AbcOperandRole::Method, {0x40, 0x01}},
      {"class", AbcOperandRole::Class, {0x58, 0x01}},
      {"int", AbcOperandRole::Int, {0x2D, 0x01}},
      {"uint", AbcOperandRole::UInt, {0x2E, 0x01}},
      {"double", AbcOperandRole::Double, {0x2F, 0x01}},
      {"count", AbcOperandRole::Count, {0x53, 0x01}},
      {"immediate", AbcOperandRole::Immediate, {0x24, 0x01}},
      {"offset", AbcOperandRole::Offset, {0x10, 0x00, 0x00, 0x00}},
      {"switch", AbcOperandRole::Switch,
       {0x1B, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
  };
  for (const OperandCase& one : cases) {
    std::vector<AbcInstruction> instructions;
    ASSERT_EQ(fo4::abc::decode_code(one.bytes, instructions),
              AbcStatus::Ok) << one.name;
    ASSERT_EQ(instructions.size(), 1u) << one.name;
    if (one.role == AbcOperandRole::None) {
      EXPECT_TRUE(instructions[0].operands.empty()) << one.name;
    } else {
      ASSERT_FALSE(instructions[0].operands.empty()) << one.name;
      EXPECT_EQ(instructions[0].operands[0].role, one.role) << one.name;
    }
    std::vector<std::uint8_t> reencoded;
    ASSERT_EQ(fo4::abc::encode_code(instructions, reencoded),
              AbcStatus::Ok) << one.name;
    EXPECT_EQ(reencoded, one.bytes) << one.name;
  }
}

TEST(AbcFlow, EncodesABranchFromItsAbsoluteTarget) {
  std::vector<AbcInstruction> code(2);
  code[0].offset = 0;
  code[0].opcode = 0x10;
  code[0].mnemonic = "jump";
  code[0].length = 4;
  fo4::abc::AbcDecodedOperand offset;
  offset.role = AbcOperandRole::Offset;
  offset.target = 8;
  code[0].operands.push_back(offset);
  code[1].offset = 4;
  code[1].opcode = 0x47;
  code[1].mnemonic = "returnvoid";
  code[1].length = 1;
  std::vector<std::uint8_t> bytes;
  ASSERT_EQ(fo4::abc::encode_code(code, bytes), AbcStatus::Ok);
  const std::vector<std::uint8_t> expected{0x10, 0x04, 0x00, 0x00, 0x47};
  EXPECT_EQ(bytes, expected);
}

TEST(AbcFlow, RejectsAnInstructionWithAMissingOperand) {
  std::vector<AbcInstruction> code(1);
  code[0].offset = 0;
  code[0].opcode = 0x2C;
  code[0].mnemonic = "pushstring";
  code[0].length = 1;
  std::vector<std::uint8_t> bytes;
  EXPECT_EQ(fo4::abc::encode_code(code, bytes), AbcStatus::InconsistentModel);
}
} // namespace test_abc_flow
