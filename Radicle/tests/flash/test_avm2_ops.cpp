#include <gtest/gtest.h>
#include <fo4/avm2/value.hpp>
#include <fo4/avm2/runtime.hpp>
#include "avm2_test_support.hpp"
#include <cstdint>
#include <string>

namespace test_avm2_more_ops {
namespace {

namespace abc = fo4::abc;

using fo4::avm2::ExecutionResult;
using fo4::avm2::Interpreter;
using fo4::avm2::InterpreterStatus;
using fo4::avm2::Runtime;
using fo4::avm2::to_number;

constexpr std::uint8_t kHasnext = 0x1F;
constexpr std::uint8_t kNextname = 0x1E;
constexpr std::uint8_t kNextvalue = 0x23;
constexpr std::uint8_t kHasnext2 = 0x32;
constexpr std::uint8_t kSxi1 = 0x50;
constexpr std::uint8_t kSxi8 = 0x51;
constexpr std::uint8_t kSxi16 = 0x52;
constexpr std::uint8_t kCoerceB = 0x81;
constexpr std::uint8_t kCoerceI = 0x83;
constexpr std::uint8_t kCoerceD = 0x84;
constexpr std::uint8_t kCoerceU = 0x88;
constexpr std::uint8_t kCoerceO = 0x89;

ExecutionResult run_init(avm2_test::ScriptBuilder& script, avm2_test::CodeBuilder& code,
                         std::uint32_t local_count = 1) {
  const std::uint32_t method = script.method("init", code.bytes(), local_count);
  abc::AbcFile file = script.finish(method);
  Runtime runtime;
  EXPECT_TRUE(runtime.add_file(file).ok());
  EXPECT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  return interpreter.run_script(0);
}

ExecutionResult run_sign_extend(std::int32_t input, std::uint8_t opcode) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushint(script.add_int(input));
  code.op(opcode);
  code.returnvalue();
  return run_init(script, code);
}

void push_one_property_object(avm2_test::ScriptBuilder& script, avm2_test::CodeBuilder& code) {
  code.pushstring(script.string_of("value"));
  code.pushbyte(7);
  code.newobject(1);
  code.setlocal(1);
  code.pushstring(script.string_of(""));
  code.setlocal(3);
  code.pushbyte(0);
  code.setlocal(2);
}

void append_name_and_value(avm2_test::CodeBuilder& code) {
  code.getlocal(3);
  code.getlocal(1);
  code.getlocal(2);
  code.op(kNextname);
  code.add();
  code.getlocal(1);
  code.getlocal(2);
  code.op(kNextvalue);
  code.add();
  code.setlocal(3);
}

TEST(Avm2MoreOps, SxiOneSignExtendsTheLowBit) {
  const ExecutionResult odd = run_sign_extend(3, kSxi1);
  ASSERT_TRUE(odd.ok()) << odd.message;
  EXPECT_EQ(odd.value.as_int32(), -1);
  const ExecutionResult even = run_sign_extend(2, kSxi1);
  ASSERT_TRUE(even.ok()) << even.message;
  EXPECT_EQ(even.value.as_int32(), 0);
}

TEST(Avm2MoreOps, SxiEightSignExtendsTheLowByte) {
  const ExecutionResult all_ones = run_sign_extend(0x1FF, kSxi8);
  ASSERT_TRUE(all_ones.ok()) << all_ones.message;
  EXPECT_EQ(all_ones.value.as_int32(), -1);
  const ExecutionResult high_bit = run_sign_extend(0x180, kSxi8);
  ASSERT_TRUE(high_bit.ok()) << high_bit.message;
  EXPECT_EQ(high_bit.value.as_int32(), -128);
  const ExecutionResult positive = run_sign_extend(0x7F, kSxi8);
  ASSERT_TRUE(positive.ok()) << positive.message;
  EXPECT_EQ(positive.value.as_int32(), 127);
}

TEST(Avm2MoreOps, SxiSixteenSignExtendsTheLowHalf) {
  const ExecutionResult negative = run_sign_extend(0x18000, kSxi16);
  ASSERT_TRUE(negative.ok()) << negative.message;
  EXPECT_EQ(negative.value.as_int32(), -32768);
  const ExecutionResult positive = run_sign_extend(0x12345, kSxi16);
  ASSERT_TRUE(positive.ok()) << positive.message;
  EXPECT_EQ(positive.value.as_int32(), 0x2345);
}

TEST(Avm2MoreOps, CoerceBMakesANonZeroIntABoolean) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushbyte(7);
  code.op(kCoerceB);
  code.returnvalue();
  const ExecutionResult result = run_init(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_boolean());
  EXPECT_TRUE(result.value.as_boolean());
}

TEST(Avm2MoreOps, CoerceITruncatesADoubleToAnInt) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushdouble(script.add_double(3.9));
  code.op(kCoerceI);
  code.returnvalue();
  const ExecutionResult result = run_init(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 3);
}

TEST(Avm2MoreOps, CoerceDMakesAnIntANumber) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushbyte(7);
  code.op(kCoerceD);
  code.returnvalue();
  const ExecutionResult result = run_init(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_FALSE(result.value.is_int32());
  EXPECT_TRUE(result.value.is_number_like());
  EXPECT_EQ(to_number(result.value), 7.0);
}

TEST(Avm2MoreOps, CoerceUWrapsANegativeIntToAUint) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushbyte(-1);
  code.op(kCoerceU);
  code.returnvalue();
  const ExecutionResult result = run_init(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_uint32());
  EXPECT_EQ(result.value.as_uint32(), 4294967295u);
}

TEST(Avm2MoreOps, CoerceOTurnsUndefinedIntoNullAndKeepsOtherValues) {
  avm2_test::ScriptBuilder undefined_script;
  avm2_test::CodeBuilder undefined_code;
  undefined_code.pushundefined();
  undefined_code.op(kCoerceO);
  undefined_code.returnvalue();
  const ExecutionResult undefined_result = run_init(undefined_script, undefined_code);
  ASSERT_TRUE(undefined_result.ok()) << undefined_result.message;
  EXPECT_TRUE(undefined_result.value.is_null());

  avm2_test::ScriptBuilder int_script;
  avm2_test::CodeBuilder int_code;
  int_code.pushbyte(5);
  int_code.op(kCoerceO);
  int_code.returnvalue();
  const ExecutionResult int_result = run_init(int_script, int_code);
  ASSERT_TRUE(int_result.ok()) << int_result.message;
  ASSERT_TRUE(int_result.value.is_int32());
  EXPECT_EQ(int_result.value.as_int32(), 5);
}

TEST(Avm2MoreOps, HasnextReturnsOneBasedIndexThenZeroAtTheEnd) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  push_one_property_object(script, code);
  code.getlocal(1);
  code.pushbyte(0);
  code.op(kHasnext);
  code.pushbyte(10);
  code.multiply();
  code.getlocal(1);
  code.pushbyte(1);
  code.op(kHasnext);
  code.add();
  code.returnvalue();
  const ExecutionResult result = run_init(script, code, 4);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_EQ(to_number(result.value), 10.0);
}

TEST(Avm2MoreOps, HasnextOnANonObjectEnumeratesNothing) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushbyte(5);
  code.pushbyte(0);
  code.op(kHasnext);
  code.returnvalue();
  const ExecutionResult result = run_init(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_EQ(to_number(result.value), 0.0);
}

TEST(Avm2MoreOps, HasnextRefusesAShortStackWithStackUnderflow) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushnull();
  code.op(kHasnext);
  code.returnvalue();
  const ExecutionResult result = run_init(script, code);
  EXPECT_EQ(result.status, InterpreterStatus::StackUnderflow) << result.message;
}

TEST(Avm2MoreOps, HasnextLoopAgreesWithNextnameAndNextvalue) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  push_one_property_object(script, code);
  code.label("loop");
  code.getlocal(1);
  code.getlocal(2);
  code.op(kHasnext);
  code.dup();
  code.setlocal(2);
  code.iffalse("end");
  append_name_and_value(code);
  code.jump("loop");
  code.label("end");
  code.getlocal(3);
  code.returnvalue();
  const ExecutionResult result = run_init(script, code, 4);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "value7");
}

TEST(Avm2MoreOps, Hasnext2LoopAgreesWithNextnameAndNextvalue) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  push_one_property_object(script, code);
  code.label("loop");
  code.op_u30(kHasnext2, 1);
  code.u30(2);
  code.iffalse("end");
  append_name_and_value(code);
  code.jump("loop");
  code.label("end");
  code.getlocal(3);
  code.returnvalue();
  const ExecutionResult result = run_init(script, code, 4);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "value7");
}

TEST(Avm2MoreOps, ALaterForInLoopSeesAKeyAddedAfterTheFirst) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  push_one_property_object(script, code);
  for (const std::string loop : {"first", "second"}) {
    code.label(loop);
    code.op_u30(kHasnext2, 1);
    code.u30(2);
    code.iffalse(loop + "done");
    append_name_and_value(code);
    code.jump(loop);
    code.label(loop + "done");
    code.getlocal(1);
    code.pushbyte(2);
    code.setproperty(script.multiname("more"));
  }
  code.getlocal(3);
  code.returnvalue();
  const ExecutionResult result = run_init(script, code, 4);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_NE(fo4::avm2::to_string(result.value).find("more2"), std::string::npos);
}

TEST(Avm2MoreOps, HasnextLoopVisitsEveryKeyOfAnObject) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("a"));
  code.pushbyte(1);
  code.pushstring(script.string_of("b"));
  code.pushbyte(2);
  code.newobject(2);
  code.setlocal(1);
  code.pushbyte(0);
  code.setlocal(3);
  code.pushbyte(0);
  code.setlocal(2);
  code.label("loop");
  code.getlocal(1);
  code.getlocal(2);
  code.op(kHasnext);
  code.dup();
  code.setlocal(2);
  code.iffalse("end");
  code.getlocal(3);
  code.getlocal(1);
  code.getlocal(2);
  code.op(kNextvalue);
  code.add();
  code.pushbyte(100);
  code.add();
  code.setlocal(3);
  code.jump("loop");
  code.label("end");
  code.getlocal(3);
  code.returnvalue();
  const ExecutionResult result = run_init(script, code, 4);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_EQ(to_number(result.value), 203.0);
}

TEST(Avm2MoreOps, NewOpcodesRefuseAnEmptyStackWithStackUnderflow) {
  const std::uint8_t opcodes[] = {kSxi1, kSxi8, kSxi16, kCoerceB, kCoerceI,
                                  kCoerceD, kCoerceU, kCoerceO, kHasnext};
  for (const std::uint8_t opcode : opcodes) {
    avm2_test::ScriptBuilder script;
    avm2_test::CodeBuilder code;
    code.op(opcode);
    code.returnvalue();
    const ExecutionResult result = run_init(script, code);
    EXPECT_EQ(result.status, InterpreterStatus::StackUnderflow) << result.message;
  }
}

}  // namespace
} // namespace test_avm2_more_ops

namespace test_avm2_late_ops {
namespace {

namespace abc = fo4::abc;

using fo4::avm2::ExecutionResult;
using fo4::avm2::Interpreter;
using fo4::avm2::InterpreterStatus;
using fo4::avm2::kMaxSlotIndex;
using fo4::avm2::Runtime;

constexpr std::uint8_t kDxns = 0x06;
constexpr std::uint8_t kDxnslate = 0x07;
constexpr std::uint8_t kPushnamespace = 0x31;
constexpr std::uint8_t kFinddef = 0x5F;
constexpr std::uint8_t kSetpropertylate = 0x69;
constexpr std::uint8_t kDeletepropertylate = 0x6B;
constexpr std::uint8_t kGetglobalslot = 0x6E;
constexpr std::uint8_t kSetglobalslot = 0x6F;
constexpr std::uint8_t kEscXelem = 0x71;
constexpr std::uint8_t kEscXattr = 0x72;
constexpr std::uint8_t kCheckfilter = 0x78;

ExecutionResult run_code(avm2_test::ScriptBuilder& script, avm2_test::CodeBuilder& code) {
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = script.finish(method);
  Runtime runtime;
  EXPECT_TRUE(runtime.add_file(file).ok());
  EXPECT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  return interpreter.run_script(0);
}

ExecutionResult run_string_op(std::uint8_t opcode, const std::string& text) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of(text));
  code.op(opcode);
  code.returnvalue();
  return run_code(script, code);
}

TEST(Avm2LateOps, PushnamespaceReturnsTheUriOfTheConstantPoolEntry) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.op_u30(kPushnamespace, script.namespace_of("flash.display"));
  code.returnvalue();
  const ExecutionResult named = run_code(script, code);
  ASSERT_TRUE(named.ok()) << named.message;
  ASSERT_TRUE(named.value.is_string());
  EXPECT_EQ(named.value.as_string(), "flash.display");

  avm2_test::ScriptBuilder public_script;
  avm2_test::CodeBuilder public_code;
  public_code.op_u30(kPushnamespace, public_script.namespace_of(""));
  public_code.returnvalue();
  const ExecutionResult publicly = run_code(public_script, public_code);
  ASSERT_TRUE(publicly.ok()) << publicly.message;
  ASSERT_TRUE(publicly.value.is_string());
  EXPECT_EQ(publicly.value.as_string(), "");
}

TEST(Avm2LateOps, DxnsLeavesTheOperandStackAlone) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushint(script.add_int(9));
  code.op_u30(kDxns, script.string_of("http://example.com/xml"));
  code.returnvalue();
  const ExecutionResult result = run_code(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 9);
}

TEST(Avm2LateOps, DxnslatePopsTheUriItIsGiven) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushint(script.add_int(9));
  code.pushstring(script.string_of("http://example.com/xml"));
  code.op(kDxnslate);
  code.returnvalue();
  const ExecutionResult result = run_code(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 9);
}

TEST(Avm2LateOps, SetpropertylateStoresTheValueUnderTheNameFromTheStack) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.newobject(0);
  code.dup();
  code.pushstring(script.string_of("k"));
  code.pushint(script.add_int(42));
  code.op(kSetpropertylate);
  code.getproperty(script.multiname("k"));
  code.returnvalue();
  const ExecutionResult result = run_code(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 42);
}

TEST(Avm2LateOps, SetpropertylateRefusesANullObject) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushnull();
  code.pushstring(script.string_of("k"));
  code.pushint(script.add_int(1));
  code.op(kSetpropertylate);
  code.returnvoid();
  const ExecutionResult result = run_code(script, code);
  EXPECT_EQ(result.status, InterpreterStatus::NullReference);
  EXPECT_TRUE(result.message.starts_with("cannot write")) << result.message;
}

TEST(Avm2LateOps, DeletepropertylatePushesOnlyATrueBoolForAnExistingKey) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.newobject(0);
  code.dup();
  code.pushstring(script.string_of("k"));
  code.pushint(script.add_int(42));
  code.op(kSetpropertylate);
  code.dup();
  code.pushstring(script.string_of("k"));
  code.op(kDeletepropertylate);
  code.swap();
  code.pop();
  code.returnvalue();
  const ExecutionResult result = run_code(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_boolean());
  EXPECT_TRUE(result.value.as_boolean());
}

TEST(Avm2LateOps, DeletepropertylateRemovesTheKeyNamedByTheStack) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.newobject(0);
  code.dup();
  code.pushstring(script.string_of("k"));
  code.pushint(script.add_int(42));
  code.op(kSetpropertylate);
  code.dup();
  code.pushstring(script.string_of("k"));
  code.op(kDeletepropertylate);
  code.pop();
  code.getproperty(script.multiname("k"));
  code.returnvalue();
  const ExecutionResult result = run_code(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_TRUE(result.value.is_undefined());
}

TEST(Avm2LateOps, GetglobalslotReadsTheGlobalObjectNotTheTopScope) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushint(script.add_int(7));
  code.op_u30(kSetglobalslot, 3);
  code.newobject(0);
  code.pushscope();
  code.op_u30(kGetglobalslot, 3);
  code.returnvalue();
  const ExecutionResult result = run_code(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 7);
}

TEST(Avm2LateOps, GetglobalslotPastTheEndIsUndefined) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.op_u30(kGetglobalslot, 40);
  code.returnvalue();
  const ExecutionResult result = run_code(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_TRUE(result.value.is_undefined());
}

TEST(Avm2LateOps, SetslotAtTheSlotLimitGrowsTheObjectAndReadsBack) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.newobject(0);
  code.dup();
  code.pushbyte(7);
  code.setslot(kMaxSlotIndex);
  code.getslot(kMaxSlotIndex);
  code.returnvalue();
  const ExecutionResult result = run_code(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 7);
}

TEST(Avm2LateOps, SetslotPastTheSlotLimitIsRefusedWithAResourceLimit) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.newobject(0);
  code.pushbyte(1);
  code.setslot(kMaxSlotIndex + 1);
  code.returnvoid();
  const ExecutionResult result = run_code(script, code);
  EXPECT_EQ(result.status, InterpreterStatus::ResourceLimit);
  EXPECT_EQ(result.message, "setslot index 65536 exceeds the slot limit 65535");
}

TEST(Avm2LateOps, SetglobalslotAtTheSlotLimitGrowsTheGlobalObjectAndReadsBack) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushbyte(7);
  code.op_u30(kSetglobalslot, kMaxSlotIndex);
  code.op_u30(kGetglobalslot, kMaxSlotIndex);
  code.returnvalue();
  const ExecutionResult result = run_code(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 7);
}

TEST(Avm2LateOps, SetglobalslotPastTheSlotLimitIsRefusedWithAResourceLimit) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushbyte(1);
  code.op_u30(kSetglobalslot, kMaxSlotIndex + 1);
  code.returnvoid();
  const ExecutionResult result = run_code(script, code);
  EXPECT_EQ(result.status, InterpreterStatus::ResourceLimit);
  EXPECT_EQ(result.message, "setglobalslot index 65536 exceeds the slot limit 65535");
}

TEST(Avm2LateOps, GetslotAtTheSlotLimitOnAnEmptyObjectIsUndefined) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.newobject(0);
  code.getslot(kMaxSlotIndex);
  code.returnvalue();
  const ExecutionResult result = run_code(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_TRUE(result.value.is_undefined());
}

TEST(Avm2LateOps, EscXelemEscapesAmpersandAndAngleBracketsButNotQuotes) {
  const ExecutionResult result = run_string_op(kEscXelem, "a&b<c>d\"e");
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "a&amp;b&lt;c&gt;d\"e");
}

TEST(Avm2LateOps, EscXattrAlsoEscapesDoubleQuotes) {
  const ExecutionResult result = run_string_op(kEscXattr, "a&b<c>d\"e");
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "a&amp;b&lt;c&gt;d&quot;e");
}

TEST(Avm2LateOps, EscapeConvertsANonStringWithToStringFirst) {
  avm2_test::ScriptBuilder number_script;
  avm2_test::CodeBuilder number_code;
  number_code.pushint(number_script.add_int(42));
  number_code.op(kEscXelem);
  number_code.returnvalue();
  const ExecutionResult number = run_code(number_script, number_code);
  ASSERT_TRUE(number.ok()) << number.message;
  ASSERT_TRUE(number.value.is_string());
  EXPECT_EQ(number.value.as_string(), "42");

  avm2_test::ScriptBuilder null_script;
  avm2_test::CodeBuilder null_code;
  null_code.pushnull();
  null_code.op(kEscXattr);
  null_code.returnvalue();
  const ExecutionResult nothing = run_code(null_script, null_code);
  ASSERT_TRUE(nothing.ok()) << nothing.message;
  ASSERT_TRUE(nothing.value.is_string());
  EXPECT_EQ(nothing.value.as_string(), "null");
}

TEST(Avm2LateOps, CheckfilterLeavesANonNullValueOnTheStack) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushint(script.add_int(5));
  code.op(kCheckfilter);
  code.returnvalue();
  const ExecutionResult result = run_code(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 5);
}

TEST(Avm2LateOps, CheckfilterRefusesNullAndUndefined) {
  avm2_test::ScriptBuilder null_script;
  avm2_test::CodeBuilder null_code;
  null_code.pushnull();
  null_code.op(kCheckfilter);
  null_code.returnvoid();
  const ExecutionResult nothing = run_code(null_script, null_code);
  EXPECT_EQ(nothing.status, InterpreterStatus::TypeError);

  avm2_test::ScriptBuilder undefined_script;
  avm2_test::CodeBuilder undefined_code;
  undefined_code.pushundefined();
  undefined_code.op(kCheckfilter);
  undefined_code.returnvoid();
  const ExecutionResult undefined = run_code(undefined_script, undefined_code);
  EXPECT_EQ(undefined.status, InterpreterStatus::TypeError);
}

TEST(Avm2LateOps, FinddefPushesTheScopeThatHoldsTheName) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("k"));
  code.pushint(script.add_int(1));
  code.newobject(1);
  code.pushscope();
  code.op_multiname(kFinddef, script.multiname("k"));
  code.getproperty(script.multiname("k"));
  code.returnvalue();
  const ExecutionResult result = run_code(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 1);
}

}  // namespace
} // namespace test_avm2_late_ops
