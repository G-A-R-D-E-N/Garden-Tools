#include <fo4/avm2/value.hpp>
#include <fo4/avm2/runtime.hpp>

#include "../native_internal.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <system_error>
#include <fo4/avm2/display.hpp>

// --- Merged from native/native_primitive.cpp ---
namespace fo4::avm2 {

namespace {

constexpr std::string_view k_digits = "0123456789abcdefghijklmnopqrstuvwxyz";

std::string radix_string(std::int64_t value, std::uint32_t radix) {
  if (radix < 2 || radix > 36) {
    radix = 10;
  }
  if (value == 0) {
    return "0";
  }
  const bool negative = value < 0;
  std::uint64_t magnitude =
      negative ? static_cast<std::uint64_t>(-(value + 1)) + 1u : static_cast<std::uint64_t>(value);
  std::string text;
  while (magnitude != 0) {
    text.push_back(k_digits[static_cast<std::size_t>(magnitude % radix)]);
    magnitude /= radix;
  }
  if (negative) {
    text.push_back('-');
  }
  std::reverse(text.begin(), text.end());
  return text;
}

ExecutionResult number_construct(const Value& self, const std::vector<Value>& arguments) {
  (void)self;
  const Value argument = argument_at(arguments, 0);
  if (arguments.empty()) {
    return native_value(Value::number(0.0));
  }
  return native_value(Value::number(to_number(argument)));
}

ExecutionResult number_to_string(const Value& self, const std::vector<Value>& arguments) {
  const double value = to_number(native_self(self));
  const Value radix_value = argument_at(arguments, 0);
  if (!radix_value.is_undefined()) {
    const double radix = to_number(radix_value);
    if (!std::isnan(radix) && radix >= 2.0 && radix <= 36.0 &&
        std::floor(radix) == radix) {
      if (std::isnan(value) || std::isinf(value)) {
        return native_value(Value::string(to_string(Value::number(value))));
      }
      const auto integral = static_cast<std::int64_t>(value);
      if (static_cast<double>(integral) == value) {
        return native_value(
            Value::string(radix_string(integral, static_cast<std::uint32_t>(radix))));
      }
      return native_value(Value::string(to_string(Value::number(value))));
    }
  }
  return native_value(Value::string(to_string(Value::number(value))));
}

ExecutionResult number_to_fixed(const Value& self, const std::vector<Value>& arguments) {
  const double value = to_number(native_self(self));
  std::int32_t digits = to_int32(argument_at(arguments, 0));
  if (digits < 0 || digits > 20) {
    digits = 0;
  }
  if (std::isnan(value) || std::isinf(value)) {
    return native_value(Value::string(to_string(Value::number(value))));
  }
  std::array<char, 400> buffer{};
  const auto written = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value,
                                     std::chars_format::fixed, digits);
  if (written.ec != std::errc{}) {
    return native_value(Value::string(to_string(Value::number(value))));
  }
  return native_value(Value::string(std::string{buffer.data(), written.ptr}));
}

ExecutionResult number_to_exponential(const Value& self, const std::vector<Value>& arguments) {
  const double value = to_number(native_self(self));
  std::int32_t digits = to_int32(argument_at(arguments, 0));
  if (digits < 0 || digits > 20) {
    digits = 6;
  }
  std::array<char, 400> buffer{};
  const auto written = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value,
                                     std::chars_format::scientific, digits);
  if (written.ec != std::errc{}) {
    return native_value(Value::string(to_string(Value::number(value))));
  }
  return native_value(Value::string(std::string{buffer.data(), written.ptr}));
}

ExecutionResult number_to_precision(Interpreter& interpreter, const Value& self,
                                    const std::vector<Value>& arguments) {
  const double value = to_number(native_self(self));
  const Value precision_arg = argument_at(arguments, 0);
  if (precision_arg.is_undefined()) {
    return native_value(Value::string(to_string(Value::number(value))));
  }
  if (std::isnan(value) || std::isinf(value)) {
    return native_value(Value::string(to_string(Value::number(value))));
  }
  const double raw_digits = to_number(precision_arg);
  if (!std::isfinite(raw_digits)) {
    return interpreter.throw_error("RangeError", "toPrecision precision must be between 1 and 21");
  }
  const double truncated = std::trunc(raw_digits);
  if (truncated < 1.0 || truncated > 21.0) {
    return interpreter.throw_error("RangeError", "toPrecision precision must be between 1 and 21");
  }
  const int digits = static_cast<int>(truncated);
  const bool negative = value < 0.0;
  const double magnitude = negative ? -value : value;
  if (magnitude == 0.0) {
    std::string zero = "0";
    if (digits > 1) {
      zero.push_back('.');
      zero.append(static_cast<std::size_t>(digits - 1), '0');
    }
    return native_value(Value::string(std::move(zero)));
  }
  std::array<char, 400> buffer{};
  const auto written = std::to_chars(buffer.data(), buffer.data() + buffer.size(), magnitude,
                                     std::chars_format::scientific, digits - 1);
  if (written.ec != std::errc{}) {
    return native_value(Value::string(to_string(Value::number(value))));
  }
  const char* e_pos = std::find(buffer.data(), written.ptr, 'e');
  if (e_pos == written.ptr) {
    return native_value(Value::string(to_string(Value::number(value))));
  }
  std::string mantissa;
  mantissa.reserve(static_cast<std::size_t>(digits));
  for (const char* cursor = buffer.data(); cursor < e_pos; ++cursor) {
    if (*cursor != '.') {
      mantissa.push_back(*cursor);
    }
  }
  const char* exp_ptr = e_pos + 1;
  if (exp_ptr < written.ptr && *exp_ptr == '+') {
    ++exp_ptr;
  }
  int exponent = 0;
  const auto parsed = std::from_chars(exp_ptr, written.ptr, exponent);
  if (parsed.ec != std::errc{} || mantissa.size() != static_cast<std::size_t>(digits)) {
    return native_value(Value::string(to_string(Value::number(value))));
  }
  std::string rendered;
  if (negative) {
    rendered.push_back('-');
  }
  if (exponent < -6 || exponent >= digits) {
    rendered.push_back(mantissa[0]);
    if (digits > 1) {
      rendered.push_back('.');
      rendered.append(mantissa, 1, std::string::npos);
    }
    rendered.push_back('e');
    rendered.push_back(exponent >= 0 ? '+' : '-');
    rendered.append(std::to_string(exponent >= 0 ? exponent : -exponent));
  } else if (exponent == digits - 1) {
    rendered.append(mantissa);
  } else if (exponent >= 0) {
    const std::size_t split = static_cast<std::size_t>(exponent + 1);
    rendered.append(mantissa, 0, split);
    rendered.push_back('.');
    rendered.append(mantissa, split, std::string::npos);
  } else {
    rendered.append("0.");
    rendered.append(static_cast<std::size_t>(-exponent - 1), '0');
    rendered.append(mantissa);
  }
  return native_value(Value::string(std::move(rendered)));
}

ExecutionResult number_value_of(const Value& self) {
  return native_value(Value::number(to_number(native_self(self))));
}

ExecutionResult boolean_construct(const Value& self, const std::vector<Value>& arguments) {
  (void)self;
  if (arguments.empty()) {
    return native_value(Value::boolean(false));
  }
  return native_value(Value::boolean(to_boolean(arguments[0])));
}

ExecutionResult boolean_to_string(const Value& self) {
  return native_value(Value::string(to_boolean(native_self(self)) ? "true" : "false"));
}

ExecutionResult boolean_value_of(const Value& self) {
  return native_value(Value::boolean(to_boolean(native_self(self))));
}

ExecutionResult int_construct(const Value& self, const std::vector<Value>& arguments) {
  (void)self;
  if (arguments.empty()) {
    return native_value(Value::int32(0));
  }
  return native_value(Value::int32(to_int32(arguments[0])));
}

ExecutionResult int_to_string(const Value& self, const std::vector<Value>& arguments) {
  const std::int32_t value = to_int32(native_self(self));
  const Value radix_value = argument_at(arguments, 0);
  if (!radix_value.is_undefined()) {
    const double radix = to_number(radix_value);
    if (!std::isnan(radix) && radix >= 2.0 && radix <= 36.0 && std::floor(radix) == radix) {
      return native_value(
          Value::string(radix_string(value, static_cast<std::uint32_t>(radix))));
    }
  }
  return native_value(Value::string(std::to_string(value)));
}

ExecutionResult int_value_of(const Value& self) {
  return native_value(Value::int32(to_int32(native_self(self))));
}

ExecutionResult uint_construct(const Value& self, const std::vector<Value>& arguments) {
  (void)self;
  if (arguments.empty()) {
    return native_value(Value::uint32(0));
  }
  return native_value(Value::uint32(to_uint32(arguments[0])));
}

ExecutionResult uint_to_string(const Value& self, const std::vector<Value>& arguments) {
  const std::uint32_t value = to_uint32(native_self(self));
  const Value radix_value = argument_at(arguments, 0);
  if (!radix_value.is_undefined()) {
    const double radix = to_number(radix_value);
    if (!std::isnan(radix) && radix >= 2.0 && radix <= 36.0 && std::floor(radix) == radix) {
      return native_value(Value::string(
          radix_string(static_cast<std::int64_t>(value), static_cast<std::uint32_t>(radix))));
    }
  }
  return native_value(Value::string(std::to_string(value)));
}

ExecutionResult uint_value_of(const Value& self) {
  return native_value(Value::uint32(to_uint32(native_self(self))));
}

}

bool try_primitive_native(Interpreter& interpreter, native::Id id, const Value& self,
                          const std::vector<Value>& arguments, std::size_t depth,
                          ExecutionResult& out) {
  (void)interpreter;
  (void)depth;
  switch (id) {
    case native::Id::number_construct:
      out = number_construct(self, arguments);
      return true;
    case native::Id::number_to_string:
      out = number_to_string(self, arguments);
      return true;
    case native::Id::number_to_fixed:
      out = number_to_fixed(self, arguments);
      return true;
    case native::Id::number_to_exponential:
      out = number_to_exponential(self, arguments);
      return true;
    case native::Id::number_to_precision:
      out = number_to_precision(interpreter, self, arguments);
      return true;
    case native::Id::number_value_of:
      out = number_value_of(self);
      return true;
    case native::Id::boolean_construct:
      out = boolean_construct(self, arguments);
      return true;
    case native::Id::boolean_to_string:
      out = boolean_to_string(self);
      return true;
    case native::Id::boolean_value_of:
      out = boolean_value_of(self);
      return true;
    case native::Id::int_construct:
      out = int_construct(self, arguments);
      return true;
    case native::Id::int_to_string:
      out = int_to_string(self, arguments);
      return true;
    case native::Id::int_value_of:
      out = int_value_of(self);
      return true;
    case native::Id::uint_construct:
      out = uint_construct(self, arguments);
      return true;
    case native::Id::uint_to_string:
      out = uint_to_string(self, arguments);
      return true;
    case native::Id::uint_value_of:
      out = uint_value_of(self);
      return true;
    default:
      return false;
  }
}

}

// --- Merged from native/native_shared.cpp ---
namespace fo4::avm2 {

SharedObjectObject::SharedObjectObject(Class* shared_class) : Object(ObjectKind::Object) {
  if (shared_class != nullptr) {
    set_instance_class(shared_class);
    if (shared_class->prototype_object != nullptr) {
      set_prototype(shared_class->prototype_object);
    }
  }
  set_dynamic(true);
  data = Value::object(std::make_shared<Object>(ObjectKind::Object));
}

namespace {

Class* class_from_self(const Value& self) {
  if (!self.is_object() || self.as_object()->kind() != ObjectKind::Class) {
    return nullptr;
  }
  return static_cast<const ClassObject&>(*self.as_object()).represented_class();
}

SharedObjectObject* shared_self(const Value& self) {
  if (!self.is_object()) {
    return nullptr;
  }
  const Class* klass = self.as_object()->instance_class();
  if (klass == nullptr || klass->name != "flash.net::SharedObject") {
    return nullptr;
  }
  return static_cast<SharedObjectObject*>(self.as_object().get());
}

Value empty_object(Interpreter& interpreter) {
  Class* object_class = const_cast<Class*>(interpreter.runtime().find_class("Object"));
  if (object_class == nullptr) {
    return Value::object(std::make_shared<Object>(ObjectKind::Object));
  }
  return Value::object(interpreter.make_instance(*object_class));
}

ExecutionResult shared_get_local(Interpreter& interpreter, const Value& self,
                                 const std::vector<Value>& arguments) {
  Class* shared_class = class_from_self(self);
  if (shared_class == nullptr) {
    return native_value(Value::null());
  }
  const std::string name = to_string(argument_at(arguments, 0));
  if (!shared_object_name_ok(name)) {
    return native_value(Value::null());
  }
  auto shared = std::make_shared<SharedObjectObject>(shared_class);
  shared->name = name;
  const std::optional<std::vector<std::uint8_t>> stored =
      interpreter.runtime().host().read_storage(name);
  if (stored.has_value()) {
    Value decoded;
    if (decode_amf3(*stored, decoded) && decoded.is_object()) {
      shared->data = std::move(decoded);
    }
  }
  return native_value(Value::object(std::move(shared)));
}

ExecutionResult shared_data_get(const Value& self) {
  SharedObjectObject* shared = shared_self(self);
  if (shared == nullptr) {
    return native_value(Value::undefined());
  }
  return native_value(shared->data);
}

ExecutionResult shared_data_set(const Value& self, const std::vector<Value>& arguments) {
  SharedObjectObject* shared = shared_self(self);
  if (shared != nullptr) {
    shared->data = argument_at(arguments, 0);
    shared->dirty = true;
  }
  return native_value(Value::undefined());
}

ExecutionResult shared_flush(Interpreter& interpreter, const Value& self) {
  SharedObjectObject* shared = shared_self(self);
  if (shared == nullptr) {
    return native_value(Value::boolean(false));
  }
  const std::vector<std::uint8_t> bytes = encode_amf3(shared->data);
  const bool written = interpreter.runtime().host().write_storage(shared->name, bytes);
  if (written) {
    shared->dirty = false;
  }
  return native_value(Value::boolean(written));
}

ExecutionResult shared_clear(Interpreter& interpreter, const Value& self) {
  SharedObjectObject* shared = shared_self(self);
  if (shared != nullptr) {
    shared->data = empty_object(interpreter);
    shared->dirty = false;
  }
  return native_value(Value::undefined());
}

ExecutionResult shared_close(const Value& self) {
  (void)self;
  return native_value(Value::undefined());
}

}

bool try_shared_native(Interpreter& interpreter, native::Id id, const Value& self,
                       const std::vector<Value>& arguments, std::size_t depth,
                       ExecutionResult& out) {
  (void)depth;
  switch (id) {
    case native::Id::shared_get_local:
      out = shared_get_local(interpreter, self, arguments);
      return true;
    case native::Id::shared_data_get:
      out = shared_data_get(self);
      return true;
    case native::Id::shared_data_set:
      out = shared_data_set(self, arguments);
      return true;
    case native::Id::shared_flush:
      out = shared_flush(interpreter, self);
      return true;
    case native::Id::shared_clear:
      out = shared_clear(interpreter, self);
      return true;
    case native::Id::shared_close:
      out = shared_close(self);
      return true;
    default:
      return false;
  }
}

}

// --- Merged from native/native_math.cpp ---
namespace fo4::avm2 {

namespace {

double number_argument(const std::vector<Value>& arguments, std::size_t index) {
  return to_number(argument_at(arguments, index));
}

ExecutionResult math_unary(const std::vector<Value>& arguments, double (*operation)(double)) {
  return native_value(Value::number(operation(number_argument(arguments, 0))));
}

ExecutionResult math_abs(const std::vector<Value>& arguments) {
  return native_value(Value::number(std::fabs(number_argument(arguments, 0))));
}

ExecutionResult math_min(const std::vector<Value>& arguments) {
  if (arguments.empty()) {
    return native_value(Value::number(std::numeric_limits<double>::infinity()));
  }
  double result = number_argument(arguments, 0);
  for (std::size_t index = 1; index < arguments.size(); ++index) {
    const double value = number_argument(arguments, index);
    if (std::isnan(value)) {
      return native_value(Value::number(value));
    }
    result = value < result ? value : result;
  }
  return native_value(Value::number(result));
}

ExecutionResult math_max(const std::vector<Value>& arguments) {
  if (arguments.empty()) {
    return native_value(Value::number(-std::numeric_limits<double>::infinity()));
  }
  double result = number_argument(arguments, 0);
  for (std::size_t index = 1; index < arguments.size(); ++index) {
    const double value = number_argument(arguments, index);
    if (std::isnan(value)) {
      return native_value(Value::number(value));
    }
    result = value > result ? value : result;
  }
  return native_value(Value::number(result));
}

ExecutionResult math_round(const std::vector<Value>& arguments) {
  const double value = number_argument(arguments, 0);
  if (std::isnan(value) || std::isinf(value)) {
    return native_value(Value::number(value));
  }
  return native_value(Value::number(std::floor(value + 0.5)));
}

ExecutionResult math_pow(const std::vector<Value>& arguments) {
  return native_value(Value::number(
      std::pow(number_argument(arguments, 0), number_argument(arguments, 1))));
}

ExecutionResult math_atan2(const std::vector<Value>& arguments) {
  return native_value(Value::number(
      std::atan2(number_argument(arguments, 0), number_argument(arguments, 1))));
}

}

bool try_math_native(Interpreter& interpreter, native::Id id, const Value& self,
                     const std::vector<Value>& arguments, std::size_t depth,
                     ExecutionResult& out) {
  (void)self;
  (void)depth;
  switch (id) {
    case native::Id::math_abs:
      out = math_abs(arguments);
      return true;
    case native::Id::math_min:
      out = math_min(arguments);
      return true;
    case native::Id::math_max:
      out = math_max(arguments);
      return true;
    case native::Id::math_floor:
      out = math_unary(arguments, [](double value) { return std::floor(value); });
      return true;
    case native::Id::math_ceil:
      out = math_unary(arguments, [](double value) { return std::ceil(value); });
      return true;
    case native::Id::math_round:
      out = math_round(arguments);
      return true;
    case native::Id::math_sqrt:
      out = math_unary(arguments, [](double value) { return std::sqrt(value); });
      return true;
    case native::Id::math_pow:
      out = math_pow(arguments);
      return true;
    case native::Id::math_random:
      out = native_value(Value::number(interpreter.next_random()));
      return true;
    case native::Id::math_sin:
      out = math_unary(arguments, [](double value) { return std::sin(value); });
      return true;
    case native::Id::math_cos:
      out = math_unary(arguments, [](double value) { return std::cos(value); });
      return true;
    case native::Id::math_tan:
      out = math_unary(arguments, [](double value) { return std::tan(value); });
      return true;
    case native::Id::math_atan2:
      out = math_atan2(arguments);
      return true;
    case native::Id::math_acos:
      out = math_unary(arguments, [](double value) { return std::acos(value); });
      return true;
    case native::Id::math_asin:
      out = math_unary(arguments, [](double value) { return std::asin(value); });
      return true;
    case native::Id::math_atan:
      out = math_unary(arguments, [](double value) { return std::atan(value); });
      return true;
    case native::Id::math_log:
      out = math_unary(arguments, [](double value) { return std::log(value); });
      return true;
    case native::Id::math_exp:
      out = math_unary(arguments, [](double value) { return std::exp(value); });
      return true;
    default:
      return false;
  }
}

}
