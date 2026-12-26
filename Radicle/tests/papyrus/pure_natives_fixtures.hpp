#pragma once

#include "../../src/papyrus/vm/pure_natives.hpp"

#include "fo4/environment/environment.hpp"
#include "fo4/papyrus/runtime.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fo4::pure_natives_fixtures {

using fo4::papyrus::BuiltinNative;
using fo4::papyrus::CallRecord;
using fo4::papyrus::CallState;
using fo4::papyrus::FormData;
using fo4::papyrus::kEngineHandleBit;
using fo4::papyrus::NativeBinding;
using fo4::papyrus::NativeCall;
using fo4::papyrus::NativeRegistration;
using fo4::papyrus::NativeResult;
using fo4::papyrus::NativeTargetKind;
using fo4::papyrus::OwnerId;
using fo4::papyrus::Runtime;
using fo4::papyrus::Status;
using fo4::papyrus::Value;
using fo4::papyrus::ValueType;
using fo4::papyrus::boolValue;
using fo4::papyrus::floatValue;
using fo4::papyrus::integerValue;
using fo4::papyrus::noneValue;
using fo4::papyrus::objectValue;
using fo4::papyrus::stringValue;
using fo4::pex::PexFile;
using fo4::pex::PexFunction;
using fo4::pex::PexInstruction;
using fo4::pex::PexObject;
using fo4::pex::PexState;
using fo4::pex::PexTypedName;
using fo4::pex::PexValue;
using fo4::pex::PexValueType;

inline const NativeRegistration& builtin(const std::vector<BuiltinNative>& natives, const std::string& script,
                                         const std::string& function) {
  for (const BuiltinNative& native : natives) {
    if (native.script == script && native.function == function) return native.registration;
  }
  throw std::runtime_error("no built-in " + script + "." + function);
}

struct Outcome {
  bool ok{false};
  Value value;
  Status status{Status::Ok};
};

inline Outcome callStatic(const std::string& script, const std::string& function, std::vector<Value> args) {
  static const std::vector<BuiltinNative> natives = fo4::papyrus::pureNatives();
  const NativeRegistration& registration = builtin(natives, script, function);
  EXPECT_EQ(registration.kind, NativeTargetKind::Static);
  Outcome outcome;
  outcome.ok = registration.body(noneValue(), args, outcome.value, outcome.status);
  return outcome;
}

inline NativeRegistration constantNative(std::int32_t answer) {
  NativeRegistration registration;
  registration.body = [answer](const Value&, const std::vector<Value>&, Value& out, Status&) {
    out = integerValue(answer);
    return true;
  };
  return registration;
}

inline std::uint8_t opcodeOf(const std::string& mnemonic) {
  const std::size_t count = sizeof(PexFile::kOpCodes) / sizeof(PexFile::kOpCodes[0]);
  for (std::size_t i = 0; i < count; ++i) {
    if (mnemonic == PexFile::kOpCodes[i].name) return static_cast<std::uint8_t>(i);
  }
  return 0xFF;
}

inline PexValue operand(PexValueType type, std::string text) {
  PexValue value;
  value.type = type;
  value.str = std::move(text);
  return value;
}

inline PexValue real(float number) {
  PexValue value;
  value.type = PexValueType::Float;
  value.float_ = number;
  return value;
}

inline PexInstruction ins(std::string mnemonic, std::vector<PexValue> args) {
  PexInstruction instruction;
  instruction.opCode = opcodeOf(mnemonic);
  instruction.mnemonic = std::move(mnemonic);
  instruction.fixedArgCount = static_cast<int>(args.size());
  instruction.hasVarArgs = false;
  instruction.args = std::move(args);
  return instruction;
}

inline PexObject script(std::string name, std::string parent, std::vector<PexFunction> functions = {}) {
  PexObject object;
  object.name = std::move(name);
  object.parentClassName = std::move(parent);
  PexState entry;
  entry.functions = std::move(functions);
  object.states.push_back(std::move(entry));
  return object;
}

inline PexFunction method(std::string name, std::string returnType, std::vector<PexTypedName> params,
                          std::vector<PexTypedName> locals, std::vector<PexInstruction> body) {
  PexFunction function;
  function.name = std::move(name);
  function.returnType = std::move(returnType);
  function.params = std::move(params);
  function.locals = std::move(locals);
  function.instructions = std::move(body);
  return function;
}

inline Value runProbe(Runtime& runtime, const std::string& function, std::vector<Value> args = {}) {
  static int owners = 0;
  owners += 1;
  const auto attached =
      runtime.attachWithProperties("Probe", OwnerId::forForm(std::to_string(0x900 + owners) + ":Probe.esp"), {});
  EXPECT_TRUE(attached.instance.has_value());
  if (!attached.instance.has_value()) return noneValue();
  EXPECT_EQ(runtime.initialize(*attached.instance), Status::Ok);
  Status status = Status::HostError;
  const std::uint64_t ticket = runtime.submitCall(*attached.instance, function, std::move(args), status);
  EXPECT_EQ(status, Status::Ok);
  runtime.runStep(512);
  CallRecord record;
  EXPECT_TRUE(runtime.takeResult(ticket, true, record));
  EXPECT_EQ(record.state, CallState::Done) << record.detail;
  return record.value;
}

using Sub = std::pair<std::string, std::vector<std::byte>>;
struct Rec {
  std::string signature;
  std::uint32_t id;
  std::vector<Sub> subs;
};

inline std::vector<std::byte> words(std::initializer_list<std::uint32_t> values) {
  fo4::test::ByteWriter b;
  for (const std::uint32_t value : values) b.u32(value);
  return b.bytes;
}

inline std::vector<std::byte> singleFloat(float value) {
  fo4::test::ByteWriter b;
  b.f32(value);
  return b.bytes;
}

inline std::vector<std::byte> valueAndWeight(std::int32_t value, float weight, std::size_t trailing) {
  fo4::test::ByteWriter b;
  b.i32(value);
  b.f32(weight);
  for (std::size_t i = 0; i < trailing; ++i) b.u8(0);
  return b.bytes;
}

inline std::vector<std::byte> flagsAndWeight(float weight) {
  fo4::test::ByteWriter b;
  b.u8(0);
  b.f32(weight);
  return b.bytes;
}

class PureFormNatives : public testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() /
            ("radicle_pure_natives_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
    write("Base.esm", {{"KYWD", 0x810, {}},
                       {"KYWD", 0x811, {}},
                       {"LCTN", 0x801, {{"KSIZ", words({1})}, {"KWDA", words({0x810})}}},
                       {"LCTN", 0x802, {{"PNAM", words({0x801})}}},
                       {"LCTN", 0x803, {{"PNAM", words({0x802})}}},
                       {"QUST", 0x820, {}},
                       {"FLST",
                        0x830,
                        {{"LNAM", words({0x810})},
                         {"LNAM", words({0})},
                         {"LNAM", words({0x811})},
                         {"LNAM", words({0x820})}}},
                       {"FLST", 0x831, {{"LNAM", words({0x811})}}},
                       {"GLOB", 0x840, {{"FLTV", singleFloat(2.5F)}}},
                       {"GLOB", 0x841, {}},
                       {"GLOB", 0x842, {{"FLTV", singleFloat(10.0F)}}},
                       {"MISC", 0x850, {{"DATA", valueAndWeight(75, 1.5F, 0)}}},
                       {"MISC", 0x851, {{"DATA", singleFloat(0.0F)}}},
                       {"MISC", 0x852, {}},
                       {"ARMO", 0x853, {{"DATA", valueAndWeight(-120, 3.25F, 4)}}},
                       {"CONT", 0x854, {{"DATA", flagsAndWeight(7.25F)}}}});
    write("Extra.esl", {{"KYWD", 0x801, {}}});
    write("Second.esp", {{"KYWD", 0x802, {}}});
    const std::filesystem::path paths[] = {root_ / "Base.esm", root_ / "Extra.esl", root_ / "Second.esp"};
    env_ = std::make_unique<fo4::env::Environment>(fo4::env::Environment::load(paths));
  }

  void TearDown() override {
    env_.reset();
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }

  void write(const std::string& name, const std::vector<Rec>& records) {
    fo4::test::ByteWriter out;
    const auto header = fo4::test::begin_record(out, "TES4", 1, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1);
    hedr.u32(static_cast<std::uint32_t>(records.size()));
    hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, header);
    std::size_t at = 0;
    while (at < records.size()) {
      const auto group = fo4::test::begin_group(out, records[at].signature, 0);
      const std::string signature = records[at].signature;
      for (; at < records.size() && records[at].signature == signature; ++at) {
        const auto record = fo4::test::begin_record(out, signature, 0, records[at].id, 131);
        for (const auto& [tag, bytes] : records[at].subs) fo4::test::write_subrecord(out, tag, bytes);
        fo4::test::end_record(out, record);
      }
      fo4::test::end_group(out, group);
    }
    std::ofstream file(root_ / name, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
  }

  static fo4::FormKey key(const char* plugin, std::uint32_t id) {
    return fo4::FormKey{fo4::PluginKey::from_filename(plugin), fo4::LocalFormId{id}};
  }

  std::uint64_t handle(const fo4::FormKey& form) {
    for (const auto& [known, value] : handles_) {
      if (value == form) return known;
    }
    const std::uint64_t made = kEngineHandleBit | (handles_.size() + 1);
    handles_.emplace(made, form);
    return made;
  }

  Value object(const char* plugin, std::uint32_t id, const char* type) {
    return objectValue(handle(key(plugin, id)), type, "");
  }

  FormData makeFormData() {
    FormData made;
    made.environment = env_.get();
    made.keyOf = [this](const fo4::papyrus::ObjectRef& ref) -> std::optional<fo4::FormKey> {
      const auto found = handles_.find(ref.handle);
      if (found == handles_.end()) return std::nullopt;
      return found->second;
    };
    made.handleFor = [this](const fo4::FormKey& form) -> std::optional<std::uint64_t> { return handle(form); };
    return made;
  }

  Outcome invoke(const std::string& scriptName, const std::string& function, const Value& self,
                 std::vector<Value> args = {}) {
    if (natives_.empty()) {
      formData_ = makeFormData();
      natives_ = fo4::papyrus::formNatives(formData_);
    }
    const NativeRegistration& registration = builtin(natives_, scriptName, function);
    EXPECT_EQ(registration.kind, scriptName == "Game" ? NativeTargetKind::Static : NativeTargetKind::EngineObject);
    NativeResult result;
    Outcome outcome;
    outcome.ok = registration.invoke(NativeCall{self, scriptName, function, args, true}, result);
    outcome.value = result.value;
    outcome.status = result.status;
    return outcome;
  }

  std::filesystem::path root_;
  std::unique_ptr<fo4::env::Environment> env_;
  std::map<std::uint64_t, fo4::FormKey> handles_;
  FormData formData_;
  std::vector<BuiltinNative> natives_;
};

}  // namespace fo4::pure_natives_fixtures
