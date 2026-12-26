#pragma once

#include <fo4/abc/abc.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace fo4::abc {

struct As3CompileError {
  std::size_t line{0};
  std::size_t column{0};
  std::string message;
};

/* Requires a method that has a body; only the body changes and a refusal leaves the file unchanged. */
bool compile_as3_method(AbcFile& file, std::uint32_t method_index, std::string_view source,
                        As3CompileError& error);

/* Adds one declared function, accessor, var or const to a class; the file is unchanged on failure. */
bool add_as3_member(AbcFile& file, std::uint32_t class_index, std::string_view source,
                    As3CompileError& error);

/* Replaces one function's signature and body; refuses changes that in-file callers or overrides would break. */
bool replace_as3_member(AbcFile& file, std::uint32_t class_index, std::string_view source,
                        As3CompileError& error);

/* Takes "name" or "static name"; refused while live code in the file still uses it. */
bool remove_as3_member(AbcFile& file, std::uint32_t class_index, std::string_view name,
                       As3CompileError& error);

/* Refused when any use could not be rewritten safely. */
bool rename_as3_member(AbcFile& file, std::uint32_t class_index, std::string_view name, std::string_view renamed,
                       As3CompileError& error);

/* Adds one class declaration with its members and a script that creates it; the file is unchanged on failure. */
bool add_as3_class(AbcFile& file, std::string_view source, As3CompileError& error);

}  // namespace fo4::abc
