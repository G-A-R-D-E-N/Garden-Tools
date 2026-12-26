#include <gtest/gtest.h>
#include "fo4/papyrus/runtime.hpp"
#include "papyrus_test_helpers.hpp"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using fo4::papyrus::CallRecord;
using fo4::papyrus::CallState;
using fo4::papyrus::ClockSource;
using fo4::papyrus::InstanceId;
using fo4::papyrus::Lifecycle;
using fo4::papyrus::EngineObjectHooks;
using fo4::papyrus::NativeCall;
using fo4::papyrus::NativeRegistration;
using fo4::papyrus::NativeResult;
using fo4::papyrus::ObjectRef;
using fo4::papyrus::kEngineHandleBit;
using fo4::papyrus::NativeTargetKind;
using fo4::papyrus::OnInitArrivalPolicy;
using fo4::papyrus::OwnerId;
using fo4::papyrus::OwnerRegistry;
using fo4::papyrus::OverrideResult;
using fo4::papyrus::RegistrationRegistry;
using fo4::papyrus::Runtime;
using fo4::papyrus::SchedulerStepResult;
using fo4::papyrus::ScriptRegistration;
using fo4::papyrus::Status;
using fo4::papyrus::Value;
using fo4::pex::PexFile;
using fo4::pex::PexFunction;
using fo4::pex::PexInstruction;
using fo4::pex::PexObject;
using fo4::pex::PexProperty;
using fo4::pex::PexState;
using fo4::pex::PexTypedName;
using fo4::pex::PexValue;
using fo4::pex::PexValueType;
using fo4::pex::PexVariable;
using fo4::papyrus_test_helpers::RuntimeTest;
using fo4::papyrus_test_helpers::opcodeOf;
using fo4::papyrus_test_helpers::ins;
using fo4::papyrus_test_helpers::id;
using fo4::papyrus_test_helpers::number;
using fo4::papyrus_test_helpers::literal;
using fo4::papyrus_test_helpers::state;
using fo4::papyrus_test_helpers::method;
using fo4::papyrus_test_helpers::script;

TEST_F(RuntimeTest, UntypedEngineHandleFromInstanceNativeStoresIntoTypedLocal) {
  PexFunction run = method("Run", "Form", {PexTypedName{"target", "Var"}},
                           {ins("callmethod", {literal("Pick"), id("target"), id("temp0")}),
                            ins("return", {id("temp0")})});
  run.locals = {PexTypedName{"temp0", "Form"}};
  addScript(script("Mod", {state("", {run})}));
  buildRuntime();
  runtime().registerNative("Widget", "Pick",
                           NativeRegistration{NativeTargetKind::EngineObject, "", {}, false, {},
                                              [](const NativeCall&, NativeResult& result) {
                                                result.value = fo4::papyrus::objectValue(kEngineHandleBit | 6, "", "");
                                                return true;
                                              }});
  const auto instance = runtime().attach("Mod", OwnerId::forForm("000819:Mod.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  Status status = Status::HostError;
  const std::uint64_t ticket = runtime().submitCall(
      *instance, "Run", {fo4::papyrus::objectValue(kEngineHandleBit | 5, "Widget", "")}, status);
  ASSERT_EQ(status, Status::Ok);
  runtime().runStep(512);
  CallRecord record;
  ASSERT_TRUE(runtime().takeResult(ticket, false, record));
  EXPECT_EQ(record.state, CallState::Done);
  EXPECT_EQ(record.status, Status::Ok);
  ASSERT_EQ(record.value.type, fo4::papyrus::ValueType::Object);
  ASSERT_NE(record.value.object, nullptr);
  EXPECT_EQ(record.value.object->handle, kEngineHandleBit | 6);
}

TEST_F(RuntimeTest, EngineHandleWithOtherTypeStillMismatchesDeclaredType) {
  PexFunction run = method("Run", "None", {},
                           {ins("callstatic", {literal("PerkSource"), literal("Get"), id("temp0")}),
                            ins("return", {id("::NoneVar")})});
  run.locals = {PexTypedName{"temp0", "Gadget"}};
  addScript(script("Widget", {}));
  addScript(script("Gadget", {}));
  addScript(script("Mod", {state("", {run})}));
  buildRuntime();
  runtime().registerNative("PerkSource", "Get",
                           NativeRegistration{NativeTargetKind::Static, "",
                                              [](const Value&, const std::vector<Value>&, Value& out, Status&) {
                                                out = fo4::papyrus::objectValue(kEngineHandleBit | 5, "Widget", "");
                                                return true;
                                              },
                                              false,
                                              {}, {}});
  const auto instance = runtime().attach("Mod", OwnerId::forForm("000820:Mod.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  Status status = Status::HostError;
  const std::uint64_t ticket = runtime().submitCall(*instance, "Run", {}, status);
  ASSERT_EQ(status, Status::Ok);
  runtime().runStep(512);
  CallRecord record;
  ASSERT_TRUE(runtime().takeResult(ticket, false, record));
  EXPECT_EQ(record.state, CallState::Failed);
  EXPECT_EQ(record.status, Status::TypeMismatch);
}

TEST_F(RuntimeTest, NonEngineObjectOfUnrelatedTypeStillMismatchesDeclaredType) {
  PexFunction run = method("Run", "None", {},
                           {ins("callstatic", {literal("PerkSource"), literal("Get"), id("temp0")}),
                            ins("return", {id("::NoneVar")})});
  run.locals = {PexTypedName{"temp0", "Form"}};
  addScript(script("Other", {}));
  addScript(script("Mod", {state("", {run})}));
  buildRuntime();
  runtime().registerNative("PerkSource", "Get",
                           NativeRegistration{NativeTargetKind::Static, "",
                                              [](const Value&, const std::vector<Value>&, Value& out, Status&) {
                                                out = fo4::papyrus::objectValue(5, "Other", "");
                                                return true;
                                              },
                                              false,
                                              {}, {}});
  const auto instance = runtime().attach("Mod", OwnerId::forForm("000821:Mod.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  Status status = Status::HostError;
  const std::uint64_t ticket = runtime().submitCall(*instance, "Run", {}, status);
  ASSERT_EQ(status, Status::Ok);
  runtime().runStep(512);
  CallRecord record;
  ASSERT_TRUE(runtime().takeResult(ticket, false, record));
  EXPECT_EQ(record.state, CallState::Failed);
  EXPECT_EQ(record.status, Status::TypeMismatch);
}

TEST_F(RuntimeTest, UntypedEngineHandleIsOperatorStaysStrict) {
  PexFunction probe = method("Probe", "Bool", {PexTypedName{"target", "Var"}},
                             {ins("is", {id("temp0"), id("target"), literal("Form")}),
                              ins("return", {id("temp0")})});
  probe.locals = {PexTypedName{"temp0", "Bool"}};
  addScript(script("Mod", {state("", {probe})}));
  buildRuntime();
  const auto instance = runtime().attach("Mod", OwnerId::forForm("000822:Mod.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  Status status = Status::HostError;
  const std::uint64_t ticket =
      runtime().submitCall(*instance, "Probe", {fo4::papyrus::objectValue(kEngineHandleBit | 5, "", "")}, status);
  ASSERT_EQ(status, Status::Ok);
  runtime().runStep(512);
  CallRecord record;
  ASSERT_TRUE(runtime().takeResult(ticket, false, record));
  EXPECT_EQ(record.state, CallState::Done);
  EXPECT_EQ(record.status, Status::Ok);
  ASSERT_EQ(record.value.type, fo4::papyrus::ValueType::Bool);
  EXPECT_FALSE(record.value.boolean);
}

TEST_F(RuntimeTest, NativeStartsWaitAtCallTime) {
  addScript(script("Actor", {state("", {method("Early", "None", {},
                                               {ins("callstatic", {literal("Waiter"), literal("Wait"), id("result"), number(1)}),
                                                ins("callstatic", {literal("Hook"), literal("Hit"), id("::nonevar"), id("result")}),
                                                ins("return", {id("::NoneVar")})}),
                                       method("Late", "None", {},
                                              {ins("callstatic", {literal("Waiter"), literal("Wait"), id("result"), number(0)}),
                                               ins("callstatic", {literal("Hook"), literal("Hit"), id("::nonevar"), id("result")}),
                                               ins("return", {id("::NoneVar")})})})}));
  buildRuntime();
  int received = 0;
  std::uint64_t lateToken = 0;
  runtime().registerNative("Waiter", "Wait",
                           NativeRegistration{NativeTargetKind::Static, "", {}, false, {},
                                              [this, &lateToken](const NativeCall& call, NativeResult& result) {
                                                const std::uint64_t token = runtime().beginWait();
                                                if (!call.args.empty() && call.args[0].integer == 1) {
                                                  runtime().completeLatent(token, fo4::papyrus::integerValue(42));
                                                } else {
                                                  lateToken = token;
                                                }
                                                result.latentToken = token;
                                                return true;
                                              }});
  runtime().registerNative("Hook", "Hit",
                           NativeRegistration{NativeTargetKind::Static, "",
                                              [&received](const Value&, const std::vector<Value>& args, Value& out,
                                                          Status&) {
                                                if (!args.empty() && args[0].type == fo4::papyrus::ValueType::Integer) {
                                                  received = args[0].integer;
                                                }
                                                out = fo4::papyrus::noneValue();
                                                return true;
                                              },
                                              false,
                                              {}, {}});
  const auto instance = runtime().attach("Actor", OwnerId::forForm("000813:Actor.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);

  EXPECT_EQ(runtime().sendEvent(*instance, "Early"), Status::Ok);
  runtime().runStep(512);
  EXPECT_EQ(runtime().waitingCount(), 1u);
  runtime().runStep(512);
  EXPECT_EQ(runtime().waitingCount(), 0u);
  EXPECT_EQ(received, 42);

  received = 0;
  EXPECT_EQ(runtime().sendEvent(*instance, "Late"), Status::Ok);
  runtime().runStep(512);
  EXPECT_EQ(runtime().waitingCount(), 1u);
  EXPECT_EQ(received, 0);
  EXPECT_TRUE(runtime().completeLatent(lateToken, fo4::papyrus::integerValue(7)));
  runtime().runStep(512);
  EXPECT_EQ(runtime().waitingCount(), 0u);
  EXPECT_EQ(received, 7);
}

TEST_F(RuntimeTest, EngineObjectPropertyGetSet) {
  addScript(script("Mod", {state("", {method("Read", "None", {PexTypedName{"target", "Var"}},
                                              {ins("propget", {literal("Health"), id("target"), id("result")}),
                                               ins("callstatic", {literal("Hook"), literal("Hit"), id("::nonevar"), id("result")}),
                                               ins("return", {id("::NoneVar")})}),
                                       method("Write", "None", {PexTypedName{"target", "Var"}},
                                              {ins("propset", {literal("Health"), id("target"), number(9)}),
                                               ins("return", {id("::NoneVar")})})})}));
  buildRuntime();
  int received = 0;
  std::uint64_t getHandle = 0;
  std::int32_t stored = 0;
  runtime().registerNative("Hook", "Hit",
                           NativeRegistration{NativeTargetKind::Static, "",
                                              [&received](const Value&, const std::vector<Value>& args, Value& out,
                                                          Status&) {
                                                if (!args.empty() && args[0].type == fo4::papyrus::ValueType::Integer) {
                                                  received = args[0].integer;
                                                }
                                                out = fo4::papyrus::noneValue();
                                                return true;
                                              },
                                              false,
                                              {}, {}});
  EngineObjectHooks hooks;
  hooks.get = [&getHandle](const ObjectRef& object, const std::string&, Value& out, Status&) {
    getHandle = object.handle;
    out = fo4::papyrus::integerValue(77);
    return true;
  };
  hooks.set = [&stored](const ObjectRef&, const std::string&, const Value& value, Status&) {
    stored = value.integer;
    return true;
  };
  runtime().setEngineObjectHooks(hooks);
  const auto instance = runtime().attach("Mod", OwnerId::forForm("000814:Mod.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  const Value engine = fo4::papyrus::objectValue(kEngineHandleBit | 9, "Widget", "");

  EXPECT_EQ(runtime().sendEvent(*instance, "Read", {engine}), Status::Ok);
  runtime().runStep(512);
  EXPECT_EQ(getHandle, kEngineHandleBit | 9);
  EXPECT_EQ(received, 77);

  EXPECT_EQ(runtime().sendEvent(*instance, "Write", {engine}), Status::Ok);
  runtime().runStep(512);
  EXPECT_EQ(stored, 9);
}

TEST_F(RuntimeTest, HandleCollisionDoesNotReadAnInstance) {
  addScript(script("Actor", {}));
  addScript(script("Probe", {state("", {method("Poke", "None", {PexTypedName{"target", "Var"}},
                                               {ins("callmethod", {literal("GotoState"), id("target"), id("::nonevar"), literal("Alert")}),
                                                ins("return", {id("::NoneVar")})})})}));
  buildRuntime();
  const auto actor = runtime().attach("Actor", OwnerId::forForm("000815:Actor.esp"));
  const auto probe = runtime().attach("Probe", OwnerId::forForm("000816:Probe.esp"));
  ASSERT_TRUE(actor.has_value());
  ASSERT_TRUE(probe.has_value());
  ASSERT_EQ(runtime().initialize(*actor), Status::Ok);
  ASSERT_EQ(runtime().initialize(*probe), Status::Ok);
  EXPECT_EQ(runtime().sendEvent(*probe, "Poke", {fo4::papyrus::objectValue(*actor, "Probe", "")}), Status::Ok);
  runtime().runStep(512);
  EXPECT_EQ(runtime().instanceState(*actor), "");
}

TEST_F(RuntimeTest, ReturnValueCapturedAfterStep) {
  addScript(script("Actor", {state("", {method("OnInit", "None", {}, {ins("return", {id("::NoneVar")})}),
                                        method("Give", "Int", {}, {ins("return", {number(41)})})})}));
  buildRuntime();
  const auto instance = runtime().attach("Actor", OwnerId::forForm("000820:Actor.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  Status status = Status::HostError;
  const std::uint64_t ticket = runtime().submitCall(*instance, "Give", {}, status);
  ASSERT_EQ(status, Status::Ok);
  ASSERT_NE(ticket, 0u);
  CallRecord record;
  ASSERT_TRUE(runtime().takeResult(ticket, false, record));
  EXPECT_EQ(record.state, CallState::Pending);
  runtime().runStep(512);
  ASSERT_TRUE(runtime().takeResult(ticket, false, record));
  EXPECT_EQ(record.state, CallState::Done);
  EXPECT_EQ(record.status, Status::Ok);
  ASSERT_EQ(record.value.type, fo4::papyrus::ValueType::Integer);
  EXPECT_EQ(record.value.integer, 41);
  EXPECT_GT(record.instructions, 0u);
  ASSERT_TRUE(runtime().takeResult(ticket, true, record));
  EXPECT_FALSE(runtime().takeResult(ticket, false, record));
}

TEST_F(RuntimeTest, ResultSurvivesLatentWait) {
  addScript(script("Actor", {state("", {method("OnInit", "None", {}, {ins("return", {id("::NoneVar")})}),
                                        method("Run", "Int", {},
                                               {ins("callstatic", {literal("Waiter"), literal("Wait"), id("result")}),
                                                ins("return", {number(13)})})})}));
  buildRuntime();
  runtime().registerNative(
      "Waiter", "Wait",
      NativeRegistration{NativeTargetKind::Static, "", {},
                         true,
                         [](const std::vector<Value>&, Status&) { return std::uint64_t{7}; }, {}});
  const auto instance = runtime().attach("Actor", OwnerId::forForm("000821:Actor.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  Status status = Status::HostError;
  const std::uint64_t ticket = runtime().submitCall(*instance, "Run", {}, status);
  ASSERT_EQ(status, Status::Ok);
  runtime().runStep(512);
  CallRecord record;
  ASSERT_TRUE(runtime().takeResult(ticket, false, record));
  EXPECT_EQ(record.state, CallState::Waiting);
  EXPECT_TRUE(runtime().completeLatent(7, fo4::papyrus::integerValue(42)));
  runtime().runStep(512);
  ASSERT_TRUE(runtime().takeResult(ticket, false, record));
  EXPECT_EQ(record.state, CallState::Done);
  ASSERT_EQ(record.value.type, fo4::papyrus::ValueType::Integer);
  EXPECT_EQ(record.value.integer, 13);
}

TEST_F(RuntimeTest, QueuedDuringOnInitKeepsTicket) {
  addScript(script("Actor", {state("", {method("OnInit", "None", {},
                                               {ins("callstatic", {literal("Hook"), literal("Arrive"), id("::nonevar")}),
                                                ins("return", {id("::NoneVar")})}),
                                        method("Ping", "Int", {}, {ins("return", {number(5)})})})}));
  buildRuntime();
  Runtime* rt = &runtime();
  const auto instance = rt->attach("Actor", OwnerId::forForm("000822:Actor.esp"));
  ASSERT_TRUE(instance.has_value());
  const InstanceId self = *instance;
  std::uint64_t queued = 0;
  Status queuedStatus = Status::HostError;
  rt->registerNative("Hook", "Arrive",
                     NativeRegistration{NativeTargetKind::Static, "",
                                        [&](const Value&, const std::vector<Value>&, Value& out, Status&) {
                                          queued = rt->submitCall(self, "Ping", {}, queuedStatus);
                                          out = fo4::papyrus::noneValue();
                                          return true;
                                        },
                                        false,
                                        {}, {}});
  rt->setOnInitArrivalPolicy(OnInitArrivalPolicy::QueueAsApproximation);
  ASSERT_EQ(rt->initialize(self), Status::Ok);
  EXPECT_EQ(queuedStatus, Status::Ok);
  ASSERT_NE(queued, 0u);
  CallRecord record;
  ASSERT_TRUE(rt->takeResult(queued, false, record));
  EXPECT_EQ(record.state, CallState::Pending);
  rt->runStep(512);
  ASSERT_TRUE(rt->takeResult(queued, false, record));
  EXPECT_EQ(record.state, CallState::Done);
  ASSERT_EQ(record.value.type, fo4::papyrus::ValueType::Integer);
  EXPECT_EQ(record.value.integer, 5);
}

TEST_F(RuntimeTest, OverrideHandledResultHasValue) {
  addScript(script("Actor", {state("", {method("OnInit", "None", {}, {ins("return", {id("::NoneVar")})}),
                                        method("Ping", "Int", {}, {ins("return", {number(1)})})})}));
  buildRuntime();
  const auto instance = runtime().attach("Actor", OwnerId::forForm("000823:Actor.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  runtime().registerOverride("Actor", "Ping", -1,
                             [](const Value&, const std::string&, const std::vector<Value>&) {
                               return OverrideResult::handled(fo4::papyrus::integerValue(99));
                             });
  Status status = Status::HostError;
  const std::uint64_t ticket = runtime().submitCall(*instance, "Ping", {}, status);
  EXPECT_EQ(status, Status::Ok);
  ASSERT_NE(ticket, 0u);
  CallRecord record;
  ASSERT_TRUE(runtime().takeResult(ticket, true, record));
  EXPECT_EQ(record.state, CallState::Done);
  ASSERT_EQ(record.value.type, fo4::papyrus::ValueType::Integer);
  EXPECT_EQ(record.value.integer, 99);
  EXPECT_EQ(runtime().readyCount(), 0u);
}

class EngineCastTest : public RuntimeTest {
 protected:
  void SetUp() override {
    PexObject counter = script("Counter", {state("", {method("OnInit", "None", {}, {ins("return", {id("::NoneVar")})}),
                                                      bump()})});
    PexVariable total;
    total.name = "total";
    total.type = "Int";
    total.defaultValue = number(0);
    PexVariable limit;
    limit.name = "::Limit_var";
    limit.type = "Int";
    limit.defaultValue = number(7);
    PexVariable items;
    items.name = "::Items_var";
    items.type = "Int[]";
    counter.variables = {total, limit, items};
    PexProperty limitProperty;
    limitProperty.name = "Limit";
    limitProperty.type = "Int";
    limitProperty.flags = 0x05;
    limitProperty.autoVarName = "::Limit_var";
    PexProperty itemsProperty;
    itemsProperty.name = "Items";
    itemsProperty.type = "Int[]";
    itemsProperty.flags = 0x05;
    itemsProperty.autoVarName = "::Items_var";
    counter.properties = {limitProperty, itemsProperty};
    addScript(std::move(counter));
    addScript(script("Other", {state("", {method("OnInit", "None", {}, {ins("return", {id("::NoneVar")})})})}));
    PexFunction run = method("Run", "Int", {PexTypedName{"target", "Var"}},
                             {ins("cast", {id("temp0"), id("target")}),
                              ins("callmethod", {literal("Bump"), id("temp0"), id("temp1")}),
                              ins("return", {id("temp1")})});
    run.locals = {PexTypedName{"temp0", "Counter"}, PexTypedName{"temp1", "Int"}};
    PexFunction limitOf = method("LimitOf", "Int", {PexTypedName{"target", "Var"}},
                                 {ins("cast", {id("temp0"), id("target")}),
                                  ins("propget", {literal("Limit"), id("temp0"), id("temp1")}),
                                  ins("return", {id("temp1")})});
    limitOf.locals = {PexTypedName{"temp0", "Counter"}, PexTypedName{"temp1", "Int"}};
    PexFunction itemsOf = method("ItemsOf", "Int", {PexTypedName{"target", "Var"}},
                                 {ins("cast", {id("temp0"), id("target")}),
                                  ins("propget", {literal("Items"), id("temp0"), id("temp1")}),
                                  ins("array_add", {id("temp1"), number(1), number(1)}),
                                  ins("propget", {literal("Items"), id("temp0"), id("temp2")}),
                                  ins("array_length", {id("temp3"), id("temp2")}),
                                  ins("return", {id("temp3")})});
    itemsOf.locals = {PexTypedName{"temp0", "Counter"}, PexTypedName{"temp1", "Int[]"},
                      PexTypedName{"temp2", "Int[]"}, PexTypedName{"temp3", "Int"}};
    addScript(script("Mod", {state("", {method("OnInit", "None", {}, {ins("return", {id("::NoneVar")})}), run, limitOf,
                                        itemsOf})}));
    buildRuntime();
    mod_ = *runtime().attach("Mod", OwnerId::forForm("000830:Mod.esp"));
    counter_ = *runtime().attach("Counter", OwnerId::forForm("000831:Mod.esp"));
    other_ = *runtime().attach("Other", OwnerId::forForm("000832:Mod.esp"));
    runtime().initialize(mod_);
    runtime().initialize(counter_);
    runtime().initialize(other_);
  }

  static PexFunction bump() {
    PexFunction function = method("Bump", "Int", {},
                                  {ins("iadd", {id("temp0"), id("total"), number(1)}),
                                   ins("assign", {id("total"), id("temp0")}), ins("return", {id("total")})});
    function.locals = {PexTypedName{"temp0", "Int"}};
    return function;
  }

  void hook(std::function<bool(const ObjectRef&, const std::string&, std::uint64_t&)> cast) {
    runtime().setEngineCastHook(std::move(cast));
  }

  CallRecord run(const Value& target, const char* function = "Run") {
    Status status = Status::HostError;
    const std::uint64_t ticket = runtime().submitCall(mod_, function, {target}, status);
    EXPECT_EQ(status, Status::Ok);
    runtime().runStep(512);
    CallRecord record;
    EXPECT_TRUE(runtime().takeResult(ticket, false, record));
    return record;
  }

  InstanceId mod_{0};
  InstanceId counter_{0};
  InstanceId other_{0};
};

TEST_F(EngineCastTest, ACastOnAnEngineHandleRunsTheAttachedScriptWithItsVariables) {
  std::string asked;
  hook([&](const ObjectRef& object, const std::string& target, std::uint64_t& instance) {
    asked = target;
    EXPECT_EQ(object.handle, kEngineHandleBit | 7);
    instance = counter_;
    return true;
  });
  const Value quest = fo4::papyrus::objectValue(kEngineHandleBit | 7, "", "");
  CallRecord first = run(quest);
  EXPECT_EQ(first.state, CallState::Done);
  EXPECT_EQ(first.status, Status::Ok);
  EXPECT_EQ(first.value.integer, 1);
  EXPECT_EQ(run(quest).value.integer, 2);
  EXPECT_EQ(asked, "Counter");
}

TEST_F(EngineCastTest, AQuestFragmentInstanceCastResolvesItsSiblingScript) {
  bool asked = false;
  hook([&](const ObjectRef& object, const std::string& target, std::uint64_t& instance) {
    asked = true;
    EXPECT_EQ(object.handle, other_);
    EXPECT_EQ(target, "Counter");
    instance = counter_;
    return true;
  });
  const CallRecord record = run(fo4::papyrus::objectValue(other_, "Other", ""));
  EXPECT_TRUE(asked);
  EXPECT_EQ(record.state, CallState::Done);
  EXPECT_EQ(record.status, Status::Ok);
  EXPECT_EQ(record.value.integer, 1);
}

TEST_F(EngineCastTest, AnAutoPropertyNeverWrittenReadsItsDeclaredDefaultOnTheCastInstance) {
  hook([&](const ObjectRef&, const std::string&, std::uint64_t& instance) {
    instance = counter_;
    return true;
  });
  const CallRecord record = run(fo4::papyrus::objectValue(kEngineHandleBit | 7, "", ""), "LimitOf");
  EXPECT_EQ(record.status, Status::Ok);
  EXPECT_EQ(record.value.integer, 7);
}

TEST_F(EngineCastTest, AnAutoPropertyArrayNeverWrittenIsCreatedEmptyAndKeepsItsAdds) {
  hook([&](const ObjectRef&, const std::string&, std::uint64_t& instance) {
    instance = counter_;
    return true;
  });
  const CallRecord record = run(fo4::papyrus::objectValue(kEngineHandleBit | 7, "", ""), "ItemsOf");
  EXPECT_EQ(record.status, Status::Ok);
  EXPECT_EQ(record.value.integer, 1);
}

TEST_F(EngineCastTest, ATypedEngineHandleOfAnotherTypeAlsoResolves) {
  hook([&](const ObjectRef&, const std::string&, std::uint64_t& instance) {
    instance = counter_;
    return true;
  });
  EXPECT_EQ(run(fo4::papyrus::objectValue(kEngineHandleBit | 7, "Quest", "")).value.integer, 1);
}

TEST_F(EngineCastTest, AnEngineHandleAlreadyTypedAsTheScriptStillResolvesToTheInstance) {
  hook([&](const ObjectRef&, const std::string&, std::uint64_t& instance) {
    instance = counter_;
    return true;
  });
  const Value typed = fo4::papyrus::objectValue(kEngineHandleBit | 7, "Counter", "");
  EXPECT_EQ(run(typed).value.integer, 1);
  EXPECT_EQ(run(typed).value.integer, 2);
}

TEST_F(EngineCastTest, AProposedInstanceOfAnotherScriptIsRefused) {
  hook([&](const ObjectRef&, const std::string&, std::uint64_t& instance) {
    instance = other_;
    return true;
  });
  const CallRecord record = run(fo4::papyrus::objectValue(kEngineHandleBit | 7, "Quest", ""));
  EXPECT_EQ(record.status, Status::Ok);
  EXPECT_EQ(record.value.integer, 0);
}

TEST_F(EngineCastTest, AProposedDetachedInstanceIsRefused) {
  hook([&](const ObjectRef&, const std::string&, std::uint64_t& instance) {
    instance = counter_;
    return true;
  });
  ASSERT_TRUE(runtime().detach(counter_));
  const CallRecord record = run(fo4::papyrus::objectValue(kEngineHandleBit | 7, "Quest", ""));
  EXPECT_EQ(record.status, Status::Ok);
  EXPECT_EQ(record.value.integer, 0);
}

TEST_F(EngineCastTest, AProposedEngineHandleIsRefused) {
  hook([&](const ObjectRef&, const std::string&, std::uint64_t& instance) {
    instance = kEngineHandleBit | counter_;
    return true;
  });
  const CallRecord record = run(fo4::papyrus::objectValue(kEngineHandleBit | 7, "Quest", ""));
  EXPECT_EQ(record.status, Status::Ok);
  EXPECT_EQ(record.value.integer, 0);
}

TEST_F(EngineCastTest, ADeclinedCastKeepsAnUntypedHandleUnchanged) {
  hook([&](const ObjectRef&, const std::string&, std::uint64_t&) { return false; });
  const CallRecord record = run(fo4::papyrus::objectValue(kEngineHandleBit | 7, "", ""));
  EXPECT_EQ(record.status, Status::FunctionNotFound);
}

TEST_F(EngineCastTest, AFunctionNotFoundFailureNamesTheCalledFunctionAndASuccessCarriesNoDetail) {
  hook([&](const ObjectRef&, const std::string&, std::uint64_t&) { return false; });
  const CallRecord failed = run(fo4::papyrus::objectValue(kEngineHandleBit | 7, "", ""));
  EXPECT_EQ(failed.status, Status::FunctionNotFound);
  EXPECT_NE(failed.detail.find("Bump"), std::string::npos) << failed.detail;
  hook([&](const ObjectRef&, const std::string&, std::uint64_t& instance) {
    instance = counter_;
    return true;
  });
  const CallRecord done = run(fo4::papyrus::objectValue(kEngineHandleBit | 7, "", ""));
  EXPECT_EQ(done.status, Status::Ok);
  EXPECT_TRUE(done.detail.empty());
}

TEST_F(EngineCastTest, ACastOnAnObjectAlreadyOfTheTargetTypeSkipsTheHook) {
  bool asked = false;
  hook([&](const ObjectRef&, const std::string&, std::uint64_t&) {
    asked = true;
    return false;
  });
  EXPECT_EQ(run(fo4::papyrus::objectValue(counter_, "Counter", "")).value.integer, 1);
  EXPECT_FALSE(asked);
}

}  // namespace
