#include "pure_natives_fixtures.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace fo4::pure_natives_fixtures;

float mathFloat(const std::string& function, std::vector<Value> args) {
  const Outcome outcome = callStatic("Math", function, std::move(args));
  EXPECT_TRUE(outcome.ok) << function;
  EXPECT_EQ(outcome.value.type, ValueType::Float) << function;
  return outcome.value.real;
}

std::int32_t mathInt(const std::string& function, std::vector<Value> args) {
  const Outcome outcome = callStatic("Math", function, std::move(args));
  EXPECT_TRUE(outcome.ok) << function;
  EXPECT_EQ(outcome.value.type, ValueType::Integer) << function;
  return outcome.value.integer;
}

TEST(PurePapyrusNatives, TrigonometryUsesDegrees) {
  EXPECT_NEAR(mathFloat("sin", {floatValue(90.0F)}), 1.0F, 1e-6F);
  EXPECT_NEAR(mathFloat("cos", {floatValue(0.0F)}), 1.0F, 1e-6F);
  EXPECT_NEAR(mathFloat("tan", {floatValue(45.0F)}), 1.0F, 1e-5F);
  EXPECT_NEAR(mathFloat("asin", {floatValue(1.0F)}), 90.0F, 1e-4F);
  EXPECT_NEAR(mathFloat("acos", {floatValue(0.0F)}), 90.0F, 1e-4F);
  EXPECT_NEAR(mathFloat("atan", {floatValue(1.0F)}), 45.0F, 1e-4F);
  EXPECT_NEAR(mathFloat("DegreesToRadians", {floatValue(180.0F)}), 3.14159265F, 1e-6F);
  EXPECT_NEAR(mathFloat("RadiansToDegrees", {floatValue(3.14159265F)}), 180.0F, 1e-4F);
}

TEST(PurePapyrusNatives, ArithmeticAcceptsIntWhereFloatIsDeclared) {
  EXPECT_FLOAT_EQ(mathFloat("abs", {floatValue(-2.5F)}), 2.5F);
  EXPECT_FLOAT_EQ(mathFloat("sqrt", {integerValue(16)}), 4.0F);
  EXPECT_FLOAT_EQ(mathFloat("pow", {floatValue(2.0F), integerValue(10)}), 1024.0F);
  EXPECT_FLOAT_EQ(mathFloat("Log", {floatValue(1.0F)}), 0.0F);
  EXPECT_FLOAT_EQ(mathFloat("Exp", {floatValue(0.0F)}), 1.0F);
  EXPECT_TRUE(std::isnan(mathFloat("sqrt", {floatValue(-1.0F)})));
}

TEST(PurePapyrusNatives, FloorAndCeilingAnswerIntMinOutOfRange) {
  constexpr std::int32_t kIntMin = std::numeric_limits<std::int32_t>::min();
  EXPECT_EQ(mathInt("Floor", {floatValue(2.7F)}), 2);
  EXPECT_EQ(mathInt("Floor", {floatValue(-2.5F)}), -3);
  EXPECT_EQ(mathInt("Floor", {floatValue(-0.5F)}), -1);
  EXPECT_EQ(mathInt("Ceiling", {floatValue(2.1F)}), 3);
  EXPECT_EQ(mathInt("Ceiling", {floatValue(-0.5F)}), 0);
  EXPECT_EQ(mathInt("Floor", {floatValue(2147483520.0F)}), 2147483520);
  EXPECT_EQ(mathInt("Floor", {floatValue(2147483648.0F)}), kIntMin);
  EXPECT_EQ(mathInt("Floor", {floatValue(1e20F)}), kIntMin);
  EXPECT_EQ(mathInt("Ceiling", {floatValue(-1e20F)}), kIntMin);
  EXPECT_EQ(mathInt("Floor", {floatValue(std::numeric_limits<float>::quiet_NaN())}), kIntMin);
  EXPECT_EQ(mathInt("Ceiling", {floatValue(std::numeric_limits<float>::quiet_NaN())}), kIntMin);
}

TEST(PurePapyrusNatives, OutOfDomainArgumentsAnswerZeroLikeVanilla) {
  EXPECT_EQ(mathFloat("acos", {floatValue(1.5F)}), 0.0F);
  EXPECT_EQ(mathFloat("asin", {floatValue(-1.5F)}), 0.0F);
  EXPECT_NEAR(mathFloat("acos", {floatValue(-1.0F)}), 180.0F, 1e-4F);
  EXPECT_EQ(mathFloat("cos", {floatValue(1e6F)}), 0.0F);
  EXPECT_EQ(mathFloat("sin", {floatValue(-1e6F)}), 0.0F);
  EXPECT_EQ(mathFloat("tan", {floatValue(15100.0F)}), 0.0F);
  EXPECT_NEAR(mathFloat("sin", {floatValue(15000.0F)}), std::sin(15000.0F * 0.017453292F), 1e-6F);
  EXPECT_EQ(mathFloat("pow", {floatValue(0.0F), floatValue(-1.0F)}), 0.0F);
  EXPECT_EQ(mathFloat("pow", {floatValue(0.00005F), floatValue(-1.0F)}), 0.0F);
  EXPECT_NEAR(mathFloat("pow", {floatValue(0.0002F), floatValue(-1.0F)}), 5000.0F, 1e-1F);
  EXPECT_EQ(mathFloat("pow", {floatValue(0.0F), floatValue(2.0F)}), 0.0F);
  EXPECT_TRUE(std::isnan(mathFloat("acos", {floatValue(std::numeric_limits<float>::quiet_NaN())})));
}

TEST(PurePapyrusNatives, BitOperationsWorkOnTheUnsignedPattern) {
  EXPECT_EQ(mathInt("LeftShift", {integerValue(1), integerValue(4)}), 16);
  EXPECT_EQ(mathInt("LeftShift", {integerValue(1), integerValue(32)}), 0);
  EXPECT_EQ(mathInt("LeftShift", {integerValue(1), integerValue(-1)}), 0);
  EXPECT_EQ(mathInt("RightShift", {integerValue(-1), integerValue(28)}), 15);
  EXPECT_EQ(mathInt("LogicalAnd", {integerValue(12), integerValue(10)}), 8);
  EXPECT_EQ(mathInt("LogicalOr", {integerValue(12), integerValue(10)}), 14);
  EXPECT_EQ(mathInt("LogicalXor", {integerValue(12), integerValue(10)}), 6);
  EXPECT_EQ(mathInt("LogicalNot", {integerValue(0)}), -1);
}

TEST(PurePapyrusNatives, BadArgumentsFailWithoutAnswering) {
  const Outcome text = callStatic("Math", "abs", {stringValue("x")});
  EXPECT_FALSE(text.ok);
  EXPECT_EQ(text.status, Status::TypeMismatch);
  const Outcome missing = callStatic("Math", "abs", {});
  EXPECT_FALSE(missing.ok);
  EXPECT_EQ(missing.status, Status::ArgumentCountMismatch);
  const Outcome floatShift = callStatic("Math", "LeftShift", {floatValue(1.0F), integerValue(1)});
  EXPECT_FALSE(floatShift.ok);
  EXPECT_EQ(floatShift.status, Status::TypeMismatch);
}

TEST(PurePapyrusNatives, RandomBoundsAreInclusiveAndSwapped) {
  EXPECT_EQ(callStatic("Utility", "RandomInt", {integerValue(5), integerValue(5)}).value.integer, 5);
  EXPECT_FLOAT_EQ(callStatic("Utility", "RandomFloat", {floatValue(2.0F), floatValue(2.0F)}).value.real, 2.0F);
  for (int i = 0; i < 200; ++i) {
    const Outcome drawn = callStatic("Utility", "RandomInt", {integerValue(10), integerValue(1)});
    ASSERT_TRUE(drawn.ok);
    EXPECT_GE(drawn.value.integer, 1);
    EXPECT_LE(drawn.value.integer, 10);
    const Outcome real = callStatic("Utility", "RandomFloat", {integerValue(1), floatValue(0.0F)});
    ASSERT_TRUE(real.ok);
    EXPECT_GE(real.value.real, 0.0F);
    EXPECT_LE(real.value.real, 1.0F);
  }
}

TEST(PurePapyrusNatives, HostRegistrationWinsOverBuiltIn) {
  Runtime runtime({});
  EXPECT_EQ(runtime.nativeBinding("math", "ABS"), NativeBinding::BuiltIn);
  EXPECT_TRUE(runtime.isNativeBound("Math", "abs"));
  EXPECT_EQ(runtime.nativeBinding("Math", "NoSuchNative"), NativeBinding::None);
  EXPECT_EQ(runtime.nativeBinding("Form", "GetFormID"), NativeBinding::None);
  EXPECT_EQ(runtime.nativeBinding("Form", "GetWeight"), NativeBinding::None);
  EXPECT_EQ(runtime.nativeBinding("Form", "StartObjectProfiling"), NativeBinding::BuiltIn);

  runtime.registerNative("Math", "abs", constantNative(7));
  EXPECT_EQ(runtime.nativeBinding("Math", "abs"), NativeBinding::Host);
  EXPECT_TRUE(runtime.tryRegisterNative("Utility", "RandomInt", constantNative(8)));
  EXPECT_EQ(runtime.nativeBinding("Utility", "RandomInt"), NativeBinding::Host);
  EXPECT_EQ(runtime.nativeBinding("Utility", "RandomFloat"), NativeBinding::BuiltIn);
}

TEST(PurePapyrusNatives, CompiledStaticCallReachesBuiltInUntilTheHostRegisters) {
  const PexValue temp = operand(PexValueType::Identifier, "::temp0");
  const PexObject probe = script(
      "Probe", "",
      {method("Run", "Int", {}, {PexTypedName{"::temp0", "Int"}},
              {ins("callstatic", {operand(PexValueType::Identifier, "Math"), operand(PexValueType::Identifier, "Floor"),
                                  temp, real(2.7F)}),
               ins("return", {temp})})});
  Runtime runtime({&probe});
  EXPECT_EQ(runProbe(runtime, "Run").integer, 2);
  runtime.registerNative("Math", "Floor", constantNative(99));
  EXPECT_EQ(runProbe(runtime, "Run").integer, 99);
}

TEST(PurePapyrusNatives, ObjectProfilingNativesAreQuietNoOpsOnTheirDeclaringScripts) {
  for (const char* script : {"Form", "ActiveMagicEffect", "Alias"}) {
    for (const char* function : {"StartObjectProfiling", "StopObjectProfiling"}) {
      const Outcome outcome = callStatic(script, function, {});
      EXPECT_TRUE(outcome.ok) << script << "." << function;
      EXPECT_EQ(outcome.value.type, ValueType::None) << script << "." << function;
    }
  }
}

}  // namespace
