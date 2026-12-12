#include "abc_test_support.hpp"
#include "fo4/abc/abc.hpp"
#include "fo4/abc/abc_asm.hpp"
#include "fo4/abc/abc_text.hpp"
#include "fo4/abc/flow.hpp"
#include "fo4/abc/opcodes.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using fo4::abc::AbcFile;
using fo4::abc::AbcStatus;

namespace {

AbcFile parse_or_fail(const std::vector<std::uint8_t>& bytes) {
  AbcFile file;
  EXPECT_EQ(AbcFile::parse(bytes, file), AbcStatus::Ok);
  return file;
}

bool branch_free_text(const fo4::abc::AbcInstruction& instruction, std::string& out) {
  out = instruction.mnemonic;
  for (const fo4::abc::AbcDecodedOperand& operand : instruction.operands) {
    switch (operand.role) {
      case fo4::abc::AbcOperandRole::Offset:
      case fo4::abc::AbcOperandRole::Switch:
        return false;
      case fo4::abc::AbcOperandRole::None:
        break;
      case fo4::abc::AbcOperandRole::Count:
        out += " " + std::to_string(operand.value);
        break;
      case fo4::abc::AbcOperandRole::Immediate:
        out += " " + std::to_string(operand.immediate);
        break;
      default:
        out += " @" + std::to_string(operand.value);
        break;
    }
  }
  return true;
}

void rewrite_header_field(std::string& text, const std::string& header, const std::string& keyword,
                          const std::string& value) {
  const std::size_t header_at = text.find(header);
  ASSERT_NE(header_at, std::string::npos) << header;
  const std::size_t start = text.find(" " + keyword + " ", header_at);
  ASSERT_NE(start, std::string::npos) << keyword;
  const std::size_t end = text.find(' ', start + keyword.size() + 2);
  text.replace(start, end - start, value.empty() ? std::string{} : " " + keyword + " " + value);
}

}  // namespace

TEST(AbcAsm, DumpAssembleSerializeRoundTripsTheSyntheticFixtureByteForByte) {
  const std::vector<std::uint8_t> bytes = fo4::test::build_abc();
  const AbcFile parsed = parse_or_fail(bytes);
  const std::string text = fo4::abc::render_abc_text(parsed);

  AbcFile assembled;
  fo4::abc::AbcTextError error;
  ASSERT_EQ(fo4::abc::assemble_abc_text(text, assembled, &error), AbcStatus::Ok)
      << error.message << " at line " << error.line;

  std::vector<std::uint8_t> serialized;
  ASSERT_EQ(assembled.serialize(serialized), AbcStatus::Ok);
  EXPECT_EQ(serialized, bytes);
}

TEST(AbcAsm, AssembledModelRendersTheSameTextAgain) {
  const AbcFile parsed = parse_or_fail(fo4::test::build_abc());
  const std::string text = fo4::abc::render_abc_text(parsed);
  AbcFile assembled;
  ASSERT_EQ(fo4::abc::assemble_abc_text(text, assembled), AbcStatus::Ok);
  EXPECT_EQ(fo4::abc::render_abc_text(assembled), text);
}

TEST(AbcAsm, EditedPoolValueSurvivesAssembleAndSerialize) {
  AbcFile file = parse_or_fail(fo4::test::build_abc());
  ASSERT_FALSE(file.pool.strings.empty());
  file.pool.strings[1] = "RadicleAssembled";
  const std::string text = fo4::abc::render_abc_text(file);

  AbcFile assembled;
  ASSERT_EQ(fo4::abc::assemble_abc_text(text, assembled), AbcStatus::Ok);
  std::vector<std::uint8_t> serialized;
  ASSERT_EQ(assembled.serialize(serialized), AbcStatus::Ok);
  const AbcFile reread = parse_or_fail(serialized);
  ASSERT_GT(reread.pool.strings.size(), 1u);
  EXPECT_EQ(reread.pool.strings[1], "RadicleAssembled");
}

TEST(AbcAsm, RejectsTextWithoutAVersionLine) {
  const AbcFile parsed = parse_or_fail(fo4::test::build_abc());
  std::string text = fo4::abc::render_abc_text(parsed);
  const std::size_t version = text.find("abc ");
  ASSERT_NE(version, std::string::npos);
  text.replace(version, text.find('\n', version) - version, "abc");
  AbcFile assembled;
  fo4::abc::AbcTextError error;
  EXPECT_EQ(fo4::abc::assemble_abc_text(text, assembled, &error), AbcStatus::InconsistentModel);
  EXPECT_FALSE(error.message.empty());
}

TEST(AbcAsm, RejectsAnUnknownOpcode) {
  AbcFile file = parse_or_fail(fo4::test::build_abc());
  ASSERT_FALSE(file.bodies.empty());
  ASSERT_FALSE(file.bodies[0].code.empty());
  const fo4::abc::AbcOpcodeInfo* info = fo4::abc::opcode_info(file.bodies[0].code[0]);
  ASSERT_NE(info, nullptr);
  const std::string mnemonic = info->mnemonic;
  std::string text = fo4::abc::render_abc_text(file);
  const std::size_t position = text.find(" " + mnemonic);
  ASSERT_NE(position, std::string::npos);
  text.replace(position, mnemonic.size() + 1, " notanopcode");
  AbcFile assembled;
  fo4::abc::AbcTextError error;
  EXPECT_EQ(fo4::abc::assemble_abc_text(text, assembled, &error), AbcStatus::InconsistentModel);
  EXPECT_FALSE(error.message.empty());
}

TEST(AbcAsm, AssemblesOneInstructionToItsOpcodeAndOperandBytes) {
  std::vector<std::uint8_t> bytes;
  ASSERT_EQ(fo4::abc::assemble_instruction_text("pushbyte -3", bytes), AbcStatus::Ok);
  EXPECT_EQ(bytes, (std::vector<std::uint8_t>{0x24, 0xFD}));
  ASSERT_EQ(fo4::abc::assemble_instruction_text("getlocal 1", bytes), AbcStatus::Ok);
  EXPECT_EQ(bytes, (std::vector<std::uint8_t>{0x62, 0x01}));
  ASSERT_EQ(fo4::abc::assemble_instruction_text("returnvoid", bytes), AbcStatus::Ok);
  EXPECT_EQ(bytes, (std::vector<std::uint8_t>{0x47}));
}

TEST(AbcAsm, EveryBranchFreeFixtureInstructionRoundTripsThroughTheDecoder) {
  const AbcFile file = parse_or_fail(fo4::test::build_abc());
  std::size_t checked = 0;
  for (const fo4::abc::AbcMethodBody& body : file.bodies) {
    std::vector<fo4::abc::AbcInstruction> instructions;
    ASSERT_EQ(fo4::abc::decode_code(body.code, instructions, body.exceptions), AbcStatus::Ok);
    for (const fo4::abc::AbcInstruction& instruction : instructions) {
      std::string text;
      if (!branch_free_text(instruction, text)) {
        continue;
      }
      std::vector<std::uint8_t> bytes;
      ASSERT_EQ(fo4::abc::assemble_instruction_text(text, bytes), AbcStatus::Ok) << text;
      std::vector<fo4::abc::AbcInstruction> reread;
      ASSERT_EQ(fo4::abc::decode_code(bytes, reread), AbcStatus::Ok) << text;
      ASSERT_EQ(reread.size(), 1u) << text;
      std::string reread_text;
      ASSERT_TRUE(branch_free_text(reread[0], reread_text)) << text;
      EXPECT_EQ(reread_text, text);
      ++checked;
    }
  }
  EXPECT_GT(checked, 0u);
}

TEST(AbcAsm, RefusesInstructionTextThatIsNotOneBranchFreeInstruction) {
  const char* const refused[] = {"", "notanopcode", "getlocal", "returnvoid 1", "jump -> L0",
                                 "pushbyte 300"};
  for (const char* text : refused) {
    std::vector<std::uint8_t> bytes{0x01};
    fo4::abc::AbcTextError error;
    EXPECT_EQ(fo4::abc::assemble_instruction_text(text, bytes, &error),
              AbcStatus::InconsistentModel)
        << text;
    EXPECT_FALSE(error.message.empty()) << text;
    EXPECT_EQ(error.line, 1u) << text;
    EXPECT_TRUE(bytes.empty()) << text;
  }
}

TEST(AbcAsm, DeadBranchTargetsRenderAsAbsoluteOffsetsAndRoundTripByteForByte) {
  // Invariant: a dead target past the end or mid-instruction prints =offset, never a label.
  struct DeadCode {
    std::vector<std::uint8_t> code;
    std::vector<std::string> references;
    std::vector<fo4::abc::AbcException> exceptions;
  };
  const DeadCode mixed{
      {0x47, 0x10, 0xE8, 0x03, 0x00, 0x1B, 0xE3, 0x03, 0x00, 0x00, 0xFE, 0xFF, 0xFF},
      {"-> =1005", "switch =1000 =3", "exception =2 "},
      {{2, 13, 0, fo4::test::kMultinameTest, fo4::test::kMultinameHelper}}};
  const std::vector<DeadCode> cases{
      {{0x47, 0x10, 0xE8, 0x03, 0x00}, {"-> =1005"}, {}},
      {{0x47, 0x10, 0xFE, 0xFF, 0xFF}, {"-> =3"}, {}},
      mixed,
  };
  for (const DeadCode& dead : cases) {
    AbcFile file = parse_or_fail(fo4::test::build_abc());
    ASSERT_FALSE(file.bodies.empty());
    file.bodies[0].code = dead.code;
    file.bodies[0].exceptions = dead.exceptions;
    std::vector<std::uint8_t> expected;
    ASSERT_EQ(file.serialize(expected), AbcStatus::Ok);

    const std::string text = fo4::abc::render_abc_text(file);
    for (const std::string& reference : dead.references) {
      EXPECT_NE(text.find(reference), std::string::npos) << reference << "\n" << text;
    }
    AbcFile assembled;
    fo4::abc::AbcTextError error;
    ASSERT_EQ(fo4::abc::assemble_abc_text(text, assembled, &error), AbcStatus::Ok)
        << error.message << " at line " << error.line;
    ASSERT_FALSE(assembled.bodies.empty());
    EXPECT_EQ(assembled.bodies[0].code, dead.code);
    std::vector<std::uint8_t> serialized;
    ASSERT_EQ(assembled.serialize(serialized), AbcStatus::Ok);
    EXPECT_EQ(serialized, expected);
  }

  AbcFile base = parse_or_fail(fo4::test::build_abc());
  base.bodies[0].code = mixed.code;
  base.bodies[0].exceptions = mixed.exceptions;
  const std::string text = fo4::abc::render_abc_text(base);
  AbcFile assembled_base;
  ASSERT_EQ(fo4::abc::assemble_abc_text(text, assembled_base), AbcStatus::Ok) << text;
  const std::pair<std::string, std::string> malformed[] = {
      {"-> =1005", "-> ="},
      {"-> =1005", "-> =abc"},
      {"-> =1005", "-> =1x"},
      {"-> =1005", "-> =2147483648"},
      {"-> =1005", "-> =9000000"},
      {"switch =1000", "switch =9000000"},
      {"exception =2 ", "exception =-5 "},
  };
  for (const auto& [before, after] : malformed) {
    std::string broken = text;
    const std::size_t at = broken.find(before);
    ASSERT_NE(at, std::string::npos) << before;
    broken.replace(at, before.size(), after);
    AbcFile assembled;
    fo4::abc::AbcTextError error;
    EXPECT_EQ(fo4::abc::assemble_abc_text(broken, assembled, &error),
              AbcStatus::InconsistentModel)
        << after;
    EXPECT_FALSE(error.message.empty()) << after;
  }
}

TEST(AbcAsm, ComputesAnOmittedMaxStackFromTheVerifierAndKeepsTheExplicitLocalCount) {
  std::string text = fo4::abc::render_abc_text(parse_or_fail(fo4::test::build_abc()));
  rewrite_header_field(text, "body 0 method ", "maxstack", "");
  AbcFile assembled;
  fo4::abc::AbcTextError error;
  ASSERT_EQ(fo4::abc::assemble_abc_text(text, assembled, &error), AbcStatus::Ok)
      << error.message << " at line " << error.line;
  ASSERT_FALSE(assembled.bodies.empty());
  EXPECT_EQ(assembled.bodies[0].max_stack, 2u);
  EXPECT_EQ(assembled.bodies[0].local_count, 1u);
  fo4::abc::AbcMethodFlow flow;
  fo4::abc::AbcFlowIssue issue;
  EXPECT_EQ(fo4::abc::verify_method_flow(assembled, 0, flow, issue), fo4::abc::AbcFlowStatus::Ok)
      << issue.message;
  EXPECT_TRUE(flow.verified);
}

TEST(AbcAsm, ComputesAnOmittedLocalCountFromTheParameterCountAndMaxStackFromTheCode) {
  std::string text = fo4::abc::render_abc_text(parse_or_fail(fo4::test::build_abc()));
  rewrite_header_field(text, "body 1 method ", "maxstack", "");
  rewrite_header_field(text, "body 1 method ", "local_count", "");
  AbcFile assembled;
  fo4::abc::AbcTextError error;
  ASSERT_EQ(fo4::abc::assemble_abc_text(text, assembled, &error), AbcStatus::Ok)
      << error.message << " at line " << error.line;
  ASSERT_GT(assembled.bodies.size(), 1u);
  EXPECT_EQ(assembled.bodies[1].local_count, 2u);
  EXPECT_EQ(assembled.bodies[1].max_stack, 3u);
  fo4::abc::AbcMethodFlow flow;
  fo4::abc::AbcFlowIssue issue;
  EXPECT_EQ(fo4::abc::verify_method_flow(assembled, 1, flow, issue), fo4::abc::AbcFlowStatus::Ok)
      << issue.message;
  EXPECT_TRUE(flow.verified);
}

TEST(AbcAsm, KeepsAnExplicitMaxStackWhenOnlyLocalCountIsOmitted) {
  std::string text = fo4::abc::render_abc_text(parse_or_fail(fo4::test::build_abc()));
  rewrite_header_field(text, "body 1 method ", "maxstack", "10");
  rewrite_header_field(text, "body 1 method ", "local_count", "");
  AbcFile assembled;
  fo4::abc::AbcTextError error;
  ASSERT_EQ(fo4::abc::assemble_abc_text(text, assembled, &error), AbcStatus::Ok)
      << error.message << " at line " << error.line;
  ASSERT_GT(assembled.bodies.size(), 1u);
  EXPECT_EQ(assembled.bodies[1].max_stack, 10u);
  EXPECT_EQ(assembled.bodies[1].local_count, 2u);
}

TEST(AbcAsm, UndecodableBodyCodeRoundTripsByteForByteThroughTheRawLine) {
  // Invariant: an undecodable body's code bytes survive dump and assemble verbatim, with absolute exception targets.
  AbcFile file = parse_or_fail(fo4::test::build_abc());
  ASSERT_FALSE(file.bodies.empty());
  const std::vector<std::uint8_t> raw{0x47, 0x10, 0xE8};
  file.bodies[0].code = raw;
  file.bodies[0].exceptions = {{0, 3, 0, fo4::test::kMultinameTest, fo4::test::kMultinameHelper}};
  const std::string text = fo4::abc::render_abc_text(file);
  ASSERT_NE(text.find("; raw"), std::string::npos) << text;
  AbcFile assembled;
  fo4::abc::AbcTextError error;
  ASSERT_EQ(fo4::abc::assemble_abc_text(text, assembled, &error), AbcStatus::Ok)
      << error.message << " at line " << error.line;
  ASSERT_FALSE(assembled.bodies.empty());
  EXPECT_EQ(assembled.bodies[0].code, raw);
  EXPECT_EQ(assembled.bodies[0].exceptions.size(), 1u);
}

TEST(AbcAsm, RejectsMalformedRawBodiesWithTheCheckThatFired) {
  // Invariant: each malformed raw body is refused by its own check, not by a generic error.
  AbcFile file = parse_or_fail(fo4::test::build_abc());
  ASSERT_FALSE(file.bodies.empty());
  file.bodies[0].code = {0x47, 0x10, 0xE8};
  file.bodies[0].exceptions = {{0, 3, 0, fo4::test::kMultinameTest, fo4::test::kMultinameHelper}};
  const std::string text = fo4::abc::render_abc_text(file);
  const std::string raw_line = "    ; raw 71 16 232\n";
  ASSERT_NE(text.find(raw_line), std::string::npos) << text;

  std::string above = text;
  above.replace(above.find(raw_line), raw_line.size(), "    ; raw 71 16 256\n");
  std::string both = text;
  both.insert(both.find(raw_line), "    code\n    end_code\n");
  std::string duplicate = text;
  duplicate.insert(duplicate.find(raw_line) + raw_line.size(), "    ; raw 1\n");
  std::string label = text;
  label.replace(label.find("exception =0 "), std::string("exception =0 ").size(), "exception L0 ");

  struct Malformed {
    const std::string& text;
    std::string message;
  };
  const Malformed cases[] = {
      {above, "raw code byte is malformed or above 255"},
      {both, "body has both code and raw bytes"},
      {duplicate, "body has more than one raw line"},
      {label, "raw body exception targets must be absolute offsets"},
  };
  for (const Malformed& malformed : cases) {
    AbcFile assembled;
    fo4::abc::AbcTextError error;
    EXPECT_EQ(fo4::abc::assemble_abc_text(malformed.text, assembled, &error),
              AbcStatus::InconsistentModel)
        << malformed.message;
    EXPECT_NE(error.message.find(malformed.message), std::string::npos) << error.message;
  }
}
