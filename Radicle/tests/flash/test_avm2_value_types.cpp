#include <gtest/gtest.h>
#include <fo4/avm2/value.hpp>
#include <fo4/avm2/runtime.hpp>
#include "avm2_test_support.hpp"
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace test_avm2_value {
namespace {

using fo4::avm2::ArrayObject;
using fo4::avm2::ErrorObject;
using fo4::avm2::FunctionObject;
using fo4::avm2::PrimitiveHint;
using fo4::avm2::Value;

const double k_nan = std::numeric_limits<double>::quiet_NaN();
const double k_inf = std::numeric_limits<double>::infinity();

TEST(Avm2Value, CarriesOneKindPerStorage) {
  EXPECT_TRUE(Value::undefined().is_undefined());
  EXPECT_TRUE(Value::null().is_null());
  EXPECT_TRUE(Value::undefined().is_nullish());
  EXPECT_TRUE(Value::null().is_nullish());
  EXPECT_FALSE(Value::boolean(true).is_nullish());
  EXPECT_TRUE(Value::boolean(true).is_boolean());
  EXPECT_TRUE(Value::int32(-1).is_int32());
  EXPECT_TRUE(Value::uint32(1).is_uint32());
  EXPECT_TRUE(Value::number(1.5).is_number_like());
  EXPECT_TRUE(Value::int32(1).is_number_like());
  EXPECT_TRUE(Value::string("x").is_string());
  EXPECT_TRUE(Value::object(std::make_shared<fo4::avm2::Object>()).is_object());
  EXPECT_TRUE(Value::int32(1).is_primitive());
  EXPECT_FALSE(Value::object(std::make_shared<fo4::avm2::Object>()).is_primitive());
}

TEST(Avm2Value, ConvertsToBooleanTheAvm2Way) {
  EXPECT_FALSE(fo4::avm2::to_boolean(Value::undefined()));
  EXPECT_FALSE(fo4::avm2::to_boolean(Value::null()));
  EXPECT_FALSE(fo4::avm2::to_boolean(Value::boolean(false)));
  EXPECT_TRUE(fo4::avm2::to_boolean(Value::boolean(true)));
  EXPECT_FALSE(fo4::avm2::to_boolean(Value::int32(0)));
  EXPECT_TRUE(fo4::avm2::to_boolean(Value::int32(-1)));
  EXPECT_FALSE(fo4::avm2::to_boolean(Value::uint32(0)));
  EXPECT_TRUE(fo4::avm2::to_boolean(Value::uint32(1)));
  EXPECT_FALSE(fo4::avm2::to_boolean(Value::number(0.0)));
  EXPECT_FALSE(fo4::avm2::to_boolean(Value::number(k_nan)));
  EXPECT_TRUE(fo4::avm2::to_boolean(Value::number(-0.5)));
  EXPECT_FALSE(fo4::avm2::to_boolean(Value::string("")));
  EXPECT_TRUE(fo4::avm2::to_boolean(Value::string("0")));
  EXPECT_TRUE(fo4::avm2::to_boolean(Value::object(std::make_shared<fo4::avm2::Object>())));
}

TEST(Avm2Value, ConvertsNumbersWithTheInt32AndUint32Wrap) {
  EXPECT_EQ(fo4::avm2::to_int32(Value::number(3.9)), 3);
  EXPECT_EQ(fo4::avm2::to_int32(Value::number(-3.9)), -3);
  EXPECT_EQ(fo4::avm2::to_int32(Value::number(4294967295.0)), -1);
  EXPECT_EQ(fo4::avm2::to_int32(Value::number(4294967296.0)), 0);
  EXPECT_EQ(fo4::avm2::to_int32(Value::number(4294967301.0)), 5);
  EXPECT_EQ(fo4::avm2::to_int32(Value::number(k_nan)), 0);
  EXPECT_EQ(fo4::avm2::to_int32(Value::number(k_inf)), 0);
  EXPECT_EQ(fo4::avm2::to_int32(Value::uint32(4294967295u)), -1);
  EXPECT_EQ(fo4::avm2::to_int32(Value::null()), 0);
  EXPECT_EQ(fo4::avm2::to_int32(Value::boolean(true)), 1);

  EXPECT_EQ(fo4::avm2::to_uint32(Value::number(-1.0)), 4294967295u);
  EXPECT_EQ(fo4::avm2::to_uint32(Value::number(-1.5)), 4294967295u);
  EXPECT_EQ(fo4::avm2::to_uint32(Value::number(4294967296.0)), 0u);
  EXPECT_EQ(fo4::avm2::to_uint32(Value::number(k_nan)), 0u);
  EXPECT_EQ(fo4::avm2::to_uint32(Value::int32(-1)), 4294967295u);
}

TEST(Avm2Value, ParsesStringNumbers) {
  EXPECT_EQ(fo4::avm2::to_number(Value::string("")), 0.0);
  EXPECT_EQ(fo4::avm2::to_number(Value::string("   ")), 0.0);
  EXPECT_EQ(fo4::avm2::to_number(Value::string(" 12 ")), 12.0);
  EXPECT_EQ(fo4::avm2::to_number(Value::string("0x10")), 16.0);
  EXPECT_EQ(fo4::avm2::to_number(Value::string("0.5")), 0.5);
  EXPECT_EQ(fo4::avm2::to_number(Value::string("-2.5e2")), -250.0);
  EXPECT_EQ(fo4::avm2::to_number(Value::string("Infinity")), k_inf);
  EXPECT_EQ(fo4::avm2::to_number(Value::string("-Infinity")), -k_inf);
  EXPECT_TRUE(std::isnan(fo4::avm2::to_number(Value::string("12abc"))));
  EXPECT_TRUE(std::isnan(fo4::avm2::to_number(Value::string("abc"))));
  EXPECT_TRUE(std::isnan(fo4::avm2::to_number(Value::undefined())));
  EXPECT_EQ(fo4::avm2::to_number(Value::null()), 0.0);
}

// Detects: from_chars accepting inf/infinity or a doubled sign; such text must be NaN.
TEST(Avm2Value, RejectsNonEcmaSignedAndInfinityText) {
  EXPECT_TRUE(std::isnan(fo4::avm2::to_number(Value::string("inf"))));
  EXPECT_TRUE(std::isnan(fo4::avm2::to_number(Value::string("infinity"))));
  EXPECT_TRUE(std::isnan(fo4::avm2::to_number(Value::string("+-5"))));
  EXPECT_TRUE(std::isnan(fo4::avm2::to_number(Value::string("--5"))));
  EXPECT_EQ(fo4::avm2::to_number(Value::string(".5")), 0.5);
}

TEST(Avm2Value, RoundsOutOfRangeTextToInfinityOrZero) {
  const auto number = [](const std::string& text) { return fo4::avm2::to_number(Value::string(text)); };
  EXPECT_EQ(number("1e400"), k_inf);
  EXPECT_EQ(number("-1e400"), -k_inf);
  EXPECT_EQ(number("1" + std::string(400, '0')), k_inf);
  EXPECT_EQ(number("0." + std::string(400, '0') + "1"), 0.0);
  EXPECT_EQ(number("1e-400"), 0.0);
  EXPECT_FALSE(std::signbit(number("1e-400")));
  EXPECT_EQ(number("-1e-400"), 0.0);
  EXPECT_TRUE(std::signbit(number("-1e-400")));
  EXPECT_TRUE(std::isnan(number("1e400x")));
}

TEST(Avm2Value, FormatsNumbersWithoutATrailingZero) {
  EXPECT_EQ(fo4::avm2::to_string(Value::number(0.0)), "0");
  EXPECT_EQ(fo4::avm2::to_string(Value::number(-0.0)), "0");
  EXPECT_EQ(fo4::avm2::to_string(Value::number(1.0)), "1");
  EXPECT_EQ(fo4::avm2::to_string(Value::number(1.5)), "1.5");
  EXPECT_EQ(fo4::avm2::to_string(Value::number(-2.25)), "-2.25");
  EXPECT_EQ(fo4::avm2::to_string(Value::number(k_nan)), "NaN");
  EXPECT_EQ(fo4::avm2::to_string(Value::number(k_inf)), "Infinity");
  EXPECT_EQ(fo4::avm2::to_string(Value::int32(-7)), "-7");
  EXPECT_EQ(fo4::avm2::to_string(Value::uint32(7)), "7");
  EXPECT_EQ(fo4::avm2::to_string(Value::boolean(true)), "true");
  EXPECT_EQ(fo4::avm2::to_string(Value::undefined()), "undefined");
  EXPECT_EQ(fo4::avm2::to_string(Value::null()), "null");
}

TEST(Avm2Value, StrictEqualityKeepsNumericTypesTogether) {
  EXPECT_TRUE(fo4::avm2::strict_equals(Value::int32(1), Value::number(1.0)));
  EXPECT_TRUE(fo4::avm2::strict_equals(Value::uint32(1), Value::int32(1)));
  EXPECT_FALSE(fo4::avm2::strict_equals(Value::number(k_nan), Value::number(k_nan)));
  EXPECT_TRUE(fo4::avm2::strict_equals(Value::number(0.0), Value::number(-0.0)));
  EXPECT_TRUE(fo4::avm2::strict_equals(Value::undefined(), Value::undefined()));
  EXPECT_TRUE(fo4::avm2::strict_equals(Value::null(), Value::null()));
  EXPECT_FALSE(fo4::avm2::strict_equals(Value::undefined(), Value::null()));
  EXPECT_FALSE(fo4::avm2::strict_equals(Value::string("1"), Value::int32(1)));
  const auto object = std::make_shared<fo4::avm2::Object>();
  EXPECT_TRUE(fo4::avm2::strict_equals(Value::object(object), Value::object(object)));
  EXPECT_FALSE(fo4::avm2::strict_equals(Value::object(object),
                                        Value::object(std::make_shared<fo4::avm2::Object>())));
}

TEST(Avm2Value, LooseEqualityCoercesThePrimitiveSide) {
  EXPECT_TRUE(fo4::avm2::loose_equals(Value::string("1"), Value::int32(1)));
  EXPECT_TRUE(fo4::avm2::loose_equals(Value::boolean(true), Value::int32(1)));
  EXPECT_TRUE(fo4::avm2::loose_equals(Value::boolean(false), Value::string("0")));
  EXPECT_TRUE(fo4::avm2::loose_equals(Value::null(), Value::undefined()));
  EXPECT_FALSE(fo4::avm2::loose_equals(Value::null(), Value::int32(0)));
  EXPECT_FALSE(fo4::avm2::loose_equals(Value::undefined(), Value::int32(0)));
  EXPECT_FALSE(fo4::avm2::loose_equals(Value::number(k_nan), Value::number(k_nan)));
  EXPECT_TRUE(fo4::avm2::loose_equals(Value::string("a"), Value::string("a")));
  EXPECT_FALSE(fo4::avm2::loose_equals(Value::string("a"), Value::string("b")));
}

TEST(Avm2Value, RelationalOperatorsAreFalseOnNan) {
  EXPECT_TRUE(fo4::avm2::less_than(Value::int32(1), Value::int32(2)));
  EXPECT_FALSE(fo4::avm2::less_than(Value::int32(2), Value::int32(1)));
  EXPECT_TRUE(fo4::avm2::less_equals(Value::int32(2), Value::int32(2)));
  EXPECT_TRUE(fo4::avm2::greater_than(Value::number(2.5), Value::string("2")));
  EXPECT_TRUE(fo4::avm2::greater_equals(Value::string("b"), Value::string("a")));
  EXPECT_TRUE(fo4::avm2::less_than(Value::string("a"), Value::string("b")));
  EXPECT_FALSE(fo4::avm2::less_than(Value::string("b"), Value::string("a")));
  const double nan = k_nan;
  EXPECT_FALSE(fo4::avm2::less_than(Value::number(nan), Value::number(1.0)));
  EXPECT_FALSE(fo4::avm2::less_equals(Value::number(nan), Value::number(1.0)));
  EXPECT_FALSE(fo4::avm2::greater_than(Value::number(nan), Value::number(1.0)));
  EXPECT_FALSE(fo4::avm2::greater_equals(Value::number(nan), Value::number(1.0)));
}

TEST(Avm2Value, DefaultsObjectConversionsFromItsKind) {
  auto plain = std::make_shared<fo4::avm2::Object>();
  EXPECT_EQ(fo4::avm2::to_string(Value::object(plain)), "[object Object]");

  auto array = std::make_shared<ArrayObject>();
  array->elements().push_back(Value::int32(1));
  array->elements().push_back(Value::null());
  array->elements().push_back(Value::string("x"));
  EXPECT_EQ(fo4::avm2::to_string(Value::object(array)), "1,,x");
  EXPECT_TRUE(std::isnan(fo4::avm2::to_primitive(Value::object(array), PrimitiveHint::Number).as_number()));

  auto error = std::make_shared<ErrorObject>("TypeError", "boom");
  EXPECT_EQ(fo4::avm2::to_string(Value::object(error)), "TypeError: boom");
  auto bare_error = std::make_shared<ErrorObject>("Error", "");
  EXPECT_EQ(fo4::avm2::to_string(Value::object(bare_error)), "Error");

  auto function = std::make_shared<FunctionObject>("tick", nullptr, 0xFFFFFFFFu);
  EXPECT_EQ(fo4::avm2::to_string(Value::object(function)), "function tick() {}");
  EXPECT_EQ(fo4::avm2::typeof_name(Value::object(function)), "function");
  EXPECT_EQ(fo4::avm2::typeof_name(Value::object(plain)), "object");
  EXPECT_EQ(fo4::avm2::typeof_name(Value::undefined()), "undefined");
  EXPECT_EQ(fo4::avm2::typeof_name(Value::null()), "object");
  EXPECT_EQ(fo4::avm2::typeof_name(Value::number(1.0)), "number");
}

}  // namespace
} // namespace test_avm2_value

namespace test_avm2_types {
namespace {

namespace abc = fo4::abc;

using fo4::avm2::ExecutionResult;
using fo4::avm2::Interpreter;
using fo4::avm2::InterpreterLimits;
using fo4::avm2::InterpreterStatus;
using fo4::avm2::Multiname;
using fo4::avm2::MultinameKind;
using fo4::avm2::Namespace;
using fo4::avm2::NamespaceKind;
using fo4::avm2::Runtime;
using fo4::avm2::Value;

TEST(Avm2Interpreter, ClassObjectIsAnInstanceOfClassSoAsClassKeepsIt) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t object_name = script.multiname("Object");
  const std::uint32_t class_name = script.multiname("Class");
  code.getlex(object_name);
  code.getlex(class_name);
  code.op(0x87);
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
  EXPECT_EQ(result.value.as_object()->kind(), fo4::avm2::ObjectKind::Class);
}

TEST(Avm2Interpreter, ClassObjectIsNotAFunction) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t object_name = script.multiname("Object");
  const std::uint32_t function_name = script.multiname("Function");
  code.getlex(object_name);
  code.getlex(function_name);
  code.op(0xB3);
  code.returnvalue();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = script.finish(method);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_boolean());
  EXPECT_FALSE(result.value.as_boolean());
}

void push_five(avm2_test::ScriptBuilder&, avm2_test::CodeBuilder& code) { code.pushbyte(5); }

void push_minus_one(avm2_test::ScriptBuilder&, avm2_test::CodeBuilder& code) { code.pushbyte(-1); }

void push_a(avm2_test::ScriptBuilder& script, avm2_test::CodeBuilder& code) {
  code.pushstring(script.string_of("a"));
}

void push_true(avm2_test::ScriptBuilder&, avm2_test::CodeBuilder& code) { code.pushtrue(); }

void push_null(avm2_test::ScriptBuilder&, avm2_test::CodeBuilder& code) { code.pushnull(); }

void push_five_and_a_half(avm2_test::ScriptBuilder& script, avm2_test::CodeBuilder& code) {
  code.pushdouble(script.add_double(5.5));
}

ExecutionResult run_type_op(void (*push)(avm2_test::ScriptBuilder&, avm2_test::CodeBuilder&),
                            const char* type_name, std::uint8_t opcode) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  push(script, code);
  code.getlex(script.multiname(type_name));
  code.op(opcode);
  code.returnvalue();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = script.finish(method);
  Runtime runtime;
  if (!runtime.add_file(file).ok() || !runtime.link().ok()) {
    ExecutionResult failure;
    failure.message = "runtime did not link";
    return failure;
  }
  Interpreter interpreter(runtime);
  return interpreter.run_script(0);
}

void expect_is(void (*push)(avm2_test::ScriptBuilder&, avm2_test::CodeBuilder&),
               const char* type_name, bool expected) {
  const ExecutionResult result = run_type_op(push, type_name, 0xB3);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_boolean());
  EXPECT_EQ(result.value.as_boolean(), expected) << type_name;
}

TEST(Avm2Interpreter, PrimitivesAreInstancesOfTheirOwnClasses) {
  expect_is(push_five, "Number", true);
  expect_is(push_five, "int", true);
  expect_is(push_five, "uint", true);
  expect_is(push_five, "Object", true);
  expect_is(push_a, "String", true);
  expect_is(push_true, "Boolean", true);
  expect_is(push_minus_one, "uint", false);
  expect_is(push_five_and_a_half, "int", false);
  expect_is(push_five_and_a_half, "Number", true);
  expect_is(push_null, "Object", false);
}

TEST(Avm2Interpreter, AsKeepsAPrimitiveOfItsOwnType) {
  const ExecutionResult number = run_type_op(push_five, "Number", 0x87);
  ASSERT_TRUE(number.ok()) << number.message;
  ASSERT_TRUE(number.value.is_int32());
  EXPECT_EQ(number.value.as_int32(), 5);
  const ExecutionResult text = run_type_op(push_a, "String", 0x87);
  ASSERT_TRUE(text.ok()) << text.message;
  ASSERT_TRUE(text.value.is_string());
  EXPECT_EQ(text.value.as_string(), "a");
}

}  // namespace
} // namespace test_avm2_types

namespace test_avm2_object {
namespace {

using fo4::avm2::Class;
using fo4::avm2::Key;
using fo4::avm2::LookupKind;
using fo4::avm2::Multiname;
using fo4::avm2::MultinameKind;
using fo4::avm2::Namespace;
using fo4::avm2::NamespaceKind;
using fo4::avm2::Object;
using fo4::avm2::PropertyLookup;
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

std::shared_ptr<fo4::avm2::FunctionObject> function_named(std::string name) {
  return std::make_shared<fo4::avm2::FunctionObject>(std::move(name), nullptr,
                                                      fo4::avm2::kNoMethod);
}

Trait slot_trait(std::string name, std::uint32_t slot_id, bool is_const = false) {
  Trait trait;
  trait.multiname = qname(std::move(name));
  trait.kind = is_const ? TraitKind::Const : TraitKind::Slot;
  trait.slot_id = slot_id;
  return trait;
}

Trait method_trait(std::string name, std::string function_name) {
  Trait trait;
  trait.multiname = qname(std::move(name));
  trait.kind = TraitKind::Method;
  trait.function = function_named(std::move(function_name));
  return trait;
}

Trait accessor_trait(std::string name, bool getter, std::string function_name) {
  Trait trait;
  trait.multiname = qname(std::move(name));
  trait.kind = getter ? TraitKind::Getter : TraitKind::Setter;
  trait.function = function_named(std::move(function_name));
  return trait;
}

struct Hierarchy {
  Class base;
  Class derived;
  Class interface_class;

  Hierarchy() {
    interface_class.name = "IThing";
    interface_class.is_interface = true;

    base.name = "Base";
    base.interfaces.push_back(&interface_class);
    base.instance_traits.push_back(slot_trait("x", 0));
    base.instance_traits.push_back(slot_trait("k", 1, true));
    base.instance_traits.push_back(method_trait("foo", "Base::foo"));
    Trait secret;
    secret.multiname = qname("secret", "Base", NamespaceKind::Private);
    secret.kind = TraitKind::Slot;
    secret.slot_id = 2;
    base.instance_traits.push_back(secret);
    base.slot_count = base.compute_slot_count();

    derived.name = "Derived";
    derived.super = &base;
    derived.slot_count = derived.compute_slot_count();
    derived.instance_traits.push_back(slot_trait("y", 3));
    derived.instance_traits.push_back(method_trait("foo", "Derived::foo"));
    derived.instance_traits.push_back(accessor_trait("value", true, "Derived::get_value"));
    derived.instance_traits.push_back(accessor_trait("value", false, "Derived::set_value"));
    derived.slot_count = derived.compute_slot_count();
  }
};

TEST(Avm2Class, CountsSlotsOverTheChain) {
  Hierarchy hierarchy;
  EXPECT_EQ(hierarchy.base.compute_slot_count(), 3u);
  EXPECT_EQ(hierarchy.derived.compute_slot_count(), 4u);
  EXPECT_TRUE(hierarchy.derived.is_subclass_of(&hierarchy.base));
  EXPECT_TRUE(hierarchy.derived.implements_interface(&hierarchy.interface_class));
  EXPECT_FALSE(hierarchy.base.is_subclass_of(&hierarchy.derived));
}

TEST(Avm2Class, ResolvesDeclarationsFromMostDerivedClass) {
  Hierarchy hierarchy;
  const Trait* foo = hierarchy.derived.resolve_instance_trait(qname("foo"));
  ASSERT_NE(foo, nullptr);
  EXPECT_EQ(foo->function->name(), "Derived::foo");
  const Trait* inherited = hierarchy.derived.resolve_instance_trait(qname("x"));
  ASSERT_NE(inherited, nullptr);
  EXPECT_EQ(inherited->slot_id, 0u);
  EXPECT_EQ(hierarchy.derived.find_slot_trait(0), inherited);
  EXPECT_NE(hierarchy.derived.find_slot_trait(3), nullptr);
  EXPECT_EQ(hierarchy.derived.find_slot_trait(9), nullptr);
}

TEST(Avm2Class, MatchesTraitNamespacesAndKinds) {
  Hierarchy hierarchy;
  EXPECT_NE(hierarchy.base.resolve_instance_trait(
                qname("secret", "Base", NamespaceKind::Private)),
            nullptr);
  EXPECT_EQ(hierarchy.base.resolve_instance_trait(qname("secret")), nullptr);
  EXPECT_EQ(hierarchy.base.resolve_instance_trait(qname("secret", "Other",
                                                        NamespaceKind::Private)),
            nullptr);

  const Trait* accessor = hierarchy.derived.resolve_instance_trait(qname("value"));
  ASSERT_NE(accessor, nullptr);
  EXPECT_EQ(accessor->kind, TraitKind::Getter);
}

TEST(Avm2Object, ReadsAndWritesSlotTraits) {
  Hierarchy hierarchy;
  Object object;
  object.set_instance_class(&hierarchy.derived);
  object.resize_slots(hierarchy.derived.slot_count);

  Value value;
  EXPECT_TRUE(object.read_value(qname("x"), value));
  EXPECT_TRUE(value.is_undefined());
  EXPECT_TRUE(object.write_value(qname("x"), Value::int32(7)));
  ASSERT_TRUE(object.read_value(qname("x"), value));
  EXPECT_EQ(value.as_int32(), 7);

  EXPECT_TRUE(object.write_value(qname("y"), Value::string("hello")));
  ASSERT_TRUE(object.read_value(qname("y"), value));
  EXPECT_EQ(value.as_string(), "hello");

  EXPECT_FALSE(object.write_value(qname("k"), Value::int32(1))) << "const traits refuse writes";
}

TEST(Avm2Object, ReportsMethodAndAccessorLookups) {
  Hierarchy hierarchy;
  Object object;
  object.set_instance_class(&hierarchy.derived);
  object.resize_slots(hierarchy.derived.slot_count);

  const PropertyLookup method = object.lookup(qname("foo"));
  EXPECT_EQ(method.kind, LookupKind::Method);
  ASSERT_NE(method.trait, nullptr);
  EXPECT_EQ(method.trait->function->name(), "Derived::foo");
  Value ignored;
  EXPECT_FALSE(object.read_value(qname("foo"), ignored));

  const PropertyLookup accessor = object.lookup(qname("value"));
  EXPECT_EQ(accessor.kind, LookupKind::Accessor);
  ASSERT_TRUE(accessor.getter != nullptr);
  ASSERT_TRUE(accessor.setter != nullptr);
  EXPECT_EQ(accessor.getter->name(), "Derived::get_value");
  EXPECT_EQ(accessor.setter->name(), "Derived::set_value");
  Value accessor_ignored;
  EXPECT_FALSE(object.read_value(qname("value"), accessor_ignored));
  EXPECT_FALSE(object.write_value(qname("value"), Value::int32(1)));
}

TEST(Avm2Object, KeepsDynamicPropertiesSeparate) {
  Object object;
  EXPECT_FALSE(object.has_property(qname("dyn")));
  EXPECT_TRUE(object.write_value(qname("dyn"), Value::boolean(true)));
  EXPECT_TRUE(object.has_property(qname("dyn")));
  Value value;
  ASSERT_TRUE(object.read_value(qname("dyn"), value));
  EXPECT_TRUE(value.as_boolean());
  EXPECT_TRUE(object.delete_property(qname("dyn")));
  EXPECT_FALSE(object.has_property(qname("dyn")));
  EXPECT_TRUE(object.delete_property(qname("dyn"))) << "deleting a missing name succeeds";
}

TEST(Avm2Object, RefusesMissingWritesOnANonDynamicObject) {
  Object object;
  object.set_dynamic(false);
  EXPECT_FALSE(object.write_value(qname("dyn"), Value::int32(1)));
  EXPECT_FALSE(object.has_property(qname("dyn")));
}

TEST(Avm2Object, WalksThePrototypeChain) {
  auto parent = std::make_shared<Object>();
  auto child = std::make_shared<Object>();
  child->set_prototype(parent);
  ASSERT_TRUE(parent->write_value(qname("inherited"), Value::int32(3)));

  Value value;
  ASSERT_TRUE(child->read_value(qname("inherited"), value));
  EXPECT_EQ(value.as_int32(), 3);

  EXPECT_TRUE(child->write_value(qname("inherited"), Value::int32(4)));
  ASSERT_TRUE(parent->read_value(qname("inherited"), value));
  EXPECT_EQ(value.as_int32(), 4) << "an inherited value property must update where it lives";

  ASSERT_TRUE(child->write_value(qname("own"), Value::int32(5)));
  EXPECT_TRUE(parent->has_property(qname("own")) == false);
}

TEST(Avm2Name, RendersNamespacesAndMatchesSets) {
  EXPECT_EQ(fo4::avm2::render_multiname(qname("x")), "x");
  EXPECT_EQ(fo4::avm2::render_multiname(qname("Sprite", "flash.display")),
            "flash.display::Sprite");
  EXPECT_EQ(fo4::avm2::render_multiname(qname("secret", "Base", NamespaceKind::Private)),
            "private:Base::secret");

  Multiname set;
  set.kind = MultinameKind::QNameSet;
  set.name = "thing";
  set.namespaces.push_back(Namespace{NamespaceKind::Package, ""});
  set.namespaces.push_back(Namespace{NamespaceKind::Private, "Base"});
  EXPECT_TRUE(fo4::avm2::key_matches(set, Key{qname("").namespaces.front(), "thing"}));
  EXPECT_TRUE(fo4::avm2::key_matches(set, Key{Namespace{NamespaceKind::Private, "Base"},
                                              "thing"}));
  EXPECT_FALSE(fo4::avm2::key_matches(set, Key{Namespace{NamespaceKind::Private, "Other"},
                                               "thing"}));

  Multiname runtime_namespace = qname("thing");
  runtime_namespace.kind = MultinameKind::RuntimeNamespace;
  runtime_namespace.namespaces.clear();
  EXPECT_TRUE(fo4::avm2::key_matches(runtime_namespace,
                                     Key{Namespace{NamespaceKind::Private, "Any"}, "thing"}));
  EXPECT_FALSE(fo4::avm2::key_matches(runtime_namespace,
                                      Key{Namespace{NamespaceKind::Private, "Any"}, "other"}));
}

}  // namespace
} // namespace test_avm2_object

namespace test_avm2_scope_depth {
namespace {

namespace abc = fo4::abc;

using fo4::avm2::ExecutionResult;
using fo4::avm2::Interpreter;
using fo4::avm2::InterpreterStatus;
using fo4::avm2::Runtime;

ExecutionResult run_two_scope_pushes(std::uint32_t max_scope_depth) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.getglobalscope();
  code.pushscope();
  code.getglobalscope();
  code.pushscope();
  code.returnvoid();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = script.finish(method);
  file.bodies[0].max_scope_depth = max_scope_depth;
  Runtime runtime;
  EXPECT_TRUE(runtime.add_file(file).ok());
  EXPECT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  return interpreter.run_script(0);
}

ExecutionResult run_closure_reading_outer_scope(std::uint32_t outer_index) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t value = script.multiname("value");
  avm2_test::CodeBuilder function_code;
  function_code.pushstring(script.string_of("value"));
  function_code.pushbyte(5);
  function_code.newobject(1);
  function_code.pushscope();
  function_code.op_u30(0x67, outer_index);
  function_code.getproperty(value);
  function_code.returnvalue();
  const std::uint32_t function_method = script.method("read", function_code.bytes(), 1);
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("value"));
  code.pushbyte(7);
  code.newobject(1);
  code.pushscope();
  code.newfunction(function_method);
  code.pushnull();
  code.call(0);
  code.returnvalue();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = script.finish(method);
  Runtime runtime;
  EXPECT_TRUE(runtime.add_file(file).ok());
  EXPECT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  return interpreter.run_script(0);
}

}  // namespace

TEST(Avm2ScopeDepth, PushscopeRunsWhileTheDepthStaysWithinMaxScopeDepth) {
  const ExecutionResult result = run_two_scope_pushes(2);
  ASSERT_TRUE(result.ok()) << fo4::avm2::interpreter_status_name(result.status) << ": "
                           << result.message;
}

TEST(Avm2ScopeDepth, PushscopePastMaxScopeDepthRaisesAnErrorInsteadOfGrowing) {
  const ExecutionResult result = run_two_scope_pushes(1);
  EXPECT_EQ(result.status, InterpreterStatus::ScopeDepthExceeded);
}

TEST(Avm2OuterScope, GetouterscopeReadsTheScopeCapturedByNewfunction) {
  const ExecutionResult result = run_closure_reading_outer_scope(1);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 7);
}

TEST(Avm2OuterScope, GetouterscopeIgnoresTheScopesPushedInsideTheClosure) {
  const ExecutionResult result = run_closure_reading_outer_scope(2);
  EXPECT_EQ(result.status, InterpreterStatus::ScopeUnderflow);
  EXPECT_NE(result.message.find("getouterscope"), std::string::npos) << result.message;
}

TEST(Avm2OuterScope, GetouterscopeRefusesAnIndexPastTheCapturedScope) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder function_code;
  function_code.op_u30(0x67, 1);
  function_code.returnvalue();
  const std::uint32_t function_method = script.method("read", function_code.bytes(), 1);
  avm2_test::CodeBuilder code;
  code.newfunction(function_method);
  code.pushnull();
  code.call(0);
  code.returnvalue();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = script.finish(method);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  EXPECT_EQ(result.status, InterpreterStatus::ScopeUnderflow);
  EXPECT_NE(result.message.find("getouterscope"), std::string::npos) << result.message;
}

TEST(Avm2OuterScope, GetouterscopeRefusesAMethodWithoutACapturedScope) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.op_u30(0x67, 0);
  code.returnvalue();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = script.finish(method);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult result = interpreter.run_script(0);
  EXPECT_EQ(result.status, InterpreterStatus::NotImplemented);
  EXPECT_NE(result.message.find("getouterscope"), std::string::npos) << result.message;
}
} // namespace test_avm2_scope_depth
