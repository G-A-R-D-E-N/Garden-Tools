#include <fo4/abc/compile_as3.hpp>

#include "compile_as3_compiler.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::abc {

using as3::Compiler;
using as3::compile_parsed;
using as3::declare_member;
using as3::build_class;
using as3::remove_member;
using as3::rename_member;
using as3::replace_member;
using as3::add_interface_member;
using as3::build_interface;

bool compile_as3_method(AbcFile& file, std::uint32_t method_index, std::string_view source,
                        As3CompileError& error) {
  error = {};
  std::size_t body = 0;
  while (body < file.bodies.size() && file.bodies[body].method != method_index) ++body;
  if (method_index >= file.methods.size() || body >= file.bodies.size()) {
    error.message = "this method has no body to compile into";
    return false;
  }
  try {
    const as3::Source parsed = as3::parse_source(source);
    if (!parsed.signature && parsed.body.empty()) {
      error.message = "there is no code to compile";
      return false;
    }
    AbcFile edited = file;
    Compiler compiler(edited, method_index, static_cast<std::uint32_t>(body));
    const std::vector<std::uint8_t> code = compiler.run(parsed);
    std::string message;
    if (compiler.commit(code, message) != AbcEditStatus::Ok) {
      error.message = message;
      return false;
    }
    file = std::move(edited);
    return true;
  } catch (const as3::Failure& failure) {
    error.line = failure.line;
    error.column = failure.column;
    error.message = failure.message;
    return false;
  }
}

namespace {

template <typename Edit>
bool apply_edit(AbcFile& file, As3CompileError& error, Edit&& edit) {
  error = {};
  try {
    AbcFile edited = file;
    edit(edited);
    std::vector<std::uint8_t> encoded;
    if (edited.serialize(encoded) != AbcStatus::Ok) throw as3::Failure{1, 1, "the edited block does not encode"};
    file = std::move(edited);
    return true;
  } catch (const as3::Failure& failure) {
    error = {failure.line, failure.column, failure.message};
    return false;
  }
}

}  // namespace

bool add_as3_member(AbcFile& file, std::uint32_t class_index, std::string_view source,
                    As3CompileError& error) {
  return apply_edit(file, error, [&](AbcFile& edited) {
    if (class_index >= edited.instances.size() || class_index >= edited.classes.size()) {
      throw as3::Failure{1, 1, "no such class"};
    }
    const as3::Source parsed = as3::parse_member(source);
    if (edited.instances[class_index].is_interface()) {
      add_interface_member(edited, class_index, parsed);
      return;
    }
    if (const auto method = declare_member(edited, class_index, parsed)) compile_parsed(edited, *method, parsed);
  });
}

bool replace_as3_member(AbcFile& file, std::uint32_t class_index, std::string_view source,
                        As3CompileError& error) {
  return apply_edit(file, error, [&](AbcFile& edited) {
    replace_member(edited, class_index, as3::parse_member(source));
  });
}

bool remove_as3_member(AbcFile& file, std::uint32_t class_index, std::string_view name,
                       As3CompileError& error) {
  return apply_edit(file, error, [&](AbcFile& edited) { remove_member(edited, class_index, name); });
}

bool rename_as3_member(AbcFile& file, std::uint32_t class_index, std::string_view name, std::string_view renamed,
                       As3CompileError& error) {
  return apply_edit(file, error, [&](AbcFile& edited) {
    rename_member(edited, class_index, name, std::string(renamed));
  });
}

bool add_as3_class(AbcFile& file, std::string_view source, As3CompileError& error) {
  return apply_edit(file, error, [&](AbcFile& edited) {
    const as3::ClassSource declared = as3::parse_class(source);
    if (declared.is_interface) {
      build_interface(edited, declared);
    } else {
      build_class(edited, declared);
    }
  });
}

}  // namespace fo4::abc
