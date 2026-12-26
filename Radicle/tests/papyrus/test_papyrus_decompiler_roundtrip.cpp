#include <gtest/gtest-spi.h>
#include <gtest/gtest.h>
#include "papyrus_test_support.hpp"
#include "papyrus_decompile_fixture.hpp"
#include <fo4/io/path_text.hpp>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winioctl.h>
#endif

namespace test_papyrus_decompiler__part2 {
using namespace fo4::papyrus_decompile_test;
TEST(PapyrusDecompiler, SimpleFunctionRoundTrips) {
  DecompileFixture f;
  f.writeWithScriptObject();
  f.write("Simple",
          "Scriptname Simple\n"
          "int Function Go()\n"
          "    int i = 5\n"
          "    i += 1\n"
          "    Return i\n"
          "EndFunction\n");
  f.roundTrip("Simple");
}

TEST(PapyrusDecompiler, ArithmeticAndStringConcatRoundTrip) {
  DecompileFixture f;
  f.writeWithScriptObject();
  f.write("Arith",
          "Scriptname Arith\n"
          "Function Go(int a, float b)\n"
          "    int c = (a * 2) + 1\n"
          "    float d = b / 2.0\n"
          "    string s = \"x\" + \"y\"\n"
          "    bool eq = a == 3\n"
          "EndFunction\n");
  f.roundTrip("Arith");
}

TEST(PapyrusDecompiler, IfElseChainRoundTrips) {
  DecompileFixture f;
  f.writeWithScriptObject();
  f.write("Cond",
          "Scriptname Cond\n"
          "Function Go(int a)\n"
          "    if a > 2\n"
          "        a = 1\n"
          "    else\n"
          "        a = 2\n"
          "    endIf\n"
          "EndFunction\n");
  f.roundTrip("Cond");
}

TEST(PapyrusDecompiler, WhileLoopRoundTrips) {
  DecompileFixture f;
  f.writeWithScriptObject();
  f.write("Loop",
          "Scriptname Loop\n"
          "Function Go()\n"
          "    int i = 0\n"
          "    while i < 5\n"
          "        i += 1\n"
          "    endWhile\n"
          "EndFunction\n");
  f.roundTrip("Loop");
}

TEST(PapyrusDecompiler, AutoPropertyRoundTrips) {
  DecompileFixture f;
  f.writeWithScriptObject();
  f.write("Props",
          "Scriptname Props\n"
          "int Property Count = 3 Auto\n"
          "Function Go()\n"
          "    Count = 7\n"
          "EndFunction\n");
  f.roundTrip("Props");
}

TEST(PapyrusDecompiler, InheritedAutoPropertyReadMapsBackToThePropertyName) {
  const std::string base = "Scriptname InheritBase\nint Property Count = 3 Auto\n";
  const std::string child =
      "Scriptname InheritChild extends InheritBase\n"
      "Function Go()\n"
      "    int i = Count\n"
      "    Count = i + 1\n"
      "EndFunction\n";

  DecompileFixture f;
  f.writeWithScriptObject();
  f.write("InheritBase", base);
  f.write("InheritChild", child);
  auto pex = f.compile("InheritChild");
  ASSERT_TRUE(pex != nullptr);
  const std::string text = Decompiler::toSource(*pex);
  SCOPED_TRACE("decompiled source:\n" + text);
  EXPECT_EQ(text.find("_Count_var"), std::string::npos);
  EXPECT_NE(text.find("I = Count"), std::string::npos);
  EXPECT_NE(text.find("Count = (I + 1)"), std::string::npos);

  DecompileFixture f2;
  f2.writeWithScriptObject();
  f2.write("InheritBase", base);
  f2.write("InheritChild", text);
  auto again = f2.compile("InheritChild");
  ASSERT_TRUE(again != nullptr);
  ASSERT_TRUE(again->objects.size() == 1);
  EXPECT_TRUE(firstDifference(pex->objects[0], again->objects[0]).empty());
}

TEST(PapyrusDecompiler, CustomPropertyWithHandlersRoundTrips) {
  DecompileFixture f;
  f.writeWithScriptObject();
  f.write("CustomProp",
          "Scriptname CustomProp\n"
          "int mValue = 0\n"
          "int Property Value\n"
          "    int Function Get()\n"
          "        Return mValue\n"
          "    EndFunction\n"
          "    Function Set(int newValue)\n"
          "        mValue = newValue\n"
          "    EndFunction\n"
          "EndProperty\n");
  f.roundTrip("CustomProp");
}

TEST(PapyrusDecompiler, StructsAndStructAccessRoundTrip) {
  DecompileFixture f;
  f.writeWithScriptObject();
  f.write("Structs",
          "Scriptname Structs\n"
          "Struct Pair\n"
          "    int iKey = 0\n"
          "    string sValue = \"\"\n"
          "EndStruct\n"
          "Function Go()\n"
          "    Pair p = new Pair\n"
          "    p.iKey = 5\n"
          "EndFunction\n");
  f.roundTrip("Structs");
}

TEST(PapyrusDecompiler, ArraysRoundTrip) {
  DecompileFixture f;
  f.writeWithScriptObject();
  f.write("Arrays",
          "Scriptname Arrays\n"
          "Function Go()\n"
          "    int[] xs = new int[3]\n"
          "    xs[0] = 1\n"
          "    xs.Add(2)\n"
          "    int n = xs.Length\n"
          "EndFunction\n");
  f.roundTrip("Arrays");
}

TEST(PapyrusDecompiler, CallsOnOtherObjectsRoundTrip) {
  DecompileFixture f;
  f.writeWithScriptObject();
  f.write("Holder", "Scriptname Holder\nint Function Give(int n)\n    Return n\nEndFunction\n");
  f.write("User",
          "Scriptname User\n"
          "Function Go(Holder h)\n"
          "    h.Give(5)\n"
          "    int x = h.Give(1)\n"
          "EndFunction\n");
  f.roundTrip("User");
}

TEST(PapyrusDecompiler, BooleanAndComparisonFormsReparseCleanly) {
  DecompileFixture f;
  f.writeWithScriptObject();
  f.write("Logic",
          "Scriptname Logic\n"
          "Function Go(int a, int b)\n"
          "    bool c = (a > 2) && (b < 4)\n"
          "    if !c\n"
          "        b = 0\n"
          "    endIf\n"
          "EndFunction\n");
  auto original = f.compile("Logic");
  ASSERT_TRUE(original != nullptr);
  const std::string text = Decompiler::toSource(*original);
  const auto reparsed = Parser::parse(text, "Logic.psc");
  ASSERT_FALSE(reparsed.hasErrors());
  DecompileFixture f2;
  f2.write("Logic", text);
  ASSERT_TRUE(f2.compile("Logic") != nullptr);
}

TEST(PapyrusDecompiler, CompositeRoundTripScriptRoundTrips) {
  DecompileFixture f;
  f.writeWithScriptObject();
  f.write("RoundTrip",
          "Scriptname RoundTrip\n"
          "{A script with most of the shapes in it}\n"
          "Struct Pair\n"
          "    int iKey = 0\n"
          "    string sValue = \"\"\n"
          "EndStruct\n"
          "int Property Count = 1 Auto Hidden\n"
          "int Property Mask = 8 AutoReadOnly\n"
          "string mName\n"
          "Event OnInit()\n"
          "    Count += 1\n"
          "    Pair p = new Pair\n"
          "    p.iKey = Count\n"
          "    if Count > 2 && mName != \"\"\n"
          "        mName = \"big\"\n"
          "    else\n"
          "        mName = \"small\"\n"
          "    endIf\n"
          "    int i = 0\n"
          "    while i < Count\n"
          "        i += 1\n"
          "    endWhile\n"
          "EndEvent\n");
  auto original = f.compile("RoundTrip");
  ASSERT_TRUE(original != nullptr);
  const std::string text = Decompiler::toSource(*original);
  const auto reparsed = Parser::parse(text, "RoundTrip.psc");
  ASSERT_FALSE(reparsed.hasErrors());
  DecompileFixture f2;
  f2.write("RoundTrip", text);
  ASSERT_TRUE(f2.compile("RoundTrip") != nullptr);
}

TEST(PapyrusDecompiler, PropertyGroupsAreEmittedAsGroupBlocksInOriginalOrder) {
  // Invariant: ungrouped properties print first, then each named group with its doc, in PEX order.
  DecompileFixture f;
  f.writeWithScriptObject();
  f.write("Grouped",
          "Scriptname Grouped\n"
          "int Property Loose Auto\n"
          "Group Stats\n"
          "{ Stat block }\n"
          "int Property Health = 100 Auto\n"
          "int Property Mana Auto\n"
          "EndGroup\n");
  auto original = f.compile("Grouped");
  ASSERT_TRUE(original != nullptr);
  const std::string text = Decompiler::toSource(*original);
  SCOPED_TRACE("decompiled source:\n" + text);

  const auto loose = text.find("Int Property Loose");
  const auto group = text.find("Group Stats\n");
  const auto doc = text.find("{  Stat block  }");
  const auto health = text.find("Int Property Health");
  const auto mana = text.find("Int Property Mana");
  const auto end = text.find("EndGroup\n");
  ASSERT_TRUE(loose != std::string::npos && group != std::string::npos && doc != std::string::npos);
  ASSERT_TRUE(health != std::string::npos && mana != std::string::npos && end != std::string::npos);
  EXPECT_LT(loose, group);
  EXPECT_LT(group, doc);
  EXPECT_LT(doc, health);
  EXPECT_LT(health, mana);
  EXPECT_LT(mana, end);

  const auto shapeOf = [](const PexFile& pex) {
    std::vector<std::pair<std::string, std::vector<std::string>>> shape;
    for (const auto& entry : pex.propertyGroups) shape.emplace_back(entry.groupName, entry.propertyNames);
    return shape;
  };
  DecompileFixture g;
  g.writeWithScriptObject();
  g.write("Grouped", text);
  auto recompiled = g.compile("Grouped");
  ASSERT_TRUE(recompiled != nullptr);
  EXPECT_EQ(shapeOf(*recompiled), shapeOf(*original));
}

TEST(PapyrusDecompiler, StructMembersFollowTheDebugStructOrder) {
  // Invariant: members print in the order the PEX struct order lists them, not their stored order.
  auto file = scriptWith(makeFunction("Go", {}, {}, {step("return", {PexValue{}})}));
  PexStructMember key;
  key.name = "iKey";
  key.type = "int";
  PexStructMember value;
  value.name = "sValue";
  value.type = "string";
  PexStruct pair;
  pair.name = "Pair";
  pair.members = {key, value};
  file.objects[0].structs.push_back(pair);
  file.structOrders.push_back(PexStructOrder{"Probe", "Pair", {"sValue", "iKey"}});
  EXPECT_EQ(Decompiler::toSource(file),
            "ScriptName Probe extends ScriptObject\n\n"
            "Struct Pair\n"
            "\tstring sValue\n"
            "\tint iKey\n"
            "EndStruct\n"
            "\n"
            "Function Go()\n"
            "\tReturn\n"
            "EndFunction\n");
}

TEST(PapyrusDecompiler, OnPrefixAloneDoesNotMakeAFunctionAnEvent) {
  // Invariant: only names in the FO4 event table or remote events become Event blocks; an On prefix alone does not.
  auto file = scriptWith(makeFunction("OnlyOnce", {}, {}, {step("return", {PexValue{}})}));
  file.objects[0].states[0].functions.push_back(
      makeFunction("OnFoo", {}, {}, {step("return", {PexValue{}})}));
  EXPECT_EQ(Decompiler::toSource(file),
            "ScriptName Probe extends ScriptObject\n\n"
            "Function OnlyOnce()\n"
            "\tReturn\n"
            "EndFunction\n"
            "\n"
            "Function OnFoo()\n"
            "\tReturn\n"
            "EndFunction\n");
}

TEST(PapyrusDecompiler, KnownEventNamesAreEventsWhateverTheDebugFunctionTypes) {
  // Invariant: event detection reads only name, return type and global flag, so absent, consistent or conflicting debug records cannot change it.
  const std::vector<std::string> names{"OnInit", "OnActivate", "OnHit", "OnCellAttach", "OnlyOnce"};
  const auto build = [&](const std::vector<std::uint8_t>* debugTypes) {
    auto file = scriptWith(makeFunction(names[0], {}, {}, {step("return", {PexValue{}})}));
    for (std::size_t i = 1; i < names.size(); ++i) {
      file.objects[0].states[0].functions.push_back(
          makeFunction(names[i], {}, {}, {step("return", {PexValue{}})}));
    }
    if (debugTypes != nullptr) {
      file.hasDebugInfo = true;
      for (std::size_t i = 0; i < names.size(); ++i) {
        file.debugFunctions.push_back(PexDebugFunction{"Probe", "", names[i], (*debugTypes)[i], {}});
      }
    }
    return file;
  };
  const std::vector<std::uint8_t> consistent{0, 0, 0, 0, 0};
  const std::vector<std::uint8_t> conflicting{2, 250, 1, 0, 2};
  const std::string expected =
      "ScriptName Probe extends ScriptObject\n\n"
      "Event OnInit()\n"
      "\tReturn\n"
      "EndEvent\n"
      "\n"
      "Event OnActivate()\n"
      "\tReturn\n"
      "EndEvent\n"
      "\n"
      "Event OnHit()\n"
      "\tReturn\n"
      "EndEvent\n"
      "\n"
      "Event OnCellAttach()\n"
      "\tReturn\n"
      "EndEvent\n"
      "\n"
      "Function OnlyOnce()\n"
      "\tReturn\n"
      "EndFunction\n";
  EXPECT_EQ(Decompiler::toSource(build(nullptr)), expected);
  EXPECT_EQ(Decompiler::toSource(build(&consistent)), expected);
  EXPECT_EQ(Decompiler::toSource(build(&conflicting)), expected);
}

TEST(PapyrusDecompiler, ScriptLocalNameThatIsNotAnEngineEventStaysAFunction) {
  // Invariant: a None-returning function named like a script-local event (flee) is a Function, because only the engine event table makes an Event.
  const auto fn = makeFunction("flee", {}, {}, {step("return", {PexValue{}})});
  EXPECT_EQ(Decompiler::toSource(scriptWith(fn)),
            "ScriptName Probe extends ScriptObject\n\n"
            "Function flee()\n"
            "\tReturn\n"
            "EndFunction\n");
}

TEST(PapyrusDecompiler, GlobalNativeFunctionsStayFunctionsEvenWithAnEventName) {
  // Invariant: a global function is never an Event, even when its name is in the event table (OnLoad) or it returns None (Hide).
  PexFunction hide;
  hide.name = "Hide";
  hide.isGlobal = true;
  hide.isNative = true;
  hide.params = {{"asName", "string"}};
  PexFunction onLoad;
  onLoad.name = "OnLoad";
  onLoad.isGlobal = true;
  onLoad.isNative = true;
  auto file = scriptWith(hide);
  file.objects[0].states[0].functions.push_back(onLoad);
  EXPECT_EQ(Decompiler::toSource(file),
            "ScriptName Probe extends ScriptObject\n\n"
            "Function Hide(string asName) Global Native\n"
            "\n"
            "Function OnLoad() Global Native\n");
}

TEST(PapyrusDecompiler, TempReadBeforeItsAssignmentIsFlaggedInTheDecompile) {
  // Invariant: a compiler temporary read before any assignment is named in a warning line, not silently printed as _temp0.
  const auto fn = makeFunction("Go", {}, {{"i", "int"}},
                               {step("assign", {identifier("i"), identifier("::temp0")}),
                                step("return", {PexValue{}})});
  const std::string text = Decompiler::toSource(scriptWith(fn));
  EXPECT_NE(text.find("\t; [decompile warning: compiler temporary ::temp0 is read before it is assigned; "
                      "decompiled as _temp0]\n"),
            std::string::npos);
}

#ifdef FO4_TEST_HOOKS
namespace {

std::filesystem::path g_decompile_swap_parent;
std::filesystem::path g_decompile_swap_moved;
std::filesystem::path g_decompile_swap_outside;
bool g_decompile_swap_done = false;

void swapDecompileParentBeforeWrite() {
  if (g_decompile_swap_done) return;
  std::filesystem::rename(g_decompile_swap_parent, g_decompile_swap_moved);
#ifdef _WIN32
  std::filesystem::create_directories(g_decompile_swap_parent);
  const HANDLE handle = ::CreateFileW(g_decompile_swap_parent.c_str(), GENERIC_WRITE,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                      OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                                      nullptr);
  if (handle == INVALID_HANDLE_VALUE) throw std::runtime_error("cannot open swap directory");
  struct MountPointHeader {
    ULONG reparse_tag;
    USHORT reparse_data_length;
    USHORT reserved;
    USHORT substitute_name_offset;
    USHORT substitute_name_length;
    USHORT print_name_offset;
    USHORT print_name_length;
  };
  const auto name = std::wstring(L"\\??\\") + g_decompile_swap_outside.native();
  const auto length = static_cast<USHORT>(name.size() * sizeof(wchar_t));
  const std::size_t payloadBytes = length + 2 * sizeof(wchar_t);
  std::vector<std::byte> buffer(sizeof(MountPointHeader) + payloadBytes);
  MountPointHeader header{};
  header.reparse_tag = IO_REPARSE_TAG_MOUNT_POINT;
  header.reparse_data_length = static_cast<USHORT>(4 * sizeof(USHORT) + payloadBytes);
  header.substitute_name_offset = 0;
  header.substitute_name_length = length;
  header.print_name_offset = static_cast<USHORT>(length + sizeof(wchar_t));
  header.print_name_length = 0;
  std::memcpy(buffer.data(), &header, sizeof(header));
  std::memcpy(buffer.data() + sizeof(header), name.data(), length);
  DWORD written = 0;
  const bool changed = ::DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, buffer.data(),
                                         static_cast<DWORD>(buffer.size()), nullptr, 0, &written, nullptr) != 0;
  ::CloseHandle(handle);
  if (!changed) throw std::runtime_error("cannot set junction");
#else
  std::filesystem::create_directory_symlink(g_decompile_swap_outside, g_decompile_swap_parent);
#endif
  g_decompile_swap_done = true;
}

struct DecompileWriteHookReset {
  ~DecompileWriteHookReset() { fo4::io::set_parent_relative_write_hook(nullptr); }
};

}

TEST(PapyrusDecompiler, FolderDecompileDoesNotFollowParentReplacedBeforeWrite) {
  DecompileFixture f;
  const auto root = std::filesystem::path(f.root);
  const auto input = root / "input";
  const auto output = root / "output";
  const auto outside = root / "outside";
  const auto moved = root / "moved";
  std::filesystem::create_directories(input);
  std::filesystem::create_directories(output);
  std::filesystem::create_directories(outside);
  writePex(input / "original.pex", "Space:Example");

  g_decompile_swap_parent = output / "Space";
  g_decompile_swap_moved = moved;
  g_decompile_swap_outside = outside;
  g_decompile_swap_done = false;

  DecompileWriteHookReset reset;
  fo4::io::set_parent_relative_write_hook(swapDecompileParentBeforeWrite);

  const auto result = fo4::papyrus::DecompileService::decompile(fo4::io::utf8(input), fo4::io::utf8(output), false, false);
  EXPECT_TRUE(g_decompile_swap_done);
  EXPECT_NE(result.find("RESULT: 1/1 decompiled"), std::string::npos);
  EXPECT_FALSE(std::filesystem::exists(outside / "Example.psc"));
  EXPECT_TRUE(std::filesystem::is_regular_file(moved / "Example.psc"));

#ifdef _WIN32
  EXPECT_NE(::RemoveDirectoryW(g_decompile_swap_parent.c_str()), 0);
#endif
}
#endif
} // namespace test_papyrus_decompiler__part2

namespace test_papyrus_decompiler_sample {
using fo4::papyrus::test::stratifiedSample;

namespace {

const std::filesystem::path kSampleRoot = "/corpus";

std::vector<std::filesystem::path> scriptsUnderRoot(std::initializer_list<const char*> names) {
  std::vector<std::filesystem::path> files;
  for (const char* name : names) files.push_back(kSampleRoot / name);
  return files;
}

std::vector<std::string> sampledNames(const std::vector<std::filesystem::path>& files) {
  std::vector<std::string> names;
  for (const auto& file : files) names.push_back(file.generic_string());
  return names;
}

}  // namespace

TEST(PapyrusDecompilerSample, EveryKthFileInCaseInsensitiveOrderSpansTheCorpus) {
  const auto sample = stratifiedSample(
      scriptsUnderRoot({"Zeta.psc", "alpha.psc", "Mid/beta.psc", "gamma.psc", "Delta/one.psc",
                        "epsilon.psc", "Kappa.psc", "lambda/x.psc", "omega.psc", "Beta.psc"}),
      {kSampleRoot}, 3);
  EXPECT_EQ(sample.stride, 4u);
  const std::vector<std::string> every4th{"/corpus/alpha.psc", "/corpus/gamma.psc",
                                          "/corpus/omega.psc"};
  EXPECT_EQ(sampledNames(sample.files), every4th);
}

TEST(PapyrusDecompilerSample, FilesThatFitTheLimitAreAllTakenWithStrideOne) {
  const auto files = scriptsUnderRoot({"delta.psc", "Charlie.psc", "bravo.psc", "Alpha.psc"});
  const std::vector<std::string> ordered{"/corpus/Alpha.psc", "/corpus/bravo.psc",
                                         "/corpus/Charlie.psc", "/corpus/delta.psc"};
  for (const std::size_t limit : {4u, 9u, 0u}) {
    const auto sample = stratifiedSample(files, {kSampleRoot}, limit);
    EXPECT_EQ(sample.stride, 1u) << "limit " << limit;
    EXPECT_EQ(sampledNames(sample.files), ordered) << "limit " << limit;
  }
}

TEST(PapyrusDecompilerSample, SelectionDoesNotDependOnDirectoryEnumerationOrder) {
  auto reversed = scriptsUnderRoot({"Zeta.psc", "alpha.psc", "Mid/beta.psc", "gamma.psc",
                                    "Delta/one.psc", "epsilon.psc", "Kappa.psc", "lambda/x.psc",
                                    "omega.psc", "Beta.psc"});
  const auto forward = stratifiedSample(reversed, {kSampleRoot}, 3);
  std::reverse(reversed.begin(), reversed.end());
  const auto backward = stratifiedSample(reversed, {kSampleRoot}, 3);
  EXPECT_EQ(backward.stride, forward.stride);
  EXPECT_EQ(sampledNames(backward.files), sampledNames(forward.files));
}

namespace {

void unsetCorpusFloor() {
#ifdef _WIN32
  _putenv_s("FO4RE_PEX_MIN_PAIRS", "");
#else
  unsetenv("FO4RE_PEX_MIN_PAIRS");
#endif
}

void setCorpusFloor(const char* value) {
#ifdef _WIN32
  _putenv_s("FO4RE_PEX_MIN_PAIRS", value);
#else
  setenv("FO4RE_PEX_MIN_PAIRS", value, 1);
#endif
}

struct CorpusFloorRestorer {
  std::optional<std::string> previous = [] {
    const char* value = std::getenv("FO4RE_PEX_MIN_PAIRS");
    return value ? std::optional<std::string>(value) : std::nullopt;
  }();
  ~CorpusFloorRestorer() {
    if (previous)
      setCorpusFloor(previous->c_str());
    else
      unsetCorpusFloor();
  }
};

}  // namespace

TEST(PapyrusCorpusFloor, OnlyAnUnsetOrEmptyValueFallsBackToTheDefault) {
  const CorpusFloorRestorer restore;
  const auto parse = [](const char* value) {
    setCorpusFloor(value);
    return fo4::papyrus::test::corpusFloor("FO4RE_PEX_MIN_PAIRS", 7);
  };
  unsetCorpusFloor();
  EXPECT_EQ(fo4::papyrus::test::corpusFloor("FO4RE_PEX_MIN_PAIRS", 7), 7u);
  EXPECT_EQ(parse(""), 7u);
  EXPECT_EQ(parse("200"), 200u);
  std::size_t floor = 0;
  for (const char* bad : {"0", "-5", "150abc", "abc"}) {
    EXPECT_NONFATAL_FAILURE(floor = parse(bad), "must be a positive integer");
    EXPECT_EQ(floor, 7u) << bad;
  }
}
} // namespace test_papyrus_decompiler_sample
