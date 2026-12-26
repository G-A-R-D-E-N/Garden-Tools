#include <gtest/gtest.h>
#include <fo4/graph/graph_compiler.hpp>
#include <fo4/graph/graph_diagnostic.hpp>
#include <fo4/graph/graph_lifter.hpp>
#include <fo4/papyrus/parser.hpp>
#include "graph_builder.hpp"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace test_graph_forward_parity {
using namespace fo4::graph;
using namespace fo4::graph::test;

namespace {

const ir::IrIf* findIf(const std::vector<std::shared_ptr<ir::IrStatement>>& body) {
    for (const auto& statement : body) {
        if (const auto* branch = dynamic_cast<const ir::IrIf*>(statement.get())) return branch;
        if (const auto* loop = dynamic_cast<const ir::IrWhile*>(statement.get())) {
            if (const auto* inner = findIf(loop->body)) return inner;
        }
    }
    return nullptr;
}

std::string writeScript(const ir::IrScript& script) {
    PapyrusSourceWriterOptions options;
    options.emitHeaderComment = false;
    PapyrusSourceWriter writer(options);
    GraphSourceMap map;
    return writer.write(script, map);
}

ir::IrScript scriptWithOneEvent() {
    ir::IrScript script;
    script.name = "Fixture";
    ir::IrCallable callable;
    callable.name = "OnLoad";
    callable.isEvent = true;
    script.callables.push_back(std::move(callable));
    return script;
}

}

TEST(GraphForwardParity, ANegatedConditionKeepsTheNodeTheConditionCameFrom) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto enabled = graph.node(env.palette, "call:ObjectReference.IsEnabled");
    const auto branch = graph.node(env.palette, builtinDefs::kBranch);
    const auto work = graph.node(env.palette, "global:Debug.Notification");

    graph.value(work, pinIds::argument("asNotificationText"), "string", "\"work\"");
    graph.wire(entry, pinIds::kExec, enabled, pinIds::kExec);
    graph.wire(enabled, pinIds::kThen, branch, pinIds::kExec);
    graph.wire(enabled, pinIds::kReturn, branch, pinIds::kCondition);
    graph.wire(branch, pinIds::kElse, work, pinIds::kExec);

    const auto result = compileDoc(env, graph, true);
    ASSERT_TRUE(result.ir != nullptr) << describe(result.diagnostics);
    ASSERT_FALSE(result.ir->callables.empty());

    const auto* ifStatement = findIf(result.ir->callables[0].body);
    ASSERT_TRUE(ifStatement != nullptr);
    ASSERT_FALSE(ifStatement->branches.empty());
    const auto* negated = dynamic_cast<const ir::IrUnary*>(ifStatement->branches[0].condition.get());
    ASSERT_TRUE(negated != nullptr);
    EXPECT_EQ(negated->op, "!");
    EXPECT_EQ(negated->nodeId.value_or(""), enabled);
}

TEST(GraphForwardParity, AWhitespaceOnlyExtendsIsWrittenAsNoExtends) {
    auto script = scriptWithOneEvent();
    script.extends = "   ";

    const auto source = writeScript(script);

    EXPECT_TRUE(contains(source, "Scriptname Fixture"));
    EXPECT_FALSE(contains(source, "extends"));
}

TEST(GraphForwardParity, AWhitespaceOnlyRemoteObjectTypeIsWrittenAsALocalEvent) {
    auto script = scriptWithOneEvent();
    script.callables[0].remoteObjectType = "  ";

    const auto source = writeScript(script);

    EXPECT_TRUE(contains(source, "Event OnLoad()"));
    EXPECT_FALSE(contains(source, "Event ."));
}

TEST(GraphForwardParity, AWhitespaceOnlyStateNameLeavesTheHandlerOutsideAnyState) {
    auto script = scriptWithOneEvent();
    script.callables[0].stateName = "   ";

    const auto source = writeScript(script);

    EXPECT_TRUE(contains(source, "Event OnLoad()"));
    EXPECT_FALSE(contains(source, "State"));
}

TEST(GraphForwardParity, ARealStateNameStillWrapsTheHandler) {
    auto script = scriptWithOneEvent();
    script.callables[0].stateName = "Busy";

    const auto source = writeScript(script);

    EXPECT_TRUE(contains(source, "State Busy"));
    EXPECT_TRUE(contains(source, "EndState"));
}

TEST(GraphForwardParity, DuplicateVariableGroupsKeepDeclarationOrderAndTheFirstSpelling) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");
    graph.variable("Beta", "int").variable("beta", "int").variable("Alpha", "int").variable("ALPHA", "int");
    graph.node(env.palette, "event:ObjectReference.OnLoad");
    graph.document.invalidate();

    GraphValidator validator(env.index, env.palette);
    const auto validation = validator.validate(graph.document);

    std::vector<std::string> messages;
    for (const auto& diagnostic : validation.diagnostics) {
        if (diagnostic.code == codes::kDuplicateVariableName) messages.push_back(diagnostic.message);
    }
    ASSERT_EQ(messages.size(), 2u) << describe(validation.diagnostics);
    EXPECT_TRUE(contains(messages[0], "'Beta' is declared 2 times"));
    EXPECT_TRUE(contains(messages[1], "'Alpha' is declared 2 times"));
}

TEST(GraphForwardParity, ABlankPaletteQueryAndScriptFilterMeanNoFilter) {
    Env env(true);

    const auto everything = env.palette.search(std::nullopt, 100000);
    const auto blank = env.palette.search(std::string_view("   "), 100000, std::string_view(" "));

    ASSERT_FALSE(everything.entries.empty());
    EXPECT_EQ(blank.total, everything.total);
    ASSERT_EQ(blank.entries.size(), everything.entries.size());
    for (std::size_t i = 0; i < everything.entries.size(); ++i) {
        EXPECT_EQ(blank.entries[i].id, everything.entries[i].id);
    }
}

TEST(GraphForwardParity, AnEmptyExtendsStillRefusesAForeignCallWithNoTarget) {
    Env env(true);
    GraphBuilder graph("Fixture", "");

    const auto entry = graph.node(env.palette, builtinDefs::kFunctionEntry, {{"name", "Go"}});
    const auto disable = graph.node(env.palette, "call:ObjectReference.Disable");
    graph.wire(entry, pinIds::kExec, disable, pinIds::kExec);

    const auto result = compileDoc(env, graph, true);

    const auto* diagnostic = firstError(result.diagnostics, codes::kUnconnectedSelf);
    ASSERT_TRUE(diagnostic != nullptr) << describe(result.diagnostics);
    EXPECT_EQ(diagnostic->nodeId.value_or(""), disable);
}

TEST(GraphForwardParity, AnEmptyExtendsIsNotAnAncestorOfTheOwnScript) {
    Env env(true);
    GraphTypeResolver resolver(env.index, "Fixture", std::optional<std::string>(""));

    EXPECT_FALSE(resolver.inheritsFrom("Fixture", ""));
    EXPECT_TRUE(resolver.inheritsFrom("Fixture", "Fixture"));
}

TEST(GraphForwardParity, APropertyGetOnTheOwnChainWithNothingWiredToSelfNeedsNoReceiver) {
    const auto root = std::filesystem::temp_directory_path() /
                      ("fo4re-parity-" +
                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() {
            std::error_code ignored;
            std::filesystem::remove_all(path, ignored);
        }
    } cleanup{root};
    std::filesystem::create_directories(root);
    {
        std::ofstream stream(root / "PropHolder.psc");
        stream << "Scriptname PropHolder extends ObjectReference\n"
                  "int Property Count Auto\n";
    }

    {
        Env env(true);
        env.index.addRoot(root);
        GraphBuilder graph("Fixture", "PropHolder");

        const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
        const auto count = graph.node(env.palette, "prop.get:PropHolder.Count");
        const auto wait = graph.node(env.palette, "global:Utility.Wait");

        graph.wire(entry, pinIds::kExec, wait, pinIds::kExec);
        graph.wire(count, pinIds::kValue, wait, pinIds::argument("afSeconds"));

        const auto result = compileDoc(env, graph, true);

        EXPECT_FALSE(hasCode(result.diagnostics, codes::kUnconnectedSelf)) << describe(result.diagnostics);
        ASSERT_TRUE(result.source.has_value()) << describe(result.diagnostics);
        EXPECT_TRUE(contains(*result.source, "Wait(Count")) << *result.source;
        EXPECT_FALSE(contains(*result.source, ".Count"));
    }
}

TEST(GraphForwardParity, AStructMemberSetEmitsAnAssignmentToTheMember) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");
    GraphStruct point;
    point.name = "Point";
    GraphVariable x;
    x.name = "X";
    x.type = "int";
    point.members.push_back(x);
    graph.document.structs.push_back(point);

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto local = graph.node(env.palette, builtinDefs::kLocalDeclare,
                                  {{"name", "p"}, {"type", "Point"}});
    const auto created = graph.node(env.palette, builtinDefs::kStructNew, {{"type", "Point"}});
    const auto read = graph.node(env.palette, builtinDefs::kVariableGet,
                                 {{"name", "p"}, {"type", "Point"}});
    const auto set = graph.node(env.palette, builtinDefs::kStructSet, {{"member", "X"}});

    graph.value(set, pinIds::kValue, "int", "3");
    graph.wire(entry, pinIds::kExec, local, pinIds::kExec);
    graph.wire(created, pinIds::kReturn, local, pinIds::kValue);
    graph.wire(local, pinIds::kThen, set, pinIds::kExec);
    graph.wire(read, pinIds::kValue, set, pinIds::kTarget);

    const auto result = compileDoc(env, graph, true);
    ASSERT_TRUE(result.source.has_value()) << describe(result.diagnostics);
    const auto& source = *result.source;

    EXPECT_TRUE(contains(source, "p = new Point"));
    EXPECT_TRUE(contains(source, "p.X = 3"));
}

TEST(GraphForwardParity, TheNameCleanerKeepsAsciiLettersDigitsAndUnderscoresOnly) {
    EXPECT_EQ(GraphNameTable::clean(""), "value");
    EXPECT_EQ(GraphNameTable::clean("   "), "value");
    EXPECT_EQ(GraphNameTable::clean("!!!"), "value");
    EXPECT_EQ(GraphNameTable::clean("my var!"), "myvar");
    EXPECT_EQ(GraphNameTable::clean("9lives"), "_9lives");
    EXPECT_EQ(GraphNameTable::clean("under_score"), "under_score");
    EXPECT_EQ(GraphNameTable::clean("caf\xC3\xA9"), "caf");
    EXPECT_EQ(GraphNameTable::clean("\xC3\xA9"), "value");
}

TEST(GraphForwardParity, AllocatedNamesAreUniqueIgnoringCase) {
    GraphNameTable table;

    EXPECT_EQ(table.allocate("Counter"), "Counter");
    EXPECT_EQ(table.allocate("counter"), "counter2");
    EXPECT_EQ(table.allocate("COUNTER"), "COUNTER3");
}

TEST(GraphForwardParity, ASourceThatDoesNotParseIsRefusedWithoutALinePrefix) {
    Env env(true);
    GraphLifter lifter(env.index);

    const auto lifted = lifter.lift(fo4::papyrus::Parser::parse("Scriptname Fixture extends\n Function (", "Fixture.psc"));

    EXPECT_FALSE(lifted.document.has_value());
    ASSERT_FALSE(lifted.diagnostics.empty());
    for (const auto& diagnostic : lifted.diagnostics) {
        EXPECT_EQ(diagnostic.message.rfind("The source did not parse: ", 0), 0u) << diagnostic.message;
    }
}
} // namespace test_graph_forward_parity

namespace test_graph_local_loop_exit {
using namespace fo4::graph;
using namespace fo4::graph::test;

TEST(GraphLocal, ADeclaredLocalIsEmittedAndAssignable) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto local = graph.node(env.palette, builtinDefs::kLocalDeclare,
                                  {{"name", "counter"}, {"type", "int"}});
    const auto zero = graph.node(env.palette, "literal.int");

    graph.value(zero, pinIds::kValue, "int", "0");
    graph.wire(entry, pinIds::kExec, local, pinIds::kExec);
    graph.wire(zero, pinIds::kValue, local, pinIds::kValue);

    const auto source = sourceOf(env, graph);

    EXPECT_TRUE(contains(source, "int counter"));
    EXPECT_TRUE(contains(source, "counter = 0"));
}

TEST(GraphLocal, ADeclaredLocalWithALiteralPinValueEmitsItsInitializer) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto local = graph.node(env.palette, builtinDefs::kLocalDeclare,
                                  {{"name", "counter"}, {"type", "int"}});

    graph.value(local, pinIds::kValue, "int", "42");
    graph.wire(entry, pinIds::kExec, local, pinIds::kExec);

    const auto source = sourceOf(env, graph);

    EXPECT_TRUE(contains(source, "int counter"));
    EXPECT_TRUE(contains(source, "counter = 42"));
}

TEST(GraphLocal, ADeclaredLocalNeedsNoInitialValue) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto local = graph.node(env.palette, builtinDefs::kLocalDeclare,
                                  {{"name", "counter"}, {"type", "int"}});
    const auto disable = graph.node(env.palette, "call:ObjectReference.Disable");

    graph.wire(entry, pinIds::kExec, local, pinIds::kExec);
    graph.wire(local, pinIds::kThen, disable, pinIds::kExec);

    const auto source = sourceOf(env, graph);

    EXPECT_TRUE(contains(source, "int counter"));
    EXPECT_FALSE(contains(source, "counter ="));
}

TEST(GraphLocal, ALocalCanBeReadAndWrittenBack) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto local = graph.node(env.palette, builtinDefs::kLocalDeclare,
                                  {{"name", "counter"}, {"type", "int"}});
    const auto zero = graph.node(env.palette, "literal.int");
    const auto set = graph.node(env.palette, builtinDefs::kVariableSet,
                                {{"name", "counter"}, {"type", "int"}});
    const auto get = graph.node(env.palette, builtinDefs::kVariableGet,
                                {{"name", "counter"}, {"type", "int"}});
    const auto one = graph.node(env.palette, "literal.int");
    const auto sum = graph.node(env.palette, "op.add");

    graph.value(zero, pinIds::kValue, "int", "0");
    graph.value(one, pinIds::kValue, "int", "1");
    graph.wire(entry, pinIds::kExec, local, pinIds::kExec);
    graph.wire(zero, pinIds::kValue, local, pinIds::kValue);
    graph.wire(local, pinIds::kThen, set, pinIds::kExec);
    graph.wire(get, pinIds::kValue, sum, pinIds::kLeft);
    graph.wire(one, pinIds::kValue, sum, pinIds::kRight);
    graph.wire(sum, pinIds::kReturn, set, pinIds::kValue);

    const auto source = sourceOf(env, graph);

    EXPECT_TRUE(contains(source, "int counter"));
    EXPECT_TRUE(contains(source, "counter = counter + 1"));
}

TEST(GraphLocal, ALocalSurvivesBeingDeclaredInsideALoopBody) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto enabled = graph.node(env.palette, "call:ObjectReference.IsEnabled");
    const auto loop = graph.node(env.palette, builtinDefs::kWhile);
    const auto local = graph.node(env.palette, builtinDefs::kLocalDeclare,
                                  {{"name", "each"}, {"type", "int"}});

    graph.wire(entry, pinIds::kExec, enabled, pinIds::kExec);
    graph.wire(enabled, pinIds::kThen, loop, pinIds::kExec);
    graph.wire(enabled, pinIds::kReturn, loop, pinIds::kCondition);
    graph.wire(loop, pinIds::kBody, local, pinIds::kExec);
    graph.wire(local, pinIds::kThen, loop, pinIds::kExec);

    const auto source = sourceOf(env, graph);

    EXPECT_EQ(occurrences(source, "int each"), 1);
}

TEST(GraphLocal, AnArrayLocalKeepsItsArrayType) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto local = graph.node(env.palette, builtinDefs::kLocalDeclare,
                                  {{"name", "things"}, {"type", "Form[]"}});
    graph.wire(entry, pinIds::kExec, local, pinIds::kExec);

    EXPECT_TRUE(contains(sourceOf(env, graph), "Form[] things"));
}

TEST(GraphLocal, TheSameLocalDeclaredTwiceIsRefused) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto first = graph.node(env.palette, builtinDefs::kLocalDeclare,
                                  {{"name", "counter"}, {"type", "int"}});
    const auto second = graph.node(env.palette, builtinDefs::kLocalDeclare,
                                   {{"name", "counter"}, {"type", "int"}});

    graph.wire(entry, pinIds::kExec, first, pinIds::kExec);
    graph.wire(first, pinIds::kThen, second, pinIds::kExec);

    const auto result = compileDoc(env, graph);

    EXPECT_FALSE(result.success());
    const auto* diagnostic = firstError(result.diagnostics, codes::kDuplicateDeclaration);
    ASSERT_TRUE(diagnostic != nullptr) << describe(result.diagnostics);
    EXPECT_EQ(diagnostic->nodeId.value_or(""), second);
}

TEST(GraphLocal, TheSameNameInTwoFunctionsIsFine) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto first = graph.node(env.palette, builtinDefs::kFunctionEntry, {{"name", "A"}});
    const auto localA = graph.node(env.palette, builtinDefs::kLocalDeclare,
                                   {{"name", "counter"}, {"type", "int"}});
    graph.wire(first, pinIds::kExec, localA, pinIds::kExec);

    const auto second = graph.node(env.palette, builtinDefs::kFunctionEntry, {{"name", "B"}});
    const auto localB = graph.node(env.palette, builtinDefs::kLocalDeclare,
                                   {{"name", "counter"}, {"type", "int"}});
    graph.wire(second, pinIds::kExec, localB, pinIds::kExec);

    const auto result = compileDoc(env, graph);

    EXPECT_FALSE(hasCode(result.diagnostics, codes::kDuplicateDeclaration)) << describe(result.diagnostics);
    EXPECT_TRUE(result.success()) << describe(result.diagnostics);
}

TEST(GraphLoopExit, AnEarlyReturnFromInsideALoopCompiles) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, builtinDefs::kFunctionEntry, {{"name", "Go"}});
    const auto enabled = graph.node(env.palette, "call:ObjectReference.IsEnabled");
    const auto loop = graph.node(env.palette, builtinDefs::kWhile);
    const auto first = graph.node(env.palette, "global:Debug.Notification");
    const auto branch = graph.node(env.palette, builtinDefs::kBranch);
    const auto ret = graph.node(env.palette, builtinDefs::kReturn);
    const auto rest = graph.node(env.palette, "global:Debug.Notification");
    const auto after = graph.node(env.palette, "global:Debug.Notification");

    graph.value(first, "arg:asNotificationText", "string", "\"A\"");
    graph.value(rest, "arg:asNotificationText", "string", "\"B\"");
    graph.value(after, "arg:asNotificationText", "string", "\"after\"");

    graph.wire(entry, pinIds::kExec, enabled, pinIds::kExec);
    graph.wire(enabled, pinIds::kThen, loop, pinIds::kExec);
    graph.wire(enabled, pinIds::kReturn, loop, pinIds::kCondition);
    graph.wire(loop, pinIds::kBody, first, pinIds::kExec);
    graph.wire(first, pinIds::kThen, branch, pinIds::kExec);
    graph.wire(enabled, pinIds::kReturn, branch, pinIds::kCondition);
    graph.wire(branch, pinIds::kThen, ret, pinIds::kExec);
    graph.wire(branch, pinIds::kElse, rest, pinIds::kExec);
    graph.wire(rest, pinIds::kThen, loop, pinIds::kExec);
    graph.wire(loop, pinIds::kCompleted, after, pinIds::kExec);

    const auto source = sourceOf(env, graph);

    EXPECT_TRUE(contains(source, "Return"));
    EXPECT_TRUE(contains(source, "Debug.Notification(\"B\")"));
    EXPECT_EQ(occurrences(source, "While ("), 1);

    const auto endWhile = source.find("EndWhile");
    ASSERT_NE(endWhile, std::string::npos);
    EXPECT_TRUE(contains(source.substr(endWhile), "\"after\""));
    EXPECT_TRUE(contains(source.substr(0, endWhile), "\"B\""));
}

TEST(GraphLoopExit, ABranchArmWiredStraightBackToTheLoopHeaderCompiles) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto enabled = graph.node(env.palette, "call:ObjectReference.IsEnabled");
    const auto loop = graph.node(env.palette, builtinDefs::kWhile);
    const auto branch = graph.node(env.palette, builtinDefs::kBranch);
    const auto work = graph.node(env.palette, "global:Debug.Notification");

    graph.value(work, "arg:asNotificationText", "string", "\"work\"");

    graph.wire(entry, pinIds::kExec, enabled, pinIds::kExec);
    graph.wire(enabled, pinIds::kThen, loop, pinIds::kExec);
    graph.wire(enabled, pinIds::kReturn, loop, pinIds::kCondition);
    graph.wire(loop, pinIds::kBody, branch, pinIds::kExec);
    graph.wire(enabled, pinIds::kReturn, branch, pinIds::kCondition);
    graph.wire(branch, pinIds::kThen, loop, pinIds::kExec);
    graph.wire(branch, pinIds::kElse, work, pinIds::kExec);
    graph.wire(work, pinIds::kThen, loop, pinIds::kExec);

    const auto source = sourceOf(env, graph);

    EXPECT_EQ(occurrences(source, "While ("), 1);
    EXPECT_TRUE(contains(source, "Debug.Notification(\"work\")"));
}

TEST(GraphLoopExit, AReturnFromANestedLoopCompiles) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, builtinDefs::kFunctionEntry, {{"name", "Go"}});
    const auto enabled = graph.node(env.palette, "call:ObjectReference.IsEnabled");
    const auto outer = graph.node(env.palette, builtinDefs::kWhile);
    const auto inner = graph.node(env.palette, builtinDefs::kWhile);
    const auto branch = graph.node(env.palette, builtinDefs::kBranch);
    const auto ret = graph.node(env.palette, builtinDefs::kReturn);
    const auto work = graph.node(env.palette, "global:Debug.Notification");

    graph.value(work, "arg:asNotificationText", "string", "\"inner\"");

    graph.wire(entry, pinIds::kExec, enabled, pinIds::kExec);
    graph.wire(enabled, pinIds::kThen, outer, pinIds::kExec);
    graph.wire(enabled, pinIds::kReturn, outer, pinIds::kCondition);
    graph.wire(outer, pinIds::kBody, inner, pinIds::kExec);
    graph.wire(enabled, pinIds::kReturn, inner, pinIds::kCondition);
    graph.wire(inner, pinIds::kBody, branch, pinIds::kExec);
    graph.wire(enabled, pinIds::kReturn, branch, pinIds::kCondition);
    graph.wire(branch, pinIds::kThen, ret, pinIds::kExec);
    graph.wire(branch, pinIds::kElse, work, pinIds::kExec);
    graph.wire(work, pinIds::kThen, inner, pinIds::kExec);
    graph.wire(inner, pinIds::kCompleted, outer, pinIds::kExec);

    const auto source = sourceOf(env, graph);

    EXPECT_EQ(occurrences(source, "While ("), 2);
    EXPECT_EQ(occurrences(source, "EndWhile"), 2);
}
} // namespace test_graph_local_loop_exit

namespace test_graph_return_flow {
using namespace fo4::graph;
using namespace fo4::graph::test;

namespace {

bool related(const GraphDiagnostic& diagnostic, const std::string& node) {
    return std::find(diagnostic.relatedNodes.begin(), diagnostic.relatedNodes.end(), node) !=
           diagnostic.relatedNodes.end();
}

GraphDiagnostic refusedForFallingOff(Env& env, GraphBuilder& graph) {
    const auto result = compileDoc(env, graph);

    EXPECT_FALSE(result.success()) << "control can leave this function without a Return";
    const auto* match = firstError(result.diagnostics, codes::kNotAllPathsReturn);
    EXPECT_TRUE(match != nullptr) << describe(result.diagnostics);
    return match != nullptr ? *match : GraphDiagnostic{};
}

void accepted(Env& env, GraphBuilder& graph) {
    const auto result = compileDoc(env, graph);

    EXPECT_FALSE(hasCode(result.diagnostics, codes::kNotAllPathsReturn)) << describe(result.diagnostics);
    EXPECT_TRUE(result.success()) << describe(result.diagnostics);
}

}

TEST(GraphReturnFlow, AReturningFunctionWithAnEmptyBodyIsRefusedNamingTheEntry) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, builtinDefs::kFunctionEntry,
                                  {{"name", "Score"}, {"returns", "int"}});

    const auto diagnostic = refusedForFallingOff(env, graph);

    EXPECT_EQ(diagnostic.nodeId.value_or(""), entry);
    EXPECT_TRUE(related(diagnostic, entry));
}

TEST(GraphReturnFlow, AReturningFunctionThatRunsOffTheEndOfAStraightLineIsRefused) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, builtinDefs::kFunctionEntry,
                                  {{"name", "Score"}, {"returns", "int"}});
    const auto disable = graph.node(env.palette, "call:ObjectReference.Disable");

    graph.wire(entry, pinIds::kExec, disable, pinIds::kExec);

    const auto diagnostic = refusedForFallingOff(env, graph);

    EXPECT_EQ(diagnostic.nodeId.value_or(""), entry);
    EXPECT_TRUE(related(diagnostic, disable));
}

TEST(GraphReturnFlow, ABranchThatReturnsOnOnlyOneArmIsRefusedNamingTheBranch) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, builtinDefs::kFunctionEntry,
                                  {{"name", "Score"}, {"returns", "int"}});
    const auto enabled = graph.node(env.palette, "call:ObjectReference.IsEnabled");
    const auto branch = graph.node(env.palette, builtinDefs::kBranch);
    const auto yes = graph.node(env.palette, builtinDefs::kReturn);
    const auto one = graph.node(env.palette, "literal.int");

    graph.value(one, pinIds::kValue, "int", "1");
    graph.wire(entry, pinIds::kExec, enabled, pinIds::kExec);
    graph.wire(enabled, pinIds::kThen, branch, pinIds::kExec);
    graph.wire(enabled, pinIds::kReturn, branch, pinIds::kCondition);
    graph.wire(branch, pinIds::kThen, yes, pinIds::kExec);
    graph.wire(one, pinIds::kValue, yes, pinIds::kValue);

    const auto diagnostic = refusedForFallingOff(env, graph);

    EXPECT_EQ(diagnostic.nodeId.value_or(""), entry);
    EXPECT_TRUE(related(diagnostic, branch));
    EXPECT_FALSE(related(diagnostic, yes));
}

TEST(GraphReturnFlow, ALoopWhoseBodyAlwaysReturnsStillHasToReturnAfterTheLoop) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, builtinDefs::kFunctionEntry,
                                  {{"name", "Score"}, {"returns", "int"}});
    const auto enabled = graph.node(env.palette, "call:ObjectReference.IsEnabled");
    const auto loop = graph.node(env.palette, builtinDefs::kWhile);
    const auto ret = graph.node(env.palette, builtinDefs::kReturn);
    const auto one = graph.node(env.palette, "literal.int");

    graph.value(one, pinIds::kValue, "int", "1");
    graph.wire(entry, pinIds::kExec, enabled, pinIds::kExec);
    graph.wire(enabled, pinIds::kThen, loop, pinIds::kExec);
    graph.wire(enabled, pinIds::kReturn, loop, pinIds::kCondition);
    graph.wire(loop, pinIds::kBody, ret, pinIds::kExec);
    graph.wire(one, pinIds::kValue, ret, pinIds::kValue);

    const auto diagnostic = refusedForFallingOff(env, graph);

    EXPECT_TRUE(related(diagnostic, loop));
}

TEST(GraphReturnFlow, ALoopFollowedByAReturnIsAccepted) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, builtinDefs::kFunctionEntry,
                                  {{"name", "Score"}, {"returns", "int"}});
    const auto enabled = graph.node(env.palette, "call:ObjectReference.IsEnabled");
    const auto loop = graph.node(env.palette, builtinDefs::kWhile);
    const auto disable = graph.node(env.palette, "call:ObjectReference.Disable");
    const auto ret = graph.node(env.palette, builtinDefs::kReturn);
    const auto one = graph.node(env.palette, "literal.int");

    graph.value(one, pinIds::kValue, "int", "1");
    graph.wire(entry, pinIds::kExec, enabled, pinIds::kExec);
    graph.wire(enabled, pinIds::kThen, loop, pinIds::kExec);
    graph.wire(enabled, pinIds::kReturn, loop, pinIds::kCondition);
    graph.wire(loop, pinIds::kBody, disable, pinIds::kExec);
    graph.wire(disable, pinIds::kThen, loop, pinIds::kExec);
    graph.wire(loop, pinIds::kCompleted, ret, pinIds::kExec);
    graph.wire(one, pinIds::kValue, ret, pinIds::kValue);

    accepted(env, graph);
}

TEST(GraphReturnFlow, NestedBranchesThatAllReachAReturnAreAccepted) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, builtinDefs::kFunctionEntry,
                                  {{"name", "Score"}, {"returns", "int"}});
    const auto enabled = graph.node(env.palette, "call:ObjectReference.IsEnabled");
    const auto outer = graph.node(env.palette, builtinDefs::kBranch);
    const auto inner = graph.node(env.palette, builtinDefs::kBranch);
    const auto first = graph.node(env.palette, builtinDefs::kReturn);
    const auto second = graph.node(env.palette, builtinDefs::kReturn);
    const auto third = graph.node(env.palette, builtinDefs::kReturn);
    const auto one = graph.node(env.palette, "literal.int");
    const auto two = graph.node(env.palette, "literal.int");
    const auto three = graph.node(env.palette, "literal.int");

    graph.value(one, pinIds::kValue, "int", "1");
    graph.value(two, pinIds::kValue, "int", "2");
    graph.value(three, pinIds::kValue, "int", "3");
    graph.wire(entry, pinIds::kExec, enabled, pinIds::kExec);
    graph.wire(enabled, pinIds::kThen, outer, pinIds::kExec);
    graph.wire(enabled, pinIds::kReturn, outer, pinIds::kCondition);
    graph.wire(outer, pinIds::kThen, inner, pinIds::kExec);
    graph.wire(enabled, pinIds::kReturn, inner, pinIds::kCondition);
    graph.wire(inner, pinIds::kThen, first, pinIds::kExec);
    graph.wire(inner, pinIds::kElse, second, pinIds::kExec);
    graph.wire(outer, pinIds::kElse, third, pinIds::kExec);
    graph.wire(one, pinIds::kValue, first, pinIds::kValue);
    graph.wire(two, pinIds::kValue, second, pinIds::kValue);
    graph.wire(three, pinIds::kValue, third, pinIds::kValue);

    accepted(env, graph);
}

TEST(GraphReturnFlow, AVoidFunctionThatFallsOffTheEndIsFine) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, builtinDefs::kFunctionEntry, {{"name", "Go"}});
    const auto disable = graph.node(env.palette, "call:ObjectReference.Disable");
    graph.wire(entry, pinIds::kExec, disable, pinIds::kExec);

    accepted(env, graph);
}

TEST(GraphReturnFlow, AnEventIsNeverAskedToReturnAValue) {
    Env env(true);
    GraphBuilder graph("Fixture", "ObjectReference");

    const auto entry = graph.node(env.palette, "event:ObjectReference.OnLoad");
    const auto disable = graph.node(env.palette, "call:ObjectReference.Disable");
    graph.wire(entry, pinIds::kExec, disable, pinIds::kExec);

    accepted(env, graph);
}
} // namespace test_graph_return_flow
