#include <fo4/avm2/coercion.hpp>
#include <fo4/avm2/display.hpp>
#include <fo4/avm2/interpreter.hpp>
#include <fo4/avm2/name.hpp>
#include <fo4/avm2/object.hpp>
#include <fo4/avm2/runtime.hpp>
#include <fo4/avm2/swf_runtime.hpp>
#include <fo4/avm2/value.hpp>

#include "../native_internal.hpp"

#include <nlohmann/json.hpp>

#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fo4::avm2 {

namespace {

struct BgsFunction {
  const char* name;
  native::Id id;
  bool forwards_arguments;
  bool returns_answer;
};

constexpr BgsFunction kBgsFunctions[] = {
    {"registerSound", native::Id::bgs_register_sound, true, true},
    {"playSound", native::Id::bgs_play_sound, true, true},
    {"playRegisteredSound", native::Id::bgs_play_registered_sound, true, true},
    {"stopRegisteredSound", native::Id::bgs_stop_registered_sound, true, true},
    {"pauseRegisteredSound", native::Id::bgs_pause_registered_sound, true, true},
    {"getHighscore", native::Id::bgs_get_highscore, true, false},
    {"setHighscore", native::Id::bgs_set_highscore, true, true},
    {"getSaveData", native::Id::bgs_get_save_data, true, false},
    {"setSaveData", native::Id::bgs_set_save_data, true, true},
    {"closeHolotape", native::Id::bgs_close_holotape, true, true},
    {"showTutorialOverlay", native::Id::bgs_show_tutorial_overlay, true, true},
    {"notifyScripts", native::Id::bgs_notify_scripts, true, true},
    {"getTextReplaceID", native::Id::bgs_get_text_replace_id, true, true},
    {"getTextReplaceValue", native::Id::bgs_get_text_replace_value, true, true},
    {"playActionAnim", native::Id::bgs_play_action_anim, false, true},
    {"playLeftAnim", native::Id::bgs_play_left_anim, false, true},
    {"playRightAnim", native::Id::bgs_play_right_anim, false, true},
    {"executeCommand", native::Id::bgs_execute_command, true, true},
};

constexpr std::size_t kMaxJsonDepth = 32;

nlohmann::json value_to_json(const Value& value, std::unordered_set<const Object*>& visited,
                             std::size_t depth) {
  if (depth >= kMaxJsonDepth) {
    return nullptr;
  }
  switch (value.kind()) {
    case ValueKind::Undefined:
    case ValueKind::Null:
      return nullptr;
    case ValueKind::Boolean:
      return value.as_boolean();
    case ValueKind::Int32:
      return value.as_int32();
    case ValueKind::UInt32:
      return value.as_uint32();
    case ValueKind::Number: {
      const double number = value.as_number();
      return std::isfinite(number) ? nlohmann::json(number) : nlohmann::json(nullptr);
    }
    case ValueKind::String:
      return value.as_string();
    case ValueKind::Object: {
      const std::shared_ptr<Object>& object = value.as_object();
      if (object == nullptr) {
        return nullptr;
      }
      if (object->has_primitive()) {
        return value_to_json(object->primitive(), visited, depth + 1);
      }
      if (object->kind() == ObjectKind::Function || object->kind() == ObjectKind::Class) {
        return nullptr;
      }
      if (!visited.insert(object.get()).second) {
        return nullptr;
      }
      nlohmann::json result;
      if (object->kind() == ObjectKind::Array) {
        const auto& array = static_cast<const ArrayObject&>(*object);
        result = nlohmann::json::array();
        for (const Value& element : array.elements()) {
          result.push_back(value_to_json(element, visited, depth + 1));
        }
      } else {
        result = nlohmann::json::object();
        for (const auto& [key, property] : object->own_properties()) {
          if (!key.name_space.name.empty() || property.kind != PropertyKind::Value) {
            continue;
          }
          if (property.value.is_object() && property.value.as_object() != nullptr &&
              (property.value.as_object()->kind() == ObjectKind::Function ||
               property.value.as_object()->kind() == ObjectKind::Class)) {
            continue;
          }
          result[key.name] = value_to_json(property.value, visited, depth + 1);
        }
        for (const Class* klass = object->instance_class(); klass != nullptr;
             klass = klass->super) {
          for (const Trait& trait : klass->instance_traits) {
            const std::string& trait_name = trait.multiname.name;
            if (trait.kind != TraitKind::Slot || trait_name.empty() ||
                trait_name == "BGSCodeObj" || trait.slot_id >= object->slots().size()) {
              continue;
            }
            bool is_public = trait.multiname.namespaces.empty();
            for (const Namespace& ns : trait.multiname.namespaces) {
              if (ns.name.empty()) {
                is_public = true;
                break;
              }
            }
            if (!is_public || result.contains(trait_name)) {
              continue;
            }
            const Value& slot_value = object->slots()[trait.slot_id];
            if (slot_value.is_object() && slot_value.as_object() != nullptr &&
                (slot_value.as_object()->kind() == ObjectKind::Function ||
                 slot_value.as_object()->kind() == ObjectKind::Class)) {
              continue;
            }
            result[trait_name] = value_to_json(slot_value, visited, depth + 1);
          }
        }
      }
      visited.erase(object.get());
      return result;
    }
  }
  return nullptr;
}

Value value_from_json(Interpreter& interpreter, const nlohmann::json& json, std::size_t depth) {
  if (depth >= kMaxJsonDepth || json.is_null()) {
    return Value::null();
  }
  if (json.is_boolean()) {
    return Value::boolean(json.get<bool>());
  }
  if (json.is_number_integer()) {
    const std::int64_t integer = json.get<std::int64_t>();
    if (integer >= std::numeric_limits<std::int32_t>::min() &&
        integer <= std::numeric_limits<std::int32_t>::max()) {
      return Value::int32(static_cast<std::int32_t>(integer));
    }
    return Value::number(static_cast<double>(integer));
  }
  if (json.is_number_unsigned()) {
    const std::uint64_t integer = json.get<std::uint64_t>();
    if (integer <= static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
      return Value::int32(static_cast<std::int32_t>(integer));
    }
    if (integer <= std::numeric_limits<std::uint32_t>::max()) {
      return Value::uint32(static_cast<std::uint32_t>(integer));
    }
    return Value::number(static_cast<double>(integer));
  }
  if (json.is_number_float()) {
    return Value::number(json.get<double>());
  }
  if (json.is_string()) {
    return Value::string(json.get<std::string>());
  }
  if (json.is_array()) {
    std::vector<Value> elements;
    elements.reserve(json.size());
    for (const nlohmann::json& item : json) {
      elements.push_back(value_from_json(interpreter, item, depth + 1));
    }
    return Value::object(interpreter.make_array(std::move(elements)));
  }
  if (json.is_object()) {
    auto object = std::make_shared<Object>(ObjectKind::Object);
    interpreter.prepare_plain_object(*object);
    for (const auto& [key, item] : json.items()) {
      Property& property = object->define_own_property(primary_key(builtin_name(key)));
      property.kind = PropertyKind::Value;
      property.value = value_from_json(interpreter, item, depth + 1);
    }
    return Value::object(std::move(object));
  }
  return Value::null();
}

void apply_mutated_args_json(Interpreter& interpreter, const std::vector<Value>& arguments,
                             std::string_view mutated_json) {
  if (mutated_json.empty()) {
    return;
  }
  const nlohmann::json parsed =
      nlohmann::json::parse(mutated_json.begin(), mutated_json.end(), nullptr, false);
  if (!parsed.is_object()) {
    return;
  }
  for (const auto& [key, replacement] : parsed.items()) {
    std::size_t index = 0;
    const char* begin = key.data();
    const char* end = key.data() + key.size();
    const auto [ptr, ec] = std::from_chars(begin, end, index);
    if (ec != std::errc{} || ptr != end || index >= arguments.size()) {
      continue;
    }
    const Value& target_value = arguments[index];
    if (!target_value.is_object() || target_value.as_object() == nullptr) {
      continue;
    }
    Object& target = *target_value.as_object();
    if (target.kind() == ObjectKind::Array && replacement.is_array()) {
      auto& array = static_cast<ArrayObject&>(target);
      array.elements().clear();
      array.elements().reserve(replacement.size());
      for (const nlohmann::json& item : replacement) {
        array.elements().push_back(value_from_json(interpreter, item, 0));
      }
      continue;
    }
    if (replacement.is_object()) {
      for (const auto& [prop_name, prop_json] : replacement.items()) {
        const Value converted = value_from_json(interpreter, prop_json, 0);
        const ExecutionResult wrote =
            interpreter.write_property(target, builtin_name(prop_name), converted, 0);
        if (!wrote.ok() && target.is_dynamic()) {
          Property& property = target.define_own_property(primary_key(builtin_name(prop_name)));
          property.kind = PropertyKind::Value;
          property.value = converted;
        }
      }
    }
  }
}

void attach_bgs_functions(Runtime& runtime, Object& target) {
  if (target.is_bgs_proxy()) {
    return;
  }
  target.set_bgs_proxy(true);
  for (const BgsFunction& entry : kBgsFunctions) {
    auto function = std::make_shared<FunctionObject>(entry.name, nullptr, kNoMethod);
    function->set_native_id(static_cast<std::uint32_t>(entry.id));
    runtime.bind_function_class(*function);
    Property& property = target.define_own_property(primary_key(builtin_name(entry.name)));
    property.kind = PropertyKind::Value;
    property.value = Value::object(std::move(function));
  }
}

std::shared_ptr<Object> make_bgs_object(Runtime& runtime) {
  auto object = std::make_shared<Object>(ObjectKind::Object);
  if (Class* object_class = const_cast<Class*>(runtime.find_class("Object"))) {
    object->set_instance_class(object_class);
    if (object_class->prototype_object != nullptr) {
      object->set_prototype(object_class->prototype_object);
    }
  }
  return object;
}

bool try_structured_bgs_call(Interpreter& interpreter, std::string_view full_method,
                             const std::vector<Value>& arguments, bool forwards_arguments,
                             bool returns_answer, ExecutionResult& out) {
  HostBridge& host = interpreter.runtime().host();
  if (!host.has_host_call_json()) {
    return false;
  }
  nlohmann::json serialized = nlohmann::json::array();
  if (forwards_arguments) {
    std::unordered_set<const Object*> visited;
    for (const Value& argument : arguments) {
      serialized.push_back(value_to_json(argument, visited, 0));
    }
  }
  const std::string args_text = serialized.dump();
  const std::optional<HostValueCallResult> answer = host.call_host_json(full_method, args_text);
  if (!answer.has_value()) {
    return false;
  }
  if (forwards_arguments && answer->mutated_args_json.has_value()) {
    apply_mutated_args_json(interpreter, arguments, *answer->mutated_args_json);
  }
  if (!returns_answer || !answer->result_json.has_value() || answer->result_json->empty()) {
    out = native_value(Value::null());
    return true;
  }
  const std::optional<Value> parsed =
      avm2_value_from_json_text(interpreter, *answer->result_json);
  out = native_value(parsed.value_or(Value::null()));
  return true;
}

}

std::optional<Value> avm2_value_from_json_text(Interpreter& interpreter,
                                               std::string_view json_text) {
  const nlohmann::json parsed =
      nlohmann::json::parse(json_text.begin(), json_text.end(), nullptr, false);
  if (parsed.is_discarded()) {
    return std::nullopt;
  }
  return value_from_json(interpreter, parsed, 0);
}

std::string avm2_value_to_json_text(const Value& value) {
  std::unordered_set<const Object*> visited;
  return value_to_json(value, visited, 0).dump();
}

void install_bgs_code_object(Runtime& runtime, Object& target, bool create_if_missing) {
  const Multiname code_obj_name = builtin_name("BGSCodeObj");
  Value code_object;
  if (target.read_value(code_obj_name, code_object) && code_object.is_object() &&
      code_object.as_object() != nullptr &&
      code_object.as_object()->kind() == ObjectKind::Object) {
    attach_bgs_functions(runtime, *code_object.as_object());
    return;
  }
  const PropertyLookup lookup = target.lookup(code_obj_name);
  if (lookup.kind == LookupKind::Slot && lookup.value.is_nullish()) {
    std::shared_ptr<Object> created = make_bgs_object(runtime);
    attach_bgs_functions(runtime, *created);
    target.write_value(code_obj_name, Value::object(std::move(created)));
    return;
  }
  if (!create_if_missing) {
    return;
  }
  std::shared_ptr<Object> created = make_bgs_object(runtime);
  attach_bgs_functions(runtime, *created);
  if (target.write_value(code_obj_name, Value::object(created))) {
    return;
  }
  if (target.is_dynamic()) {
    Property& property = target.define_own_property(primary_key(code_obj_name));
    property.kind = PropertyKind::Value;
    property.value = Value::object(std::move(created));
  }
}

void install_bgs_code_object_tree(Runtime& runtime, DisplayObject& root) {
  install_bgs_code_object(runtime, root, false);
  if (!root.is_container()) {
    return;
  }
  auto& container = static_cast<DisplayObjectContainer&>(root);
  for (const std::shared_ptr<DisplayObject>& child : container.children()) {
    if (child != nullptr) {
      install_bgs_code_object_tree(runtime, *child);
    }
  }
}

std::shared_ptr<FunctionObject> make_bgs_dynamic_function(Runtime& runtime, std::string name) {
  auto function = std::make_shared<FunctionObject>(std::move(name), nullptr, kNoMethod);
  function->set_native_id(static_cast<std::uint32_t>(native::Id::bgs_dynamic_call));
  runtime.bind_function_class(*function);
  return function;
}

ExecutionResult call_bgs_dynamic(Interpreter& interpreter, std::string_view name,
                                 const std::vector<Value>& arguments) {
  const std::string full_method = std::string{"bgs."} + std::string{name};
  ExecutionResult structured;
  if (try_structured_bgs_call(interpreter, full_method, arguments, true, true, structured)) {
    return structured;
  }
  std::vector<std::string> forwarded;
  forwarded.reserve(arguments.size());
  for (const Value& argument : arguments) {
    forwarded.push_back(to_string(argument));
  }
  const std::optional<std::string> answer =
      interpreter.runtime().host().call_host(full_method, std::move(forwarded));
  return native_value(answer.has_value() ? Value::string(*answer) : Value::null());
}

bool try_bgs_native(Interpreter& interpreter, native::Id id, std::string_view function_name,
                    const std::vector<Value>& arguments, ExecutionResult& out) {
  if (id == native::Id::bgs_dynamic_call) {
    out = call_bgs_dynamic(interpreter, function_name, arguments);
    return true;
  }
  for (const BgsFunction& entry : kBgsFunctions) {
    if (entry.id != id) {
      continue;
    }
    const std::string full_method = std::string{"bgs."} + entry.name;
    if (try_structured_bgs_call(interpreter, full_method, arguments, entry.forwards_arguments,
                                entry.returns_answer, out)) {
      return true;
    }
    std::vector<std::string> forwarded;
    if (entry.forwards_arguments) {
      for (const Value& argument : arguments) {
        forwarded.push_back(to_string(argument));
      }
    }
    const std::optional<std::string> answer =
        interpreter.runtime().host().call_host(full_method, std::move(forwarded));
    const bool returned = entry.returns_answer && answer.has_value();
    out = native_value(returned ? Value::string(*answer) : Value::null());
    return true;
  }
  return false;
}

}
