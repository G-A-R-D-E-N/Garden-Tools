#include <fo4/avm2/coercion.hpp>
#include <fo4/avm2/interpreter.hpp>
#include <fo4/avm2/object.hpp>
#include <fo4/avm2/value.hpp>

#include "../interpreter_internal.hpp"
#include "../native_internal.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace fo4::avm2 {

namespace {

ArrayObject* array_self(const Value& self) {
  if (!self.is_object() || self.as_object()->kind() != ObjectKind::Array) {
    return nullptr;
  }
  return static_cast<ArrayObject*>(self.as_object().get());
}

std::size_t start_index(const std::vector<Value>& arguments, std::size_t size,
                        std::size_t argument_index) {
  const Value value = argument_at(arguments, argument_index);
  if (value.is_undefined()) {
    return 0;
  }
  const std::int32_t start = to_int32(value);
  if (start < 0) {
    const std::int64_t adjusted = static_cast<std::int64_t>(size) + start;
    return adjusted < 0 ? std::size_t{0} : static_cast<std::size_t>(adjusted);
  }
  return std::min(static_cast<std::size_t>(start), size);
}

std::size_t end_index(const std::vector<Value>& arguments, std::size_t size,
                      std::size_t argument_index) {
  const Value value = argument_at(arguments, argument_index);
  if (value.is_undefined()) {
    return size;
  }
  const std::int32_t end = to_int32(value);
  if (end < 0) {
    const std::int64_t adjusted = static_cast<std::int64_t>(size) + end;
    return adjusted < 0 ? std::size_t{0} : static_cast<std::size_t>(adjusted);
  }
  return std::min(static_cast<std::size_t>(end), size);
}

ExecutionResult array_construct(Interpreter& interpreter, const Value& self,
                                  const std::vector<Value>& arguments) {
  std::vector<Value> elements;
  if (arguments.size() == 1 && arguments[0].is_number_like()) {
    const double length = to_number(arguments[0]);
    if (!std::isfinite(length) || length < 0.0 || std::floor(length) != length ||
        length > static_cast<double>(0xFFFFFFFFu)) {
      return interpreter.throw_error("RangeError", "array length must be a uint32");
    }
    const std::uint32_t target_length = static_cast<std::uint32_t>(length);
    if (target_length <= ArrayObject::kMaxDenseLength) {
      elements.resize(target_length);
      return native_value(Value::object(interpreter.make_array(std::move(elements))));
    }
    auto array = interpreter.make_array({});
    array->set_sparse_length(target_length);
    return native_value(Value::object(std::move(array)));
  }
  elements = arguments;
  auto array = interpreter.make_array(std::move(elements));
  Class* klass = nullptr;
  if (self.is_object() && self.as_object()->kind() == ObjectKind::Class) {
    klass = static_cast<const ClassObject&>(*self.as_object()).represented_class();
  }
  if (klass != nullptr && klass->vector_element != nullptr) {
    array->set_instance_class(klass);
    array->set_element_class(klass->vector_element);
  }
  return native_value(Value::object(std::move(array)));
}

ExecutionResult array_push(Interpreter& interpreter, const Value& self,
                            const std::vector<Value>& arguments) {
  ArrayObject* array = array_self(self);
  if (array == nullptr) {
    return native_value(Value::number(0.0));
  }
  for (const Value& argument : arguments) {
    Value element = argument;
    if (array->element_class() != nullptr) {
      std::string message;
      ExecutionResult coerced = interpreter.coerce_to_class(*array->element_class(), element, message);
      if (!coerced.ok()) {
        return coerced;
      }
    }
    array->elements().push_back(std::move(element));
  }
  return native_value(Value::number(static_cast<double>(array->elements().size())));
}

ExecutionResult array_pop(const Value& self) {
  ArrayObject* array = array_self(self);
  if (array == nullptr || array->elements().empty()) {
    return native_value(Value::undefined());
  }
  Value value = array->elements().back();
  array->elements().pop_back();
  return native_value(std::move(value));
}

ExecutionResult array_shift(const Value& self) {
  ArrayObject* array = array_self(self);
  if (array == nullptr || array->elements().empty()) {
    return native_value(Value::undefined());
  }
  Value value = array->elements().front();
  array->elements().erase(array->elements().begin());
  return native_value(std::move(value));
}

ExecutionResult array_unshift(Interpreter& interpreter, const Value& self,
                               const std::vector<Value>& arguments) {
  ArrayObject* array = array_self(self);
  if (array == nullptr) {
    return native_value(Value::number(0.0));
  }
  std::vector<Value> elements;
  for (const Value& argument : arguments) {
    Value element = argument;
    if (array->element_class() != nullptr) {
      std::string message;
      ExecutionResult coerced = interpreter.coerce_to_class(*array->element_class(), element, message);
      if (!coerced.ok()) {
        return coerced;
      }
    }
    elements.push_back(std::move(element));
  }
  array->elements().insert(array->elements().begin(), elements.begin(), elements.end());
  return native_value(Value::number(static_cast<double>(array->elements().size())));
}

ExecutionResult array_slice(Interpreter& interpreter, const Value& self,
                            const std::vector<Value>& arguments) {
  ArrayObject* array = array_self(self);
  if (array == nullptr) {
    return native_value(Value::object(interpreter.make_array({})));
  }
  const std::size_t begin = start_index(arguments, array->elements().size(), 0);
  const std::size_t end = end_index(arguments, array->elements().size(), 1);
  std::vector<Value> result;
  for (std::size_t index = begin; index < end; ++index) {
    result.push_back(array->elements()[index]);
  }
  return native_value(Value::object(interpreter.make_array(std::move(result))));
}

ExecutionResult array_splice(Interpreter& interpreter, const Value& self,
                             const std::vector<Value>& arguments) {
  ArrayObject* array = array_self(self);
  if (array == nullptr) {
    return native_value(Value::object(interpreter.make_array({})));
  }
  const std::size_t begin = start_index(arguments, array->elements().size(), 0);
  const std::int32_t requested =
      argument_at(arguments, 1).is_undefined()
          ? static_cast<std::int32_t>(array->elements().size() - begin)
          : to_int32(argument_at(arguments, 1));
  const std::size_t remove =
      requested < 0
          ? 0
          : std::min(static_cast<std::size_t>(requested), array->elements().size() - begin);
  std::vector<Value> removed;
  for (std::size_t index = 0; index < remove; ++index) {
    removed.push_back(array->elements()[begin + index]);
  }
  std::vector<Value> inserted;
  for (std::size_t index = 2; index < arguments.size(); ++index) {
    inserted.push_back(arguments[index]);
  }
  array->elements().erase(array->elements().begin() + static_cast<std::ptrdiff_t>(begin),
                          array->elements().begin() +
                              static_cast<std::ptrdiff_t>(begin + remove));
  array->elements().insert(
      array->elements().begin() + static_cast<std::ptrdiff_t>(begin), inserted.begin(),
      inserted.end());
  return native_value(Value::object(interpreter.make_array(std::move(removed))));
}

ExecutionResult array_join(const Value& self, const std::vector<Value>& arguments) {
  ArrayObject* array = array_self(self);
  if (array == nullptr) {
    return native_value(Value::string(std::string{}));
  }
  const std::string separator =
      argument_at(arguments, 0).is_undefined() ? std::string{","}
                                               : to_string(argument_at(arguments, 0));
  std::string text;
  for (std::size_t index = 0; index < array->elements().size(); ++index) {
    if (index != 0) {
      text += separator;
    }
    const Value& element = array->elements()[index];
    if (!element.is_nullish()) {
      text += to_string(element);
    }
  }
  return native_value(Value::string(std::move(text)));
}

ExecutionResult array_concat(Interpreter& interpreter, const Value& self,
                             const std::vector<Value>& arguments) {
  std::vector<Value> result;
  ArrayObject* array = array_self(self);
  if (array != nullptr) {
    result = array->elements();
  }
  for (const Value& argument : arguments) {
    if (argument.is_object() && argument.as_object()->kind() == ObjectKind::Array) {
      const auto& elements = static_cast<const ArrayObject&>(*argument.as_object()).elements();
      result.insert(result.end(), elements.begin(), elements.end());
    } else {
      result.push_back(argument);
    }
  }
  return native_value(Value::object(interpreter.make_array(std::move(result))));
}

ExecutionResult array_index_of(const Value& self, const std::vector<Value>& arguments) {
  ArrayObject* array = array_self(self);
  if (array == nullptr) {
    return native_value(Value::int32(-1));
  }
  const std::size_t begin = start_index(arguments, array->elements().size(), 1);
  const Value needle = argument_at(arguments, 0);
  for (std::size_t index = begin; index < array->elements().size(); ++index) {
    if (strict_equals(array->elements()[index], needle)) {
      return native_value(Value::int32(static_cast<std::int32_t>(index)));
    }
  }
  return native_value(Value::int32(-1));
}

ExecutionResult array_last_index_of(const Value& self, const std::vector<Value>& arguments) {
  ArrayObject* array = array_self(self);
  if (array == nullptr) {
    return native_value(Value::int32(-1));
  }
  const Value needle = argument_at(arguments, 0);
  for (std::size_t index = array->elements().size(); index > 0; --index) {
    if (strict_equals(array->elements()[index - 1], needle)) {
      return native_value(Value::int32(static_cast<std::int32_t>(index - 1)));
    }
  }
  return native_value(Value::int32(-1));
}

ExecutionResult array_reverse(const Value& self) {
  ArrayObject* array = array_self(self);
  if (array != nullptr) {
    std::reverse(array->elements().begin(), array->elements().end());
    return native_value(self);
  }
  return native_value(Value::undefined());
}

constexpr std::uint32_t kSortCaseInsensitive = 1;
constexpr std::uint32_t kSortDescending = 2;
constexpr std::uint32_t kSortUnique = 4;
constexpr std::uint32_t kSortReturnIndexedArray = 8;
constexpr std::uint32_t kSortNumeric = 16;

bool is_function_value(const Value& value) {
  return value.is_object() && value.as_object()->kind() == ObjectKind::Function;
}

std::string folded(std::string text) {
  for (char& character : text) {
    const auto raw = static_cast<unsigned char>(character);
    if (raw < 0x80) {
      character = static_cast<char>(std::tolower(raw));
    }
  }
  return text;
}

int compare_by_options(const Value& left, const Value& right, std::uint32_t options) {
  int order = 0;
  if ((options & kSortNumeric) != 0) {
    const double a = to_number(left);
    const double b = to_number(right);
    if (std::isnan(a) || std::isnan(b)) {
      order = std::isnan(a) == std::isnan(b) ? 0 : (std::isnan(a) ? 1 : -1);
    } else {
      order = a < b ? -1 : (a > b ? 1 : 0);
    }
  } else {
    std::string a = to_string(left);
    std::string b = to_string(right);
    if ((options & kSortCaseInsensitive) != 0) {
      a = folded(std::move(a));
      b = folded(std::move(b));
    }
    order = a < b ? -1 : (a > b ? 1 : 0);
  }
  return (options & kSortDescending) != 0 ? -order : order;
}

/* A user comparator may be inconsistent, so the merge sort must never read outside its runs. */
template <typename Compare>
bool merge_sort_indices(std::vector<std::size_t>& order, Compare&& compare) {
  std::vector<std::size_t> buffer(order.size());
  for (std::size_t width = 1; width < order.size(); width *= 2) {
    for (std::size_t low = 0; low < order.size(); low += 2 * width) {
      const std::size_t mid = std::min(low + width, order.size());
      const std::size_t high = std::min(low + 2 * width, order.size());
      std::size_t left = low;
      std::size_t right = mid;
      std::size_t out = low;
      while (left < mid && right < high) {
        int result = 0;
        if (!compare(order[right], order[left], result)) {
          return false;
        }
        buffer[out++] = result < 0 ? order[right++] : order[left++];
      }
      while (left < mid) {
        buffer[out++] = order[left++];
      }
      while (right < high) {
        buffer[out++] = order[right++];
      }
    }
    order.swap(buffer);
  }
  return true;
}

ExecutionResult finish_sort(Interpreter& interpreter, const Value& self, ArrayObject& array,
                            std::vector<std::size_t> order, std::uint32_t options, bool tied) {
  if ((options & kSortUnique) != 0 && tied) {
    return native_value(Value::int32(0));
  }
  if ((options & kSortReturnIndexedArray) != 0) {
    std::vector<Value> indices;
    indices.reserve(order.size());
    for (const std::size_t index : order) {
      indices.push_back(Value::int32(static_cast<std::int32_t>(index)));
    }
    return native_value(Value::object(interpreter.make_array(std::move(indices))));
  }
  std::vector<Value> sorted;
  sorted.reserve(order.size());
  for (const std::size_t index : order) {
    sorted.push_back(array.elements()[index]);
  }
  array.elements() = std::move(sorted);
  return native_value(self);
}

std::vector<std::size_t> identity_order(std::size_t size) {
  std::vector<std::size_t> order(size);
  for (std::size_t index = 0; index < size; ++index) {
    order[index] = index;
  }
  return order;
}

ExecutionResult array_sort(Interpreter& interpreter, const Value& self,
                           const std::vector<Value>& arguments, std::size_t depth) {
  ArrayObject* array = array_self(self);
  if (array == nullptr) {
    return native_value(self);
  }
  Value comparator = argument_at(arguments, 0);
  std::uint32_t options = 0;
  if (is_function_value(comparator)) {
    options = static_cast<std::uint32_t>(to_int32(argument_at(arguments, 1)));
  } else {
    if (comparator.is_number_like()) {
      options = static_cast<std::uint32_t>(to_int32(comparator));
    }
    comparator = Value::undefined();
  }
  const std::vector<Value> elements = array->elements();
  ExecutionResult failure;
  bool tied = false;
  const auto compare = [&](std::size_t left, std::size_t right, int& result) {
    if (comparator.is_undefined()) {
      result = compare_by_options(elements[left], elements[right], options);
    } else {
      ExecutionResult called = interpreter.call_function(
          static_cast<const FunctionObject&>(*comparator.as_object()), Value::undefined(),
          {elements[left], elements[right]}, depth + 1);
      if (!called.ok()) {
        failure = std::move(called);
        return false;
      }
      const double order = to_number(called.value);
      result = order < 0.0 ? -1 : (order > 0.0 ? 1 : 0);
      if ((options & kSortDescending) != 0) {
        result = -result;
      }
    }
    tied = tied || result == 0;
    return true;
  };
  std::vector<std::size_t> order = identity_order(elements.size());
  if (!merge_sort_indices(order, compare)) {
    return failure;
  }
  return finish_sort(interpreter, self, *array, std::move(order), options, tied);
}

ExecutionResult array_sort_on(Interpreter& interpreter, const Value& self,
                              const std::vector<Value>& arguments, std::size_t depth) {
  ArrayObject* array = array_self(self);
  if (array == nullptr) {
    return native_value(self);
  }
  std::vector<std::string> names;
  const Value names_value = argument_at(arguments, 0);
  if (names_value.is_object() && names_value.as_object()->kind() == ObjectKind::Array) {
    for (const Value& name : static_cast<const ArrayObject&>(*names_value.as_object()).elements()) {
      names.push_back(to_string(name));
    }
  } else if (!names_value.is_nullish()) {
    names.push_back(to_string(names_value));
  }
  std::vector<std::uint32_t> field_options(names.size(), 0);
  const Value options_value = argument_at(arguments, 1);
  if (options_value.is_object() && options_value.as_object()->kind() == ObjectKind::Array) {
    const auto& listed = static_cast<const ArrayObject&>(*options_value.as_object()).elements();
    if (listed.size() == names.size()) {
      for (std::size_t index = 0; index < listed.size(); ++index) {
        field_options[index] = static_cast<std::uint32_t>(to_int32(listed[index]));
      }
    }
  } else if (options_value.is_number_like()) {
    std::fill(field_options.begin(), field_options.end(),
              static_cast<std::uint32_t>(to_int32(options_value)));
  }
  std::uint32_t options = 0;
  for (const std::uint32_t entry : field_options) {
    options |= entry & (kSortUnique | kSortReturnIndexedArray);
  }
  const std::vector<Value> elements = array->elements();
  std::vector<std::vector<Value>> keys(elements.size(), std::vector<Value>(names.size()));
  for (std::size_t row = 0; row < elements.size(); ++row) {
    if (!elements[row].is_object()) {
      continue;
    }
    for (std::size_t field = 0; field < names.size(); ++field) {
      ExecutionResult read = interpreter.read_property(*elements[row].as_object(),
                                                       builtin_name(names[field]), depth + 1);
      if (!read.ok()) {
        return read;
      }
      keys[row][field] = std::move(read.value);
    }
  }
  bool tied = false;
  const auto compare = [&](std::size_t left, std::size_t right, int& result) {
    result = 0;
    for (std::size_t field = 0; field < names.size() && result == 0; ++field) {
      result = compare_by_options(keys[left][field], keys[right][field], field_options[field]);
    }
    tied = tied || result == 0;
    return true;
  };
  std::vector<std::size_t> order = identity_order(elements.size());
  merge_sort_indices(order, compare);
  return finish_sort(interpreter, self, *array, std::move(order), options, tied);
}

ExecutionResult array_for_each(Interpreter& interpreter, const Value& self,
                               const std::vector<Value>& arguments, std::size_t depth) {
  ArrayObject* array = array_self(self);
  const Value callback = argument_at(arguments, 0);
  const Value this_arg = argument_at(arguments, 1);
  if (array == nullptr || !callback.is_object() ||
      callback.as_object()->kind() != ObjectKind::Function) {
    return native_value(Value::undefined());
  }
  const auto& function = static_cast<const FunctionObject&>(*callback.as_object());
  for (std::size_t index = 0; index < array->elements().size(); ++index) {
    ExecutionResult called = interpreter.call_function(
        function, this_arg, {array->elements()[index], Value::int32(static_cast<std::int32_t>(index)),
                             Value::object(array->shared_from_this())},
        depth + 1);
    if (!called.ok()) {
      return called;
    }
  }
  return native_value(Value::undefined());
}

ExecutionResult array_map(Interpreter& interpreter, const Value& self,
                          const std::vector<Value>& arguments, std::size_t depth) {
  ArrayObject* array = array_self(self);
  const Value callback = argument_at(arguments, 0);
  if (array == nullptr || !callback.is_object() ||
      callback.as_object()->kind() != ObjectKind::Function) {
    return native_value(Value::object(interpreter.make_array({})));
  }
  const auto& function = static_cast<const FunctionObject&>(*callback.as_object());
  std::vector<Value> mapped;
  for (std::size_t index = 0; index < array->elements().size(); ++index) {
    ExecutionResult called = interpreter.call_function(
        function, Value::undefined(),
        {array->elements()[index], Value::int32(static_cast<std::int32_t>(index)),
         Value::object(array->shared_from_this())},
        depth + 1);
    if (!called.ok()) {
      return called;
    }
    mapped.push_back(called.value);
  }
  return native_value(Value::object(interpreter.make_array(std::move(mapped))));
}

ExecutionResult array_filter(Interpreter& interpreter, const Value& self,
                             const std::vector<Value>& arguments, std::size_t depth) {
  ArrayObject* array = array_self(self);
  const Value callback = argument_at(arguments, 0);
  if (array == nullptr || !callback.is_object() ||
      callback.as_object()->kind() != ObjectKind::Function) {
    return native_value(Value::object(interpreter.make_array({})));
  }
  const auto& function = static_cast<const FunctionObject&>(*callback.as_object());
  std::vector<Value> kept;
  for (std::size_t index = 0; index < array->elements().size(); ++index) {
    ExecutionResult called = interpreter.call_function(
        function, Value::undefined(),
        {array->elements()[index], Value::int32(static_cast<std::int32_t>(index)),
         Value::object(array->shared_from_this())},
        depth + 1);
    if (!called.ok()) {
      return called;
    }
    if (to_boolean(called.value)) {
      kept.push_back(array->elements()[index]);
    }
  }
  return native_value(Value::object(interpreter.make_array(std::move(kept))));
}

ExecutionResult array_every(Interpreter& interpreter, const Value& self,
                            const std::vector<Value>& arguments, std::size_t depth) {
  ArrayObject* array = array_self(self);
  const Value callback = argument_at(arguments, 0);
  if (array == nullptr || !callback.is_object() ||
      callback.as_object()->kind() != ObjectKind::Function) {
    return native_value(Value::boolean(true));
  }
  const auto& function = static_cast<const FunctionObject&>(*callback.as_object());
  const Value this_arg = argument_at(arguments, 1);
  for (std::size_t index = 0; index < array->elements().size(); ++index) {
    ExecutionResult called = interpreter.call_function(
        function, this_arg,
        {array->elements()[index], Value::int32(static_cast<std::int32_t>(index)),
         Value::object(array->shared_from_this())},
        depth + 1);
    if (!called.ok()) {
      return called;
    }
    if (!to_boolean(called.value)) {
      return native_value(Value::boolean(false));
    }
  }
  return native_value(Value::boolean(true));
}

ExecutionResult array_some(Interpreter& interpreter, const Value& self,
                           const std::vector<Value>& arguments, std::size_t depth) {
  ArrayObject* array = array_self(self);
  const Value callback = argument_at(arguments, 0);
  if (array == nullptr || !callback.is_object() ||
      callback.as_object()->kind() != ObjectKind::Function) {
    return native_value(Value::boolean(false));
  }
  const auto& function = static_cast<const FunctionObject&>(*callback.as_object());
  const Value this_arg = argument_at(arguments, 1);
  for (std::size_t index = 0; index < array->elements().size(); ++index) {
    ExecutionResult called = interpreter.call_function(
        function, this_arg,
        {array->elements()[index], Value::int32(static_cast<std::int32_t>(index)),
         Value::object(array->shared_from_this())},
        depth + 1);
    if (!called.ok()) {
      return called;
    }
    if (to_boolean(called.value)) {
      return native_value(Value::boolean(true));
    }
  }
  return native_value(Value::boolean(false));
}

ExecutionResult array_reduce(Interpreter& interpreter, const Value& self,
                             const std::vector<Value>& arguments, std::size_t depth) {
  ArrayObject* array = array_self(self);
  const Value callback = argument_at(arguments, 0);
  if (array == nullptr || !callback.is_object() ||
      callback.as_object()->kind() != ObjectKind::Function || array->elements().empty()) {
    return native_value(argument_at(arguments, 1));
  }
  const auto& function = static_cast<const FunctionObject&>(*callback.as_object());
  const bool has_initial = arguments.size() > 1;
  Value accumulator = has_initial ? arguments[1] : array->elements()[0];
  const std::size_t begin = has_initial ? 0 : 1;
  for (std::size_t index = begin; index < array->elements().size(); ++index) {
    ExecutionResult called = interpreter.call_function(
        function, Value::undefined(),
        {accumulator, array->elements()[index], Value::int32(static_cast<std::int32_t>(index)),
         Value::object(array->shared_from_this())},
        depth + 1);
    if (!called.ok()) {
      return called;
    }
    accumulator = called.value;
  }
  return native_value(accumulator);
}

ExecutionResult array_to_string(const Value& self) {
  ArrayObject* array = array_self(self);
  if (array == nullptr) {
    return native_value(Value::string(std::string{}));
  }
  std::string text;
  for (std::size_t index = 0; index < array->elements().size(); ++index) {
    if (index != 0) {
      text.push_back(',');
    }
    if (!array->elements()[index].is_nullish()) {
      text += to_string(array->elements()[index]);
    }
  }
  return native_value(Value::string(std::move(text)));
}

}

bool try_array_native(Interpreter& interpreter, native::Id id, const Value& self,
                      const std::vector<Value>& arguments, std::size_t depth,
                      ExecutionResult& out) {
  switch (id) {
    case native::Id::array_construct:
      out = array_construct(interpreter, self, arguments);
      return true;
    case native::Id::array_push:
      out = array_push(interpreter, self, arguments);
      return true;
    case native::Id::array_pop:
      out = array_pop(self);
      return true;
    case native::Id::array_shift:
      out = array_shift(self);
      return true;
    case native::Id::array_unshift:
      out = array_unshift(interpreter, self, arguments);
      return true;
    case native::Id::array_slice:
      out = array_slice(interpreter, self, arguments);
      return true;
    case native::Id::array_splice:
      out = array_splice(interpreter, self, arguments);
      return true;
    case native::Id::array_join:
      out = array_join(self, arguments);
      return true;
    case native::Id::array_concat:
      out = array_concat(interpreter, self, arguments);
      return true;
    case native::Id::array_index_of:
      out = array_index_of(self, arguments);
      return true;
    case native::Id::array_last_index_of:
      out = array_last_index_of(self, arguments);
      return true;
    case native::Id::array_reverse:
      out = array_reverse(self);
      return true;
    case native::Id::array_sort:
      out = array_sort(interpreter, self, arguments, depth);
      return true;
    case native::Id::array_sort_on:
      out = array_sort_on(interpreter, self, arguments, depth);
      return true;
    case native::Id::array_for_each:
      out = array_for_each(interpreter, self, arguments, depth);
      return true;
    case native::Id::array_map:
      out = array_map(interpreter, self, arguments, depth);
      return true;
    case native::Id::array_filter:
      out = array_filter(interpreter, self, arguments, depth);
      return true;
    case native::Id::array_every:
      out = array_every(interpreter, self, arguments, depth);
      return true;
    case native::Id::array_some:
      out = array_some(interpreter, self, arguments, depth);
      return true;
    case native::Id::array_reduce:
      out = array_reduce(interpreter, self, arguments, depth);
      return true;
    case native::Id::array_to_string:
      out = array_to_string(self);
      return true;
    default:
      return false;
  }
}

}
