#include <gtest/gtest.h>
#include "fo4/abc/abc.hpp"
#include "fo4/abc/opcodes.hpp"
#include "abc_test_support.hpp"
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace test_abc_asm {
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
    EXPECT_NE(error.message.substr(0, 7), "line 1:") << text;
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

TEST(AbcAsm, BranchTargetAtTheLargestSignedTwentyFourBitOffsetAssemblesAndOneMoreIsRefused) {
  // A jump at offset 1 ends at offset 5, so the largest accepted absolute target is 5 + 0x7FFFFF.
  AbcFile file = parse_or_fail(fo4::test::build_abc());
  ASSERT_FALSE(file.bodies.empty());
  file.bodies[0].code = {0x47, 0x10, 0xFF, 0xFF, 0x7F};
  file.bodies[0].exceptions.clear();
  const std::string text = fo4::abc::render_abc_text(file);
  const std::string largest = "-> =8388612";
  ASSERT_NE(text.find(largest), std::string::npos) << text;

  AbcFile assembled;
  fo4::abc::AbcTextError error;
  ASSERT_EQ(fo4::abc::assemble_abc_text(text, assembled, &error), AbcStatus::Ok)
      << error.message << " at line " << error.line;
  ASSERT_FALSE(assembled.bodies.empty());
  EXPECT_EQ(assembled.bodies[0].code, file.bodies[0].code);

  std::string past = text;
  past.replace(past.find(largest), largest.size(), "-> =8388613");
  AbcFile rejected;
  fo4::abc::AbcTextError past_error;
  EXPECT_EQ(fo4::abc::assemble_abc_text(past, rejected, &past_error), AbcStatus::InconsistentModel);
  EXPECT_FALSE(past_error.message.empty());
}

TEST(AbcAsm, SwitchCaseTargetAtTheLargestSignedTwentyFourBitOffsetAssemblesAndOneMoreIsRefused) {
  // The switch at offset 1 is the origin for its case targets, so the largest accepted target is 1 + 0x7FFFFF.
  AbcFile file = parse_or_fail(fo4::test::build_abc());
  ASSERT_FALSE(file.bodies.empty());
  file.bodies[0].code = {0x47, 0x1B, 0x03, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x7F};
  file.bodies[0].exceptions.clear();
  const std::string text = fo4::abc::render_abc_text(file);
  const std::string largest = "=8388608";
  ASSERT_NE(text.find(largest), std::string::npos) << text;

  AbcFile assembled;
  fo4::abc::AbcTextError error;
  ASSERT_EQ(fo4::abc::assemble_abc_text(text, assembled, &error), AbcStatus::Ok)
      << error.message << " at line " << error.line;
  ASSERT_FALSE(assembled.bodies.empty());
  EXPECT_EQ(assembled.bodies[0].code, file.bodies[0].code);

  std::string past = text;
  past.replace(past.find(largest), largest.size(), "=8388609");
  AbcFile rejected;
  fo4::abc::AbcTextError past_error;
  EXPECT_EQ(fo4::abc::assemble_abc_text(past, rejected, &past_error), AbcStatus::InconsistentModel);
  EXPECT_FALSE(past_error.message.empty());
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
} // namespace test_abc_asm

namespace test_abc_write {
using fo4::abc::AbcFile;
using fo4::abc::AbcStatus;
using fo4::abc::AbcValueKind;
using namespace fo4::test;

namespace {

AbcFile parse_or_fail(const std::vector<std::uint8_t>& bytes) {
  AbcFile file;
  EXPECT_EQ(AbcFile::parse(bytes, file), AbcStatus::Ok);
  return file;
}

void expect_rejected(const AbcFile& file, AbcStatus expected) {
  std::vector<std::uint8_t> out{0xEE};
  EXPECT_EQ(file.serialize(out), expected);
  EXPECT_TRUE(out.empty());
}

void append_type_name(AbcFile& file, std::uint32_t name, const std::vector<std::uint32_t>& params) {
  fo4::abc::AbcMultiname type_name;
  type_name.kind = fo4::abc::AbcMultinameKind::TypeName;
  type_name.name = name;
  type_name.params = params;
  file.pool.multinames.push_back(type_name);
}

AbcFile nested_type_names(std::size_t levels) {
  AbcFile file = parse_or_fail(build_abc());
  std::uint32_t inner = kMultinameExternalInterface;
  for (std::size_t level = 0; level < levels; ++level) {
    append_type_name(file, kMultinameExternalInterface, {inner});
    inner = static_cast<std::uint32_t>(file.pool.multinames.size() - 1);
  }
  return file;
}

}

TEST(AbcWrite, RoundTripsTheSyntheticFixtureByteForByte) {
  const std::vector<std::uint8_t> bytes = build_abc();
  const AbcFile file = parse_or_fail(bytes);
  std::vector<std::uint8_t> out;
  EXPECT_EQ(file.serialize(out), AbcStatus::Ok);
  EXPECT_EQ(out, bytes);
}

TEST(AbcWrite, RoundTripsProtectedNamespaceAndSlotMetadataOfAMinimalInstance) {
  const std::vector<std::uint8_t> bytes = minimal_instance_file(0x40, 0, 0x08);
  const AbcFile file = parse_or_fail(bytes);
  ASSERT_EQ(file.instances.size(), 1u);
  EXPECT_EQ(file.instances[0].protected_ns, 1u);
  std::vector<std::uint8_t> out;
  EXPECT_EQ(file.serialize(out), AbcStatus::Ok);
  EXPECT_EQ(out, bytes);
}

TEST(AbcWrite, SerializesEditedStringAndBodyCodeAndReparsesWithSameCounts) {
  AbcFile file = parse_or_fail(build_abc());
  file.pool.strings[kStringFoo] = "RenamedFoo";
  file.bodies[0].code[0] = 0x61;
  std::vector<std::uint8_t> out;
  ASSERT_EQ(file.serialize(out), AbcStatus::Ok);
  const AbcFile reread = parse_or_fail(out);
  EXPECT_EQ(reread.pool.strings[kStringFoo], "RenamedFoo");
  EXPECT_EQ(reread.bodies[0].code[0], 0x61);
  EXPECT_EQ(reread.pool.strings.size(), file.pool.strings.size());
  EXPECT_EQ(reread.pool.multinames.size(), file.pool.multinames.size());
  EXPECT_EQ(reread.methods.size(), file.methods.size());
  EXPECT_EQ(reread.metadata.size(), file.metadata.size());
  EXPECT_EQ(reread.instances.size(), file.instances.size());
  EXPECT_EQ(reread.classes.size(), file.classes.size());
  EXPECT_EQ(reread.scripts.size(), file.scripts.size());
  EXPECT_EQ(reread.bodies.size(), file.bodies.size());
  EXPECT_EQ(reread.bodies[0].code.size(), file.bodies[0].code.size());
  EXPECT_EQ(reread.bodies[1].code, file.bodies[1].code);
}

TEST(AbcWrite, RejectsAnInconsistentModelWithoutWritingBytes) {
  AbcFile param_mismatch = parse_or_fail(build_abc());
  param_mismatch.methods[0].param_types.push_back(kMultinameVoid);
  expect_rejected(param_mismatch, AbcStatus::InconsistentModel);

  AbcFile options_without_flag = parse_or_fail(build_abc());
  options_without_flag.methods[0].options.push_back({AbcValueKind::Int, 1});
  expect_rejected(options_without_flag, AbcStatus::InconsistentModel);

  AbcFile names_missing = parse_or_fail(build_abc());
  names_missing.methods[1].param_names.clear();
  expect_rejected(names_missing, AbcStatus::InconsistentModel);

  AbcFile protected_without_flag = parse_or_fail(build_abc());
  protected_without_flag.instances[0].protected_ns = 1;
  expect_rejected(protected_without_flag, AbcStatus::InconsistentModel);

  AbcFile metadata_without_flag = parse_or_fail(build_abc());
  metadata_without_flag.instances[0].traits[2].metadata.push_back(0);
  expect_rejected(metadata_without_flag, AbcStatus::InconsistentModel);

  AbcFile attrs_overflow = parse_or_fail(build_abc());
  attrs_overflow.instances[0].traits[2].attrs = 0x10;
  expect_rejected(attrs_overflow, AbcStatus::InconsistentModel);

  AbcFile class_missing = parse_or_fail(build_abc());
  class_missing.classes.pop_back();
  expect_rejected(class_missing, AbcStatus::InconsistentModel);

  AbcFile index_past_pool = parse_or_fail(build_abc());
  index_past_pool.bodies[0].method = kBadIndex;
  expect_rejected(index_past_pool, AbcStatus::IndexOutOfRange);
}

TEST(AbcWrite, ReadsMetadataItemsAsKeysThenValuesAndRoundTrips) {
  std::vector<std::uint8_t> bytes;
  put_u16(bytes, fo4::abc::kAbcMinorVersion);
  put_u16(bytes, fo4::abc::kAbcMajorVersion);
  put_constant_pool(bytes);
  put_u30(bytes, 0);
  put_u30(bytes, 1);
  put_u30(bytes, kStringFoo);
  put_u30(bytes, 2);
  put_u30(bytes, kStringExternalInterface);
  put_u30(bytes, kStringClick);
  put_u30(bytes, kStringCall);
  put_u30(bytes, kStringTest);
  put_u30(bytes, 0);
  put_u30(bytes, 0);
  put_u30(bytes, 0);
  const AbcFile file = parse_or_fail(bytes);
  ASSERT_EQ(file.metadata.size(), 1u);
  ASSERT_EQ(file.metadata[0].items.size(), 2u);
  EXPECT_EQ(file.metadata[0].items[0].key, kStringExternalInterface);
  EXPECT_EQ(file.metadata[0].items[0].value, kStringCall);
  EXPECT_EQ(file.metadata[0].items[1].key, kStringClick);
  EXPECT_EQ(file.metadata[0].items[1].value, kStringTest);
  std::vector<std::uint8_t> out;
  EXPECT_EQ(file.serialize(out), AbcStatus::Ok);
  EXPECT_EQ(out, bytes);
}

TEST(AbcWrite, AcceptsTypeIndexZeroWhenTheMultinamePoolIsEmpty) {
  std::vector<std::uint8_t> bytes;
  put_u16(bytes, fo4::abc::kAbcMinorVersion);
  put_u16(bytes, fo4::abc::kAbcMajorVersion);
  for (int pool = 0; pool < 7; ++pool) {
    put_u30(bytes, 0);
  }
  put_u30(bytes, 1);
  put_u30(bytes, 1);
  put_u30(bytes, 0);
  put_u30(bytes, 0);
  put_u30(bytes, 0);
  put_u8(bytes, 0);
  put_u30(bytes, 0);
  put_u30(bytes, 0);
  put_u30(bytes, 0);
  put_u30(bytes, 0);
  const AbcFile file = parse_or_fail(bytes);
  ASSERT_EQ(file.pool.multinames.size(), 0u);
  ASSERT_EQ(file.methods.size(), 1u);
  ASSERT_EQ(file.methods[0].param_types.size(), 1u);
  EXPECT_EQ(file.methods[0].param_types[0], 0u);
  std::vector<std::uint8_t> out;
  EXPECT_EQ(file.serialize(out), AbcStatus::Ok);
  EXPECT_EQ(out, bytes);
}

TEST(AbcWrite, RejectsPoolReferencesThatTheParserWouldRefuse) {
  AbcFile qname_namespace = parse_or_fail(build_abc());
  qname_namespace.pool.multinames[kMultinameExternalInterface].ns = kNamespaceCount;
  expect_rejected(qname_namespace, AbcStatus::IndexOutOfRange);

  AbcFile qname_name = parse_or_fail(build_abc());
  qname_name.pool.multinames[kMultinameCall].name = kStringCount;
  expect_rejected(qname_name, AbcStatus::IndexOutOfRange);

  AbcFile runtime_name_set = parse_or_fail(build_abc());
  runtime_name_set.pool.multinames[kMultinameRuntimeName].ns_set = 1;
  expect_rejected(runtime_name_set, AbcStatus::IndexOutOfRange);

  AbcFile ns_set_member = parse_or_fail(build_abc());
  ns_set_member.pool.ns_sets.push_back(fo4::abc::AbcNsSet{{kNamespaceCount}});
  ns_set_member.pool.multinames[kMultinameRuntimeName].ns_set = 1;
  expect_rejected(ns_set_member, AbcStatus::IndexOutOfRange);

  AbcFile type_name_base = parse_or_fail(build_abc());
  type_name_base.pool.multinames[kMultinameTypeName].name = kMultinameInner;
  expect_rejected(type_name_base, AbcStatus::IndexOutOfRange);

  AbcFile type_name_param = parse_or_fail(build_abc());
  type_name_param.pool.multinames[kMultinameTypeName].params[0] = kMultinameTypeName;
  expect_rejected(type_name_param, AbcStatus::IndexOutOfRange);
}

TEST(AbcWrite, RejectsOutOfSpecKindValuesWithoutWritingBytes) {
  AbcFile namespace_kind = parse_or_fail(build_abc());
  namespace_kind.pool.namespaces[1].kind = static_cast<fo4::abc::AbcNamespaceKind>(0x09);
  expect_rejected(namespace_kind, AbcStatus::BadNamespaceKind);

  AbcFile multiname_kind = parse_or_fail(build_abc());
  multiname_kind.pool.multinames[kMultinameExternalInterface].kind =
      static_cast<fo4::abc::AbcMultinameKind>(0x08);
  expect_rejected(multiname_kind, AbcStatus::BadMultinameKind);

  AbcFile trait_value_kind = parse_or_fail(build_abc());
  trait_value_kind.instances[0].traits[2].value_kind = static_cast<AbcValueKind>(0x09);
  expect_rejected(trait_value_kind, AbcStatus::BadValueKind);

  AbcFile option_value_kind = parse_or_fail(build_abc());
  option_value_kind.methods[1].options[0].kind = static_cast<AbcValueKind>(0x09);
  expect_rejected(option_value_kind, AbcStatus::BadValueKind);

  AbcFile trait_kind = parse_or_fail(build_abc());
  trait_kind.instances[0].traits[0].kind = static_cast<fo4::abc::AbcTraitKind>(7);
  expect_rejected(trait_kind, AbcStatus::InconsistentModel);
}

TEST(AbcWrite, RejectsU30FieldsPastTheMaskedRangeAndKeepsTheLargestValue) {
  constexpr std::uint32_t kPastU30 = 0x40000000u;

  AbcFile max_stack = parse_or_fail(build_abc());
  max_stack.bodies[0].max_stack = kPastU30;
  expect_rejected(max_stack, AbcStatus::InconsistentModel);

  AbcFile slot_id = parse_or_fail(build_abc());
  slot_id.instances[0].traits[1].slot_id = kPastU30;
  expect_rejected(slot_id, AbcStatus::InconsistentModel);

  AbcFile namespace_name = parse_or_fail(build_abc());
  namespace_name.pool.namespaces[1].name = kPastU30;
  expect_rejected(namespace_name, AbcStatus::InconsistentModel);

  AbcFile exception_to = parse_or_fail(build_abc());
  exception_to.bodies[2].exceptions[0].to = kPastU30;
  expect_rejected(exception_to, AbcStatus::InconsistentModel);

  AbcFile largest = parse_or_fail(build_abc());
  largest.bodies[0].max_stack = 0x3FFFFFFFu;
  std::vector<std::uint8_t> out;
  ASSERT_EQ(largest.serialize(out), AbcStatus::Ok);
  EXPECT_EQ(parse_or_fail(out).bodies[0].max_stack, 0x3FFFFFFFu);
}

TEST(AbcWrite, TypeNameExpansionCapIsInclusiveAtSixtyFourNodes) {
  AbcFile at_cap = parse_or_fail(build_abc());
  append_type_name(at_cap, kMultinameExternalInterface,
                   std::vector<std::uint32_t>(62, kMultinameExternalInterface));
  std::vector<std::uint8_t> out;
  ASSERT_EQ(at_cap.serialize(out), AbcStatus::Ok);
  EXPECT_EQ(parse_or_fail(out).pool.multinames.size(), at_cap.pool.multinames.size());

  AbcFile past_cap = parse_or_fail(build_abc());
  append_type_name(past_cap, kMultinameExternalInterface,
                   std::vector<std::uint32_t>(63, kMultinameExternalInterface));
  expect_rejected(past_cap, AbcStatus::TypeNameTooLarge);
}

TEST(AbcWrite, TypeNameExpansionCountsNestedParametersAcrossLevels) {
  const AbcFile at_cap = nested_type_names(31);
  std::vector<std::uint8_t> out;
  ASSERT_EQ(at_cap.serialize(out), AbcStatus::Ok);
  EXPECT_EQ(parse_or_fail(out).pool.multinames.size(), at_cap.pool.multinames.size());

  expect_rejected(nested_type_names(32), AbcStatus::TypeNameTooLarge);
}
} // namespace test_abc_write

namespace test_abc_pushshort {
using fo4::abc::AbcInstruction;
using fo4::abc::AbcStatus;

TEST(AbcAsmPushshort, AssemblesTheSixteenBitTwosComplementU30Form) {
  std::vector<std::uint8_t> bytes;
  ASSERT_EQ(fo4::abc::assemble_instruction_text("pushshort -5", bytes), AbcStatus::Ok);
  EXPECT_EQ(bytes, (std::vector<std::uint8_t>{0x25, 0xFB, 0xFF, 0x03}));
  ASSERT_EQ(fo4::abc::assemble_instruction_text("pushshort 300", bytes), AbcStatus::Ok);
  EXPECT_EQ(bytes, (std::vector<std::uint8_t>{0x25, 0xAC, 0x02}));
}

TEST(AbcAsmPushshort, CanonicalFormDecodesBackToTheSameImmediate) {
  std::vector<std::uint8_t> bytes;
  ASSERT_EQ(fo4::abc::assemble_instruction_text("pushshort -5", bytes), AbcStatus::Ok);
  std::vector<AbcInstruction> decoded;
  ASSERT_EQ(fo4::abc::decode_code(bytes, decoded), AbcStatus::Ok);
  ASSERT_EQ(decoded.size(), 1u);
  ASSERT_EQ(decoded[0].operands.size(), 1u);
  EXPECT_EQ(decoded[0].operands[0].immediate, -5);
  EXPECT_EQ(decoded[0].length, 4u);
}

TEST(AbcAsmPushshort, RefusesAnImmediateThatDoesNotFitSixteenBits) {
  std::vector<std::uint8_t> bytes{0x01};
  EXPECT_EQ(fo4::abc::assemble_instruction_text("pushshort 32768", bytes),
            AbcStatus::InconsistentModel);
  EXPECT_TRUE(bytes.empty());
  EXPECT_EQ(fo4::abc::assemble_instruction_text("pushshort -32769", bytes),
            AbcStatus::InconsistentModel);
  EXPECT_TRUE(bytes.empty());
  EXPECT_EQ(fo4::abc::assemble_instruction_text("pushshort 65536", bytes),
            AbcStatus::InconsistentModel);
  EXPECT_TRUE(bytes.empty());
}

TEST(AbcAsmPushshort, WideSignExtendedFormKeepsItsFiveBytes) {
  std::vector<std::uint8_t> bytes;
  ASSERT_EQ(fo4::abc::assemble_instruction_text("pushshort 4294967291", bytes), AbcStatus::Ok);
  EXPECT_EQ(bytes, (std::vector<std::uint8_t>{0x25, 0xFB, 0xFF, 0xFF, 0xFF, 0x0F}));
  std::vector<AbcInstruction> decoded;
  ASSERT_EQ(fo4::abc::decode_code(bytes, decoded), AbcStatus::Ok);
  ASSERT_EQ(decoded.size(), 1u);
  ASSERT_EQ(decoded[0].operands.size(), 1u);
  EXPECT_EQ(decoded[0].operands[0].immediate, -5);
  EXPECT_EQ(decoded[0].length, 6u);
  std::vector<std::uint8_t> reencoded;
  ASSERT_EQ(fo4::abc::encode_code(decoded, reencoded), AbcStatus::Ok);
  EXPECT_EQ(reencoded, bytes);
}
} // namespace test_abc_pushshort
