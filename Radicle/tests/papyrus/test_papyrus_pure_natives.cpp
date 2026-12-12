#include "../../src/papyrus/vm/pure_natives.hpp"

#include "fo4/c_api_env.h"
#include "fo4/c_api_papyrus_runtime.h"
#include "fo4/c_api_pex.h"
#include "fo4/environment/environment.hpp"
#include "fo4/papyrus/runtime.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using fo4::papyrus::BuiltinNative;
using fo4::papyrus::CallRecord;
using fo4::papyrus::CallState;
using fo4::papyrus::FormData;
using fo4::papyrus::kEngineHandleBit;
using fo4::papyrus::NativeBinding;
using fo4::papyrus::NativeCall;
using fo4::papyrus::NativeRegistration;
using fo4::papyrus::NativeResult;
using fo4::papyrus::NativeTargetKind;
using fo4::papyrus::OwnerId;
using fo4::papyrus::Runtime;
using fo4::papyrus::Status;
using fo4::papyrus::Value;
using fo4::papyrus::ValueType;
using fo4::papyrus::boolValue;
using fo4::papyrus::floatValue;
using fo4::papyrus::integerValue;
using fo4::papyrus::noneValue;
using fo4::papyrus::objectValue;
using fo4::papyrus::stringValue;
using fo4::pex::PexFile;
using fo4::pex::PexFunction;
using fo4::pex::PexInstruction;
using fo4::pex::PexObject;
using fo4::pex::PexState;
using fo4::pex::PexTypedName;
using fo4::pex::PexValue;
using fo4::pex::PexValueType;

const NativeRegistration& builtin(const std::vector<BuiltinNative>& natives, const std::string& script,
                                  const std::string& function) {
  for (const BuiltinNative& native : natives) {
    if (native.script == script && native.function == function) return native.registration;
  }
  throw std::runtime_error("no built-in " + script + "." + function);
}

struct Outcome {
  bool ok{false};
  Value value;
  Status status{Status::Ok};
};

Outcome callStatic(const std::string& script, const std::string& function, std::vector<Value> args) {
  static const std::vector<BuiltinNative> natives = fo4::papyrus::pureNatives();
  const NativeRegistration& registration = builtin(natives, script, function);
  EXPECT_EQ(registration.kind, NativeTargetKind::Static);
  Outcome outcome;
  outcome.ok = registration.body(noneValue(), args, outcome.value, outcome.status);
  return outcome;
}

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

NativeRegistration constantNative(std::int32_t answer) {
  NativeRegistration registration;
  registration.body = [answer](const Value&, const std::vector<Value>&, Value& out, Status&) {
    out = integerValue(answer);
    return true;
  };
  return registration;
}

TEST(PurePapyrusNatives, HostRegistrationWinsOverBuiltIn) {
  Runtime runtime({});
  EXPECT_EQ(runtime.nativeBinding("math", "ABS"), NativeBinding::BuiltIn);
  EXPECT_TRUE(runtime.isNativeBound("Math", "abs"));
  EXPECT_EQ(runtime.nativeBinding("Math", "NoSuchNative"), NativeBinding::None);
  EXPECT_EQ(runtime.nativeBinding("Form", "GetFormID"), NativeBinding::None);

  runtime.registerNative("Math", "abs", constantNative(7));
  EXPECT_EQ(runtime.nativeBinding("Math", "abs"), NativeBinding::Host);
  EXPECT_TRUE(runtime.tryRegisterNative("Utility", "RandomInt", constantNative(8)));
  EXPECT_EQ(runtime.nativeBinding("Utility", "RandomInt"), NativeBinding::Host);
  EXPECT_EQ(runtime.nativeBinding("Utility", "RandomFloat"), NativeBinding::BuiltIn);
}

std::uint8_t opcodeOf(const std::string& mnemonic) {
  const std::size_t count = sizeof(PexFile::kOpCodes) / sizeof(PexFile::kOpCodes[0]);
  for (std::size_t i = 0; i < count; ++i) {
    if (mnemonic == PexFile::kOpCodes[i].name) return static_cast<std::uint8_t>(i);
  }
  return 0xFF;
}

PexValue operand(PexValueType type, std::string text) {
  PexValue value;
  value.type = type;
  value.str = std::move(text);
  return value;
}

PexValue real(float number) {
  PexValue value;
  value.type = PexValueType::Float;
  value.float_ = number;
  return value;
}

PexInstruction ins(std::string mnemonic, std::vector<PexValue> args) {
  PexInstruction instruction;
  instruction.opCode = opcodeOf(mnemonic);
  instruction.mnemonic = std::move(mnemonic);
  instruction.fixedArgCount = static_cast<int>(args.size());
  instruction.hasVarArgs = false;
  instruction.args = std::move(args);
  return instruction;
}

PexObject script(std::string name, std::string parent, std::vector<PexFunction> functions = {}) {
  PexObject object;
  object.name = std::move(name);
  object.parentClassName = std::move(parent);
  PexState entry;
  entry.functions = std::move(functions);
  object.states.push_back(std::move(entry));
  return object;
}

PexFunction method(std::string name, std::string returnType, std::vector<PexTypedName> params,
                   std::vector<PexTypedName> locals, std::vector<PexInstruction> body) {
  PexFunction function;
  function.name = std::move(name);
  function.returnType = std::move(returnType);
  function.params = std::move(params);
  function.locals = std::move(locals);
  function.instructions = std::move(body);
  return function;
}

Value runProbe(Runtime& runtime, const std::string& function, std::vector<Value> args = {}) {
  static int owners = 0;
  owners += 1;
  const auto attached =
      runtime.attachWithProperties("Probe", OwnerId::forForm(std::to_string(0x900 + owners) + ":Probe.esp"), {});
  EXPECT_TRUE(attached.instance.has_value());
  if (!attached.instance.has_value()) return noneValue();
  EXPECT_EQ(runtime.initialize(*attached.instance), Status::Ok);
  Status status = Status::HostError;
  const std::uint64_t ticket = runtime.submitCall(*attached.instance, function, std::move(args), status);
  EXPECT_EQ(status, Status::Ok);
  runtime.runStep(512);
  CallRecord record;
  EXPECT_TRUE(runtime.takeResult(ticket, true, record));
  EXPECT_EQ(record.state, CallState::Done) << record.detail;
  return record.value;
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

using Sub = std::pair<std::string, std::vector<std::byte>>;
struct Rec {
  std::string signature;
  std::uint32_t id;
  std::vector<Sub> subs;
};

std::vector<std::byte> words(std::initializer_list<std::uint32_t> values) {
  fo4::test::ByteWriter b;
  for (const std::uint32_t value : values) b.u32(value);
  return b.bytes;
}

std::vector<std::byte> singleFloat(float value) {
  fo4::test::ByteWriter b;
  b.f32(value);
  return b.bytes;
}

class PureFormNatives : public testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() /
            ("radicle_pure_natives_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
    write("Base.esm", {{"KYWD", 0x810, {}},
                       {"KYWD", 0x811, {}},
                       {"LCTN", 0x801, {{"KSIZ", words({1})}, {"KWDA", words({0x810})}}},
                       {"LCTN", 0x802, {{"PNAM", words({0x801})}}},
                       {"LCTN", 0x803, {{"PNAM", words({0x802})}}},
                       {"QUST", 0x820, {}},
                       {"FLST",
                        0x830,
                        {{"LNAM", words({0x810})},
                         {"LNAM", words({0})},
                         {"LNAM", words({0x811})},
                         {"LNAM", words({0x820})}}},
                       {"FLST", 0x831, {{"LNAM", words({0x811})}}},
                       {"GLOB", 0x840, {{"FLTV", singleFloat(2.5F)}}},
                       {"GLOB", 0x841, {}},
                       {"GLOB", 0x842, {{"FLTV", singleFloat(10.0F)}}}});
    write("Extra.esl", {{"KYWD", 0x801, {}}});
    write("Second.esp", {{"KYWD", 0x802, {}}});
    const std::filesystem::path paths[] = {root_ / "Base.esm", root_ / "Extra.esl", root_ / "Second.esp"};
    env_ = std::make_unique<fo4::env::Environment>(fo4::env::Environment::load(paths));
  }

  void TearDown() override {
    env_.reset();
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }

  void write(const std::string& name, const std::vector<Rec>& records) {
    fo4::test::ByteWriter out;
    const auto header = fo4::test::begin_record(out, "TES4", 1, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1);
    hedr.u32(static_cast<std::uint32_t>(records.size()));
    hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, header);
    std::size_t at = 0;
    while (at < records.size()) {
      const auto group = fo4::test::begin_group(out, records[at].signature, 0);
      const std::string signature = records[at].signature;
      for (; at < records.size() && records[at].signature == signature; ++at) {
        const auto record = fo4::test::begin_record(out, signature, 0, records[at].id, 131);
        for (const auto& [tag, bytes] : records[at].subs) fo4::test::write_subrecord(out, tag, bytes);
        fo4::test::end_record(out, record);
      }
      fo4::test::end_group(out, group);
    }
    std::ofstream file(root_ / name, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
  }

  static fo4::FormKey key(const char* plugin, std::uint32_t id) {
    return fo4::FormKey{fo4::PluginKey::from_filename(plugin), fo4::LocalFormId{id}};
  }

  std::uint64_t handle(const fo4::FormKey& form) {
    for (const auto& [known, value] : handles_) {
      if (value == form) return known;
    }
    const std::uint64_t made = kEngineHandleBit | (handles_.size() + 1);
    handles_.emplace(made, form);
    return made;
  }

  Value object(const char* plugin, std::uint32_t id, const char* type) {
    return objectValue(handle(key(plugin, id)), type, "");
  }

  FormData makeFormData() {
    FormData made;
    made.environment = env_.get();
    made.keyOf = [this](const fo4::papyrus::ObjectRef& ref) -> std::optional<fo4::FormKey> {
      const auto found = handles_.find(ref.handle);
      if (found == handles_.end()) return std::nullopt;
      return found->second;
    };
    made.handleFor = [this](const fo4::FormKey& form) -> std::optional<std::uint64_t> { return handle(form); };
    return made;
  }

  Outcome invoke(const std::string& scriptName, const std::string& function, const Value& self,
                 std::vector<Value> args = {}) {
    if (natives_.empty()) {
      formData_ = makeFormData();
      natives_ = fo4::papyrus::formNatives(formData_);
    }
    const NativeRegistration& registration = builtin(natives_, scriptName, function);
    EXPECT_EQ(registration.kind, scriptName == "Game" ? NativeTargetKind::Static : NativeTargetKind::EngineObject);
    NativeResult result;
    Outcome outcome;
    outcome.ok = registration.invoke(NativeCall{self, scriptName, function, args, true}, result);
    outcome.value = result.value;
    outcome.status = result.status;
    return outcome;
  }

  std::filesystem::path root_;
  std::unique_ptr<fo4::env::Environment> env_;
  std::map<std::uint64_t, fo4::FormKey> handles_;
  FormData formData_;
  std::vector<BuiltinNative> natives_;
};

TEST_F(PureFormNatives, GetFormIdEncodesFullAndLightLoadOrder) {
  EXPECT_EQ(invoke("Form", "GetFormID", object("Base.esm", 0x801, "Location")).value.integer, 0x00000801);
  EXPECT_EQ(static_cast<std::uint32_t>(invoke("Form", "GetFormID", object("Extra.esl", 0x801, "Keyword")).value.integer),
            0xFE000801u);
  EXPECT_EQ(invoke("Form", "GetFormID", object("Second.esp", 0x802, "Keyword")).value.integer, 0x01000802);
  const Outcome unknown = invoke("Form", "GetFormID", objectValue(kEngineHandleBit | 999, "Form", ""));
  EXPECT_FALSE(unknown.ok);
  EXPECT_EQ(unknown.status, Status::HostError);
}

TEST_F(PureFormNatives, HasKeywordReadsTheRecordKeywords) {
  const Value location = object("Base.esm", 0x801, "Location");
  EXPECT_TRUE(invoke("Form", "HasKeyword", location, {object("Base.esm", 0x810, "Keyword")}).value.boolean);
  const Outcome other = invoke("Form", "HasKeyword", location, {object("Base.esm", 0x811, "Keyword")});
  EXPECT_TRUE(other.ok);
  EXPECT_FALSE(other.value.boolean);
  const Outcome none = invoke("Form", "HasKeyword", location, {noneValue()});
  EXPECT_TRUE(none.ok);
  EXPECT_FALSE(none.value.boolean);
  const Outcome quest =
      invoke("Form", "HasKeyword", object("Base.esm", 0x820, "Quest"), {object("Base.esm", 0x810, "Keyword")});
  EXPECT_FALSE(quest.ok);
  EXPECT_EQ(quest.status, Status::FunctionNotFound);
}

TEST_F(PureFormNatives, IsChildFollowsTheParentChain) {
  const Value root = object("Base.esm", 0x801, "Location");
  const Value middle = object("Base.esm", 0x802, "Location");
  const Value leaf = object("Base.esm", 0x803, "Location");
  EXPECT_TRUE(invoke("Location", "IsChild", root, {middle}).value.boolean);
  EXPECT_TRUE(invoke("Location", "IsChild", root, {leaf}).value.boolean);
  EXPECT_FALSE(invoke("Location", "IsChild", leaf, {root}).value.boolean);
  EXPECT_FALSE(invoke("Location", "IsChild", root, {root}).value.boolean);
  const Outcome none = invoke("Location", "IsChild", root, {noneValue()});
  EXPECT_TRUE(none.ok);
  EXPECT_FALSE(none.value.boolean);
}

TEST_F(PureFormNatives, GetParentReturnsTheHostHandle) {
  const Outcome parent = invoke("Location", "GetParent", object("Base.esm", 0x803, "Location"));
  ASSERT_TRUE(parent.ok);
  ASSERT_EQ(parent.value.type, ValueType::Object);
  EXPECT_EQ(parent.value.object->handle, handle(key("Base.esm", 0x802)));
  EXPECT_EQ(parent.value.object->type, "Location");
  const Outcome top = invoke("Location", "GetParent", object("Base.esm", 0x801, "Location"));
  ASSERT_TRUE(top.ok);
  EXPECT_EQ(top.value.type, ValueType::None);
}

// Constraint: FormList natives must read the winning FLST LNAMs, or scripts see empty static lists.
TEST_F(PureFormNatives, FormListNativesReadTheStaticLnamEntries) {
  const Value list = object("Base.esm", 0x830, "FormList");
  const Value second = object("Base.esm", 0x811, "Keyword");
  const Value stranger = object("Base.esm", 0x801, "Location");
  EXPECT_EQ(invoke("FormList", "GetSize", list).value.integer, 3);
  const Outcome at = invoke("FormList", "GetAt", list, {integerValue(1)});
  ASSERT_TRUE(at.ok);
  ASSERT_EQ(at.value.type, ValueType::Object);
  EXPECT_EQ(at.value.object->handle, second.object->handle);
  const Outcome noneIndex = invoke("FormList", "GetAt", list, {noneValue()});
  EXPECT_FALSE(noneIndex.ok);
  EXPECT_EQ(noneIndex.status, Status::TypeMismatch);
  for (const std::int32_t outOfRange : {3, 5, -1}) {
    const Outcome none = invoke("FormList", "GetAt", list, {integerValue(outOfRange)});
    EXPECT_TRUE(none.ok) << outOfRange;
    EXPECT_EQ(none.value.type, ValueType::None) << outOfRange;
  }
  EXPECT_TRUE(invoke("FormList", "HasForm", list, {second}).value.boolean);
  EXPECT_FALSE(invoke("FormList", "HasForm", list, {stranger}).value.boolean);
  EXPECT_FALSE(invoke("FormList", "HasForm", list, {noneValue()}).value.boolean);
  EXPECT_EQ(invoke("FormList", "Find", list, {second}).value.integer, 1);
  EXPECT_EQ(invoke("FormList", "Find", list, {object("Base.esm", 0x820, "Quest")}).value.integer, 2);
  EXPECT_EQ(invoke("FormList", "Find", list, {stranger}).value.integer, -1);
  const Outcome notAList = invoke("FormList", "GetSize", stranger);
  EXPECT_FALSE(notAList.ok);
  EXPECT_EQ(notAList.status, Status::HostError);
}

TEST_F(PureFormNatives, HasKeywordInFormListIntersectsRecordKeywordsWithListMembers) {
  const Value location = object("Base.esm", 0x801, "Location");
  const Value bare = object("Base.esm", 0x802, "Location");
  const Value hit = object("Base.esm", 0x830, "FormList");
  const Value miss = object("Base.esm", 0x831, "FormList");
  const Outcome shared = invoke("Form", "HasKeywordInFormList", location, {hit});
  ASSERT_TRUE(shared.ok);
  EXPECT_TRUE(shared.value.boolean);
  EXPECT_FALSE(invoke("Form", "HasKeywordInFormList", location, {miss}).value.boolean);
  EXPECT_FALSE(invoke("Form", "HasKeywordInFormList", bare, {hit}).value.boolean);
  const Outcome none = invoke("Form", "HasKeywordInFormList", location, {noneValue()});
  EXPECT_TRUE(none.ok);
  EXPECT_FALSE(none.value.boolean);
  const Outcome notAList = invoke("Form", "HasKeywordInFormList", location, {object("Base.esm", 0x810, "Keyword")});
  EXPECT_FALSE(notAList.ok);
  EXPECT_EQ(notAList.status, Status::HostError);
  const Outcome quest = invoke("Form", "HasKeywordInFormList", object("Base.esm", 0x820, "Quest"), {hit});
  EXPECT_FALSE(quest.ok);
  EXPECT_EQ(quest.status, Status::FunctionNotFound);
}

TEST_F(PureFormNatives, GlobalVariableReadsFltvAndKeepsWritesInTheSession) {
  const Value first = object("Base.esm", 0x840, "GlobalVariable");
  const Value other = object("Base.esm", 0x842, "GlobalVariable");
  const Outcome initial = invoke("GlobalVariable", "GetValue", first);
  ASSERT_TRUE(initial.ok);
  ASSERT_EQ(initial.value.type, ValueType::Float);
  EXPECT_FLOAT_EQ(initial.value.real, 2.5F);

  const Outcome written = invoke("GlobalVariable", "SetValue", first, {integerValue(7)});
  ASSERT_TRUE(written.ok);
  EXPECT_EQ(written.value.type, ValueType::None);
  EXPECT_FLOAT_EQ(invoke("GlobalVariable", "GetValue", first).value.real, 7.0F);
  EXPECT_TRUE(invoke("GlobalVariable", "SetValue", first, {floatValue(-1.25F)}).ok);
  EXPECT_FLOAT_EQ(invoke("GlobalVariable", "GetValue", first).value.real, -1.25F);
  EXPECT_FLOAT_EQ(invoke("GlobalVariable", "GetValue", other).value.real, 10.0F);

  natives_.clear();
  EXPECT_FLOAT_EQ(invoke("GlobalVariable", "GetValue", first).value.real, 2.5F);

  const Outcome badType = invoke("GlobalVariable", "SetValue", first, {stringValue("x")});
  EXPECT_FALSE(badType.ok);
  EXPECT_EQ(badType.status, Status::TypeMismatch);
  const Outcome noValue = invoke("GlobalVariable", "GetValue", object("Base.esm", 0x841, "GlobalVariable"));
  EXPECT_FALSE(noValue.ok);
  EXPECT_EQ(noValue.status, Status::HostError);
  const Value keyword = object("Base.esm", 0x810, "Keyword");
  const Outcome notGlobal = invoke("GlobalVariable", "SetValue", keyword, {floatValue(1.0F)});
  EXPECT_FALSE(notGlobal.ok);
  EXPECT_EQ(notGlobal.status, Status::HostError);
}

TEST_F(PureFormNatives, IsPluginInstalledComparesLoadedPluginNames) {
  const auto installed = [this](Value name) {
    return invoke("Game", "IsPluginInstalled", noneValue(), {std::move(name)});
  };
  EXPECT_TRUE(installed(stringValue("Base.esm")).value.boolean);
  EXPECT_TRUE(installed(stringValue("extra.ESL")).value.boolean);
  EXPECT_TRUE(installed(stringValue("Second.esp")).value.boolean);
  const Outcome missing = installed(stringValue("Missing.esp"));
  EXPECT_TRUE(missing.ok);
  EXPECT_FALSE(missing.value.boolean);
  EXPECT_FALSE(installed(stringValue("Base")).value.boolean);
  EXPECT_EQ(installed(integerValue(1)).status, Status::TypeMismatch);
}

TEST_F(PureFormNatives, RuntimeInstallsAndRemovesRecordBuiltIns) {
  const PexObject form = script("Form", "");
  const PexObject location = script("Location", "Form");
  const PexObject probe = script(
      "Probe", "",
      {method("Check", "Bool", {PexTypedName{"target", "Location"}, PexTypedName{"word", "Keyword"}},
              {PexTypedName{"::temp0", "Bool"}},
              {ins("callmethod", {operand(PexValueType::Identifier, "HasKeyword"),
                                  operand(PexValueType::Identifier, "target"),
                                  operand(PexValueType::Identifier, "::temp0"),
                                  operand(PexValueType::Identifier, "word")}),
               ins("return", {operand(PexValueType::Identifier, "::temp0")})})});
  Runtime runtime({&form, &location, &probe});
  EXPECT_EQ(runtime.nativeBinding("Location", "HasKeyword"), NativeBinding::None);
  runtime.setFormData(makeFormData());
  EXPECT_EQ(runtime.nativeBinding("Location", "HasKeyword"), NativeBinding::BuiltIn);
  EXPECT_EQ(runtime.nativeBinding("Location", "IsChild"), NativeBinding::BuiltIn);
  EXPECT_EQ(runtime.nativeBinding("GlobalVariable", "GetValue"), NativeBinding::BuiltIn);
  EXPECT_EQ(runtime.nativeBinding("Game", "IsPluginInstalled"), NativeBinding::BuiltIn);
  EXPECT_TRUE(runProbe(runtime, "Check",
                       {object("Base.esm", 0x801, "Location"), object("Base.esm", 0x810, "Keyword")})
                  .boolean);

  runtime.registerNative("Form", "IsChild", constantNative(1));
  EXPECT_EQ(runtime.nativeBinding("Location", "IsChild"), NativeBinding::Host);

  runtime.setFormData(FormData{});
  EXPECT_EQ(runtime.nativeBinding("Location", "HasKeyword"), NativeBinding::None);
  EXPECT_EQ(runtime.nativeBinding("Form", "GetFormID"), NativeBinding::None);
  EXPECT_EQ(runtime.nativeBinding("GlobalVariable", "SetValue"), NativeBinding::None);
  EXPECT_EQ(runtime.nativeBinding("Math", "abs"), NativeBinding::BuiltIn);
}

TEST_F(PureFormNatives, AttachedScriptCallsFormBuiltInOnSelf) {
  const PexObject form = script("Form", "");
  const PexObject quest = script(
      "QuestProbe", "Form",
      {method("Id", "Int", {}, {PexTypedName{"::temp0", "Int"}},
              {ins("callmethod", {operand(PexValueType::Identifier, "GetFormID"),
                                  operand(PexValueType::Identifier, "self"),
                                  operand(PexValueType::Identifier, "::temp0")}),
               ins("return", {operand(PexValueType::Identifier, "::temp0")})})});
  Runtime runtime({&form, &quest});
  runtime.setFormData(makeFormData());
  const auto attached = runtime.attachWithProperties("QuestProbe", OwnerId::forForm("000820:Base.esm"), {});
  ASSERT_TRUE(attached.instance.has_value());
  ASSERT_EQ(*attached.instance & kEngineHandleBit, 0u);
  handles_.emplace(*attached.instance, key("Base.esm", 0x820));
  ASSERT_EQ(runtime.initialize(*attached.instance), Status::Ok);
  Status status = Status::HostError;
  const std::uint64_t ticket = runtime.submitCall(*attached.instance, "Id", {}, status);
  ASSERT_EQ(status, Status::Ok);
  runtime.runStep(512);
  CallRecord record;
  ASSERT_TRUE(runtime.takeResult(ticket, true, record));
  EXPECT_EQ(record.state, CallState::Done) << record.detail;
  EXPECT_EQ(record.value.integer, 0x00000820);
}

TEST_F(PureFormNatives, CApiReportsBindingsAndInstallsFormData) {
  const std::string base = (root_ / "Base.esm").string();
  const char* paths[] = {base.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK);
  radicle_papyrus_runtime* runtime = nullptr;
  ASSERT_EQ(radicle_papyrus_runtime_create(nullptr, &runtime), RADICLE_STATUS_OK);

  EXPECT_EQ(radicle_papyrus_runtime_native_binding(runtime, "Math", "Floor"), RADICLE_PAPYRUS_NATIVE_BINDING_BUILT_IN);
  EXPECT_EQ(radicle_papyrus_runtime_native_binding(runtime, "Form", "GetFormID"), RADICLE_PAPYRUS_NATIVE_BINDING_NONE);
  EXPECT_EQ(radicle_papyrus_runtime_native_binding(nullptr, "Math", "Floor"), RADICLE_PAPYRUS_NATIVE_BINDING_NONE);

  radicle_papyrus_form_resolver resolver{};
  EXPECT_EQ(radicle_papyrus_runtime_set_form_data(runtime, env, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_papyrus_runtime_set_form_data(runtime, env, &resolver), RADICLE_STATUS_INVALID_ARGUMENT);
  resolver.struct_size = sizeof(resolver) - 1;
  EXPECT_EQ(radicle_papyrus_runtime_set_form_data(runtime, env, &resolver), RADICLE_STATUS_INVALID_ARGUMENT);
  resolver.struct_size = sizeof(resolver);
  ASSERT_EQ(radicle_papyrus_runtime_set_form_data(runtime, env, &resolver), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_papyrus_runtime_native_binding(runtime, "Form", "GetFormID"),
            RADICLE_PAPYRUS_NATIVE_BINDING_BUILT_IN);

  ASSERT_EQ(radicle_papyrus_runtime_register_native_ex(runtime, "Form", "GetFormID", RADICLE_PAPYRUS_NATIVE_ENGINE_OBJECT,
                                                       nullptr, 0),
            RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_papyrus_runtime_native_binding(runtime, "Form", "GetFormID"), RADICLE_PAPYRUS_NATIVE_BINDING_HOST);

  ASSERT_EQ(radicle_papyrus_runtime_set_form_data(runtime, nullptr, nullptr), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_papyrus_runtime_native_binding(runtime, "Location", "IsChild"),
            RADICLE_PAPYRUS_NATIVE_BINDING_NONE);
  radicle_papyrus_runtime_destroy(runtime);
  radicle_env_destroy(env);
}

struct ResolverState {
  std::map<std::uint64_t, std::pair<std::string, std::uint32_t>> forms;
  std::string plugin;
  int keyCalls{0};
  int objectCalls{0};
};

std::int32_t resolveFormKey(void* user, const radicle_papyrus_object* object, radicle_form_key* out_key) {
  auto* state = static_cast<ResolverState*>(user);
  state->keyCalls += 1;
  const auto found = state->forms.find(radicle_papyrus_object_handle(object));
  if (found == state->forms.end()) return 0;
  state->plugin = found->second.first;
  out_key->plugin = state->plugin.c_str();
  out_key->local_id = found->second.second;
  return 1;
}

std::int32_t resolveObject(void* user, const radicle_form_key* key, std::uint64_t* out_handle) {
  auto* state = static_cast<ResolverState*>(user);
  state->objectCalls += 1;
  for (const auto& [handle, form] : state->forms) {
    if (form.first == key->plugin && form.second == key->local_id) {
      *out_handle = handle;
      return 1;
    }
  }
  return 0;
}

std::int32_t resolveNothing(void*, const radicle_papyrus_object*, radicle_form_key*) { return 0; }

class PureFormCApi : public PureFormNatives {
protected:
  static constexpr std::uint64_t kHandleBase = RADICLE_PAPYRUS_ENGINE_HANDLE_BIT;

  void SetUp() override {
    PureFormNatives::SetUp();
    base_ = (root_ / "Base.esm").string();
    const char* paths[] = {base_.c_str()};
    ASSERT_EQ(radicle_env_load(paths, 1, &env_c_), RADICLE_STATUS_OK);
    ASSERT_EQ(radicle_papyrus_runtime_create(nullptr, &runtime_), RADICLE_STATUS_OK);
    for (const auto& [handle, local] : std::initializer_list<std::pair<std::uint64_t, std::uint32_t>>{
             {1, 0x801}, {2, 0x802}, {3, 0x803}, {4, 0x810}, {5, 0x811}}) {
      state_.forms[kHandleBase | handle] = {"Base.esm", local};
    }
    loadProbe();
    radicle_papyrus_status status = RADICLE_PAPYRUS_STATUS_INTERNAL_ERROR;
    ASSERT_EQ(radicle_papyrus_runtime_attach(runtime_, "Probe", RADICLE_PAPYRUS_OWNER_FORM, "000900:Probe.esp", "",
                                             &instance_),
              RADICLE_STATUS_OK);
    ASSERT_EQ(radicle_papyrus_runtime_initialize(runtime_, instance_, &status), RADICLE_STATUS_OK);
    ASSERT_EQ(status, RADICLE_PAPYRUS_STATUS_OK);
  }

  void TearDown() override {
    radicle_papyrus_runtime_destroy(runtime_);
    radicle_pex_destroy(pex_);
    radicle_env_destroy(env_c_);
    PureFormNatives::TearDown();
  }

  void loadProbe() {
    PexFile model;
    model.majorVersion = 3;
    model.minorVersion = 9;
    model.gameId = 2;
    model.sourceFileName = "Probe.psc";
    PexObject form = script("Form", "");
    PexObject location = script("Location", "Form");
    const PexValue self = operand(PexValueType::Identifier, "target");
    const PexValue temp = operand(PexValueType::Identifier, "::temp0");
    const PexValue word = operand(PexValueType::Identifier, "word");
    const std::vector<PexTypedName> target{PexTypedName{"target", "Location"}};
    PexObject probe = script(
        "Probe", "",
        {method("Id", "Int", target, {PexTypedName{"::temp0", "Int"}},
                {ins("callmethod", {operand(PexValueType::Identifier, "GetFormID"), self, temp}), ins("return", {temp})}),
         method("Kw", "Bool", {target[0], PexTypedName{"word", "Keyword"}}, {PexTypedName{"::temp0", "Bool"}},
                {ins("callmethod", {operand(PexValueType::Identifier, "HasKeyword"), self, temp, word}),
                 ins("return", {temp})}),
         method("Parent", "Location", target, {PexTypedName{"::temp0", "Location"}},
                {ins("callmethod", {operand(PexValueType::Identifier, "GetParent"), self, temp}),
                 ins("return", {temp})})});
    for (PexObject* object : {&form, &location, &probe}) object->autoStateName = "";
    model.objects = {form, location, probe};
    model.rebuildStringTable();
    const std::vector<std::uint8_t> bytes = model.toBytes();
    ASSERT_EQ(radicle_pex_parse(bytes.data(), bytes.size(), &pex_), RADICLE_STATUS_OK);
    ASSERT_EQ(radicle_papyrus_runtime_add_pex(runtime_, pex_), RADICLE_STATUS_OK);
  }

  void install(radicle_papyrus_form_resolver resolver) {
    resolver.struct_size = sizeof(resolver);
    resolver.user = &state_;
    ASSERT_EQ(radicle_papyrus_runtime_set_form_data(runtime_, env_c_, &resolver), RADICLE_STATUS_OK);
  }

  void installFull() {
    radicle_papyrus_form_resolver resolver{};
    resolver.form_key_of = &resolveFormKey;
    resolver.object_for = &resolveObject;
    install(resolver);
  }

  struct Answer {
    radicle_papyrus_call_info info{sizeof(radicle_papyrus_call_info), RADICLE_PAPYRUS_CALL_PENDING,
                                   RADICLE_PAPYRUS_STATUS_OK, 0};
    radicle_papyrus_value* value{nullptr};
    ~Answer() { radicle_papyrus_value_destroy(value); }
  };

  radicle_papyrus_value* handleValue(std::uint64_t index) {
    radicle_papyrus_value* value = nullptr;
    EXPECT_EQ(radicle_papyrus_value_object(kHandleBase | index, index >= 4 ? "Keyword" : "Location", "", &value),
              RADICLE_STATUS_OK);
    return value;
  }

  void run(const char* function, std::vector<std::uint64_t> handles, Answer& answer) {
    std::vector<radicle_papyrus_value*> args;
    for (const std::uint64_t index : handles) args.push_back(handleValue(index));
    std::vector<const radicle_papyrus_value*> view(args.begin(), args.end());
    std::uint64_t ticket = 0;
    radicle_papyrus_status status = RADICLE_PAPYRUS_STATUS_INTERNAL_ERROR;
    ASSERT_EQ(radicle_papyrus_runtime_call_function(runtime_, instance_, function, view.data(), view.size(), &ticket,
                                                    &status),
              RADICLE_STATUS_OK);
    for (radicle_papyrus_value* arg : args) radicle_papyrus_value_destroy(arg);
    ASSERT_NE(ticket, 0u);
    radicle_papyrus_step_result step{};
    ASSERT_EQ(radicle_papyrus_runtime_step(runtime_, 512, &step), RADICLE_STATUS_OK);
    ASSERT_EQ(radicle_papyrus_runtime_call_result(runtime_, ticket, 1, &answer.info, &answer.value), RADICLE_STATUS_OK);
  }

  void expectHostError(const char* function, std::vector<std::uint64_t> handles) {
    Answer answer;
    run(function, std::move(handles), answer);
    EXPECT_EQ(answer.info.state, RADICLE_PAPYRUS_CALL_FAILED) << function;
    EXPECT_EQ(answer.info.status, RADICLE_PAPYRUS_STATUS_HOST_ERROR) << function;
  }

  std::string base_;
  radicle_env* env_c_{nullptr};
  radicle_papyrus_runtime* runtime_{nullptr};
  radicle_pex* pex_{nullptr};
  std::uint64_t instance_{0};
  ResolverState state_;
};

TEST_F(PureFormCApi, ResolverCallbacksDriveKeyAndHandleLookups) {
  installFull();
  Answer id;
  run("Id", {1}, id);
  ASSERT_EQ(id.info.state, RADICLE_PAPYRUS_CALL_DONE);
  EXPECT_EQ(radicle_papyrus_value_int_of(id.value), 0x801);
  Answer yes;
  run("Kw", {1, 4}, yes);
  ASSERT_EQ(yes.info.state, RADICLE_PAPYRUS_CALL_DONE);
  EXPECT_EQ(radicle_papyrus_value_bool_of(yes.value), 1);
  Answer no;
  run("Kw", {1, 5}, no);
  ASSERT_EQ(no.info.state, RADICLE_PAPYRUS_CALL_DONE);
  EXPECT_EQ(radicle_papyrus_value_bool_of(no.value), 0);
  EXPECT_GT(state_.keyCalls, 0);

  Answer parent;
  state_.objectCalls = 0;
  run("Parent", {3}, parent);
  ASSERT_EQ(parent.info.state, RADICLE_PAPYRUS_CALL_DONE);
  ASSERT_EQ(radicle_papyrus_value_kind_of(parent.value), RADICLE_PAPYRUS_VALUE_OBJECT);
  EXPECT_EQ(radicle_papyrus_value_object_handle(parent.value), kHandleBase | 2);
  EXPECT_EQ(state_.objectCalls, 1);

  Answer top;
  run("Parent", {1}, top);
  ASSERT_EQ(top.info.state, RADICLE_PAPYRUS_CALL_DONE);
  EXPECT_EQ(radicle_papyrus_value_kind_of(top.value), RADICLE_PAPYRUS_VALUE_NONE);
}

TEST_F(PureFormCApi, UnansweredCallbacksFailTheCallWithoutCrashing) {
  radicle_papyrus_form_resolver refusing{};
  refusing.form_key_of = &resolveNothing;
  refusing.object_for = &resolveObject;
  install(refusing);
  expectHostError("Id", {1});
  expectHostError("Kw", {1, 4});
  expectHostError("Parent", {3});

  radicle_papyrus_form_resolver missingKey{};
  missingKey.object_for = &resolveObject;
  install(missingKey);
  expectHostError("Id", {1});
  expectHostError("Kw", {1, 4});

  radicle_papyrus_form_resolver missingObject{};
  missingObject.form_key_of = &resolveFormKey;
  install(missingObject);
  expectHostError("Parent", {3});
  Answer top;
  run("Parent", {1}, top);
  ASSERT_EQ(top.info.state, RADICLE_PAPYRUS_CALL_DONE);
  EXPECT_EQ(radicle_papyrus_value_kind_of(top.value), RADICLE_PAPYRUS_VALUE_NONE);

  state_.forms.erase(kHandleBase | 2);
  installFull();
  state_.objectCalls = 0;
  expectHostError("Parent", {3});
  EXPECT_EQ(state_.objectCalls, 1);
}

}  // namespace
