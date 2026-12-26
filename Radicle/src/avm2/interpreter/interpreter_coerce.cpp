#include <fo4/avm2/runtime.hpp>
#include "../interpreter_internal.hpp"
#include <fo4/avm2/value.hpp>
#include <fo4/avm2/events.hpp>
#include <cmath>
#include <memory>
#include <string>
#include "../native_internal.hpp"
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>
#include <bit>

namespace fo4::avm2 {

using namespace detail;

bool Interpreter::is_instance_of(const Value& value, const Value& type) const {
  if (!type.is_object() || type.as_object()->kind() != ObjectKind::Class) {
    return false;
  }
  const Class* target = static_cast<const ClassObject&>(*type.as_object()).represented_class();
  if (target == nullptr || value.is_nullish()) {
    return false;
  }
  const std::string& name = target->name;
  if (name == "Object") {
    return true;
  }
  if (value.is_string()) {
    return name == "String";
  }
  if (value.is_boolean()) {
    return name == "Boolean";
  }
  if (value.is_number_like()) {
    if (name == "Number") {
      return true;
    }
    const double number = to_number(value);
    const bool integral = std::floor(number) == number;
    if (name == "int") {
      return integral && number >= -2147483648.0 && number <= 2147483647.0;
    }
    return name == "uint" && integral && number >= 0.0 && number <= 4294967295.0;
  }
  if (!value.is_object()) {
    return false;
  }
  const ObjectKind kind = value.as_object()->kind();
  if ((kind == ObjectKind::Class && name == "Class") ||
      (kind == ObjectKind::Function && name == "Function")) {
    return true;
  }
  const Class* value_class = value.as_object()->instance_class();
  if (value_class == nullptr) {
    return false;
  }
  return value_class->is_subclass_of(target) || value_class->implements_interface(target);
}

InterpreterStatus Interpreter::coerce_value(const Multiname& multiname, Value& value,
                                            std::string& message) {
  const std::string name = property_text(multiname);
  if (name == "*" || name == "Object") {
    return InterpreterStatus::Ok;
  }
  if (name == "int") {
    value = Value::int32(to_int32(value));
    return InterpreterStatus::Ok;
  }
  if (name == "uint") {
    value = Value::uint32(to_uint32(value));
    return InterpreterStatus::Ok;
  }
  if (name == "Number" || name == "double") {
    value = Value::number(to_number(value));
    return InterpreterStatus::Ok;
  }
  if (name == "Boolean") {
    value = Value::boolean(to_boolean(value));
    return InterpreterStatus::Ok;
  }
  if (name == "String") {
    value = value.is_nullish() ? Value::null() : Value::string(to_string(value));
    return InterpreterStatus::Ok;
  }
  if (name.find("Vector.<") == 0 || name.find("__AS3__.vec::Vector") == 0) {
    return InterpreterStatus::Ok;
  }
  const Class* target = runtime_.find_class(multiname);
  if (target == nullptr) {
    message = "cannot resolve the type " + name;
    return InterpreterStatus::TypeError;
  }
  if (value.is_nullish()) {
    value = Value::null();
    return InterpreterStatus::Ok;
  }
  if (!value.is_object()) {
    message = std::string{"cannot coerce "} + value_kind_name(value.kind()) + " to " + name;
    return InterpreterStatus::TypeError;
  }
  const Class* value_class = value.as_object()->instance_class();
  if (value_class != nullptr &&
      (value_class->is_subclass_of(target) || value_class->implements_interface(target))) {
    return InterpreterStatus::Ok;
  }
  if (value.as_object()->kind() == ObjectKind::Xml && (name == "XML" || name == "XMLList")) {
    const auto& source = static_cast<const XmlObject&>(*value.as_object());
    if (name == "XML" && source.nodes().size() != 1) {
      message = "an XMLList of " + std::to_string(source.nodes().size()) +
                " nodes does not convert to XML";
      return InterpreterStatus::TypeError;
    }
    value = Value::object(std::make_shared<XmlObject>(const_cast<Class*>(target), source.nodes(),
                                                      name == "XMLList"));
    return InterpreterStatus::Ok;
  }
  const ObjectKind kind = value.as_object()->kind();
  if ((kind == ObjectKind::Class && name == "Class") ||
      (kind == ObjectKind::Function && name == "Function")) {
    return InterpreterStatus::Ok;
  }
  message = "value is not of type " + name;
  return InterpreterStatus::TypeError;
}

}

namespace fo4::avm2::detail {

std::string escape_xml_markup(const std::string& text, bool attribute) {
  std::string escaped;
  escaped.reserve(text.size());
  for (const char character : text) {
    switch (character) {
      case '&':
        escaped += "&amp;";
        break;
      case '<':
        escaped += "&lt;";
        break;
      case '>':
        escaped += "&gt;";
        break;
      case '"':
        escaped += attribute ? "&quot;" : "\"";
        break;
      default:
        escaped.push_back(character);
        break;
    }
  }
  return escaped;
}

}

// --- Merged from interpreter/interpreter_support.cpp ---
namespace fo4::avm2 {

namespace {

const Class* find_builtin(const Runtime& runtime, std::string_view name) {
  return runtime.find_class(name);
}

}

Multiname builtin_name(std::string_view name) {
  Multiname multiname;
  multiname.kind = MultinameKind::QName;
  multiname.name = std::string{name};
  multiname.namespaces.push_back(Namespace{});
  return multiname;
}

Value native_self(const Value& self) {
  if (self.is_object() && self.as_object()->has_primitive()) {
    return self.as_object()->primitive();
  }
  return self;
}

Value argument_at(const std::vector<Value>& arguments, std::size_t index) {
  return index < arguments.size() ? arguments[index] : Value::undefined();
}

ExecutionResult native_value(Value value) {
  ExecutionResult result;
  result.value = std::move(value);
  return result;
}

ExecutionResult Interpreter::call_function(const FunctionObject& function, Value this_value,
                                           std::vector<Value> arguments, std::size_t depth) {
  return invoke(function, std::move(this_value), std::move(arguments), {}, depth);
}

void Interpreter::record_handler_failure(const ExecutionResult& result) {
  if (result.ok()) {
    return;
  }
  if (handler_failures_.count == 0) {
    handler_failures_.first_message = result.message.empty()
                                          ? std::string{interpreter_status_name(result.status)}
                                          : result.message;
  }
  ++handler_failures_.count;
}

ExecutionResult Interpreter::prepare_class(Class& klass, std::size_t depth) {
  return ensure_class_initialized(klass, depth);
}

ExecutionResult Interpreter::read_property(Object& object, const Multiname& multiname,
                                           std::size_t depth) {
  Frame frame;
  const std::shared_ptr<Object>& global = runtime_.global_object_shared();
  if (global != nullptr) {
    frame.scopes.push_back(global);
  }
  const std::shared_ptr<Object> owner = detail::owner_of(object);
  if (owner == nullptr) {
    return fail(InterpreterStatus::InvalidArgument,
                "the receiver of a property read must be owned by a shared_ptr");
  }
  return get_property(frame, owner, multiname, depth);
}

ExecutionResult Interpreter::write_property(Object& object, const Multiname& multiname,
                                            const Value& value, std::size_t depth) {
  Frame frame;
  const std::shared_ptr<Object>& global = runtime_.global_object_shared();
  if (global != nullptr) {
    frame.scopes.push_back(global);
  }
  const std::shared_ptr<Object> owner = detail::owner_of(object);
  if (owner == nullptr) {
    return fail(InterpreterStatus::InvalidArgument,
                "the receiver of a property write must be owned by a shared_ptr");
  }
  return set_property(frame, owner, multiname, value, false, depth);
}

std::shared_ptr<Object> Interpreter::make_instance(Class& klass) {
  auto instance = std::make_shared<Object>();
  instance->set_instance_class(&klass);
  klass.apply_slot_defaults(*instance);
  if (klass.prototype_object != nullptr) {
    instance->set_prototype(klass.prototype_object);
  }
  if (const Class* object_class = find_builtin(runtime_, "Object")) {
    if (&klass != object_class && instance->prototype() == nullptr &&
        object_class->prototype_object != nullptr) {
      instance->set_prototype(object_class->prototype_object);
    }
  }
  return instance;
}

std::shared_ptr<ArrayObject> Interpreter::make_array(std::vector<Value> elements) {
  auto array = std::make_shared<ArrayObject>();
  array->elements() = std::move(elements);
  if (const Class* array_class = find_builtin(runtime_, "Array")) {
    array->set_instance_class(const_cast<Class*>(array_class));
  }
  return array;
}

ExecutionResult Interpreter::coerce_to_class(const Class& target, Value& value,
                                              std::string& message) {
  const InterpreterStatus status = coerce_value(target.name_multiname, value, message);
  if (status != InterpreterStatus::Ok) {
    ExecutionResult failure;
    failure.status = status;
    failure.message = std::move(message);
    return failure;
  }
  return ExecutionResult{};
}

std::shared_ptr<ArrayObject> make_array_value(Interpreter& interpreter,
                                              std::vector<Value> elements) {
  return interpreter.make_array(std::move(elements));
}

Value Interpreter::box(const Value& value) {
  const char* class_name = nullptr;
  switch (value.kind()) {
    case ValueKind::String:
      class_name = "String";
      break;
    case ValueKind::Boolean:
      class_name = "Boolean";
      break;
    case ValueKind::Int32:
      class_name = "int";
      break;
    case ValueKind::UInt32:
      class_name = "uint";
      break;
    case ValueKind::Number:
      class_name = "Number";
      break;
    default:
      return value;
  }
  const Class* klass = find_builtin(runtime_, class_name);
  if (klass == nullptr) {
    return value;
  }
  auto instance = std::make_shared<Object>();
  instance->set_instance_class(const_cast<Class*>(klass));
  instance->set_primitive(value);
  if (klass->prototype_object != nullptr) {
    instance->set_prototype(klass->prototype_object);
  }
  return Value::object(std::move(instance));
}

Value Interpreter::unbox(const Value& value) {
  if (value.is_object() && value.as_object()->has_primitive()) {
    return value.as_object()->primitive();
  }
  return value;
}

void Interpreter::prepare_plain_object(Object& object) {
  if (object.instance_class() != nullptr || object.class_scope() != nullptr) {
    return;
  }
  const Class* object_class = find_builtin(runtime_, "Object");
  if (object_class == nullptr) {
    return;
  }
  object.set_instance_class(const_cast<Class*>(object_class));
  if (object_class->prototype_object != nullptr) {
    object.set_prototype(object_class->prototype_object);
  }
}

double Interpreter::next_random() {
  random_state_ ^= random_state_ >> 12;
  random_state_ ^= random_state_ << 25;
  random_state_ ^= random_state_ >> 27;
  const std::uint64_t value = random_state_ * 0x2545F4914F6CDD1DULL;
  return static_cast<double>(value >> 11) / 9007199254740992.0;
}

Value Interpreter::global_this() {
  Object* global = runtime_.global_object();
  return global == nullptr ? Value::undefined() : Value::object(runtime_.global_object_shared());
}

ExecutionResult Interpreter::call_class(const ClassObject& class_object,
                                        const std::vector<Value>& arguments, std::size_t depth) {
  Class* klass = class_object.represented_class();
  if (klass == nullptr) {
    return fail(InterpreterStatus::CannotCall, "class object has no class");
  }
  if (klass->native_constructor != 0) {
    const Value class_self =
        klass->class_object == nullptr ? Value::undefined() : Value::object(klass->class_object);
    return call_native_id(klass->native_constructor, class_self, arguments, depth);
  }
  if (klass->external) {
    if (limits_.lenient_builtins) {
      return ExecutionResult{};
    }
    return fail(InterpreterStatus::CannotCall, "class " + klass->name + " is not defined");
  }
  Value value = arguments.empty() ? Value::undefined() : arguments[0];
  if (klass->super != nullptr && klass->super->name == "__AS3__.vec::Vector" && value.is_object() &&
      value.as_object()->kind() == ObjectKind::Array) {
    const auto& source = static_cast<const ArrayObject&>(*value.as_object());
    auto vector = std::make_shared<ArrayObject>();
    vector->set_instance_class(klass);
    vector->set_element_class(klass->vector_element);
    if (klass->prototype_object != nullptr) {
      vector->set_prototype(klass->prototype_object);
    }
    for (Value element : source.elements()) {
      if (klass->vector_element != nullptr) {
        std::string element_message;
        ExecutionResult coerced = coerce_to_class(*klass->vector_element, element, element_message);
        if (!coerced.ok()) {
          return coerced;
        }
      }
      vector->elements().push_back(std::move(element));
    }
    ExecutionResult result;
    result.value = Value::object(std::move(vector));
    return result;
  }
  std::string message;
  const InterpreterStatus status = coerce_value(klass->name_multiname, value, message);
  if (status != InterpreterStatus::Ok) {
    return fail(status, std::move(message));
  }
  ExecutionResult result;
  result.value = std::move(value);
  return result;
}

ExecutionResult Interpreter::call_native_id(std::uint32_t native_id, const Value& self,
                                            const std::vector<Value>& arguments,
                                            std::size_t depth, std::string_view native_name) {
  const auto id = static_cast<native::Id>(native_id);
  ExecutionResult result;
  if (try_object_native(*this, id, self, arguments, depth, result)) {
    return result;
  }
  if (try_function_native(*this, id, self, arguments, depth, result)) {
    return result;
  }
  if (try_primitive_native(*this, id, self, arguments, depth, result)) {
    return result;
  }
  if (try_math_native(*this, id, self, arguments, depth, result)) {
    return result;
  }
  if (try_top_native(*this, id, self, arguments, depth, result)) {
    return result;
  }
  if (try_string_native(*this, id, self, arguments, depth, result)) {
    return result;
  }
  if (try_array_native(*this, id, self, arguments, depth, result)) {
    return result;
  }
  if (try_error_native(*this, id, self, arguments, depth, result)) {
    return result;
  }
  if (try_display_native(*this, id, self, arguments, depth, result)) {
    return result;
  }
  if (try_event_native(*this, id, self, arguments, depth, result)) {
    return result;
  }
  if (try_text_native(*this, id, self, arguments, depth, result)) {
    return result;
  }
  if (try_net_native(*this, id, self, arguments, depth, result)) {
    return result;
  }
  if (try_shared_native(*this, id, self, arguments, depth, result)) {
    return result;
  }
  if (try_system_native(*this, id, self, arguments, depth, result)) {
    return result;
  }
  if (try_bytearray_native(*this, id, self, arguments, depth, result)) {
    return result;
  }
  if (try_regexp_native(*this, id, self, arguments, depth, result)) {
    return result;
  }
  if (try_xml_native(*this, id, self, arguments, depth, result)) {
    return result;
  }
  if (try_compat_native(*this, id, self, arguments, depth, result)) {
    return result;
  }
  if (try_bgs_native(*this, id, native_name, arguments, result)) {
    return result;
  }
  ExecutionResult failure;
  failure.status = InterpreterStatus::NotImplemented;
  failure.message = "native " + std::to_string(native_id) + " is not bound";
  return failure;
}

}

// --- Merged from interpreter/interpreter_memory.cpp ---
namespace fo4::avm2 {

using namespace detail;

namespace {

std::size_t domain_width(std::uint8_t opcode) {
  switch (opcode) {
    case op::k_li8:
    case op::k_si8:
      return 1;
    case op::k_li16:
    case op::k_si16:
      return 2;
    case op::k_lf64:
    case op::k_sf64:
      return 8;
    default:
      return 4;
  }
}

InterpreterStatus check_domain_memory(ByteArrayObject* memory, const Value& address,
                                      std::size_t width, std::size_t& offset,
                                      std::string& message) {
  if (memory == nullptr) {
    message = "domain memory is not set on the current application domain";
    return InterpreterStatus::NullReference;
  }
  const std::uint64_t index = to_uint32(address);
  if (index + width > memory->length()) {
    message = "domain memory access of " + std::to_string(width) + " bytes at " +
              std::to_string(index) + " is outside the " + std::to_string(memory->length()) +
              " byte domain memory";
    return InterpreterStatus::InvalidArgument;
  }
  offset = static_cast<std::size_t>(index);
  return InterpreterStatus::Ok;
}

}

InterpreterStatus Interpreter::domain_memory_load(std::uint8_t opcode, const Value& address,
                                                  Value& value, std::string& message) {
  const std::size_t width = domain_width(opcode);
  std::size_t offset = 0;
  ByteArrayObject* memory = runtime_.current_domain()->domain_memory().get();
  const InterpreterStatus status = check_domain_memory(memory, address, width, offset, message);
  if (status != InterpreterStatus::Ok) {
    return status;
  }
  std::uint64_t bits = 0;
  for (std::size_t index = 0; index < width; ++index) {
    bits |= std::uint64_t{memory->byte_at(offset + index)} << (8 * index);
  }
  switch (opcode) {
    case op::k_lf32:
      value = Value::number(std::bit_cast<float>(static_cast<std::uint32_t>(bits)));
      break;
    case op::k_lf64:
      value = Value::number(std::bit_cast<double>(bits));
      break;
    default:
      value = Value::int32(static_cast<std::int32_t>(bits));
      break;
  }
  return InterpreterStatus::Ok;
}

InterpreterStatus Interpreter::domain_memory_store(std::uint8_t opcode, const Value& address,
                                                   const Value& value, std::string& message) {
  const std::size_t width = domain_width(opcode);
  std::size_t offset = 0;
  ByteArrayObject* memory = runtime_.current_domain()->domain_memory().get();
  const InterpreterStatus status = check_domain_memory(memory, address, width, offset, message);
  if (status != InterpreterStatus::Ok) {
    return status;
  }
  std::uint64_t bits = 0;
  switch (opcode) {
    case op::k_sf32:
      bits = std::bit_cast<std::uint32_t>(static_cast<float>(to_number(value)));
      break;
    case op::k_sf64:
      bits = std::bit_cast<std::uint64_t>(to_number(value));
      break;
    default:
      bits = static_cast<std::uint32_t>(to_int32(value));
      break;
  }
  for (std::size_t index = 0; index < width; ++index) {
    memory->set_byte_at(offset + index, static_cast<std::uint8_t>(bits >> (8 * index)));
  }
  return InterpreterStatus::Ok;
}

}
