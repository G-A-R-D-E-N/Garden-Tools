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

TEST_F(RuntimeTest, AttachInitializesOnceAndRunsAnEvent) {
  int hits = 0;
  addScript(script("Actor", {state("", {method("OnInit", "None", {}, {ins("return", {id("::NoneVar")})}),
                                      method("Hit", "None", {}, {ins("callstatic", {literal("Hook"), literal("Hit"), id("::nonevar")}), ins("return", {id("::NoneVar")})})})}));
  buildRuntime();
  runtime().registerNative("Hook", "Hit",
                           NativeRegistration{NativeTargetKind::Static, "",
                                              [&hits](const Value&, const std::vector<Value>&, Value& out,
                                                      Status&) {
                                                hits += 1;
                                                out = fo4::papyrus::noneValue();
                                                return true;
                                              },
                                              false,
                                              {}, {}});
  const OwnerId owner = OwnerId::forForm("000800:Actor.esp");
  const auto instance = runtime().attach("Actor", owner);
  ASSERT_TRUE(instance.has_value());
  EXPECT_EQ(runtime().lifecycle(*instance), Lifecycle::NotInitialized);
  EXPECT_EQ(runtime().initialize(*instance), Status::Ok);
  EXPECT_EQ(runtime().lifecycle(*instance), Lifecycle::Ready);
  EXPECT_EQ(runtime().initialize(*instance), Status::Ok);
  EXPECT_EQ(runtime().sendEvent(*instance, "Hit"), Status::Ok);
  const SchedulerStepResult step = runtime().runStep(512);
  EXPECT_EQ(step.completed, 1);
  EXPECT_EQ(hits, 1);
}

TEST_F(RuntimeTest, AFailedOnInitLeavesTheInstanceClosed) {
  addScript(script("Actor", {state("", {method("OnInit", "None", {},
                                             {ins("callstatic",
                                                  {literal("Missing"), literal("Boom"), id("::nonevar")}),
                                              ins("return", {id("::NoneVar")})})})}));
  buildRuntime();
  const auto instance = runtime().attach("Actor", OwnerId::forForm("000801:Actor.esp"));
  ASSERT_TRUE(instance.has_value());
  EXPECT_EQ(runtime().initialize(*instance), Status::FunctionNotFound);
  EXPECT_EQ(runtime().lifecycle(*instance), Lifecycle::Failed);
  EXPECT_EQ(runtime().sendEvent(*instance, "OnInit"), Status::HostError);
  EXPECT_GT(runtime().refusedEvents(), 0);
}

TEST_F(RuntimeTest, AnEventDuringOnInitIsRefusedOrQueuedByPolicy) {
  addScript(script("Actor", {state("", {method("OnInit", "None", {},
                                             {ins("callstatic",
                                                  {literal("Hook"), literal("Emit"), id("::nonevar")}),
                                              ins("return", {id("::NoneVar")})}),
                                      method("Ping", "None", {},
                                             {ins("callstatic",
                                                  {literal("Hook"), literal("Hit"), id("::nonevar")}),
                                              ins("return", {id("::NoneVar")})})})}));
  buildRuntime();
  int hits = 0;
  runtime().registerNative("Hook", "Hit",
                           NativeRegistration{NativeTargetKind::Static, "",
                                              [&hits](const Value&, const std::vector<Value>&, Value& out, Status&) {
                                                hits += 1;
                                                out = fo4::papyrus::noneValue();
                                                return true;
                                              },
                                              false,
                                              {}, {}});
  const auto instance = runtime().attach("Actor", OwnerId::forForm("000802:Actor.esp"));
  ASSERT_TRUE(instance.has_value());
  InstanceId id = *instance;
  Status observed = Status::Ok;
  runtime().registerNative(
      "Hook", "Emit",
      NativeRegistration{NativeTargetKind::Static, "",
                         [&runtime = runtime(), &id, &observed](const Value&, const std::vector<Value>&,
                                                               Value& out, Status&) {
                           observed = runtime.sendEvent(id, "Ping");
                           out = fo4::papyrus::noneValue();
                           return true;
                         },
                         false,
                         {}, {}});
  EXPECT_EQ(runtime().initialize(id), Status::Ok);
  EXPECT_EQ(observed, Status::GateRefused);
  EXPECT_GT(runtime().refusedEvents(), 0);

  runtime().setOnInitArrivalPolicy(OnInitArrivalPolicy::QueueAsApproximation);
  const auto second = runtime().attach("Actor", OwnerId::forForm("000803:Actor.esp"));
  ASSERT_TRUE(second.has_value());
  id = *second;
  EXPECT_EQ(runtime().initialize(id), Status::Ok);
  EXPECT_GT(runtime().queuedDuringOnInit(), 0);
  runtime().runStep(512);
  EXPECT_EQ(hits, 1);
}

TEST_F(RuntimeTest, ASliceParksAndThenDropsARunawayScript) {
  addScript(script("Loop", {state("", {method("Spin", "None", {}, {ins("jmp", {number(0)})})})}));
  buildRuntime();
  runtime().setMaxParksPerEvent(2);
  const auto instance = runtime().attach("Loop", OwnerId::forForm("000804:Loop.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  EXPECT_EQ(runtime().sendEvent(*instance, "Spin"), Status::Ok);
  const SchedulerStepResult first = runtime().runStep(4);
  EXPECT_EQ(first.paused, 1);
  EXPECT_EQ(first.parked, 1);
  const SchedulerStepResult second = runtime().runStep(4);
  EXPECT_EQ(second.paused, 1);
  EXPECT_EQ(second.dropped, 1);
  EXPECT_EQ(runtime().droppedEvents(), 1);
}

TEST_F(RuntimeTest, DefaultSchedulerKeepsLongRunningScriptQueuedPastEightParks) {
  // Counts from 0 to 20 across many tiny slices; default maxParksPerEvent_ (0) must never drop it.
  PexFunction countFn = method("Count", "Int", {},
                               {ins("assign", {id("i"), number(0)}),
                                ins("iadd", {id("i"), id("i"), number(1)}),
                                ins("cmp_lt", {id("::t"), id("i"), number(20)}),
                                ins("jmpt", {id("::t"), number(-2)}),
                                ins("return", {id("i")})});
  countFn.locals = {PexTypedName{"i", "Int"}};
  addScript(script("LongLoop", {state("", {std::move(countFn)})}));
  buildRuntime();
  const auto instance = runtime().attach("LongLoop", OwnerId::forForm("000805:LongLoop.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  Status status = Status::Ok;
  const std::uint64_t ticket = runtime().submitCall(*instance, "Count", {}, status);
  ASSERT_EQ(status, Status::Ok);
  int steps = 0;
  CallRecord record;
  while (steps < 100) {
    const SchedulerStepResult step = runtime().runStep(4);
    EXPECT_EQ(step.dropped, 0);
    ++steps;
    if (runtime().takeResult(ticket, false, record) && record.state != CallState::Pending) break;
  }
  EXPECT_GT(steps, 8);
  ASSERT_TRUE(runtime().takeResult(ticket, false, record));
  EXPECT_EQ(record.state, CallState::Done);
  EXPECT_EQ(record.status, Status::Ok);
  EXPECT_EQ(record.value.integer, 20);
  EXPECT_EQ(runtime().droppedEvents(), 0);
}

TEST_F(RuntimeTest, ALatentNativeSuspendsAndResumesExactlyOnce) {
  addScript(script("Actor", {state("", {method("Run", "None", {},
                                              {ins("callstatic",
                                                   {literal("Waiter"), literal("Wait"), id("result")}),
                                               ins("callstatic",
                                                   {literal("Hook"), literal("Hit"), id("::nonevar"),
                                                    id("result")}),
                                               ins("return", {id("::NoneVar")})})})}));
  buildRuntime();
  int received = 0;
  runtime().registerNative(
      "Waiter", "Wait",
      NativeRegistration{NativeTargetKind::Static, "", {},
                         true,
                         [](const std::vector<Value>&, Status&) { return std::uint64_t{7}; }, {}});
  runtime().registerNative(
      "Hook", "Hit",
      NativeRegistration{NativeTargetKind::Static, "",
                         [&received](const Value&, const std::vector<Value>& args, Value& out, Status&) {
                           if (!args.empty() && args[0].type == fo4::papyrus::ValueType::Integer) {
                             received = args[0].integer;
                           }
                           out = fo4::papyrus::noneValue();
                           return true;
                         },
                         false,
                         {}, {}});
  const auto instance = runtime().attach("Actor", OwnerId::forForm("000805:Actor.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  EXPECT_EQ(runtime().sendEvent(*instance, "Run"), Status::Ok);
  runtime().runStep(512);
  EXPECT_EQ(runtime().waitingCount(), 1u);
  EXPECT_EQ(received, 0);

  EXPECT_TRUE(runtime().completeLatent(7, fo4::papyrus::integerValue(42)));
  EXPECT_FALSE(runtime().completeLatent(7, fo4::papyrus::integerValue(1)));
  EXPECT_GT(runtime().refusedCompletions(), 0);
  runtime().runStep(512);
  EXPECT_EQ(runtime().waitingCount(), 0u);
  EXPECT_EQ(received, 42);
}

TEST_F(RuntimeTest, NativeRegistryRefusesAnUnknownNativeAndEnforcesRequiredScript) {
  addScript(script("Actor", {state("", {method("Run", "None", {},
                                             {ins("callstatic",
                                                  {literal("Other"), literal("Hit"), id("::nonevar")}),
                                              ins("return", {id("::NoneVar")})})})}));
  buildRuntime();
  int hits = 0;
  runtime().registerNative("Other", "Hit",
                           NativeRegistration{NativeTargetKind::ScriptInstance, "Other",
                                              [&hits](const Value&, const std::vector<Value>&, Value& out,
                                                      Status&) {
                                                hits += 1;
                                                out = fo4::papyrus::noneValue();
                                                return true;
                                              },
                                              false,
                                              {}, {}});
  const auto instance = runtime().attach("Actor", OwnerId::forForm("000806:Actor.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  EXPECT_EQ(runtime().sendEvent(*instance, "Run"), Status::Ok);
  runtime().runStep(512);
  EXPECT_EQ(hits, 0);
  EXPECT_GT(runtime().nativeTargetRefusals(), 0);
}

TEST_F(RuntimeTest, OverridesHandleDeclineAndRefuseBeforeBytecode) {
  addScript(script("Actor", {state("", {method("Ping", "None", {},
                                             {ins("callstatic",
                                                  {literal("Hook"), literal("Hit"), id("::nonevar")}),
                                              ins("return", {id("::NoneVar")})})})}));
  buildRuntime();
  int hits = 0;
  runtime().registerNative("Hook", "Hit",
                           NativeRegistration{NativeTargetKind::Static, "",
                                              [&hits](const Value&, const std::vector<Value>&, Value& out,
                                                      Status&) {
                                                hits += 1;
                                                out = fo4::papyrus::noneValue();
                                                return true;
                                              },
                                              false,
                                              {}, {}});
  const auto instance = runtime().attach("Actor", OwnerId::forForm("000807:Actor.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  runtime().registerOverride("Actor", "Ping", -1,
                             [](const Value&, const std::string&, const std::vector<Value>&) {
                               return OverrideResult::handled(fo4::papyrus::noneValue());
                             });
  EXPECT_EQ(runtime().sendEvent(*instance, "Ping"), Status::Ok);
  EXPECT_EQ(hits, 0);
  EXPECT_EQ(runtime().overridesHandled(), 1);

  runtime().registerOverride("Actor", "Ping", -1,
                             [](const Value&, const std::string&, const std::vector<Value>&) {
                               return OverrideResult::declined();
                             });
  EXPECT_EQ(runtime().sendEvent(*instance, "Ping"), Status::Ok);
  runtime().runStep(512);
  EXPECT_EQ(hits, 1);
  EXPECT_EQ(runtime().overridesDeclined(), 1);

  runtime().registerOverride("Actor", "Ping", -1,
                             [](const Value&, const std::string&, const std::vector<Value>&) {
                               return OverrideResult::refused("no");
                             });
  EXPECT_EQ(runtime().sendEvent(*instance, "Ping"), Status::HostError);
  EXPECT_EQ(runtime().overridesRefused(), 1);
}

TEST_F(RuntimeTest, GotoStateChangesTheStateTheNextEventDispatchesIn) {
  addScript(script("Actor", {state("", {method("Go", "None", {},
                                               {ins("callmethod",
                                                    {literal("GotoState"), id("self"), id("::nonevar"),
                                                     literal("Alert")}),
                                                ins("return", {id("::NoneVar")})})}),
                             state("Alert", {method("Ping", "None", {},
                                                    {ins("callstatic",
                                                         {literal("Hook"), literal("Hit"),
                                                          id("::nonevar")}),
                                                     ins("return", {id("::NoneVar")})})})}));
  buildRuntime();
  int hits = 0;
  runtime().registerNative("Hook", "Hit",
                           NativeRegistration{NativeTargetKind::Static, "",
                                              [&hits](const Value&, const std::vector<Value>&, Value& out,
                                                      Status&) {
                                                hits += 1;
                                                out = fo4::papyrus::noneValue();
                                                return true;
                                              },
                                              false,
                                              {}, {}});
  const auto instance = runtime().attach("Actor", OwnerId::forForm("000808:Actor.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  EXPECT_EQ(runtime().sendEvent(*instance, "Go"), Status::Ok);
  runtime().runStep(512);
  EXPECT_EQ(runtime().instanceState(*instance), "Alert");
  EXPECT_EQ(runtime().sendEvent(*instance, "Ping"), Status::Ok);
  runtime().runStep(512);
  EXPECT_EQ(hits, 1);
}

TEST_F(RuntimeTest, ScriptObjectGotoStateBodyChangesStateThroughThePseudoVariable) {
  auto done = [] { return ins("return", {id("::NoneVar")}); };
  auto seenCall = [](PexValue what) {
    return ins("callstatic", {literal("Hook"), literal("Seen"), id("::nonevar"), std::move(what)});
  };
  auto onSelf = [](std::string function, PexValue into, std::vector<PexValue> args) {
    std::vector<PexValue> operands{literal(std::move(function)), id("self"), std::move(into)};
    operands.insert(operands.end(), args.begin(), args.end());
    return ins("callmethod", std::move(operands));
  };
  PexFunction gotoState = method("GotoState", "None", {{"asNewState", "String"}},
                                 {ins("assign", {id("::temp0"), id("::State")}),
                                  onSelf("OnEndState", id("::nonevar"), {id("asNewState")}),
                                  ins("assign", {id("::State"), id("asNewState")}),
                                  onSelf("OnBeginState", id("::nonevar"), {id("::temp0")}), done()});
  PexFunction getState = method("GetState", "String", {}, {ins("return", {id("::State")})});
  PexFunction go = method("Go", "None", {},
                          {onSelf("GotoState", id("::nonevar"), {literal("Alert")}),
                           onSelf("GetState", id("::temp1"), {}), seenCall(id("::temp1")), done()});
  PexFunction idleEnd = method("OnEndState", "None", {{"asNewState", "String"}},
                               {seenCall(literal("idle end")), seenCall(id("asNewState")), done()});
  PexFunction alertBegin = method("OnBeginState", "None", {{"asOldState", "String"}},
                                  {seenCall(literal("alert begin")), seenCall(id("asOldState")), done()});
  PexObject actor = script("Actor", {state("", {gotoState, getState, go}), state("Idle", {idleEnd}),
                                     state("Alert", {alertBegin})});
  actor.autoStateName = "Idle";
  addScript(std::move(actor));
  buildRuntime();
  std::vector<std::string> seen;
  runtime().registerNative("Hook", "Seen",
                           NativeRegistration{NativeTargetKind::Static, "",
                                              [&seen](const Value&, const std::vector<Value>& args, Value& out,
                                                      Status&) {
                                                seen.push_back(args.empty() ? std::string() : args[0].str);
                                                out = fo4::papyrus::noneValue();
                                                return true;
                                              },
                                              false,
                                              {}, {}});
  const auto instance = runtime().attach("Actor", OwnerId::forForm("000809:Actor.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  EXPECT_EQ(runtime().sendEvent(*instance, "Go"), Status::Ok);
  runtime().runStep(512);
  EXPECT_EQ(runtime().instanceState(*instance), "Alert");
  EXPECT_EQ(seen, (std::vector<std::string>{"idle end", "Alert", "alert begin", "Idle", "Alert"}));
}

TEST_F(RuntimeTest, OwnerRegistryKeepsInstancesOfOneFormDistinct) {
  OwnerRegistry registry;
  const OwnerId first = registry.allocateRuntimeInstance("0001:Base.esp");
  const OwnerId second = registry.allocateRuntimeInstance("0001:Base.esp");
  EXPECT_NE(first.key(), second.key());
  EXPECT_EQ(registry.countFor("0001:Base.esp"), 2u);
  EXPECT_EQ(first.kind, fo4::papyrus::OwnerKind::RuntimeInstance);
}

TEST(RuntimeRegistryTest, CustomEventsMatchWithoutCaseAndTimersAdvance) {
  RegistrationRegistry registry;
  const OwnerId owner = OwnerId::forForm("0002:Quest.esp");
  const auto* custom = registry.registerRegistration(owner, ScriptRegistration::forCustomEvent("OnPing"));
  ASSERT_NE(custom, nullptr);
  EXPECT_EQ(registry.matchCustomEvent("onping").size(), 1u);
  EXPECT_EQ(registry.matchCustomEvent("other").size(), 0u);

  const auto* timer = registry.registerRegistration(
      owner, ScriptRegistration::forTimer(2.0, false, ClockSource::RealTime));
  ASSERT_NE(timer, nullptr);
  const std::int64_t handle = timer->handle;
  EXPECT_EQ(registry.advance("GameSession", 1.0, ClockSource::RealTime), 0);
  EXPECT_EQ(registry.advance("GameSession", 1.5, ClockSource::RealTime), 1);
  EXPECT_EQ(registry.count(), 1u);
  EXPECT_FALSE(registry.unregister(handle));

  EXPECT_THROW(registry.advance("SomeoneElse", 1.0, ClockSource::RealTime), std::invalid_argument);
  EXPECT_EQ(registry.refusedForeignAdvance(), 1);

  const auto* gameTimer = registry.registerRegistration(
      owner, ScriptRegistration::forTimer(1.0, true, ClockSource::GameTime));
  ASSERT_NE(gameTimer, nullptr);
  EXPECT_EQ(registry.advance("GameSession", 5.0, ClockSource::GameTime), 0);
  EXPECT_EQ(registry.unboundGameTime(), 1);
}

TEST_F(RuntimeTest, ScriptInstanceNativeReceivesSelf) {
  addScript(script("Actor", {state("", {method("Run", "None", {},
                                              {ins("callmethod", {literal("Touch"), id("self"), id("::nonevar")}),
                                               ins("return", {id("::NoneVar")})})})}));
  buildRuntime();
  std::uint64_t seen = 0;
  runtime().registerNative("Actor", "Touch",
                           NativeRegistration{NativeTargetKind::ScriptInstance, "", {}, false, {},
                                              [&seen](const NativeCall& call, NativeResult& result) {
                                                seen = call.self.object == nullptr ? 0 : call.self.object->handle;
                                                result.value = fo4::papyrus::noneValue();
                                                return true;
                                              }});
  const auto instance = runtime().attach("Actor", OwnerId::forForm("000810:Actor.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  EXPECT_EQ(runtime().sendEvent(*instance, "Run"), Status::Ok);
  EXPECT_EQ(runtime().runStep(512).completed, 1);
  EXPECT_EQ(seen, *instance);
}

TEST_F(RuntimeTest, RequiredScriptWalksParentChain) {
  PexObject base = script("Base", {});
  PexObject actor = script("Actor", {state("", {method("Run", "None", {},
                                                       {ins("callmethod", {literal("Touch"), id("self"), id("::nonevar")}),
                                                        ins("callmethod", {literal("Guarded"), id("self"), id("::nonevar")}),
                                                        ins("return", {id("::NoneVar")})})})});
  actor.parentClassName = "Base";
  addScript(base);
  addScript(actor);
  buildRuntime();
  int touched = 0;
  int guarded = 0;
  runtime().registerNative("Base", "Touch",
                           NativeRegistration{NativeTargetKind::ScriptInstance, "Base", {}, false, {},
                                              [&touched](const NativeCall&, NativeResult& result) {
                                                touched += 1;
                                                result.value = fo4::papyrus::noneValue();
                                                return true;
                                              }});
  runtime().registerNative("Base", "Guarded",
                           NativeRegistration{NativeTargetKind::ScriptInstance, "Elsewhere", {}, false, {},
                                              [&guarded](const NativeCall&, NativeResult& result) {
                                                guarded += 1;
                                                result.value = fo4::papyrus::noneValue();
                                                return true;
                                              }});
  const auto instance = runtime().attach("Actor", OwnerId::forForm("000811:Actor.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  EXPECT_EQ(runtime().sendEvent(*instance, "Run"), Status::Ok);
  runtime().runStep(512);
  EXPECT_EQ(touched, 1);
  EXPECT_EQ(guarded, 0);
  EXPECT_EQ(runtime().nativeTargetRefusals(), 1);
}

TEST_F(RuntimeTest, EngineObjectNativeNeedsBit63) {
  addScript(script("Mod", {state("", {method("Poke", "None", {PexTypedName{"target", "Var"}},
                                              {ins("callmethod", {literal("Touch"), id("target"), id("::nonevar")}),
                                               ins("return", {id("::NoneVar")})})})}));
  buildRuntime();
  int accepted = 0;
  runtime().registerNative("Widget", "Touch",
                           NativeRegistration{NativeTargetKind::EngineObject, "", {}, false, {},
                                              [&accepted](const NativeCall&, NativeResult& result) {
                                                accepted += 1;
                                                result.value = fo4::papyrus::noneValue();
                                                return true;
                                              }});
  const auto instance = runtime().attach("Mod", OwnerId::forForm("000812:Mod.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  EXPECT_EQ(runtime().sendEvent(*instance, "Poke",
                                {fo4::papyrus::objectValue(fo4::papyrus::kEngineHandleBit | 5, "Widget", "")}),
            Status::Ok);
  runtime().runStep(512);
  EXPECT_EQ(accepted, 1);
  EXPECT_EQ(runtime().sendEvent(*instance, "Poke", {fo4::papyrus::objectValue(5, "Widget", "")}), Status::Ok);
  runtime().runStep(512);
  EXPECT_EQ(accepted, 1);
  EXPECT_GT(runtime().nativeTargetRefusals(), 0);
}

TEST_F(RuntimeTest, EngineObjectNativeRefusesScriptInstanceWithoutFlag) {
  PexObject widget = script("Widget", {});
  PexObject gadget = script("Gadget", {state("", {method("Run", "None", {},
                                                         {ins("callmethod", {literal("Touch"), id("self"), id("::nonevar")}),
                                                          ins("return", {id("::NoneVar")})})})});
  gadget.parentClassName = "Widget";
  addScript(widget);
  addScript(gadget);
  buildRuntime();
  int accepted = 0;
  runtime().registerNative("Widget", "Touch",
                           NativeRegistration{NativeTargetKind::EngineObject, "", {}, false, {},
                                              [&accepted](const NativeCall&, NativeResult& result) {
                                                accepted += 1;
                                                result.value = fo4::papyrus::noneValue();
                                                return true;
                                              }});
  const auto instance = runtime().attach("Gadget", OwnerId::forForm("000813:Gadget.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  EXPECT_EQ(runtime().sendEvent(*instance, "Run"), Status::Ok);
  runtime().runStep(512);
  EXPECT_EQ(accepted, 0);
  EXPECT_EQ(runtime().nativeTargetRefusals(), 1);
}

TEST_F(RuntimeTest, EngineObjectNativeWithFlagAcceptsDerivedScriptInstance) {
  PexObject widget = script("Widget", {});
  PexObject gadget = script("Gadget", {state("", {method("Run", "None", {},
                                                         {ins("callmethod", {literal("Touch"), id("self"), id("::nonevar")}),
                                                          ins("return", {id("::NoneVar")})})})});
  gadget.parentClassName = "Widget";
  addScript(widget);
  addScript(gadget);
  buildRuntime();
  int accepted = 0;
  std::uint64_t seen = 0;
  runtime().registerNative("Widget", "Touch",
                           NativeRegistration{NativeTargetKind::EngineObject, "", {}, false, {},
                                              [&accepted, &seen](const NativeCall& call, NativeResult& result) {
                                                accepted += 1;
                                                seen = call.self.object == nullptr ? 0 : call.self.object->handle;
                                                result.value = fo4::papyrus::noneValue();
                                                return true;
                                              },
                                              true});
  const auto instance = runtime().attach("Gadget", OwnerId::forForm("000814:Gadget.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  EXPECT_EQ(runtime().sendEvent(*instance, "Run"), Status::Ok);
  EXPECT_EQ(runtime().runStep(512).completed, 1);
  EXPECT_EQ(accepted, 1);
  EXPECT_EQ(seen, *instance);
  EXPECT_EQ(seen & kEngineHandleBit, 0u);
  EXPECT_EQ(runtime().nativeTargetRefusals(), 0);
}

TEST_F(RuntimeTest, EngineObjectNativeWithFlagRefusesUnrelatedScriptInstance) {
  PexObject widget = script("Widget", {});
  PexObject gadget = script("Gadget", {});
  gadget.parentClassName = "Widget";
  addScript(widget);
  addScript(gadget);
  addScript(script("Other", {}));
  addScript(script("Mod", {state("", {method("Poke", "None", {PexTypedName{"target", "Var"}},
                                              {ins("callmethod", {literal("Touch"), id("target"), id("::nonevar")}),
                                               ins("return", {id("::NoneVar")})})})}));
  buildRuntime();
  int accepted = 0;
  runtime().registerNative("Widget", "Touch",
                           NativeRegistration{NativeTargetKind::EngineObject, "", {}, false, {},
                                              [&accepted](const NativeCall&, NativeResult& result) {
                                                accepted += 1;
                                                result.value = fo4::papyrus::noneValue();
                                                return true;
                                              },
                                              true});
  const auto other = runtime().attach("Other", OwnerId::forForm("000815:Other.esp"));
  ASSERT_TRUE(other.has_value());
  ASSERT_EQ(runtime().initialize(*other), Status::Ok);
  const auto mod = runtime().attach("Mod", OwnerId::forForm("000817:Mod.esp"));
  ASSERT_TRUE(mod.has_value());
  ASSERT_EQ(runtime().initialize(*mod), Status::Ok);
  EXPECT_EQ(runtime().sendEvent(*mod, "Poke", {fo4::papyrus::objectValue(*other, "Gadget", "")}), Status::Ok);
  runtime().runStep(512);
  EXPECT_EQ(accepted, 0);
  EXPECT_EQ(runtime().nativeTargetRefusals(), 1);
}

TEST_F(RuntimeTest, EngineObjectNativeWithFlagStillAcceptsEngineHandle) {
  addScript(script("Mod", {state("", {method("Poke", "None", {PexTypedName{"target", "Var"}},
                                              {ins("callmethod", {literal("Touch"), id("target"), id("::nonevar")}),
                                               ins("return", {id("::NoneVar")})})})}));
  buildRuntime();
  int accepted = 0;
  runtime().registerNative("Widget", "Touch",
                           NativeRegistration{NativeTargetKind::EngineObject, "", {}, false, {},
                                              [&accepted](const NativeCall&, NativeResult& result) {
                                                accepted += 1;
                                                result.value = fo4::papyrus::noneValue();
                                                return true;
                                              },
                                              true});
  const auto instance = runtime().attach("Mod", OwnerId::forForm("000816:Mod.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  EXPECT_EQ(runtime().sendEvent(*instance, "Poke",
                                {fo4::papyrus::objectValue(fo4::papyrus::kEngineHandleBit | 5, "Widget", "")}),
            Status::Ok);
  runtime().runStep(512);
  EXPECT_EQ(accepted, 1);
  EXPECT_EQ(runtime().nativeTargetRefusals(), 0);
}

TEST_F(RuntimeTest, UntypedEngineHandleStoresIntoFormTemp) {
  PexFunction run = method("Run", "Form", {},
                           {ins("callstatic", {literal("PerkSource"), literal("Get"), id("temp0")}),
                            ins("return", {id("temp0")})});
  run.locals = {PexTypedName{"temp0", "Form"}};
  addScript(script("Mod", {state("", {run})}));
  buildRuntime();
  runtime().registerNative("PerkSource", "Get",
                           NativeRegistration{NativeTargetKind::Static, "",
                                              [](const Value&, const std::vector<Value>&, Value& out, Status&) {
                                                out = fo4::papyrus::objectValue(kEngineHandleBit | 5, "", "");
                                                return true;
                                              },
                                              false,
                                              {}, {}});
  const auto instance = runtime().attach("Mod", OwnerId::forForm("000818:Mod.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  Status status = Status::HostError;
  const std::uint64_t ticket = runtime().submitCall(*instance, "Run", {}, status);
  ASSERT_EQ(status, Status::Ok);
  runtime().runStep(512);
  CallRecord record;
  ASSERT_TRUE(runtime().takeResult(ticket, false, record));
  EXPECT_EQ(record.state, CallState::Done);
  EXPECT_EQ(record.status, Status::Ok);
  ASSERT_EQ(record.value.type, fo4::papyrus::ValueType::Object);
  ASSERT_NE(record.value.object, nullptr);
  EXPECT_EQ(record.value.object->handle, kEngineHandleBit | 5);
}

PexInstruction retNone() { return ins("return", {id("::NoneVar")}); }
PexInstruction callHook(const char* name, std::vector<PexValue> extra = {}) {
  std::vector<PexValue> args{literal("Hook"), literal(name), id("::nonevar")};
  args.insert(args.end(), extra.begin(), extra.end());
  return ins("callstatic", std::move(args));
}
PexInstruction callWait() { return ins("callstatic", {literal("Waiter"), literal("Wait"), id("::nonevar")}); }
void registerStatic(Runtime& rt, const char* obj, const char* fn,
                    std::function<bool(const Value&, const std::vector<Value>&, Value&, Status&)> cb) {
  rt.registerNative(obj, fn, NativeRegistration{NativeTargetKind::Static, "", std::move(cb), false, {}, {}});
}
void registerLatent(Runtime& rt, const char* obj, const char* fn, std::uint64_t token) {
  rt.registerNative(obj, fn, NativeRegistration{NativeTargetKind::Static, "", {}, true,
                                                [token](const std::vector<Value>&, Status&) { return token; }, {}});
}
void expectRecord(Runtime& rt, std::uint64_t ticket, CallState state, Status status, int value = 0) {
  CallRecord rec;
  ASSERT_TRUE(rt.takeResult(ticket, true, rec));
  EXPECT_EQ(rec.state, state);
  EXPECT_EQ(rec.status, status);
  if (status == Status::Ok) { EXPECT_EQ(rec.value.integer, value); }
}

TEST_F(RuntimeTest, InheritedHandlersWorkInInstanceDeclaresInitializeAndSubmitCall) {
  int initHits = 0;
  PexObject base = script("Base", {state("", {method("OnInit", "None", {}, {callHook("Init"), retNone()}),
                                              method("Ping", "Int", {}, {ins("return", {number(1)})})}),
                                   state("Alert", {method("Ping", "Int", {}, {ins("return", {number(42)})})})});
  PexObject derived = script("Derived", {state("", {method("Ping", "Int", {}, {ins("return", {number(7)})})})});
  derived.parentClassName = "Base";
  derived.autoStateName = "Alert";
  addScript(std::move(base));
  addScript(std::move(derived));
  buildRuntime();
  registerStatic(runtime(), "Hook", "Init", [&](const Value&, const std::vector<Value>&, Value& out, Status&) {
    ++initHits;
    out = fo4::papyrus::noneValue();
    return true;
  });
  const auto instance = runtime().attach("Derived", OwnerId::forForm("000819:Derived.esp"));
  ASSERT_TRUE(instance.has_value());
  EXPECT_TRUE(runtime().instanceDeclares(*instance, "OnInit"));
  EXPECT_TRUE(runtime().instanceDeclares(*instance, "Ping"));
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  EXPECT_EQ(initHits, 1);
  EXPECT_EQ(runtime().lifecycle(*instance), Lifecycle::Ready);
  Status status = Status::HostError;
  const std::uint64_t ticket = runtime().submitCall(*instance, "Ping", {}, status);
  ASSERT_EQ(status, Status::Ok);
  runtime().runStep(512);
  expectRecord(runtime(), ticket, CallState::Done, Status::Ok, 42);
}

TEST_F(RuntimeTest, AsyncOnInitSuspendsOnLatentCallAndDrainsQueuedEventsOnCompletion) {
  PexVariable doneVar{"done", "Int"};
  PexObject actor = script("Actor", {state("", {method("OnInit", "None", {}, {callWait(), ins("assign", {id("done"), number(1)}), retNone()}),
                                                method("AfterInit", "None", {}, {callHook("Observed", {id("done")}), retNone()})})});
  actor.variables.push_back(doneVar);
  addScript(std::move(actor));
  buildRuntime();
  int observed = -1;
  registerLatent(runtime(), "Waiter", "Wait", 91);
  registerStatic(runtime(), "Hook", "Observed", [&](const Value&, const std::vector<Value>& args, Value& out, Status&) {
    if (!args.empty() && args[0].type == fo4::papyrus::ValueType::Integer) observed = args[0].integer;
    out = fo4::papyrus::noneValue();
    return true;
  });
  runtime().setOnInitArrivalPolicy(OnInitArrivalPolicy::QueueAsApproximation);
  const auto instance = runtime().attach("Actor", OwnerId::forForm("000820:Actor.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  EXPECT_EQ(runtime().lifecycle(*instance), Lifecycle::Initializing);
  EXPECT_EQ(runtime().waitingCount(), 1u);
  EXPECT_EQ(runtime().sendEvent(*instance, "AfterInit"), Status::Ok);
  EXPECT_EQ(runtime().queuedDuringOnInit(), 1);
  EXPECT_EQ(observed, -1);
  EXPECT_TRUE(runtime().completeLatent(91, fo4::papyrus::noneValue()));
  runtime().runStep(512);
  EXPECT_EQ(runtime().lifecycle(*instance), Lifecycle::Ready);
  EXPECT_EQ(runtime().waitingCount(), 0u);
  runtime().runStep(512);
  EXPECT_EQ(observed, 1);
}

TEST_F(RuntimeTest, PerInstanceLockDefersCompetingCallsAcrossPausedSlicesAndReleasesOnLatent) {
  std::vector<std::string> order;
  addScript(script("Actor", {state("", {method("First", "None", {}, {callHook("Mark", {literal("first-1")}), ins("nop", {}), ins("nop", {}), callHook("Mark", {literal("first-2")}), retNone()}),
                                        method("Second", "None", {}, {callHook("Mark", {literal("second")}), retNone()}),
                                        method("WaitThenMark", "None", {}, {callWait(), callHook("Mark", {literal("after-wait")}), retNone()})})}));
  buildRuntime();
  registerStatic(runtime(), "Hook", "Mark", [&](const Value&, const std::vector<Value>& args, Value& out, Status&) {
    if (!args.empty()) order.push_back(args[0].str);
    out = fo4::papyrus::noneValue();
    return true;
  });
  registerLatent(runtime(), "Waiter", "Wait", 92);
  const auto instance = runtime().attach("Actor", OwnerId::forForm("000821:Actor.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime().initialize(*instance), Status::Ok);
  EXPECT_EQ(runtime().sendEvent(*instance, "First"), Status::Ok);
  EXPECT_EQ(runtime().sendEvent(*instance, "Second"), Status::Ok);
  runtime().runStep(4);  // Pause First mid-execution; Second must defer.
  EXPECT_EQ(order, (std::vector<std::string>{"first-1"}));
  runtime().runStep(512);
  EXPECT_EQ(order, (std::vector<std::string>{"first-1", "first-2", "second"}));
  order.clear();  // Latent suspend releases the per-instance lock so Second runs while waiting.
  EXPECT_EQ(runtime().sendEvent(*instance, "WaitThenMark"), Status::Ok);
  EXPECT_EQ(runtime().sendEvent(*instance, "Second"), Status::Ok);
  runtime().runStep(512);
  EXPECT_EQ(runtime().waitingCount(), 1u);
  EXPECT_EQ(order, (std::vector<std::string>{"second"}));
  EXPECT_TRUE(runtime().completeLatent(92, fo4::papyrus::noneValue()));
  runtime().runStep(512);
  EXPECT_EQ(order, (std::vector<std::string>{"second", "after-wait"}));
}

TEST_F(RuntimeTest, OnInitExceptionTransitionsToFailedAndRefusesQueuedCalls) {
  addScript(script("Actor", {state("", {method("OnInit", "None", {}, {callHook("Throw"), retNone()}),
                                        method("AfterInit", "None", {}, {retNone()})})}));
  buildRuntime();
  runtime().setOnInitArrivalPolicy(OnInitArrivalPolicy::QueueAsApproximation);
  const auto instance = runtime().attach("Actor", OwnerId::forForm("000822:Actor.esp"));
  ASSERT_TRUE(instance.has_value());
  std::uint64_t queuedTicket = 0;
  bool shouldThrow = true;
  registerStatic(runtime(), "Hook", "Throw", [&](const Value&, const std::vector<Value>&, Value&, Status&) -> bool {
    Status queuedStatus = Status::HostError;
    queuedTicket = runtime().submitCall(*instance, "AfterInit", {}, queuedStatus);
    EXPECT_EQ(queuedStatus, Status::Ok);
    if (shouldThrow) throw std::runtime_error("boom");
    return false;
  });
  EXPECT_EQ(runtime().initialize(*instance), Status::HostError);
  EXPECT_EQ(runtime().lifecycle(*instance), Lifecycle::Failed);
  ASSERT_NE(queuedTicket, 0u);
  expectRecord(runtime(), queuedTicket, CallState::Failed, Status::HostError);
  EXPECT_EQ(runtime().initialize(*instance), Status::HostError);
}

TEST_F(RuntimeTest, SchedulerGateRefusalReleasesPausedLocksAndFailsPausedOnInit) {
  addScript(script("Actor", {state("", {method("First", "None", {}, {ins("nop", {}), ins("nop", {}), ins("nop", {}), retNone()}),
                                        method("Second", "Int", {}, {ins("return", {number(7)})})})}));
  addScript(script("InitActor", {state("", {method("OnInit", "None", {}, {callWait(), ins("nop", {}), ins("nop", {}), retNone()}),
                                            method("AfterInit", "None", {}, {retNone()})})}));
  buildRuntime();
  bool allowBudget = true;
  runtime().setGate([&](std::string_view key) { return key != "vm.scheduler.instruction_budget" || allowBudget; });
  registerLatent(runtime(), "Waiter", "Wait", 93);
  runtime().setOnInitArrivalPolicy(OnInitArrivalPolicy::QueueAsApproximation);
  const auto actor = runtime().attach("Actor", OwnerId::forForm("000823:Actor.esp"));
  ASSERT_TRUE(actor.has_value());
  ASSERT_EQ(runtime().initialize(*actor), Status::Ok);
  Status status = Status::HostError;
  const std::uint64_t firstTicket = runtime().submitCall(*actor, "First", {}, status);
  ASSERT_EQ(status, Status::Ok);
  runtime().runStep(2);
  const auto initActor = runtime().attach("InitActor", OwnerId::forForm("000824:InitActor.esp"));
  ASSERT_TRUE(initActor.has_value());
  ASSERT_EQ(runtime().initialize(*initActor), Status::Ok);
  const std::uint64_t queuedTicket = runtime().submitCall(*initActor, "AfterInit", {}, status);
  ASSERT_EQ(status, Status::Ok);
  ASSERT_TRUE(runtime().completeLatent(93, fo4::papyrus::noneValue()));
  runtime().runStep(2);
  ASSERT_EQ(runtime().lifecycle(*initActor), Lifecycle::Initializing);
  allowBudget = false;
  EXPECT_GE(runtime().runStep(512).refused, 2);
  EXPECT_EQ(runtime().readyCount(), 0u);
  EXPECT_EQ(runtime().lifecycle(*initActor), Lifecycle::Failed);
  expectRecord(runtime(), firstTicket, CallState::Failed, Status::GateRefused);
  expectRecord(runtime(), queuedTicket, CallState::Failed, Status::HostError);
  allowBudget = true;
  const std::uint64_t secondTicket = runtime().submitCall(*actor, "Second", {}, status);
  ASSERT_EQ(status, Status::Ok);
  runtime().runStep(512);
  expectRecord(runtime(), secondTicket, CallState::Done, Status::Ok, 7);
}

}  // namespace
