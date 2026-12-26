#include <fo4/abc/opcodes.hpp>

#include "compile_as3_compiler.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace fo4::abc::as3 {

namespace {

std::string last_segment(const std::string& name) {
  const auto at = name.find_last_of(".:");
  return at == std::string::npos ? name : name.substr(at + 1);
}

}  // namespace

std::uint32_t Compiler::declared_type(const std::optional<TypeRef>& type, std::size_t line, std::size_t column) {
  if (!type)
    return 0;
  if (type->name == "void" && !type->qualified)
    return qualified_name("", "void");
  return element_name(*type, line, column);
}

AbcOptionalValue Compiler::constant_value(const Expr& written) {
  const bool negated = written.kind == ExprKind::Unary && written.text == "-";
  const Expr& literal = negated ? written.args[0] : written;
  const double sign = negated ? -1.0 : 1.0;
  if (literal.kind == ExprKind::Int && !(negated && literal.number == 0.0) && literal.number <= 2147483647.0) {
    return {AbcValueKind::Int, intern_int(file_, static_cast<std::int32_t>(sign * literal.number))};
  }
  if (literal.kind == ExprKind::Int || literal.kind == ExprKind::Number) {
    return {AbcValueKind::Double, intern_double(file_, sign * literal.number)};
  }
  if (!negated && literal.kind == ExprKind::String)
    return {AbcValueKind::Utf8, text_index(literal.text)};
  if (!negated && literal.kind == ExprKind::Constant) {
    const auto keyword = [](AbcValueKind kind) { return AbcOptionalValue{kind, static_cast<std::uint32_t>(kind)}; };
    if (literal.text == "true")
      return keyword(AbcValueKind::True);
    if (literal.text == "false")
      return keyword(AbcValueKind::False);
    if (literal.text == "null")
      return keyword(AbcValueKind::Null);
  }
  fail(written, "a default value must be a number, string, true, false or null");
}

std::vector<std::uint8_t> Compiler::run(const as3::Source& source) {
  if (!nested_) {
    find_context();
    build_open_set();
  }
  if (source.bodiless)
    fail(1, 1, "expected '{'");
  use_imports(source.imports);
  bind_parameters(source);
  declare_locals(source);
  plan_captures(source);

  emit(op::kGetLocal0);
  emit(op::kPushScope);
  if (is_constructor_ && !calls_super(source)) {
    if (class_index_ < file_.instances.size()) {
      const std::uint32_t parent = file_.instances[class_index_].super_index;
      const auto found = std::find_if(file_.instances.begin(), file_.instances.end(),
                                      [parent](const AbcInstanceInfo& one) { return one.name == parent; });
      if (parent != 0 && found != file_.instances.end() && found->iinit < file_.methods.size()) {
        const AbcMethodInfo& base_init = file_.methods[found->iinit];
        const std::size_t required = base_init.param_count - base_init.options.size();
        if (required > 0)
          fail(1, 1, "the superclass constructor requires arguments; call super(...)");
      }
    }
    emit(op::kGetLocal0);
    emit(op::kConstructSuper, 0);
  }
  if (activation_reg_ != 0)
    open_activation();
  for (const auto& name : local_order_) {
    const auto local = locals_.find(name);
    if (local == locals_.end())
      continue;
    default_value(local->second.type);
    set_local(local->second.reg);
  }
  hoist_functions(source);
  for (const Stmt& stmt : source.body)
    statement(stmt);
  emit(op::kReturnVoid);
  patch();
  return std::move(code_);
}

void Compiler::use_imports(const std::vector<TypeRef>& imports) {
  for (const TypeRef& one : imports)
    use_import(one);
}

void Compiler::use_import(const TypeRef& one) {
  if (one.name == "*") {
    wildcards_.insert(one.package);
  } else {
    imports_[one.name] = qualified_name(one.package, one.name);
  }
}

std::uint32_t Compiler::qualified(const std::string& package, const std::string& name) {
  return qualified_name(package, name);
}

AbcEditStatus Compiler::commit(const std::vector<std::uint8_t>& code, std::string& message) {
  AbcMethodInfo& info = file_.methods[method_];
  info.flags &= static_cast<std::uint8_t>(~(kFlagNeedsActivation | kFlagSetsDxns));
  if (uses_arguments_)
    info.flags |= kFlagNeedsArguments;
  if (uses_dxns_)
    info.flags |= kFlagSetsDxns;
  if (activation_reg_ != 0)
    info.flags |= kFlagNeedsActivation;
  AbcMethodBody& target = file_.bodies[body_];
  target.exceptions = exceptions_;
  target.traits = activation_traits_;
  target.max_stack = 0;
  target.local_count = 1 + info.param_count + ((info.needs_arguments() || info.needs_rest()) ? 1u : 0u);
  target.max_scope_depth = target.init_scope_depth;
  return replace_body_code(file_, body_, code, message);
}

AbcMethodInfo Compiler::method_info(const as3::Signature& signature, std::size_t line, std::size_t column) {
  AbcMethodInfo info;
  info.param_count = static_cast<std::uint32_t>(signature.names.size());
  for (std::size_t i = 0; i < signature.names.size(); ++i) {
    info.param_types.push_back(declared_type(signature.types[i], line, column));
    if (signature.defaults[i]) {
      info.options.push_back(constant_value(*signature.defaults[i]));
    } else if (!info.options.empty()) {
      fail(line, column, "a parameter without a default cannot follow one with a default");
    }
  }
  if (!info.options.empty())
    info.flags |= 0x08u;
  if (signature.rest)
    info.flags |= 0x04u;
  info.return_type = declared_type(signature.result, line, column);
  return info;
}

void Compiler::plan_captures(const as3::Source& source) {
  std::set<std::string> named;
  collect_nested_names(source.body, false, named);
  for (const std::string& name : named) {
    const auto local = locals_.find(name);
    if (local == locals_.end())
      continue;
    const Local moved = local->second;
    const std::uint32_t multiname_index = qualified_name("", name);
    AbcTrait slot;
    slot.name = multiname_index;
    slot.kind = AbcTraitKind::Slot;
    slot.type_name = moved.type.multiname;
    if (slot.type_name == 0)
      slot.type_name = primitive_slot_name(moved.type);
    activation_traits_.push_back(slot);
    scoped_[name] = Captured{multiname_index, moved.type, moved.is_const};
    if (moved.reg <= file_.methods[method_].param_count + 1 && !is_declared_local(name)) {
      captured_parameters_.emplace_back(moved.reg, multiname_index);
    }
    locals_.erase(local);
  }
  if (!activation_traits_.empty())
    activation_reg_ = next_reg_++;
}

bool Compiler::is_declared_local(const std::string& name) const {
  return std::find(local_order_.begin(), local_order_.end(), name) != local_order_.end();
}

std::uint32_t Compiler::primitive_slot_name(const Type& type) {
  switch (type.slot) {
  case Slot::Int:
    return qualified_name("", "int");
  case Slot::Uint:
    return qualified_name("", "uint");
  case Slot::Number:
    return qualified_name("", "Number");
  case Slot::Boolean:
    return qualified_name("", "Boolean");
  case Slot::String:
    return qualified_name("", "String");
  default:
    return 0;
  }
}

void Compiler::collect_nested_names(const std::vector<Stmt>& body, bool inside, std::set<std::string>& out) {
  const auto on_expr = [inside, &out](const Expr& expr) {
    if (inside && expr.kind == ExprKind::Name && !expr.package)
      out.insert(expr.text);
    if (inside && expr.package && (expr.kind == ExprKind::Name || expr.kind == ExprKind::Member)) {
      out.insert(expr.package->substr(0, expr.package->find('.')));
      out.insert(expr.package->substr(expr.package->rfind('.') + 1));
    }
    if (expr.kind == ExprKind::Function)
      collect_nested_names(expr.function->body, true, out);
    if (expr.kind != ExprKind::Filter)
      return;
    const auto filtered = [&out](const Expr& inner) {
      if (inner.kind == ExprKind::Name && !inner.package)
        out.insert(inner.text);
      if (inner.kind == ExprKind::Function)
        collect_nested_names(inner.function->body, true, out);
    };
    walk(expr.args[1], filtered, [](const Stmt&) {});
  };
  const auto on_stmt = [inside, &out](const Stmt& stmt) {
    if (!inside)
      return;
    for (const auto& decl : stmt.vars)
      out.insert(decl.name);
  };
  const auto on_with = [&on_stmt, &out](const Stmt& stmt) {
    on_stmt(stmt);
    if (stmt.kind == StmtKind::With)
      collect_nested_names(stmt.body, true, out);
  };
  for (const Stmt& stmt : body)
    walk(stmt, on_expr, on_with);
}

void Compiler::open_activation() {
  emit(op::kNewActivation);
  emit(op::kDup);
  set_local(activation_reg_);
  emit(op::kPushScope);
  for (const auto& [reg, name] : captured_parameters_) {
    get_local(activation_reg_);
    get_local(reg);
    emit(op::kSetProperty, name);
  }
}

void Compiler::store_variable(const std::string& name, const Expr& given) {
  if (!with_.empty()) {
    if (const auto captured = scoped_.find(name); captured != scoped_.end())
      check_literal(captured->second.type, given);
    const std::uint32_t target = with_name(name, given);
    emit(op::kFindProperty, target);
    value(given);
    emit(op::kSetProperty, target);
    return;
  }
  const auto local = locals_.find(name);
  if (local != locals_.end()) {
    check_literal(local->second.type, given);
    value(given);
    coerce(local->second.type);
    set_local(local->second.reg);
    return;
  }
  const Captured captured = scoped_.at(name);
  check_literal(captured.type, given);
  get_local(activation_reg_);
  value(given);
  emit(op::kSetProperty, captured.multiname);
}

void Compiler::hoist_functions(const as3::Source& source) {
  std::vector<const as3::VarDecl*> found;
  const auto on_expr = [](const Expr&) {};
  const auto on_stmt = [&found](const Stmt& stmt) {
    if (stmt.kind == StmtKind::Function)
      found.push_back(&stmt.vars.front());
    if (stmt.kind != StmtKind::With)
      return;
    walk(
        stmt.body[0], [](const Expr&) {},
        [](const Stmt& inner) {
          if (inner.kind == StmtKind::Function)
            fail(inner, "declare a function outside the with block");
        });
  };
  for (const Stmt& stmt : source.body)
    walk(stmt, on_expr, on_stmt);
  for (const as3::VarDecl* decl : found)
    store_variable(decl->name, *decl->init);
}

void Compiler::closure(const Expr& expr) {
  const as3::Source& inner = *expr.function;
  const AbcMethodInfo info = method_info(*inner.signature, expr.line, expr.column);
  const std::array<std::uint8_t, 3> placeholder{0xD0, 0x30, 0x47};
  std::uint32_t index = 0;
  std::string message;
  if (add_method(file_, info, placeholder, index, message) != AbcEditStatus::Ok)
    fail(expr, message);
  const auto body = static_cast<std::uint32_t>(file_.bodies.size() - 1);
  std::set<std::string> named;
  collect_nested_names(inner.body, true, named);
  for (const std::string& name : named) {
    const auto& own = inner.signature->names;
    if (locals_.contains(name) && std::find(own.begin(), own.end(), name) == own.end()) {
      fail(expr, "a function cannot use the catch variable '" + name + "'; copy it to a local first");
    }
  }
  const bool named_self = !expr.text.empty();
  const auto scope = static_cast<std::uint32_t>(
      file_.bodies[body_].init_scope_depth + (activation_reg_ != 0 ? 2u : 1u) + with_.size() + (named_self ? 1u : 0u));
  file_.bodies[body].init_scope_depth = scope;
  file_.bodies[body].max_scope_depth = scope + 1;

  Compiler child(file_, index, body);
  child.nested_ = true;
  child.class_index_ = class_index_;
  child.open_set_ = open_set_;
  child.imports_ = imports_;
  child.wildcards_ = wildcards_;
  child.members_ = members_;
  if (dynamic()) {
    child.outer_dynamic_ = true;
    child.outer_ = outer_;
    for (const auto& [name, captured] : scoped_)
      child.outer_[name] = captured;
  } else {
    child.scoped_ = scoped_;
  }
  for (auto& [name, member] : child.members_)
    member.on_this = false;
  if (named_self)
    child.scoped_[expr.text] = Captured{qualified_name("", expr.text), {}, false};
  const std::vector<std::uint8_t> code = child.run(inner);
  if (child.commit(code, message) != AbcEditStatus::Ok)
    fail(expr, message);
  if (!named_self) {
    emit(op::kNewFunction, index);
    return;
  }
  const std::uint32_t holder = temporary();
  emit(op::kNewObject, 0);
  emit(op::kDup);
  set_local(holder);
  emit(op::kPushWith);
  emit(op::kNewFunction, index);
  emit(op::kDup);
  get_local(holder);
  emit(op::kSwap);
  emit(op::kSetProperty, qualified_name("", expr.text));
  emit(op::kPopScope);
}

void Compiler::add_members(const std::vector<AbcTrait>& traits, bool on_this, bool may_initialize) {
  std::map<std::string, std::uint32_t> seen;
  for (const AbcTrait& trait : traits) {
    if (trait.name >= file_.pool.multinames.size())
      continue;
    Member member;
    member.multiname = trait.name;
    member.on_this = on_this;
    member.is_const = trait.kind == AbcTraitKind::Const;
    member.is_method = trait.kind == AbcTraitKind::Method;
    member.may_initialize = may_initialize;
    member.declared = trait.kind == AbcTraitKind::Slot || trait.kind == AbcTraitKind::Const ? trait.type_name : 0;
    member.method = member.is_method ? trait.method_index : 0;
    const std::string name = local_part(file_.pool.multinames[trait.name]);
    const auto earlier = seen.emplace(name, trait.name);
    member.ambiguous = !earlier.second && earlier.first->second != trait.name;
    members_[name] = member;
  }
}

bool Compiler::owns(const std::vector<AbcTrait>& traits) const {
  return std::any_of(traits.begin(), traits.end(), [this](const AbcTrait& trait) {
    return (trait.kind == AbcTraitKind::Method || trait.kind == AbcTraitKind::Getter ||
            trait.kind == AbcTraitKind::Setter) &&
           trait.method_index == method_;
  });
}

void Compiler::find_context() {
  for (std::size_t i = 0; i < file_.instances.size(); ++i) {
    const AbcInstanceInfo& instance = file_.instances[i];
    if (instance.iinit != method_ && !owns(instance.traits))
      continue;
    is_constructor_ = instance.iinit == method_;
    initializer_ = is_constructor_;
    instance_ = true;
    class_index_ = i;
    if (i < file_.classes.size())
      add_members(file_.classes[i].traits, false, false);
    add_members(instance.traits, true, is_constructor_);
    return;
  }
  for (std::size_t i = 0; i < file_.classes.size(); ++i) {
    const AbcClassInfo& info = file_.classes[i];
    if (info.cinit != method_ && !owns(info.traits))
      continue;
    initializer_ = info.cinit == method_;
    class_index_ = i;
    add_members(info.traits, true, initializer_);
    return;
  }
  for (const AbcScriptInfo& script : file_.scripts) {
    if (script.init != method_)
      continue;
    initializer_ = true;
    const bool makes_classes = std::any_of(script.traits.begin(), script.traits.end(),
                                           [](const AbcTrait& trait) { return trait.kind == AbcTraitKind::Class; });
    if (makes_classes)
      fail(1, 1, "a script initializer that creates classes cannot be recompiled");
    add_members(script.traits, false, true);
    return;
  }
}

void Compiler::build_open_set() {
  std::vector<std::uint32_t> spaces{package_namespace("")};
  const auto add = [this, &spaces](std::uint32_t index) {
    if (index != 0 && index < file_.pool.namespaces.size() &&
        std::find(spaces.begin(), spaces.end(), index) == spaces.end()) {
      spaces.push_back(index);
    }
  };
  const auto add_multiname_space = [this, &add](std::uint32_t index) {
    if (index >= file_.pool.multinames.size())
      return;
    const AbcMultiname& value = file_.pool.multinames[index];
    if (value.kind == AbcMultinameKind::QName)
      add(value.ns);
  };

  std::vector<AbcInstruction> original;
  const AbcMethodBody& body = file_.bodies[body_];
  if (decode_code(body.code, original, body.exceptions) == AbcStatus::Ok) {
    for (const AbcInstruction& instruction : original) {
      for (const AbcDecodedOperand& operand : instruction.operands) {
        if (operand.role != AbcOperandRole::Multiname || operand.value >= file_.pool.multinames.size())
          continue;
        const AbcMultiname& value = file_.pool.multinames[operand.value];
        if (value.ns_set == 0 || value.ns_set >= file_.pool.ns_sets.size())
          continue;
        for (const std::uint32_t index : file_.pool.ns_sets[value.ns_set].namespaces)
          add(index);
      }
    }
  }
  if (class_index_ < file_.instances.size()) {
    const AbcInstanceInfo& instance = file_.instances[class_index_];
    if (instance.has_protected_ns())
      add(instance.protected_ns);
    add_multiname_space(instance.name);
    for (const AbcTrait& trait : instance.traits)
      add_multiname_space(trait.name);
  }
  if (class_index_ < file_.classes.size()) {
    for (const AbcTrait& trait : file_.classes[class_index_].traits)
      add_multiname_space(trait.name);
  }

  open_set_ = namespace_set(spaces);
}

std::string Compiler::parameter_type_name(std::uint32_t index) const {
  if (index == 0)
    return "*";
  if (index < file_.pool.multinames.size() && file_.pool.multinames[index].kind == AbcMultinameKind::TypeName) {
    const AbcMultiname& applied = file_.pool.multinames[index];
    if (!applied.params.empty() && applied.params.front() != index) {
      return "Vector<" + parameter_type_name(applied.params.front()) + ">";
    }
  }
  return last_segment(file_.multiname_at(index));
}

std::string Compiler::written_type_name(const TypeRef& type) {
  if (type.params.empty())
    return type.name;
  return type.name + "<" + written_type_name(type.params.front()) + ">";
}

bool Compiler::same_default(const Expr& written, const AbcOptionalValue& option) const {
  const bool negated = written.kind == ExprKind::Unary && written.text == "-";
  const Expr& expr = negated ? written.args[0] : written;
  if (expr.kind == ExprKind::Int || expr.kind == ExprKind::Number ||
      (expr.kind == ExprKind::Constant && (expr.text == "NaN" || expr.text == "Infinity"))) {
    double number = expr.number;
    if (expr.text == "NaN")
      number = std::numeric_limits<double>::quiet_NaN();
    if (expr.text == "Infinity")
      number = std::numeric_limits<double>::infinity();
    if (negated)
      number = -number;
    const std::size_t at = option.index;
    if (option.kind == AbcValueKind::Int) {
      return !(number == 0.0 && std::signbit(number)) && at < file_.pool.ints.size() &&
             static_cast<double>(file_.pool.ints[at]) == number;
    }
    if (option.kind == AbcValueKind::UInt) {
      return !(number == 0.0 && std::signbit(number)) && at < file_.pool.uints.size() &&
             static_cast<double>(file_.pool.uints[at]) == number;
    }
    if (option.kind != AbcValueKind::Double || at >= file_.pool.doubles.size())
      return false;
    const double stored = file_.pool.doubles[at];
    return std::isnan(number) ? at == 0 || std::isnan(stored)
                              : stored == number && std::signbit(stored) == std::signbit(number);
  }
  if (negated)
    return false;
  if (expr.kind == ExprKind::String) {
    return option.kind == AbcValueKind::Utf8 && file_.string_at(option.index) == expr.text;
  }
  if (expr.kind != ExprKind::Constant)
    return false;
  if (expr.text == "true")
    return option.kind == AbcValueKind::True;
  if (expr.text == "false")
    return option.kind == AbcValueKind::False;
  if (expr.text == "null")
    return option.kind == AbcValueKind::Null;
  return expr.text == "undefined" && option.kind == AbcValueKind::Undefined;
}

void Compiler::bind_parameters(const as3::Source& source) {
  const AbcMethodInfo& info = file_.methods[method_];
  const std::uint32_t count = info.param_count;
  if (source.signature) {
    const as3::Signature& signature = *source.signature;
    if (signature.names.size() != count || signature.rest.has_value() != info.needs_rest()) {
      fail(1, 1, "the parameter list differs from the method; only its body can be changed");
    }
    for (std::uint32_t i = 0; i < count; ++i) {
      const std::uint32_t declared = i < info.param_types.size() ? info.param_types[i] : 0;
      if (signature.types[i] && written_type_name(*signature.types[i]) != parameter_type_name(declared)) {
        fail(1, 1, "a parameter type differs from the method; only its body can be changed");
      }
    }
    if (signature.result && written_type_name(*signature.result) != parameter_type_name(info.return_type)) {
      fail(1, 1, "the return type differs from the method; only its body can be changed");
    }
    const std::size_t optional = info.has_optional() ? info.options.size() : 0;
    for (std::uint32_t i = 0; i < count; ++i) {
      const bool has_option = i + optional >= count;
      const bool written = signature.defaults[i].has_value();
      if (written != has_option ||
          (written && !same_default(*signature.defaults[i], info.options[i + optional - count]))) {
        fail(1, 1, "a default value differs from the method; only its body can be changed");
      }
    }
  }
  for (std::uint32_t i = 0; i < count; ++i) {
    std::string name;
    if (source.signature) {
      name = source.signature->names[i];
    } else if (info.has_param_names() && i < info.param_names.size()) {
      name = file_.string_at(info.param_names[i]);
    }
    if (name.empty())
      name = "arg" + std::to_string(i + 1);
    const std::uint32_t declared = i < info.param_types.size() ? info.param_types[i] : 0;
    locals_[name] = Local{i + 1, type_from_multiname(declared), {}};
  }
  if (info.needs_rest()) {
    const std::string name = source.signature && source.signature->rest ? *source.signature->rest : "rest";
    locals_[name] = Local{count + 1, {}, {}};
  } else {
    arguments_reg_ = count + 1;
  }
  next_reg_ = count + 2;
}

void Compiler::declare_locals(const as3::Source& source) {
  std::set<std::string> fresh;
  std::set<std::string> parameters;
  for (const auto& [name, local] : locals_)
    parameters.insert(name);
  const auto on_expr = [](const Expr&) {};
  const auto on_stmt = [this, &fresh, &parameters](const Stmt& stmt) {
    if (stmt.kind == StmtKind::Import) {
      use_import(stmt.imported);
      return;
    }
    for (const auto& decl : stmt.vars) {
      const std::string declared = decl.type.package + "::" + decl.type.name;
      if (parameters.contains(decl.name)) {
        fail(decl.line, decl.column, "'" + decl.name + "' is already a parameter");
      }
      const auto found = locals_.find(decl.name);
      if (found != locals_.end()) {
        if (fresh.contains(decl.name) && found->second.declared != declared) {
          fail(decl.line, decl.column, "'" + decl.name + "' is declared twice with different types");
        }
        continue;
      }
      locals_[decl.name] =
          Local{next_reg_++, type_from_ref(decl.type, decl.line, decl.column), declared, decl.is_const};
      fresh.insert(decl.name);
      local_order_.push_back(decl.name);
    }
  };
  for (const Stmt& stmt : source.body)
    walk(stmt, on_expr, on_stmt);
}

bool Compiler::calls_super(const as3::Source& source) {
  bool found = false;
  const auto on_expr = [&found](const Expr& expr) {
    if (expr.kind == ExprKind::Call && expr.args[0].kind == ExprKind::Super)
      found = true;
  };
  const auto on_stmt = [](const Stmt&) {};
  for (const Stmt& stmt : source.body)
    walk(stmt, on_expr, on_stmt);
  return found;
}

}  // namespace fo4::abc::as3
