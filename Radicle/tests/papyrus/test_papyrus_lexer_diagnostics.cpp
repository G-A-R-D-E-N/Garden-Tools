#include <gtest/gtest.h>
#include "fo4/c_api_papyrus.h"
#include "fo4/c_api_papyrus_runtime.h"
#include "fo4/c_api_pex.h"
#include "fo4/papyrus/runtime.hpp"
#include <fo4/papyrus/diagnostic.hpp>
#include "papyrus_test_helpers.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test_papyrus_lexer {
namespace {

using fo4::papyrus::Lexer;
using fo4::papyrus::TokenKind;

std::vector<TokenKind> kinds(std::string_view source) {
  std::vector<TokenKind> out;
  for (const auto& token : Lexer::lex(source).tokens) out.push_back(token.kind);
  return out;
}

}  // namespace

// Port of PET's native PapyrusLexerTests: every name below must keep stating the behaviour it pins.

TEST(PapyrusLexer, KeywordsAreCaseInsensitive) {
  const std::vector<std::pair<std::string, TokenKind>> cases{
      {"ScriptName", TokenKind::ScriptName},
      {"scriptname", TokenKind::ScriptName},
      {"SCRIPTNAME", TokenKind::ScriptName},
      {"EndIf", TokenKind::EndIf},
      {"endif", TokenKind::EndIf},
      {"AutoReadOnly", TokenKind::AutoReadOnly},
  };
  for (const auto& [word, expected] : cases) {
    EXPECT_EQ(Lexer::lex(word).tokens[0].kind, expected) << word;
  }
}

TEST(PapyrusLexer, KeywordTableMatchesTheLanguageReferenceCount) {
  EXPECT_EQ(fo4::papyrus::Keywords::all().size(), 45u);
}

TEST(PapyrusLexer, KeywordInsideAnIdentifierIsNotAKeyword) {
  EXPECT_EQ(Lexer::lex("IfState").tokens[0].kind, TokenKind::Identifier);
  EXPECT_EQ(Lexer::lex("_ifs").tokens[0].kind, TokenKind::Identifier);
}

TEST(PapyrusLexer, NewlineTerminatesAStatement) {
  const auto expected = std::vector<TokenKind>{
      TokenKind::Identifier, TokenKind::Newline, TokenKind::Identifier, TokenKind::EndOfFile};
  EXPECT_EQ(kinds("x\ny"), expected);
}

TEST(PapyrusLexer, BackslashContinuesAStatement) {
  const auto expected = std::vector<TokenKind>{
      TokenKind::Identifier, TokenKind::Assign, TokenKind::IntLiteral,
      TokenKind::Plus, TokenKind::IntLiteral, TokenKind::EndOfFile};
  EXPECT_EQ(kinds("x = 1 + \\\n 2"), expected);
}

TEST(PapyrusLexer, ContinuationJoinsWhenACommentFollowsTheBackslash) {
  const auto expected = std::vector<TokenKind>{
      TokenKind::Identifier, TokenKind::Assign, TokenKind::IntLiteral,
      TokenKind::Plus, TokenKind::IntLiteral, TokenKind::EndOfFile};
  EXPECT_EQ(kinds("x = 1 + \\ ; keep going\n 2"), expected);
}

TEST(PapyrusLexer, BackslashInsideACommentDoesNotContinueTheLine) {
  const auto expected = std::vector<TokenKind>{
      TokenKind::Newline, TokenKind::Identifier, TokenKind::EndOfFile};
  EXPECT_EQ(kinds("; comment \\\nx"), expected);
}

TEST(PapyrusLexer, SingleLineCommentRunsToEndOfLine) {
  const auto expected = std::vector<TokenKind>{
      TokenKind::Identifier, TokenKind::Newline, TokenKind::Identifier, TokenKind::EndOfFile};
  EXPECT_EQ(kinds("a ; b c d\ne"), expected);
}

TEST(PapyrusLexer, BlockCommentSpansLinesAndIsNotASingleLineComment) {
  const auto expected = std::vector<TokenKind>{
      TokenKind::Identifier, TokenKind::Identifier, TokenKind::EndOfFile};
  EXPECT_EQ(kinds("a ;/ still\ncommented\n/; b"), expected);
}

TEST(PapyrusLexer, UnterminatedBlockCommentIsReported) {
  const auto result = Lexer::lex("a ;/ never closed");
  ASSERT_EQ(result.diagnostics.size(), 1u);
  EXPECT_EQ(result.diagnostics[0].code, fo4::papyrus::DiagnosticCode::UnterminatedBlockComment);
}

TEST(PapyrusLexer, DocCommentIsATokenCarryingItsInnerText) {
  const auto result = Lexer::lex("{hello\nworld}");
  EXPECT_EQ(result.tokens[0].kind, TokenKind::DocComment);
  EXPECT_EQ(result.tokens[0].text, "hello\nworld");
}

TEST(PapyrusLexer, StringEscapesAreDecodedIntoTheTokenText) {
  EXPECT_EQ(Lexer::lex("\"a\\nb\\t\\\"c\\\"\"").tokens[0].text, "a\nb\t\"c\"");
}

TEST(PapyrusLexer, UnknownEscapeKeepsBothCharactersSoWindowsPathsSurvive) {
  EXPECT_EQ(Lexer::lex("\"Data\\Scripts\"").tokens[0].text, "Data\\Scripts");
}

TEST(PapyrusLexer, UnterminatedStringIsCutAtTheLineEndAndReported) {
  const auto result = Lexer::lex("\"oops\nx");
  ASSERT_EQ(result.diagnostics.size(), 1u);
  EXPECT_EQ(result.diagnostics[0].code, fo4::papyrus::DiagnosticCode::UnterminatedString);
  bool sawIdentifier = false;
  for (const auto& token : result.tokens) {
    if (token.kind == TokenKind::Identifier) sawIdentifier = true;
  }
  EXPECT_TRUE(sawIdentifier);
}

TEST(PapyrusLexer, NumericLiteralKinds) {
  const std::vector<std::pair<std::string, TokenKind>> cases{
      {"10", TokenKind::IntLiteral},
      {"0x1F2C8", TokenKind::IntLiteral},
      {"0XAB", TokenKind::IntLiteral},
      {"1.5234", TokenKind::FloatLiteral},
      {"60.0f", TokenKind::FloatLiteral},
      {"3F", TokenKind::FloatLiteral},
  };
  for (const auto& [source, expected] : cases) {
    EXPECT_EQ(Lexer::lex(source).tokens[0].kind, expected) << source;
  }
}

TEST(PapyrusLexer, MinusIsAnOperatorNotPartOfTheLiteral) {
  const auto expected = std::vector<TokenKind>{
      TokenKind::Identifier, TokenKind::Minus, TokenKind::IntLiteral, TokenKind::EndOfFile};
  EXPECT_EQ(kinds("a-1"), expected);
}

TEST(PapyrusLexer, HexLiteralWithoutDigitsIsReported) {
  const auto result = Lexer::lex("0x");
  ASSERT_EQ(result.diagnostics.size(), 1u);
  EXPECT_EQ(result.diagnostics[0].code, fo4::papyrus::DiagnosticCode::MalformedNumber);
}

TEST(PapyrusLexer, TwoCharacterOperatorsWinOverOneCharacterOnes) {
  const auto expected = std::vector<TokenKind>{
      TokenKind::Identifier, TokenKind::Equal,
      TokenKind::Identifier, TokenKind::NotEqual,
      TokenKind::Identifier, TokenKind::GreaterEqual,
      TokenKind::Identifier, TokenKind::LessEqual,
      TokenKind::Identifier, TokenKind::And,
      TokenKind::Identifier, TokenKind::Or,
      TokenKind::Identifier, TokenKind::PlusAssign,
      TokenKind::IntLiteral,
      TokenKind::EndOfFile};
  EXPECT_EQ(kinds("a == b != c >= d <= e && f || g += 1"), expected);
}

TEST(PapyrusLexer, SpansCarryOneBasedLineAndColumn) {
  const auto tokens = Lexer::lex("ab\n  cd").tokens;
  const auto cd = std::find_if(tokens.begin(), tokens.end(),
                               [](const auto& token) { return token.text == "cd"; });
  ASSERT_NE(cd, tokens.end());
  EXPECT_EQ(cd->span.line, 2);
  EXPECT_EQ(cd->span.column, 3);
  EXPECT_EQ(cd->span.start, 5);
  EXPECT_EQ(cd->span.length, 2);
}

TEST(PapyrusLexer, CarriageReturnsDoNotShiftLineNumbers) {
  const auto tokens = Lexer::lex("a\r\nb\r\nc").tokens;
  const auto c = std::find_if(tokens.begin(), tokens.end(),
                              [](const auto& token) { return token.text == "c"; });
  ASSERT_NE(c, tokens.end());
  EXPECT_EQ(c->span.line, 3);
}

TEST(PapyrusLexer, UnexpectedCharacterIsReportedAndSkipped) {
  const auto result = Lexer::lex("a @ b");
  ASSERT_EQ(result.diagnostics.size(), 1u);
  EXPECT_EQ(result.diagnostics[0].code, fo4::papyrus::DiagnosticCode::UnexpectedCharacter);
  std::size_t identifiers = 0;
  for (const auto& token : result.tokens) {
    if (token.kind == TokenKind::Identifier) ++identifiers;
  }
  EXPECT_EQ(identifiers, 2u);
}

// Constraint: '#' must stay a qualifier separator for decompiled Script#Struct names.
TEST(PapyrusLexer, HashLexesAsAQualifierSeparatorNotAnUnexpectedCharacter) {
  const auto result = Lexer::lex("a # b");
  EXPECT_TRUE(result.diagnostics.empty());
  const auto hash = std::find_if(result.tokens.begin(), result.tokens.end(),
                                 [](const auto& token) { return token.kind == TokenKind::Hash; });
  ASSERT_NE(hash, result.tokens.end());
  EXPECT_EQ(hash->text, "#");
}

TEST(PapyrusLexer, ManyConsecutiveUnexpectedCharactersDoNotOverflowStack) {
  const std::string input = std::string(20000, '@') + " ok";
  const auto result = Lexer::lex(input);
  ASSERT_FALSE(result.diagnostics.empty());
  EXPECT_EQ(result.diagnostics[0].code, fo4::papyrus::DiagnosticCode::UnexpectedCharacter);
  const auto ok = std::find_if(result.tokens.begin(), result.tokens.end(),
                               [](const auto& token) { return token.text == "ok"; });
  ASSERT_NE(ok, result.tokens.end());
  EXPECT_EQ(ok->kind, TokenKind::Identifier);
}
} // namespace test_papyrus_lexer

namespace test_papyrus_native_diagnostics {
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

using fo4::papyrus_test_helpers::opcodeOf;

using fo4::papyrus_test_helpers::id;

using fo4::papyrus_test_helpers::number;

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
  const PexObject form = scriptOf("Form", "", {});
  const PexObject effect = scriptOf("ActiveMagicEffect", "", {});
  const PexObject alias = scriptOf("Alias", "", {});
  Runtime profiled({&form, &effect, &alias});
  for (const char* script : {"Form", "ActiveMagicEffect", "Alias"}) {
    for (const char* function : {"StartObjectProfiling", "StopObjectProfiling"}) {
      EXPECT_EQ(profiled.nativeBinding(script, function), fo4::papyrus::NativeBinding::BuiltIn) << script << function;
    }
  }
  EXPECT_EQ(profiled.nativeBinding("Form", "GetName"), fo4::papyrus::NativeBinding::None);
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

// Regression: a script restored from a save runs OnInit again and repeats its side effects.
TEST(PapyrusNativeDiagnostics, MarkedInstancesBecomeReadyWithoutRunningOnInit) {
  const PexObject caller = scriptOf("Caller", "",
      {method("OnInit", {callStatic("Kit", "Mark"), ret()}), method("Run", {ret()})});
  Runtime runtime({&caller});
  int marks = 0;
  NativeRegistration mark;
  mark.body = [&marks](const Value&, const std::vector<Value>&, Value& out, Status&) {
    out = fo4::papyrus::noneValue();
    ++marks;
    return true;
  };
  runtime.registerNative("Kit", "Mark", mark);
  const auto attached = runtime.attachWithProperties("Caller", kQuest, {});
  ASSERT_TRUE(attached.instance.has_value()) << attached.reason;
  runtime.setGate([](std::string_view) { return false; });
  EXPECT_EQ(runtime.markInitialized(*attached.instance), Status::GateRefused);
  runtime.setGate({});
  EXPECT_EQ(runtime.markInitialized(*attached.instance), Status::Ok);
  EXPECT_EQ(runtime.initialize(*attached.instance), Status::Ok);
  EXPECT_EQ(runCall(runtime, *attached.instance, "Run").status, Status::Ok);
  EXPECT_EQ(marks, 0);
  EXPECT_EQ(runtime.markInitialized(*attached.instance + 100), Status::HostError);
}

// Regression: with skipping on, one unbound declared native still ends the script and later calls never run.
TEST(PapyrusNativeDiagnostics, SkippingUnboundDeclaredNativesLetsTheScriptContinue) {
  const PexObject caller = scriptOf("Caller", "",
      {method("Run", {callStatic("Game", "ShakeCamera"), callStatic("Kit", "Mark"), ret()}),
       method("Unknown", {callStatic("Game", "NotDeclared"), ret()})});
  const PexObject game = scriptOf("Game", "", {declaredNative("ShakeCamera")});
  Runtime runtime({&caller, &game});
  int marks = 0;
  int reports = 0;
  NativeRegistration mark;
  mark.body = [&marks](const Value&, const std::vector<Value>&, Value& out, Status&) {
    out = fo4::papyrus::noneValue();
    ++marks;
    return true;
  };
  runtime.registerNative("Kit", "Mark", mark);
  runtime.setNativeDiagnostics([&reports](const NativeDiagnostic&) { reports += 1; });
  const InstanceId instance = attachReady(runtime, "Caller");
  EXPECT_EQ(runCall(runtime, instance, "Run").status, Status::FunctionNotFound);
  EXPECT_EQ(marks, 0);
  runtime.setSkipUnboundNatives(true);
  EXPECT_EQ(runCall(runtime, instance, "Run").status, Status::Ok);
  EXPECT_EQ(marks, 1);
  EXPECT_EQ(reports, 2);
  EXPECT_EQ(runCall(runtime, instance, "Unknown").status, Status::FunctionNotFound);
  NativeRegistration declined;
  declined.body = [](const Value&, const std::vector<Value>&, Value&, Status& status) {
    status = Status::FunctionNotFound;
    return false;
  };
  runtime.registerNative("Game", "ShakeCamera", declined);
  EXPECT_EQ(runCall(runtime, instance, "Run").status, Status::FunctionNotFound);
  EXPECT_EQ(marks, 1);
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

// Constraint: detects an entry-point call of an unbound native vanishing from the hit tally, or a bound one being counted.
TEST(PapyrusNativeDiagnostics, DirectEntryCallOfAnUnboundNativeIsCounted) {
  const PexObject kit = scriptOf("Kit", "", {declaredNative("Gone"), declaredNative("Works")});
  Runtime runtime({&kit});
  runtime.registerNative("Kit", "Works", hostNative(true, Status::Ok));
  const InstanceId instance = attachReady(runtime, "Kit");

  Status status = Status::HostError;
  std::uint64_t ticket = runtime.submitCall(instance, "Works", {fo4::papyrus::integerValue(1)}, status);
  ASSERT_EQ(status, Status::Ok);
  runtime.runStep(512);
  CallRecord record;
  ASSERT_TRUE(runtime.takeResult(ticket, true, record));
  EXPECT_EQ(record.state, CallState::Done);
  EXPECT_TRUE(runtime.unboundNativeHits().empty());

  ticket = runtime.submitCall(instance, "Gone", {fo4::papyrus::integerValue(1)}, status);
  ASSERT_EQ(status, Status::Ok);
  runtime.runStep(512);
  ASSERT_TRUE(runtime.takeResult(ticket, true, record));
  EXPECT_EQ(record.state, CallState::Failed);
  EXPECT_EQ(record.status, Status::FunctionNotFound);
  const std::vector<UnboundNativeHit> hits = runtime.unboundNativeHits();
  ASSERT_EQ(hits.size(), 1u);
  EXPECT_EQ(hits[0].script, "Kit");
  EXPECT_EQ(hits[0].function, "Gone");
  EXPECT_EQ(hits[0].count, 1u);
}

// Constraint: detects a declared native with no binding going unlisted, a bound or built-in one being listed, or hits against a descendant script not rolling up.
TEST(PapyrusNativeDiagnostics, UnboundDeclaredNativesListWhatNothingBindsWithTheirHits) {
  const PexObject kit = scriptOf("Kit", "", {declaredNative("Gone"), declaredNative("Missing"), declaredNative("Works")});
  const PexObject kitChild = scriptOf("KitChild", "Kit", {});
  const PexObject debug = scriptOf("Debug", "", {declaredNative("Trace"), declaredNative("SetGodMode")});
  const PexObject caller = scriptOf("Caller", "",
                                    {method("Gone", {callStatic("Kit", "Gone"), ret()}),
                                     method("ChildGone", {callStatic("KitChild", "Gone"), ret()}),
                                     method("Shake", {callStatic("Game", "ShakeCamera"), ret()})});
  Runtime runtime({&kit, &kitChild, &debug, &caller});
  runtime.registerNative("Kit", "Works", hostNative(true, Status::Ok));
  EXPECT_EQ(runtime.unboundDeclaredNatives().size(), 3u);
  const InstanceId instance = attachReady(runtime, "Caller");
  runCall(runtime, instance, "Gone");
  runCall(runtime, instance, "ChildGone");
  runCall(runtime, instance, "Shake");

  const auto flat = [&runtime] {
    std::vector<std::string> out;
    for (const auto& entry : runtime.unboundDeclaredNatives()) {
      out.push_back(entry.script + "." + entry.function + "=" + std::to_string(entry.hits));
    }
    return out;
  };
  EXPECT_EQ(flat(), (std::vector<std::string>{"Debug.SetGodMode=0", "Kit.Gone=2", "Kit.Missing=0"}));

  runtime.registerNative("Kit", "Gone", hostNative(true, Status::Ok));
  EXPECT_EQ(flat(), (std::vector<std::string>{"Debug.SetGodMode=0", "Kit.Missing=0"}));
  runtime.resetUnboundNativeHits();
  EXPECT_EQ(flat(), (std::vector<std::string>{"Debug.SetGodMode=0", "Kit.Missing=0"}));
}

// Constraint: detects the C export losing an entry, reporting a bound one, or accepting a missing out pointer.
TEST(PapyrusNativeDiagnostics, CApiListsUnboundDeclaredNativesWithHits) {
  PexFile model;
  model.majorVersion = 3;
  model.minorVersion = 9;
  model.gameId = 2;
  model.sourceFileName = "Kit.psc";
  model.objects.push_back(scriptOf("Kit", "", {declaredNative("Gone"), declaredNative("Missing")}));
  model.objects.push_back(scriptOf("Caller", "", {method("Gone", {callStatic("Kit", "Gone"), ret()})}));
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
  std::uint64_t ticket = 0;
  ASSERT_EQ(radicle_papyrus_runtime_call_function(runtime, instance, "Gone", nullptr, 0, &ticket, &status),
            RADICLE_STATUS_OK);
  radicle_papyrus_step_result step{};
  ASSERT_EQ(radicle_papyrus_runtime_step(runtime, 512, &step), RADICLE_STATUS_OK);

  const char* script = nullptr;
  const char* function = nullptr;
  std::uint64_t hits = 99;
  ASSERT_EQ(radicle_papyrus_runtime_unbound_declared_native(runtime, 0, &script, &function, &hits), RADICLE_STATUS_OK);
  EXPECT_STREQ(script, "Kit");
  EXPECT_STREQ(function, "Gone");
  EXPECT_EQ(hits, 1u);
  ASSERT_EQ(radicle_papyrus_runtime_unbound_declared_native(runtime, 1, &script, &function, &hits), RADICLE_STATUS_OK);
  EXPECT_STREQ(function, "Missing");
  EXPECT_EQ(hits, 0u);
  EXPECT_EQ(radicle_papyrus_runtime_unbound_declared_native(runtime, 2, &script, &function, &hits),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(hits, 0u);
  EXPECT_EQ(radicle_papyrus_runtime_unbound_declared_native(runtime, 0, &script, &function, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_papyrus_runtime_unbound_declared_native(nullptr, 0, &script, &function, &hits),
            RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_papyrus_runtime_destroy(runtime);
  radicle_pex_destroy(pex);
}

}  // namespace
} // namespace test_papyrus_native_diagnostics
