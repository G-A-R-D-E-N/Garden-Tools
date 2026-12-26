#include <fo4/avm2/value.hpp>
#include <fo4/avm2/runtime.hpp>
#include <fo4/avm2/display.hpp>

#include "../native_internal.hpp"

#include <cstddef>
#include <cstdint>
#include <regex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <fo4/avm2/events.hpp>
#include <algorithm>
#include <cmath>
#include <memory>

// --- Merged from native/native_regexp.cpp ---
namespace fo4::avm2 {

namespace {

/* std::regex recurses per input character, so inputs are capped to keep a hostile movie off the native stack. */
constexpr std::size_t kMaxRegExpInput = 8192;

struct Pattern {
  std::wregex regex;
  Object* holder{nullptr};
  bool global{false};
};

Value property_of(const Object& object, const char* name) {
  Value value;
  if (!object.read_value(builtin_name(name), value)) {
    return Value::undefined();
  }
  return value;
}

void set_property(Object& object, const char* name, Value value) {
  object.write_value(builtin_name(name), std::move(value));
}

std::wstring wide_units(std::u16string_view units) {
  std::wstring wide;
  wide.reserve(units.size());
  for (const char16_t unit : units) {
    wide.push_back(static_cast<wchar_t>(unit));
  }
  return wide;
}

std::string text_of(std::wstring_view wide) {
  std::u16string units;
  units.reserve(wide.size());
  for (const wchar_t unit : wide) {
    units.push_back(static_cast<char16_t>(unit));
  }
  return utf8_from_utf16(units);
}

bool compile(Interpreter& interpreter, const std::string& source, const std::string& flags,
             std::wregex& regex, ExecutionResult& error) {
  auto options = std::regex_constants::ECMAScript;
  for (const char flag : flags) {
    if (flag == 'i') {
      options |= std::regex_constants::icase;
    } else if (flag == 'm' || flag == 's' || flag == 'x') {
      error = interpreter.throw_error(
          "Error", std::string("RegExp flag '") + flag + "' is not implemented");
      return false;
    } else if (flag != 'g') {
      error = interpreter.throw_error("SyntaxError",
                                      std::string("Invalid RegExp flag '") + flag + "'");
      return false;
    }
  }
  try {
    regex.assign(wide_units(utf16_from_utf8(source)), options);
  } catch (const std::regex_error& failure) {
    error = interpreter.throw_error("SyntaxError",
                                    "Invalid RegExp /" + source + "/: " + failure.what());
    return false;
  }
  return true;
}

std::string flags_of(const Object& holder) {
  std::string flags;
  if (to_boolean(property_of(holder, "global"))) {
    flags += 'g';
  }
  if (to_boolean(property_of(holder, "ignoreCase"))) {
    flags += 'i';
  }
  return flags;
}

bool pattern_of(Interpreter& interpreter, const Value& value, Pattern& pattern,
                ExecutionResult& error) {
  if (is_regexp_value(value)) {
    pattern.holder = value.as_object().get();
    pattern.global = to_boolean(property_of(*pattern.holder, "global"));
    return compile(interpreter, to_string(property_of(*pattern.holder, "source")),
                   flags_of(*pattern.holder), pattern.regex, error);
  }
  const std::string source = value.is_undefined() ? std::string{} : to_string(value);
  return compile(interpreter, source, {}, pattern.regex, error);
}

bool bounded(Interpreter& interpreter, const std::wstring& wide, ExecutionResult& error) {
  if (wide.size() <= kMaxRegExpInput) {
    return true;
  }
  error = interpreter.throw_error("Error", "RegExp input is longer than " +
                                               std::to_string(kMaxRegExpInput) + " characters");
  return false;
}

bool search_from(const Pattern& pattern, const std::wstring& wide, std::size_t start,
                 std::wsmatch& match, bool anchored = false) {
  auto flags = start > 0 ? std::regex_constants::match_prev_avail
                         : std::regex_constants::match_default;
  if (anchored) {
    flags |= std::regex_constants::match_continuous;
  }
  return std::regex_search(wide.cbegin() + static_cast<std::ptrdiff_t>(start), wide.cend(), match,
                           pattern.regex, flags);
}

Value group_value(const std::wsmatch& match, std::size_t group) {
  if (!match[group].matched) {
    return Value::undefined();
  }
  return Value::string(text_of(match[group].str()));
}

ExecutionResult match_array(Interpreter& interpreter, const std::wsmatch& match, std::size_t index,
                            const std::string& input) {
  std::vector<Value> groups;
  for (std::size_t group = 0; group < match.size(); ++group) {
    groups.push_back(group_value(match, group));
  }
  auto array = interpreter.make_array(std::move(groups));
  set_property(*array, "index", Value::int32(static_cast<std::int32_t>(index)));
  set_property(*array, "input", Value::string(input));
  return native_value(Value::object(std::move(array)));
}

ExecutionResult regexp_exec(Interpreter& interpreter, const Value& self,
                            const std::vector<Value>& arguments, bool test_only) {
  Pattern pattern;
  ExecutionResult error;
  if (!is_regexp_value(self)) {
    return interpreter.throw_error("TypeError", "RegExp method called on a non-RegExp receiver");
  }
  if (!pattern_of(interpreter, self, pattern, error)) {
    return error;
  }
  const std::string input = to_string(argument_at(arguments, 0));
  const std::wstring wide = wide_units(utf16_from_utf8(input));
  if (!bounded(interpreter, wide, error)) {
    return error;
  }
  std::size_t start = 0;
  if (pattern.global) {
    const std::int32_t last = to_int32(property_of(*pattern.holder, "lastIndex"));
    if (last < 0 || static_cast<std::size_t>(last) > wide.size()) {
      set_property(*pattern.holder, "lastIndex", Value::int32(0));
      return native_value(test_only ? Value::boolean(false) : Value::null());
    }
    start = static_cast<std::size_t>(last);
  }
  std::wsmatch match;
  if (!search_from(pattern, wide, start, match)) {
    if (pattern.global) {
      set_property(*pattern.holder, "lastIndex", Value::int32(0));
    }
    return native_value(test_only ? Value::boolean(false) : Value::null());
  }
  const std::size_t index = start + static_cast<std::size_t>(match.position(0));
  if (pattern.global) {
    set_property(*pattern.holder, "lastIndex",
                 Value::int32(static_cast<std::int32_t>(index + match.length(0))));
  }
  if (test_only) {
    return native_value(Value::boolean(true));
  }
  return match_array(interpreter, match, index, input);
}

ExecutionResult regexp_construct(Interpreter& interpreter, const Value& self,
                                 const std::vector<Value>& arguments) {
  const Value first = argument_at(arguments, 0);
  const Value second = argument_at(arguments, 1);
  Class* klass = nullptr;
  if (self.is_object() && self.as_object()->kind() == ObjectKind::Class) {
    klass = static_cast<const ClassObject&>(*self.as_object()).represented_class();
  }
  if (klass == nullptr) {
    klass = const_cast<Class*>(interpreter.runtime().find_class("RegExp"));
  }
  if (klass == nullptr) {
    return interpreter.throw_error("TypeError", "RegExp class is not linked");
  }
  std::string source;
  std::string flags;
  if (is_regexp_value(first)) {
    if (!second.is_undefined()) {
      return interpreter.throw_error("TypeError",
                                     "RegExp flags cannot be given when copying a RegExp");
    }
    source = to_string(property_of(*first.as_object(), "source"));
    flags = flags_of(*first.as_object());
  } else {
    source = first.is_undefined() ? std::string{} : to_string(first);
    flags = second.is_undefined() ? std::string{} : to_string(second);
  }
  std::wregex check;
  ExecutionResult error;
  if (!compile(interpreter, source, flags, check, error)) {
    return error;
  }
  auto instance = interpreter.make_instance(*klass);
  set_property(*instance, "source", Value::string(source));
  set_property(*instance, "global", Value::boolean(flags.find('g') != std::string::npos));
  set_property(*instance, "ignoreCase", Value::boolean(flags.find('i') != std::string::npos));
  set_property(*instance, "multiline", Value::boolean(false));
  set_property(*instance, "dotall", Value::boolean(false));
  set_property(*instance, "extended", Value::boolean(false));
  set_property(*instance, "lastIndex", Value::int32(0));
  return native_value(Value::object(std::move(instance)));
}

void append_substitution(std::wstring& out, std::wstring_view replacement,
                         const std::wsmatch& match, const std::wstring& wide, std::size_t index) {
  for (std::size_t at = 0; at < replacement.size(); ++at) {
    const wchar_t unit = replacement[at];
    if (unit != L'$' || at + 1 >= replacement.size()) {
      out.push_back(unit);
      continue;
    }
    const wchar_t next = replacement[at + 1];
    if (next == L'$') {
      out.push_back(L'$');
      ++at;
    } else if (next == L'&') {
      out.append(match[0].first, match[0].second);
      ++at;
    } else if (next == L'`') {
      out.append(wide, 0, index);
      ++at;
    } else if (next == L'\'') {
      out.append(wide, index + static_cast<std::size_t>(match.length(0)));
      ++at;
    } else if (next >= L'0' && next <= L'9') {
      std::size_t group = static_cast<std::size_t>(next - L'0');
      std::size_t used = 1;
      if (at + 2 < replacement.size() && replacement[at + 2] >= L'0' && replacement[at + 2] <= L'9') {
        const std::size_t two = group * 10 + static_cast<std::size_t>(replacement[at + 2] - L'0');
        if (two > 0 && two < match.size()) {
          group = two;
          used = 2;
        }
      }
      if (group == 0 || group >= match.size()) {
        out.push_back(unit);
        continue;
      }
      if (match[group].matched) {
        out.append(match[group].first, match[group].second);
      }
      at += used;
    } else {
      out.push_back(unit);
    }
  }
}

}  // namespace

bool is_regexp_value(const Value& value) {
  if (!value.is_object()) {
    return false;
  }
  const Class* klass = value.as_object()->instance_class();
  return klass != nullptr && klass->name == "RegExp";
}

namespace {

ExecutionResult regexp_string_match_unguarded(Interpreter& interpreter, const std::string& text,
                                    const Value& pattern_value) {
  Pattern pattern;
  ExecutionResult error;
  if (!pattern_of(interpreter, pattern_value, pattern, error)) {
    return error;
  }
  const std::wstring wide = wide_units(utf16_from_utf8(text));
  if (!bounded(interpreter, wide, error)) {
    return error;
  }
  if (!pattern.global) {
    std::wsmatch match;
    if (!search_from(pattern, wide, 0, match)) {
      return native_value(Value::null());
    }
    return match_array(interpreter, match, static_cast<std::size_t>(match.position(0)), text);
  }
  std::vector<Value> found;
  for (auto it = std::wsregex_iterator(wide.cbegin(), wide.cend(), pattern.regex);
       it != std::wsregex_iterator(); ++it) {
    found.push_back(Value::string(text_of((*it)[0].str())));
  }
  set_property(*pattern.holder, "lastIndex", Value::int32(0));
  if (found.empty()) {
    return native_value(Value::null());
  }
  return native_value(Value::object(interpreter.make_array(std::move(found))));
}

ExecutionResult regexp_string_search_unguarded(Interpreter& interpreter, const std::string& text,
                                     const Value& pattern_value) {
  Pattern pattern;
  ExecutionResult error;
  if (!pattern_of(interpreter, pattern_value, pattern, error)) {
    return error;
  }
  const std::wstring wide = wide_units(utf16_from_utf8(text));
  if (!bounded(interpreter, wide, error)) {
    return error;
  }
  std::wsmatch match;
  if (!search_from(pattern, wide, 0, match)) {
    return native_value(Value::int32(-1));
  }
  return native_value(Value::int32(static_cast<std::int32_t>(match.position(0))));
}

ExecutionResult regexp_string_replace_unguarded(Interpreter& interpreter, const std::string& text,
                                      const Value& pattern_value, const Value& replacement,
                                      std::size_t depth) {
  Pattern pattern;
  ExecutionResult error;
  if (!pattern_of(interpreter, pattern_value, pattern, error)) {
    return error;
  }
  const std::wstring wide = wide_units(utf16_from_utf8(text));
  if (!bounded(interpreter, wide, error)) {
    return error;
  }
  const bool call = replacement.is_object() && replacement.as_object()->kind() == ObjectKind::Function;
  const std::wstring template_text = call ? std::wstring{} : wide_units(utf16_from_utf8(to_string(replacement)));
  std::wstring out;
  std::size_t copied = 0;
  for (auto it = std::wsregex_iterator(wide.cbegin(), wide.cend(), pattern.regex);
       it != std::wsregex_iterator(); ++it) {
    const std::wsmatch& match = *it;
    const std::size_t index = static_cast<std::size_t>(match.position(0));
    out.append(wide, copied, index - copied);
    if (call) {
      std::vector<Value> call_arguments;
      for (std::size_t group = 0; group < match.size(); ++group) {
        call_arguments.push_back(group_value(match, group));
      }
      call_arguments.push_back(Value::int32(static_cast<std::int32_t>(index)));
      call_arguments.push_back(Value::string(text));
      ExecutionResult called = interpreter.call_function(
          static_cast<const FunctionObject&>(*replacement.as_object()), Value::undefined(),
          std::move(call_arguments), depth + 1);
      if (!called.ok()) {
        return called;
      }
      out += wide_units(utf16_from_utf8(to_string(called.value)));
    } else {
      append_substitution(out, template_text, match, wide, index);
    }
    copied = index + static_cast<std::size_t>(match.length(0));
    if (!pattern.global) {
      break;
    }
  }
  out.append(wide, copied);
  if (pattern.global && pattern.holder != nullptr) {
    set_property(*pattern.holder, "lastIndex", Value::int32(0));
  }
  return native_value(Value::string(text_of(out)));
}

ExecutionResult regexp_string_split_unguarded(Interpreter& interpreter, const std::string& text,
                                    const Value& pattern_value, std::uint32_t limit) {
  Pattern pattern;
  ExecutionResult error;
  if (!pattern_of(interpreter, pattern_value, pattern, error)) {
    return error;
  }
  const std::wstring wide = wide_units(utf16_from_utf8(text));
  if (!bounded(interpreter, wide, error)) {
    return error;
  }
  std::vector<Value> parts;
  const auto full = [&parts, limit] { return parts.size() >= limit; };
  if (limit == 0) {
    return native_value(Value::object(interpreter.make_array({})));
  }
  if (wide.empty()) {
    std::wsmatch match;
    if (!search_from(pattern, wide, 0, match, true)) {
      parts.push_back(Value::string(std::string{}));
    }
    return native_value(Value::object(interpreter.make_array(std::move(parts))));
  }
  std::size_t piece = 0;
  std::size_t from = 0;
  while (from < wide.size()) {
    std::wsmatch match;
    if (!search_from(pattern, wide, from, match)) {
      break;
    }
    const std::size_t begin = from + static_cast<std::size_t>(match.position(0));
    const std::size_t end = begin + static_cast<std::size_t>(match.length(0));
    if (begin >= wide.size()) {
      break;
    }
    if (end == piece) {
      from = begin + 1;
      continue;
    }
    parts.push_back(Value::string(text_of(std::wstring_view(wide).substr(piece, begin - piece))));
    if (full()) {
      return native_value(Value::object(interpreter.make_array(std::move(parts))));
    }
    for (std::size_t group = 1; group < match.size(); ++group) {
      parts.push_back(group_value(match, group));
      if (full()) {
        return native_value(Value::object(interpreter.make_array(std::move(parts))));
      }
    }
    piece = end;
    from = end;
  }
  parts.push_back(Value::string(text_of(std::wstring_view(wide).substr(piece))));
  return native_value(Value::object(interpreter.make_array(std::move(parts))));
}

}  // namespace

/* A matcher may refuse a pattern at run time (MSVC reports stack and complexity limits this way), so every entry point maps that to an AS3 Error. */
namespace {

template <typename Body>
ExecutionResult guarded(Interpreter& interpreter, Body&& body) {
  try {
    return body();
  } catch (const std::regex_error& failure) {
    return interpreter.throw_error("Error", std::string("RegExp could not run: ") + failure.what());
  }
}

}  // namespace

ExecutionResult regexp_string_match(Interpreter& interpreter, const std::string& text,
                                    const Value& pattern) {
  return guarded(interpreter, [&] { return regexp_string_match_unguarded(interpreter, text, pattern); });
}

ExecutionResult regexp_string_search(Interpreter& interpreter, const std::string& text,
                                     const Value& pattern) {
  return guarded(interpreter, [&] { return regexp_string_search_unguarded(interpreter, text, pattern); });
}

ExecutionResult regexp_string_replace(Interpreter& interpreter, const std::string& text,
                                      const Value& pattern, const Value& replacement,
                                      std::size_t depth) {
  return guarded(interpreter, [&] {
    return regexp_string_replace_unguarded(interpreter, text, pattern, replacement, depth);
  });
}

ExecutionResult regexp_string_split(Interpreter& interpreter, const std::string& text,
                                    const Value& pattern, std::uint32_t limit) {
  return guarded(interpreter, [&] { return regexp_string_split_unguarded(interpreter, text, pattern, limit); });
}

bool try_regexp_native(Interpreter& interpreter, native::Id id, const Value& self,
                       const std::vector<Value>& arguments, std::size_t depth,
                       ExecutionResult& out) {
  (void)depth;
  switch (id) {
    case native::Id::regexp_construct:
      out = regexp_construct(interpreter, self, arguments);
      return true;
    case native::Id::regexp_test:
      out = guarded(interpreter, [&] { return regexp_exec(interpreter, self, arguments, true); });
      return true;
    case native::Id::regexp_exec:
      out = guarded(interpreter, [&] { return regexp_exec(interpreter, self, arguments, false); });
      return true;
    default:
      return false;
  }
}

}  // namespace fo4::avm2

// --- Merged from native/native_bytearray.cpp ---
namespace fo4::avm2 {

ByteArrayObject::ByteArrayObject(Class* byte_array_class) : Object(ObjectKind::ByteArray) {
  if (byte_array_class != nullptr) {
    set_instance_class(byte_array_class);
    if (byte_array_class->prototype_object != nullptr) {
      set_prototype(byte_array_class->prototype_object);
    }
  }
}

namespace {

void add_constant(Class& klass, const char* name, Value value, std::uint32_t& next_slot) {
  Trait trait;
  trait.multiname = builtin_name(name);
  trait.kind = TraitKind::Const;
  trait.slot_id = next_slot;
  next_slot += 1;
  trait.has_default = true;
  trait.default_value = std::move(value);
  klass.class_traits.push_back(std::move(trait));
}

void add_instance_trait(Class& klass, const char* name, TraitKind kind, native::Id id) {
  auto function = std::make_shared<FunctionObject>(name, nullptr, kNoMethod);
  function->set_native_id(static_cast<std::uint32_t>(id));
  function->set_owner_class(&klass);
  Trait trait;
  trait.multiname = builtin_name(name);
  trait.kind = kind;
  trait.function = std::move(function);
  klass.instance_traits.push_back(std::move(trait));
}

ByteArrayObject* byte_array_self(const Value& self) {
  if (!self.is_object() || self.as_object()->kind() != ObjectKind::ByteArray) {
    return nullptr;
  }
  return static_cast<ByteArrayObject*>(self.as_object().get());
}

bool to_size(const Value& value, std::size_t& out) {
  const double number = to_number(value);
  if (!std::isfinite(number) || number < 0.0 ||
      number > static_cast<double>(kMaxByteArraySize)) {
    return false;
  }
  out = static_cast<std::size_t>(number);
  return true;
}

ExecutionResult type_error(const char* message) {
  ExecutionResult failure;
  failure.status = InterpreterStatus::TypeError;
  failure.message = message;
  return failure;
}

std::size_t bytes_available(const ByteArrayObject& bytes) {
  return bytes.position() < bytes.length() ? bytes.length() - bytes.position() : std::size_t{0};
}

ExecutionResult bytearray_construct(const Value& self) {
  Class* klass = nullptr;
  if (self.is_object() && self.as_object()->kind() == ObjectKind::Class) {
    klass = static_cast<const ClassObject&>(*self.as_object()).represented_class();
  }
  if (klass == nullptr) {
    return native_value(Value::undefined());
  }
  return native_value(Value::object(std::make_shared<ByteArrayObject>(klass)));
}

ExecutionResult length_set(ByteArrayObject& bytes, const Value& value) {
  std::size_t count = 0;
  if (!to_size(value, count)) {
    return type_error("a ByteArray length must be a non-negative number");
  }
  bytes.resize(count);
  return native_value(Value::undefined());
}

ExecutionResult position_set(ByteArrayObject& bytes, const Value& value) {
  std::size_t offset = 0;
  if (!to_size(value, offset)) {
    return type_error("a ByteArray position must be a non-negative number");
  }
  bytes.set_position(offset);
  return native_value(Value::undefined());
}

ExecutionResult endian_set(ByteArrayObject& bytes, const Value& value) {
  const std::string name = to_string(value);
  if (name != "bigEndian" && name != "littleEndian") {
    return type_error("a ByteArray endian must be bigEndian or littleEndian");
  }
  bytes.set_little_endian(name == "littleEndian");
  return native_value(Value::undefined());
}

ExecutionResult write_byte(ByteArrayObject& bytes, const Value& value) {
  bytes.set_byte_at(bytes.position(), static_cast<std::uint8_t>(to_uint32(value)));
  bytes.set_position(bytes.position() + 1);
  return native_value(Value::undefined());
}

ExecutionResult read_byte(ByteArrayObject& bytes) {
  const std::uint8_t value = bytes.byte_at(bytes.position());
  bytes.set_position(bytes.position() + 1);
  return native_value(Value::int32(static_cast<std::int8_t>(value)));
}

ExecutionResult read_unsigned_byte(ByteArrayObject& bytes) {
  const std::uint8_t value = bytes.byte_at(bytes.position());
  bytes.set_position(bytes.position() + 1);
  return native_value(Value::uint32(value));
}

ExecutionResult write_utf_bytes(ByteArrayObject& bytes, const Value& value) {
  for (const char character : to_string(value)) {
    bytes.set_byte_at(bytes.position(), static_cast<std::uint8_t>(character));
    bytes.set_position(bytes.position() + 1);
  }
  return native_value(Value::undefined());
}

ExecutionResult read_utf_bytes(ByteArrayObject& bytes, const Value& value) {
  std::size_t count = 0;
  if (!to_size(value, count)) {
    return type_error("a ByteArray read length must be a non-negative number");
  }
  count = std::min(count, bytes_available(bytes));
  std::string text;
  for (std::size_t index = 0; index < count; ++index) {
    text.push_back(static_cast<char>(bytes.byte_at(bytes.position() + index)));
  }
  bytes.set_position(bytes.position() + count);
  return native_value(Value::string(std::move(text)));
}

ExecutionResult clear_bytes(ByteArrayObject& bytes) {
  bytes.resize(0);
  bytes.set_position(0);
  return native_value(Value::undefined());
}

ExecutionResult bytearray_member(ByteArrayObject& bytes, native::Id id, const Value& first) {
  switch (id) {
    case native::Id::bytearray_length_get:
      return native_value(Value::number(static_cast<double>(bytes.length())));
    case native::Id::bytearray_length_set:
      return length_set(bytes, first);
    case native::Id::bytearray_position_get:
      return native_value(Value::number(static_cast<double>(bytes.position())));
    case native::Id::bytearray_position_set:
      return position_set(bytes, first);
    case native::Id::bytearray_endian_get:
      return native_value(Value::string(bytes.little_endian() ? "littleEndian" : "bigEndian"));
    case native::Id::bytearray_endian_set:
      return endian_set(bytes, first);
    case native::Id::bytearray_bytes_available_get:
      return native_value(Value::number(static_cast<double>(bytes_available(bytes))));
    case native::Id::bytearray_write_byte:
      return write_byte(bytes, first);
    case native::Id::bytearray_read_byte:
      return read_byte(bytes);
    case native::Id::bytearray_read_unsigned_byte:
      return read_unsigned_byte(bytes);
    case native::Id::bytearray_write_utf_bytes:
      return write_utf_bytes(bytes, first);
    case native::Id::bytearray_read_utf_bytes:
      return read_utf_bytes(bytes, first);
    case native::Id::bytearray_clear:
      return clear_bytes(bytes);
    default:
      return native_value(Value::undefined());
  }
}

}

RuntimeStatus Runtime::install_bytearray_builtins() {
  Class* object_class = const_cast<Class*>(find_class("Object"));
  Class* byte_array = add_builtin_class("ByteArray", "flash.utils", object_class);
  Class* endian = add_builtin_class("Endian", "flash.utils", object_class);
  if (object_class == nullptr || byte_array == nullptr || endian == nullptr) {
    return RuntimeStatus::InvalidTrait;
  }
  byte_array->native_constructor = static_cast<std::uint32_t>(native::Id::bytearray_construct);
  add_instance_trait(*byte_array, "length", TraitKind::Getter, native::Id::bytearray_length_get);
  add_instance_trait(*byte_array, "length", TraitKind::Setter, native::Id::bytearray_length_set);
  add_instance_trait(*byte_array, "position", TraitKind::Getter,
                     native::Id::bytearray_position_get);
  add_instance_trait(*byte_array, "position", TraitKind::Setter,
                     native::Id::bytearray_position_set);
  add_instance_trait(*byte_array, "endian", TraitKind::Getter, native::Id::bytearray_endian_get);
  add_instance_trait(*byte_array, "endian", TraitKind::Setter, native::Id::bytearray_endian_set);
  add_instance_trait(*byte_array, "bytesAvailable", TraitKind::Getter,
                     native::Id::bytearray_bytes_available_get);
  add_instance_trait(*byte_array, "writeByte", TraitKind::Method,
                     native::Id::bytearray_write_byte);
  add_instance_trait(*byte_array, "readByte", TraitKind::Method, native::Id::bytearray_read_byte);
  add_instance_trait(*byte_array, "readUnsignedByte", TraitKind::Method,
                     native::Id::bytearray_read_unsigned_byte);
  add_instance_trait(*byte_array, "writeUTFBytes", TraitKind::Method,
                     native::Id::bytearray_write_utf_bytes);
  add_instance_trait(*byte_array, "readUTFBytes", TraitKind::Method,
                     native::Id::bytearray_read_utf_bytes);
  add_instance_trait(*byte_array, "clear", TraitKind::Method, native::Id::bytearray_clear);

  std::uint32_t endian_slot = 0;
  add_constant(*endian, "BIG_ENDIAN", Value::string("bigEndian"), endian_slot);
  add_constant(*endian, "LITTLE_ENDIAN", Value::string("littleEndian"), endian_slot);
  return RuntimeStatus::Ok;
}

bool try_bytearray_native(Interpreter& interpreter, native::Id id, const Value& self,
                          const std::vector<Value>& arguments, std::size_t depth,
                          ExecutionResult& out) {
  (void)interpreter;
  (void)depth;
  if (id == native::Id::bytearray_construct) {
    out = bytearray_construct(self);
    return true;
  }
  if (id < native::Id::bytearray_length_get || id > native::Id::bytearray_clear) {
    return false;
  }
  ByteArrayObject* bytes = byte_array_self(self);
  out = bytes == nullptr ? native_value(Value::undefined())
                         : bytearray_member(*bytes, id, argument_at(arguments, 0));
  return true;
}

}
