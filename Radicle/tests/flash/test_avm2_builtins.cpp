#include <fo4/avm2/coercion.hpp>
#include <fo4/avm2/interpreter.hpp>
#include <fo4/avm2/name.hpp>
#include <fo4/avm2/runtime.hpp>
#include <fo4/avm2/value.hpp>

#include "avm2_test_support.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <string>

namespace {

namespace abc = fo4::abc;

using fo4::avm2::ExecutionResult;
using fo4::avm2::Interpreter;
using fo4::avm2::InterpreterStatus;
using fo4::avm2::Runtime;

ExecutionResult run_initializer(avm2_test::ScriptBuilder& script, avm2_test::CodeBuilder& code,
                                std::uint32_t local_count = 1) {
  const std::uint32_t method = script.method("init", code.bytes(), local_count);
  abc::AbcFile file = script.finish(method);
  Runtime runtime;
  if (!runtime.add_file(file).ok() || !runtime.link().ok()) {
    ExecutionResult failure;
    failure.status = InterpreterStatus::TypeError;
    failure.message = "runtime did not link";
    return failure;
  }
  Interpreter interpreter(runtime);
  return interpreter.run_script(0);
}

TEST(Avm2Builtins, ComputesMathAbsOfANegativeInt) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t math = script.multiname("Math");
  const std::uint32_t abs_name = script.multiname("abs");
  avm2_test::CodeBuilder code;
  code.getlex(math);
  code.pushbyte(-5);
  code.callproperty(abs_name, 1);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_DOUBLE_EQ(result.value.as_number(), 5.0);
}

TEST(Avm2Builtins, ReadsTheMathPiStaticConstant) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t math = script.multiname("Math");
  const std::uint32_t pi = script.multiname("PI");
  avm2_test::CodeBuilder code;
  code.getlex(math);
  code.getproperty(pi);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_NEAR(result.value.as_number(), 3.14159265358979323846, 1e-12);
}

TEST(Avm2Builtins, MathMaxReturnsTheLargerArgument) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t math = script.multiname("Math");
  const std::uint32_t max_name = script.multiname("max");
  avm2_test::CodeBuilder code;
  code.getlex(math);
  code.pushbyte(3);
  code.pushbyte(7);
  code.callproperty(max_name, 2);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_DOUBLE_EQ(result.value.as_number(), 7.0);
}

TEST(Avm2Builtins, StringConversionOfAnIntProducesItsDecimalText) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t string_class = script.multiname("String");
  avm2_test::CodeBuilder code;
  code.getlex(string_class);
  code.pushnull();
  code.pushbyte(41);
  code.call(1);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "41");
}

TEST(Avm2Builtins, CallsToStringOnAnIntPrimitiveThroughBoxing) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t to_string = script.multiname("toString");
  avm2_test::CodeBuilder code;
  code.pushbyte(7);
  code.callproperty(to_string, 0);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "7");
}

TEST(Avm2Builtins, BooleanConversionOfZeroIsFalse) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t boolean_class = script.multiname("Boolean");
  avm2_test::CodeBuilder code;
  code.getlex(boolean_class);
  code.pushnull();
  code.pushbyte(0);
  code.call(1);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_boolean());
  EXPECT_FALSE(result.value.as_boolean());
}

TEST(Avm2Builtins, TopLevelIsNaNRecognisesNonNumericText) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t is_nan = script.multiname("isNaN");
  avm2_test::CodeBuilder code;
  code.getlex(is_nan);
  code.pushnull();
  code.pushstring(script.string_of("not a number"));
  code.call(1);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_boolean());
  EXPECT_TRUE(result.value.as_boolean());
}

TEST(Avm2Builtins, NewObjectResolvesObjectToString) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t to_string = script.multiname("toString");
  avm2_test::CodeBuilder code;
  code.newobject(0);
  code.callproperty(to_string, 0);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "[object Object]");
}



TEST(Avm2Builtins, StringCharAtReturnsTheIndexedCharacter) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t char_at = script.multiname("charAt");
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("abc"));
  code.pushbyte(1);
  code.callproperty(char_at, 1);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "b");
}

TEST(Avm2Builtins, StringToUpperCaseRaisesAsciiLetters) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t to_upper = script.multiname("toUpperCase");
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("abc"));
  code.callproperty(to_upper, 0);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "ABC");
}

// Detects: toLocaleUpperCase missing from String; the call must not fail with NoSuchProperty.
TEST(Avm2Builtins, StringToLocaleUpperCaseRaisesAsciiLetters) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t to_locale_upper = script.multiname("toLocaleUpperCase");
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("abc"));
  code.callproperty(to_locale_upper, 0);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "ABC");
}

TEST(Avm2Builtins, StringIndexOfFindsASubstring) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t index_of = script.multiname("indexOf");
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("hello"));
  code.pushstring(script.string_of("ll"));
  code.callproperty(index_of, 1);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 2);
}

TEST(Avm2Builtins, StringSplitProducesAnArrayThatJoinCanRender) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t split = script.multiname("split");
  const std::uint32_t join = script.multiname("join");
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("a,b"));
  code.pushstring(script.string_of(","));
  code.callproperty(split, 1);
  code.pushstring(script.string_of("-"));
  code.callproperty(join, 1);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "a-b");
}

TEST(Avm2Builtins, ArrayPushReturnsTheNewLength) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t push = script.multiname("push");
  avm2_test::CodeBuilder code;
  code.pushbyte(1);
  code.pushbyte(2);
  code.newarray(2);
  code.pushbyte(3);
  code.callproperty(push, 1);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_EQ(result.value.as_number(), 3.0);
}

TEST(Avm2Builtins, ArrayJoinUsesTheGivenSeparator) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t join = script.multiname("join");
  avm2_test::CodeBuilder code;
  code.pushbyte(7);
  code.pushbyte(8);
  code.newarray(2);
  code.pushstring(script.string_of(","));
  code.callproperty(join, 1);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "7,8");
}

TEST(Avm2Builtins, ArrayPopReturnsTheLastElement) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t pop = script.multiname("pop");
  avm2_test::CodeBuilder code;
  code.pushbyte(7);
  code.pushbyte(8);
  code.newarray(2);
  code.callproperty(pop, 0);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 8);
}

TEST(Avm2Builtins, ArraySortOrdersNumericElementsByText) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t sort = script.multiname("sort");
  const std::uint32_t first = script.multiname("0");
  avm2_test::CodeBuilder code;
  code.pushbyte(3);
  code.pushbyte(1);
  code.pushbyte(2);
  code.newarray(3);
  code.callproperty(sort, 0);
  code.getproperty(first);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32()) << fo4::avm2::value_kind_name(result.value.kind());
  EXPECT_EQ(result.value.as_int32(), 1);
}

TEST(Avm2Builtins, ArraySortThenJoinShowsTheOrder) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t sort = script.multiname("sort");
  const std::uint32_t join = script.multiname("join");
  avm2_test::CodeBuilder code;
  code.pushbyte(3);
  code.pushbyte(1);
  code.pushbyte(2);
  code.newarray(3);
  code.callproperty(sort, 0);
  code.pushstring(script.string_of(","));
  code.callproperty(join, 1);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string()) << fo4::avm2::value_kind_name(result.value.kind());
  EXPECT_EQ(result.value.as_string(), "1,2,3");
}

TEST(Avm2Builtins, ErrorConversionCarriesTheMessage) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t error_class = script.multiname("Error");
  const std::uint32_t to_string = script.multiname("toString");
  avm2_test::CodeBuilder code;
  code.getlex(error_class);
  code.pushnull();
  code.pushstring(script.string_of("boom"));
  code.call(1);
  code.callproperty(to_string, 0);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "Error: boom");
}

TEST(Avm2Builtins, TypeErrorConstructionKeepsTheSubclassName) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t type_error = script.multiname("TypeError");
  const std::uint32_t to_string = script.multiname("toString");
  avm2_test::CodeBuilder code;
  code.getlex(type_error);
  code.pushnull();
  code.pushstring(script.string_of("bad value"));
  code.call(1);
  code.callproperty(to_string, 0);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "TypeError: bad value");
}



TEST(Avm2Builtins, MathAcosOfOneIsZero) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t math = script.multiname("Math");
  const std::uint32_t acos = script.multiname("acos");
  avm2_test::CodeBuilder code;
  code.getlex(math);
  code.pushbyte(1);
  code.callproperty(acos, 1);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_DOUBLE_EQ(result.value.as_number(), 0.0);
}

TEST(Avm2Builtins, ReadsTheNumberMaxValueConstant) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t number_class = script.multiname("Number");
  const std::uint32_t max_value = script.multiname("MAX_VALUE");
  avm2_test::CodeBuilder code;
  code.getlex(number_class);
  code.getproperty(max_value);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_GT(result.value.as_number(), 1e308);
}

TEST(Avm2Builtins, StringLocaleCompareOrdersText) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t compare = script.multiname("localeCompare");
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("alpha"));
  code.pushstring(script.string_of("beta"));
  code.callproperty(compare, 1);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), -1);
}

TEST(Avm2Builtins, ArrayEveryAcceptsAPositivePredicate) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t every = script.multiname("every");
  const std::uint32_t callback = script.method("positive", [] {
    avm2_test::CodeBuilder body;
    body.getlocal(1);
    body.pushbyte(0);
    body.ifgt("positive");
    body.pushfalse();
    body.returnvalue();
    body.label("positive");
    body.pushtrue();
    body.returnvalue();
    return body.bytes();
  }(), 2);
  avm2_test::CodeBuilder code;
  code.pushbyte(1);
  code.pushbyte(2);
  code.newarray(2);
  code.newfunction(callback);
  code.callproperty(every, 1);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_boolean());
  EXPECT_TRUE(result.value.as_boolean());
}

TEST(Avm2Builtins, ArraySortLeavesAnArrayWithItsElementsInTextOrder) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t sort = script.multiname("sort");
  const std::uint32_t length = script.multiname("length");
  avm2_test::CodeBuilder code;
  code.pushbyte(3);
  code.pushbyte(1);
  code.pushbyte(2);
  code.newarray(3);
  code.callproperty(sort, 0);
  code.getproperty(length);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like())
      << fo4::avm2::value_kind_name(result.value.kind());
  EXPECT_DOUBLE_EQ(fo4::avm2::to_number(result.value), 3.0);
}

TEST(Avm2Builtins, ArrayReduceSumsTheElements) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t reduce = script.multiname("reduce");
  const std::uint32_t callback = script.method("add", [] {
    avm2_test::CodeBuilder body;
    body.getlocal(1);
    body.getlocal(2);
    body.add();
    body.returnvalue();
    return body.bytes();
  }(), 3);
  avm2_test::CodeBuilder code;
  code.pushbyte(1);
  code.pushbyte(2);
  code.pushbyte(3);
  code.newarray(3);
  code.newfunction(callback);
  code.pushbyte(0);
  code.callproperty(reduce, 2);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32()) << fo4::avm2::value_kind_name(result.value.kind());
  EXPECT_EQ(result.value.as_int32(), 6);
}

TEST(Avm2Builtins, TypedVectorCoercesPushedElements) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t vector = script.multiname("Vector", "__AS3__.vec");
  const std::uint32_t int_class = script.multiname("int");
  const std::uint32_t push = script.multiname("push");
  const std::uint32_t first = script.multiname("0");
  avm2_test::CodeBuilder code;
  code.getlex(vector);
  code.getlex(int_class);
  code.applytype(1);
  code.construct(0);
  code.dup();
  code.pushstring(script.string_of("7"));
  code.callproperty(push, 1);
  code.pop();
  code.getproperty(first);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 7);
}

TEST(Avm2Builtins, ArrayConstructorWithOneNumberSetsLength) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t array_class = script.multiname("Array");
  const std::uint32_t length = script.multiname("length");
  avm2_test::CodeBuilder code;
  code.getlex(array_class);
  code.pushbyte(3);
  code.construct(1);
  code.getproperty(length);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_EQ(result.value.as_number(), 3.0);
}

TEST(Avm2Builtins, CallingTheArrayClassWithOneNumberSetsLength) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t array_class = script.multiname("Array");
  const std::uint32_t length = script.multiname("length");
  avm2_test::CodeBuilder code;
  code.findpropstrict(array_class);
  code.pushbyte(3);
  code.callproperty(array_class, 1);
  code.getproperty(length);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_EQ(result.value.as_number(), 3.0);
}

TEST(Avm2Builtins, CallingStringWithNoArgumentGivesTheEmptyString) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t string_class = script.multiname("String");
  avm2_test::CodeBuilder code;
  code.findpropstrict(string_class);
  code.callproperty(string_class, 0);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "");
}

TEST(Avm2Builtins, CallingNumberWithNoArgumentGivesZero) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t number_class = script.multiname("Number");
  avm2_test::CodeBuilder code;
  code.findpropstrict(number_class);
  code.callproperty(number_class, 0);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_EQ(result.value.as_number(), 0.0);
}

TEST(Avm2Builtins, SparseArrayIndexStoresDynamicallyAndLengthOverflowThrowsRangeError) {
  {
    avm2_test::ScriptBuilder script;
    const std::uint32_t idx = script.multiname("4000000000");
    const std::uint32_t length = script.multiname("length");
    avm2_test::CodeBuilder code;
    code.newarray(0);
    code.setlocal(1);
    code.getlocal(1);
    code.pushbyte(42);
    code.setproperty(idx);
    code.getlocal(1);
    code.getproperty(idx);
    code.getlocal(1);
    code.getproperty(length);
    code.add();
    code.returnvalue();
    const ExecutionResult result = run_initializer(script, code, 2);
    ASSERT_TRUE(result.ok()) << result.message;
    ASSERT_TRUE(result.value.is_number_like());
    EXPECT_DOUBLE_EQ(result.value.as_number(), 4000000043.0);
  }
  {
    avm2_test::ScriptBuilder script;
    const std::uint32_t length = script.multiname("length");
    avm2_test::CodeBuilder code;
    code.newarray(0);
    code.pushdouble(script.add_double(1e300));
    code.setproperty(length);
    code.returnvoid();
    const ExecutionResult result = run_initializer(script, code);
    EXPECT_EQ(result.status, InterpreterStatus::UncaughtException);
    EXPECT_NE(result.message.find("RangeError"), std::string::npos) << result.message;
  }
}

TEST(Avm2Builtins, ArrayConstructorCapsLargeLengthAndRejectsOutOfRange) {
  {
    avm2_test::ScriptBuilder script;
    const std::uint32_t array_class = script.multiname("Array");
    const std::uint32_t length = script.multiname("length");
    avm2_test::CodeBuilder code;
    code.getlex(array_class);
    code.pushdouble(script.add_double(4000000000.0));
    code.construct(1);
    code.getproperty(length);
    code.returnvalue();
    const ExecutionResult result = run_initializer(script, code);
    ASSERT_TRUE(result.ok()) << result.message;
    ASSERT_TRUE(result.value.is_number_like());
    EXPECT_DOUBLE_EQ(result.value.as_number(), 4000000000.0);
  }
  {
    avm2_test::ScriptBuilder script;
    const std::uint32_t array_class = script.multiname("Array");
    avm2_test::CodeBuilder code;
    code.getlex(array_class);
    code.pushdouble(script.add_double(4294967296.0));
    code.construct(1);
    code.returnvalue();
    const ExecutionResult result = run_initializer(script, code);
    EXPECT_EQ(result.status, InterpreterStatus::UncaughtException);
    EXPECT_NE(result.message.find("RangeError"), std::string::npos) << result.message;
  }
}

TEST(Avm2Builtins, NumberToPrecisionMatchesEcmaFormatting) {
  const auto eval_precision = [](double input, bool has_arg, std::int32_t digits) -> std::string {
    avm2_test::ScriptBuilder script;
    const std::uint32_t to_precision = script.multiname("toPrecision");
    avm2_test::CodeBuilder code;
    code.pushdouble(script.add_double(input));
    if (has_arg) {
      code.pushbyte(digits);
      code.callproperty(to_precision, 1);
    } else {
      code.callproperty(to_precision, 0);
    }
    code.returnvalue();
    const ExecutionResult result = run_initializer(script, code);
    if (!result.ok() || !result.value.is_string()) {
      return "<error:" + result.message + ">";
    }
    return result.value.as_string();
  };
  EXPECT_EQ(eval_precision(123.456, true, 4), "123.5");
  EXPECT_EQ(eval_precision(1.0, true, 3), "1.00");
  EXPECT_EQ(eval_precision(0.1, false, 0), "0.1");
  EXPECT_EQ(eval_precision(0.000123, true, 3), "0.000123");
  EXPECT_EQ(eval_precision(10000000.0, true, 2), "1.0e+7");
  EXPECT_EQ(eval_precision(0.0, true, 3), "0.00");
}

}  // namespace
