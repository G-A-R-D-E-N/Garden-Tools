#include <fo4/avm2/runtime.hpp>

#include "../interpreter_internal.hpp"
#include "../native_internal.hpp"

#include <fo4/avm2/events.hpp>
#include <fo4/avm2/value.hpp>
#include <fo4/avm2/display.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace fo4::avm2 {

using namespace detail;

InterpreterStatus Interpreter::pop_runtime_operands(Frame& frame, std::size_t above,
                                                    const Multiname*& multiname,
                                                    std::string& message) {
  const std::size_t name_parts = multiname->has_fixed_name() ? 0u : 1u;
  const std::size_t namespace_parts = multiname->has_fixed_namespace() ? 0u : 1u;
  const std::size_t parts = name_parts + namespace_parts;
  if (frame.stack.size() < above + parts) {
    message = "runtime multiname operands are missing from the operand stack";
    return InterpreterStatus::StackUnderflow;
  }
  const std::size_t base = frame.stack.size() - above - parts;
  Multiname& resolved = frame.runtime_name;
  resolved = *multiname;
  if (name_parts == 1) {
    resolved.name = to_string(frame.stack[frame.stack.size() - above - 1]);
  }
  if (namespace_parts == 1) {
    resolved.kind = MultinameKind::QName;
    resolved.namespaces = {Namespace{NamespaceKind::Package, to_string(frame.stack[base])}};
  } else {
    resolved.kind = MultinameKind::QNameSet;
    const auto is_public = [](const Namespace& space) {
      return is_public_namespace(space.kind) && space.name.empty();
    };
    static_cast<void>(
        std::stable_partition(resolved.namespaces.begin(), resolved.namespaces.end(), is_public));
  }
  frame.stack.erase(frame.stack.begin() + static_cast<std::ptrdiff_t>(base),
                    frame.stack.begin() + static_cast<std::ptrdiff_t>(base + parts));
  multiname = &resolved;
  return InterpreterStatus::Ok;
}

namespace {

std::shared_ptr<FunctionObject> bind_method(Runtime& runtime, const std::shared_ptr<Object>& receiver,
                                            const FunctionObject& method) {
  std::weak_ptr<FunctionObject>& cached = receiver->bound_methods()[&method];
  if (std::shared_ptr<FunctionObject> existing = cached.lock()) {
    return existing;
  }
  auto bound =
      std::make_shared<FunctionObject>(method.name(), method.file(), method.method_index());
  bound->set_native_id(method.native_id());
  bound->set_owner_class(method.owner_class());
  bound->set_instance_class(method.instance_class());
  bound->bind_receiver(receiver);
  runtime.track_function(bound);
  cached = bound;
  return bound;
}

bool is_timer_class(const Class* klass) noexcept {
  for (const Class* cursor = klass; cursor != nullptr; cursor = cursor->super) {
    if (cursor->name == "flash.utils::Timer") {
      return true;
    }
  }
  return false;
}

void set_own_value(Object& object, std::string_view name, Value value) {
  Property& property = object.define_own_property(primary_key(builtin_name(name)));
  property.kind = PropertyKind::Value;
  property.value = std::move(value);
}

}

ExecutionResult Interpreter::get_property(Frame& frame, const std::shared_ptr<Object>& owner,
                                          const Multiname& multiname, std::size_t depth) {
  (void)frame;
  Object& object = *owner;
  if (object.has_primitive() && object.primitive().is_string() && multiname.has_fixed_name()) {
    const std::string& text = object.primitive().as_string();
    if (multiname.name == "length") {
      ExecutionResult result;
      result.value = Value::number(static_cast<double>(utf16_from_utf8(text).size()));
      return result;
    }
    bool numeric = !multiname.name.empty();
    for (const char character : multiname.name) {
      numeric = numeric && character >= '0' && character <= '9';
    }
    if (numeric && multiname.name.size() <= 10) {
      const std::size_t index = static_cast<std::size_t>(std::stoul(multiname.name));
      const std::u16string units = utf16_from_utf8(text);
      ExecutionResult result;
      result.value = index < units.size()
                         ? Value::string(utf8_from_utf16(units.substr(index, 1)))
                         : Value::undefined();
      return result;
    }
  }
  Value out;
  bool handled = false;
  std::string message;
  const InterpreterStatus array_status =
      array_property(object, multiname, false, out, handled, message);
  if (array_status != InterpreterStatus::Ok) {
    return fail(array_status, std::move(message));
  }
  if (handled) {
    ExecutionResult result;
    result.value = std::move(out);
    return result;
  }
  if (is_timer_class(object.instance_class()) && multiname.has_fixed_name()) {
    auto& timer = static_cast<TimerObject&>(object);
    if (multiname.name == "delay") {
      ExecutionResult result;
      result.value = Value::number(timer.delay());
      return result;
    }
    if (multiname.name == "repeatCount") {
      ExecutionResult result;
      result.value = Value::int32(timer.repeat_count());
      return result;
    }
    if (multiname.name == "currentCount") {
      ExecutionResult result;
      result.value = Value::int32(timer.current_count());
      return result;
    }
    if (multiname.name == "running") {
      ExecutionResult result;
      result.value = Value::boolean(timer.running());
      return result;
    }
  }
  const PropertyLookup lookup = object.lookup(multiname);
  const bool declared_in_abc =
      lookup.found() && lookup.owner != nullptr && lookup.owner->file != nullptr;
  if (object.kind() == ObjectKind::Event && !declared_in_abc) {
    Value event_value;
    if (read_event_property(*this, static_cast<EventObject&>(object), multiname, event_value)) {
      ExecutionResult result;
      result.value = std::move(event_value);
      return result;
    }
  }
  if (object.kind() == ObjectKind::Display && !declared_in_abc) {
    Value display_value;
    if (read_display_property(*this, static_cast<DisplayObject&>(object), multiname,
                              display_value)) {
      ExecutionResult result;
      result.value = std::move(display_value);
      return result;
    }
  }
  if (object.kind() == ObjectKind::Xml && multiname.has_fixed_name()) {
    ExecutionResult result;
    result.value = read_xml_property(*this, static_cast<XmlObject&>(object), multiname);
    return result;
  }
  if (object.kind() == ObjectKind::Function && multiname.has_fixed_name()) {
    const auto& function = static_cast<const FunctionObject&>(object);
    if (multiname.name == "length") {
      ExecutionResult result;
      result.value = Value::number(static_cast<double>(function.param_count()));
      return result;
    }
    if (multiname.name == "prototype") {
      const Key key = primary_key(multiname);
      if (const Property* existing = object.find_own_property(key)) {
        ExecutionResult result;
        result.value = existing->value;
        return result;
      }
      auto prototype = std::make_shared<Object>();
      prepare_plain_object(*prototype);
      Property& property = object.define_own_property(key);
      property.kind = PropertyKind::Value;
      property.value = Value::object(std::move(prototype));
      ExecutionResult result;
      result.value = property.value;
      return result;
    }
  }
  if (object.kind() == ObjectKind::Class && multiname.has_fixed_name() &&
      multiname.name == "prototype") {
    const Class* klass = static_cast<const ClassObject&>(object).represented_class();
    ExecutionResult result;
    result.value = klass == nullptr || klass->prototype_object == nullptr
                       ? Value::undefined()
                       : Value::object(klass->prototype_object);
    return result;
  }
  if (object.kind() == ObjectKind::Error && multiname.has_fixed_name()) {
    const auto& error = static_cast<const ErrorObject&>(object);
    if (multiname.name == "name") {
      ExecutionResult result;
      result.value = Value::string(error.error_name());
      return result;
    }
    if (multiname.name == "message") {
      ExecutionResult result;
      result.value = Value::string(error.message());
      return result;
    }
  }
  if (!lookup.found()) {
    if (object.is_bgs_proxy() && multiname.has_fixed_name() && !multiname.name.empty()) {
      ExecutionResult result;
      result.value = Value::object(make_bgs_dynamic_function(runtime_, multiname.name));
      return result;
    }
    return ExecutionResult{};
  }
  if (lookup.kind == LookupKind::Dynamic || lookup.kind == LookupKind::Slot) {
    ExecutionResult result;
    result.value = lookup.value;
    return result;
  }
  if (lookup.kind == LookupKind::Method) {
    ExecutionResult result;
    if (lookup.trait != nullptr && lookup.trait->function != nullptr) {
      result.value = Value::object(bind_method(runtime_, owner, *lookup.trait->function));
    }
    return result;
  }
  if (lookup.kind == LookupKind::Accessor) {
    if (lookup.getter == nullptr) {
      return ExecutionResult{};
    }
    return invoke(*lookup.getter, Value::object(owner), {}, {}, depth);
  }
  return ExecutionResult{};
}

ExecutionResult Interpreter::set_property(Frame& frame, const std::shared_ptr<Object>& owner,
                                          const Multiname& multiname, const Value& value,
                                          bool define, std::size_t depth) {
  (void)frame;
  Object& object = *owner;
  bool handled = false;
  Value ignored = value;
  std::string message;
  const InterpreterStatus array_status =
      array_property(object, multiname, true, ignored, handled, message);
  if (array_status != InterpreterStatus::Ok) {
    if (array_status == InterpreterStatus::InvalidArgument) {
      return throw_error("RangeError", std::move(message));
    }
    return fail(array_status, std::move(message));
  }
  if (handled) {
    return ExecutionResult{};
  }
  const PropertyLookup lookup = object.lookup(multiname);
  const bool declared_in_abc =
      lookup.found() && lookup.owner != nullptr && lookup.owner->file != nullptr;
  if (object.kind() == ObjectKind::Event && !declared_in_abc) {
    Value event_value;
    if (read_event_property(*this, static_cast<EventObject&>(object), multiname, event_value)) {
      ExecutionResult result;
      result.value = std::move(event_value);
      return result;
    }
  }
  if (object.kind() == ObjectKind::Display && !declared_in_abc) {
    if (multiname.has_fixed_name() && multiname.name == "focus") {
      std::shared_ptr<DisplayObject> target;
      if (value.is_object() && value.as_object()->kind() == ObjectKind::Display) {
        target = std::static_pointer_cast<DisplayObject>(value.as_object());
      }
      return set_display_focus(*this, static_cast<DisplayObject&>(object), target, depth);
    }
    if (write_display_property(static_cast<DisplayObject&>(object), multiname, value)) {
      return ExecutionResult{};
    }
  }
  if (is_timer_class(object.instance_class()) && multiname.has_fixed_name()) {
    auto& timer = static_cast<TimerObject&>(object);
    if (multiname.name == "delay") {
      timer.set_delay(to_number(value));
      return ExecutionResult{};
    }
    if (multiname.name == "repeatCount") {
      timer.set_repeat_count(to_int32(value));
      return ExecutionResult{};
    }
    if (multiname.name == "currentCount") {
      return ExecutionResult{};
    }
    if (multiname.name == "running") {
      timer.set_running(to_boolean(value));
      return ExecutionResult{};
    }
  }
  if (object.kind() == ObjectKind::Xml) {
    return write_xml_property(static_cast<XmlObject&>(object), multiname, value);
  }
  if (define) {
    if (!multiname.has_fixed_name()) {
      return fail(InterpreterStatus::TypeError, "initproperty needs a fixed property name");
    }
    if (lookup.kind == LookupKind::Slot && lookup.slot < object.slots().size()) {
      object.slots()[lookup.slot] = value;
      return ExecutionResult{};
    }
    Property& property = object.define_own_property(primary_key(multiname));
    property.kind = PropertyKind::Value;
    property.value = value;
    return ExecutionResult{};
  }
  if (lookup.kind == LookupKind::Accessor && lookup.setter != nullptr) {
    return invoke(*lookup.setter, Value::object(owner), {value}, {}, depth);
  }
  if (object.write_value(multiname, value)) {
    return ExecutionResult{};
  }
  return fail(InterpreterStatus::TypeError,
              "cannot write property " + property_text(multiname) + " on a " +
                  object_kind_name(object.kind()));
}

namespace {

bool scope_has_property(Interpreter& interpreter, Object& object, const Multiname& multiname) {
  if (object.has_property(multiname)) {
    return true;
  }
  Value probe;
  return object.kind() == ObjectKind::Display &&
         read_display_property(interpreter, static_cast<DisplayObject&>(object), multiname, probe);
}

}

InterpreterStatus Interpreter::find_scope_binding(Frame& frame, const Multiname& multiname,
                                                  bool create_on_global,
                                                  std::shared_ptr<Object>& owner, bool& found,
                                                  std::string& message) {
  found = false;
  for (auto current = frame.scopes.rbegin(); current != frame.scopes.rend(); ++current) {
    if (*current != nullptr && scope_has_property(*this, **current, multiname)) {
      owner = *current;
      found = true;
      return InterpreterStatus::Ok;
    }
  }
  const std::shared_ptr<Object>& registry = runtime_.global_object_shared();
  if (registry != nullptr && scope_has_property(*this, *registry, multiname)) {
    owner = registry;
    found = true;
    return InterpreterStatus::Ok;
  }
  for (const ScriptEntry& script : runtime_.scripts()) {
    if (script.global != nullptr && scope_has_property(*this, *script.global, multiname)) {
      owner = script.global;
      found = true;
      return InterpreterStatus::Ok;
    }
  }
  if (multiname.has_fixed_name() && !multiname.attribute) {
    const bool package_named =
        !multiname.namespaces.empty() && !multiname.namespaces.front().name.empty();
    const bool capitalised =
        !multiname.name.empty() && multiname.name.front() >= 'A' && multiname.name.front() <= 'Z';
    if (package_named || capitalised) {
      if (runtime_.resolve_or_create_global_class(multiname) != nullptr) {
        owner = runtime_.global_object_shared();
        found = owner != nullptr;
        return InterpreterStatus::Ok;
      }
    }
  }
  if (create_on_global && !frame.scopes.empty() && multiname.has_fixed_name()) {
    const std::shared_ptr<Object>& global = frame.scopes.front();
    if (global != nullptr && global->is_dynamic()) {
      Property& property = global->define_own_property(primary_key(multiname));
      property.kind = PropertyKind::Value;
      owner = global;
      found = true;
      return InterpreterStatus::Ok;
    }
  }
  message = "no scope binding for " + property_text(multiname);
  return InterpreterStatus::Ok;
}

ExecutionResult Interpreter::call_property(Frame& frame, const std::shared_ptr<Object>& owner,
                                           const Multiname& multiname,
                                           const std::vector<Value>& arguments,
                                           std::size_t depth) {
  (void)frame;
  Object& receiver = *owner;
  if (receiver.kind() == ObjectKind::Class) {
    ExecutionResult initialized = initialize_class_value(Value::object(owner), depth);
    if (!initialized.ok()) {
      return initialized;
    }
  }
  const PropertyLookup lookup = receiver.lookup(multiname);
  if (!lookup.found()) {
    if (receiver.is_bgs_proxy() && multiname.has_fixed_name() && !multiname.name.empty()) {
      return call_bgs_dynamic(*this, multiname.name, arguments);
    }
    if (limits_.lenient_builtins) {
      return ExecutionResult{};
    }
    return fail(InterpreterStatus::CannotCall,
                "no property " + property_text(multiname) + " on a " +
                    object_kind_name(receiver.kind()) +
                    (receiver.kind() == ObjectKind::Class &&
                             static_cast<const ClassObject&>(receiver).represented_class() != nullptr
                         ? " (" + static_cast<const ClassObject&>(receiver).represented_class()->name + ")"
                         : (receiver.instance_class() != nullptr
                                ? " (" + receiver.instance_class()->name + ")"
                                : "")));
  }
  if (lookup.kind == LookupKind::Method) {
    if (lookup.trait == nullptr || lookup.trait->function == nullptr) {
      return fail(InterpreterStatus::CannotCall,
                  "method trait " + property_text(multiname) + " has no function");
    }
    return invoke(*lookup.trait->function, Value::object(owner), arguments, {}, depth);
  }
  if (lookup.kind == LookupKind::Accessor) {
    if (lookup.getter == nullptr) {
      return fail(InterpreterStatus::CannotCall,
                  "property " + property_text(multiname) + " has no getter to call");
    }
    ExecutionResult getter = invoke(*lookup.getter, Value::object(owner), {}, {}, depth);
    if (!getter.ok()) {
      return getter;
    }
    if (getter.value.is_object() && getter.value.as_object()->kind() == ObjectKind::Class) {
      return call_class(static_cast<const ClassObject&>(*getter.value.as_object()), arguments,
                        depth);
    }
    if (!getter.value.is_object() ||
        getter.value.as_object()->kind() != ObjectKind::Function) {
      if (limits_.lenient_builtins) {
        return ExecutionResult{};
      }
      return fail(InterpreterStatus::CannotCall,
                  "property " + property_text(multiname) + " is not callable");
    }
    return invoke(static_cast<const FunctionObject&>(*getter.value.as_object()),
                  Value::object(owner), arguments, {}, depth);
  }
  if (lookup.value.is_object() && lookup.value.as_object()->kind() == ObjectKind::Class) {
    return call_class(static_cast<const ClassObject&>(*lookup.value.as_object()), arguments, depth);
  }
  if (!lookup.value.is_object() || lookup.value.as_object()->kind() != ObjectKind::Function) {
    if (limits_.lenient_builtins) {
      return ExecutionResult{};
    }
    return fail(InterpreterStatus::CannotCall,
                "property " + property_text(multiname) + " is not callable");
  }
  return invoke(static_cast<const FunctionObject&>(*lookup.value.as_object()),
                Value::object(owner), arguments, {}, depth);
}

ExecutionResult Interpreter::call_indexed(Frame& frame, const abc::AbcInstruction& instruction,
                                          std::size_t depth) {
  const std::string name = instruction.mnemonic;
  const std::uint32_t index = operand_at(instruction, 0);
  std::vector<Value> arguments;
  std::string message;
  InterpreterStatus status = pop_arguments(frame, operand_at(instruction, 1), arguments, message);
  Value receiver;
  if (status == InterpreterStatus::Ok) {
    status = pop(frame, receiver, message);
  }
  if (status != InterpreterStatus::Ok) {
    return fail(status, message);
  }
  if (!receiver.is_object()) {
    receiver = box(receiver);
  }
  if (!receiver.is_object()) {
    return fail(InterpreterStatus::NullReference, name + " needs an object receiver");
  }
  if (instruction.opcode == op::k_callstatic) {
    const std::size_t method_count = frame.file->methods.size();
    if (index >= method_count) {
      return fail(InterpreterStatus::MethodIndexOutOfRange,
                  name + " method index " + std::to_string(index) + " is outside the " +
                      std::to_string(method_count) + "-entry method table");
    }
    const auto function =
        std::make_shared<FunctionObject>(frame.file->method_name(index), frame.file, index);
    return invoke(*function, receiver, std::move(arguments), {}, depth);
  }
  const Class* klass = receiver.as_object()->instance_class();
  const Trait* trait = klass == nullptr ? nullptr : klass->resolve_dispatch_trait(index);
  if (trait == nullptr || trait->function == nullptr) {
    return fail(InterpreterStatus::CannotCall,
                name + " has no method " + std::to_string(index) + " on this receiver");
  }
  return invoke(*trait->function, receiver, std::move(arguments), {}, depth);
}

ExecutionResult Interpreter::outer_scope_value(const Frame& frame, std::uint32_t index) const {
  if (frame.outer_scope == nullptr || frame.outer_scope->empty()) {
    return fail(InterpreterStatus::NotImplemented,
                "opcode getouterscope needs a closure's captured outer scope; "
                "this method has none");
  }
  if (index >= frame.outer_scope->size()) {
    return fail(InterpreterStatus::ScopeUnderflow,
                "getouterscope " + std::to_string(index) + " is outside the " +
                    std::to_string(frame.outer_scope->size()) + "-entry captured outer scope");
  }
  if ((*frame.outer_scope)[index] == nullptr) {
    return fail(InterpreterStatus::ScopeUnderflow,
                "getouterscope " + std::to_string(index) + " is a null scope");
  }
  ExecutionResult result;
  result.value = Value::object((*frame.outer_scope)[index]);
  return result;
}

ExecutionResult Interpreter::construct(Frame& frame, const ClassObject& class_object,
                                       const std::vector<Value>& arguments, std::size_t depth) {
  (void)frame;
  Class* klass = class_object.represented_class();
  if (klass == nullptr) {
    return fail(InterpreterStatus::CannotConstruct, "class object has no class");
  }
  if (klass->native_constructor != 0) {
    const Value class_self =
        klass->class_object == nullptr ? Value::undefined() : Value::object(klass->class_object);
    return call_native_id(klass->native_constructor, class_self, arguments, depth);
  }
  ExecutionResult initialized = ensure_class_initialized(*klass, depth);
  if (!initialized.ok()) {
    return initialized;
  }
  if (klass->vector_element != nullptr) {
    auto array = std::make_shared<ArrayObject>();
    array->set_instance_class(klass);
    array->set_element_class(klass->vector_element);
    if (klass->prototype_object != nullptr) {
      array->set_prototype(klass->prototype_object);
    }
    ExecutionResult result;
    result.value = Value::object(std::move(array));
    return result;
  }
  const Class* display_object = find_display_class(runtime_, "flash.display::DisplayObject");
  std::shared_ptr<Object> instance;
  bool slots_applied = false;
  if (display_object != nullptr && klass->is_subclass_of(display_object)) {
    const Runtime::SymbolClipFactory* factory = nullptr;
    for (const Class* cursor = klass; cursor != nullptr && factory == nullptr;
         cursor = cursor->super) {
      factory = runtime_.find_symbol_clip_factory(cursor->name);
    }
    if (factory != nullptr) {
      ExecutionResult place_status;
      std::shared_ptr<DisplayObject> symbol_clip = (*factory)(*this, *klass, depth, place_status);
      if (!place_status.ok()) {
        return place_status;
      }
      if (symbol_clip != nullptr) {
        instance = std::move(symbol_clip);
        slots_applied = true;
      }
    }
    if (instance == nullptr) {
      instance = make_display_object(runtime_, *klass);
    }
  } else {
    const Class* native_super = nullptr;
    for (const Class* cursor = klass->super; cursor != nullptr; cursor = cursor->super) {
      if (cursor->native_constructor != 0 &&
          cursor->native_constructor != static_cast<std::uint32_t>(native::Id::object_construct)) {
        native_super = cursor;
        break;
      }
    }
    if (native_super != nullptr) {
      const Value class_self =
          klass->class_object == nullptr ? Value::undefined() : Value::object(klass->class_object);
      ExecutionResult native_built =
          call_native_id(native_super->native_constructor, class_self, {}, depth);
      if (!native_built.ok()) {
        return native_built;
      }
      if (native_built.value.is_object()) {
        instance = native_built.value.as_object();
      }
    }
    if (instance == nullptr) {
      instance = std::make_shared<Object>();
    }
  }
  instance->set_instance_class(klass);
  if (!slots_applied) {
    klass->apply_slot_defaults(*instance);
  }
  if (klass->iinit != kNoMethod && klass->file != nullptr) {
    auto initializer = std::make_shared<FunctionObject>(klass->file->method_name(klass->iinit),
                                                        klass->file, klass->iinit);
    initializer->set_owner_class(klass);
    ExecutionResult constructed =
        invoke(*initializer, Value::object(instance), arguments, {}, depth);
    if (!constructed.ok()) {
      return constructed;
    }
  }
  ExecutionResult result;
  result.value = Value::object(std::move(instance));
  return result;
}

void Interpreter::initialize_native_super(Object& instance, const Class& super,
                                          const std::vector<Value>& arguments) {
  if (instance.kind() == ObjectKind::Event) {
    auto& event = static_cast<EventObject&>(instance);
    const std::string type = arguments.empty() ? std::string{} : to_string(arguments[0]);
    const bool bubbles = arguments.size() > 1 && to_boolean(arguments[1]);
    const bool cancelable = arguments.size() > 2 && to_boolean(arguments[2]);
    event.initialize(type, bubbles, cancelable);
    const std::size_t separator = super.name.rfind("::");
    const std::string_view local_name =
        separator == std::string::npos ? std::string_view{super.name}
                                       : std::string_view{super.name}.substr(separator + 2);
    if (local_name == "KeyboardEvent") {
      set_own_value(event, "charCode", Value::number(to_number(argument_at(arguments, 3))));
      set_own_value(event, "keyCode", Value::number(to_number(argument_at(arguments, 4))));
      set_own_value(event, "keyLocation", Value::number(to_number(argument_at(arguments, 5))));
      set_own_value(event, "ctrlKey", Value::boolean(to_boolean(argument_at(arguments, 6))));
      set_own_value(event, "altKey", Value::boolean(to_boolean(argument_at(arguments, 7))));
      set_own_value(event, "shiftKey", Value::boolean(to_boolean(argument_at(arguments, 8))));
    } else if (local_name == "MouseEvent") {
      const double local_x = to_number(argument_at(arguments, 3));
      const double local_y = to_number(argument_at(arguments, 4));
      set_own_value(event, "localX", Value::number(local_x));
      set_own_value(event, "localY", Value::number(local_y));
      set_own_value(event, "stageX", Value::number(local_x));
      set_own_value(event, "stageY", Value::number(local_y));
      set_own_value(event, "relatedObject", argument_at(arguments, 5));
      set_own_value(event, "ctrlKey", Value::boolean(to_boolean(argument_at(arguments, 6))));
      set_own_value(event, "altKey", Value::boolean(to_boolean(argument_at(arguments, 7))));
      set_own_value(event, "shiftKey", Value::boolean(to_boolean(argument_at(arguments, 8))));
      set_own_value(event, "buttonDown", Value::boolean(to_boolean(argument_at(arguments, 9))));
      set_own_value(event, "delta", Value::number(to_number(argument_at(arguments, 10))));
    } else if (local_name == "FocusEvent") {
      set_own_value(event, "relatedObject", argument_at(arguments, 3));
      set_own_value(event, "shiftKey", Value::boolean(to_boolean(argument_at(arguments, 4))));
    }
    return;
  }
  if (is_timer_class(instance.instance_class())) {
    auto& timer = static_cast<TimerObject&>(instance);
    timer.set_delay(to_number(argument_at(arguments, 0)));
    timer.set_repeat_count(to_int32(argument_at(arguments, 1)));
    return;
  }
  if (instance.kind() == ObjectKind::Error) {
    if (!arguments.empty() && !arguments[0].is_undefined()) {
      static_cast<ErrorObject&>(instance).set_message(to_string(arguments[0]));
    }
    return;
  }
  if (super.native_constructor == static_cast<std::uint32_t>(native::Id::geom_construct)) {
    const std::vector<std::string_view> point_fields{"x", "y"};
    const std::vector<std::string_view> rectangle_fields{"x", "y", "width", "height"};
    const std::vector<std::string_view> matrix_fields{"a", "b", "c", "d", "tx", "ty"};
    const std::vector<std::string_view> color_fields{"redMultiplier", "greenMultiplier",
                                                     "blueMultiplier", "alphaMultiplier",
                                                     "redOffset",     "greenOffset",
                                                     "blueOffset",    "alphaOffset"};
    const std::vector<std::string_view>* fields = nullptr;
    if (super.name.find("::Point") != std::string::npos) {
      fields = &point_fields;
    } else if (super.name.find("::Rectangle") != std::string::npos) {
      fields = &rectangle_fields;
    } else if (super.name.find("::Matrix") != std::string::npos) {
      fields = &matrix_fields;
    } else if (super.name.find("::ColorTransform") != std::string::npos) {
      fields = &color_fields;
    }
    if (fields != nullptr) {
      for (std::size_t index = 0; index < fields->size() && index < arguments.size(); ++index) {
        set_own_value(instance, (*fields)[index], Value::number(to_number(arguments[index])));
      }
    }
  }
}

namespace {

template <typename Visit> void for_each_slot_trait_key(const Class* klass, Visit visit) {
  for (; klass != nullptr; klass = klass->super) {
    for (const Trait& trait : klass->instance_traits) {
      if (!trait.is_slot_like() || !trait.multiname.has_fixed_name()) {
        continue;
      }
      Key key;
      key.name = trait.multiname.name;
      if (!trait.multiname.namespaces.empty()) {
        key.name_space = trait.multiname.namespaces.front();
      }
      visit(key);
    }
  }
}

}  // namespace

// Constraint: a listed key keeps its position for the frame, so nested loops over one object share cursors.
std::uint32_t Interpreter::next_enumeration_cursor(Frame& frame, Object& object, std::uint32_t cursor) {
  if (frame.iterator_keys.size() >= frame.iterator_prune_size) {
    std::erase_if(frame.iterator_keys, [](const auto& entry) { return entry.second.owner.expired(); });
    frame.iterator_prune_size = std::max<std::size_t>(16, frame.iterator_keys.size() * 2);
  }
  Enumeration& list = frame.iterator_keys[&object];
  const bool unlisted = list.owner.expired();
  if (unlisted) {
    list = Enumeration{};
    list.owner = object.weak_from_this();
  }
  const bool is_array = object.kind() == ObjectKind::Array;
  const std::size_t length = is_array ? static_cast<const ArrayObject&>(object).elements().size() : 0;
  if (cursor == 0 || unlisted) {
    const auto append = [&list](const Key& key) {
      if (list.listed.insert(key).second) {
        list.keys.push_back(key);
      }
    };
    for (; list.dense < length; ++list.dense) {
      Key key;
      key.name = std::to_string(list.dense);
      append(key);
    }
    for (const auto& entry : object.own_properties()) {
      append(entry.first);
    }
    if (!is_array) {
      for_each_slot_trait_key(object.instance_class(), [&list, &append](const Key& key) {
        list.slots.insert(key);
        append(key);
      });
    }
  }
  for (std::size_t position = cursor; position < list.keys.size(); ++position) {
    const Key& key = list.keys[position];
    std::uint32_t index = 0;
    const bool element = is_array && key.name_space == Namespace{} && is_array_index(key.name, index) && index < length;
    if (element || list.slots.contains(key) || object.find_own_property(key) != nullptr) {
      return static_cast<std::uint32_t>(position + 1);
    }
  }
  return 0;
}

namespace {

bool byte_array_index_access(ByteArrayObject& bytes, const Multiname& multiname, bool write,
                             Value& value) {
  std::uint32_t index = 0;
  if (!multiname.has_fixed_name() || !is_array_index(multiname.name, index)) {
    return false;
  }
  if (write) {
    bytes.set_byte_at(index, static_cast<std::uint8_t>(to_uint32(value)));
  } else {
    value = Value::uint32(bytes.byte_at(index));
  }
  return true;
}

}

InterpreterStatus Interpreter::array_property(Object& object, const Multiname& multiname,
                                              bool write, Value& value, bool& handled,
                                              std::string& message) {
  handled = false;
  if (object.kind() == ObjectKind::ByteArray) {
    handled = byte_array_index_access(static_cast<ByteArrayObject&>(object), multiname, write,
                                      value);
    return InterpreterStatus::Ok;
  }
  if (object.kind() != ObjectKind::Array) {
    return InterpreterStatus::Ok;
  }
  auto& array = static_cast<ArrayObject&>(object);
  if (!multiname.has_fixed_name()) {
    return InterpreterStatus::Ok;
  }
  if (multiname.name == "length") {
    if (write) {
      const double length = to_number(value);
      if (!std::isfinite(length) || length < 0.0 || std::floor(length) != length ||
          length > static_cast<double>(0xFFFFFFFFu)) {
        message = "array length must be a uint32";
        return InterpreterStatus::InvalidArgument;
      }
      const std::uint32_t target_length = static_cast<std::uint32_t>(length);
      if (target_length < array.logical_length()) {
        std::vector<Key> to_erase;
        for (const auto& entry : array.own_properties()) {
          std::uint32_t prop_index = 0;
          if (is_array_index(entry.first.name, prop_index) && prop_index >= target_length) {
            to_erase.push_back(entry.first);
          }
        }
        for (const Key& key : to_erase) {
          array.erase_own_property(key);
        }
      }
      if (target_length <= ArrayObject::kMaxDenseLength) {
        array.elements().resize(target_length);
        array.set_sparse_length(0);
      } else {
        array.set_sparse_length(target_length);
      }
      handled = true;
      return InterpreterStatus::Ok;
    }
    value = Value::number(static_cast<double>(array.logical_length()));
    handled = true;
    return InterpreterStatus::Ok;
  }
  std::uint32_t index = 0;
  if (!is_array_index(multiname.name, index)) {
    return InterpreterStatus::Ok;
  }
  handled = true;
  if (write) {
    if (array.element_class() != nullptr) {
      const InterpreterStatus coerced = coerce_value(array.element_class()->name_multiname, value,
                                                     message);
      if (coerced != InterpreterStatus::Ok) {
        return coerced;
      }
    }
    if (index < ArrayObject::kMaxDenseLength) {
      if (array.elements().size() <= index) {
        array.elements().resize(static_cast<std::size_t>(index) + 1);
      }
      array.elements()[index] = value;
      return InterpreterStatus::Ok;
    }
    Property& property = array.define_own_property(primary_key(multiname));
    property.kind = PropertyKind::Value;
    property.value = value;
    if (index < 0xFFFFFFFFu && array.logical_length() <= index) {
      array.set_sparse_length(index + 1);
    }
    return InterpreterStatus::Ok;
  }
  const bool has_public_ns =
      multiname.has_fixed_namespace() &&
      std::any_of(multiname.namespaces.begin(), multiname.namespaces.end(),
                  [](const Namespace& ns) { return ns == Namespace{}; });
  if (index < array.elements().size() && has_public_ns) {
    value = array.elements()[index];
  } else if (const Property* property = array.find_own_property(primary_key(multiname))) {
    value = property->value;
  } else if (index < array.elements().size()) {
    value = array.elements()[index];
  } else {
    value = Value::undefined();
  }
  return InterpreterStatus::Ok;
}
}
