#include <gtest/gtest.h>
#include <fo4/avm2/runtime.hpp>
#include <fo4/avm2/value.hpp>
#include "avm2_test_support.hpp"
#include <cstdint>
#include <string>

namespace test_avm2_class_call {
namespace {

namespace abc = fo4::abc;

using fo4::avm2::ExecutionResult;
using fo4::avm2::Interpreter;
using fo4::avm2::InterpreterStatus;
using fo4::avm2::Runtime;

abc::AbcFile holder_class_file(avm2_test::ScriptBuilder& script, std::uint32_t init,
                               std::uint32_t constructor) {
  const std::uint32_t holder = script.multiname("Holder");
  const std::uint32_t object = script.multiname("Object");
  abc::AbcFile file = script.finish(init);
  abc::AbcInstanceInfo instance;
  instance.name = holder;
  instance.super_index = object;
  instance.iinit = constructor;
  file.instances.push_back(instance);
  abc::AbcClassInfo klass;
  klass.cinit = constructor;
  file.classes.push_back(klass);
  return file;
}

}  // namespace

TEST(Avm2ClassCall, CallingAUserClassCoercesItsArgument) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t holder = script.multiname("Holder");
  avm2_test::CodeBuilder constructor_code;
  constructor_code.returnvoid();
  const std::uint32_t constructor = script.method("ctor", constructor_code.bytes(), 1);
  avm2_test::CodeBuilder code;
  code.findpropstrict(holder);
  code.pushnull();
  code.callproperty(holder, 1);
  code.returnvalue();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = holder_class_file(script, method, constructor);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_TRUE(result.value.is_null());
}

TEST(Avm2ClassCall, CallingAUserClassReturnsAnInstanceOfThatClassUnchanged) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t holder = script.multiname("Holder");
  avm2_test::CodeBuilder constructor_code;
  constructor_code.returnvoid();
  const std::uint32_t constructor = script.method("ctor", constructor_code.bytes(), 1);
  avm2_test::CodeBuilder code;
  code.findpropstrict(holder);
  code.constructprop(holder, 0);
  code.setlocal(1);
  code.findpropstrict(holder);
  code.getlocal(1);
  code.callproperty(holder, 1);
  code.getlocal(1);
  code.strictequals();
  code.returnvalue();
  const std::uint32_t method = script.method("init", code.bytes(), 2);
  abc::AbcFile file = holder_class_file(script, method, constructor);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_boolean());
  EXPECT_TRUE(result.value.as_boolean());
}

TEST(Avm2ClassCall, CallingAUserClassRefusesAValueOfAnotherType) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t holder = script.multiname("Holder");
  avm2_test::CodeBuilder constructor_code;
  constructor_code.returnvoid();
  const std::uint32_t constructor = script.method("ctor", constructor_code.bytes(), 1);
  avm2_test::CodeBuilder code;
  code.findpropstrict(holder);
  code.pushbyte(5);
  code.callproperty(holder, 1);
  code.returnvalue();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = holder_class_file(script, method, constructor);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  EXPECT_EQ(result.status, InterpreterStatus::TypeError) << result.message;
}

TEST(Avm2ClassCall, CallOpcodeConvertsThroughAUserClass) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t holder = script.multiname("Holder");
  avm2_test::CodeBuilder constructor_code;
  constructor_code.returnvoid();
  const std::uint32_t constructor = script.method("ctor", constructor_code.bytes(), 1);
  avm2_test::CodeBuilder code;
  code.getlex(holder);
  code.pushnull();
  code.pushnull();
  code.call(1);
  code.returnvalue();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = holder_class_file(script, method, constructor);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_TRUE(result.value.is_null());
}

TEST(Avm2ClassCall, CallingAnUndefinedClassNamesTheMissingClass) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t missing = script.multiname("Missing", "flash.nowhere");
  avm2_test::CodeBuilder code;
  code.findpropstrict(missing);
  code.pushnull();
  code.callproperty(missing, 1);
  code.returnvalue();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = script.finish(method);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  EXPECT_EQ(result.status, InterpreterStatus::CannotCall);
  EXPECT_NE(result.message.find("Missing is not defined"), std::string::npos) << result.message;
}

TEST(Avm2ClassCall, CallingAVectorClassCopiesAnArrayWithItsElementsCoerced) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t vector = script.multiname("Vector", "__AS3__.vec");
  const std::uint32_t int_class = script.multiname("int");
  avm2_test::CodeBuilder code;
  code.getlex(vector);
  code.getlex(int_class);
  code.applytype(1);
  code.pushnull();
  code.pushdouble(script.add_double(1.5));
  code.pushstring(script.string_of("2"));
  code.newarray(2);
  code.call(1);
  code.returnvalue();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = script.finish(method);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  ASSERT_EQ(result.value.as_object()->kind(), fo4::avm2::ObjectKind::Array);
  const auto& converted = static_cast<const fo4::avm2::ArrayObject&>(*result.value.as_object());
  EXPECT_EQ(converted.instance_class()->name, "__AS3__.vec::Vector.<int>");
  ASSERT_EQ(converted.elements().size(), 2u);
  EXPECT_EQ(converted.elements()[0].as_int32(), 1);
  EXPECT_EQ(converted.elements()[1].as_int32(), 2);
}

TEST(Avm2ClassCall, CallingAVectorClassRefusesAnElementOfAnotherType) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t vector = script.multiname("Vector", "__AS3__.vec");
  const std::uint32_t holder = script.multiname("Holder");
  avm2_test::CodeBuilder constructor_code;
  constructor_code.returnvoid();
  const std::uint32_t constructor = script.method("ctor", constructor_code.bytes(), 1);
  avm2_test::CodeBuilder code;
  code.getlex(vector);
  code.getlex(holder);
  code.applytype(1);
  code.pushnull();
  code.pushstring(script.string_of("x"));
  code.newarray(1);
  code.call(1);
  code.returnvalue();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = holder_class_file(script, method, constructor);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  EXPECT_EQ(result.status, InterpreterStatus::TypeError) << result.message;
}
} // namespace test_avm2_class_call

namespace test_avm2_call_indexed {
namespace {

namespace abc = fo4::abc;

using fo4::avm2::ExecutionResult;
using fo4::avm2::Interpreter;
using fo4::avm2::InterpreterStatus;
using fo4::avm2::Runtime;

abc::AbcFile holder_class_file(avm2_test::ScriptBuilder& script, std::uint32_t init,
                               std::uint32_t constructor, std::uint32_t instance_method,
                               std::uint32_t static_method) {
  const std::uint32_t holder = script.multiname("Holder");
  const std::uint32_t object = script.multiname("Object");
  const std::uint32_t scale = script.multiname("scale");
  const std::uint32_t make = script.multiname("make");
  abc::AbcFile file = script.finish(init);
  abc::AbcTrait scale_trait;
  scale_trait.name = scale;
  scale_trait.kind = abc::AbcTraitKind::Method;
  scale_trait.disp_id = 1;
  scale_trait.method_index = instance_method;
  abc::AbcInstanceInfo instance;
  instance.name = holder;
  instance.super_index = object;
  instance.iinit = constructor;
  instance.traits.push_back(scale_trait);
  file.instances.push_back(instance);
  abc::AbcTrait make_trait;
  make_trait.name = make;
  make_trait.kind = abc::AbcTraitKind::Method;
  make_trait.method_index = static_method;
  abc::AbcClassInfo klass;
  klass.cinit = constructor;
  klass.traits.push_back(make_trait);
  file.classes.push_back(klass);
  return file;
}

ExecutionResult run_holder_callmethod(std::uint32_t scale_dispatch_id,
                                      std::uint32_t call_dispatch_id) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder constructor_code;
  constructor_code.returnvoid();
  const std::uint32_t constructor = script.method("ctor", constructor_code.bytes(), 1);
  avm2_test::CodeBuilder scale_code;
  scale_code.getlocal(1);
  scale_code.returnvalue();
  const std::uint32_t scale = script.method("scale", scale_code.bytes(), 2);
  avm2_test::CodeBuilder code;
  code.newclass(0);
  code.construct(0);
  code.pushbyte(4);
  code.callmethod(call_dispatch_id, 1);
  code.returnvalue();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = holder_class_file(script, method, constructor, scale, constructor);
  file.instances[0].traits[0].disp_id = scale_dispatch_id;
  Runtime runtime;
  EXPECT_TRUE(runtime.add_file(file).ok());
  EXPECT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  return interpreter.run_script(0);
}

}  // namespace

TEST(Avm2CallIndexed, CallstaticRunsTheMethodWithTheReceiverAsThis) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder make_code;
  make_code.getlocal0();
  make_code.returnvalue();
  const std::uint32_t make = script.method("make", make_code.bytes(), 1);
  avm2_test::CodeBuilder constructor_code;
  constructor_code.returnvoid();
  const std::uint32_t constructor = script.method("ctor", constructor_code.bytes(), 1);
  avm2_test::CodeBuilder scale_code;
  scale_code.getlocal(1);
  scale_code.returnvalue();
  const std::uint32_t scale = script.method("scale", scale_code.bytes(), 2);
  avm2_test::CodeBuilder code;
  code.newclass(0);
  code.construct(0);
  code.callstatic(make, 0);
  code.returnvalue();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = holder_class_file(script, method, constructor, scale, make);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  ASSERT_NE(runtime.find_class("Holder"), nullptr);
  EXPECT_EQ(result.value.as_object()->instance_class(), runtime.find_class("Holder"));
}

TEST(Avm2CallIndexed, CallstaticRefusesAMethodIndexPastTheMethodTable) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.newobject(0);
  code.callstatic(7, 0);
  code.returnvoid();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = script.finish(method);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  EXPECT_EQ(result.status, InterpreterStatus::MethodIndexOutOfRange);
  EXPECT_NE(result.message.find("callstatic"), std::string::npos) << result.message;
}

TEST(Avm2CallIndexed, CallstaticRefusesANullReceiver) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushnull();
  code.callstatic(0, 0);
  code.returnvoid();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = script.finish(method);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  EXPECT_EQ(result.status, InterpreterStatus::NullReference);
  EXPECT_NE(result.message.find("callstatic"), std::string::npos) << result.message;
}

TEST(Avm2CallIndexed, CallmethodDispatchesByDispatchIdOnTheInstance) {
  const ExecutionResult result = run_holder_callmethod(1, 1);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 4);
}

TEST(Avm2CallIndexed, CallmethodFindsTheDispatchIdOnTheSuperClass) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t holder_name = script.multiname("Holder");
  const std::uint32_t derived_name = script.multiname("Derived");
  avm2_test::CodeBuilder constructor_code;
  constructor_code.returnvoid();
  const std::uint32_t constructor = script.method("ctor", constructor_code.bytes(), 1);
  avm2_test::CodeBuilder scale_code;
  scale_code.getlocal(1);
  scale_code.returnvalue();
  const std::uint32_t scale = script.method("scale", scale_code.bytes(), 2);
  avm2_test::CodeBuilder code;
  code.newclass(1);
  code.construct(0);
  code.pushbyte(4);
  code.callmethod(1, 1);
  code.returnvalue();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = holder_class_file(script, method, constructor, scale, constructor);
  abc::AbcInstanceInfo derived;
  derived.name = derived_name;
  derived.super_index = holder_name;
  derived.iinit = constructor;
  file.instances.push_back(derived);
  abc::AbcClassInfo derived_class;
  derived_class.cinit = constructor;
  file.classes.push_back(derived_class);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 4);
}

TEST(Avm2CallIndexed, CallmethodRefusesDispatchIdZero) {
  const ExecutionResult result = run_holder_callmethod(0, 0);
  EXPECT_EQ(result.status, InterpreterStatus::CannotCall);
  EXPECT_NE(result.message.find("callmethod"), std::string::npos) << result.message;
}

TEST(Avm2CallIndexed, CallmethodRefusesAnUnknownDispatchId) {
  const ExecutionResult result = run_holder_callmethod(1, 9);
  EXPECT_EQ(result.status, InterpreterStatus::CannotCall);
  EXPECT_NE(result.message.find("callmethod"), std::string::npos) << result.message;
}

TEST(Avm2CallIndexed, CallmethodRefusesANullReceiver) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.pushnull();
  code.pushbyte(4);
  code.callmethod(1, 1);
  code.returnvoid();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = script.finish(method);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  EXPECT_EQ(result.status, InterpreterStatus::NullReference);
  EXPECT_NE(result.message.find("callmethod"), std::string::npos) << result.message;
}

// Invariant: callstatic pops its arguments so that the first pushed value is local 1, so 10 then 3 subtracts to 7; reversed arguments would give -7.
TEST(Avm2CallIndexed, CallstaticConsumesItsArgumentsInPushOrder) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder diff_code;
  diff_code.getlocal(1);
  diff_code.getlocal(2);
  diff_code.subtract();
  diff_code.returnvalue();
  const std::uint32_t diff = script.method("diff", diff_code.bytes(), 3);
  avm2_test::CodeBuilder constructor_code;
  constructor_code.returnvoid();
  const std::uint32_t constructor = script.method("ctor", constructor_code.bytes(), 1);
  avm2_test::CodeBuilder scale_code;
  scale_code.getlocal(1);
  scale_code.returnvalue();
  const std::uint32_t scale = script.method("scale", scale_code.bytes(), 2);
  avm2_test::CodeBuilder code;
  code.newclass(0);
  code.construct(0);
  code.pushbyte(10);
  code.pushbyte(3);
  code.callstatic(diff, 2);
  code.returnvalue();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = holder_class_file(script, method, constructor, scale, diff);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 7);
}

// Invariant: callstatic boxes an int receiver into an object of the builtin int class holding 5 and passes it as this, so getlocal0 returns that box; a refused box would end in NullReference instead.
TEST(Avm2CallIndexed, CallstaticBoxesAnIntReceiverAsThis) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder make_code;
  make_code.getlocal0();
  make_code.returnvalue();
  const std::uint32_t make = script.method("make", make_code.bytes(), 1);
  avm2_test::CodeBuilder constructor_code;
  constructor_code.returnvoid();
  const std::uint32_t constructor = script.method("ctor", constructor_code.bytes(), 1);
  avm2_test::CodeBuilder scale_code;
  scale_code.getlocal(1);
  scale_code.returnvalue();
  const std::uint32_t scale = script.method("scale", scale_code.bytes(), 2);
  avm2_test::CodeBuilder code;
  code.pushbyte(5);
  code.callstatic(make, 0);
  code.returnvalue();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = holder_class_file(script, method, constructor, scale, make);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  const auto& boxed = result.value.as_object();
  EXPECT_EQ(boxed->instance_class(), runtime.find_class("int"));
  ASSERT_TRUE(boxed->has_primitive());
  EXPECT_TRUE(boxed->primitive().is_int32());
  EXPECT_EQ(boxed->primitive().as_int32(), 5);
}
} // namespace test_avm2_call_indexed

namespace test_avm2_arguments {
namespace {

namespace abc = fo4::abc;

using fo4::avm2::ExecutionResult;
using fo4::avm2::Interpreter;
using fo4::avm2::InterpreterStatus;
using fo4::avm2::Runtime;

}  // namespace

TEST(Avm2Arguments, OptionalParameterTakesItsDefaultWhenTheArgumentIsOmitted) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t seven = script.add_int(7);
  avm2_test::CodeBuilder function_code;
  function_code.getlocal(2);
  function_code.returnvalue();
  const std::uint32_t function_method = script.method("pick", function_code.bytes(), 3);
  avm2_test::CodeBuilder script_code;
  script_code.newfunction(function_method);
  script_code.pushnull();
  script_code.pushbyte(5);
  script_code.call(1);
  script_code.returnvalue();
  const std::uint32_t script_method = script.method("init", script_code.bytes(), 1);
  abc::AbcFile file = script.finish(script_method);
  abc::AbcMethodInfo& pick = file.methods[function_method];
  pick.param_count = 2;
  pick.flags = 0x08;
  pick.options = {abc::AbcOptionalValue{abc::AbcValueKind::Int, seven}};
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 7);
}

TEST(Avm2Arguments, CallWithTooFewArgumentsIsAnArgumentError) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder function_code;
  function_code.getlocal(1);
  function_code.returnvalue();
  const std::uint32_t function_method = script.method("need", function_code.bytes(), 2);
  avm2_test::CodeBuilder script_code;
  script_code.newfunction(function_method);
  script_code.pushnull();
  script_code.call(0);
  script_code.returnvalue();
  const std::uint32_t script_method = script.method("init", script_code.bytes(), 1);
  abc::AbcFile file = script.finish(script_method);
  abc::AbcMethodInfo& need = file.methods[function_method];
  need.flags = 0;
  need.options.clear();
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  EXPECT_EQ(result.status, InterpreterStatus::InvalidArgument);
  EXPECT_NE(result.message.find("argument count mismatch"), std::string::npos) << result.message;
}

TEST(Avm2Arguments, DeclaredParameterTypeCoercesTheArgument) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t int_type = script.multiname("int");
  const std::uint32_t fraction = script.add_double(3.7);
  avm2_test::CodeBuilder function_code;
  function_code.getlocal(1);
  function_code.returnvalue();
  const std::uint32_t function_method = script.method("typed", function_code.bytes(), 2);
  avm2_test::CodeBuilder script_code;
  script_code.newfunction(function_method);
  script_code.pushnull();
  script_code.pushdouble(fraction);
  script_code.call(1);
  script_code.returnvalue();
  const std::uint32_t script_method = script.method("init", script_code.bytes(), 1);
  abc::AbcFile file = script.finish(script_method);
  abc::AbcMethodInfo& typed = file.methods[function_method];
  typed.flags = 0;
  typed.options.clear();
  typed.param_types = {int_type};
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 3);
}

TEST(Avm2Arguments, NullForAStringParameterStaysNull) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t string_type = script.multiname("String");
  avm2_test::CodeBuilder function_code;
  function_code.getlocal(1);
  function_code.returnvalue();
  const std::uint32_t function_method = script.method("echo", function_code.bytes(), 2);
  avm2_test::CodeBuilder script_code;
  script_code.newfunction(function_method);
  script_code.pushnull();
  script_code.pushnull();
  script_code.call(1);
  script_code.returnvalue();
  const std::uint32_t script_method = script.method("init", script_code.bytes(), 1);
  abc::AbcFile file = script.finish(script_method);
  abc::AbcMethodInfo& echo = file.methods[function_method];
  echo.flags = 0;
  echo.options.clear();
  echo.param_types = {string_type};
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_TRUE(result.value.is_null());
}

TEST(Avm2Arguments, NeedArgumentsBuildsAnArgumentsObjectWithEveryArgument) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t length = script.multiname("length");
  avm2_test::CodeBuilder function_code;
  function_code.getlocal(2);
  function_code.getproperty(length);
  function_code.returnvalue();
  const std::uint32_t function_method = script.method("count", function_code.bytes(), 3);
  avm2_test::CodeBuilder script_code;
  script_code.newfunction(function_method);
  script_code.pushnull();
  script_code.pushbyte(1);
  script_code.pushbyte(2);
  script_code.pushbyte(3);
  script_code.call(3);
  script_code.returnvalue();
  const std::uint32_t script_method = script.method("init", script_code.bytes(), 1);
  abc::AbcFile file = script.finish(script_method);
  abc::AbcMethodInfo& count = file.methods[function_method];
  count.param_count = 1;
  count.flags = 0x01;
  count.options.clear();
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_EQ(result.value.as_number(), 3.0);
}

TEST(Avm2Arguments, ClassParameterAcceptsAClassObject) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t class_type = script.multiname("Class");
  const std::uint32_t object_class = script.multiname("Object");
  avm2_test::CodeBuilder function_code;
  function_code.getlocal(1);
  function_code.returnvalue();
  const std::uint32_t function_method = script.method("take", function_code.bytes(), 2);
  avm2_test::CodeBuilder script_code;
  script_code.newfunction(function_method);
  script_code.pushnull();
  script_code.getlex(object_class);
  script_code.call(1);
  script_code.returnvalue();
  const std::uint32_t script_method = script.method("init", script_code.bytes(), 1);
  abc::AbcFile file = script.finish(script_method);
  abc::AbcMethodInfo& take = file.methods[function_method];
  take.flags = 0;
  take.options.clear();
  take.param_types = {class_type};
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  EXPECT_EQ(result.value.as_object()->kind(), fo4::avm2::ObjectKind::Class);
}

TEST(Avm2Arguments, FunctionParameterRejectsAClassObject) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t function_type = script.multiname("Function");
  const std::uint32_t object_class = script.multiname("Object");
  avm2_test::CodeBuilder function_code;
  function_code.getlocal(1);
  function_code.returnvalue();
  const std::uint32_t function_method = script.method("take", function_code.bytes(), 2);
  avm2_test::CodeBuilder script_code;
  script_code.newfunction(function_method);
  script_code.pushnull();
  script_code.getlex(object_class);
  script_code.call(1);
  script_code.returnvalue();
  const std::uint32_t script_method = script.method("init", script_code.bytes(), 1);
  abc::AbcFile file = script.finish(script_method);
  abc::AbcMethodInfo& take = file.methods[function_method];
  take.flags = 0;
  take.options.clear();
  take.param_types = {function_type};
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  EXPECT_FALSE(result.ok());
  EXPECT_NE(result.message.find("value is not of type Function"), std::string::npos)
      << result.message;
}

TEST(Avm2Arguments, ObjectParameterAcceptsAClassObject) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t object_type = script.multiname("Object");
  const std::uint32_t object_class = script.multiname("Object");
  avm2_test::CodeBuilder function_code;
  function_code.getlocal(1);
  function_code.returnvalue();
  const std::uint32_t function_method = script.method("take", function_code.bytes(), 2);
  avm2_test::CodeBuilder script_code;
  script_code.newfunction(function_method);
  script_code.pushnull();
  script_code.getlex(object_class);
  script_code.call(1);
  script_code.returnvalue();
  const std::uint32_t script_method = script.method("init", script_code.bytes(), 1);
  abc::AbcFile file = script.finish(script_method);
  abc::AbcMethodInfo& take = file.methods[function_method];
  take.flags = 0;
  take.options.clear();
  take.param_types = {object_type};
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  EXPECT_EQ(result.value.as_object()->kind(), fo4::avm2::ObjectKind::Class);
}

TEST(Avm2Arguments, FunctionParameterAcceptsAClosure) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t function_type = script.multiname("Function");
  avm2_test::CodeBuilder function_code;
  function_code.getlocal(1);
  function_code.returnvalue();
  const std::uint32_t function_method = script.method("take", function_code.bytes(), 2);
  avm2_test::CodeBuilder closure_code;
  closure_code.pushbyte(1);
  closure_code.returnvalue();
  const std::uint32_t closure_method = script.method("closure", closure_code.bytes(), 1);
  avm2_test::CodeBuilder script_code;
  script_code.newfunction(function_method);
  script_code.pushnull();
  script_code.newfunction(closure_method);
  script_code.call(1);
  script_code.returnvalue();
  const std::uint32_t script_method = script.method("init", script_code.bytes(), 1);
  abc::AbcFile file = script.finish(script_method);
  abc::AbcMethodInfo& take = file.methods[function_method];
  take.flags = 0;
  take.options.clear();
  take.param_types = {function_type};
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  EXPECT_EQ(result.value.as_object()->kind(), fo4::avm2::ObjectKind::Function);
}
} // namespace test_avm2_arguments
