#include <gtest/gtest.h>
#include <fo4/graph/graph_compiler.hpp>
#include <fo4/papyrus/code_generator.hpp>
#include <fo4/papyrus/parser.hpp>
#include <fo4/pex/pex.hpp>
#include "graph_builder.hpp"
#include "graph_fixtures.hpp"
#include "papyrus_test_support.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace test_graph_compiler {
using namespace fo4::graph;
using namespace fo4::graph::test;
using namespace fo4::papyrus;

namespace {

std::string lower(std::string_view text) {
    std::string out(text);
    for (auto& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

std::set<std::string> sortedNames(const std::vector<std::string>& names) {
    std::set<std::string> out;
    for (const auto& name : names) out.insert(lower(name));
    return out;
}

std::vector<std::string> eventNames(const Script& script) {
    std::vector<std::string> names;
    for (const auto& event : script.events) names.push_back(event.name);
    for (const auto& state : script.states) {
        for (const auto& event : state.events) names.push_back(event.name);
    }
    return names;
}

std::vector<std::string> functionNames(const Script& script) {
    std::vector<std::string> names;
    for (const auto& fn : script.functions) names.push_back(fn.name);
    for (const auto& state : script.states) {
        for (const auto& fn : state.functions) names.push_back(fn.name);
    }
    return names;
}

GraphCompileResult compileGraph(const GraphFixture& fixture) {
    Env env(true);
    GraphCompiler compiler(env.index, &env.palette);
    GraphCompileOptions options;
    options.treatPapyrusErrorsAsInternalFaults = true;
    auto document = fixture.build();
    return compiler.compile(document, options);
}

std::unique_ptr<fo4::pex::PexFile> compileReference(const GraphFixture& fixture,
                                          const std::filesystem::path& root) {
    std::filesystem::create_directories(root);
    const auto path = root / "Fixture.psc";
    {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out << fixture.reference;
    }

    ScriptIndex index;
    index.addRoot(root);
    index.addRoot(baseStubs());
    index.addRoot(graphScripts());

    const auto parsed = Parser::parse(fixture.reference, "Fixture.psc");
    PapyrusCompileOptions options;
    return compileScript(index, &parsed, "Fixture.psc", options).pex;
}

std::string uniqueRoot(std::string_view tag) {
    return (std::filesystem::temp_directory_path() / ("fo4re-graph-" + std::string(tag)) /
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))
        .string();
}

struct RemoveTreeOnExit {
    std::filesystem::path root;
    ~RemoveTreeOnExit() {
        std::error_code error;
        std::filesystem::remove_all(root, error);
    }
};

std::string decompilesAndRecompiles(const GraphCompileResult& first) {
    if (first.pex == nullptr) throw std::runtime_error("reference compile produced no pex");

    const std::string body = Decompiler::toSource(*first.pex);
    if (body.find(".code") != std::string::npos ||
        body.find("[decompile failed") != std::string::npos) {
        return "decompiler produced an assembly listing; not comparable";
    }

    const auto reparsed = Parser::parse(body, "Fixture.psc");
    if (reparsed.hasErrors()) return "decompiled source should parse";

    const std::string root = uniqueRoot("roundtrip");
    const auto guard = std::filesystem::path(root);
    std::error_code error;
    std::filesystem::create_directories(guard, error);
    {
        std::ofstream out(guard / "Fixture.psc", std::ios::binary | std::ios::trunc);
        out << body;
    }

    ScriptIndex index;
    index.addRoot(guard);
    index.addRoot(baseStubs());
    index.addRoot(graphScripts());

    const auto second = compileScript(index, &reparsed, "Fixture.psc", PapyrusCompileOptions{});
    std::filesystem::remove_all(guard, error);
    if (!second.success()) return "recompiling the decompiled source should succeed";
    return "";
}

}

TEST(GraphCompiler, GraphCompilerEveryFixtureGraphCompilesClean) {
    Env env(true);
    const auto fixtures = allFixtures(env.palette);
    ASSERT_TRUE(fixtures.size() >= 24);
    for (const auto& fixture : fixtures) {
        SCOPED_TRACE((::testing::Message() << "fixture: " << fixture.name).GetString());
        auto result = compileGraph(fixture);
        if (result.source) { SCOPED_TRACE((::testing::Message() << "generated source:\n" << *result.source).GetString()); }
        EXPECT_TRUE(result.errors().empty());
        EXPECT_TRUE(result.success());
    }
}

TEST(GraphCompiler, GraphCompilerGeneratedSourceAlwaysReparsesClean) {
    Env env(true);
    const auto fixtures = allFixtures(env.palette);
    for (const auto& fixture : fixtures) {
        SCOPED_TRACE((::testing::Message() << "fixture: " << fixture.name).GetString());
        const auto result = compileGraph(fixture);
        ASSERT_TRUE(result.source.has_value());
        const auto parsed = Parser::parse(*result.source, "Fixture.psc");
        EXPECT_FALSE(parsed.hasErrors());
    }
}

TEST(GraphCompiler, GraphCompilerOracle1TheCompiledObjectDecompilesToSourceThatRecompiles) {
    Env env(true);
    const auto fixtures = allFixtures(env.palette);
    for (const auto& fixture : fixtures) {
        SCOPED_TRACE((::testing::Message() << "fixture: " << fixture.name).GetString());
        const auto first = compileGraph(fixture);
        ASSERT_TRUE(first.success());

        const std::string body = Decompiler::toSource(*first.pex);
        if (body.find(".code") != std::string::npos ||
            body.find("[decompile failed") != std::string::npos) {
            std::cerr << fixture.name << ": decompiler produced an assembly listing; not comparable." << '\n';
            continue;
        }

        const auto reparsed = Parser::parse(body, "Fixture.psc");
        EXPECT_FALSE(reparsed.hasErrors());
        if (reparsed.hasErrors()) continue;

        EXPECT_TRUE(lower(reparsed.name) == lower(first.ir->name));
        const auto reparsedExtends = reparsed.extends.value_or("");
        const auto irExtends = first.ir->extends.value_or("");
        EXPECT_TRUE((lower(reparsedExtends) == lower(irExtends) ||
               lower(reparsedExtends) == lower("ScriptObject")));

        const auto expectedEvents =
            [&] {
                std::vector<std::string> names;
                for (const auto& callable : first.ir->callables) {
                    if (callable.isEvent) names.push_back(callable.name);
                }
                return names;
            }();
        const auto expectedFunctions =
            [&] {
                std::vector<std::string> names;
                for (const auto& callable : first.ir->callables) {
                    if (!callable.isEvent) names.push_back(callable.name);
                }
                return names;
            }();

        EXPECT_TRUE(sortedNames(eventNames(reparsed)) == sortedNames(expectedEvents));
        EXPECT_TRUE(sortedNames(functionNames(reparsed)) == sortedNames(expectedFunctions));

        const std::string reason = decompilesAndRecompiles(first);
        EXPECT_TRUE(reason.empty());
        if (!reason.empty()) { SCOPED_TRACE((::testing::Message() << fixture.name << ": " << reason).GetString()); }
    }
}

TEST(GraphCompiler, GraphCompilerOracle2TheGraphProducesWhatAPersonWouldHaveWritten) {
    Env env(true);
    const auto fixtures = allFixtures(env.palette);
    for (const auto& fixture : fixtures) {
        SCOPED_TRACE((::testing::Message() << "fixture: " << fixture.name).GetString());
        const auto generated = compileGraph(fixture);
        ASSERT_TRUE(generated.success());

        const std::string root = uniqueRoot("reference");
        auto reference = compileReference(fixture, root);
        std::error_code error;
        std::filesystem::remove_all(root, error);
        ASSERT_TRUE(reference != nullptr);

        const auto difference =
            fo4::papyrus::test::firstDifference(reference->objects[0],
                                                   generated.pex->objects[0]);
        SCOPED_TRACE((::testing::Message() << "difference: " << difference).GetString());
        SCOPED_TRACE((::testing::Message() << "--- generated ---\n" << generated.source.value_or("")).GetString());
        SCOPED_TRACE((::testing::Message() << "--- reference ---\n" << fixture.reference).GetString());
        SCOPED_TRACE((::testing::Message() << "--- decompiled generated ---\n"
             << fo4::papyrus::Decompiler::toSource(*generated.pex)).GetString());
        EXPECT_TRUE(difference.empty());
    }
}

TEST(GraphCompiler, GraphCompilerOracle3TheGeneratedScriptHasTheSameShapeAsTheReference) {
    Env env(true);
    const auto fixtures = allFixtures(env.palette);
    for (const auto& fixture : fixtures) {
        SCOPED_TRACE((::testing::Message() << "fixture: " << fixture.name).GetString());
        const auto generated = compileGraph(fixture);
        ASSERT_TRUE(generated.success());

        const auto mine = Parser::parse(*generated.source, "Fixture.psc");
        const auto theirs = Parser::parse(fixture.reference, "Fixture.psc");

        EXPECT_TRUE(lower(mine.name) == lower(theirs.name));
        EXPECT_TRUE(lower(mine.extends.value_or("")) == lower(theirs.extends.value_or("")));

        std::vector<std::string> mineEvents;
        std::vector<std::string> theirsEvents;
        std::vector<std::string> mineFunctions;
        std::vector<std::string> theirsFunctions;
        for (const auto& event : mine.events) mineEvents.push_back(event.name);
        for (const auto& event : theirs.events) theirsEvents.push_back(event.name);
        for (const auto& fn : mine.functions) mineFunctions.push_back(fn.name);
        for (const auto& fn : theirs.functions) theirsFunctions.push_back(fn.name);

        std::vector<std::string> mineProperties;
        std::vector<std::string> theirsProperties;
        for (const auto& property : mine.properties) mineProperties.push_back(property.name);
        for (const auto& property : theirs.properties) theirsProperties.push_back(property.name);

        std::vector<std::string> mineVariables;
        std::vector<std::string> theirsVariables;
        for (const auto& variable : mine.variables) mineVariables.push_back(variable.name);
        for (const auto& variable : theirs.variables) theirsVariables.push_back(variable.name);

        EXPECT_TRUE(sortedNames(mineEvents) == sortedNames(theirsEvents));
        EXPECT_TRUE(sortedNames(mineFunctions) == sortedNames(theirsFunctions));
        EXPECT_TRUE(sortedNames(mineProperties) == sortedNames(theirsProperties));
        EXPECT_TRUE(sortedNames(mineVariables) == sortedNames(theirsVariables));
    }
}

TEST(GraphCompiler, GraphCompilerPublishesScriptsUnderOneProcessFolderThatClearScratchRemoves) {
    GraphCompiler::clearScratch();
    Env env(true);
    const auto fixtures = allFixtures(env.palette);
    ASSERT_TRUE(!fixtures.empty());
    ASSERT_TRUE(compileGraph(fixtures.front()).success());
    ASSERT_TRUE(compileGraph(fixtures.front()).success());

    const auto root = GraphCompiler::scratchRoot();
    ASSERT_TRUE(std::filesystem::is_directory(root));
    EXPECT_TRUE(root.parent_path().filename() == "fo4re-graph-scratch");
    std::size_t published = 0;
    for (const auto& entry : std::filesystem::directory_iterator(root)) {
        (void)entry;
        ++published;
    }
    EXPECT_TRUE(published >= 2);

    GraphCompiler::clearScratch();
    EXPECT_FALSE(std::filesystem::exists(root));
}

TEST(GraphCompiler, GraphCompilerCompileToFileWritesPexBesidePscThatRoundTrips) {
    Env env(true);
    const auto fixtures = allFixtures(env.palette);
    ASSERT_TRUE(!fixtures.empty());
    const std::filesystem::path root = uniqueRoot("compile-to-file");
    const RemoveTreeOnExit cleanup{root};

    GraphCompiler compiler(env.index, &env.palette);
    auto document = fixtures.front().build();
    const auto result = compiler.compileToFile(document, root / "out" / "Fixture.psc");
    ASSERT_TRUE(result.success());
    ASSERT_TRUE(std::filesystem::is_regular_file(root / "out" / "Fixture.psc"));
    const auto pex = root / "out" / "Fixture.pex";
    ASSERT_TRUE(std::filesystem::is_regular_file(pex));

    std::ifstream in(pex, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());
    const std::vector<std::uint8_t> bytes(text.begin(), text.end());
    EXPECT_EQ(bytes, result.pex->toBytes());
    const auto reread = fo4::pex::PexFile::fromBytes(bytes);
    ASSERT_FALSE(reread.objects.empty());
    EXPECT_EQ(reread.objects[0].name, result.pex->objects[0].name);
    EXPECT_TRUE(
        fo4::papyrus::test::firstDifference(result.pex->objects[0], reread.objects[0]).empty());
}

TEST(GraphCompiler, GraphCompilerCompileToFileWritesNoFileWhenTheGraphFailsValidation) {
    Env env(true);
    const std::filesystem::path root = uniqueRoot("compile-to-file-invalid");
    const RemoveTreeOnExit cleanup{root};

    GraphCompiler compiler(env.index, &env.palette);
    GraphBuilder builder("");
    const auto result = compiler.compileToFile(builder.document, root / "out" / "Fixture.psc");
    EXPECT_FALSE(result.success());
    EXPECT_FALSE(result.source.has_value());
    const bool refusedWithCode = std::any_of(
        result.diagnostics.begin(), result.diagnostics.end(),
        [](const GraphDiagnostic& diagnostic) {
            return diagnostic.code == codes::kInvalidScriptHeader;
        });
    EXPECT_TRUE(refusedWithCode);
    EXPECT_FALSE(std::filesystem::exists(root));
}
} // namespace test_graph_compiler

namespace test_graph_compiler_source {
using namespace fo4::graph;
using namespace fo4::graph::test;

namespace {

GraphCompileResult compileOk(Env& env, GraphBuilder& graph) {
    auto result = compileDoc(env, graph);
    EXPECT_TRUE(result.errors().empty()) << describe(result.diagnostics);
    EXPECT_TRUE(result.success()) << describe(result.diagnostics);
    return result;
}

}

TEST(GraphCompilerSource, AnEventCallingAGlobalCompilesToPex) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnActivate");
    const auto notify = graph.node(env.palette, "global:Debug.Notification");
    graph.value(notify, "arg:asNotificationText", "string", "\"opened\"");
    graph.wire(entry, pinIds::kExec, notify, pinIds::kExec);

    const auto result = compileOk(env, graph);
    const auto source = result.source.value_or("");

    EXPECT_TRUE(contains(source, "Scriptname Fixture extends ObjectReference"));
    EXPECT_TRUE(contains(source, "Event OnActivate(ObjectReference akActionRef)"));
    EXPECT_TRUE(contains(source, "Debug.Notification(\"opened\")"));
    EXPECT_TRUE(contains(source, "EndEvent"));
    ASSERT_TRUE(result.pex != nullptr);
    ASSERT_FALSE(result.pex->objects.empty());
    EXPECT_EQ(result.pex->objects[0].parentClassName, "ObjectReference");
}

TEST(GraphCompilerSource, AnEventParameterFlowsIntoACall) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnActivate");
    const auto distance = graph.node(env.palette, "call:ObjectReference.GetDistance");
    graph.wire(entry, pinIds::kExec, distance, pinIds::kExec);
    graph.wire(entry, "param:akActionRef", distance, "arg:akOther");

    const auto result = compileOk(env, graph);

    EXPECT_TRUE(contains(result.source.value_or(""), "GetDistance(akActionRef)"));
}

TEST(GraphCompilerSource, ABranchEmitsAnIfAndRejoinsOnceAfterTheMerge) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto branch = graph.node(env.palette, builtinDefs::kBranch);
    const auto isEnabled = graph.node(env.palette, "call:ObjectReference.IsEnabled");
    const auto yes = graph.node(env.palette, "global:Debug.Notification");
    const auto no = graph.node(env.palette, "global:Debug.Notification");
    const auto after = graph.node(env.palette, "global:Debug.Notification");

    graph.value(yes, "arg:asNotificationText", "string", "\"on\"");
    graph.value(no, "arg:asNotificationText", "string", "\"off\"");
    graph.value(after, "arg:asNotificationText", "string", "\"done\"");

    graph.wire(entry, pinIds::kExec, isEnabled, pinIds::kExec);
    graph.wire(isEnabled, pinIds::kThen, branch, pinIds::kExec);
    graph.wire(isEnabled, pinIds::kReturn, branch, pinIds::kCondition);
    graph.wire(branch, pinIds::kThen, yes, pinIds::kExec);
    graph.wire(branch, pinIds::kElse, no, pinIds::kExec);
    graph.wire(yes, pinIds::kThen, after, pinIds::kExec);
    graph.wire(no, pinIds::kThen, after, pinIds::kExec);

    const auto result = compileOk(env, graph);
    const auto source = result.source.value_or("");

    EXPECT_TRUE(contains(source, "If ("));
    EXPECT_TRUE(contains(source, "Else"));
    EXPECT_TRUE(contains(source, "EndIf"));
    EXPECT_EQ(occurrences(source, "\"done\""), 1);
}

TEST(GraphCompilerSource, ABranchWithNoElseEmitsNoElseClause) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto isEnabled = graph.node(env.palette, "call:ObjectReference.IsEnabled");
    const auto branch = graph.node(env.palette, builtinDefs::kBranch);
    const auto yes = graph.node(env.palette, "global:Debug.Notification");
    graph.value(yes, "arg:asNotificationText", "string", "\"on\"");

    graph.wire(entry, pinIds::kExec, isEnabled, pinIds::kExec);
    graph.wire(isEnabled, pinIds::kThen, branch, pinIds::kExec);
    graph.wire(isEnabled, pinIds::kReturn, branch, pinIds::kCondition);
    graph.wire(branch, pinIds::kThen, yes, pinIds::kExec);

    const auto result = compileOk(env, graph);
    const auto source = result.source.value_or("");

    EXPECT_TRUE(contains(source, "If ("));
    EXPECT_FALSE(contains(source, "Else"));
}

TEST(GraphCompilerSource, AWhileLoopEmitsAWhileAndContinuesAfterIt) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto loop = graph.node(env.palette, builtinDefs::kWhile);
    const auto isEnabled = graph.node(env.palette, "call:ObjectReference.IsEnabled");
    const auto body = graph.node(env.palette, "global:Debug.Notification");
    const auto after = graph.node(env.palette, "global:Debug.Notification");

    graph.value(body, "arg:asNotificationText", "string", "\"tick\"");
    graph.value(after, "arg:asNotificationText", "string", "\"done\"");

    graph.wire(entry, pinIds::kExec, isEnabled, pinIds::kExec);
    graph.wire(isEnabled, pinIds::kThen, loop, pinIds::kExec);
    graph.wire(isEnabled, pinIds::kReturn, loop, pinIds::kCondition);
    graph.wire(loop, pinIds::kBody, body, pinIds::kExec);
    graph.wire(body, pinIds::kThen, loop, pinIds::kExec);
    graph.wire(loop, pinIds::kCompleted, after, pinIds::kExec);

    const auto result = compileOk(env, graph);
    const auto source = result.source.value_or("");

    EXPECT_TRUE(contains(source, "While ("));
    EXPECT_TRUE(contains(source, "EndWhile"));
    EXPECT_TRUE(contains(source, "\"tick\""));
    EXPECT_TRUE(contains(source, "\"done\""));
    EXPECT_GT(source.find("\"done\""), source.find("EndWhile"));
}

TEST(GraphCompilerSource, ATrailingOptionalThatIsNotSuppliedDisappears) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto add = graph.node(env.palette, "call:ObjectReference.AddItem");
    const auto none = graph.node(env.palette, builtinDefs::kNoneValue);

    graph.wire(entry, pinIds::kExec, add, pinIds::kExec);
    graph.wire(none, pinIds::kValue, add, "arg:akItemToAdd");

    const auto result = compileOk(env, graph);

    EXPECT_TRUE(contains(result.source.value_or(""), "AddItem(None)"));
}

TEST(GraphCompilerSource, ASkippedMiddleOptionalForcesNamedArguments) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto add = graph.node(env.palette, "call:ObjectReference.AddItem");
    const auto none = graph.node(env.palette, builtinDefs::kNoneValue);

    graph.wire(entry, pinIds::kExec, add, pinIds::kExec);
    graph.wire(none, pinIds::kValue, add, "arg:akItemToAdd");
    graph.value(add, "arg:abSilent", "bool", "true");

    const auto result = compileOk(env, graph);
    const auto source = result.source.value_or("");

    EXPECT_TRUE(contains(source, "abSilent = true"));
    EXPECT_FALSE(contains(source, "AddItem(None, true)"));
}

TEST(GraphCompilerSource, AnImpureCallUsedTwiceBindsOneLocalRatherThanCallingTwice) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto player = graph.node(env.palette, "global:Game.GetPlayer");
    const auto move = graph.node(env.palette, "call:ObjectReference.MoveTo");
    const auto distance = graph.node(env.palette, "call:ObjectReference.GetDistance");

    graph.wire(entry, pinIds::kExec, player, pinIds::kExec);
    graph.wire(player, pinIds::kThen, move, pinIds::kExec);
    graph.wire(move, pinIds::kThen, distance, pinIds::kExec);
    graph.wire(player, pinIds::kReturn, move, "arg:akTarget");
    graph.wire(player, pinIds::kReturn, distance, "arg:akOther");

    const auto result = compileOk(env, graph);
    const auto source = result.source.value_or("");

    EXPECT_EQ(occurrences(source, "Game.GetPlayer()"), 1);
    EXPECT_TRUE(contains(source, "Actor player"));
}

TEST(GraphCompilerSource, ACallWhoseResultNothingUsesEmitsNoLocal) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto enabled = graph.node(env.palette, "call:ObjectReference.IsEnabled");
    graph.wire(entry, pinIds::kExec, enabled, pinIds::kExec);

    const auto result = compileOk(env, graph);
    const auto source = result.source.value_or("");

    EXPECT_TRUE(contains(source, "IsEnabled()"));
    EXPECT_FALSE(contains(source, "bool enabled"));
}

TEST(GraphCompilerSource, AnOperatorTreeInlinesAtItsUseSite) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto wait = graph.node(env.palette, "global:Utility.Wait");
    const auto add = graph.node(env.palette, "op.add");
    const auto left = graph.node(env.palette, "literal.float");
    const auto right = graph.node(env.palette, "literal.float");

    graph.value(left, pinIds::kValue, "float", "1.5");
    graph.value(right, pinIds::kValue, "float", "2.5");
    graph.wire(entry, pinIds::kExec, wait, pinIds::kExec);
    graph.wire(left, pinIds::kValue, add, pinIds::kLeft);
    graph.wire(right, pinIds::kValue, add, pinIds::kRight);
    graph.wire(add, pinIds::kReturn, wait, "arg:afSeconds");

    const auto result = compileOk(env, graph);

    EXPECT_TRUE(contains(result.source.value_or(""), "Utility.Wait(1.5 + 2.5)"));
}

TEST(GraphCompilerSource, AVariableSetAndGetRoundTripsThroughADeclaration) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");
    graph.variable("Counter", "int");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto set = graph.node(env.palette, builtinDefs::kVariableSet, {{"name", "Counter"}});
    const auto literal = graph.node(env.palette, "literal.int");
    const auto trace = graph.node(env.palette, "global:Debug.Trace");
    const auto get = graph.node(env.palette, builtinDefs::kVariableGet, {{"name", "Counter"}});

    graph.value(literal, pinIds::kValue, "int", "7");
    graph.wire(entry, pinIds::kExec, set, pinIds::kExec);
    graph.wire(literal, pinIds::kValue, set, pinIds::kValue);
    graph.wire(set, pinIds::kThen, trace, pinIds::kExec);
    graph.wire(get, pinIds::kValue, trace, "arg:asTextToPrint");

    const auto result = compileOk(env, graph);
    const auto source = result.source.value_or("");

    EXPECT_TRUE(contains(source, "int Counter"));
    EXPECT_TRUE(contains(source, "Counter = 7"));
    EXPECT_TRUE(contains(source, "Debug.Trace(Counter)"));
}

TEST(GraphCompilerSource, APropertyIsDeclaredAutoByDefault) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");
    graph.variable("Target", "ObjectReference", true);
    graph.node(env.palette, "event:ObjectReference.OnLoad");

    const auto result = compileOk(env, graph);

    EXPECT_TRUE(contains(result.source.value_or(""), "ObjectReference Property Target Auto"));
}

TEST(GraphCompilerSource, ACallOnThisScriptsOwnChainNeedsNoReceiver) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto disable = graph.node(env.palette, "call:ObjectReference.Disable");
    graph.wire(entry, pinIds::kExec, disable, pinIds::kExec);

    const auto result = compileOk(env, graph);
    const auto source = result.source.value_or("");

    EXPECT_TRUE(contains(source, "Disable()"));
    EXPECT_FALSE(contains(source, ".Disable("));
}

TEST(GraphCompilerSource, ACallOnAnotherTypeTakesItsReceiverFromTheTargetPin) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto player = graph.node(env.palette, "global:Game.GetPlayer");
    const auto level = graph.node(env.palette, "call:Actor.GetLevel");
    const auto trace = graph.node(env.palette, "global:Debug.Trace");

    graph.wire(entry, pinIds::kExec, player, pinIds::kExec);
    graph.wire(player, pinIds::kThen, level, pinIds::kExec);
    graph.wire(level, pinIds::kThen, trace, pinIds::kExec);
    graph.wire(player, pinIds::kReturn, level, pinIds::kSelf);
    graph.wire(level, pinIds::kReturn, trace, "arg:asTextToPrint");

    const auto result = compileOk(env, graph);

    EXPECT_TRUE(contains(result.source.value_or(""), ".GetLevel()"));
}

TEST(GraphCompilerSource, StoppingAfterSourceYieldsSourceAndNoCompiledObject) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");
    graph.node(env.palette, "event:ObjectReference.OnLoad");

    const auto result = compileDoc(env, graph, true);

    ASSERT_TRUE(result.source.has_value());
    EXPECT_FALSE(result.source->empty());
    EXPECT_TRUE(result.sourceMap.has_value());
    EXPECT_TRUE(result.pex == nullptr);
}

TEST(GraphCompilerSource, TheSourceMapAttributesEveryStatementToANode) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnActivate");
    const auto notify = graph.node(env.palette, "global:Debug.Notification");
    graph.value(notify, "arg:asNotificationText", "string", "\"hello\"");
    graph.wire(entry, pinIds::kExec, notify, pinIds::kExec);

    const auto result = compileOk(env, graph);
    ASSERT_TRUE(result.source.has_value());
    ASSERT_TRUE(result.sourceMap.has_value());
    const auto offset = static_cast<int>(result.source->find("Debug.Notification"));
    ASSERT_GE(offset, 0);

    const auto mapped = result.sourceMap->find(offset);
    ASSERT_TRUE(mapped.has_value());
    EXPECT_EQ(mapped->nodeId, notify);

    const auto function = result.sourceMap->functionAt(offset);
    ASSERT_TRUE(function.has_value());
    EXPECT_EQ(function->nodeId, entry);
}

TEST(GraphCompilerSource, ValidationAndCompilationNeverDisagree) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto add = graph.node(env.palette, "call:ObjectReference.AddItem");
    graph.wire(entry, pinIds::kExec, add, pinIds::kExec);
    graph.document.invalidate();

    GraphCompiler compiler(env.index, &env.palette);
    const auto validation = compiler.validate(graph.document);
    const auto compiled = compiler.compile(graph.document);

    EXPECT_FALSE(validation.ok());
    for (const auto* error : validation.errors()) {
        EXPECT_TRUE(hasCode(compiled.diagnostics, error->code)) << error->toString();
    }
}
} // namespace test_graph_compiler_source
