#pragma once

#include <gtest/gtest.h>

#include <fo4/papyrus/runtime.hpp>
#include <fo4/pex/pex.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fo4::papyrus_test_helpers {

class RuntimeTest : public ::testing::Test {
 protected:
  void addScript(fo4::pex::PexObject object) { scripts_.push_back(std::move(object)); }

  void buildRuntime() {
    std::vector<const fo4::pex::PexObject*> pointers;
    for (const fo4::pex::PexObject& object : scripts_) pointers.push_back(&object);
    runtime_ = std::make_unique<fo4::papyrus::Runtime>(std::move(pointers));
  }

  fo4::papyrus::Runtime& runtime() { return *runtime_; }

  std::vector<fo4::pex::PexObject> scripts_;
  std::unique_ptr<fo4::papyrus::Runtime> runtime_;
};

inline std::uint8_t opcodeOf(const std::string& mnemonic) {
  const std::size_t count = sizeof(fo4::pex::PexFile::kOpCodes) / sizeof(fo4::pex::PexFile::kOpCodes[0]);
  for (std::size_t i = 0; i < count; ++i) {
    if (mnemonic == fo4::pex::PexFile::kOpCodes[i].name) return static_cast<std::uint8_t>(i);
  }
  return 0xFF;
}

inline fo4::pex::PexInstruction ins(std::string mnemonic, std::vector<fo4::pex::PexValue> args) {
  fo4::pex::PexInstruction instruction;
  instruction.opCode = opcodeOf(mnemonic);
  instruction.mnemonic = std::move(mnemonic);
  instruction.fixedArgCount = static_cast<int>(args.size());
  instruction.hasVarArgs = false;
  instruction.args = std::move(args);
  return instruction;
}

inline fo4::pex::PexValue id(std::string name) {
  fo4::pex::PexValue value;
  value.type = fo4::pex::PexValueType::Identifier;
  value.str = std::move(name);
  return value;
}

inline fo4::pex::PexValue identifier(std::string name) { return id(std::move(name)); }

inline fo4::pex::PexValue number(std::int32_t amount) {
  fo4::pex::PexValue value;
  value.type = fo4::pex::PexValueType::Integer;
  value.int_ = amount;
  return value;
}

inline fo4::pex::PexValue integer(std::int32_t amount) { return number(amount); }

inline fo4::pex::PexValue literal(std::string text) {
  fo4::pex::PexValue value;
  value.type = fo4::pex::PexValueType::String;
  value.str = std::move(text);
  return value;
}

inline fo4::pex::PexState state(std::string name, std::vector<fo4::pex::PexFunction> functions) {
  fo4::pex::PexState entry;
  entry.name = std::move(name);
  entry.functions = std::move(functions);
  return entry;
}

inline fo4::pex::PexFunction method(std::string name, std::string returnType,
                                    std::vector<fo4::pex::PexTypedName> params,
                                    std::vector<fo4::pex::PexInstruction> body) {
  fo4::pex::PexFunction function;
  function.name = std::move(name);
  function.returnType = std::move(returnType);
  function.params = std::move(params);
  function.instructions = std::move(body);
  return function;
}

inline fo4::pex::PexObject script(std::string name, std::vector<fo4::pex::PexState> states) {
  fo4::pex::PexObject object;
  object.name = std::move(name);
  object.autoStateName = "";
  object.states = std::move(states);
  return object;
}

inline fo4::pex::PexFunction computedWhileFunction() {
  return method("Loop", "None", {},
                {ins("assign", {id("::temp1"), number(0)}),
                 ins("cmp_lt", {id("::temp2"), id("::temp1"), number(10)}),
                 ins("jmpf", {id("::temp2"), number(4)}),
                 ins("callmethod", {id("Work"), id("self"), id("::nonevar")}),
                 ins("iadd", {id("::temp1"), id("::temp1"), number(1)}),
                 ins("jmp", {number(-4)}), ins("return", {fo4::pex::PexValue{}})});
}

inline std::vector<std::uint8_t> readBytes(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) throw std::runtime_error("cannot open " + path.string());
  return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(input),
                                   std::istreambuf_iterator<char>());
}

} // namespace fo4::papyrus_test_helpers
