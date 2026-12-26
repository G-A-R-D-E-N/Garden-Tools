#include "compile_as3_compiler.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace fo4::abc::as3 {

std::uint32_t Compiler::text_index(const std::string& text) {
  auto& strings = file_.pool.strings;
  if (strings.empty()) strings.emplace_back();
  for (std::size_t i = 1; i < strings.size(); ++i) {
    if (strings[i] == text) return static_cast<std::uint32_t>(i);
  }
  strings.push_back(text);
  return static_cast<std::uint32_t>(strings.size() - 1);
}

std::uint32_t Compiler::package_namespace(const std::string& package) {
  auto& spaces = file_.pool.namespaces;
  if (spaces.empty()) spaces.emplace_back();
  for (std::size_t i = 1; i < spaces.size(); ++i) {
    if (spaces[i].kind == AbcNamespaceKind::Package && file_.string_at(spaces[i].name) == package) {
      return static_cast<std::uint32_t>(i);
    }
  }
  const std::uint32_t name = text_index(package);
  spaces.push_back(AbcNamespace{AbcNamespaceKind::Package, name});
  return static_cast<std::uint32_t>(spaces.size() - 1);
}

std::uint32_t Compiler::multiname(const AbcMultiname& value) {
  std::uint32_t index = 0;
  std::string message;
  if (intern_multiname(file_, value, index, message) != AbcEditStatus::Ok) fail(1, 1, message);
  return index;
}

std::uint32_t Compiler::qualified_name(const std::string& package, const std::string& name) {
  AbcMultiname value;
  value.kind = AbcMultinameKind::QName;
  value.ns = package_namespace(package);
  value.name = text_index(name);
  return multiname(value);
}

std::uint32_t Compiler::open_name(const std::string& name) {
  AbcMultiname value;
  value.kind = AbcMultinameKind::Multiname;
  value.ns_set = open_set_;
  value.name = text_index(name);
  return multiname(value);
}

std::uint32_t Compiler::late_name() {
  AbcMultiname value;
  value.kind = AbcMultinameKind::MultinameL;
  value.ns_set = open_set_;
  return multiname(value);
}

std::uint32_t Compiler::packaged_name(const std::string& name, std::size_t line, std::size_t column) const {
  std::uint32_t found = 0;
  std::set<std::string> packages;
  std::map<std::string, std::uint32_t> imported;
  for (std::size_t i = 1; i < file_.pool.multinames.size(); ++i) {
    const AbcMultiname& entry = file_.pool.multinames[i];
    if (entry.kind != AbcMultinameKind::QName || entry.ns >= file_.pool.namespaces.size()) continue;
    const AbcNamespace& space = file_.pool.namespaces[entry.ns];
    if (space.kind != AbcNamespaceKind::Package || local_part(entry) != name) continue;
    const std::string package = file_.string_at(space.name);
    if (package.empty()) continue;
    packages.insert(package);
    found = static_cast<std::uint32_t>(i);
    if (wildcards_.contains(package)) imported[package] = found;
  }
  if (imported.size() == 1) return imported.begin()->second;
  if (packages.size() > 1) {
    fail(line, column, "'" + name + "' names classes in several packages; write it as package::" + name);
  }
  return found;
}

std::uint32_t Compiler::global_name(const Expr& at) {
  static const std::set<std::string> kTopLevel = {
      "trace",   "int",       "uint",           "Number",          "String",        "Boolean",
      "Array",   "Object",    "Function",       "Class",           "Date",          "RegExp",
      "Math",    "XML",       "XMLList",        "Namespace",       "QName",         "JSON",
      "Vector",  "parseInt",  "parseFloat",     "isNaN",           "isFinite",      "isXMLName",
      "escape",  "unescape",  "encodeURI",      "decodeURI",       "Error",         "ArgumentError",
      "DefinitionError",      "EvalError",      "RangeError",      "ReferenceError",
      "SecurityError",        "SyntaxError",    "TypeError",       "URIError",      "VerifyError",
      "encodeURIComponent",   "decodeURIComponent",
  };
  const auto imported = imports_.find(at.text);
  if (imported != imports_.end()) return imported->second;
  if (!known_.contains(at.text) && !kTopLevel.contains(at.text)) {
    fail(at, "undeclared name '" + at.text +
                 "'; if it is inherited from a class outside this file, write this." + at.text);
  }
  const std::uint32_t local = declared_name("", at.text, at.line, at.column);
  if (local != 0) return local;
  const std::uint32_t packaged = packaged_name(at.text, at.line, at.column);
  return packaged != 0 ? packaged : open_name(at.text);
}

std::uint32_t Compiler::declared_name(const std::string& space, const std::string& name, std::size_t line,
                            std::size_t column) const {
  std::map<std::uint32_t, std::uint32_t> found;
  std::vector<std::uint32_t> packaged;
  for (std::size_t i = 1; i < file_.pool.multinames.size(); ++i) {
    const AbcMultiname& entry = file_.pool.multinames[i];
    if (entry.kind != AbcMultinameKind::QName || entry.ns >= file_.pool.namespaces.size()) continue;
    if (local_part(entry) != name || file_.namespace_at(entry.ns) != space) continue;
    found.emplace(entry.ns, static_cast<std::uint32_t>(i));
    if (file_.pool.namespaces[entry.ns].kind == AbcNamespaceKind::Package) {
      packaged.push_back(static_cast<std::uint32_t>(i));
    }
  }
  if (found.empty()) return 0;
  if (found.size() == 1) return found.begin()->second;
  const auto member = members_.find(name);
  if (member != members_.end()) {
    for (const auto& [ns, index] : found) {
      if (index == member->second.multiname) return index;
    }
  }
  if (!packaged.empty()) return packaged.front();
  fail(line, column, "'" + space + "::" + name + "' matches several namespaces in this file");
}

std::uint32_t Compiler::existing_name(const Expr& expr) const {
  const std::string& space = *expr.package;
  if (locals_.contains(space.substr(0, space.find('.')))) {
    fail(expr, "a namespace held in a variable is not supported");
  }
  const std::uint32_t found = declared_name(space, expr.text, expr.line, expr.column);
  if (found == 0) fail(expr, "'" + space + "::" + expr.text + "' is not a name this file already uses");
  return found;
}

std::uint32_t Compiler::xml_name(const std::string& text) {
  const bool attribute = text.starts_with('@');
  const std::string local = attribute ? text.substr(1) : text;
  AbcMultiname value;
  value.kind = attribute ? AbcMultinameKind::MultinameA : AbcMultinameKind::Multiname;
  value.ns_set = open_set_;
  value.name = local == "*" ? 0 : text_index(local);
  return multiname(value);
}

std::uint32_t Compiler::late_attribute() {
  AbcMultiname value;
  value.kind = AbcMultinameKind::MultinameLA;
  value.ns_set = open_set_;
  return multiname(value);
}

std::uint32_t Compiler::with_name(const std::string& name, const Expr& at) {
  std::vector<std::uint32_t> spaces = file_.pool.ns_sets[open_set_].namespaces;
  std::uint32_t statically = 0;
  if (const auto member = members_.find(name); member != members_.end()) {
    statically = member->second.multiname;
  } else if (const auto imported = imports_.find(name); imported != imports_.end()) {
    statically = imported->second;
  } else {
    statically = packaged_name(name, at.line, at.column);
  }
  if (statically != 0 && statically < file_.pool.multinames.size()) {
    const AbcMultiname& known = file_.pool.multinames[statically];
    if (known.kind == AbcMultinameKind::QName && std::find(spaces.begin(), spaces.end(), known.ns) == spaces.end()) {
      spaces.push_back(known.ns);
    }
  }
  AbcMultiname value;
  value.kind = AbcMultinameKind::Multiname;
  value.ns_set = namespace_set(spaces);
  value.name = text_index(name);
  return multiname(value);
}

Ref Compiler::dynamic_ref(const Expr& expr) {
  Ref ref;
  ref.kind = Ref::Kind::Scoped;
  ref.multiname = with_name(expr.text, expr);
  if (const auto own = scoped_.find(expr.text); own != scoped_.end()) {
    ref.is_const = own->second.is_const;
  } else if (const auto outer = outer_.find(expr.text); outer != outer_.end()) {
    ref.is_const = outer->second.is_const;
  } else if (const auto member = members_.find(expr.text); member != members_.end()) {
    ref.is_const = member->second.is_const;
    ref.may_initialize = member->second.may_initialize;
  }
  return ref;
}

std::uint32_t Compiler::namespace_set(const std::vector<std::uint32_t>& spaces) {
  auto& sets = file_.pool.ns_sets;
  if (sets.empty()) sets.emplace_back();
  for (std::size_t i = 1; i < sets.size(); ++i) {
    if (sets[i].namespaces == spaces) return static_cast<std::uint32_t>(i);
  }
  sets.push_back(AbcNsSet{spaces});
  return static_cast<std::uint32_t>(sets.size() - 1);
}

Type Compiler::primitive_or(const std::string& name, std::uint32_t multiname) const {
  if (name == "int") return {Slot::Int, 0};
  if (name == "uint") return {Slot::Uint, 0};
  if (name == "Number") return {Slot::Number, 0};
  if (name == "Boolean") return {Slot::Boolean, 0};
  if (name == "String") return {Slot::String, 0};
  return {Slot::Named, multiname};
}

Type Compiler::type_from_multiname(std::uint32_t index) const {
  if (index == 0 || index >= file_.pool.multinames.size()) return {};
  const AbcMultiname& value = file_.pool.multinames[index];
  if (value.kind == AbcMultinameKind::QName && file_.namespace_at(value.ns).empty()) {
    return primitive_or(local_part(value), index);
  }
  return {Slot::Named, index};
}

std::uint32_t Compiler::top_level_type(const std::string& name, std::size_t line, std::size_t column) {
  static const std::set<std::string> kBuiltins = {
      "Object",     "Array",          "Function",     "Class",         "Date",           "RegExp",
      "Math",       "XML",            "XMLList",      "Namespace",     "QName",          "Error",
      "ArgumentError", "DefinitionError", "EvalError", "RangeError",   "ReferenceError", "SecurityError",
      "SyntaxError", "TypeError",     "URIError",     "VerifyError",
  };
  const std::uint32_t known = declared_name("", name, line, column);
  if (known != 0) return known;
  if (kBuiltins.contains(name)) return qualified_name("", name);
  fail(line, column, "unknown type '" + name + "'; import it or write its package");
}

std::uint32_t Compiler::vector_name(const TypeRef& element, std::size_t line, std::size_t column) {
  AbcMultiname value;
  value.kind = AbcMultinameKind::TypeName;
  const std::uint32_t base = declared_name("__AS3__.vec", "Vector", line, column);
  value.name = base != 0 ? base : qualified_name("__AS3__.vec", "Vector");
  value.params = {element_name(element, line, column)};
  return multiname(value);
}

std::uint32_t Compiler::element_name(const TypeRef& type, std::size_t line, std::size_t column) {
  if (type.name == "*" && !type.qualified) return 0;
  if (type.params.empty() && !type.qualified && primitive_or(type.name, 0).slot != Slot::Named) {
    return top_level_type_or_primitive(type.name, line, column);
  }
  return type_from_ref(type, line, column).multiname;
}

std::uint32_t Compiler::top_level_type_or_primitive(const std::string& name, std::size_t line, std::size_t column) {
  const std::uint32_t known = declared_name("", name, line, column);
  return known != 0 ? known : qualified_name("", name);
}

Type Compiler::type_from_ref(const TypeRef& type, std::size_t line, std::size_t column) {
  if (!type.params.empty()) return {Slot::Named, vector_name(type.params.front(), line, column)};
  if (type.name == "*" && !type.qualified) return {};
  if (type.name == "void") fail(line, column, "a variable cannot have the type void");
  if (type.qualified) {
    const std::uint32_t known = declared_name(type.package, type.name, line, column);
    return {Slot::Named, known != 0 ? known : qualified_name(type.package, type.name)};
  }
  const Type primitive = primitive_or(type.name, 0);
  if (primitive.slot != Slot::Named) return primitive;
  const auto imported = imports_.find(type.name);
  if (imported != imports_.end()) return {Slot::Named, imported->second};
  const std::uint32_t local = declared_name("", type.name, line, column);
  if (local != 0) return {Slot::Named, local};
  const std::uint32_t packaged = packaged_name(type.name, line, column);
  return {Slot::Named, packaged != 0 ? packaged : top_level_type(type.name, line, column)};
}

bool Compiler::shadowed(const std::string& name) const {
  return locals_.contains(name) || scoped_.contains(name) || outer_.contains(name) || members_.contains(name) ||
         imports_.contains(name);
}

std::optional<std::uint32_t> Compiler::package_member(const Expr& expr) const {
  if (expr.kind != ExprKind::Member || expr.package) return std::nullopt;
  std::string package;
  const Expr* at = &expr.args[0];
  while (at->kind == ExprKind::Member && !at->package) {
    package = at->text + (package.empty() ? "" : "." + package);
    at = &at->args[0];
  }
  if (at->kind != ExprKind::Name || at->package || shadowed(at->text)) return std::nullopt;
  package = at->text + (package.empty() ? "" : "." + package);
  for (std::size_t i = 1; i < file_.pool.multinames.size(); ++i) {
    const AbcMultiname& entry = file_.pool.multinames[i];
    if (entry.kind == AbcMultinameKind::QName && local_part(entry) == expr.text &&
        file_.namespace_at(entry.ns) == package) {
      return static_cast<std::uint32_t>(i);
    }
  }
  return std::nullopt;
}

Ref Compiler::resolve(const Expr& expr) {
  Ref ref;
  if (expr.kind == ExprKind::Index) {
    if (expr.args[0].kind == ExprKind::Super) fail(expr, "super cannot be indexed");
    ref.kind = Ref::Kind::Indexed;
    ref.base = &expr.args[0];
    ref.index = &expr.args[1];
    ref.multiname = expr.text == "@" ? late_attribute() : late_name();
    return ref;
  }
  if (expr.kind == ExprKind::Member && is_xml_selector(expr.text)) {
    if (expr.args[0].kind == ExprKind::Super) fail(expr, "super has no XML properties");
    ref.kind = Ref::Kind::Property;
    ref.base = &expr.args[0];
    ref.multiname = xml_name(expr.text);
    return ref;
  }
  if (expr.kind == ExprKind::Name && !expr.package && expr.text.starts_with('@')) {
    if (!dynamic()) fail(expr, "'" + expr.text + "' needs an XML value before it, or a filter or with block around it");
    ref.kind = Ref::Kind::Scoped;
    ref.multiname = xml_name(expr.text);
    return ref;
  }
  if (expr.kind == ExprKind::Member) {
    const Expr& base = expr.args[0];
    if (base.kind == ExprKind::Super) {
      if (!instance_) fail(expr, "super is only valid in an instance method");
      ref.kind = Ref::Kind::Super;
      ref.multiname = open_name(expr.text);
      return ref;
    }
    if (expr.package) {
      if (is_variable(*expr.package)) return runtime_ref(&base, *expr.package, expr);
      ref.kind = Ref::Kind::Property;
      ref.base = &base;
      ref.multiname = existing_name(expr);
      const auto member = members_.find(expr.text);
      if (member != members_.end() && member->second.on_this && member->second.multiname == ref.multiname) {
        return member_ref(member->second, expr);
      }
      return ref;
    }
    if (base.kind == ExprKind::This) {
      const auto member = members_.find(expr.text);
      if (member != members_.end() && member->second.on_this) return member_ref(member->second, expr);
    }
    if (const auto packaged = package_member(expr)) {
      ref.kind = Ref::Kind::Scoped;
      ref.multiname = *packaged;
      return ref;
    }
    ref.kind = Ref::Kind::Property;
    ref.base = &base;
    ref.multiname = open_name(expr.text);
    return ref;
  }
  if (expr.kind != ExprKind::Name) fail(expr, "this cannot be assigned to");
  if (expr.package) {
    if (is_variable(expr.package->substr(0, expr.package->find('.')))) return qualified_path(expr);
    ref.kind = Ref::Kind::Scoped;
    ref.multiname = existing_name(expr);
    const auto member = members_.find(expr.text);
    if (!dynamic() && member != members_.end() && member->second.multiname == ref.multiname) {
      return member_ref(member->second, expr);
    }
    return ref;
  }
  const bool register_arguments = expr.text == "arguments" && !scoped_.contains(expr.text) &&
                                  !outer_.contains(expr.text) && !members_.contains(expr.text);
  if (register_arguments && !with_.empty()) fail(expr, "arguments cannot be used inside with; copy it to a local first");
  const bool own = with_.empty() && (locals_.contains(expr.text) || scoped_.contains(expr.text) || register_arguments);
  if (dynamic() && !own) {
    if (locals_.contains(expr.text)) {
      fail(expr, "the catch variable '" + expr.text + "' cannot be used inside with; copy it to a local first");
    }
    return dynamic_ref(expr);
  }
  const auto local = locals_.find(expr.text);
  if (local != locals_.end()) {
    ref.reg = local->second.reg;
    ref.type = local->second.type;
    ref.is_const = local->second.is_const;
    return ref;
  }
  if (const auto captured = scoped_.find(expr.text); captured != scoped_.end()) {
    ref.kind = Ref::Kind::Scoped;
    ref.multiname = captured->second.multiname;
    ref.type = captured->second.type;
    ref.is_const = captured->second.is_const;
    return ref;
  }
  const auto member = members_.find(expr.text);
  if (member != members_.end()) return member_ref(member->second, expr);
  if (expr.text == "arguments") {
    if (arguments_reg_ == 0) fail(expr, "arguments is not available in a method with a rest parameter");
    uses_arguments_ = true;
    ref.reg = arguments_reg_;
    return ref;
  }
  ref.kind = Ref::Kind::Scoped;
  ref.multiname = global_name(expr);
  return ref;
}

bool Compiler::is_variable(const std::string& name) const {
  return locals_.contains(name) || scoped_.contains(name) || outer_.contains(name) || members_.contains(name);
}

const Expr& Compiler::written_name(const std::string& text, const Expr& at, const Expr* object) {
  Expr& made = written_.emplace_back();
  made.kind = object ? ExprKind::Member : ExprKind::Name;
  made.text = text;
  made.line = at.line;
  made.column = at.column;
  if (object) made.args.push_back(*object);
  return made;
}

Ref Compiler::qualified_path(const Expr& expr) {
  const std::string& space = *expr.package;
  const Expr* object = nullptr;
  std::size_t start = 0;
  for (std::size_t dot = space.find('.'); dot != std::string::npos; dot = space.find('.', start)) {
    object = &written_name(space.substr(start, dot - start), expr, object);
    start = dot + 1;
  }
  const std::string last = space.substr(start);
  if (is_variable(last)) return runtime_ref(object, last, expr);
  Ref ref;
  ref.kind = Ref::Kind::Property;
  ref.base = object;
  ref.multiname = declared_name(last, expr.text, expr.line, expr.column);
  if (ref.multiname == 0) fail(expr, "'" + last + "::" + expr.text + "' is not a name this file already uses");
  return ref;
}

Ref Compiler::runtime_ref(const Expr* object, const std::string& space, const Expr& at) {
  AbcMultiname value;
  value.kind = AbcMultinameKind::RTQName;
  value.name = text_index(at.text);
  Ref ref;
  ref.kind = object ? Ref::Kind::Indexed : Ref::Kind::Lexical;
  ref.base = object;
  ref.index = &written_name(space, at, nullptr);
  ref.multiname = multiname(value);
  return ref;
}

Ref Compiler::member_ref(const Member& member, const Expr& at) {
  if (member.ambiguous) fail(at, "'" + at.text + "' is declared in several namespaces; write it as name::" + at.text);
  Ref ref;
  ref.kind = member.on_this ? Ref::Kind::ThisMember : Ref::Kind::Scoped;
  ref.multiname = member.multiname;
  ref.is_const = member.is_const;
  ref.is_method = member.is_method;
  ref.may_initialize = member.may_initialize;
  ref.method = member.method;
  ref.declared = member.declared;
  return ref;
}

}  // namespace fo4::abc::as3
