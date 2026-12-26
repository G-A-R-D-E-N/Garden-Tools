#include <gtest/gtest.h>
#include "fo4/abc/abc.hpp"
#include "fo4/abc/opcodes.hpp"
#include "abc_test_support.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace test_abc_summary {
using fo4::abc::AbcArgumentKind;
using fo4::abc::AbcCallSite;
using fo4::abc::AbcFile;
using fo4::abc::AbcInstruction;
using fo4::abc::AbcStatus;
using fo4::abc::AbcSummary;
using namespace fo4::test;

namespace {

const AbcCallSite& only_call(const std::vector<AbcCallSite>& calls) {
  EXPECT_EQ(calls.size(), 1u);
  static const AbcCallSite missing;
  return calls.empty() ? missing : calls.front();
}
}

TEST(Abc, SummaryAnswersExternalInterfaceAndEventListenerQuestions) {
  AbcFile file;
  ASSERT_EQ(AbcFile::parse(build_abc(), file), AbcStatus::Ok);
  AbcSummary summary;
  ASSERT_EQ(fo4::abc::summarize(file, summary), AbcStatus::Ok);
  ASSERT_EQ(summary.classes.size(), 1u);
  const auto& klass = summary.classes.front();
  EXPECT_EQ(klass.name, "Test");
  EXPECT_EQ(klass.super_name, "Object");
  ASSERT_EQ(klass.interfaces.size(), 1u);
  EXPECT_EQ(klass.interfaces[0], "click");
  ASSERT_EQ(klass.methods.size(), 2u);
  const auto& constructor = klass.methods[0];
  EXPECT_EQ(constructor.name, "<init>");
  EXPECT_EQ(constructor.return_type, "void");
  EXPECT_EQ(constructor.flags, 0u);
  EXPECT_EQ(constructor.instruction_count, 4u);
  ASSERT_EQ(constructor.multinames.size(), 2u);
  EXPECT_EQ(constructor.multinames[0], "flash.external::ExternalInterface");
  EXPECT_EQ(constructor.multinames[1], "flash.external::call");
  const AbcCallSite& external = only_call(constructor.calls);
  EXPECT_EQ(external.opcode, "callpropvoid");
  EXPECT_EQ(external.target, "flash.external::call");
  EXPECT_EQ(external.receiver, "flash.external::ExternalInterface");
  EXPECT_EQ(external.arg_count, 1u);
  EXPECT_TRUE(fo4::abc::is_external_interface_call(external));
  EXPECT_FALSE(fo4::abc::is_event_registration(external));
  ASSERT_EQ(external.literals.size(), 1u);
  EXPECT_EQ(external.literals[0], "Foo");
  EXPECT_TRUE(external.literal_unambiguous);
  ASSERT_EQ(external.arguments.size(), 1u);
  EXPECT_EQ(external.arguments[0].kind, AbcArgumentKind::Literal);
  EXPECT_EQ(external.arguments[0].value, "Foo");
  EXPECT_TRUE(external.event_name.empty());
  EXPECT_TRUE(external.handler.empty());

  const auto& listener = klass.methods[1];
  EXPECT_EQ(listener.name, "onClick");
  EXPECT_EQ(listener.return_type, "void");
  EXPECT_EQ(listener.instruction_count, 5u);
  const AbcCallSite& registration = only_call(listener.calls);
  EXPECT_EQ(registration.target, "addEventListener");
  EXPECT_EQ(registration.receiver, "addEventListener");
  EXPECT_EQ(registration.arg_count, 2u);
  EXPECT_TRUE(fo4::abc::is_event_registration(registration));
  EXPECT_FALSE(fo4::abc::is_external_interface_call(registration));
  ASSERT_EQ(registration.literals.size(), 1u);
  EXPECT_EQ(registration.literals[0], "click");
  EXPECT_TRUE(registration.literal_unambiguous);
  ASSERT_EQ(registration.arguments.size(), 2u);
  EXPECT_EQ(registration.arguments[0].kind, AbcArgumentKind::Literal);
  EXPECT_EQ(registration.arguments[0].value, "click");
  EXPECT_EQ(registration.arguments[1].kind, AbcArgumentKind::Named);
  EXPECT_EQ(registration.arguments[1].value, "handler");
  EXPECT_EQ(registration.event_name, "click");
  EXPECT_EQ(registration.handler, "handler");

  ASSERT_EQ(summary.functions.size(), 1u);
  const auto& helper = summary.functions.front();
  EXPECT_EQ(helper.name, "helper");
  EXPECT_EQ(helper.instruction_count, 1u);
  EXPECT_TRUE(helper.calls.empty());
  EXPECT_TRUE(helper.multinames.empty());
  EXPECT_TRUE(summary.scripts.empty());
}

TEST(Abc, MapsTwoStringArgumentsToTheirOwnSlots) {
  std::vector<std::uint8_t> code;
  put_u8(code, 0x60);
  put_u30(code, kMultinameExternalInterface);
  put_u8(code, 0x2C);
  put_u30(code, kStringFoo);
  put_u8(code, 0x2C);
  put_u30(code, kStringClick);
  put_u8(code, 0x4F);
  put_u30(code, kMultinameCall);
  put_u30(code, 2);
  put_u8(code, 0x47);
  AbcFile file;
  ASSERT_EQ(AbcFile::parse(build_abc(code, tiny_listener_code()), file), AbcStatus::Ok);
  AbcSummary summary;
  ASSERT_EQ(fo4::abc::summarize(file, summary), AbcStatus::Ok);
  ASSERT_EQ(summary.classes.size(), 1u);
  ASSERT_EQ(summary.classes[0].methods.size(), 2u);
  const AbcCallSite& site = only_call(summary.classes[0].methods[0].calls);
  EXPECT_EQ(site.target, "flash.external::call");
  EXPECT_EQ(site.receiver, "flash.external::ExternalInterface");
  ASSERT_EQ(site.arg_count, 2u);
  ASSERT_EQ(site.arguments.size(), 2u);
  EXPECT_EQ(site.arguments[0].kind, AbcArgumentKind::Literal);
  EXPECT_EQ(site.arguments[0].value, "Foo");
  EXPECT_EQ(site.arguments[1].kind, AbcArgumentKind::Literal);
  EXPECT_EQ(site.arguments[1].value, "click");
  ASSERT_EQ(site.literals.size(), 2u);
  EXPECT_FALSE(site.literal_unambiguous);
}

TEST(Abc, LeavesBranchJoinedArgumentUnknown) {
  std::vector<std::uint8_t> code;
  put_u8(code, 0x60);
  put_u30(code, kMultinameExternalInterface);
  put_u8(code, 0x12);
  put_s24(code, 6);
  put_u8(code, 0x2C);
  put_u30(code, kStringFoo);
  put_u8(code, 0x10);
  put_s24(code, 2);
  put_u8(code, 0x2C);
  put_u30(code, kStringClick);
  put_u8(code, 0x4F);
  put_u30(code, kMultinameCall);
  put_u30(code, 1);
  put_u8(code, 0x47);
  AbcFile file;
  ASSERT_EQ(AbcFile::parse(build_abc(code, tiny_listener_code()), file), AbcStatus::Ok);
  std::vector<AbcInstruction> instructions;
  ASSERT_NE(file.body_for(0), nullptr);
  ASSERT_EQ(fo4::abc::decode_code(file.body_for(0)->code, instructions), AbcStatus::Ok);
  ASSERT_EQ(instructions.size(), 7u);
  ASSERT_STREQ(instructions[1].mnemonic, "iffalse");
  EXPECT_EQ(instructions[1].operands[0].target, 12);
  ASSERT_STREQ(instructions[3].mnemonic, "jump");
  EXPECT_EQ(instructions[3].operands[0].target, 14);
  EXPECT_EQ(instructions[5].offset, 14u);
  AbcSummary summary;
  ASSERT_EQ(fo4::abc::summarize(file, summary), AbcStatus::Ok);
  ASSERT_EQ(summary.classes.size(), 1u);
  const AbcCallSite& site = only_call(summary.classes[0].methods[0].calls);
  ASSERT_EQ(site.arg_count, 1u);
  ASSERT_EQ(site.arguments.size(), 1u);
  EXPECT_EQ(site.arguments[0].kind, AbcArgumentKind::Unknown);
  EXPECT_TRUE(site.arguments[0].value.empty());
  EXPECT_TRUE(site.literals.empty());
  EXPECT_FALSE(site.literal_unambiguous);

  std::vector<std::uint8_t> no_jump_code;
  put_u8(no_jump_code, 0x60);
  put_u30(no_jump_code, kMultinameExternalInterface);
  put_u8(no_jump_code, 0x13);
  put_s24(no_jump_code, 2);
  put_u8(no_jump_code, 0x60);
  put_u30(no_jump_code, kMultinameHandler);
  put_u8(no_jump_code, 0x2C);
  put_u30(no_jump_code, kStringFoo);
  put_u8(no_jump_code, 0x4F);
  put_u30(no_jump_code, kMultinameCall);
  put_u30(no_jump_code, 1);
  put_u8(no_jump_code, 0x47);
  AbcFile no_jump_file;
  ASSERT_EQ(AbcFile::parse(build_abc(no_jump_code, tiny_listener_code()), no_jump_file),
            AbcStatus::Ok);
  std::vector<AbcInstruction> no_jump_instructions;
  ASSERT_NE(no_jump_file.body_for(0), nullptr);
  ASSERT_EQ(fo4::abc::decode_code(no_jump_file.body_for(0)->code, no_jump_instructions),
            AbcStatus::Ok);
  ASSERT_EQ(no_jump_instructions.size(), 6u);
  ASSERT_STREQ(no_jump_instructions[1].mnemonic, "ifeq");
  EXPECT_EQ(no_jump_instructions[1].operands[0].target, 8);
  EXPECT_EQ(no_jump_instructions[3].offset, 8u);
  AbcSummary no_jump_summary;
  ASSERT_EQ(fo4::abc::summarize(no_jump_file, no_jump_summary), AbcStatus::Ok);
  ASSERT_EQ(no_jump_summary.classes.size(), 1u);
  const AbcCallSite& no_jump_site = only_call(no_jump_summary.classes[0].methods[0].calls);
  EXPECT_TRUE(no_jump_site.receiver.empty());
  ASSERT_EQ(no_jump_site.arguments.size(), 1u);
  EXPECT_EQ(no_jump_site.arguments[0].kind, AbcArgumentKind::Unknown);
}

TEST(Abc, LeavesNestedCallResultArgumentUnknown) {
  std::vector<std::uint8_t> code;
  put_u8(code, 0x60);
  put_u30(code, kMultinameAddEventListener);
  put_u8(code, 0x2C);
  put_u30(code, kStringClick);
  put_u8(code, 0x60);
  put_u30(code, kMultinameExternalInterface);
  put_u8(code, 0x2C);
  put_u30(code, kStringFoo);
  put_u8(code, 0x46);
  put_u30(code, kMultinameCall);
  put_u30(code, 1);
  put_u8(code, 0x4F);
  put_u30(code, kMultinameAddEventListener);
  put_u30(code, 2);
  put_u8(code, 0x47);
  AbcFile file;
  ASSERT_EQ(AbcFile::parse(build_abc(code, tiny_listener_code()), file), AbcStatus::Ok);
  AbcSummary summary;
  ASSERT_EQ(fo4::abc::summarize(file, summary), AbcStatus::Ok);
  ASSERT_EQ(summary.classes.size(), 1u);
  const std::vector<AbcCallSite>& calls = summary.classes[0].methods[0].calls;
  ASSERT_EQ(calls.size(), 2u);
  EXPECT_EQ(calls[0].target, "flash.external::call");
  EXPECT_EQ(calls[0].receiver, "flash.external::ExternalInterface");
  ASSERT_EQ(calls[0].arg_count, 1u);
  ASSERT_EQ(calls[0].arguments.size(), 1u);
  EXPECT_EQ(calls[0].arguments[0].kind, AbcArgumentKind::Literal);
  EXPECT_EQ(calls[0].arguments[0].value, "Foo");
  const AbcCallSite& registration = calls[1];
  EXPECT_EQ(registration.target, "addEventListener");
  EXPECT_EQ(registration.receiver, "addEventListener");
  ASSERT_EQ(registration.arg_count, 2u);
  ASSERT_EQ(registration.arguments.size(), 2u);
  EXPECT_EQ(registration.arguments[0].kind, AbcArgumentKind::Literal);
  EXPECT_EQ(registration.arguments[0].value, "click");
  EXPECT_EQ(registration.arguments[1].kind, AbcArgumentKind::Unknown);
  EXPECT_TRUE(registration.arguments[1].value.empty());
  EXPECT_EQ(registration.event_name, "click");
  EXPECT_TRUE(registration.handler.empty());
  ASSERT_EQ(registration.literals.size(), 1u);
  EXPECT_EQ(registration.literals[0], "click");
  EXPECT_TRUE(registration.literal_unambiguous);
}

TEST(Abc, PopsCallStaticReceiverWithItsArgument) {
  std::vector<std::uint8_t> code;
  put_u8(code, 0x2C);
  put_u30(code, kStringFoo);
  put_u8(code, 0x60);
  put_u30(code, kMultinameExternalInterface);
  put_u8(code, 0x2C);
  put_u30(code, kStringClick);
  put_u8(code, 0x44);
  put_u30(code, 1);
  put_u30(code, 1);
  put_u8(code, 0x4F);
  put_u30(code, kMultinameCall);
  put_u30(code, 1);
  put_u8(code, 0x47);
  AbcFile file;
  ASSERT_EQ(AbcFile::parse(build_abc(code, tiny_listener_code()), file), AbcStatus::Ok);
  AbcSummary summary;
  ASSERT_EQ(fo4::abc::summarize(file, summary), AbcStatus::Ok);
  ASSERT_EQ(summary.classes.size(), 1u);
  const AbcCallSite& site = only_call(summary.classes[0].methods[0].calls);
  EXPECT_EQ(site.opcode, "callpropvoid");
  EXPECT_EQ(site.target, "flash.external::call");
  EXPECT_EQ(site.receiver, "Foo");
  EXPECT_FALSE(fo4::abc::is_external_interface_call(site));
  ASSERT_EQ(site.arguments.size(), 1u);
  EXPECT_EQ(site.arguments[0].kind, AbcArgumentKind::Unknown);
}

TEST(Abc, KeepsLiteralArgumentsAcrossPlainOpcodes) {
  std::vector<std::uint8_t> code;
  put_u8(code, 0xD0);
  put_u8(code, 0x66);
  put_u30(code, kMultinameHandler);
  put_u8(code, 0x2C);
  put_u30(code, kStringClick);
  put_u8(code, 0x60);
  put_u30(code, kMultinameHandler);
  put_u8(code, 0x4F);
  put_u30(code, kMultinameAddEventListener);
  put_u30(code, 2);
  put_u8(code, 0x47);
  AbcFile file;
  ASSERT_EQ(AbcFile::parse(build_abc(code, tiny_listener_code()), file), AbcStatus::Ok);
  AbcSummary summary;
  ASSERT_EQ(fo4::abc::summarize(file, summary), AbcStatus::Ok);
  ASSERT_EQ(summary.classes.size(), 1u);
  const AbcCallSite& site = only_call(summary.classes[0].methods[0].calls);
  EXPECT_EQ(site.target, "addEventListener");
  EXPECT_TRUE(site.receiver.empty());
  EXPECT_TRUE(fo4::abc::is_event_registration(site));
  ASSERT_EQ(site.arguments.size(), 2u);
  EXPECT_EQ(site.arguments[0].kind, AbcArgumentKind::Literal);
  EXPECT_EQ(site.arguments[0].value, "click");
  EXPECT_EQ(site.arguments[1].kind, AbcArgumentKind::Named);
  EXPECT_EQ(site.arguments[1].value, "handler");
  EXPECT_EQ(site.event_name, "click");
  EXPECT_EQ(site.handler, "handler");
  ASSERT_EQ(site.literals.size(), 1u);
  EXPECT_EQ(site.literals[0], "click");
  EXPECT_TRUE(site.literal_unambiguous);
}

TEST(Abc, MapsEveryPushFormToItsLiteralKind) {
  std::vector<std::uint8_t> code;
  put_u8(code, 0x60);
  put_u30(code, kMultinameExternalInterface);
  put_u8(code, 0x2D);
  put_u30(code, 1);
  put_u8(code, 0x2E);
  put_u30(code, 1);
  put_u8(code, 0x2F);
  put_u30(code, 1);
  put_u8(code, 0x26);
  put_u8(code, 0x27);
  put_u8(code, 0x20);
  put_u8(code, 0x21);
  put_u8(code, 0x28);
  put_u8(code, 0x25);
  put_u30(code, 0xFFFBu);
  put_u8(code, 0x24);
  put_u8(code, 0xFDu);
  put_u8(code, 0x4F);
  put_u30(code, kMultinameCall);
  put_u30(code, 10);
  put_u8(code, 0x47);
  AbcFile file;
  ASSERT_EQ(AbcFile::parse(build_abc(code, tiny_listener_code()), file), AbcStatus::Ok);
  AbcSummary summary;
  ASSERT_EQ(fo4::abc::summarize(file, summary), AbcStatus::Ok);
  ASSERT_EQ(summary.classes.size(), 1u);
  const AbcCallSite& site = only_call(summary.classes[0].methods[0].calls);
  EXPECT_EQ(site.receiver, "flash.external::ExternalInterface");
  EXPECT_EQ(site.arg_count, 10u);
  const std::vector<std::string> expected{"7",    "9",         "1.500000", "true", "false",
                                          "null", "undefined", "NaN",      "-5",   "-3"};
  ASSERT_EQ(site.arguments.size(), expected.size());
  for (std::size_t slot = 0; slot < expected.size(); ++slot) {
    EXPECT_EQ(site.arguments[slot].kind, AbcArgumentKind::Literal) << "slot " << slot;
    EXPECT_EQ(site.arguments[slot].value, expected[slot]) << "slot " << slot;
  }
  EXPECT_EQ(site.literals, expected);
}

TEST(Abc, AsCastInsideExternalInterfaceArgumentKeepsReceiver) {
  std::vector<std::uint8_t> code;
  put_u8(code, 0x60);
  put_u30(code, kMultinameExternalInterface);
  put_u8(code, 0x2C);
  put_u30(code, kStringFoo);
  put_u8(code, 0xD1);
  put_u8(code, 0x60);
  put_u30(code, kMultinameObject);
  put_u8(code, 0x87);
  put_u8(code, 0x4F);
  put_u30(code, kMultinameCall);
  put_u30(code, 2);
  put_u8(code, 0x47);
  AbcFile file;
  ASSERT_EQ(AbcFile::parse(build_abc(code, tiny_listener_code()), file), AbcStatus::Ok);
  AbcSummary summary;
  ASSERT_EQ(fo4::abc::summarize(file, summary), AbcStatus::Ok);
  ASSERT_EQ(summary.classes.size(), 1u);
  const AbcCallSite& site = only_call(summary.classes[0].methods[0].calls);
  EXPECT_EQ(site.target, "flash.external::call");
  EXPECT_EQ(site.receiver, "flash.external::ExternalInterface");
  EXPECT_TRUE(fo4::abc::is_external_interface_call(site));
  ASSERT_EQ(site.arguments.size(), 2u);
  EXPECT_EQ(site.arguments[0].kind, AbcArgumentKind::Literal);
  EXPECT_EQ(site.arguments[0].value, "Foo");
  EXPECT_EQ(site.arguments[1].kind, AbcArgumentKind::Unknown);
}

TEST(Abc, PlainAstypeInsideExternalInterfaceArgumentStaysOneSlot) {
  std::vector<std::uint8_t> code;
  put_u8(code, 0x60);
  put_u30(code, kMultinameExternalInterface);
  put_u8(code, 0x2C);
  put_u30(code, kStringFoo);
  put_u8(code, 0xD1);
  put_u8(code, 0x86);
  put_u30(code, kMultinameObject);
  put_u8(code, 0x4F);
  put_u30(code, kMultinameCall);
  put_u30(code, 2);
  put_u8(code, 0x47);
  AbcFile file;
  ASSERT_EQ(AbcFile::parse(build_abc(code, tiny_listener_code()), file), AbcStatus::Ok);
  AbcSummary summary;
  ASSERT_EQ(fo4::abc::summarize(file, summary), AbcStatus::Ok);
  ASSERT_EQ(summary.classes.size(), 1u);
  const AbcCallSite& site = only_call(summary.classes[0].methods[0].calls);
  EXPECT_EQ(site.receiver, "flash.external::ExternalInterface");
  ASSERT_EQ(site.arguments.size(), 2u);
  EXPECT_EQ(site.arguments[0].kind, AbcArgumentKind::Literal);
  EXPECT_EQ(site.arguments[0].value, "Foo");
  EXPECT_EQ(site.arguments[1].kind, AbcArgumentKind::Unknown);
}

TEST(Abc, AsTypeLateOfLiteralInsideExternalInterfaceArgumentLeavesItUnknown) {
  std::vector<std::uint8_t> code;
  put_u8(code, 0x60);
  put_u30(code, kMultinameExternalInterface);
  put_u8(code, 0x2C);
  put_u30(code, kStringFoo);
  put_u8(code, 0x2C);
  put_u30(code, kStringClick);
  put_u8(code, 0x60);
  put_u30(code, kMultinameObject);
  put_u8(code, 0x87);
  put_u8(code, 0x4F);
  put_u30(code, kMultinameCall);
  put_u30(code, 2);
  put_u8(code, 0x47);
  AbcFile file;
  ASSERT_EQ(AbcFile::parse(build_abc(code, tiny_listener_code()), file), AbcStatus::Ok);
  AbcSummary summary;
  ASSERT_EQ(fo4::abc::summarize(file, summary), AbcStatus::Ok);
  ASSERT_EQ(summary.classes.size(), 1u);
  const AbcCallSite& site = only_call(summary.classes[0].methods[0].calls);
  EXPECT_EQ(site.receiver, "flash.external::ExternalInterface");
  ASSERT_EQ(site.arguments.size(), 2u);
  EXPECT_EQ(site.arguments[0].kind, AbcArgumentKind::Literal);
  EXPECT_EQ(site.arguments[0].value, "Foo");
  EXPECT_EQ(site.arguments[1].kind, AbcArgumentKind::Unknown);
}

TEST(Abc, RuntimeNameLookupInsideExternalInterfaceArgumentKeepsReceiver) {
  std::vector<std::uint8_t> code;
  put_u8(code, 0x60);
  put_u30(code, kMultinameExternalInterface);
  put_u8(code, 0x2C);
  put_u30(code, kStringFoo);
  put_u8(code, 0xD1);
  put_u8(code, 0xD2);
  put_u8(code, 0x66);
  put_u30(code, kMultinameRuntimeName);
  put_u8(code, 0x4F);
  put_u30(code, kMultinameCall);
  put_u30(code, 2);
  put_u8(code, 0x47);
  AbcFile file;
  ASSERT_EQ(AbcFile::parse(build_abc(code, tiny_listener_code()), file), AbcStatus::Ok);
  AbcSummary summary;
  ASSERT_EQ(fo4::abc::summarize(file, summary), AbcStatus::Ok);
  ASSERT_EQ(summary.classes.size(), 1u);
  const AbcCallSite& site = only_call(summary.classes[0].methods[0].calls);
  EXPECT_EQ(site.receiver, "flash.external::ExternalInterface");
  EXPECT_TRUE(fo4::abc::is_external_interface_call(site));
  ASSERT_EQ(site.arguments.size(), 2u);
  EXPECT_EQ(site.arguments[0].kind, AbcArgumentKind::Literal);
  EXPECT_EQ(site.arguments[0].value, "Foo");
  EXPECT_EQ(site.arguments[1].kind, AbcArgumentKind::Unknown);
}

TEST(Abc, RuntimeNameCallInsideExternalInterfaceArgumentKeepsReceiver) {
  std::vector<std::uint8_t> code;
  put_u8(code, 0x60);
  put_u30(code, kMultinameExternalInterface);
  put_u8(code, 0x2C);
  put_u30(code, kStringFoo);
  put_u8(code, 0xD1);
  put_u8(code, 0xD2);
  put_u8(code, 0xD3);
  put_u8(code, 0x46);
  put_u30(code, kMultinameRuntimeName);
  put_u30(code, 1);
  put_u8(code, 0x4F);
  put_u30(code, kMultinameCall);
  put_u30(code, 2);
  put_u8(code, 0x47);
  AbcFile file;
  ASSERT_EQ(AbcFile::parse(build_abc(code, tiny_listener_code()), file), AbcStatus::Ok);
  AbcSummary summary;
  ASSERT_EQ(fo4::abc::summarize(file, summary), AbcStatus::Ok);
  ASSERT_EQ(summary.classes.size(), 1u);
  const auto& calls = summary.classes[0].methods[0].calls;
  ASSERT_EQ(calls.size(), 2u);
  EXPECT_EQ(calls[0].opcode, "callproperty");
  EXPECT_TRUE(calls[0].receiver.empty());
  const AbcCallSite& site = calls[1];
  EXPECT_EQ(site.target, "flash.external::call");
  EXPECT_EQ(site.receiver, "flash.external::ExternalInterface");
  EXPECT_TRUE(fo4::abc::is_external_interface_call(site));
  ASSERT_EQ(site.arguments.size(), 2u);
  EXPECT_EQ(site.arguments[0].kind, AbcArgumentKind::Literal);
  EXPECT_EQ(site.arguments[0].value, "Foo");
  EXPECT_EQ(site.arguments[1].kind, AbcArgumentKind::Unknown);
}
} // namespace test_abc_summary

namespace test_abc_verify {
namespace {

using fo4::abc::AbcException;
using fo4::abc::AbcFlowIssue;
using fo4::abc::AbcFlowStatus;
using fo4::abc::AbcMethodFlow;
using fo4::abc::AbcStatus;

fo4::abc::AbcFile fixture_file() {
  fo4::abc::AbcFile file;
  const std::vector<std::uint8_t> bytes = fo4::test::build_abc();
  EXPECT_EQ(fo4::abc::AbcFile::parse(bytes, file), AbcStatus::Ok);
  return file;
}

struct Probe {
  AbcFlowStatus status{AbcFlowStatus::Ok};
  AbcFlowIssue issue;
  AbcMethodFlow flow;
};

/* Requires the caller to override only fields the fixture body does not pin itself. */
Probe run(const std::vector<std::uint8_t>& code, std::uint32_t max_stack = 4,
          std::uint32_t init_scope_depth = 0, std::uint32_t max_scope_depth = 1,
          const std::vector<AbcException>& exceptions = {}) {
  fo4::abc::AbcFile file = fixture_file();
  file.bodies[0].code = code;
  file.bodies[0].max_stack = max_stack;
  file.bodies[0].init_scope_depth = init_scope_depth;
  file.bodies[0].max_scope_depth = max_scope_depth;
  file.bodies[0].exceptions = exceptions;
  Probe probe;
  probe.status = fo4::abc::verify_method_flow(file, 0, probe.flow, probe.issue);
  return probe;
}

}  // namespace

TEST(AbcVerify, VerifiesABalancedBodyAndReportsDepths) {
  const auto probe = run({0x24, 0x01, 0x24, 0x02, 0xA0, 0x29, 0x47});
  ASSERT_EQ(probe.status, AbcFlowStatus::Ok) << probe.issue.message;
  EXPECT_TRUE(probe.flow.verified);
  EXPECT_EQ(probe.flow.body, 0u);
  EXPECT_EQ(probe.flow.method, 0u);
  ASSERT_EQ(probe.flow.graph.blocks.size(), 1u);
  EXPECT_EQ(probe.flow.observed_max_stack, 2u);
  EXPECT_EQ(probe.flow.observed_max_scope_depth, 0u);
  ASSERT_EQ(probe.flow.entry_stack_depth.size(), 1u);
  EXPECT_EQ(probe.flow.entry_stack_depth[0], 0u);
}

TEST(AbcVerify, RejectsABranchIntoTheMiddleOfAnInstruction) {
  const auto probe = run({0x10, 0xFD, 0xFF, 0xFF, 0x47});
  EXPECT_EQ(probe.status, AbcFlowStatus::TargetInsideInstruction);
  EXPECT_EQ(probe.issue.body, 0u);
  EXPECT_EQ(probe.issue.method, 0u);
  EXPECT_EQ(probe.issue.offset, 0u);
  EXPECT_FALSE(probe.flow.verified);
}

TEST(AbcVerify, RejectsAJumpOutOfTheMethod) {
  const auto probe = run({0x10, 0x01, 0x00, 0x00, 0x47});
  EXPECT_EQ(probe.status, AbcFlowStatus::TargetOutsideCode);
  EXPECT_EQ(probe.issue.offset, 0u);
}

TEST(AbcVerify, RejectsOperandStackUnderflow) {
  const auto probe = run({0x29, 0x47});
  EXPECT_EQ(probe.status, AbcFlowStatus::StackUnderflow);
  EXPECT_EQ(probe.issue.offset, 0u);
  EXPECT_NE(probe.issue.message.find("pop needs 1"), std::string::npos) << probe.issue.message;
}

TEST(AbcVerify, RejectsADepthPastTheDeclaredMaxStack) {
  const auto probe = run({0x24, 0x01, 0x24, 0x02, 0x24, 0x03, 0x29, 0x29, 0x29, 0x47}, 2);
  EXPECT_EQ(probe.status, AbcFlowStatus::StackLimitExceeded);
  EXPECT_EQ(probe.issue.offset, 4u);
}

TEST(AbcVerify, RejectsAnExceptionRangePastTheCode) {
  // Constraint: the throw at offset 0 is what puts the range in front of the check.
  const std::vector<AbcException> exceptions{AbcException{0, 99, 0, 0, 0}};
  const auto probe = run({0x03, 0x47}, 4, 0, 1, exceptions);
  EXPECT_EQ(probe.status, AbcFlowStatus::ExceptionRangeInvalid);
  EXPECT_EQ(probe.issue.offset, 0u);
}

TEST(AbcVerify, RejectsAHandlerTargetInsideItsProtectedRange) {
  // Constraint: the throw at offset 0 falls inside the range, so the target rule is reached.
  const std::vector<AbcException> exceptions{AbcException{0, 3, 2, 0, 0}};
  const auto probe = run({0x03, 0x47, 0x47, 0x47}, 4, 0, 1, exceptions);
  EXPECT_EQ(probe.status, AbcFlowStatus::ExceptionTargetInvalid);
  EXPECT_EQ(probe.issue.offset, 2u);
}

TEST(AbcVerify, EntersAHandlerAtDepthOne) {
  const std::vector<AbcException> exceptions{AbcException{0, 2, 4, 0, 0}};
  const auto probe = run({0x60, 0x01, 0x29, 0x47, 0x29, 0x47}, 4, 0, 1, exceptions);
  ASSERT_EQ(probe.status, AbcFlowStatus::Ok) << probe.issue.message;
  ASSERT_EQ(probe.flow.graph.blocks.size(), 2u);
  const std::uint32_t handler = probe.flow.graph.block_index_at(4);
  ASSERT_EQ(handler, 1u);
  EXPECT_EQ(probe.flow.entry_stack_depth[handler], 1u);
  EXPECT_EQ(probe.flow.entry_scope_depth[handler], 0u);
}

TEST(AbcVerify, RejectsAScopePopBelowTheInitialDepth) {
  const auto probe = run({0x1D, 0x47});
  EXPECT_EQ(probe.status, AbcFlowStatus::ScopeUnderflow);
  EXPECT_EQ(probe.issue.offset, 0u);
}

TEST(AbcVerify, RejectsAScopeDepthPastTheDeclaredMaximum) {
  const auto probe = run({0x20, 0x30, 0x20, 0x30, 0x1D, 0x1D, 0x47}, 4, 0, 1);
  EXPECT_EQ(probe.status, AbcFlowStatus::ScopeLimitExceeded);
  EXPECT_EQ(probe.issue.offset, 3u);
}

TEST(AbcVerify, RejectsATruncatedBodyAndAHostileSwitchCount) {
  const auto truncated = run({0x24});
  EXPECT_EQ(truncated.status, AbcFlowStatus::DecodeFailed);
  EXPECT_EQ(truncated.issue.decode, AbcStatus::Truncated);

  const auto huge_switch = run({0x1B, 0x00, 0x00, 0x00, 0x7F});
  EXPECT_EQ(huge_switch.status, AbcFlowStatus::DecodeFailed);
  EXPECT_EQ(huge_switch.issue.decode, AbcStatus::CountOutOfRange);
}

TEST(AbcVerify, TerminatesOnASelfJump) {
  const auto probe = run({0x10, 0xFC, 0xFF, 0xFF});
  ASSERT_EQ(probe.status, AbcFlowStatus::Ok) << probe.issue.message;
  ASSERT_EQ(probe.flow.graph.blocks.size(), 1u);
  ASSERT_EQ(probe.flow.graph.blocks[0].successors.size(), 1u);
  EXPECT_EQ(probe.flow.graph.blocks[0].successors[0].block, 0u);
}

TEST(AbcVerify, VerifiesEveryBodyOfTheFixtureFile) {
  const fo4::abc::AbcFile file = fixture_file();
  std::vector<AbcMethodFlow> flows;
  std::vector<AbcFlowIssue> issues;
  EXPECT_EQ(fo4::abc::verify_all_method_flows(file, flows, issues), AbcFlowStatus::Ok);
  EXPECT_TRUE(issues.empty());
  ASSERT_EQ(flows.size(), file.bodies.size());
  for (const AbcMethodFlow& flow : flows) {
    EXPECT_TRUE(flow.verified) << "body " << flow.body;
  }
}

TEST(AbcVerify, SweepsHostileBodyMutationsWithoutCrashing) {
  // Constraint: a mutation may only turn a verified body into a refusal, never into a crash or a hang.
  const fo4::abc::AbcFile pristine = fixture_file();
  const std::vector<std::vector<std::uint8_t>> seeds{
      {0x60, 0x01, 0x29, 0x47},
      {0x24, 0x01, 0x24, 0x02, 0xA0, 0x29, 0x47},
      {0x10, 0x00, 0x00, 0x00, 0x47},
      {0x1B, 0x00, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x47},
  };
  std::uint64_t state = 0x9E3779B97F4A7C15ull;
  const auto next = [&state]() {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
  };
  for (const auto& seed : seeds) {
    for (int mutation = 0; mutation < 64; ++mutation) {
      fo4::abc::AbcFile file = pristine;
      file.bodies[0].code = seed;
      file.bodies[0].exceptions.clear();
      const std::size_t touches = 1 + static_cast<std::size_t>(mutation % 3);
      for (std::size_t touch = 0; touch < touches; ++touch) {
        const std::size_t at = static_cast<std::size_t>(next() % seed.size());
        file.bodies[0].code[at] =
            static_cast<std::uint8_t>(file.bodies[0].code[at] + (next() & 0x1Fu) + 1u);
      }
      fo4::abc::AbcMethodFlow flow;
      fo4::abc::AbcFlowIssue issue;
      const fo4::abc::AbcFlowStatus status = fo4::abc::verify_method_flow(file, 0, flow, issue);
      EXPECT_EQ(flow.body, 0u);
      EXPECT_EQ(flow.method, file.bodies[0].method);
      EXPECT_TRUE(issue.offset == fo4::abc::kNoFlowIndex ||
                  issue.offset <= file.bodies[0].code.size());
      if (status == fo4::abc::AbcFlowStatus::Ok) {
        EXPECT_TRUE(flow.verified);
        EXPECT_TRUE(issue.ok());
      } else {
        EXPECT_FALSE(flow.verified);
        EXPECT_FALSE(issue.message.empty());
      }
    }
  }

  for (const std::uint32_t from : {0u, 1u, 7u}) {
    for (const std::uint32_t to : {0u, 2u, 99u}) {
      for (const std::uint32_t target : {0u, 3u, 99u}) {
        fo4::abc::AbcFile file = pristine;
        file.bodies[2].exceptions[0] = AbcException{from, to, target, 0, 0};
        fo4::abc::AbcMethodFlow flow;
        fo4::abc::AbcFlowIssue issue;
        const fo4::abc::AbcFlowStatus status = fo4::abc::verify_method_flow(file, 2, flow, issue);
        EXPECT_EQ(flow.body, 2u);
        if (status == fo4::abc::AbcFlowStatus::Ok) {
          EXPECT_TRUE(flow.verified);
          EXPECT_TRUE(issue.ok());
        } else {
          EXPECT_FALSE(flow.verified);
          EXPECT_FALSE(issue.message.empty());
        }
      }
    }
  }
}
TEST(AbcVerify, ReportsTheFailingBodyIndexAndKeepsFlowsParallel) {

  fo4::abc::AbcFile file = fixture_file();
  file.bodies[1].code = {0x29, 0x47};
  std::vector<AbcMethodFlow> flows;
  std::vector<AbcFlowIssue> issues;
  EXPECT_EQ(fo4::abc::verify_all_method_flows(file, flows, issues), AbcFlowStatus::StackUnderflow);
  ASSERT_EQ(issues.size(), 1u);
  EXPECT_EQ(issues[0].body, 1u);
  EXPECT_EQ(issues[0].method, file.bodies[1].method);
  ASSERT_EQ(flows.size(), file.bodies.size());
  EXPECT_TRUE(flows[0].verified);
  EXPECT_FALSE(flows[1].verified);
  EXPECT_TRUE(flows[2].verified);
}
} // namespace test_abc_verify
