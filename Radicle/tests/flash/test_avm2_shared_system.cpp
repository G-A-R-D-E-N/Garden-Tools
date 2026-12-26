#include <gtest/gtest.h>
#include <fo4/avm2/value.hpp>
#include <fo4/avm2/events.hpp>
#include <fo4/avm2/display.hpp>
#include <fo4/avm2/runtime.hpp>
#include <fo4/avm2/swf_runtime.hpp>
#include "avm2_test_support.hpp"
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test_avm2_shared {
namespace {

namespace abc = fo4::abc;

using fo4::avm2::ExecutionResult;
using fo4::avm2::HostCallbacks;
using fo4::avm2::Interpreter;
using fo4::avm2::Runtime;

struct StorageHarness {
  std::map<std::string, std::vector<std::uint8_t>> storage;
  Runtime runtime;
  Interpreter interpreter{runtime};

  StorageHarness() {
    HostCallbacks callbacks;
    callbacks.read_storage = [this](std::string_view name)
        -> std::optional<std::vector<std::uint8_t>> {
      const auto found = storage.find(std::string{name});
      if (found == storage.end()) return std::nullopt;
      return found->second;
    };
    callbacks.write_storage = [this](std::string_view name, std::vector<std::uint8_t> bytes) {
      storage[std::string{name}] = std::move(bytes);
      return true;
    };
    runtime.host().set_callbacks(std::move(callbacks));
  }

  ExecutionResult run(avm2_test::ScriptBuilder& script, avm2_test::CodeBuilder& code,
                      std::uint32_t local_count) {
    const std::uint32_t method = script.method("init", code.bytes(), local_count);
    abc::AbcFile file = script.finish(method);
    runtime.add_file(file);
    if (!runtime.link().ok()) {
      ExecutionResult failure;
      failure.message = "runtime did not link";
      return failure;
    }
    return interpreter.run_script(0);
  }
};

TEST(Avm2Shared, FlushWritesAnAmf3BodyAndGetLocalReadsItBack) {
  StorageHarness writer;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t shared_class = script.multiname("SharedObject", "flash.net");
  const std::uint32_t get_local = script.multiname("getLocal");
  const std::uint32_t data_name = script.multiname("data");
  const std::uint32_t count_name = script.multiname("count");
  const std::uint32_t flush_name = script.multiname("flush");
  code.getlex(shared_class);
  code.pushstring(script.string_of("save"));
  code.callproperty(get_local, 1);
  code.setlocal(1);
  code.getlocal(1);
  code.getproperty(data_name);
  code.pushbyte(5);
  code.setproperty(count_name);
  code.getlocal(1);
  code.callproperty(flush_name, 0);
  code.pop();
  code.returnvoid();
  const ExecutionResult write_result = writer.run(script, code, 2);
  ASSERT_TRUE(write_result.ok()) << write_result.message;
  ASSERT_EQ(writer.storage.count("save"), 1u);
  EXPECT_GT(writer.storage["save"].size(), 0u);
  EXPECT_EQ(writer.runtime.host().stats().storage_writes, 1u);

  fo4::avm2::Value decoded;
  ASSERT_TRUE(fo4::avm2::decode_amf3(writer.storage["save"], decoded));
  ASSERT_TRUE(decoded.is_object());
  fo4::avm2::Multiname count;
  count.name = "count";
  count.namespaces.push_back(fo4::avm2::Namespace{});
  fo4::avm2::Value value;
  ASSERT_TRUE(decoded.as_object()->read_value(count, value));
  ASSERT_TRUE(value.is_number_like());
  EXPECT_DOUBLE_EQ(value.as_number(), 5.0);

  StorageHarness reader;
  reader.storage = writer.storage;
  avm2_test::ScriptBuilder read_script;
  avm2_test::CodeBuilder read_code;
  const std::uint32_t reader_shared = read_script.multiname("SharedObject", "flash.net");
  const std::uint32_t reader_get_local = read_script.multiname("getLocal");
  const std::uint32_t reader_data = read_script.multiname("data");
  const std::uint32_t reader_count = read_script.multiname("count");
  read_code.getlex(reader_shared);
  read_code.pushstring(read_script.string_of("save"));
  read_code.callproperty(reader_get_local, 1);
  read_code.getproperty(reader_data);
  read_code.getproperty(reader_count);
  read_code.returnvalue();
  const ExecutionResult read_result = reader.run(read_script, read_code, 1);
  ASSERT_TRUE(read_result.ok()) << read_result.message;
  ASSERT_TRUE(read_result.value.is_number_like());
  EXPECT_DOUBLE_EQ(read_result.value.as_number(), 5.0);
  EXPECT_EQ(reader.runtime.host().stats().storage_reads, 1u);
}

TEST(Avm2Shared, RejectsAnUnsafeStorageName) {
  StorageHarness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t shared_class = script.multiname("SharedObject", "flash.net");
  const std::uint32_t get_local = script.multiname("getLocal");
  code.getlex(shared_class);
  code.pushstring(script.string_of("bad/name"));
  code.callproperty(get_local, 1);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 1);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_TRUE(result.value.is_null());
  EXPECT_EQ(harness.runtime.host().stats().storage_reads, 0u);
}

TEST(Avm2Shared, U29RoundTrip) {
  constexpr std::int32_t test_values[] = {127,     128,        16383,      16384,
                                          2097151, 2097152,    0x0FFFFFFF, -268435456,
                                          -1};
  for (const std::int32_t test_value : test_values) {
    const fo4::avm2::Value original = fo4::avm2::Value::int32(test_value);
    const auto encoded = fo4::avm2::encode_amf3(original);
    fo4::avm2::Value decoded;
    ASSERT_TRUE(fo4::avm2::decode_amf3(encoded, decoded)) << "Failed to decode " << test_value;
    ASSERT_TRUE(decoded.is_int32()) << "Decoded value is not int32 for " << test_value;
    EXPECT_EQ(decoded.as_int32(), test_value) << "Round-trip failed for value " << test_value;
  }
}

TEST(Avm2Shared, DecodesHandBuiltU29Forms) {
  struct Case {
    std::vector<std::uint8_t> bytes;
    std::int32_t expected;
  };
  const Case cases[] = {
      {{0x04, 0x81, 0x00}, 128},
      {{0x04, 0x81, 0x80, 0x00}, 16384},
      {{0x04, 0x80, 0x80, 0xBF, 0xFF}, 16383},
  };
  for (const Case& test_case : cases) {
    fo4::avm2::Value decoded;
    ASSERT_TRUE(fo4::avm2::decode_amf3(test_case.bytes, decoded)) << test_case.expected;
    ASSERT_TRUE(decoded.is_int32()) << test_case.expected;
    EXPECT_EQ(decoded.as_int32(), test_case.expected);
  }
}

}  // namespace
} // namespace test_avm2_shared

namespace test_avm2_system_classes {
namespace {

namespace abc = fo4::abc;

using fo4::avm2::ExecutionResult;
using fo4::avm2::InterpreterStatus;
using fo4::avm2::Interpreter;
using fo4::avm2::Runtime;

ExecutionResult run_program(Runtime& runtime, avm2_test::ScriptBuilder& script,
                            avm2_test::CodeBuilder& code, std::uint32_t local_count) {
  const std::uint32_t method = script.method("init", code.bytes(), local_count);
  abc::AbcFile file = script.finish(method);
  if (!runtime.add_file(file).ok() || !runtime.link().ok()) {
    ExecutionResult failure;
    failure.status = InterpreterStatus::TypeError;
    failure.message = "runtime did not link";
    return failure;
  }
  Interpreter interpreter(runtime);
  return interpreter.run_script(0);
}

ExecutionResult read_static(Runtime& runtime, const char* klass, const char* package,
                            const char* name) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.getlex(script.multiname(klass, package));
  code.getproperty(script.multiname(name));
  code.returnvalue();
  return run_program(runtime, script, code, 1);
}

TEST(Avm2SystemClasses, TextFieldAutoSizeConstantsAreTheFlashStrings) {
  const char* names[] = {"NONE", "LEFT", "RIGHT", "CENTER"};
  const char* values[] = {"none", "left", "right", "center"};
  for (std::size_t index = 0; index < 4; ++index) {
    Runtime runtime;
    const ExecutionResult result = read_static(runtime, "TextFieldAutoSize", "flash.text",
                                               names[index]);
    ASSERT_TRUE(result.ok()) << result.message;
    ASSERT_TRUE(result.value.is_string());
    EXPECT_EQ(result.value.as_string(), values[index]);
  }
}

TEST(Avm2SystemClasses, CapabilitiesReportsAFixedWindowsStandalonePlayer) {
  Runtime runtime;
  const ExecutionResult language = read_static(runtime, "Capabilities", "flash.system", "language");
  ASSERT_TRUE(language.ok()) << language.message;
  EXPECT_EQ(language.value.as_string(), "en");
  Runtime os_runtime;
  const ExecutionResult os = read_static(os_runtime, "Capabilities", "flash.system", "os");
  ASSERT_TRUE(os.ok()) << os.message;
  EXPECT_EQ(os.value.as_string(), "Windows");
  Runtime player_runtime;
  const ExecutionResult player_type =
      read_static(player_runtime, "Capabilities", "flash.system", "playerType");
  ASSERT_TRUE(player_type.ok()) << player_type.message;
  EXPECT_EQ(player_type.value.as_string(), "StandAlone");
}

TEST(Avm2SystemClasses, SecuritySandboxTypeIsTheApplicationSandbox) {
  Runtime runtime;
  const ExecutionResult sandbox =
      read_static(runtime, "Security", "flash.system", "sandboxType");
  ASSERT_TRUE(sandbox.ok()) << sandbox.message;
  EXPECT_EQ(sandbox.value.as_string(), "application");
  Runtime remote_runtime;
  const ExecutionResult remote = read_static(remote_runtime, "Security", "flash.system", "REMOTE");
  ASSERT_TRUE(remote.ok()) << remote.message;
  EXPECT_EQ(remote.value.as_string(), "remote");
}

TEST(Avm2SystemClasses, BitmapFilterQualityConstantsAreOneTwoThree) {
  const char* names[] = {"LOW", "MEDIUM", "HIGH"};
  const double values[] = {1.0, 2.0, 3.0};
  for (std::size_t index = 0; index < 3; ++index) {
    Runtime runtime;
    const ExecutionResult result =
        read_static(runtime, "BitmapFilterQuality", "flash.filters", names[index]);
    ASSERT_TRUE(result.ok()) << result.message;
    ASSERT_TRUE(result.value.is_number_like());
    EXPECT_EQ(result.value.as_number(), values[index]);
  }
}

TEST(Avm2SystemClasses, FontEnumerateFontsReturnsAnEmptyArray) {
  Runtime runtime;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.getlex(script.multiname("Font", "flash.text"));
  code.callproperty(script.multiname("enumerateFonts"), 0);
  code.getproperty(script.multiname("length"));
  code.returnvalue();
  const ExecutionResult result = run_program(runtime, script, code, 1);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_EQ(result.value.as_number(), 0.0);
}

TEST(Avm2SystemClasses, FontRegisterFontAndSecurityAllowDomainAreNoOps) {
  Runtime runtime;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.getlex(script.multiname("Font", "flash.text"));
  code.pushstring(script.string_of("font.ttf"));
  code.callproperty(script.multiname("registerFont"), 1);
  code.pop();
  code.getlex(script.multiname("Security", "flash.system"));
  code.pushstring(script.string_of("*"));
  code.callproperty(script.multiname("allowDomain"), 1);
  code.returnvalue();
  const ExecutionResult result = run_program(runtime, script, code, 1);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_TRUE(result.value.is_undefined());
}

TEST(Avm2SystemClasses, TextFieldAutoSizeAcceptsTheConstantAndReadsItBack) {
  Runtime runtime;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t auto_size = script.multiname("autoSize");
  code.getlex(script.multiname("TextField", "flash.text"));
  code.construct(0);
  code.setlocal(1);
  code.getlocal(1);
  code.getlex(script.multiname("TextFieldAutoSize", "flash.text"));
  code.getproperty(script.multiname("LEFT"));
  code.setproperty(auto_size);
  code.getlocal(1);
  code.getproperty(auto_size);
  code.returnvalue();
  const ExecutionResult result = run_program(runtime, script, code, 2);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "left");
}

TEST(Avm2SystemClasses, TextFieldAutoSizeReadsNoneForAnOutOfRangeNumber) {
  Runtime runtime;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t auto_size = script.multiname("autoSize");
  code.getlex(script.multiname("TextField", "flash.text"));
  code.construct(0);
  code.setlocal(1);
  code.getlocal(1);
  code.pushbyte(7);
  code.setproperty(auto_size);
  code.getlocal(1);
  code.getproperty(auto_size);
  code.returnvalue();
  const ExecutionResult result = run_program(runtime, script, code, 2);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "none");
}

TEST(Avm2SystemClasses, EventDispatcherImplementsTheIEventDispatcherInterface) {
  Runtime runtime;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushnull();
  code.returnvalue();
  const ExecutionResult result = run_program(runtime, script, code, 1);
  ASSERT_TRUE(result.ok()) << result.message;
  const fo4::avm2::Class* interface_class = runtime.find_class("flash.events::IEventDispatcher");
  const fo4::avm2::Class* dispatcher = runtime.find_class("flash.events::EventDispatcher");
  ASSERT_NE(interface_class, nullptr);
  ASSERT_NE(dispatcher, nullptr);
  EXPECT_TRUE(interface_class->is_interface);
  EXPECT_TRUE(dispatcher->implements_interface(interface_class));
}

}  // namespace
} // namespace test_avm2_system_classes

namespace test_avm2_domain_memory {
namespace {

namespace abc = fo4::abc;

using fo4::avm2::ByteArrayObject;
using fo4::avm2::ExecutionResult;
using fo4::avm2::Interpreter;
using fo4::avm2::InterpreterStatus;
using fo4::avm2::Runtime;
using fo4::avm2::to_number;

constexpr std::uint8_t kLi8 = 0x35;
constexpr std::uint8_t kLi16 = 0x36;
constexpr std::uint8_t kLi32 = 0x37;
constexpr std::uint8_t kLf32 = 0x38;
constexpr std::uint8_t kLf64 = 0x39;
constexpr std::uint8_t kSi8 = 0x3A;
constexpr std::uint8_t kSi16 = 0x3B;
constexpr std::uint8_t kSi32 = 0x3C;
constexpr std::uint8_t kSf32 = 0x3D;
constexpr std::uint8_t kSf64 = 0x3E;

using MemoryPtr = std::shared_ptr<ByteArrayObject>;

MemoryPtr make_memory(std::size_t size) {
  MemoryPtr memory = std::make_shared<ByteArrayObject>(nullptr);
  memory->resize(size);
  return memory;
}

ExecutionResult run_with_memory(avm2_test::ScriptBuilder& script, avm2_test::CodeBuilder& code,
                                MemoryPtr memory) {
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = script.finish(method);
  Runtime runtime;
  EXPECT_TRUE(runtime.add_file(file).ok());
  EXPECT_TRUE(runtime.link().ok());
  runtime.current_domain()->set_domain_memory(std::move(memory));
  Interpreter interpreter(runtime);
  return interpreter.run_script(0);
}

ExecutionResult run_load(std::uint8_t opcode, std::int32_t address, const MemoryPtr& memory) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushint(script.add_int(address));
  code.op(opcode);
  code.returnvalue();
  return run_with_memory(script, code, memory);
}

ExecutionResult run_store_int(std::uint8_t opcode, std::int32_t value, std::int32_t address,
                              const MemoryPtr& memory) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushint(script.add_int(value));
  code.pushint(script.add_int(address));
  code.op(opcode);
  code.returnvoid();
  return run_with_memory(script, code, memory);
}

ExecutionResult run_store_number(std::uint8_t opcode, double value, std::int32_t address,
                                 const MemoryPtr& memory) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushdouble(script.add_double(value));
  code.pushint(script.add_int(address));
  code.op(opcode);
  code.returnvoid();
  return run_with_memory(script, code, memory);
}

TEST(Avm2DomainMemory, SiThirtyTwoThenLiThirtyTwoRoundTripsANegativeInt) {
  const MemoryPtr memory = make_memory(8);
  const ExecutionResult stored = run_store_int(kSi32, -2, 4, memory);
  ASSERT_TRUE(stored.ok()) << stored.message;
  EXPECT_EQ(memory->byte_at(4), 0xFE);
  EXPECT_EQ(memory->byte_at(5), 0xFF);
  EXPECT_EQ(memory->byte_at(6), 0xFF);
  EXPECT_EQ(memory->byte_at(7), 0xFF);
  const ExecutionResult loaded = run_load(kLi32, 4, memory);
  ASSERT_TRUE(loaded.ok()) << loaded.message;
  EXPECT_EQ(loaded.value.as_int32(), -2);
}

TEST(Avm2DomainMemory, StoresAreLittleEndianSoLiEightReadsTheBytesInOrder) {
  const MemoryPtr memory = make_memory(8);
  const ExecutionResult stored = run_store_int(kSi32, 0x01020304, 0, memory);
  ASSERT_TRUE(stored.ok()) << stored.message;
  EXPECT_EQ(memory->byte_at(0), 0x04);
  EXPECT_EQ(memory->byte_at(1), 0x03);
  EXPECT_EQ(memory->byte_at(2), 0x02);
  EXPECT_EQ(memory->byte_at(3), 0x01);
  const std::int32_t expected[] = {4, 3, 2, 1};
  for (std::int32_t address = 0; address < 4; ++address) {
    const ExecutionResult loaded = run_load(kLi8, address, memory);
    ASSERT_TRUE(loaded.ok()) << loaded.message;
    EXPECT_EQ(loaded.value.as_int32(), expected[address]);
  }
  const ExecutionResult low_half = run_load(kLi16, 0, memory);
  ASSERT_TRUE(low_half.ok()) << low_half.message;
  EXPECT_EQ(low_half.value.as_int32(), 0x0304);
  const ExecutionResult high_half = run_load(kLi16, 2, memory);
  ASSERT_TRUE(high_half.ok()) << high_half.message;
  EXPECT_EQ(high_half.value.as_int32(), 0x0102);
}

TEST(Avm2DomainMemory, SiEightAndSiSixteenStoreOnlyTheLowBytesAndLiZeroExtends) {
  const MemoryPtr memory = make_memory(8);
  ASSERT_TRUE(run_store_int(kSi8, 0x1FF, 2, memory).ok());
  EXPECT_EQ(memory->byte_at(2), 0xFF);
  EXPECT_EQ(memory->byte_at(3), 0x00);
  const ExecutionResult byte = run_load(kLi8, 2, memory);
  ASSERT_TRUE(byte.ok()) << byte.message;
  EXPECT_EQ(byte.value.as_int32(), 255);

  ASSERT_TRUE(run_store_int(kSi16, 0x12345, 0, memory).ok());
  EXPECT_EQ(memory->byte_at(0), 0x45);
  EXPECT_EQ(memory->byte_at(1), 0x23);
  const ExecutionResult half = run_load(kLi16, 0, memory);
  ASSERT_TRUE(half.ok()) << half.message;
  EXPECT_EQ(half.value.as_int32(), 9029);

  ASSERT_TRUE(run_store_int(kSi16, -1, 4, memory).ok());
  const ExecutionResult all_ones = run_load(kLi16, 4, memory);
  ASSERT_TRUE(all_ones.ok()) << all_ones.message;
  EXPECT_EQ(all_ones.value.as_int32(), 65535);
}

TEST(Avm2DomainMemory, SfThirtyTwoNarrowsToFloatAndLfThirtyTwoWidensItBack) {
  const MemoryPtr memory = make_memory(8);
  ASSERT_TRUE(run_store_number(kSf32, 0.1, 0, memory).ok());
  EXPECT_EQ(memory->byte_at(0), 0xCD);
  EXPECT_EQ(memory->byte_at(1), 0xCC);
  EXPECT_EQ(memory->byte_at(2), 0xCC);
  EXPECT_EQ(memory->byte_at(3), 0x3D);
  const ExecutionResult loaded = run_load(kLf32, 0, memory);
  ASSERT_TRUE(loaded.ok()) << loaded.message;
  EXPECT_EQ(to_number(loaded.value), 0.100000001490116119384765625);
  EXPECT_NE(to_number(loaded.value), 0.1);
}

TEST(Avm2DomainMemory, SfSixtyFourThenLfSixtyFourRoundTripsADouble) {
  const MemoryPtr memory = make_memory(8);
  ASSERT_TRUE(run_store_number(kSf64, 0.1, 0, memory).ok());
  EXPECT_EQ(memory->byte_at(0), 0x9A);
  EXPECT_EQ(memory->byte_at(6), 0xB9);
  EXPECT_EQ(memory->byte_at(7), 0x3F);
  const ExecutionResult loaded = run_load(kLf64, 0, memory);
  ASSERT_TRUE(loaded.ok()) << loaded.message;
  EXPECT_EQ(to_number(loaded.value), 0.1);
}

TEST(Avm2DomainMemory, AccessOutsideTheDomainMemoryIsRefused) {
  const MemoryPtr memory = make_memory(4);
  ASSERT_TRUE(run_load(kLi32, 0, memory).ok());
  const ExecutionResult past_end = run_load(kLi8, 4, memory);
  EXPECT_EQ(past_end.status, InterpreterStatus::InvalidArgument);
  EXPECT_TRUE(past_end.message.starts_with("domain memory")) << past_end.message;
  const ExecutionResult straddles = run_load(kLi32, 1, memory);
  EXPECT_EQ(straddles.status, InterpreterStatus::InvalidArgument);
  const ExecutionResult negative = run_load(kLi8, -1, memory);
  EXPECT_EQ(negative.status, InterpreterStatus::InvalidArgument);
  const ExecutionResult store = run_store_int(kSi32, 1, 1, memory);
  EXPECT_EQ(store.status, InterpreterStatus::InvalidArgument);
  EXPECT_TRUE(store.message.starts_with("domain memory")) << store.message;
}

TEST(Avm2DomainMemory, AccessWithoutDomainMemoryIsRefused) {
  const ExecutionResult load = run_load(kLi8, 0, nullptr);
  EXPECT_EQ(load.status, InterpreterStatus::NullReference);
  EXPECT_TRUE(load.message.starts_with("domain memory")) << load.message;
  const ExecutionResult store = run_store_int(kSi8, 1, 0, nullptr);
  EXPECT_EQ(store.status, InterpreterStatus::NullReference);
  EXPECT_TRUE(store.message.starts_with("domain memory")) << store.message;
}

TEST(Avm2DomainMemory, MemoryOpcodesRefuseAnEmptyStackWithStackUnderflow) {
  const std::uint8_t opcodes[] = {kLi8,  kLi16, kLi32, kLf32, kLf64,
                                  kSi8,  kSi16, kSi32, kSf32, kSf64};
  for (const std::uint8_t opcode : opcodes) {
    avm2_test::ScriptBuilder script;
    avm2_test::CodeBuilder code;
    code.op(opcode);
    code.returnvoid();
    const ExecutionResult result = run_with_memory(script, code, make_memory(8));
    EXPECT_EQ(result.status, InterpreterStatus::StackUnderflow) << result.message;
  }
}

}  // namespace
} // namespace test_avm2_domain_memory

namespace test_avm2_compat {
namespace {

namespace abc = fo4::abc;

using fo4::avm2::ExecutionResult;
using fo4::avm2::Interpreter;
using fo4::avm2::Runtime;

struct Harness {
  Runtime runtime;
  Interpreter interpreter{runtime};

  ExecutionResult run(avm2_test::ScriptBuilder& script, avm2_test::CodeBuilder& code,
                      std::uint32_t local_count) {
    const std::uint32_t method = script.method("init", code.bytes(), local_count);
    abc::AbcFile file = script.finish(method);
    runtime.add_file(file);
    if (!runtime.link().ok()) {
      ExecutionResult failure;
      failure.message = "runtime did not link";
      return failure;
    }
    return interpreter.run_script(0);
  }
};

fo4::avm2::Value property(const fo4::avm2::Value& object, const char* name) {
  if (!object.is_object()) return fo4::avm2::Value::undefined();
  fo4::avm2::Multiname multiname;
  multiname.name = name;
  multiname.namespaces.push_back(fo4::avm2::Namespace{});
  fo4::avm2::Value out;
  if (!object.as_object()->read_value(multiname, out)) return fo4::avm2::Value::undefined();
  return out;
}

TEST(Avm2Compat, ConstructsBitmapDataAndReadsItsFields) {
  Harness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t bitmap_data = script.multiname("BitmapData", "flash.display");
  code.getlex(bitmap_data);
  code.pushbyte(10);
  code.pushbyte(20);
  code.pushtrue();
  code.pushbyte(0);
  code.construct(4);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 1);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  EXPECT_DOUBLE_EQ(property(result.value, "width").as_number(), 10.0);
  EXPECT_DOUBLE_EQ(property(result.value, "height").as_number(), 20.0);
  EXPECT_TRUE(property(result.value, "transparent").as_boolean());
}

TEST(Avm2Compat, ConstructsFiltersAndKeyboardConstants) {
  Harness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t blur = script.multiname("BlurFilter", "flash.filters");
  code.getlex(blur);
  code.pushbyte(2);
  code.pushbyte(3);
  code.pushbyte(1);
  code.construct(3);
  code.setlocal(1);
  code.getlocal(1);
  code.getproperty(script.multiname("blurX"));
  code.returnvalue();
  const ExecutionResult filter_result = harness.run(script, code, 2);
  ASSERT_TRUE(filter_result.ok()) << filter_result.message;
  EXPECT_DOUBLE_EQ(filter_result.value.as_number(), 2.0);

  Harness second;
  avm2_test::ScriptBuilder key_script;
  avm2_test::CodeBuilder key_code;
  const std::uint32_t key_class = key_script.multiname("Keyboard", "flash.ui");
  const std::uint32_t key_up = key_script.multiname("UP");
  key_code.getlex(key_class);
  key_code.getproperty(key_up);
  key_code.returnvalue();
  const ExecutionResult key_result = second.run(key_script, key_code, 1);
  ASSERT_TRUE(key_result.ok()) << key_result.message;
  EXPECT_EQ(key_result.value.as_uint32(), 38u);

  Harness third;
  avm2_test::ScriptBuilder package_script;
  avm2_test::CodeBuilder package_code;
  const std::uint32_t qualified_index =
      package_script.multiname("getQualifiedClassName", "flash.utils");
  package_code.getlex(qualified_index);
  package_code.pushnull();
  package_code.getlex(package_script.multiname("Sprite", "flash.display"));
  package_code.call(1);
  package_code.returnvalue();
  const ExecutionResult package_result = third.run(package_script, package_code, 1);
  ASSERT_TRUE(package_result.ok()) << package_result.message;
  ASSERT_TRUE(package_result.value.is_string());
  EXPECT_EQ(package_result.value.as_string(), "flash.display::Sprite");
}

TEST(Avm2Compat, DisplayFiltersAndBitmapDataReachTheSnapshot) {
  fo4::avm2::DisplayObject object(nullptr);
  object.filters() = {fo4::avm2::Value::number(1.0)};
  object.set_bitmap_data(fo4::avm2::Value::number(2.0));
  const fo4::avm2::FrameSnapshot snapshot = fo4::avm2::build_frame_snapshot(object);
  ASSERT_EQ(snapshot.entries.size(), 1u);
  EXPECT_EQ(snapshot.entries[0].filter_count, 1u);
}

TEST(Avm2Compat, GetDefinitionByNameIsReachableThroughTheFlashUtilsPackage) {
  Harness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t definition_index = script.multiname("getDefinitionByName", "flash.utils");
  code.getlex(definition_index);
  code.pushnull();
  code.pushstring(script.string_of("flash.display::Sprite"));
  code.call(1);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 1);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  EXPECT_EQ(result.value.as_object()->kind(), fo4::avm2::ObjectKind::Class);
}

}  // namespace
} // namespace test_avm2_compat
