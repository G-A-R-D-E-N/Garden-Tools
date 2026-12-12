#include <fo4/avm2/coercion.hpp>
#include <fo4/avm2/interpreter.hpp>
#include <fo4/avm2/name.hpp>
#include <fo4/avm2/object.hpp>
#include <fo4/avm2/text.hpp>
#include <fo4/avm2/value.hpp>

#include "../native_internal.hpp"

#include <cstddef>
#include <cstdint>
#include <regex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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
