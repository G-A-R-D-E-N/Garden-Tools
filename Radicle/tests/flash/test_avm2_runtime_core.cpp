#include <gtest/gtest.h>
#include <fo4/abc/abc.hpp>
#include <fo4/avm2/runtime.hpp>
#include <fo4/avm2/value.hpp>
#include "abc_test_support.hpp"
#include "avm2_test_support.hpp"
#include <cstdint>
#include <memory>
#include <string>

namespace test_avm2_runtime {
namespace {

namespace abc = fo4::abc;

using fo4::abc::AbcFile;
using fo4::abc::AbcStatus;
using fo4::avm2::Class;
using fo4::avm2::kMaxSlotIndex;
using fo4::avm2::LookupKind;
using fo4::avm2::Multiname;
using fo4::avm2::MultinameKind;
using fo4::avm2::Namespace;
using fo4::avm2::NamespaceKind;
using fo4::avm2::Object;
using fo4::avm2::Runtime;
using fo4::avm2::RuntimeStatus;
using fo4::avm2::Trait;
using fo4::avm2::TraitKind;
using fo4::avm2::Value;

Multiname qname(std::string name, std::string name_space = {},
                NamespaceKind kind = NamespaceKind::Package) {
  Multiname multiname;
  multiname.kind = MultinameKind::QName;
  multiname.name = std::move(name);
  multiname.namespaces.push_back(Namespace{kind, std::move(name_space)});
  return multiname;
}

abc::AbcFile build_parsed_abc() {
  const std::vector<std::uint8_t> bytes = fo4::test::build_abc();
  AbcFile file;
  EXPECT_EQ(AbcFile::parse(bytes, file), AbcStatus::Ok);
  return file;
}

abc::AbcFile build_script_function_abc() {
  AbcFile file;
  file.minor_version = fo4::abc::kAbcMinorVersion;
  file.major_version = fo4::abc::kAbcMajorVersion;
  file.pool.strings = {"", "helper", "Object", "void"};
  file.pool.namespaces = {abc::AbcNamespace{abc::AbcNamespaceKind::Namespace, 0},
                          abc::AbcNamespace{abc::AbcNamespaceKind::Package, 0}};
  file.pool.ns_sets = {abc::AbcNsSet{}};
  file.pool.multinames = {
      abc::AbcMultiname{},
      abc::AbcMultiname{abc::AbcMultinameKind::QName, 1, 1, 0, {}},
      abc::AbcMultiname{abc::AbcMultinameKind::QName, 2, 1, 0, {}},
      abc::AbcMultiname{abc::AbcMultinameKind::QName, 3, 1, 0, {}},
  };
  file.pool.ints = {0};
  file.pool.uints = {0};
  file.pool.doubles = {0.0};
  file.methods = {abc::AbcMethodInfo{0, 3, {}, 0, 0, {}, {}},
                  abc::AbcMethodInfo{0, 3, {}, 1, 0, {}, {}}};
  const std::vector<std::uint8_t> return_void{0x47};
  file.bodies = {abc::AbcMethodBody{0, 1, 1, 0, 1, return_void, {}, {}},
                 abc::AbcMethodBody{1, 1, 1, 0, 1, return_void, {}, {}}};
  abc::AbcTrait function_trait;
  function_trait.name = 1;
  function_trait.kind = abc::AbcTraitKind::Function;
  function_trait.class_index = 1;
  abc::AbcScriptInfo script;
  script.init = 0;
  script.traits.push_back(function_trait);
  file.scripts.push_back(script);
  return file;
}

TEST(Avm2Runtime, ResolvesMultinamesToTheirRuntimeShape) {
  const AbcFile file = build_parsed_abc();
  Multiname multiname;
  ASSERT_EQ(fo4::avm2::resolve_multiname(file, 1, multiname), RuntimeStatus::Ok);
  EXPECT_EQ(multiname.kind, MultinameKind::QName);
  EXPECT_EQ(multiname.name, "ExternalInterface");
  ASSERT_EQ(multiname.namespaces.size(), 1u);
  EXPECT_EQ(multiname.namespaces[0].kind, NamespaceKind::Package);
  EXPECT_EQ(multiname.namespaces[0].name, "flash.external");

  ASSERT_EQ(fo4::avm2::resolve_multiname(file, 11, multiname), RuntimeStatus::Ok);
  EXPECT_EQ(multiname.kind, MultinameKind::TypeName);
  EXPECT_EQ(multiname.name, "Object");
  ASSERT_EQ(multiname.type_parameters.size(), 1u);
  EXPECT_EQ(multiname.type_parameters[0], "Test");
  EXPECT_EQ(fo4::avm2::render_multiname(multiname), "Object<Test>");

  ASSERT_EQ(fo4::avm2::resolve_multiname(file, 14, multiname), RuntimeStatus::Ok);
  EXPECT_EQ(multiname.kind, MultinameKind::RuntimeName);
  EXPECT_FALSE(multiname.has_fixed_name());
  EXPECT_EQ(fo4::avm2::render_multiname(multiname), "*");
}

TEST(Avm2Runtime, LinksAClassWithBuiltinSuperAndExternalInterface) {
  const AbcFile file = build_parsed_abc();
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  const fo4::avm2::RuntimeLoad load = runtime.link();
  ASSERT_TRUE(load.ok()) << fo4::avm2::runtime_status_name(load.status) << " " << load.message;
  EXPECT_TRUE(runtime.linked());

  const Class* test_class = runtime.find_class("Test");
  ASSERT_NE(test_class, nullptr);
  EXPECT_EQ(test_class->name, "Test");
  EXPECT_FALSE(test_class->external);
  ASSERT_NE(test_class->super, nullptr);
  EXPECT_EQ(test_class->super->name, "Object");
  EXPECT_FALSE(test_class->super->external);
  ASSERT_EQ(test_class->interfaces.size(), 1u);
  EXPECT_EQ(test_class->interfaces[0]->name, "click");
  EXPECT_EQ(test_class->super, runtime.find_class(qname("Object")));
  EXPECT_EQ(test_class->slot_count, 3u);

  ASSERT_EQ(test_class->instance_traits.size(), 5u);
  EXPECT_EQ(test_class->instance_traits[0].kind, TraitKind::Method);
  EXPECT_EQ(test_class->instance_traits[0].function->name(), "onClick");
  EXPECT_NE(test_class->instance_traits[0].function->body(), nullptr);

  const Trait* constant = test_class->find_slot_trait(2);
  ASSERT_NE(constant, nullptr);
  EXPECT_EQ(constant->kind, TraitKind::Const);
  EXPECT_TRUE(constant->has_default);
  ASSERT_TRUE(constant->default_value.is_int32());
  EXPECT_EQ(constant->default_value.as_int32(), 7);

  ASSERT_NE(test_class->prototype_object, nullptr);
  ASSERT_NE(test_class->class_object, nullptr);
  EXPECT_EQ(test_class->prototype_object->prototype(), test_class->super->prototype_object);
  EXPECT_EQ(test_class->class_object->prototype(), test_class->super->class_object);
  EXPECT_EQ(test_class->class_object->represented_class(), test_class);
}

TEST(Avm2Runtime, LinkRefusesASlotTraitPastTheSlotLimit) {
  AbcFile file = build_parsed_abc();
  for (auto& instance : file.instances) {
    for (auto& trait : instance.traits) {
      if (trait.slot_id == 2) {
        trait.slot_id = kMaxSlotIndex + 1;
      }
    }
  }
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  EXPECT_EQ(runtime.link().status, RuntimeStatus::InvalidTrait);
}

TEST(Avm2Runtime, LinkAcceptsASlotTraitAtTheSlotLimit) {
  AbcFile file = build_parsed_abc();
  for (auto& instance : file.instances) {
    for (auto& trait : instance.traits) {
      if (trait.slot_id == 2) {
        trait.slot_id = kMaxSlotIndex;
      }
    }
  }
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  const fo4::avm2::RuntimeLoad load = runtime.link();
  ASSERT_TRUE(load.ok()) << fo4::avm2::runtime_status_name(load.status) << " " << load.message;
  const Class* test_class = runtime.find_class("Test");
  ASSERT_NE(test_class, nullptr);
  EXPECT_EQ(test_class->slot_count, std::size_t{kMaxSlotIndex} + 1);
  EXPECT_NE(test_class->find_slot_trait(kMaxSlotIndex), nullptr);
}

TEST(Avm2Runtime, AppliesSlotDefaultsAndReadsClassTraits) {
  const AbcFile file = build_parsed_abc();
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  const Class* test_class = runtime.find_class("Test");
  ASSERT_NE(test_class, nullptr);

  Object instance;
  instance.set_instance_class(const_cast<Class*>(test_class));
  test_class->apply_slot_defaults(instance);
  ASSERT_EQ(instance.slots().size(), 3u);
  EXPECT_EQ(instance.slots()[2].as_int32(), 7);

  const fo4::avm2::PropertyLookup nested = instance.lookup(qname("Inner"));
  EXPECT_EQ(nested.kind, LookupKind::Slot);
  ASSERT_TRUE(nested.value.is_object());
  EXPECT_EQ(nested.value.as_object()->kind(), fo4::avm2::ObjectKind::Class);

  const fo4::avm2::PropertyLookup helper = instance.lookup(qname("helper"));
  EXPECT_EQ(helper.kind, LookupKind::Slot);
  ASSERT_TRUE(helper.value.is_object());
  ASSERT_EQ(helper.value.as_object()->kind(), fo4::avm2::ObjectKind::Function);
  const auto& helper_function =
      static_cast<const fo4::avm2::FunctionObject&>(*helper.value.as_object());
  EXPECT_EQ(helper_function.name(), "helper");
}

TEST(Avm2Runtime, RegistersTheClassObjectOnTheGlobalScope) {
  const AbcFile file = build_parsed_abc();
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Object* global = runtime.global_object();
  ASSERT_NE(global, nullptr);
  Value value;
  ASSERT_TRUE(global->read_value(qname("Test"), value));
  ASSERT_TRUE(value.is_object());
  EXPECT_EQ(value.as_object()->kind(), fo4::avm2::ObjectKind::Class);
  const auto& class_object = static_cast<const fo4::avm2::ClassObject&>(*value.as_object());
  EXPECT_EQ(class_object.represented_class(), runtime.find_class("Test"));
}

TEST(Avm2Runtime, RegistersScriptFunctionTraitsOnTheGlobalScope) {
  const AbcFile file = build_script_function_abc();
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  const fo4::avm2::RuntimeLoad load = runtime.link();
  ASSERT_TRUE(load.ok()) << load.message;
  ASSERT_EQ(runtime.scripts().size(), 1u);
  EXPECT_EQ(runtime.scripts()[0].file, &file);
  EXPECT_EQ(runtime.scripts()[0].init_method, 0u);

  Object* global = runtime.global_object();
  Value value;
  ASSERT_TRUE(global->read_value(qname("helper"), value));
  ASSERT_TRUE(value.is_object());
  ASSERT_EQ(value.as_object()->kind(), fo4::avm2::ObjectKind::Function);
  const auto& function = static_cast<const fo4::avm2::FunctionObject&>(*value.as_object());
  EXPECT_EQ(function.name(), "helper");
  EXPECT_NE(function.body(), nullptr);
}

TEST(Avm2Runtime, AddsFilesAfterLinkByAliasingTheirClasses) {
  const AbcFile file = build_parsed_abc();
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  const std::size_t classes = runtime.class_count();
  EXPECT_EQ(runtime.link().status, RuntimeStatus::AlreadyLinked);
  EXPECT_TRUE(runtime.add_file(file).ok());
  EXPECT_TRUE(runtime.link_added_file(1).ok());
  EXPECT_EQ(runtime.class_count(), classes);
}

TEST(Avm2Runtime, AnOwnedFileOutlivesTheCallersReference) {
  auto file = std::make_shared<const AbcFile>(build_script_function_abc());
  const std::weak_ptr<const AbcFile> watch = file;
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  file.reset();
  EXPECT_FALSE(watch.expired());
  ASSERT_TRUE(runtime.link().ok());
  ASSERT_EQ(runtime.scripts().size(), 1u);
  EXPECT_EQ(runtime.scripts()[0].file, watch.lock().get());
  EXPECT_EQ(runtime.add_file(std::shared_ptr<const AbcFile>{}).status, RuntimeStatus::InvalidArgument);
}

TEST(Avm2Runtime, AFailedAddedFileKeepsItsScriptsOutOfTheNextLink) {
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(std::make_shared<const AbcFile>(build_script_function_abc())).ok());
  ASSERT_TRUE(runtime.link().ok());
  ASSERT_EQ(runtime.scripts().size(), 1u);
  auto broken = std::make_shared<AbcFile>(build_script_function_abc());
  broken->instances.emplace_back();
  ASSERT_TRUE(runtime.add_file(broken).ok());
  EXPECT_FALSE(runtime.link_added_file(runtime.file_count() - 1).ok());
  const auto good = std::make_shared<const AbcFile>(build_script_function_abc());
  ASSERT_TRUE(runtime.add_file(good).ok());
  ASSERT_TRUE(runtime.link_added_file(runtime.file_count() - 1).ok());
  ASSERT_EQ(runtime.scripts().size(), 2u);
  EXPECT_EQ(runtime.scripts().back().file, good.get());
}

TEST(Avm2Runtime, ReportsABrokenLinkWithoutKeepingHalfTheState) {
  AbcFile file = build_script_function_abc();
  file.scripts[0].traits[0].class_index = 9;
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  const fo4::avm2::RuntimeLoad load = runtime.link();
  EXPECT_EQ(load.status, RuntimeStatus::InvalidTrait);
  EXPECT_FALSE(runtime.linked());
  EXPECT_EQ(runtime.link().status, RuntimeStatus::AlreadyLinked);
}

TEST(Avm2Runtime, AutoSlotTraitsGetTheirOwnSlotsAfterTheSuperclassSlots) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t object = script.multiname("Object");
  const std::uint32_t base = script.multiname("SlotBase");
  const std::uint32_t derived = script.multiname("SlotDerived");
  const std::uint32_t first = script.multiname("first");
  const std::uint32_t second = script.multiname("second");
  const std::uint32_t third = script.multiname("third");
  avm2_test::CodeBuilder constructor_code;
  constructor_code.returnvoid();
  const std::uint32_t constructor = script.method("ctor", constructor_code.bytes(), 1);
  avm2_test::CodeBuilder init_code;
  init_code.returnvoid();
  const std::uint32_t init = script.method("init", init_code.bytes(), 1);
  AbcFile file = script.finish(init);

  abc::AbcTrait first_trait;
  first_trait.name = first;
  abc::AbcTrait second_trait;
  second_trait.name = second;
  abc::AbcInstanceInfo base_instance;
  base_instance.name = base;
  base_instance.super_index = object;
  base_instance.iinit = constructor;
  base_instance.traits = {first_trait, second_trait};
  file.instances.push_back(base_instance);
  abc::AbcClassInfo base_class;
  base_class.cinit = constructor;
  file.classes.push_back(base_class);

  abc::AbcTrait third_trait;
  third_trait.name = third;
  abc::AbcInstanceInfo derived_instance;
  derived_instance.name = derived;
  derived_instance.super_index = base;
  derived_instance.iinit = constructor;
  derived_instance.traits = {third_trait};
  file.instances.push_back(derived_instance);
  abc::AbcClassInfo derived_class;
  derived_class.cinit = constructor;
  file.classes.push_back(derived_class);

  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  const Class* base_runtime = runtime.find_class("SlotBase");
  const Class* derived_runtime = runtime.find_class("SlotDerived");
  ASSERT_NE(base_runtime, nullptr);
  ASSERT_NE(derived_runtime, nullptr);
  ASSERT_EQ(base_runtime->instance_traits.size(), 2u);
  EXPECT_EQ(base_runtime->instance_traits[0].slot_id, 0u);
  EXPECT_EQ(base_runtime->instance_traits[1].slot_id, 1u);
  EXPECT_EQ(base_runtime->slot_count, 2u);
  ASSERT_EQ(derived_runtime->instance_traits.size(), 1u);
  EXPECT_EQ(derived_runtime->instance_traits[0].slot_id, 2u);
  EXPECT_EQ(derived_runtime->slot_count, 3u);
}

TEST(Avm2Runtime, ResolvesTheAs3BuiltinNamespaceToThePublicOne) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder init_code;
  init_code.returnvoid();
  const std::uint32_t init = script.method("init", init_code.bytes(), 1);
  AbcFile file = script.finish(init);
  file.pool.strings.push_back("http://adobe.com/AS3/2006/builtin");
  file.pool.namespaces.push_back(abc::AbcNamespace{
      abc::AbcNamespaceKind::Namespace, static_cast<std::uint32_t>(file.pool.strings.size() - 1)});
  const auto builtin = static_cast<std::uint32_t>(file.pool.namespaces.size() - 1);
  file.pool.strings.push_back("shift");
  abc::AbcMultiname shift;
  shift.kind = abc::AbcMultinameKind::QName;
  shift.name = static_cast<std::uint32_t>(file.pool.strings.size() - 1);
  shift.ns = builtin;
  file.pool.multinames.push_back(shift);
  const auto index = static_cast<std::uint32_t>(file.pool.multinames.size() - 1);

  Multiname multiname;
  ASSERT_EQ(fo4::avm2::resolve_multiname(file, index, multiname), RuntimeStatus::Ok);
  EXPECT_EQ(multiname.name, "shift");
  EXPECT_EQ(multiname.namespaces, std::vector<Namespace>{Namespace{}});
}

TEST(Avm2Runtime, AutoSlotNumberingSkipsTheIdsAnExplicitTraitUses) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t object = script.multiname("Object");
  const std::uint32_t holder = script.multiname("SlotHolder");
  const std::uint32_t first = script.multiname("a");
  const std::uint32_t second = script.multiname("b");
  const std::uint32_t third = script.multiname("c");
  avm2_test::CodeBuilder constructor_code;
  constructor_code.returnvoid();
  const std::uint32_t constructor = script.method("ctor", constructor_code.bytes(), 1);
  const std::uint32_t init = script.method("init", constructor_code.bytes(), 1);
  AbcFile file = script.finish(init);

  abc::AbcTrait a_trait;
  a_trait.name = first;
  abc::AbcTrait b_trait;
  b_trait.name = second;
  b_trait.slot_id = 1;
  abc::AbcTrait c_trait;
  c_trait.name = third;
  abc::AbcInstanceInfo instance;
  instance.name = holder;
  instance.super_index = object;
  instance.iinit = constructor;
  instance.traits = {a_trait, b_trait, c_trait};
  file.instances.push_back(instance);
  abc::AbcClassInfo klass;
  klass.cinit = constructor;
  file.classes.push_back(klass);

  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  const Class* linked = runtime.find_class("SlotHolder");
  ASSERT_NE(linked, nullptr);
  ASSERT_EQ(linked->instance_traits.size(), 3u);
  EXPECT_EQ(linked->instance_traits[0].slot_id, 0u);
  EXPECT_EQ(linked->instance_traits[1].slot_id, 1u);
  EXPECT_EQ(linked->instance_traits[2].slot_id, 2u);
  EXPECT_EQ(linked->slot_count, 3u);
}

}  // namespace
} // namespace test_avm2_runtime

namespace test_avm2_runtime_names {
namespace {

namespace abc = fo4::abc;

using fo4::avm2::ExecutionResult;
using fo4::avm2::Interpreter;
using fo4::avm2::InterpreterStatus;
using fo4::avm2::Runtime;

ExecutionResult run_initializer(avm2_test::ScriptBuilder& script, avm2_test::CodeBuilder& code) {
  const std::uint32_t method = script.method("init", code.bytes(), 2);
  abc::AbcFile file = script.finish(method);
  Runtime runtime;
  if (!runtime.add_file(file).ok() || !runtime.link().ok()) {
    ExecutionResult failure;
    failure.status = InterpreterStatus::TypeError;
    failure.message = "runtime did not link";
    return failure;
  }
  Interpreter interpreter(runtime);
  return interpreter.run_script(0);
}

ExecutionResult rtqname_round_trip(const char* read_space) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t space = script.string_of("pkg");
  const std::uint32_t read_index = script.string_of(read_space);
  const std::uint32_t qualified = script.rtqname("k");
  avm2_test::CodeBuilder code;
  code.newobject(0);
  code.setlocal(1);
  code.getlocal(1);
  code.pushstring(space);
  code.pushbyte(3);
  code.setproperty(qualified);
  code.getlocal(1);
  code.pushstring(read_index);
  code.getproperty(qualified);
  code.returnvalue();
  return run_initializer(script, code);
}

TEST(Avm2RuntimeNames, GetpropertyReadsAPlainObjectByRuntimeName) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t key = script.string_of("k");
  const std::uint32_t runtime_name = script.multiname_l();
  avm2_test::CodeBuilder code;
  code.pushstring(key);
  code.pushbyte(42);
  code.newobject(1);
  code.pushstring(key);
  code.getproperty(runtime_name);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_DOUBLE_EQ(result.value.as_number(), 42.0);
}

TEST(Avm2RuntimeNames, SetpropertyStoresUnderTheRuntimeNameForReadBack) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t key = script.string_of("k");
  const std::uint32_t runtime_name = script.multiname_l();
  avm2_test::CodeBuilder code;
  code.newobject(0);
  code.setlocal(1);
  code.getlocal(1);
  code.pushstring(key);
  code.pushbyte(7);
  code.setproperty(runtime_name);
  code.getlocal(1);
  code.pushstring(key);
  code.getproperty(runtime_name);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_DOUBLE_EQ(result.value.as_number(), 7.0);
}

TEST(Avm2RuntimeNames, CallpropertyCallsAFunctionStoredUnderARuntimeName) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t key = script.string_of("f");
  const std::uint32_t runtime_name = script.multiname_l();
  avm2_test::CodeBuilder body;
  body.pushbyte(5);
  body.returnvalue();
  const std::uint32_t function = script.method("five", body.bytes(), 1);
  avm2_test::CodeBuilder code;
  code.newobject(0);
  code.setlocal(1);
  code.getlocal(1);
  code.pushstring(key);
  code.newfunction(function);
  code.setproperty(runtime_name);
  code.getlocal(1);
  code.pushstring(key);
  code.callproperty(runtime_name, 0);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_DOUBLE_EQ(result.value.as_number(), 5.0);
}

TEST(Avm2RuntimeNames, ArrayReadsAnIntegerRuntimeNameAsAnIndex) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t runtime_name = script.multiname_l();
  avm2_test::CodeBuilder code;
  code.newarray(0);
  code.setlocal(1);
  code.getlocal(1);
  code.pushbyte(0);
  code.pushbyte(9);
  code.setproperty(runtime_name);
  code.getlocal(1);
  code.pushbyte(0);
  code.getproperty(runtime_name);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_DOUBLE_EQ(result.value.as_number(), 9.0);
}

TEST(Avm2RuntimeNames, RuntimeNameOperandsLeaveTheStackBalanced) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t key = script.string_of("k");
  const std::uint32_t runtime_name = script.multiname_l();
  avm2_test::CodeBuilder code;
  code.newobject(0);
  code.setlocal(1);
  code.pushbyte(100);
  code.getlocal(1);
  code.pushstring(key);
  code.pushbyte(5);
  code.setproperty(runtime_name);
  code.getlocal(1);
  code.pushstring(key);
  code.getproperty(runtime_name);
  code.pop();
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_DOUBLE_EQ(result.value.as_number(), 100.0);
}

TEST(Avm2RuntimeNames, MissingRuntimeNameLeavesTheStackBalanced) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t key = script.string_of("missing");
  const std::uint32_t runtime_name = script.multiname_l();
  avm2_test::CodeBuilder code;
  code.pushbyte(77);
  code.newobject(0);
  code.pushstring(key);
  code.getproperty(runtime_name);
  code.pop();
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_DOUBLE_EQ(result.value.as_number(), 77.0);
}

TEST(Avm2RuntimeNames, RtqnameTakesItsNamespaceFromTheStack) {
  const ExecutionResult same = rtqname_round_trip("pkg");
  ASSERT_TRUE(same.ok()) << same.message;
  ASSERT_TRUE(same.value.is_number_like());
  EXPECT_DOUBLE_EQ(same.value.as_number(), 3.0);
  const ExecutionResult other = rtqname_round_trip("other");
  ASSERT_TRUE(other.ok()) << other.message;
  EXPECT_TRUE(other.value.is_undefined());
}

TEST(Avm2RuntimeNames, RtqnameLTakesItsNamespaceAndNameFromTheStack) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t space = script.string_of("pkg");
  const std::uint32_t key = script.string_of("k");
  const std::uint32_t dynamic_name = script.rtqname_l();
  avm2_test::CodeBuilder code;
  code.newobject(0);
  code.setlocal(1);
  code.getlocal(1);
  code.pushstring(space);
  code.pushstring(key);
  code.pushbyte(13);
  code.setproperty(dynamic_name);
  code.getlocal(1);
  code.pushstring(space);
  code.pushstring(key);
  code.getproperty(dynamic_name);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_DOUBLE_EQ(result.value.as_number(), 13.0);
}

TEST(Avm2RuntimeNames, InitpropertyDefinesUnderTheRuntimeName) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t key = script.string_of("k");
  const std::uint32_t runtime_name = script.multiname_l();
  avm2_test::CodeBuilder code;
  code.newobject(0);
  code.setlocal(1);
  code.getlocal(1);
  code.pushstring(key);
  code.pushbyte(9);
  code.initproperty(runtime_name);
  code.getlocal(1);
  code.pushstring(key);
  code.getproperty(runtime_name);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_DOUBLE_EQ(result.value.as_number(), 9.0);
}

TEST(Avm2RuntimeNames, NegativeRuntimeNameStoresADynamicKey) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t negative = script.add_int(-1);
  const std::uint32_t runtime_name = script.multiname_l();
  avm2_test::CodeBuilder code;
  code.newarray(0);
  code.setlocal(1);
  code.getlocal(1);
  code.pushint(negative);
  code.pushbyte(5);
  code.setproperty(runtime_name);
  code.getlocal(1);
  code.pushint(negative);
  code.getproperty(runtime_name);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_DOUBLE_EQ(result.value.as_number(), 5.0);
}

TEST(Avm2RuntimeNames, SetpropertyWritesUnderThePublicNamespaceFirst) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t key = script.string_of("k");
  const std::uint32_t mixed = script.namespace_set({script.namespace_of("pkg"), 1u});
  const std::uint32_t runtime_name = script.multiname_l(mixed);
  const std::uint32_t fixed = script.multiname("k");
  avm2_test::CodeBuilder code;
  code.newobject(0);
  code.setlocal(1);
  code.getlocal(1);
  code.pushstring(key);
  code.pushbyte(11);
  code.setproperty(runtime_name);
  code.getlocal(1);
  code.getproperty(fixed);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_DOUBLE_EQ(result.value.as_number(), 11.0);
}

TEST(Avm2RuntimeNames, GetpropertyWithoutOperandsIsAStackUnderflow) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t runtime_name = script.multiname_l();
  avm2_test::CodeBuilder code;
  code.getproperty(runtime_name);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  EXPECT_EQ(result.status, InterpreterStatus::StackUnderflow);
}

TEST(Avm2RuntimeNames, GetpropertyWithOneOperandIsAStackUnderflow) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t runtime_name = script.multiname_l();
  avm2_test::CodeBuilder code;
  code.pushbyte(1);
  code.getproperty(runtime_name);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  EXPECT_EQ(result.status, InterpreterStatus::StackUnderflow);
}

}  // namespace
} // namespace test_avm2_runtime_names
