#include <gtest/gtest.h>
#include <fo4/io/path_text.hpp>
#include <fo4/papyrus/code_generator.hpp>
#include "papyrus_test_support.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

namespace test_papyrus_codegen_corners {
using fo4::papyrus::codegen_test::CodegenFixture;
using fo4::papyrus::codegen_test::function;
using fo4::papyrus::codegen_test::listing;

// Invariant: an else-if chain sends each failed test to the next and each taken branch to the end.
TEST(PapyrusCodegen, ElseIfChainJumpsFromEachBranchToTheEndOfTheChain) {
  CodegenFixture f;
  f.writeWithScriptObject();
  f.write("Chain",
          "Scriptname Chain\nFunction Go(bool abA, bool abB)\n    if abA\n        Log(1)\n"
          "    elseif abB\n        Log(2)\n    else\n        Log(3)\n    endIf\nEndFunction\n"
          "Function Log(int aiWhich)\nEndFunction\n");
  const auto obj = f.compileObject("Chain");

  EXPECT_EQ(listing(function(obj, "Go")),
            (std::vector<std::string>{"jmpf abA 3", "callmethod Log self ::nonevar 1", "jmp 5",
                                      "jmpf abB 3", "callmethod Log self ::nonevar 2", "jmp 2",
                                      "callmethod Log self ::nonevar 3"}));
}

// Invariant: a return inside a loop body keeps the loop exit and back-jump offsets on the right instructions.
TEST(PapyrusCodegen, ReturnInsideALoopKeepsTheExitAndBackJumpOffsets) {
  CodegenFixture f;
  f.writeWithScriptObject();
  f.write("Search",
          "Scriptname Search\nint Function Find(int aiLimit)\n    int i = 0\n    while i < aiLimit\n"
          "        if i == 2\n            return i\n        endIf\n        i += 1\n    endWhile\n"
          "    return i\nEndFunction\n");
  const auto obj = f.compileObject("Search");

  EXPECT_EQ(listing(function(obj, "Find")),
            (std::vector<std::string>{"assign I 0", "cmp_lt T I aiLimit", "jmpf T 7", "cmp_eq T I 2",
                                      "jmpf T 3", "return I", "jmp 1", "iadd I I 1", "jmp -7",
                                      "return I"}));
}

// Invariant: temps freed by one statement are reused by the next, so locals do not grow per statement.
TEST(PapyrusCodegen, TemporariesFreedByOneStatementAreReusedByTheNext) {
  CodegenFixture f;
  f.writeWithScriptObject();
  f.write("Temps",
          "Scriptname Temps\nFunction Go(int aiX)\n    float a = aiX * 1.5\n"
          "    float b = aiX * 2.5\nEndFunction\n");
  const auto obj = f.compileObject("Temps");
  const auto& fn = function(obj, "Go");

  EXPECT_EQ(listing(fn), (std::vector<std::string>{"cast T aiX", "fmul a T 1.5", "cast T aiX",
                                                   "fmul b T 2.5"}));
  int temps = 0;
  for (const auto& local : fn.locals) {
    if (local.name.rfind("::temp", 0) == 0) ++temps;
  }
  EXPECT_EQ(temps, 1);
}

// Invariant: an Auto backing variable holds its literal converted to the property type, else zero.
TEST(PapyrusCodegen, AutoBackingVariableDefaultsConvertTheLiteralOrFallBackToZero) {
  CodegenFixture f;
  f.writeWithScriptObject();
  f.write("Backing", "Scriptname Backing\nfloat Property Scale = 2 Auto\nstring Property Label Auto\n");
  const auto obj = f.compileObject("Backing");

  ASSERT_TRUE(obj.variables.size() == 2);
  EXPECT_EQ(obj.variables[0].name, "::Scale_var");
  ASSERT_TRUE(obj.variables[0].defaultValue.has_value());
  EXPECT_EQ(obj.variables[0].defaultValue->type, fo4::pex::PexValueType::Float);
  EXPECT_EQ(obj.variables[0].defaultValue->float_, 2.0F);
  EXPECT_EQ(obj.variables[1].name, "::Label_var");
  ASSERT_TRUE(obj.variables[1].defaultValue.has_value());
  EXPECT_EQ(obj.variables[1].defaultValue->str, "");
}

// Invariant: an AutoReadOnly getter returns its literal in the declared type (int literal to float).
TEST(PapyrusCodegen, AutoReadOnlyGettersReturnTheLiteralInTheDeclaredType) {
  CodegenFixture f;
  f.writeWithScriptObject();
  f.write("Consts2",
          "Scriptname Consts2\nfloat Property Scale = 2 AutoReadOnly\n"
          "string Property Label = \"hi\" AutoReadOnly\n");
  const auto obj = f.compileObject("Consts2");

  ASSERT_TRUE(obj.properties.size() == 2);
  ASSERT_TRUE(obj.properties[0].readHandler.has_value());
  ASSERT_TRUE(obj.properties[1].readHandler.has_value());
  EXPECT_EQ(listing(*obj.properties[0].readHandler), (std::vector<std::string>{"return 2.0"}));
  EXPECT_EQ(listing(*obj.properties[1].readHandler), (std::vector<std::string>{"return \"hi\""}));
}

// Invariant: an explicit "as" cast between int, float and string emits exactly one cast into its destination.
TEST(PapyrusCodegen, ExplicitIntToStringAndFloatToIntCastsEmitOneCastEach) {
  CodegenFixture f;
  f.writeWithScriptObject();
  f.write("Casts",
          "Scriptname Casts\nFunction Go(int aiX, float afY)\n    string s = aiX as string\n"
          "    int i = afY as int\nEndFunction\n");
  const auto obj = f.compileObject("Casts");

  EXPECT_EQ(listing(function(obj, "Go")), (std::vector<std::string>{"cast S aiX", "cast I afY"}));
}

// Invariant: an int literal beside a float operand folds to a float constant instead of an emitted cast.
TEST(PapyrusCodegen, IntLiteralsBesideFloatOperandsFoldToFloatConstants) {
  CodegenFixture f;
  f.writeWithScriptObject();
  f.write("Fold2",
          "Scriptname Fold2\nFunction Go(float afValue)\n    float f = afValue * 2\n"
          "    bool b = afValue == 2\n    float g = -2\nEndFunction\n");
  const auto obj = f.compileObject("Fold2");

  EXPECT_EQ(listing(function(obj, "Go")),
            (std::vector<std::string>{"fmul f afValue 2.0", "cmp_eq b afValue 2.0",
                                      "assign g -2.0"}));
}

// Invariant: a chained concatenation casts each non-string operand once and chains through a temp.
TEST(PapyrusCodegen, ChainedConcatenationCastsTheIntOperandAndChainsThroughATemp) {
  CodegenFixture f;
  f.writeWithScriptObject();
  f.write("Chain2",
          "Scriptname Chain2\nFunction Go(int aiCount)\n    string s = \"n=\" + aiCount + \"!\"\n"
          "EndFunction\n");
  const auto obj = f.compileObject("Chain2");

  EXPECT_EQ(listing(function(obj, "Go")),
            (std::vector<std::string>{"cast T aiCount", "strcat T \"n=\" T", "strcat S T \"!\""}));
}

// Invariant: states keep source order after the empty state, and only the Auto State is the auto state.
TEST(PapyrusCodegen, StatesKeepSourceOrderAfterTheEmptyStateAndOnlyOneIsAuto) {
  CodegenFixture f;
  f.writeWithScriptObject();
  f.write("Ordered",
          "Scriptname Ordered\nState Busy\n    Function Poke()\n    EndFunction\nEndState\n"
          "Auto State Idle\nEndState\n");
  const auto obj = f.compileObject("Ordered");

  EXPECT_EQ(obj.autoStateName, "Idle");
  ASSERT_TRUE(obj.states.size() == 3);
  EXPECT_TRUE(obj.states[0].name.empty());
  EXPECT_EQ(obj.states[1].name, "Busy");
  EXPECT_EQ(obj.states[2].name, "Idle");
}

// Invariant: a named Group lists only its own properties and the ungrouped ones form the unnamed group.
TEST(PapyrusCodegen, NamedGroupListsItsOwnPropertiesApartFromUngroupedOnes) {
  CodegenFixture f;
  f.writeWithScriptObject();
  f.write("Groups",
          "Scriptname Groups\nGroup Visuals\nint Property A Auto\nint Property B Auto\nEndGroup\n"
          "int Property C Auto\n");
  const auto result = f.compile("Groups");

  ASSERT_TRUE(result.pex != nullptr);
  ASSERT_TRUE(result.pex->propertyGroups.size() == 2);
  EXPECT_TRUE(result.pex->propertyGroups[0].groupName.empty());
  EXPECT_EQ(result.pex->propertyGroups[0].propertyNames, (std::vector<std::string>{"C"}));
  EXPECT_EQ(result.pex->propertyGroups[1].groupName, "Visuals");
  EXPECT_EQ(result.pex->propertyGroups[1].propertyNames, (std::vector<std::string>{"A", "B"}));
}

// Invariant: a CustomEventName literal is qualified by the script that declares the event.
TEST(PapyrusCodegen, CustomEventNameArgumentIsQualifiedByTheDeclaringScript) {
  CodegenFixture f;
  f.writeWithScriptObject();
  f.write("Sender", "Scriptname Sender\nCustomEvent Ready\n");
  f.write("Util",
          "Scriptname Util\nFunction Hook(Sender akSender, CustomEventName asEvent) Global\n"
          "EndFunction\n");
  f.write("Caller",
          "Scriptname Caller\nFunction Go(Sender akSender)\n    Util.Hook(akSender, \"Ready\")\n"
          "EndFunction\n");
  const auto obj = f.compileObject("Caller");

  EXPECT_EQ(listing(function(obj, "Go")),
            (std::vector<std::string>{"callstatic Util Hook ::nonevar akSender \"sender_Ready\""}));
}

// Invariant: a struct member read or written through an array element goes via that element's temp.
TEST(PapyrusCodegen, StructMemberOfAnArrayElementIsReadAndWrittenThroughATemp) {
  CodegenFixture f;
  f.writeWithScriptObject();
  f.write("Elements",
          "Scriptname Elements\nStruct Point\n    float fX = 0.0\nEndStruct\nFunction Go()\n"
          "    Point[] pts = new Point[2]\n    pts[0].fX = 2.0\n    float got = pts[1].fX\n"
          "EndFunction\n");
  const auto obj = f.compileObject("Elements");

  EXPECT_EQ(listing(function(obj, "Go")),
            (std::vector<std::string>{"array_create pts 2", "assign T 2.0",
                                      "array_getelement T pts 0", "struct_set T fX T",
                                      "array_getelement T pts 1", "struct_get got T fX"}));
}

// Invariant: FindStruct and Insert emit their own opcodes, FindStruct with the default start of 0.
TEST(PapyrusCodegen, FindStructAndInsertUseTheirOpcodesAndDefaultStart) {
  CodegenFixture f;
  f.writeWithScriptObject();
  f.write("Search2",
          "Scriptname Search2\nStruct Point\n    float fX = 0.0\nEndStruct\nFunction Go(Point akPoint)\n"
          "    Point[] pts = new Point[2]\n    int at = pts.FindStruct(\"fX\", 2.0)\n"
          "    pts.Insert(akPoint, 0)\nEndFunction\n");
  const auto obj = f.compileObject("Search2");

  EXPECT_EQ(listing(function(obj, "Go")),
            (std::vector<std::string>{"array_create pts 2", "array_findstruct pts at \"fX\" 2.0 0",
                                      "array_insert pts akPoint 0"}));
}
} // namespace test_papyrus_codegen_corners

namespace test_papyrus_compile_staging {
namespace {

using fo4::papyrus::test::ScratchRoot;

std::optional<std::string> refusal(const std::vector<std::filesystem::path>& files,
                                   const std::filesystem::path& staging) {
  try {
    fo4::papyrus::stageNamespacedScripts(files, staging);
  } catch (const fo4::papyrus::CompileStagingError& error) {
    return error.what();
  }
  return std::nullopt;
}

}  // namespace

TEST(PapyrusCompileStaging, ReportsAnUnstageableNamespacePartAsAnErrorNotAsNoStaging) {
  ScratchRoot root("compile-staging");
  const auto source = root.write("src/Good.psc", "ScriptName Good:Foo\nFunction Ping()\nEndFunction\n");
  const auto staging = root.path() / "staging";
  root.write("staging/Good");

  const auto message = refusal({source}, staging);
  ASSERT_TRUE(message.has_value());
  EXPECT_NE(message->find("Refused to compile"), std::string::npos);
  EXPECT_NE(message->find("staging"), std::string::npos) << *message;
  EXPECT_FALSE(std::filesystem::exists(staging));
}

TEST(PapyrusCompileStaging, RefusesAnUnsafeScriptNameAndWritesNothingOutsideStaging) {
  const std::vector<std::tuple<std::string, std::string, std::string>> rows = {
      {"ScriptName A:B?:C", "", "unsafe namespace part"},
      {"ScriptName ..:..:Evil", "../Evil.psc", "Refused to compile"},
      {"ScriptName A:..:B", "", "Refused to compile"},
      {"ScriptName MyMod:/fo4ide_gt086_escape:Evil", "/fo4ide_gt086_escape/Evil.psc", "Refused to compile"},
  };
  for (const auto& [scriptLine, escapeText, fragment] : rows) {
    SCOPED_TRACE(scriptLine);
    ScratchRoot root("compile-staging");
    const auto source = root.write("src/Evil.psc", scriptLine + "\nFunction Ping()\nEndFunction\n");
    const auto staging = root.path() / "staging";
    const bool hasEscape = !escapeText.empty();
    const auto escaped = hasEscape ? root.path() / escapeText : std::filesystem::path{};

    const auto message = refusal({source}, staging);
    const bool escapedWritten = hasEscape && std::filesystem::exists(escaped);
    std::error_code ec;
    if (hasEscape) std::filesystem::remove(escaped, ec);
    ASSERT_TRUE(message.has_value());
    EXPECT_NE(message->find(fragment), std::string::npos);
    if (hasEscape) { EXPECT_FALSE(escapedWritten); }
    EXPECT_FALSE(std::filesystem::exists(staging));
  }
}

TEST(PapyrusCompileStaging, StagesANamespacedScriptUnderItsNamespaceFolders) {
  ScratchRoot root("compile-staging");
  const auto source = root.write("src/Foo.psc", "ScriptName MyMod:Quests:Foo\nFunction Ping()\nEndFunction\n");
  const auto staging = root.path() / "staging";

  const auto result = fo4::papyrus::stageNamespacedScripts({source}, staging);
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(fo4::io::utf8(*result), fo4::io::utf8(staging));
  EXPECT_TRUE(std::filesystem::is_regular_file(staging / "MyMod" / "Quests" / "Foo.psc"));
}

TEST(PapyrusCompileStaging, ResolvesTheNamespaceRootOfASingleFileOrFallsBackToItsFolder) {
  ScratchRoot root("compile-staging");
  const auto out = fo4::io::utf8(root.path() / "out");

  const auto matched = root.write("A/B/Foo.psc", "ScriptName A:B:Foo\nFunction Ping()\nEndFunction\n");
  const auto matchedPlan = fo4::papyrus::planCompile(fo4::io::utf8(matched), out, "", {});
  EXPECT_EQ(matchedPlan.workDir, fo4::io::utf8(root.path()));
  EXPECT_EQ(matchedPlan.target, "A:B:Foo");

  const auto mismatched = root.write("Other/Foo.psc", "ScriptName A:B:Foo\nFunction Ping()\nEndFunction\n");
  const auto mismatchedPlan = fo4::papyrus::planCompile(fo4::io::utf8(mismatched), out, "", {});
  EXPECT_EQ(mismatchedPlan.workDir, fo4::io::utf8(root.path() / "Other"));
  EXPECT_EQ(mismatchedPlan.target, "Foo.psc");
}

TEST(PapyrusCompileStaging, DedupesImportsCaseInsensitivelyKeepingFirstOccurrenceOrder) {
  ScratchRoot root("compile-staging");
  const auto source = root.write("Src/Foo.psc", "ScriptName Foo\nFunction Ping()\nEndFunction\n");

  const auto plan = fo4::papyrus::planCompile(
      fo4::io::utf8(source), fo4::io::utf8(root.path() / "out"),
      "\"C:/Mods/Scripts\";c:/mods/scripts;;  ;D:/Other", {"c:/MODS/scripts", "E:/Base"});
  EXPECT_EQ(plan.importArg, "C:/Mods/Scripts;D:/Other;E:/Base;" + fo4::io::utf8(root.path() / "Src"));
}
} // namespace test_papyrus_compile_staging
