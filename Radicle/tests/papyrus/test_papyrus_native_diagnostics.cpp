#include "fo4/c_api_papyrus.h"
#include "fo4/c_api_papyrus_runtime.h"
#include "fo4/c_api_pex.h"
#include "fo4/papyrus/runtime.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

using fo4::papyrus::CallRecord;
using fo4::papyrus::CallState;
using fo4::papyrus::InstanceId;
using fo4::papyrus::NativeDiagnostic;
using fo4::papyrus::NativeRegistration;
using fo4::papyrus::OwnerId;
using fo4::papyrus::Runtime;
using fo4::papyrus::Status;
using fo4::papyrus::UnboundNativeHit;
using fo4::papyrus::UndispatchedEvent;
using fo4::papyrus::Value;
using fo4::papyrus::ValueType;
using fo4::pex::PexDebugFunction;
using fo4::pex::PexFile;
using fo4::pex::PexFunction;
using fo4::pex::PexInstruction;
using fo4::pex::PexObject;
using fo4::pex::PexState;
using fo4::pex::PexValue;
using fo4::pex::PexValueType;

std::uint8_t opcodeOf(const std::string& mnemonic) {
  const std::size_t count = sizeof(PexFile::kOpCodes) / sizeof(PexFile::kOpCodes[0]);
  for (std::size_t i = 0; i < count; ++i) {
    if (mnemonic == PexFile::kOpCodes[i].name) return static_cast<std::uint8_t>(i);
  }
  return 0xFF;
}

PexValue id(std::string text) {
  PexValue value;
  value.type = PexValueType::Identifier;
  value.str = std::move(text);
  return value;
}

PexValue number(std::int32_t amount) {
  PexValue value;
  value.type = PexValueType::Integer;
  value.int_ = amount;
  return value;
}

PexValue text(std::string literal) {
  PexValue value;
  value.type = PexValueType::String;
  value.str = std::move(literal);
  return value;
}

PexInstruction ins(std::string mnemonic, std::vector<PexValue> args, int line = 0) {
  PexInstruction instruction;
  instruction.opCode = opcodeOf(mnemonic);
  instruction.mnemonic = std::move(mnemonic);
  instruction.fixedArgCount = static_cast<int>(args.size());
  instruction.hasVarArgs = false;
  instruction.args = std::move(args);
  instruction.line = line;
  return instruction;
}

PexInstruction ret() { return ins("return", {id("::NoneVar")}); }

PexInstruction callStatic(const std::string& scriptName, const std::string& function, int line = 0) {
  return ins("callstatic", {id(scriptName), id(function), id("::NoneVar"), number(3)}, line);
}

PexFunction method(std::string name, std::vector<PexInstruction> body) {
  PexFunction function;
  function.name = std::move(name);
  function.returnType = "None";
  function.instructions = std::move(body);
  return function;
}

PexFunction declaredNative(std::string name) {
  PexFunction function = method(std::move(name), {});
  function.params.push_back(fo4::pex::PexTypedName{"amount", "Int"});
  function.isNative = true;
  function.isGlobal = true;
  return function;
}

PexObject scriptOf(std::string name, std::string parent, std::vector<PexFunction> functions) {
  PexObject object;
  object.name = std::move(name);
  object.parentClassName = std::move(parent);
  PexState entry;
  entry.functions = std::move(functions);
  object.states.push_back(std::move(entry));
  return object;
}

const OwnerId kQuest = OwnerId::forForm("000820:Base.esm");

InstanceId attachReady(Runtime& runtime, const std::string& scriptName) {
  const auto attached = runtime.attachWithProperties(scriptName, kQuest, {});
  EXPECT_TRUE(attached.instance.has_value()) << attached.reason;
  if (!attached.instance.has_value()) return 0;
  EXPECT_EQ(runtime.initialize(*attached.instance), Status::Ok);
  return *attached.instance;
}

CallRecord runCall(Runtime& runtime, InstanceId instance, const std::string& function) {
  Status status = Status::HostError;
  const std::uint64_t ticket = runtime.submitCall(instance, function, {}, status);
  EXPECT_EQ(status, Status::Ok);
  runtime.runStep(512);
  CallRecord record;
  EXPECT_TRUE(runtime.takeResult(ticket, true, record));
  return record;
}

NativeRegistration hostNative(bool answers, Status failure) {
  NativeRegistration registration;
  registration.body = [answers, failure](const Value&, const std::vector<Value>&, Value& out, Status& status) {
    out = fo4::papyrus::noneValue();
    if (!answers) status = failure;
    return answers;
  };
  return registration;
}

TEST(PapyrusNativeDiagnostics, UnboundNativeIsReportedWithItsCallSiteByDefault) {
  const PexObject caller = scriptOf("Caller", "", {method("Run", {callStatic("Game", "ShakeCamera", 42), ret()})});
  Runtime runtime({&caller});
  std::vector<NativeDiagnostic> reports;
  runtime.setNativeDiagnostics([&reports](const NativeDiagnostic& report) { reports.push_back(report); });
  const InstanceId instance = attachReady(runtime, "Caller");

  const CallRecord record = runCall(runtime, instance, "Run");
  EXPECT_EQ(record.state, CallState::Failed);
  EXPECT_EQ(record.status, Status::FunctionNotFound);
  ASSERT_EQ(reports.size(), 1u);
  const NativeDiagnostic& report = reports.front();
  EXPECT_EQ(report.script, "Game");
  EXPECT_EQ(report.function, "ShakeCamera");
  ASSERT_EQ(report.args.size(), 1u);
  EXPECT_EQ(report.args[0].integer, 3);
  EXPECT_EQ(report.self.type, ValueType::None);
  EXPECT_EQ(report.callerInstance, instance);
  EXPECT_EQ(report.callerOwner, kQuest);
  EXPECT_EQ(report.callerScript, "Caller");
  EXPECT_EQ(report.callerFunction, "Run");
  EXPECT_EQ(report.line, 42);
  EXPECT_FALSE(report.declared);
}

TEST(PapyrusNativeDiagnostics, OnlyDeclinedNativesAreReported) {
  const PexObject kit = scriptOf("Kit", "", {declaredNative("Decline"), declaredNative("Silent"), declaredNative("Broken"),
                                             declaredNative("Missing"), declaredNative("Works")});
  const PexObject caller = scriptOf("Caller", "",
                                    {method("Decline", {callStatic("Kit", "Decline"), ret()}),
                                     method("Silent", {callStatic("Kit", "Silent"), ret()}),
                                     method("Broken", {callStatic("Kit", "Broken"), ret()}),
                                     method("Missing", {callStatic("Kit", "Missing"), ret()}),
                                     method("Works", {callStatic("Kit", "Works"), ret()}),
                                     method("Trace", {ins("callstatic", {id("Debug"), id("Trace"), id("::NoneVar"),
                                                                         number(1), number(0)}),
                                                      ret()})});
  Runtime runtime({&kit, &caller});
  runtime.registerNative("Kit", "Decline", hostNative(false, Status::FunctionNotFound));
  runtime.registerNative("Kit", "Silent", hostNative(false, Status::Ok));
  runtime.registerNative("Kit", "Broken", hostNative(false, Status::HostError));
  runtime.registerNative("Kit", "Works", hostNative(true, Status::Ok));
  std::vector<std::string> reported;
  runtime.setNativeDiagnostics(
      [&reported](const NativeDiagnostic& report) { reported.push_back(report.function + (report.declared ? "+" : "-")); });
  const InstanceId instance = attachReady(runtime, "Caller");

  EXPECT_EQ(runCall(runtime, instance, "Decline").state, CallState::Failed);
  EXPECT_EQ(runCall(runtime, instance, "Silent").state, CallState::Failed);
  EXPECT_EQ(runCall(runtime, instance, "Broken").state, CallState::Failed);
  EXPECT_EQ(runCall(runtime, instance, "Missing").state, CallState::Failed);
  EXPECT_EQ(runCall(runtime, instance, "Works").state, CallState::Done);
  EXPECT_EQ(runCall(runtime, instance, "Trace").state, CallState::Done);
  EXPECT_EQ(reported, (std::vector<std::string>{"Decline+", "Silent+", "Missing+"}));
}

// Constraint: detects a lost per-(script, function) unwired-native tally, or bound/pure natives leaking into it.
TEST(PapyrusNativeDiagnostics, UnboundNativeHitsCountPerScriptAndFunctionWithoutACallback) {
  const PexObject kit = scriptOf("Kit", "", {declaredNative("Works")});
  const PexObject caller = scriptOf("Caller", "",
                                    {method("Shake", {callStatic("Game", "ShakeCamera"), ret()}),
                                     method("ShakeFolded", {callStatic("game", "shakecamera"), ret()}),
                                     method("God", {callStatic("Debug", "SetGodMode"), ret()}),
                                     method("Works", {callStatic("Kit", "Works"), ret()}),
                                     method("Trace", {ins("callstatic", {id("Debug"), id("Trace"), id("::NoneVar"),
                                                                         number(1), number(0)}),
                                                      ret()})});
  Runtime runtime({&kit, &caller});
  runtime.registerNative("Kit", "Works", hostNative(true, Status::Ok));
  const InstanceId instance = attachReady(runtime, "Caller");
  EXPECT_TRUE(runtime.unboundNativeHits().empty());

  runCall(runtime, instance, "Shake");
  runCall(runtime, instance, "ShakeFolded");
  runCall(runtime, instance, "God");
  EXPECT_EQ(runCall(runtime, instance, "Works").state, CallState::Done);
  EXPECT_EQ(runCall(runtime, instance, "Trace").state, CallState::Done);

  const std::vector<UnboundNativeHit> hits = runtime.unboundNativeHits();
  ASSERT_EQ(hits.size(), 2u);
  EXPECT_EQ(hits[0].script, "Debug");
  EXPECT_EQ(hits[0].function, "SetGodMode");
  EXPECT_EQ(hits[0].count, 1u);
  EXPECT_EQ(hits[1].script, "Game");
  EXPECT_EQ(hits[1].function, "ShakeCamera");
  EXPECT_EQ(hits[1].count, 2u);

  runtime.setDiagnosticsEnabled(false);
  runCall(runtime, instance, "Shake");
  EXPECT_EQ(runtime.unboundNativeHits().size(), 2u);
  EXPECT_EQ(runtime.unboundNativeHits()[1].count, 2u);
  runtime.resetUnboundNativeHits();
  EXPECT_TRUE(runtime.unboundNativeHits().empty());
}

TEST(PapyrusNativeDiagnostics, DebugLogAndProfilingNativesAreQuietNoOps) {
  PexFunction open = method("Open", {ins("callstatic", {id("Debug"), id("OpenUserLog"), id("::temp0"), text("log")}),
                                      ins("callstatic", {id("Debug"), id("Trace"), id("::NoneVar"), text("hi"), number(0)}),
                                      ins("return", {id("::temp0")})});
  open.returnType = "Bool";
  open.locals.push_back(fo4::pex::PexTypedName{"::temp0", "Bool"});
  const PexObject caller = scriptOf("Caller", "", {open});
  Runtime compiled({&caller});
  for (const char* function : {"Trace", "TraceFunction", "TraceStack", "CloseUserLog", "DumpAliasData",
                               "DumpEventRegistrations", "StartScriptProfiling", "StopScriptProfiling",
                               "StartStackProfiling", "StopStackProfiling", "StartStackRootProfiling",
                               "StopStackRootProfiling", "TraceUser", "OpenUserLog"}) {
    EXPECT_EQ(compiled.nativeBinding("Debug", function), fo4::papyrus::NativeBinding::BuiltIn) << function;
  }
  for (const char* function : {"MessageBox", "Notification", "QuitGame", "SetGodMode", "EnableAI"}) {
    EXPECT_EQ(compiled.nativeBinding("Debug", function), fo4::papyrus::NativeBinding::None) << function;
  }
  int reports = 0;
  compiled.setNativeDiagnostics([&reports](const NativeDiagnostic&) { reports += 1; });
  const CallRecord record = runCall(compiled, attachReady(compiled, "Caller"), "Open");
  EXPECT_EQ(record.state, CallState::Done) << record.detail;
  EXPECT_EQ(record.value.type, ValueType::Bool);
  EXPECT_TRUE(record.value.boolean);
  EXPECT_EQ(reports, 0);
}

TEST(PapyrusNativeDiagnostics, OwnScriptEventsNothingDispatchedAreListedPerInstance) {
  PexFunction helper = method("OnLoad", {ret()});
  helper.isGlobal = true;
  const PexObject base = scriptOf("BaseProbe", "", {method("OnActivate", {ret()}), method("OnInit", {ret()})});
  PexObject quest = scriptOf("QuestProbe", "BaseProbe",
                             {method("OnInit", {ret()}), method("OnStageSet", {ret()}),
                              method("OnTimer", {ret()}), method("::remote_Actor_OnDeath", {ret()}),
                              method("Helper", {ret()}), helper});
  PexState busy;
  busy.name = "Busy";
  busy.functions.push_back(method("OnBeginState", {ret()}));
  quest.states.push_back(std::move(busy));
  Runtime runtime({&base, &quest});
  const InstanceId instance = attachReady(runtime, "QuestProbe");
  EXPECT_EQ(runtime.sendEvent(instance, "onstageset", {}), Status::Ok);

  const auto names = [&runtime] {
    std::set<std::string> found;
    for (const UndispatchedEvent& event : runtime.undispatchedEvents()) found.insert(event.event);
    return found;
  };
  const std::vector<UndispatchedEvent> events = runtime.undispatchedEvents();
  ASSERT_FALSE(events.empty());
  EXPECT_EQ(events.front().instance, instance);
  EXPECT_EQ(events.front().owner, kQuest);
  EXPECT_EQ(events.front().script, "QuestProbe");
  EXPECT_EQ(names(), (std::set<std::string>{"::remote_Actor_OnDeath", "OnBeginState", "OnTimer"}));

  EXPECT_EQ(runtime.sendEvent(instance, "OnTimer", {}), Status::Ok);
  EXPECT_EQ(names(), (std::set<std::string>{"::remote_Actor_OnDeath", "OnBeginState"}));
  runtime.setDiagnosticsEnabled(false);
  EXPECT_TRUE(runtime.undispatchedEvents().empty());
}

TEST(PapyrusNativeDiagnostics, DisabledDiagnosticsStayQuiet) {
  const PexObject caller = scriptOf("Caller", "", {method("Run", {callStatic("Game", "ShakeCamera"), ret()})});
  Runtime runtime({&caller});
  int reports = 0;
  runtime.setNativeDiagnostics([&reports](const NativeDiagnostic&) { reports += 1; });
  runtime.setDiagnosticsEnabled(false);
  const InstanceId instance = attachReady(runtime, "Caller");
  EXPECT_EQ(runCall(runtime, instance, "Run").status, Status::FunctionNotFound);
  EXPECT_EQ(reports, 0);
  runtime.setDiagnosticsEnabled(true);
  EXPECT_EQ(runCall(runtime, instance, "Run").status, Status::FunctionNotFound);
  EXPECT_EQ(reports, 1);
}

struct Captured {
  int calls{0};
  std::string summary;
  std::uint64_t callerInstance{0};
  radicle_papyrus_owner_kind ownerKind{RADICLE_PAPYRUS_OWNER_RUNTIME_INSTANCE};
};

void captureDiagnostic(void* user, const radicle_papyrus_native_diagnostic* diagnostic) {
  auto* captured = static_cast<Captured*>(user);
  captured->calls += 1;
  captured->callerInstance = diagnostic->caller_instance;
  captured->ownerKind = diagnostic->owner_kind;
  const std::int32_t first = diagnostic->arg_count > 0 ? radicle_papyrus_value_int_of(diagnostic->args[0]) : -1;
  captured->summary = std::string(diagnostic->script) + "." + diagnostic->function + "(" +
                      std::to_string(diagnostic->arg_count) + ":" + std::to_string(first) + ") self " +
                      (diagnostic->self != nullptr ? "set" : "none") + " from " + diagnostic->owner_base_form_key +
                      " " + diagnostic->caller_script + "." + diagnostic->caller_function + " line " +
                      std::to_string(diagnostic->line) + " declared " + std::to_string(diagnostic->declared);
}

TEST(PapyrusNativeDiagnostics, CApiReportsLinesFromPexDebugInfoAndListsEvents) {
  PexFile model;
  model.majorVersion = 3;
  model.minorVersion = 9;
  model.gameId = 2;
  model.sourceFileName = "Caller.psc";
  model.objects.push_back(scriptOf("Caller", "", {method("Run", {callStatic("Game", "ShakeCamera"), ret()}),
                                                  method("OnStageSet", {ret()})}));
  model.hasDebugInfo = true;
  model.debugFunctions.push_back(PexDebugFunction{"Caller", "", "Run", 0, {17, 18}});
  model.rebuildStringTable();
  const std::vector<std::uint8_t> bytes = model.toBytes();
  radicle_pex* pex = nullptr;
  ASSERT_EQ(radicle_pex_parse(bytes.data(), bytes.size(), &pex), RADICLE_STATUS_OK);
  radicle_papyrus_runtime* runtime = nullptr;
  ASSERT_EQ(radicle_papyrus_runtime_create(nullptr, &runtime), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_papyrus_runtime_add_pex(runtime, pex), RADICLE_STATUS_OK);

  Captured captured;
  radicle_papyrus_diagnostic_callbacks callbacks{};
  callbacks.user = &captured;
  callbacks.unbound_native = captureDiagnostic;
  EXPECT_EQ(radicle_papyrus_runtime_set_diagnostics(runtime, &callbacks), RADICLE_STATUS_INVALID_ARGUMENT);
  callbacks.struct_size = sizeof(callbacks);
  ASSERT_EQ(radicle_papyrus_runtime_set_diagnostics(runtime, &callbacks), RADICLE_STATUS_OK);

  std::uint64_t instance = 0;
  ASSERT_EQ(radicle_papyrus_runtime_attach(runtime, "Caller", RADICLE_PAPYRUS_OWNER_FORM, "000820:Base.esm", nullptr,
                                           &instance),
            RADICLE_STATUS_OK);
  radicle_papyrus_status status = RADICLE_PAPYRUS_STATUS_HOST_ERROR;
  ASSERT_EQ(radicle_papyrus_runtime_initialize(runtime, instance, &status), RADICLE_STATUS_OK);
  std::uint64_t ticket = 0;
  ASSERT_EQ(radicle_papyrus_runtime_call_function(runtime, instance, "Run", nullptr, 0, &ticket, &status),
            RADICLE_STATUS_OK);
  radicle_papyrus_step_result step{};
  ASSERT_EQ(radicle_papyrus_runtime_step(runtime, 512, &step), RADICLE_STATUS_OK);

  EXPECT_EQ(captured.calls, 1);
  EXPECT_EQ(captured.summary, "Game.ShakeCamera(1:3) self none from 000820:Base.esm Caller.Run line 17 declared 0");
  EXPECT_EQ(captured.callerInstance, instance);
  EXPECT_EQ(captured.ownerKind, RADICLE_PAPYRUS_OWNER_FORM);

  std::uint64_t eventInstance = 0;
  const char* event = nullptr;
  ASSERT_EQ(radicle_papyrus_runtime_undispatched_event(runtime, 0, &eventInstance, &event), RADICLE_STATUS_OK);
  EXPECT_EQ(eventInstance, instance);
  EXPECT_STREQ(event, "OnStageSet");
  EXPECT_EQ(radicle_papyrus_runtime_undispatched_event(runtime, 1, &eventInstance, &event), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_papyrus_runtime_undispatched_event(runtime, 0, nullptr, &event), RADICLE_STATUS_INVALID_ARGUMENT);

  ASSERT_EQ(radicle_papyrus_runtime_set_diagnostics_enabled(runtime, 0), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_papyrus_runtime_undispatched_event(runtime, 0, &eventInstance, &event), RADICLE_STATUS_NOT_FOUND);
  ASSERT_EQ(radicle_papyrus_runtime_set_diagnostics(runtime, nullptr), RADICLE_STATUS_OK);
  radicle_papyrus_runtime_destroy(runtime);
  radicle_pex_destroy(pex);
}

// Constraint: detects the C export losing or double-counting a hit, or a reset that leaves the snapshot behind.
TEST(PapyrusNativeDiagnostics, CApiListsUnboundNativeHitsWithoutACallbackAndResets) {
  PexFile model;
  model.majorVersion = 3;
  model.minorVersion = 9;
  model.gameId = 2;
  model.sourceFileName = "Caller.psc";
  model.objects.push_back(scriptOf("Caller", "", {method("Shake", {callStatic("Game", "ShakeCamera"), ret()}),
                                                  method("God", {callStatic("Debug", "SetGodMode"), ret()})}));
  model.rebuildStringTable();
  const std::vector<std::uint8_t> bytes = model.toBytes();
  radicle_pex* pex = nullptr;
  ASSERT_EQ(radicle_pex_parse(bytes.data(), bytes.size(), &pex), RADICLE_STATUS_OK);
  radicle_papyrus_runtime* runtime = nullptr;
  ASSERT_EQ(radicle_papyrus_runtime_create(nullptr, &runtime), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_papyrus_runtime_add_pex(runtime, pex), RADICLE_STATUS_OK);
  std::uint64_t instance = 0;
  ASSERT_EQ(radicle_papyrus_runtime_attach(runtime, "Caller", RADICLE_PAPYRUS_OWNER_FORM, "000820:Base.esm", nullptr,
                                           &instance),
            RADICLE_STATUS_OK);
  radicle_papyrus_status status = RADICLE_PAPYRUS_STATUS_HOST_ERROR;
  ASSERT_EQ(radicle_papyrus_runtime_initialize(runtime, instance, &status), RADICLE_STATUS_OK);

  const char* script = nullptr;
  const char* function = nullptr;
  std::uint64_t count = 0;
  EXPECT_EQ(radicle_papyrus_runtime_unbound_native_hit(runtime, 0, &script, &function, &count),
            RADICLE_STATUS_NOT_FOUND);

  for (const char* name : {"Shake", "God", "Shake"}) {
    std::uint64_t ticket = 0;
    ASSERT_EQ(radicle_papyrus_runtime_call_function(runtime, instance, name, nullptr, 0, &ticket, &status),
              RADICLE_STATUS_OK);
    radicle_papyrus_step_result step{};
    ASSERT_EQ(radicle_papyrus_runtime_step(runtime, 512, &step), RADICLE_STATUS_OK);
  }

  ASSERT_EQ(radicle_papyrus_runtime_unbound_native_hit(runtime, 0, &script, &function, &count), RADICLE_STATUS_OK);
  EXPECT_STREQ(script, "Debug");
  EXPECT_STREQ(function, "SetGodMode");
  EXPECT_EQ(count, 1u);
  ASSERT_EQ(radicle_papyrus_runtime_unbound_native_hit(runtime, 1, &script, &function, &count), RADICLE_STATUS_OK);
  EXPECT_STREQ(script, "Game");
  EXPECT_STREQ(function, "ShakeCamera");
  EXPECT_EQ(count, 2u);
  EXPECT_EQ(radicle_papyrus_runtime_unbound_native_hit(runtime, 2, &script, &function, &count),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_papyrus_runtime_unbound_native_hit(runtime, 0, nullptr, &function, &count),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_papyrus_runtime_unbound_native_hit(nullptr, 0, &script, &function, &count),
            RADICLE_STATUS_INVALID_ARGUMENT);

  ASSERT_EQ(radicle_papyrus_runtime_reset_unbound_native_hits(runtime), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_papyrus_runtime_unbound_native_hit(runtime, 0, &script, &function, &count),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_papyrus_runtime_reset_unbound_native_hits(nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_papyrus_runtime_destroy(runtime);
  radicle_pex_destroy(pex);
}

}  // namespace
