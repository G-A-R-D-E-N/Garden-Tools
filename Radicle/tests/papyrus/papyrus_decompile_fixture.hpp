#pragma once

#include <gtest/gtest.h>

#include "fo4/io/atomic_write.hpp"
#include "fo4/papyrus/code_generator.hpp"
#include "fo4/pex/pex.hpp"
#include <fo4/papyrus/ast.hpp>
#include <fo4/papyrus/parser.hpp>
#include "papyrus_test_support.hpp"
#include "papyrus_test_helpers.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace fo4::papyrus_decompile_test {

using fo4::papyrus::CodeGenerator;
using fo4::papyrus::CodeGenOptions;
using fo4::papyrus::Decompiler;
using fo4::papyrus::Diagnostic;
using fo4::papyrus::Parser;
using fo4::papyrus::Resolver;
using fo4::papyrus::Script;
using fo4::papyrus::ScriptIndex;
using fo4::papyrus::Severity;
using fo4::papyrus::TypeChecker;
using fo4::papyrus::declarationCheck;
using fo4::papyrus::test::firstDifference;
using fo4::papyrus_test_helpers::identifier;
using fo4::papyrus_test_helpers::integer;
using fo4::pex::PexDebugFunction;
using fo4::pex::PexFile;
using fo4::pex::PexFunction;
using fo4::pex::PexInstruction;
using fo4::pex::PexObject;
using fo4::pex::PexState;
using fo4::pex::PexStruct;
using fo4::pex::PexStructMember;
using fo4::pex::PexStructOrder;
using fo4::pex::PexTypedName;
using fo4::pex::PexValue;
using fo4::pex::PexValueType;

inline PexInstruction step(std::string mnemonic, std::vector<PexValue> args, int fixedArgCount = 0) {
  PexInstruction instruction;
  instruction.mnemonic = std::move(mnemonic);
  instruction.args = std::move(args);
  instruction.fixedArgCount = fixedArgCount;
  return instruction;
}

inline PexFunction makeFunction(std::string name, std::vector<PexTypedName> params,
                                std::vector<PexTypedName> locals,
                                std::vector<PexInstruction> instructions) {
  PexFunction result;
  result.name = std::move(name);
  result.params = std::move(params);
  result.locals = std::move(locals);
  result.instructions = std::move(instructions);
  return result;
}

inline PexFile scriptWith(PexFunction fn, std::string objectName = "Probe") {
  PexObject object;
  object.name = objectName;
  object.parentClassName = "ScriptObject";
  PexState state;
  state.functions.push_back(std::move(fn));
  object.states.push_back(std::move(state));
  PexFile file;
  file.sourceFileName = objectName + ".psc";
  file.userName = "test";
  file.computerName = "native";
  file.objects.push_back(std::move(object));
  return file;
}

inline void writePex(const std::filesystem::path& path, const std::string& name) {
  auto pex = scriptWith(makeFunction("Run", {}, {}, {}), name);
  pex.majorVersion = 3;
  pex.minorVersion = 9;
  pex.gameId = 2;
  pex.rebuildStringTable();
  const auto bytes = pex.toBytes();
  std::ofstream file(path, std::ios::binary);
  file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

inline std::string uniqueRoot() {
  return (std::filesystem::temp_directory_path() / "fo4re-decompile-" /
          std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))
      .string();
}

struct DecompileFixture {
  std::string root = uniqueRoot();
  ScriptIndex index;

  ~DecompileFixture() {
    std::error_code error;
    std::filesystem::remove_all(root, error);
  }

  void write(std::string_view scriptName, std::string_view source) {
    std::string relative(scriptName);
    std::replace(relative.begin(), relative.end(), ':', '/');
    const auto path = std::filesystem::path(root) / (relative + ".psc");
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path);
    out << source;
  }

  void writeWithScriptObject() { write("ScriptObject", "Scriptname ScriptObject Native Hidden\n"); }

  std::unique_ptr<PexFile> compile(std::string_view scriptName) {
    index.addRoot(root);
    const Script* script = index.resolve(scriptName);
    if (script == nullptr) throw std::runtime_error("script not resolved: " + std::string(scriptName));
    if (script->hasErrors()) return nullptr;

    for (const auto& d : declarationCheck(*script)) {
      if (d.severity == Severity::Error) return nullptr;
    }

    const auto resolution = Resolver(index).resolve(script);
    TypeChecker checker(index);
    const auto checked = checker.check(resolution);
    for (const auto& d : checked) {
      if (d.severity == Severity::Error) return nullptr;
    }

    CodeGenOptions options;
    options.sourceFileName = std::string(scriptName) + ".psc";
    options.userName = "test";
    options.computerName = "native";
    options.emitDebugInfo = true;
    options.emitDebugOnlyCode = true;
    options.emitBetaOnlyCode = true;

    CodeGenerator generator(index);
    std::vector<Diagnostic> diagnostics;
    auto* pex = generator.generate(*script, resolution, options, diagnostics);
    if (!pex) return nullptr;
    return std::unique_ptr<PexFile>(pex);
  }

  void roundTrip(std::string_view scriptName) {
    auto original = compile(scriptName);
    ASSERT_TRUE(original != nullptr);
    ASSERT_TRUE(original->objects.size() == 1);

    const std::string text = Decompiler::toSource(*original);
    SCOPED_TRACE("decompiled source:\n" + text);

    std::string relative(scriptName);
    std::replace(relative.begin(), relative.end(), ':', '/');
    const std::string name = relative.substr(relative.find_last_of('/') + 1);

    const auto reparsed = Parser::parse(text, name + ".psc");
    ASSERT_FALSE(reparsed.hasErrors());

    DecompileFixture f2;
    std::error_code error;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root, error)) {
      if (error || !entry.is_regular_file()) continue;
      const auto target = std::filesystem::path(f2.root) / std::filesystem::relative(entry.path(), root);
      std::filesystem::create_directories(target.parent_path(), error);
      std::filesystem::copy_file(entry.path(), target,
                                 std::filesystem::copy_options::overwrite_existing, error);
    }
    f2.write(scriptName, text);
    auto second = f2.compile(scriptName);
    ASSERT_TRUE(second != nullptr);
    ASSERT_TRUE(second->objects.size() == 1);

    const std::string difference = firstDifference(original->objects[0], second->objects[0]);
    EXPECT_TRUE(difference.empty()) << difference;
  }
};

} // namespace fo4::papyrus_decompile_test
