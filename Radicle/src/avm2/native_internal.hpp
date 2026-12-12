#pragma once

#include <fo4/avm2/interpreter.hpp>
#include <fo4/avm2/name.hpp>
#include <fo4/avm2/value.hpp>

#include "native_ids.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::avm2 {

/* Each builtin family must report whether it handled the call. */
bool try_object_native(Interpreter& interpreter, native::Id id, const Value& self,
                       const std::vector<Value>& arguments, std::size_t depth,
                       ExecutionResult& out);
bool try_function_native(Interpreter& interpreter, native::Id id, const Value& self,
                         const std::vector<Value>& arguments, std::size_t depth,
                         ExecutionResult& out);
bool try_primitive_native(Interpreter& interpreter, native::Id id, const Value& self,
                          const std::vector<Value>& arguments, std::size_t depth,
                          ExecutionResult& out);
bool try_math_native(Interpreter& interpreter, native::Id id, const Value& self,
                     const std::vector<Value>& arguments, std::size_t depth,
                     ExecutionResult& out);
bool try_top_native(Interpreter& interpreter, native::Id id, const Value& self,
                    const std::vector<Value>& arguments, std::size_t depth,
                    ExecutionResult& out);
bool try_string_native(Interpreter& interpreter, native::Id id, const Value& self,
                       const std::vector<Value>& arguments, std::size_t depth,
                       ExecutionResult& out);
bool try_array_native(Interpreter& interpreter, native::Id id, const Value& self,
                      const std::vector<Value>& arguments, std::size_t depth,
                      ExecutionResult& out);
bool try_error_native(Interpreter& interpreter, native::Id id, const Value& self,
                      const std::vector<Value>& arguments, std::size_t depth,
                      ExecutionResult& out);
bool try_display_native(Interpreter& interpreter, native::Id id, const Value& self,
                        const std::vector<Value>& arguments, std::size_t depth,
                        ExecutionResult& out);
bool try_event_native(Interpreter& interpreter, native::Id id, const Value& self,
                      const std::vector<Value>& arguments, std::size_t depth,
                      ExecutionResult& out);
bool try_text_native(Interpreter& interpreter, native::Id id, const Value& self,
                     const std::vector<Value>& arguments, std::size_t depth,
                     ExecutionResult& out);
bool try_net_native(Interpreter& interpreter, native::Id id, const Value& self,
                    const std::vector<Value>& arguments, std::size_t depth,
                    ExecutionResult& out);
bool try_shared_native(Interpreter& interpreter, native::Id id, const Value& self,
                       const std::vector<Value>& arguments, std::size_t depth,
                       ExecutionResult& out);
bool try_compat_native(Interpreter& interpreter, native::Id id, const Value& self,
                       const std::vector<Value>& arguments, std::size_t depth,
                       ExecutionResult& out);
bool try_system_native(Interpreter& interpreter, native::Id id, const Value& self,
                       const std::vector<Value>& arguments, std::size_t depth,
                       ExecutionResult& out);
bool try_bytearray_native(Interpreter& interpreter, native::Id id, const Value& self,
                          const std::vector<Value>& arguments, std::size_t depth,
                          ExecutionResult& out);
bool try_xml_native(Interpreter& interpreter, native::Id id, const Value& self,
                    const std::vector<Value>& arguments, std::size_t depth, ExecutionResult& out);

bool try_regexp_native(Interpreter& interpreter, native::Id id, const Value& self,
                       const std::vector<Value>& arguments, std::size_t depth,
                       ExecutionResult& out);

/* A RegExp value is an instance of the top-level RegExp class; String methods must route those here. */
bool is_regexp_value(const Value& value);
ExecutionResult regexp_string_match(Interpreter& interpreter, const std::string& text,
                                    const Value& pattern);
ExecutionResult regexp_string_search(Interpreter& interpreter, const std::string& text,
                                     const Value& pattern);
ExecutionResult regexp_string_replace(Interpreter& interpreter, const std::string& text,
                                      const Value& pattern, const Value& replacement,
                                      std::size_t depth);
ExecutionResult regexp_string_split(Interpreter& interpreter, const std::string& text,
                                    const Value& pattern, std::uint32_t limit);

class XmlObject;

Value read_xml_property(Interpreter& interpreter, const XmlObject& object,
                        const Multiname& multiname);
ExecutionResult write_xml_property(XmlObject& object, const Multiname& multiname,
                                   const Value& value);

/* Requires a named reachable property of the receiver; the name is a public package name. */
Multiname builtin_name(std::string_view name);

/* Requires a wrapper or a primitive; returns the primitive payload. */
Value native_self(const Value& self);

/* Requires a readable argument list; a missing argument is undefined. */
Value argument_at(const std::vector<Value>& arguments, std::size_t index);

/* A top-level conversion must commit its primitive result through this. */
ExecutionResult native_value(Value value);

/* Requires a linked runtime; builds an Array instance carrying the given elements. */
std::shared_ptr<ArrayObject> make_array_value(Interpreter& interpreter,
                                              std::vector<Value> elements);

class LoaderObject;

/* Requires a loader whose domain is already set; a cached contentLoaderInfo takes that domain. */
void refresh_content_loader_info(Interpreter& interpreter, LoaderObject& loader);

class DisplayObject;

bool try_bgs_native(Interpreter& interpreter, native::Id id, std::string_view function_name,
                    const std::vector<Value>& arguments, ExecutionResult& out);
ExecutionResult call_bgs_dynamic(Interpreter& interpreter, std::string_view name,
                                 const std::vector<Value>& arguments);
std::shared_ptr<FunctionObject> make_bgs_dynamic_function(Runtime& runtime, std::string name);
void install_bgs_code_object(Runtime& runtime, Object& target, bool create_if_missing = false);
void install_bgs_code_object_tree(Runtime& runtime, DisplayObject& root);

}  // namespace fo4::avm2
