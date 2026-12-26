#include <gtest/gtest-spi.h>
#include <gtest/gtest.h>
#include "papyrus_decompile_fixture.hpp"
#include <fo4/io/path_text.hpp>
#include <cctype>
#include <cstring>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winioctl.h>
#endif

using namespace fo4::papyrus_decompile_test;
TEST(PapyrusDecompiler, FolderDecompileWritesNamespacedSourceAndReportsFailures) {
  DecompileFixture f;
  const auto input = std::filesystem::path(f.root) / "input";
  const auto output = std::filesystem::path(f.root) / "output";
  std::filesystem::create_directories(input / "nested");
  auto pex = scriptWith(makeFunction("Run", {}, {}, {}), "Space:Example");
  pex.majorVersion = 3;
  pex.minorVersion = 9;
  pex.gameId = 2;
  pex.rebuildStringTable();
  const auto bytes = pex.toBytes();
  std::ofstream good(input / "nested" / "example.PEX", std::ios::binary);
  good.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  good.close();
  std::ofstream(input / "bad.pex") << "invalid";
  const auto result = fo4::papyrus::DecompileService::decompile(fo4::io::utf8(input), fo4::io::utf8(output), false, false);
  EXPECT_NE(result.find("RESULT: 1/2 decompiled -> .psc"), std::string::npos);
  EXPECT_NE(result.find("bad.pex:"), std::string::npos);
  EXPECT_TRUE(std::filesystem::exists(output / "Space" / "Example.psc"));
}

// Detects: a linked input must not be decompiled a second time.
TEST(PapyrusDecompiler, FolderDecompileSkipsInputSymlinks) {
  DecompileFixture f;
  const auto input = std::filesystem::path(f.root) / "input";
  std::filesystem::create_directories(input);
  writePex(input / "original.pex", "Example");
  std::error_code ec;
  std::filesystem::create_symlink(input / "original.pex", input / "link.pex", ec);
  if (ec) GTEST_SKIP() << "Cannot create file symlink: " << ec.message();
  const auto result = fo4::papyrus::DecompileService::decompile(fo4::io::utf8(input), "", false, false);
  EXPECT_NE(result.find("RESULT: 1/1 decompiled"), std::string::npos);
}

// Detects: an output namespace link must not redirect a decompile outside the output folder.
TEST(PapyrusDecompiler, FolderDecompileRejectsLinkedNamespace) {
  DecompileFixture f;
  const auto root = std::filesystem::path(f.root);
  const auto input = root / "input";
  const auto output = root / "output";
  const auto outside = root / "outside";
  std::filesystem::create_directories(input);
  std::filesystem::create_directories(output);
  std::filesystem::create_directories(outside);
  auto pex = scriptWith(makeFunction("Run", {}, {}, {}), "Space:Example");
  pex.majorVersion = 3; pex.minorVersion = 9; pex.gameId = 2;
  pex.rebuildStringTable();
  const auto bytes = pex.toBytes();
  std::ofstream file(input / "original.pex", std::ios::binary);
  file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  file.close();
  std::error_code ec;
  std::filesystem::create_directory_symlink(outside, output / "Space", ec);
  if (ec) GTEST_SKIP() << "Cannot create directory symlink: " << ec.message();
  const auto result = fo4::papyrus::DecompileService::decompile(fo4::io::utf8(input), fo4::io::utf8(output), false, false);
  EXPECT_NE(result.find("RESULT: 0/1 decompiled"), std::string::npos);
  EXPECT_FALSE(std::filesystem::exists(outside / "Example.psc"));
}

// Detects: a destination link must not overwrite its external target.
TEST(PapyrusDecompiler, DecompileDoesNotFollowDestinationLink) {
  DecompileFixture f;
  const auto root = std::filesystem::path(f.root);
  std::filesystem::create_directories(root / "output");
  auto pex = scriptWith(makeFunction("Run", {}, {}, {}), "Example");
  pex.majorVersion = 3; pex.minorVersion = 9; pex.gameId = 2;
  pex.rebuildStringTable();
  const auto bytes = pex.toBytes();
  std::ofstream file(root / "original.pex", std::ios::binary);
  file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  file.close();
  std::ofstream(root / "outside.psc") << "keep";
  std::error_code ec;
  std::filesystem::create_symlink(root / "outside.psc", root / "output" / "Example.psc", ec);
  if (ec) GTEST_SKIP() << "Cannot create file symlink: " << ec.message();
  fo4::papyrus::DecompileService::decompile(fo4::io::utf8(root / "original.pex"), fo4::io::utf8(root / "output"), false, true);
  std::ifstream outside(root / "outside.psc");
  std::string contents; outside >> contents;
  EXPECT_EQ(contents, "keep");
  EXPECT_TRUE(std::filesystem::is_symlink(std::filesystem::symlink_status(root / "output" / "Example.psc")));
}

// Detects: scripts that derive the same destination must not silently overwrite each other.
TEST(PapyrusDecompiler, FolderDecompileReportsDuplicateDestination) {
  DecompileFixture f;
  const auto root = std::filesystem::path(f.root);
  std::filesystem::create_directories(root / "input");
  auto pex = scriptWith(makeFunction("Run", {}, {}, {}), "Example");
  pex.majorVersion = 3; pex.minorVersion = 9; pex.gameId = 2;
  pex.rebuildStringTable();
  const auto bytes = pex.toBytes();
  for (const auto* name : {"a.pex", "b.pex"}) {
    std::ofstream file(root / "input" / name, std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  const auto result = fo4::papyrus::DecompileService::decompile(fo4::io::utf8(root / "input"), fo4::io::utf8(root / "output"), false, false);
  EXPECT_NE(result.find("RESULT: 1/2 decompiled"), std::string::npos);
  EXPECT_NE(result.find("duplicate"), std::string::npos);
}

#ifndef _WIN32
// Detects: case-distinct script names on a case-sensitive filesystem must both be written.
TEST(PapyrusDecompiler, FolderDecompileKeepsCaseDistinctOutputs) {
  DecompileFixture f;
  const auto root = std::filesystem::path(f.root);
  std::filesystem::create_directories(root / "input");
  std::filesystem::create_directories(root / "output");
  std::ofstream(root / "output" / "case-probe") << "probe";
  if (std::filesystem::exists(root / "output" / "CASE-PROBE")) {
    GTEST_SKIP() << "Output filesystem is case-insensitive";
  }
  for (const auto& [filename, object] : {std::pair{"a.pex", "Foo"}, std::pair{"b.pex", "foo"}}) {
    writePex(root / "input" / filename, object);
  }
  const auto result = fo4::papyrus::DecompileService::decompile(
      fo4::io::utf8(root / "input"), fo4::io::utf8(root / "output"), false, false);
  EXPECT_NE(result.find("RESULT: 2/2 decompiled"), std::string::npos);
  EXPECT_TRUE(std::filesystem::is_regular_file(root / "output" / "Foo.psc"));
  EXPECT_TRUE(std::filesystem::is_regular_file(root / "output" / "foo.psc"));
}

// Detects: case aliases on a case-insensitive POSIX volume must not overwrite an earlier output.
TEST(PapyrusDecompiler, FolderDecompileReportsCaseAliasesOnInsensitiveVolume) {
  DecompileFixture f;
  const auto root = std::filesystem::path(f.root);
  std::filesystem::create_directories(root / "input");
  std::filesystem::create_directories(root / "output");
  std::ofstream(root / "output" / "case-probe") << "probe";
  if (!std::filesystem::exists(root / "output" / "CASE-PROBE")) {
    GTEST_SKIP() << "Output filesystem is case-sensitive";
  }
  for (const auto& [filename, object] : {std::pair{"a.pex", "Foo"}, std::pair{"b.pex", "foo"}}) {
    writePex(root / "input" / filename, object);
  }
  const auto result = fo4::papyrus::DecompileService::decompile(
      fo4::io::utf8(root / "input"), fo4::io::utf8(root / "output"), false, false);
  EXPECT_NE(result.find("RESULT: 1/2 decompiled"), std::string::npos);
  EXPECT_NE(result.find("duplicate output"), std::string::npos);
}
#endif

#ifdef _WIN32
// Detects: Windows trailing-dot aliases must not silently overwrite a different script.
TEST(PapyrusDecompiler, FolderDecompileRejectsWindowsNamespaceAliases) {
  DecompileFixture f;
  const auto root = std::filesystem::path(f.root);
  std::filesystem::create_directories(root / "input");
  for (const auto& [filename, object] : {std::pair{"a.pex", "Space:Example"},
                                         std::pair{"b.pex", "Space.:Example"}}) {
    writePex(root / "input" / filename, object);
  }
  const auto result = fo4::papyrus::DecompileService::decompile(
      fo4::io::utf8(root / "input"), fo4::io::utf8(root / "output"), false, false);
  EXPECT_NE(result.find("RESULT: 1/2 decompiled"), std::string::npos);
  EXPECT_NE(result.find("invalid Windows output"), std::string::npos);
  EXPECT_TRUE(std::filesystem::is_regular_file(root / "output" / "Space" / "Example.psc"));
}

// Detects: a Windows short directory alias must not produce a second output for the same file.
TEST(PapyrusDecompiler, FolderDecompileReportsWindowsShortNameAlias) {
  DecompileFixture f;
  const auto root = std::filesystem::path(f.root);
  const auto folder = root / "output" / "LongNamespaceName";
  std::filesystem::create_directories(root / "input");
  std::filesystem::create_directories(folder);
  const auto length = GetShortPathNameW(folder.c_str(), nullptr, 0);
  if (!length) GTEST_SKIP() << "Short names unavailable";
  std::wstring shortPath(length, L'\0');
  const auto actual = GetShortPathNameW(folder.c_str(), shortPath.data(), length);
  if (!actual || actual >= length) GTEST_SKIP() << "Short names unavailable";
  shortPath.resize(actual);
  const auto alias = std::filesystem::path(shortPath).filename().string();
  if (alias == "LongNamespaceName") GTEST_SKIP() << "Filesystem did not assign a short name";
  for (const auto& [filename, object] : {std::pair{std::string("a.pex"), std::string("LongNamespaceName:Example")},
                                         std::pair{std::string("b.pex"), alias + ":Example"}}) {
    writePex(root / "input" / filename, object);
  }
  const auto result = fo4::papyrus::DecompileService::decompile(
      fo4::io::utf8(root / "input"), fo4::io::utf8(root / "output"), false, false);
  EXPECT_NE(result.find("RESULT: 1/2 decompiled"), std::string::npos);
  EXPECT_NE(result.find("duplicate output"), std::string::npos);
}
#endif

// Detects: assembly folder output must use the input basename instead of the script namespace.
TEST(PapyrusDecompiler, FolderDisassemblyUsesInputBasename) {
  DecompileFixture f;
  const auto input = std::filesystem::path(f.root) / "input";
  const auto output = std::filesystem::path(f.root) / "output";
  std::filesystem::create_directories(input);
  auto pex = scriptWith(makeFunction("Run", {}, {}, {}), "Space:Example");
  pex.majorVersion = 3;
  pex.minorVersion = 9;
  pex.gameId = 2;
  pex.rebuildStringTable();
  const auto bytes = pex.toBytes();
  std::ofstream file(input / "original.pex", std::ios::binary);
  file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  file.close();
  const auto result = fo4::papyrus::DecompileService::decompile(fo4::io::utf8(input), fo4::io::utf8(output), true, false);
  EXPECT_NE(result.find("RESULT: 1/1 decompiled -> .pas"), std::string::npos);
  EXPECT_TRUE(std::filesystem::exists(output / "original.pas"));
}

TEST(PapyrusDecompiler, ZeroAssignmentToLocalIsHoistedToItsDeclaration) {
  const auto fn = makeFunction("Go", {}, {{"i", "int"}},
                           {step("assign", {identifier("i"), integer(0)}), step("return", {PexValue{}})});
  EXPECT_EQ(Decompiler::toSource(scriptWith(fn)),
            "ScriptName Probe extends ScriptObject\n\n"
            "Function Go()\n"
            "\tint i\n"
            "\tReturn\n"
            "EndFunction\n");
}

TEST(PapyrusDecompiler, CallWhoseResultIsNeverReadStillEmitsTheCall) {
  const auto fn = makeFunction("Go", {}, {},
                           {step("callmethod", {identifier("Ping"), identifier("self"), identifier("::temp0")}, 3),
                            step("return", {PexValue{}})});
  EXPECT_EQ(Decompiler::toSource(scriptWith(fn)),
            "ScriptName Probe extends ScriptObject\n\n"
            "Function Go()\n"
            "\tPing()\n"
            "\tReturn\n"
            "EndFunction\n");
}

TEST(PapyrusDecompiler, ReusedCallResultIsEvaluatedOnceForArrayUpdate) {
  const auto fn = makeFunction("Go", {}, {{"::temp0", "int[]"}, {"::temp1", "int"}},
      {step("callmethod", {identifier("GetValues"), identifier("self"), identifier("::temp0")}, 3),
       step("array_getelement", {identifier("::temp1"), identifier("::temp0"), integer(0)}),
       step("iadd", {identifier("::temp1"), identifier("::temp1"), integer(1)}),
       step("array_setelement", {identifier("::temp0"), integer(0), identifier("::temp1")}),
       step("return", {PexValue{}})});
  const auto source = Decompiler::toSource(scriptWith(fn));
  const auto call = source.find("GetValues()");
  ASSERT_NE(call, std::string::npos);
  EXPECT_EQ(source.find("GetValues()", call + 1), std::string::npos);
  EXPECT_NE(source.find("_temp0 = GetValues()"), std::string::npos);
  EXPECT_NE(source.find("_temp0[0]"), std::string::npos);
}

TEST(PapyrusDecompiler, ReusedPropertyResultIsEvaluatedOnceForArrayUpdate) {
  const auto fn = makeFunction("Go", {}, {{"::temp0", "int[]"}, {"::temp1", "int"}},
      {step("propget", {identifier("Values"), identifier("self"), identifier("::temp0")}),
       step("array_getelement", {identifier("::temp1"), identifier("::temp0"), integer(0)}),
       step("iadd", {identifier("::temp1"), identifier("::temp1"), integer(1)}),
       step("array_setelement", {identifier("::temp0"), integer(0), identifier("::temp1")}),
       step("return", {PexValue{}})});
  const auto source = Decompiler::toSource(scriptWith(fn));
  EXPECT_NE(source.find("_temp0 = Values"), std::string::npos);
  EXPECT_NE(source.find("_temp0[0]"), std::string::npos);
  const auto property = source.find("Values");
  ASSERT_NE(property, std::string::npos);
  EXPECT_EQ(source.find("Values", property + 1), std::string::npos);
}

TEST(PapyrusDecompiler, TwoJumpsOnOneConditionFoldIntoOneCompoundIf) {
  const auto fn = makeFunction("Go", {{"a", "bool"}}, {},
                           {step("jmpf", {identifier("a"), integer(1)}),
                            step("jmpf", {identifier("a"), integer(2)}),
                            step("return", {PexValue{}}),
                            step("return", {PexValue{}})});
  EXPECT_EQ(Decompiler::toSource(scriptWith(fn)),
            "ScriptName Probe extends ScriptObject\n\n"
            "Function Go(bool a)\n"
            "\tIf ((a && a))\n"
            "\t\tReturn\n"
            "\tEndIf\n"
            "\tReturn\n"
            "EndFunction\n");
}

TEST(PapyrusDecompiler, DeeplyNestedJumpsFallBackToAssemblyInsteadOfOverflowingTheStack) {
  // Detects unbounded If nesting from a crafted .pex: each level was a native stack frame, so deep input crashed.
  constexpr int kJumps = 1000;
  std::vector<PexInstruction> instructions;
  for (int i = 0; i < kJumps; ++i) instructions.push_back(step("jmpf", {identifier("a"), integer(kJumps - i)}));
  const auto source = Decompiler::toSource(scriptWith(makeFunction("Go", {{"a", "bool"}}, {}, instructions)));
  EXPECT_NE(source.find("decompile failed: control flow nests too deeply"), std::string::npos);
}

TEST(PapyrusDecompiler, SelfFeedingTemporaryIsNotInlinedExponentially) {
  // Detects inlining a temporary into itself: each `iadd t, t, t` doubled the expression text, so 40 steps of a tiny
  // .pex asked for terabytes.
  std::vector<PexInstruction> instructions{step("assign", {identifier("::temp0"), integer(1)})};
  for (int i = 0; i < 20; ++i) {
    instructions.push_back(step("iadd", {identifier("::temp0"), identifier("::temp0"), identifier("::temp0")}));
  }
  instructions.push_back(step("assign", {identifier("x"), identifier("::temp0")}));
  instructions.push_back(step("return", {PexValue{}}));
  const auto source = Decompiler::toSource(
      scriptWith(makeFunction("Go", {}, {{"::temp0", "int"}, {"x", "int"}}, instructions)));
  EXPECT_LT(source.size(), 64u * 1024u);
  EXPECT_NE(source.find("x = _temp0"), std::string::npos);
}

TEST(PapyrusDecompiler, SameTypeCastIsEmittedAsPlainAssignmentWithoutAsCast) {
  const auto fn = makeFunction("Go", {{"a", "bool"}}, {{"b", "bool"}},
                           {step("cast", {identifier("b"), identifier("a")}), step("return", {PexValue{}})});
  EXPECT_EQ(Decompiler::toSource(scriptWith(fn)),
            "ScriptName Probe extends ScriptObject\n\n"
            "Function Go(bool a)\n"
            "\tbool b = a\n"
            "\tReturn\n"
            "EndFunction\n");
}

TEST(PapyrusDecompiler, DisassemblyListsObjectFunctionLocalsAndInstructions) {
  const auto fn = makeFunction("Go", {}, {{"i", "int"}},
                           {step("assign", {identifier("i"), integer(1)}), step("return", {PexValue{}})});
  const std::string text = Decompiler::disassemble(scriptWith(fn, "Asm"));
  EXPECT_NE(text.find("; Disassembly of Asm.psc\n"), std::string::npos);
  EXPECT_NE(text.find(".object Asm extends ScriptObject\n"), std::string::npos);
  EXPECT_NE(text.find(".function Go -> None\n"), std::string::npos);
  EXPECT_NE(text.find(".locals int i\n"), std::string::npos);
  EXPECT_NE(text.find("assign"), std::string::npos);
}

TEST(PapyrusDecompiler, NativeFunctionIsEmittedAsHeaderWithNoBodyOrTerminator) {
  PexFunction fn;
  fn.name = "Ping";
  fn.isNative = true;
  EXPECT_EQ(Decompiler::toSource(scriptWith(fn)),
            "ScriptName Probe extends ScriptObject\n\n"
            "Function Ping() Native\n");
}

TEST(PapyrusDecompiler, RemoteEventNameIsRebuiltFromTheSenderPrefix) {
  const auto fn = makeFunction("::remote_Sender_OnSomething", {{"akSender", "Sender"}}, {},
                           {step("return", {PexValue{}})});
  EXPECT_EQ(Decompiler::toSource(scriptWith(fn)),
            "ScriptName Probe extends ScriptObject\n\n"
            "Event Sender.OnSomething(Sender akSender)\n"
            "\tReturn\n"
            "EndEvent\n");
}

TEST(PapyrusDecompiler, RemoteEventWhosePrefixDiffersInCaseRecompilesToTheSameName) {
  DecompileFixture f;
  f.writeWithScriptObject();
  f.write("Sender", "Scriptname Sender\n");
  f.write("Listener",
          "Scriptname Listener\n"
          "Event sender.Kick(Sender akSender)\n"
          "EndEvent\n");
  auto pex = f.compile("Listener");
  ASSERT_TRUE(pex != nullptr);
  const std::string text = Decompiler::toSource(*pex);
  EXPECT_NE(text.find("Event Sender.Kick(Sender akSender)"), std::string::npos);

  DecompileFixture f2;
  f2.writeWithScriptObject();
  f2.write("Sender", "Scriptname Sender\n");
  f2.write("Listener", text);
  auto again = f2.compile("Listener");
  ASSERT_TRUE(again != nullptr);
  const auto lower = [](std::string s) {
    for (auto& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
  };
  const auto& original = pex->objects.at(0).states.at(0).functions.at(0).name;
  const auto& recompiled = again->objects.at(0).states.at(0).functions.at(0).name;
  EXPECT_EQ(lower(recompiled), lower(original));
}

TEST(PapyrusDecompiler, ObjectNameThatIsNotASafeFileNameIsRefused) {
  const auto fn = makeFunction("Go", {}, {}, {step("return", {PexValue{}})});
  for (const auto& name : {"Bad/Name", "Namespace:..:escape", "Namespace:folder/escape",
                           "Namespace:folder\\escape", "Namespace::escape"}) {
    EXPECT_THROW(Decompiler::toSource(scriptWith(fn, name)), std::runtime_error) << name;
  }
}

TEST(PapyrusDecompiler, NamespacedObjectNameIsAcceptedAndEmittedAsScriptName) {
  const auto fn = makeFunction("Go", {}, {}, {step("return", {PexValue{}})});
  const std::string text = Decompiler::toSource(scriptWith(fn, "Namespace:SafeScript"));
  EXPECT_NE(text.find("ScriptName Namespace:SafeScript"), std::string::npos);
}
