#include <gtest/gtest.h>
#include <fo4/papyrus/parser.hpp>
#include <fo4/papyrus/papyrus_log.hpp>
#include <fo4/papyrus/ast.hpp>
#include "papyrus_test_support.hpp"
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test_papyrus_symbols {
using namespace fo4::papyrus;

namespace {

struct SourceRoot {
    std::string path = [] {
        const auto dir = std::filesystem::temp_directory_path() /
                         ("fo4re-symbols-" +
                          std::to_string(
                              std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(dir);
        return dir.string();
    }();

    ~SourceRoot() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }

    std::string write(const std::string& name, const std::string& content) {
        const auto file = (std::filesystem::path(path) / name).string();
        std::filesystem::create_directories(std::filesystem::path(file).parent_path());
        std::ofstream out(file, std::ios::binary);
        out << content;
        return file;
    }
};

std::pair<std::string, int> caret(const std::string& marked) {
    const auto pos = marked.find('|');
    if (pos == std::string::npos) throw std::runtime_error("caret marker missing");
    auto source = marked;
    source.erase(pos, 1);
    return {source, static_cast<int>(pos)};
}

int countKind(const std::vector<Symbol>& symbols, SymbolKind kind) {
    return static_cast<int>(
        std::count_if(symbols.begin(), symbols.end(),
                      [kind](const Symbol& s) { return s.kind == kind; }));
}

int countNamed(const std::vector<Symbol>& symbols, const std::string& name) {
    return static_cast<int>(
        std::count_if(symbols.begin(), symbols.end(),
                      [&name](const Symbol& s) { return s.name == name; }));
}

const Symbol& symbolNamed(const std::vector<Symbol>& symbols, const std::string& name) {
    const auto found = std::find_if(symbols.begin(), symbols.end(),
                                    [&name](const Symbol& s) { return s.name == name; });
    if (found == symbols.end()) throw std::runtime_error("no symbol named " + name);
    return *found;
}

}

TEST(PapyrusSymbols, DocumentSymbolsCoverEveryDeclarationKind) {
    auto script = Parser::parse(
        "ScriptName S extends Parent\n"
        "import Utility\n"
        "struct Point\n"
        "  float X\n"
        "endStruct\n"
        "CustomEvent Ping\n"
        "Group G\n"
        "  int Property InGroup auto\n"
        "EndGroup\n"
        "int Property Loose auto\n"
        "int myVar\n"
        "Function Fn()\n"
        "EndFunction\n"
        "Event OnActivate(ObjectReference a)\n"
        "EndEvent\n"
        "State Idle\n"
        "  Function Fn()\n"
        "  EndFunction\n"
        "EndState\n");

    const auto symbols = Symbols::documentSymbols(script);
    EXPECT_TRUE(countKind(symbols, SymbolKind::Script) == 1);
    EXPECT_TRUE(countKind(symbols, SymbolKind::Import) == 1);
    EXPECT_TRUE(countKind(symbols, SymbolKind::Struct) == 1);
    EXPECT_TRUE(countKind(symbols, SymbolKind::StructMember) == 1);
    EXPECT_TRUE(countKind(symbols, SymbolKind::CustomEvent) == 1);
    EXPECT_TRUE(countKind(symbols, SymbolKind::Group) == 1);
    EXPECT_TRUE(countKind(symbols, SymbolKind::Property) == 2);
    EXPECT_TRUE(countKind(symbols, SymbolKind::Variable) == 1);
    EXPECT_TRUE(countKind(symbols, SymbolKind::Function) == 2);
    EXPECT_TRUE(countKind(symbols, SymbolKind::Event) == 1);
    EXPECT_TRUE(countKind(symbols, SymbolKind::State) == 1);

    EXPECT_TRUE(symbolNamed(symbols, "InGroup").container == "G");
    EXPECT_TRUE(countNamed(symbols, "Fn") == 2);
}

TEST(PapyrusSymbols, DefinitionOfALocalPointsAtTheLocal) {
    const auto [source, offset] =
        caret("ScriptName S\nFunction F()\n  int counter = 0\n  counter = |counter + 1\nEndFunction\n");
    auto script = Parser::parse(source);
    ScriptIndex index;
    const auto symbol = Symbols::findDefinition(index, script, offset);
    ASSERT_TRUE(symbol.has_value());
    EXPECT_TRUE(symbol->kind == SymbolKind::Local);
    EXPECT_TRUE(symbol->name == "counter");
}

TEST(PapyrusSymbols, ALocalDeclaredAfterTheCaretDoesNotCaptureTheReference) {
    const auto [source, offset] =
        caret("ScriptName S\nint shared\nFunction F()\n  shared = |shared + 1\n  int shared = 2\nEndFunction\n");
    auto script = Parser::parse(source);
    ScriptIndex index;
    const auto symbol = Symbols::findDefinition(index, script, offset);
    ASSERT_TRUE(symbol.has_value());
    EXPECT_TRUE(symbol->kind == SymbolKind::Variable);
}

TEST(PapyrusSymbols, DefinitionOfAParameter) {
    const auto [source, offset] =
        caret("ScriptName S\nFunction F(int howMuch)\n  x = |howMuch\nEndFunction\n");
    auto script = Parser::parse(source);
    ScriptIndex index;
    const auto symbol = Symbols::findDefinition(index, script, offset);
    ASSERT_TRUE(symbol.has_value());
    EXPECT_TRUE(symbol->kind == SymbolKind::Parameter);
}

TEST(PapyrusSymbols, DefinitionOfAPropertyOnThisScript) {
    const auto [source, offset] =
        caret("ScriptName S\nint Property Health auto\nFunction F()\n  |Health = 10\nEndFunction\n");
    auto script = Parser::parse(source);
    ScriptIndex index;
    const auto symbol = Symbols::findDefinition(index, script, offset);
    ASSERT_TRUE(symbol.has_value());
    EXPECT_TRUE(symbol->kind == SymbolKind::Property);
    EXPECT_TRUE(symbol->signature == "int Property Health Auto");
}

TEST(PapyrusScriptIndex, SameSizeRewriteWithARestoredTimestampIsReparsed) {
  SourceRoot root;
  const auto file = root.write("Stamp.psc", "ScriptName Stamp\nFunction Aa()\nEndFunction\n");
  const auto stamp = std::filesystem::last_write_time(file);

  ScriptIndex index;
  const Script* first = index.parseCached(file);
  ASSERT_TRUE(first != nullptr);
  EXPECT_TRUE(index.parseCached(file) == first);

  root.write("Stamp.psc", "ScriptName Stamp\nFunction Bb()\nEndFunction\n");
  std::filesystem::last_write_time(file, stamp);

  const Script* second = index.parseCached(file);
  ASSERT_TRUE(second != nullptr);
  EXPECT_TRUE(ScriptIndex::findCallableOn(second, "Bb") != nullptr);
  EXPECT_TRUE(ScriptIndex::findCallableOn(second, "Aa") == nullptr);
}

TEST(PapyrusSymbols, DefinitionFollowsExtendsIntoTheParentScript) {
    SourceRoot root;
    root.write("Parent.psc",
               "ScriptName Parent\nFunction DoStuff()\n{Parent version}\nEndFunction\n");
    const auto [source, offset] =
        caret("ScriptName Child extends Parent\nFunction F()\n  |DoStuff()\nEndFunction\n");
    const auto childFile = root.write("Child.psc", source);

    ScriptIndex index;
    index.addRoot(root.path);
    const Script* script = index.parseCached(childFile);
    ASSERT_TRUE(script != nullptr);

    const auto symbol = Symbols::findDefinition(index, *script, offset);
    ASSERT_TRUE(symbol.has_value());
    EXPECT_TRUE(symbol->name == "DoStuff");
    EXPECT_TRUE(symbol->container == "Parent");
    EXPECT_TRUE(symbol->file.has_value());
    EXPECT_TRUE(symbol->file->ends_with("Parent.psc"));
}

TEST(PapyrusSymbols, DefinitionOfAGlobalCallThroughItsScriptName) {
    SourceRoot root;
    root.write("Utility.psc",
               "ScriptName Utility Native\nfloat Function GetCurrentRealTime() global native\n");
    const auto [source, offset] =
        caret("ScriptName S\nFunction F()\n  float t = Utility.Get|CurrentRealTime()\nEndFunction\n");
    const auto file = root.write("S.psc", source);

    ScriptIndex index;
    index.addRoot(root.path);

    const auto symbol = Symbols::findDefinition(index, *index.parseCached(file), offset);
    ASSERT_TRUE(symbol.has_value());
    EXPECT_TRUE(symbol->name == "GetCurrentRealTime");
    EXPECT_TRUE(symbol->container == "Utility");
}

TEST(PapyrusSymbols, DefinitionOfAnImportedGlobal) {
    SourceRoot root;
    root.write("Helpers.psc",
               "ScriptName Helpers\nint Function MyGlobal() global\nEndFunction\n");
    const auto [source, offset] =
        caret("ScriptName S\nimport Helpers\nFunction F()\n  x = |MyGlobal()\nEndFunction\n");
    const auto file = root.write("S.psc", source);

    ScriptIndex index;
    index.addRoot(root.path);

    const auto symbol = Symbols::findDefinition(index, *index.parseCached(file), offset);
    ASSERT_TRUE(symbol.has_value());
    EXPECT_TRUE(symbol->container == "Helpers");
}

TEST(PapyrusSymbols, DefinitionOfATypeNameLandsOnTheScript) {
    SourceRoot root;
    root.write("ObjectReference.psc", "ScriptName ObjectReference extends Form Native\n");
    const auto [source, offset] = caret("ScriptName S\nObject|Reference Property Ref auto\n");
    const auto file = root.write("S.psc", source);

    ScriptIndex index;
    index.addRoot(root.path);

    const auto symbol = Symbols::findDefinition(index, *index.parseCached(file), offset);
    ASSERT_TRUE(symbol.has_value());
    EXPECT_TRUE(symbol->kind == SymbolKind::Script);
    EXPECT_TRUE(symbol->name == "ObjectReference");
}

TEST(PapyrusSymbols, DefinitionOfTheExtendsClause) {
    SourceRoot root;
    root.write("Parent.psc", "ScriptName Parent\n");
    const auto [source, offset] = caret("ScriptName Child extends Par|ent\n");
    const auto file = root.write("Child.psc", source);

    ScriptIndex index;
    index.addRoot(root.path);

    const auto symbol = Symbols::findDefinition(index, *index.parseCached(file), offset);
    ASSERT_TRUE(symbol.has_value());
    EXPECT_TRUE(symbol->name == "Parent");
}

TEST(PapyrusSymbols, BuiltInTypesHaveNoDefinitionToJumpTo) {
    const auto [source, offset] = caret("ScriptName S\ni|nt Property X auto\n");
    auto script = Parser::parse(source);
    ScriptIndex index;
    EXPECT_TRUE(!Symbols::findDefinition(index, script, offset).has_value());
}

TEST(PapyrusSymbols, AnUnresolvableReferenceReturnsNullRatherThanAGuess) {
    const auto [source, offset] =
        caret("ScriptName S\nFunction F()\n  GetSomething().Totally|Unknown()\nEndFunction\n");
    auto script = Parser::parse(source);
    ScriptIndex index;
    EXPECT_TRUE(!Symbols::findDefinition(index, script, offset).has_value());
}

TEST(PapyrusSymbols, StandingOnADeclarationNameResolvesToThatDeclaration) {
    const auto [source, offset] = caret("ScriptName S\nint Function My|Func()\nEndFunction\n");
    auto script = Parser::parse(source);
    ScriptIndex index;
    const auto symbol = Symbols::findDefinition(index, script, offset);
    ASSERT_TRUE(symbol.has_value());
    EXPECT_TRUE(symbol->name == "MyFunc");
    EXPECT_TRUE(symbol->kind == SymbolKind::Function);
}

TEST(PapyrusSymbols, HoverShowsTheSignatureAndTheDocComment) {
    const auto [source, offset] = caret("ScriptName S\n"
                                        "int Property MyProperty auto\n"
                                        "{This property is fun}\n"
                                        "Function F()\n"
                                        "  x = |MyProperty\n"
                                        "EndFunction\n");
    auto script = Parser::parse(source);
    ScriptIndex index;
    const auto hover = Symbols::hover(index, script, offset);
    ASSERT_TRUE(hover.has_value());
    EXPECT_TRUE(*hover == "int Property MyProperty Auto\n\nThis property is fun");
}

TEST(PapyrusSymbols, HoverOnNothingReturnsNull) {
    auto script = Parser::parse("ScriptName S\n");
    ScriptIndex index;
    EXPECT_TRUE(!Symbols::hover(index, script, 100000).has_value());
}
} // namespace test_papyrus_symbols

namespace test_papyrus_source_summary {
namespace {

using fo4::papyrus::SourceSummary;
using fo4::papyrus::summarizeSource;

const fo4::papyrus::SummaryEvent* findEvent(const SourceSummary& summary, const std::string& name, const std::string& state) {
  for (const auto& event : summary.events) {
    if (event.name == name && event.state == state) return &event;
  }
  return nullptr;
}

}  // namespace

TEST(PapyrusSourceSummary, ReadsHeaderImportsPropertiesStatesAndFunctions) {
  const SourceSummary summary = summarizeSource(
      "Scriptname Summary:Probe extends ObjectReference\n"
      "Import Utility\n"
      "Int Property Count Auto\n"
      "Int Property Total AutoReadOnly\n"
      "Function Helper()\n"
      "EndFunction\n"
      "Auto State Busy\n"
      "  Function Tick()\n"
      "  EndFunction\n"
      "EndState\n");
  ASSERT_TRUE(summary.ok);
  EXPECT_EQ(summary.name, "Summary:Probe");
  EXPECT_EQ(summary.extends, "ObjectReference");
  EXPECT_EQ(summary.autoState, "Busy");
  ASSERT_EQ(summary.imports.size(), 1u);
  EXPECT_EQ(summary.imports[0], "Utility");
  ASSERT_EQ(summary.properties.size(), 2u);
  EXPECT_TRUE(summary.properties[0].isAuto);
  ASSERT_EQ(summary.states.size(), 1u);
  EXPECT_EQ(summary.states[0], "Busy");
  ASSERT_EQ(summary.functions.size(), 2u);
  EXPECT_EQ(summary.functions[0].name, "Helper");
  EXPECT_EQ(summary.functions[0].state, "");
  EXPECT_EQ(summary.functions[1].name, "Tick");
  EXPECT_EQ(summary.functions[1].state, "Busy");
}

TEST(PapyrusSourceSummary, FullPropertyIsNotAutoAndListsItsAccessors) {
  const SourceSummary summary = summarizeSource(
      "ScriptName Mixed extends Quest\n"
      "Float Property Speed Hidden\n"
      "  Float Function Get()\n"
      "    Return 1.0\n"
      "  EndFunction\n"
      "  Function Set(Float value)\n"
      "  EndFunction\n"
      "EndProperty\n"
      "Bool Property Flag = true Auto Conditional\n");
  ASSERT_TRUE(summary.ok);
  ASSERT_EQ(summary.properties.size(), 2u);
  EXPECT_EQ(summary.properties[0].name, "Speed");
  EXPECT_FALSE(summary.properties[0].isAuto);
  EXPECT_EQ(summary.properties[1].name, "Flag");
  EXPECT_TRUE(summary.properties[1].isAuto);
  ASSERT_EQ(summary.functions.size(), 2u);
  EXPECT_EQ(summary.functions[0].name, "Speed.Get");
  EXPECT_EQ(summary.functions[1].name, "Speed.Set");
}

TEST(PapyrusSourceSummary, EventCatalogKeepsParametersStatesAndCustomEvents) {
  const SourceSummary summary = summarizeSource(
      "ScriptName Actor extends ObjectReference\n"
      "Event OnDeath(Actor akKiller)\n"
      "EndEvent\n"
      "Event Actor.OnDying(Actor akKiller)\n"
      "EndEvent\n"
      "CustomEvent Ping\n"
      "Function Helper()\n"
      "EndFunction\n"
      "State Dead\n"
      "  Event OnBeginState(String oldState)\n"
      "  EndEvent\n"
      "EndState\n");
  ASSERT_TRUE(summary.ok);
  ASSERT_EQ(summary.events.size(), 4u);

  const auto* death = findEvent(summary, "OnDeath", "");
  ASSERT_NE(death, nullptr);
  EXPECT_FALSE(death->isCustom);
  ASSERT_EQ(death->parameters.size(), 1u);
  EXPECT_EQ(death->parameters[0].type, "Actor");
  EXPECT_EQ(death->parameters[0].name, "akKiller");

  EXPECT_NE(findEvent(summary, "Actor.OnDying", ""), nullptr);

  const auto* ping = findEvent(summary, "Ping", "");
  ASSERT_NE(ping, nullptr);
  EXPECT_TRUE(ping->isCustom);
  EXPECT_TRUE(ping->parameters.empty());

  const auto* begin = findEvent(summary, "OnBeginState", "Dead");
  ASSERT_NE(begin, nullptr);
  ASSERT_EQ(begin->parameters.size(), 1u);
  EXPECT_EQ(begin->parameters[0].type, "String");

  std::size_t eventFunctions = 0;
  for (const auto& function : summary.functions) {
    if (function.isEvent) ++eventFunctions;
  }
  EXPECT_EQ(eventFunctions, 4u);
}

TEST(PapyrusSourceSummary, KeepsSourceCaseOfPrimitiveParameterTypes) {
  const SourceSummary summary = summarizeSource(
      "ScriptName ObjectReference extends Form\n"
      "Event OnPackageEnd(Form[] akItems, Int aiCount, STRING asText)\n"
      "EndEvent\n");
  ASSERT_TRUE(summary.ok);
  ASSERT_EQ(summary.events.size(), 1u);
  ASSERT_EQ(summary.events[0].parameters.size(), 3u);
  EXPECT_EQ(summary.events[0].parameters[0].type, "Form");
  EXPECT_TRUE(summary.events[0].parameters[0].isArray);
  EXPECT_EQ(summary.events[0].parameters[1].type, "Int");
  EXPECT_FALSE(summary.events[0].parameters[1].isArray);
  EXPECT_EQ(summary.events[0].parameters[2].type, "STRING");
}

TEST(PapyrusSourceSummary, NativeFlagsAndSourceOrderAreKept) {
  const SourceSummary summary = summarizeSource(
      "ScriptName Mixed extends Quest\n"
      "Function Alpha(String Text, Var[] Items) Global Native\n"
      "Event OnInit()\n"
      "EndEvent\n"
      "Function Beta()\n"
      "EndFunction\n");
  ASSERT_TRUE(summary.ok);
  ASSERT_EQ(summary.functions.size(), 3u);
  EXPECT_EQ(summary.functions[0].name, "Alpha");
  EXPECT_TRUE(summary.functions[0].isNative);
  EXPECT_EQ(summary.functions[1].name, "OnInit");
  EXPECT_TRUE(summary.functions[1].isEvent);
  EXPECT_EQ(summary.functions[2].name, "Beta");
  EXPECT_FALSE(summary.functions[2].isNative);
}

TEST(PapyrusSourceSummary, RepeatedStateNamesAreMerged) {
  const SourceSummary summary = summarizeSource(
      "ScriptName Repeat extends Quest\n"
      "Auto State Idle\n"
      "  Function Wake()\n"
      "  EndFunction\n"
      "EndState\n"
      "State Idle\n"
      "EndState\n"
      "State Active\n"
      "  Function Wake()\n"
      "  EndFunction\n"
      "EndState\n");
  ASSERT_TRUE(summary.ok);
  ASSERT_EQ(summary.states.size(), 2u);
  EXPECT_EQ(summary.states[0], "Idle");
  EXPECT_EQ(summary.states[1], "Active");
  EXPECT_EQ(summary.autoState, "Idle");
}

TEST(PapyrusSourceSummary, ReportsTheFirstErrorWithItsPosition) {
  const SourceSummary summary = summarizeSource("ScriptName Odd\nInt x = 1 #\n");
  EXPECT_FALSE(summary.ok);
  EXPECT_EQ(summary.errorLine, 2);
  EXPECT_FALSE(summary.errorMessage.empty());
  EXPECT_TRUE(summary.events.empty());
  EXPECT_TRUE(summary.functions.empty());
}

TEST(PapyrusSourceSummary, ReportsTheEarliestErrorWhenALexerErrorComesLater) {
  const SourceSummary summary =
      summarizeSource("ScriptName Odd\nEvent OnX(\nEndEvent\nFunction A()\nEndFunction\nString s = \"unterminated\n");
  EXPECT_FALSE(summary.ok);
  EXPECT_LE(summary.errorLine, 3);
}

TEST(PapyrusSourceSummary, UnbalancedBlocksAreRejected) {
  for (const char* text : {
           "ScriptName Broken\nEvent OnX(\n",
           "ScriptName Broken\nFunction A()\n",
           "ScriptName Broken\nState Busy\n  Function A()\n  EndFunction\n",
           "ScriptName Broken\nEndFunction\n",
           "ScriptName Broken\nEndState\n",
           "ScriptName Broken\nFloat Property P\n  Float Function Get()\n    Return 1.0\n  EndFunction\n",
       }) {
    const SourceSummary summary = summarizeSource(text);
    EXPECT_FALSE(summary.ok) << text;
    EXPECT_GT(summary.errorLine, 0) << text;
  }
}

TEST(PapyrusSourceSummary, LexerEdgeCases) {
  EXPECT_FALSE(summarizeSource("ScriptName Odd\nString s = \"unterminated\n").ok);
  EXPECT_FALSE(summarizeSource("ScriptName Odd\n{ unterminated doc comment\n").ok);
  EXPECT_FALSE(summarizeSource("ScriptName Odd\n;/ unterminated block comment\n").ok);

  const SourceSummary commented = summarizeSource(
      "ScriptName Commented extends Quest ; trailing\n"
      ";/ block\n"
      "Function Hidden()\n"
      "EndFunction /;\n"
      "{ doc comment }\n"
      "Function Shown() ; after\n"
      "EndFunction\n");
  ASSERT_TRUE(commented.ok);
  ASSERT_EQ(commented.functions.size(), 1u);
  EXPECT_EQ(commented.functions[0].name, "Shown");

  const SourceSummary continued = summarizeSource(
      "ScriptName Continued extends Quest\n"
      "Function Wide(Int a, \\\n"
      "    Int b)\n"
      "EndFunction\n");
  ASSERT_TRUE(continued.ok);
  ASSERT_EQ(continued.functions.size(), 1u);
  EXPECT_EQ(continued.functions[0].name, "Wide");
}

TEST(PapyrusSourceSummary, HeaderlessSourceIsRejected) {
  EXPECT_FALSE(summarizeSource("Function NoHeader()\nEndFunction\n").ok);
}

TEST(PapyrusSourceSummary, ModeratelyNestedExpressionsParse) {
  std::string text = "ScriptName Deep extends Quest\nInt Function F()\n  Return ";
  const int depth = 100;
  text.append(depth, '(');
  text += "1";
  text.append(depth, ')');
  text += "\nEndFunction\n";
  const SourceSummary summary = summarizeSource(text);
  ASSERT_TRUE(summary.ok) << summary.errorMessage;
  ASSERT_EQ(summary.functions.size(), 1u);
  EXPECT_EQ(summary.functions[0].name, "F");
}

TEST(PapyrusSourceSummary, ModeratelyNestedBlocksParse) {
  std::string text = "ScriptName Deep extends Quest\nFunction F()\n";
  const int depth = 100;
  for (int i = 0; i < depth; ++i) text += "If true\n";
  for (int i = 0; i < depth; ++i) text += "EndIf\n";
  text += "EndFunction\n";
  const SourceSummary summary = summarizeSource(text);
  ASSERT_TRUE(summary.ok) << summary.errorMessage;
  ASSERT_EQ(summary.functions.size(), 1u);
}
} // namespace test_papyrus_source_summary

namespace test_papyrus_vanilla_sources {
namespace {

using Bytes = std::vector<std::uint8_t>;
using fo4::papyrus::test::ScratchRoot;

void put16(Bytes& out, std::uint16_t value) {
  out.push_back(static_cast<std::uint8_t>(value & 0xFFu));
  out.push_back(static_cast<std::uint8_t>(value >> 8));
}

void put32(Bytes& out, std::uint32_t value) {
  put16(out, static_cast<std::uint16_t>(value & 0xFFFFu));
  put16(out, static_cast<std::uint16_t>(value >> 16));
}

void putText(Bytes& out, const std::string& text) { out.insert(out.end(), text.begin(), text.end()); }

struct ZipEntry {
  std::string name;
  std::uint16_t method;
  Bytes data;
  std::uint32_t uncompressedSize;
};

Bytes buildZip(const std::vector<ZipEntry>& entries) {
  Bytes out;
  std::vector<std::uint32_t> offsets;
  for (const auto& entry : entries) {
    offsets.push_back(static_cast<std::uint32_t>(out.size()));
    put32(out, 0x04034b50u);
    put16(out, 20);
    put16(out, 0);
    put16(out, entry.method);
    put32(out, 0);
    put32(out, 0);
    put32(out, static_cast<std::uint32_t>(entry.data.size()));
    put32(out, entry.uncompressedSize);
    put16(out, static_cast<std::uint16_t>(entry.name.size()));
    put16(out, 0);
    putText(out, entry.name);
    out.insert(out.end(), entry.data.begin(), entry.data.end());
  }
  const auto centralStart = static_cast<std::uint32_t>(out.size());
  for (std::size_t i = 0; i < entries.size(); ++i) {
    const auto& entry = entries[i];
    put32(out, 0x02014b50u);
    put16(out, 20);
    put16(out, 20);
    put16(out, 0);
    put16(out, entry.method);
    put32(out, 0);
    put32(out, 0);
    put32(out, static_cast<std::uint32_t>(entry.data.size()));
    put32(out, entry.uncompressedSize);
    put16(out, static_cast<std::uint16_t>(entry.name.size()));
    put16(out, 0);
    put16(out, 0);
    put16(out, 0);
    put16(out, 0);
    put32(out, 0);
    put32(out, offsets[i]);
    putText(out, entry.name);
  }
  const auto centralSize = static_cast<std::uint32_t>(out.size()) - centralStart;
  put32(out, 0x06054b50u);
  put16(out, 0);
  put16(out, 0);
  put16(out, static_cast<std::uint16_t>(entries.size()));
  put16(out, static_cast<std::uint16_t>(entries.size()));
  put32(out, centralSize);
  put32(out, centralStart);
  put16(out, 0);
  return out;
}

std::filesystem::path writeBytes(const ScratchRoot& scratch, const std::string& relative, const Bytes& bytes) {
  const auto path = scratch.path() / relative;
  std::filesystem::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  return path;
}

Bytes storedZip(const std::string& entryName, const std::string& text) {
  return buildZip({{entryName, 0, Bytes(text.begin(), text.end()), static_cast<std::uint32_t>(text.size())}});
}

}

TEST(PapyrusVanillaSources, ReadsStoredAndDeflatedPscEntriesOnly) {
  ScratchRoot scratch("vanilla-zip");
  const Bytes deflatedA{0x4B, 0x04, 0x00};
  const Bytes stored{'S', 'c', 'r', 'i', 'p', 't'};
  const auto zip = buildZip({
      {"Fragments/QF_One.psc", 0, stored, static_cast<std::uint32_t>(stored.size())},
      {"two.psc", 8, deflatedA, 1},
      {"readme.txt", 0, stored, static_cast<std::uint32_t>(stored.size())},
      {"Folder/", 0, {}, 0},
  });
  const auto path = writeBytes(scratch, "stored-and-deflated.zip", zip);

  const auto sources = fo4::papyrus::readPscZip(path);

  ASSERT_EQ(sources.size(), 2u);
  EXPECT_EQ(sources[0].relativePath.generic_string(), "Fragments/QF_One.psc");
  EXPECT_EQ(sources[0].text, "Script");
  EXPECT_EQ(sources[1].relativePath.generic_string(), "two.psc");
  EXPECT_EQ(sources[1].text, "a");
}

TEST(PapyrusVanillaSources, RefusesUnsafeZipEntryNames) {
  ScratchRoot scratch("vanilla-unsafe");
  const Bytes body{'x'};
  for (const char* name : {"../escape.psc", "/abs.psc", "C:/drive.psc", "back\\slash.psc", "a/./b.psc"}) {
    const auto path = writeBytes(scratch, "unsafe.zip", buildZip({{name, 0, body, 1}}));
    EXPECT_THROW(fo4::papyrus::readPscZip(path), std::runtime_error) << name;
  }
}

TEST(PapyrusVanillaSources, RefusesTruncatedAndMismatchedZips) {
  ScratchRoot scratch("vanilla-truncated");
  const Bytes body{'x'};
  auto zip = buildZip({{"a.psc", 0, body, 1}});
  zip.resize(zip.size() / 2);
  EXPECT_THROW(fo4::papyrus::readPscZip(writeBytes(scratch, "truncated.zip", zip)), std::runtime_error);

  const auto sizeMismatch = buildZip({{"a.psc", 0, body, 2}});
  EXPECT_THROW(fo4::papyrus::readPscZip(writeBytes(scratch, "mismatch.zip", sizeMismatch)),
               std::runtime_error);
}

TEST(PapyrusVanillaSources, DirectoryReadIsRelativeAndSorted) {
  ScratchRoot scratch("vanilla-dir");
  scratch.write("Zeta.psc", "Scriptname Zeta\n");
  scratch.write("Sub/Alpha.psc", "Scriptname Alpha\n");
  scratch.write("notes.txt", "ignored\n");

  const auto sources = fo4::papyrus::readPscDirectory(scratch.path());

  ASSERT_EQ(sources.size(), 2u);
  EXPECT_EQ(sources[0].relativePath.generic_string(), "Sub/Alpha.psc");
  EXPECT_EQ(sources[1].relativePath.generic_string(), "Zeta.psc");
  EXPECT_TRUE(fo4::papyrus::readPscDirectory(scratch.path() / "Missing").empty());
}

TEST(PapyrusVanillaSources, ImportRootPrefersExtractedSourcesOverTheZip) {
  ScratchRoot data("vanilla-root");
  const auto folder = std::filesystem::path("Scripts") / "Source" / "Base";
  writeBytes(data, (folder / "Base.zip").string(), storedZip("FromZip.psc", "Scriptname FromZip\n"));
  EXPECT_TRUE(fo4::papyrus::loadVanillaImportRoot(data.path(), "Base").has_value());
  EXPECT_EQ(fo4::papyrus::loadVanillaImportRoot(data.path(), "Base")->sources.front().relativePath,
            std::filesystem::path("FromZip.psc"));

  data.write((folder / "Extracted.psc").string(), "Scriptname Extracted\n");
  const auto root = fo4::papyrus::loadVanillaImportRoot(data.path(), "Base");
  ASSERT_TRUE(root.has_value());
  ASSERT_EQ(root->sources.size(), 1u);
  EXPECT_EQ(root->sources[0].relativePath, std::filesystem::path("Extracted.psc"));
  EXPECT_EQ(root->root, data.path() / folder);
}

TEST(PapyrusVanillaSources, ImportRootRefusesMoreThanOneZipAndBadFolderNames) {
  ScratchRoot data("vanilla-zips");
  const auto folder = std::filesystem::path("Scripts") / "Source" / "DLC01";
  writeBytes(data, (folder / "A.zip").string(), storedZip("A.psc", "Scriptname A\n"));
  writeBytes(data, (folder / "B.zip").string(), storedZip("B.psc", "Scriptname B\n"));
  EXPECT_THROW(fo4::papyrus::loadVanillaImportRoot(data.path(), "DLC01"), std::runtime_error);
  EXPECT_THROW(fo4::papyrus::loadVanillaImportRoot(data.path(), "../Base"), std::runtime_error);
  EXPECT_THROW(fo4::papyrus::loadVanillaImportRoot(data.path(), ""), std::runtime_error);
  EXPECT_FALSE(fo4::papyrus::loadVanillaImportRoot(data.path(), "DLC02").has_value());
}

TEST(PapyrusVanillaSources, AddVanillaImportsIndexesExtractedAndZippedFoldersAsSnapshots) {
  ScratchRoot data("vanilla-imports");
  const auto source = std::filesystem::path("Scripts") / "Source";
  data.write((source / "Base" / "Quest.psc").string(), "Scriptname Quest\n");
  writeBytes(data, (source / "DLC01" / "Dlc.zip").string(),
             storedZip("DLC01/Fragments/QF_Dlc.psc", "Scriptname DLC01:Fragments:QF_Dlc Extends Quest\n"));

  fo4::papyrus::ScriptIndex index;
  const auto added = fo4::papyrus::addVanillaImports(index, data.path(), fo4::papyrus::kVanillaImportFolders);

  EXPECT_EQ(added, 2u);
  EXPECT_TRUE(index.snapshotOnly());
  EXPECT_NE(index.resolve("Quest"), nullptr);
  EXPECT_NE(index.resolve("QF_Dlc"), nullptr);
  const auto* dlc = index.resolve("DLC01:Fragments:QF_Dlc");
  ASSERT_NE(dlc, nullptr);
  const auto chain = index.baseChain(dlc);
  ASSERT_EQ(chain.size(), 2u);
  EXPECT_EQ(chain[1], index.resolve("Quest"));
}

TEST(PapyrusVanillaSources, AddVanillaImportsWithNoSourceFoldersAddsNothing) {
  ScratchRoot data("vanilla-empty");
  fo4::papyrus::ScriptIndex index;
  EXPECT_EQ(fo4::papyrus::addVanillaImports(index, data.path(), fo4::papyrus::kVanillaImportFolders), 0u);
  EXPECT_FALSE(index.snapshotOnly());
  EXPECT_EQ(index.count(), 0u);
}
} // namespace test_papyrus_vanilla_sources
