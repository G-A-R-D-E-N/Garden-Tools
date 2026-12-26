#include "function_ops.hpp"
#include "object_ops.hpp"
#include "text_ops.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>
#include <cmath>
#include <optional>

namespace fo4::avm1::function_ops {

namespace {

using text_ops::borrow_text;

constexpr std::size_t kMaxCallDepth = 64;
constexpr std::uint16_t kPreloadThis = 0x01;
constexpr std::uint16_t kPreloadArguments = 0x04;
constexpr std::uint16_t kPreloadSuper = 0x10;
constexpr std::uint16_t kPreloadRoot = 0x40;
constexpr std::uint16_t kPreloadParent = 0x80;
constexpr std::uint16_t kPreloadGlobal = 0x100;
constexpr std::uint16_t kUnmodelledPreloads =
    kPreloadSuper | kPreloadRoot | kPreloadParent | kPreloadGlobal;

bool register_in_range(const Avm1Call& call, std::size_t index, std::string& message) {
  if (index < call.registers.size()) {
    return true;
  }
  message = "register " + std::to_string(index) + " is past the " +
            std::to_string(call.registers.size()) + " registers the function declares";
  return false;
}

Avm1RunStatus place_register(Avm1Call& call, std::size_t index, Avm1Data value,
                             std::string& message) {
  if (!register_in_range(call, index, message)) {
    return Avm1RunStatus::InvalidStream;
  }
  call.registers[index] = std::move(value);
  return Avm1RunStatus::Ok;
}

Avm1Data* scope_slot(const Avm1Block& block, const std::string& name) {
  for (auto scope = block.scopes->rbegin(); scope != block.scopes->rend(); ++scope) {
    const auto found = scope->object->properties.find(name);
    if (found != scope->object->properties.end()) {
      return &found->second;
    }
  }
  return nullptr;
}

Avm1Data& declare_slot(const Avm1Block& block, Avm1State& state, const std::string& name) {
  return block.call != nullptr ? block.call->locals[name] : state.variables[name];
}

Avm1Data& assign_slot(const Avm1Block& block, Avm1State& state, const std::string& name) {
  if (Avm1Data* scoped = scope_slot(block, name)) {
    return *scoped;
  }
  if (block.call != nullptr) {
    const auto local = block.call->locals.find(name);
    if (local != block.call->locals.end()) {
      return local->second;
    }
  }
  return state.variables[name];
}

const Avm1Data* find_slot(const Avm1Block& block, const Avm1State& state,
                          const std::string& name) {
  if (const Avm1Data* scoped = scope_slot(block, name)) {
    return scoped;
  }
  if (block.call != nullptr) {
    const auto local = block.call->locals.find(name);
    if (local != block.call->locals.end()) {
      return &local->second;
    }
  }
  const auto global = state.variables.find(name);
  return global == state.variables.end() ? nullptr : &global->second;
}

Avm1RunStatus pop_arguments(Avm1State& state, std::vector<Avm1Data>& args, std::string& message) {
  std::size_t count = 0;
  if (const Avm1RunStatus status = pop_count(state, 1, count, message);
      status != Avm1RunStatus::Ok) {
    return status;
  }
  args.resize(count);
  for (Avm1Data& arg : args) {
    if (const Avm1RunStatus status = pop(state, arg, message); status != Avm1RunStatus::Ok) {
      return status;
    }
  }
  return Avm1RunStatus::Ok;
}

Avm1RunStatus invoke(Avm1Run& run, const Avm1FunctionBody& body, Avm1Data this_value,
                     const std::vector<Avm1Data>& args, Avm1Data& result, std::string& message) {
  const Avm1Function& fn = body.header;
  if ((fn.flags & kUnmodelledPreloads) != 0) {
    message = "preloading super, _root, _parent or _global is not in this slice";
    return Avm1RunStatus::Unsupported;
  }
  if (run.depth == kMaxCallDepth) {
    message = "the call depth of " + std::to_string(kMaxCallDepth) + " functions was reached";
    return Avm1RunStatus::ResourceLimit;
  }
  Avm1Call call;
  call.registers.resize(fn.register_count);
  std::size_t preload = 1;
  if ((fn.flags & kPreloadThis) != 0) {
    if (const Avm1RunStatus status = place_register(call, preload++, this_value, message);
        status != Avm1RunStatus::Ok) {
      return status;
    }
  }
  if ((fn.flags & kPreloadArguments) != 0) {
    for (const Avm1Data& arg : args) {
      if (const Avm1RunStatus status = charge_string(run.state, arg.text.size(), message);
          status != Avm1RunStatus::Ok) {
        return status;
      }
    }
    if (const Avm1RunStatus status =
            place_register(call, preload++, object_ops::arguments_object(args), message);
        status != Avm1RunStatus::Ok) {
      return status;
    }
  }
  for (std::size_t index = 0; index < fn.parameters.size(); ++index) {
    const Avm1Parameter& parameter = fn.parameters[index];
    if (index < args.size()) {
      if (const Avm1RunStatus status =
              charge_string(run.state, args[index].text.size(), message);
          status != Avm1RunStatus::Ok) {
        return status;
      }
    }
    Avm1Data value = index < args.size() ? args[index] : Avm1Data{};
    if (parameter.register_index == 0) {
      call.locals[parameter.name] = std::move(value);
    } else if (const Avm1RunStatus status =
                   place_register(call, parameter.register_index, std::move(value), message);
               status != Avm1RunStatus::Ok) {
      return status;
    }
  }
  run.depth += 1;
  std::vector<Avm1Data> scopes;
  const Avm1Block block{body.actions, body.end_offset, &call, &scopes};
  const Avm1RunStatus status = run_block(run, block);
  run.depth -= 1;
  if (status != Avm1RunStatus::Ok) {
    return status;
  }
  result = std::move(call.return_value);
  return Avm1RunStatus::Ok;
}

Avm1RunStatus invoke_method(Avm1Run& run, std::string& message, bool construct) {
  Avm1State& state = run.state;
  Avm1Data method;
  Avm1Data base;
  if (const Avm1RunStatus status = pop(state, method, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  if (const Avm1RunStatus status = pop(state, base, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  std::vector<Avm1Data> args;
  if (const Avm1RunStatus status = pop_arguments(state, args, message);
      status != Avm1RunStatus::Ok) {
    return status;
  }
  if (base.kind != Avm1DataKind::Object) {
    message = "a method of a value that is not an object is not in this slice";
    return Avm1RunStatus::Unsupported;
  }
  std::string storage;
  const std::string& name = borrow_text(method, state.swf_version, storage);
  const auto found = base.object->properties.find(name);
  if (found == base.object->properties.end() || found->second.kind != Avm1DataKind::Function) {
    message = "method '" + name + "' is not a script function in this slice";
    return Avm1RunStatus::Unsupported;
  }
  const Avm1Data target = found->second;
  Avm1Data result;
  if (!construct) {
    if (const Avm1RunStatus status =
            invoke(run, *target.function, base, args, result, message);
        status != Avm1RunStatus::Ok) {
      return status;
    }
    state.stack.push_back(std::move(result));
    return Avm1RunStatus::Ok;
  }
  Avm1Data instance = object_ops::plain_object();
  instance.object->constructed_by = target.function;
  if (const Avm1RunStatus status = invoke(run, *target.function, instance, args, result, message);
      status != Avm1RunStatus::Ok) {
    return status;
  }
  state.stack.push_back(result.kind == Avm1DataKind::Object ? std::move(result)
                                                            : std::move(instance));
  return Avm1RunStatus::Ok;
}

}  // namespace

Avm1RunStatus get_variable(const Avm1Block& block, Avm1State& state, std::string& message) {
  Avm1Data name;
  if (const Avm1RunStatus status = pop(state, name, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  std::string storage;
  const Avm1Data* found = find_slot(block, state, borrow_text(name, state.swf_version, storage));
  if (found != nullptr) {
    return push_copy(state, *found, message);
  }
  state.stack.push_back(Avm1Data{});
  return Avm1RunStatus::Ok;
}

Avm1RunStatus set_variable(const Avm1Block& block, Avm1State& state, std::string& message) {
  Avm1Data value;
  Avm1Data name;
  if (const Avm1RunStatus status = pop(state, value, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  if (const Avm1RunStatus status = pop(state, name, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  std::string storage;
  assign_slot(block, state, borrow_text(name, state.swf_version, storage)) = std::move(value);
  return Avm1RunStatus::Ok;
}

Avm1RunStatus define_local(const Avm1Block& block, Avm1State& state, std::string& message) {
  Avm1Data value;
  Avm1Data name;
  if (const Avm1RunStatus status = pop(state, value, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  if (const Avm1RunStatus status = pop(state, name, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  std::string storage;
  declare_slot(block, state, borrow_text(name, state.swf_version, storage)) = std::move(value);
  return Avm1RunStatus::Ok;
}

Avm1RunStatus define_local2(const Avm1Block& block, Avm1State& state, std::string& message) {
  Avm1Data name;
  if (const Avm1RunStatus status = pop(state, name, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  std::string storage;
  declare_slot(block, state, borrow_text(name, state.swf_version, storage)) = Avm1Data{};
  return Avm1RunStatus::Ok;
}

Avm1RunStatus define_function(Avm1Run& run, const Avm1Block& block, const Avm1Action& action,
                              std::size_t& next) {
  const auto& header = std::get<Avm1Function>(action.payload);
  const std::size_t end_offset = action.offset + action.length + header.body_size;
  const auto first = block.actions.begin() + static_cast<std::ptrdiff_t>(next);
  const auto last = std::lower_bound(
      first, block.actions.end(), end_offset,
      [](const Avm1Action& record, std::size_t offset) { return record.offset < offset; });
  next = static_cast<std::size_t>(last - block.actions.begin());
  auto& body = run.functions[action.offset];
  if (body == nullptr) {
    auto built = std::make_shared<Avm1FunctionBody>();
    built->header = header;
    built->end_offset = end_offset;
    built->actions.assign(first, last);
    body = std::move(built);
  }
  Avm1Data value{.kind = Avm1DataKind::Function, .function = body};
  if (header.name.empty()) {
    run.state.stack.push_back(std::move(value));
  } else {
    declare_slot(block, run.state, header.name) = std::move(value);
  }
  return Avm1RunStatus::Ok;
}

Avm1RunStatus call_function(Avm1Run& run, const Avm1Block& block, std::string& message) {
  Avm1State& state = run.state;
  Avm1Data callee;
  if (const Avm1RunStatus status = pop(state, callee, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  std::vector<Avm1Data> args;
  if (const Avm1RunStatus status = pop_arguments(state, args, message);
      status != Avm1RunStatus::Ok) {
    return status;
  }
  std::string storage;
  const std::string& name = borrow_text(callee, state.swf_version, storage);
  const Avm1Data* found = callee.kind == Avm1DataKind::Function ? &callee : find_slot(block, state, name);
  if (found == nullptr || found->kind != Avm1DataKind::Function) {
    message = "CallFunction of '" + name + "' is not a script function in this slice";
    return Avm1RunStatus::Unsupported;
  }
  // Must hold a reference: the call can overwrite the variable that found points at.
  const auto body = found->function;
  Avm1Data result;
  if (const Avm1RunStatus status = invoke(run, *body, Avm1Data{}, args, result, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  state.stack.push_back(std::move(result));
  return Avm1RunStatus::Ok;
}

Avm1RunStatus call_method(Avm1Run& run, std::string& message) {
  return invoke_method(run, message, false);
}

Avm1RunStatus new_method(Avm1Run& run, std::string& message) {
  return invoke_method(run, message, true);
}

Avm1RunStatus store_register(const Avm1Block& block, Avm1State& state, std::uint8_t index,
                             std::string& message) {
  if (block.call == nullptr) {
    message = "StoreRegister outside a function is not in this slice";
    return Avm1RunStatus::Unsupported;
  }
  if (state.stack.empty()) {
    message = kUnderflow;
    return Avm1RunStatus::StackUnderflow;
  }
  if (const Avm1RunStatus status =
          charge_string(state, state.stack.back().text.size(), message);
      status != Avm1RunStatus::Ok) {
    return status;
  }
  return place_register(*block.call, index, state.stack.back(), message);
}

Avm1RunStatus push_register(const Avm1Block& block, Avm1State& state, std::uint16_t index,
                            std::string& message) {
  if (block.call == nullptr) {
    message = "a register outside a function is not in this slice";
    return Avm1RunStatus::Unsupported;
  }
  if (!register_in_range(*block.call, index, message)) {
    return Avm1RunStatus::InvalidStream;
  }
  return push_copy(state, block.call->registers[index], message);
}

Avm1RunStatus return_value(const Avm1Block& block, Avm1State& state, std::size_t& next,
                           std::string& message) {
  next = block.actions.size();
  if (block.call == nullptr) {
    return Avm1RunStatus::Ok;
  }
  return pop(state, block.call->return_value, message);
}

}  // namespace fo4::avm1::function_ops


// --- merged from object_ops.cpp ---
namespace fo4::avm1 {

namespace {

using text_ops::borrow_text;
using text_ops::to_text;

constexpr const char* kPrimitiveMembers =
    "a member of a number, string, boolean or function is not in this slice";

std::optional<std::uint32_t> array_index(const std::string& key) {
  if (key.empty() || key.size() > 10 || (key.size() > 1 && key.front() == '0')) {
    return std::nullopt;
  }
  std::uint64_t value = 0;
  for (const char digit : key) {
    if (digit < '0' || digit > '9') {
      return std::nullopt;
    }
    value = value * 10 + static_cast<std::uint64_t>(digit - '0');
  }
  if (value > 4294967294u) {
    return std::nullopt;
  }
  return static_cast<std::uint32_t>(value);
}

void put(Avm1Object& object, std::string key, Avm1Data value) {
  if (object.is_array) {
    if (const std::optional<std::uint32_t> index = array_index(key)) {
      Avm1Data& length = object.properties.at("length");
      length.number = std::max(length.number, static_cast<double>(*index) + 1.0);
    }
  }
  if (!object.properties.contains(key)) {
    object.order.push_back(key);
  }
  object.properties[key] = std::move(value);
}

bool erase_property(Avm1Object& object, const std::string& key) {
  if (object.is_array && key == "length") {
    return false;
  }
  if (object.properties.erase(key) == 0) {
    return false;
  }
  object.order.erase(std::find(object.order.begin(), object.order.end(), key));
  return true;
}

Avm1Data make_object(bool is_array) {
  Avm1Data data{.kind = Avm1DataKind::Object, .object = std::make_shared<Avm1Object>()};
  data.object->is_array = is_array;
  if (is_array) {
    data.object->properties.emplace("length",
                                    Avm1Data{.kind = Avm1DataKind::Number, .number = 0.0});
  }
  return data;
}

}  // namespace

Avm1Object::~Avm1Object() {
  std::vector<std::shared_ptr<Avm1Object>> pending;
  const auto take_children = [&pending](Avm1Object& object) {
    for (auto& entry : object.properties) {
      if (entry.second.object) {
        pending.push_back(std::move(entry.second.object));
      }
    }
  };
  take_children(*this);
  while (!pending.empty()) {
    std::shared_ptr<Avm1Object> node = std::move(pending.back());
    pending.pop_back();
    if (node.use_count() == 1) {
      take_children(*node);
    }
  }
}

namespace object_ops {

Avm1Data plain_object() { return make_object(false); }

Avm1Data arguments_object(const std::vector<Avm1Data>& args) {
  Avm1Data object = make_object(false);
  for (std::size_t index = 0; index < args.size(); ++index) {
    put(*object.object, std::to_string(index), args[index]);
  }
  put(*object.object, "length",
      Avm1Data{.kind = Avm1DataKind::Number, .number = static_cast<double>(args.size())});
  return object;
}

Avm1RunStatus new_object(Avm1State& state, std::string& message) {
  Avm1Data name;
  Avm1Data count;
  if (const Avm1RunStatus status = pop(state, name, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  if (const Avm1RunStatus status = pop(state, count, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  std::string storage;
  if (count.kind != Avm1DataKind::Number || count.number != 0.0 ||
      borrow_text(name, state.swf_version, storage) != "Object") {
    message = "only new Object with no arguments is in this slice";
    return Avm1RunStatus::Unsupported;
  }
  state.stack.push_back(make_object(false));
  return Avm1RunStatus::Ok;
}

Avm1RunStatus init_array(Avm1State& state, std::string& message) {
  std::size_t count = 0;
  if (const Avm1RunStatus status = pop_count(state, 1, count, message);
      status != Avm1RunStatus::Ok) {
    return status;
  }
  Avm1Data array = make_object(true);
  const std::size_t top = state.stack.size();
  const std::size_t first = top - count;
  for (std::size_t index = 0; index < count; ++index) {
    put(*array.object, std::to_string(index), std::move(state.stack[top - 1 - index]));
  }
  state.stack.resize(first);
  state.stack.push_back(std::move(array));
  return Avm1RunStatus::Ok;
}

Avm1RunStatus init_object(Avm1State& state, std::string& message) {
  std::size_t count = 0;
  if (const Avm1RunStatus status = pop_count(state, 2, count, message);
      status != Avm1RunStatus::Ok) {
    return status;
  }
  Avm1Data object = make_object(false);
  const std::size_t first = state.stack.size() - 2 * count;
  for (std::size_t index = 0; index < count; ++index) {
    const std::size_t name = first + 2 * index;
    put(*object.object, to_text(state.stack[name], state.swf_version),
        std::move(state.stack[name + 1]));
  }
  state.stack.resize(first);
  state.stack.push_back(std::move(object));
  return Avm1RunStatus::Ok;
}

Avm1RunStatus get_member(Avm1State& state, std::string& message) {
  Avm1Data name;
  Avm1Data base;
  if (const Avm1RunStatus status = pop(state, name, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  if (const Avm1RunStatus status = pop(state, base, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  if (base.kind == Avm1DataKind::Object) {
    const auto& properties = base.object->properties;
    std::string storage;
    const auto found = properties.find(borrow_text(name, state.swf_version, storage));
    if (found != properties.end()) {
      return push_copy(state, found->second, message);
    }
    state.stack.push_back(Avm1Data{});
    return Avm1RunStatus::Ok;
  }
  if (base.kind == Avm1DataKind::Undefined || base.kind == Avm1DataKind::Null) {
    state.stack.push_back(Avm1Data{});
    return Avm1RunStatus::Ok;
  }
  message = kPrimitiveMembers;
  return Avm1RunStatus::Unsupported;
}

Avm1RunStatus set_member(Avm1State& state, std::string& message) {
  Avm1Data value;
  Avm1Data name;
  Avm1Data base;
  if (const Avm1RunStatus status = pop(state, value, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  if (const Avm1RunStatus status = pop(state, name, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  if (const Avm1RunStatus status = pop(state, base, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  if (base.kind == Avm1DataKind::Object) {
    std::string key = to_text(name, state.swf_version);
    if (base.object->is_array && key == "length") {
      message = "setting the length of an array is not in this slice";
      return Avm1RunStatus::Unsupported;
    }
    put(*base.object, std::move(key), std::move(value));
    return Avm1RunStatus::Ok;
  }
  if (base.kind == Avm1DataKind::Undefined || base.kind == Avm1DataKind::Null) {
    return Avm1RunStatus::Ok;
  }
  message = kPrimitiveMembers;
  return Avm1RunStatus::Unsupported;
}

Avm1RunStatus delete_member(Avm1State& state, std::string& message) {
  Avm1Data name;
  Avm1Data base;
  if (const Avm1RunStatus status = pop(state, name, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  if (const Avm1RunStatus status = pop(state, base, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  std::string storage;
  const bool removed =
      base.kind == Avm1DataKind::Object && erase_property(*base.object, borrow_text(name, state.swf_version, storage));
  state.stack.push_back(Avm1Data{.kind = Avm1DataKind::Boolean, .boolean = removed});
  return Avm1RunStatus::Ok;
}

Avm1RunStatus delete_variable(Avm1State& state, std::string& message) {
  Avm1Data name;
  if (const Avm1RunStatus status = pop(state, name, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  std::string storage;
  const bool removed = state.variables.erase(borrow_text(name, state.swf_version, storage)) > 0;
  state.stack.push_back(Avm1Data{.kind = Avm1DataKind::Boolean, .boolean = removed});
  return Avm1RunStatus::Ok;
}

}  // namespace object_ops

}  // namespace fo4::avm1

