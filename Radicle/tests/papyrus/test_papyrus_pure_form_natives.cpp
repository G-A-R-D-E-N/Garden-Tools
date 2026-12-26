#include "pure_natives_fixtures.hpp"

namespace {

using namespace fo4::pure_natives_fixtures;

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

TEST_F(PureFormNatives, GoldValueAndWeightReadTheRecordSchemaRows) {
  const Value misc = object("Base.esm", 0x850, "MiscObject");
  const Outcome gold = invoke("Form", "GetGoldValue", misc);
  ASSERT_TRUE(gold.ok);
  ASSERT_EQ(gold.value.type, ValueType::Integer);
  EXPECT_EQ(gold.value.integer, 75);
  const Outcome weight = invoke("Form", "GetWeight", misc);
  ASSERT_TRUE(weight.ok);
  ASSERT_EQ(weight.value.type, ValueType::Float);
  EXPECT_FLOAT_EQ(weight.value.real, 1.5F);

  const Value armor = object("Base.esm", 0x853, "Armor");
  EXPECT_EQ(invoke("Form", "GetGoldValue", armor).value.integer, -120);
  EXPECT_FLOAT_EQ(invoke("Form", "GetWeight", armor).value.real, 3.25F);

  const Value container = object("Base.esm", 0x854, "Container");
  EXPECT_FLOAT_EQ(invoke("Form", "GetWeight", container).value.real, 7.25F);
  const Outcome noValueRow = invoke("Form", "GetGoldValue", container);
  EXPECT_FALSE(noValueRow.ok);
  EXPECT_EQ(noValueRow.status, Status::FunctionNotFound);
}

TEST_F(PureFormNatives, GoldValueAndWeightDeclineOrFailWhenTheRecordCannotAnswer) {
  const Value truncated = object("Base.esm", 0x851, "MiscObject");
  const Outcome shortGold = invoke("Form", "GetGoldValue", truncated);
  EXPECT_FALSE(shortGold.ok);
  EXPECT_EQ(shortGold.status, Status::HostError);
  EXPECT_EQ(invoke("Form", "GetWeight", truncated).status, Status::HostError);
  const Value bare = object("Base.esm", 0x852, "MiscObject");
  EXPECT_EQ(invoke("Form", "GetGoldValue", bare).status, Status::HostError);
  EXPECT_FALSE(invoke("Form", "GetWeight", bare).ok);
  for (const char* function : {"GetGoldValue", "GetWeight"}) {
    EXPECT_EQ(invoke("Form", function, object("Base.esm", 0x840, "GlobalVariable")).status, Status::FunctionNotFound)
        << function;
    EXPECT_EQ(invoke("Form", function, object("Base.esm", 0x820, "Quest")).status, Status::FunctionNotFound)
        << function;
    EXPECT_EQ(invoke("Form", function, object("Base.esm", 0x810, "Keyword")).status, Status::FunctionNotFound)
        << function;
    EXPECT_EQ(invoke("Form", function, objectValue(kEngineHandleBit | 999, "Form", "")).status, Status::HostError)
        << function;
    const Outcome withArgument = invoke("Form", function, object("Base.esm", 0x850, "MiscObject"), {integerValue(1)});
    EXPECT_FALSE(withArgument.ok) << function;
    EXPECT_EQ(withArgument.status, Status::ArgumentCountMismatch) << function;
  }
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
  EXPECT_EQ(runtime.nativeBinding("Location", "GetGoldValue"), NativeBinding::BuiltIn);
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

}  // namespace
