#include "compile_as3_compiler.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fo4::abc::as3 {

namespace {

struct MemberPlan {
  std::uint32_t name_space{0};
  bool is_static{false};
  std::uint8_t attrs{0};
};

std::uint32_t namespace_for(AbcFile& file, std::size_t class_index, const std::string& access) {
  const AbcInstanceInfo& instance = file.instances[class_index];
  if (access == "protected") {
    if (!instance.has_protected_ns())
      throw as3::Failure{1, 1, "this class has no protected namespace"};
    return instance.protected_ns;
  }
  if (access == "private") {
    for (const auto* traits : {&instance.traits, &std::as_const(file.classes[class_index]).traits}) {
      for (const AbcTrait& trait : *traits) {
        if (trait.name >= file.pool.multinames.size())
          continue;
        const std::uint32_t space = file.pool.multinames[trait.name].ns;
        if (space < file.pool.namespaces.size() && file.pool.namespaces[space].kind == AbcNamespaceKind::Private) {
          return space;
        }
      }
    }
  }
  std::string package;
  if (access == "internal" && instance.name < file.pool.multinames.size()) {
    package = file.namespace_at(file.pool.multinames[instance.name].ns);
  }
  const auto kind = access == "public"    ? AbcNamespaceKind::Package
                    : access == "private" ? AbcNamespaceKind::Private
                                          : AbcNamespaceKind::PackageInternal;
  const std::uint32_t text = intern_string(file, package);
  auto& spaces = file.pool.namespaces;
  if (spaces.empty())
    spaces.emplace_back();
  for (std::size_t i = 1; access != "private" && i < spaces.size(); ++i) {
    if (spaces[i].kind == kind && file.string_at(spaces[i].name) == package)
      return static_cast<std::uint32_t>(i);
  }
  spaces.push_back(AbcNamespace{kind, text});
  return static_cast<std::uint32_t>(spaces.size() - 1);
}

MemberPlan plan_member(AbcFile& file, std::size_t class_index, const std::vector<std::string>& modifiers) {
  MemberPlan plan;
  std::string access;
  for (const std::string& word : modifiers) {
    if (word == "public" || word == "private" || word == "protected" || word == "internal") {
      if (!access.empty())
        throw as3::Failure{1, 1, "write only one access modifier"};
      access = word;
    } else if (word == "static") {
      plan.is_static = true;
    } else if (word == "final") {
      plan.attrs |= 0x01u;
    } else if (word == "override") {
      plan.attrs |= 0x02u;
    } else {
      throw as3::Failure{1, 1, "'" + word + "' is not a supported modifier"};
    }
  }
  plan.name_space = namespace_for(file, class_index, access.empty() ? "internal" : access);
  return plan;
}

std::uint32_t new_method(AbcFile& file, const AbcMethodInfo& info, std::uint32_t scope) {
  const std::array<std::uint8_t, 3> placeholder{0xD0, 0x30, 0x47};
  std::uint32_t index = 0;
  std::string message;
  if (add_method(file, info, placeholder, index, message) != AbcEditStatus::Ok)
    throw as3::Failure{1, 1, message};
  file.bodies.back().init_scope_depth = scope;
  file.bodies.back().max_scope_depth = scope + 1;
  return index;
}

bool constant_initializer(const as3::VarDecl& field) {
  if (!field.init)
    return true;
  const Expr& written = *field.init;
  const bool negated = written.kind == ExprKind::Unary && written.text == "-";
  const Expr& literal = negated ? written.args[0] : written;
  const bool integral = field.type.name == "int" || field.type.name == "uint";
  if (literal.kind == ExprKind::Int || literal.kind == ExprKind::Number)
    return integral || literal.number != 0;
  if (literal.kind == ExprKind::String)
    return !literal.text.empty();
  return literal.kind == ExprKind::Constant && literal.text != "undefined" && literal.text != "NaN" &&
         literal.text != "Infinity";
}

Stmt field_assignment(const as3::VarDecl& field, bool on_this) {
  Expr target;
  target.line = field.line;
  target.column = field.column;
  target.text = field.name;
  target.kind = ExprKind::Name;
  if (on_this) {
    Expr self = target;
    self.kind = ExprKind::This;
    target.kind = ExprKind::Member;
    target.args.push_back(std::move(self));
  }
  Expr assignment;
  assignment.kind = ExprKind::Assign;
  assignment.text = "=";
  assignment.line = field.line;
  assignment.column = field.column;
  assignment.args.push_back(std::move(target));
  assignment.args.push_back(*field.init);
  Stmt stmt;
  stmt.kind = StmtKind::Expression;
  stmt.line = field.line;
  stmt.column = field.column;
  stmt.exprs.push_back(std::move(assignment));
  return stmt;
}

std::uint32_t new_class_name(AbcFile& file, Compiler& names, const as3::ClassSource& declared, bool exported) {
  std::uint32_t name = names.qualified(declared.package, declared.name);
  if (!exported) {
    AbcMultiname internal = file.pool.multinames[name];
    const std::uint32_t text = intern_string(file, declared.package);
    file.pool.namespaces.push_back(AbcNamespace{AbcNamespaceKind::PackageInternal, text});
    internal.ns = static_cast<std::uint32_t>(file.pool.namespaces.size() - 1);
    std::string message;
    if (intern_multiname(file, internal, name, message) != AbcEditStatus::Ok)
      throw as3::Failure{1, 1, message};
  }
  for (const AbcInstanceInfo& instance : file.instances) {
    if (file.multiname_at(instance.name) == file.multiname_at(name)) {
      throw as3::Failure{1, 1, "the file already has a class with this name"};
    }
  }
  return name;
}

void publish_class(AbcFile& file, std::uint32_t script_init, std::uint32_t name, std::uint32_t class_index) {
  AbcTrait published;
  published.name = name;
  published.kind = AbcTraitKind::Class;
  published.class_index = class_index;
  AbcScriptInfo entry;
  entry.init = script_init;
  entry.traits.push_back(published);
  file.scripts.insert(file.scripts.empty() ? file.scripts.end() : file.scripts.end() - 1, entry);
}

}  // namespace

bool declares(const AbcFile& file, const std::vector<AbcTrait>& traits, const std::string& name, AbcTraitKind kind) {
  return std::any_of(traits.begin(), traits.end(), [&](const AbcTrait& trait) {
    if (trait.name >= file.pool.multinames.size())
      return false;
    const bool pair = (kind == AbcTraitKind::Getter && trait.kind == AbcTraitKind::Setter) ||
                      (kind == AbcTraitKind::Setter && trait.kind == AbcTraitKind::Getter);
    return !pair && file.string_at(file.pool.multinames[trait.name].name) == name;
  });
}

bool inherits(const AbcFile& file, std::size_t class_index, const std::string& name, AbcTraitKind kind) {
  std::uint32_t parent = file.instances[class_index].super_index;
  for (std::size_t depth = 0; depth < file.instances.size() && parent != 0; ++depth) {
    const auto found = std::find_if(file.instances.begin(), file.instances.end(),
                                    [parent](const AbcInstanceInfo& one) { return one.name == parent; });
    if (found == file.instances.end())
      return false;
    const bool hit = std::any_of(found->traits.begin(), found->traits.end(), [&](const AbcTrait& trait) {
      if (trait.name >= file.pool.multinames.size())
        return false;
      const std::uint32_t ns = file.pool.multinames[trait.name].ns;
      if (ns < file.pool.namespaces.size() && file.pool.namespaces[ns].kind == AbcNamespaceKind::Private)
        return false;
      const bool pair = (kind == AbcTraitKind::Getter && trait.kind == AbcTraitKind::Setter) ||
                        (kind == AbcTraitKind::Setter && trait.kind == AbcTraitKind::Getter);
      return !pair && file.string_at(file.pool.multinames[trait.name].name) == name;
    });
    if (hit)
      return true;
    parent = found->super_index;
  }
  return false;
}

static bool same_multiname(const AbcFile& file, std::uint32_t a, std::uint32_t b, std::size_t depth = 0) {
  if (a == b)
    return true;
  if (a == 0 || b == 0 || depth > 16)
    return false;
  if (a >= file.pool.multinames.size() || b >= file.pool.multinames.size())
    return false;
  const AbcMultiname& ma = file.pool.multinames[a];
  const AbcMultiname& mb = file.pool.multinames[b];
  if (ma.kind != mb.kind)
    return false;
  if (ma.kind == AbcMultinameKind::TypeName) {
    if (!same_multiname(file, ma.name, mb.name, depth + 1) || ma.params.size() != mb.params.size())
      return false;
    for (std::size_t i = 0; i < ma.params.size(); ++i) {
      if (!same_multiname(file, ma.params[i], mb.params[i], depth + 1))
        return false;
    }
    return true;
  }
  if (file.string_at(ma.name) != file.string_at(mb.name))
    return false;
  if (ma.ns >= file.pool.namespaces.size() || mb.ns >= file.pool.namespaces.size())
    return ma.ns == mb.ns;
  const AbcNamespace& na = file.pool.namespaces[ma.ns];
  const AbcNamespace& nb = file.pool.namespaces[mb.ns];
  return na.kind == nb.kind && file.namespace_at(ma.ns) == file.namespace_at(mb.ns);
}

static bool same_signature(const AbcFile& file, const AbcMethodInfo& actual, const AbcMethodInfo& required) {
  if (actual.param_count != required.param_count || actual.needs_rest() != required.needs_rest() ||
      actual.options.size() != required.options.size()) {
    return false;
  }
  if (!same_multiname(file, actual.return_type, required.return_type))
    return false;
  for (std::uint32_t i = 0; i < required.param_count; ++i) {
    const std::uint32_t a = i < actual.param_types.size() ? actual.param_types[i] : 0;
    const std::uint32_t r = i < required.param_types.size() ? required.param_types[i] : 0;
    if (!same_multiname(file, a, r))
      return false;
  }
  return true;
}

static bool is_public_trait(const AbcFile& file, const AbcTrait& trait) {
  if (trait.name >= file.pool.multinames.size())
    return false;
  const std::uint32_t space = file.pool.multinames[trait.name].ns;
  return space < file.pool.namespaces.size() && file.pool.namespaces[space].kind == AbcNamespaceKind::Package &&
         file.namespace_at(space).empty();
}

static bool provides(const AbcFile& file, std::size_t class_index, const std::string& name, AbcTraitKind kind,
                     const AbcMethodInfo& required) {
  const AbcInstanceInfo* type = &file.instances[class_index];
  for (std::size_t depth = 0; type != nullptr && depth <= file.instances.size(); ++depth) {
    for (const AbcTrait& trait : type->traits) {
      if (trait.kind == kind && is_public_trait(file, trait) &&
          file.string_at(file.pool.multinames[trait.name].name) == name && trait.method_index < file.methods.size() &&
          same_signature(file, file.methods[trait.method_index], required)) {
        return true;
      }
    }
    const std::uint32_t parent = type->super_index;
    const auto found = std::find_if(file.instances.begin(), file.instances.end(),
                                    [parent](const AbcInstanceInfo& one) { return one.name == parent; });
    type = parent != 0 && found != file.instances.end() ? &*found : nullptr;
  }
  return false;
}

void compile_parsed(AbcFile& file, std::uint32_t method_index, const as3::Source& source) {
  std::size_t body = 0;
  while (body < file.bodies.size() && file.bodies[body].method != method_index)
    ++body;
  if (body >= file.bodies.size())
    throw as3::Failure{1, 1, "this method has no body to compile into"};
  Compiler compiler(file, method_index, static_cast<std::uint32_t>(body));
  const std::vector<std::uint8_t> code = compiler.run(source);
  std::string message;
  if (compiler.commit(code, message) != AbcEditStatus::Ok)
    throw as3::Failure{1, 1, message};
}

std::optional<std::uint32_t> declare_member(AbcFile& edited, std::uint32_t class_index, const as3::Source& parsed) {
  const MemberPlan plan = plan_member(edited, class_index, parsed.modifiers);
  const std::uint32_t context =
      plan.is_static ? edited.classes[class_index].cinit : edited.instances[class_index].iinit;
  std::size_t sibling = 0;
  while (sibling < edited.bodies.size() && edited.bodies[sibling].method != context)
    ++sibling;
  if (sibling >= edited.bodies.size())
    throw as3::Failure{1, 1, "this class has no initializer body"};

  std::string name;
  AbcTrait trait;
  trait.attrs = plan.attrs;
  if (parsed.field) {
    name = parsed.field->name;
    trait.kind = parsed.field->is_const ? AbcTraitKind::Const : AbcTraitKind::Slot;
    if (plan.attrs != 0)
      throw as3::Failure{1, 1, "a variable cannot be final or override"};
  } else {
    const auto& words = parsed.words;
    const bool accessor = words.size() == 2 && (words[0] == "get" || words[0] == "set");
    if (words.size() != 1 && !accessor)
      throw as3::Failure{1, 1, "write one plain name for the new function"};
    name = words.back();
    trait.kind = !accessor ? AbcTraitKind::Method : words[0] == "get" ? AbcTraitKind::Getter : AbcTraitKind::Setter;
  }
  auto& traits = plan.is_static ? edited.classes[class_index].traits : edited.instances[class_index].traits;
  if (declares(edited, traits, name, trait.kind)) {
    throw as3::Failure{1, 1, "the class already has a member named '" + name + "'"};
  }
  if (!plan.is_static && (plan.attrs & 0x02u) == 0 && inherits(edited, class_index, name, trait.kind)) {
    throw as3::Failure{1, 1, "'" + name + "' exists in a parent class; write override"};
  }
  if (!plan.is_static && (plan.attrs & 0x02u) != 0) {
    std::uint32_t parent = edited.instances[class_index].super_index;
    for (std::size_t d = 0; d < edited.instances.size() && parent != 0; ++d) {
      const auto found = std::find_if(edited.instances.begin(), edited.instances.end(),
                                      [parent](const AbcInstanceInfo& one) { return one.name == parent; });
      if (found == edited.instances.end())
        break;
      for (const AbcTrait& base_trait : found->traits) {
        if (base_trait.kind == trait.kind && base_trait.name < edited.pool.multinames.size() &&
            edited.string_at(edited.pool.multinames[base_trait.name].name) == name) {
          const std::uint32_t ns = edited.pool.multinames[base_trait.name].ns;
          if (ns < edited.pool.namespaces.size() && edited.pool.namespaces[ns].kind == AbcNamespaceKind::Private)
            continue;
          if (base_trait.is_final())
            throw as3::Failure{1, 1, "'" + name + "' is final in a parent class and cannot be overridden"};
        }
      }
      parent = found->super_index;
    }
  }
  AbcMultiname qualified;
  qualified.kind = AbcMultinameKind::QName;
  qualified.ns = plan.name_space;
  qualified.name = intern_string(edited, name);
  std::string message;
  if (intern_multiname(edited, qualified, trait.name, message) != AbcEditStatus::Ok) {
    throw as3::Failure{1, 1, message};
  }

  Compiler compiler(edited, context, static_cast<std::uint32_t>(sibling));
  compiler.use_imports(parsed.imports);
  if (parsed.field) {
    const as3::VarDecl& field = *parsed.field;
    trait.type_name = compiler.declared_type(field.type, field.line, field.column);
    if (field.init) {
      const AbcOptionalValue value = compiler.constant_value(*field.init);
      trait.value_index = value.index;
      trait.value_kind = value.kind;
      const bool integral = field.type.name == "int" || field.type.name == "uint";
      if (value.index == 0 && !integral) {
        throw as3::Failure{field.line, field.column, "set this value in the constructor instead"};
      }
    }
    traits.push_back(trait);
    return std::nullopt;
  }

  AbcMethodInfo info = compiler.method_info(*parsed.signature, 1, 1);
  info.name = intern_string(edited, name);
  trait.method_index = new_method(edited, info, edited.bodies[sibling].init_scope_depth);
  auto& target = plan.is_static ? edited.classes[class_index].traits : edited.instances[class_index].traits;
  target.push_back(trait);
  return trait.method_index;
}

void build_class(AbcFile& file, const as3::ClassSource& declared) {
  std::uint8_t flags = 0x01u | 0x08u;
  bool exported = false;
  for (const std::string& word : declared.modifiers) {
    if (word == "public")
      exported = true;
    else if (word == "final")
      flags |= 0x02u;
    else if (word == "dynamic")
      flags &= static_cast<std::uint8_t>(~0x01u);
    else if (word != "internal")
      throw as3::Failure{1, 1, "'" + word + "' is not a supported class modifier"};
  }

  AbcMethodInfo script_info;
  const std::uint32_t script_init = new_method(file, script_info, 1);
  const auto script_body = static_cast<std::uint32_t>(file.bodies.size() - 1);
  Compiler names(file, script_init, script_body);
  names.use_imports(declared.imports);

  const std::uint32_t name = new_class_name(file, names, declared, exported);
  const std::uint32_t object = names.qualified("", "Object");
  const std::uint32_t base = declared.base ? names.declared_type(declared.base, 1, 1) : object;
  if (base == 0 || base == name)
    throw as3::Failure{1, 1, "this is not a class that can be extended"};
  std::vector<std::uint32_t> chain{base};
  for (std::size_t depth = 0; depth < file.instances.size() && chain.back() != object; ++depth) {
    const auto found = std::find_if(file.instances.begin(), file.instances.end(),
                                    [&chain](const AbcInstanceInfo& one) { return one.name == chain.back(); });
    if (found == file.instances.end())
      break;
    if (depth == 0 && (found->is_final() || found->is_interface())) {
      throw as3::Failure{1, 1, "a final class or an interface cannot be extended"};
    }
    chain.push_back(found->super_index != 0 ? found->super_index : object);
  }
  if (chain.back() != object)
    chain.push_back(object);
  std::reverse(chain.begin(), chain.end());

  AbcInstanceInfo instance;
  instance.name = name;
  instance.super_index = base;
  instance.flags = flags;
  const std::string owner = declared.package.empty() ? declared.name : declared.package + ":" + declared.name;
  const std::uint32_t owner_text = intern_string(file, owner);
  file.pool.namespaces.push_back(AbcNamespace{AbcNamespaceKind::Protected, owner_text});
  instance.protected_ns = static_cast<std::uint32_t>(file.pool.namespaces.size() - 1);
  for (const TypeRef& one : declared.interfaces) {
    const std::uint32_t iface = names.declared_type(one, 1, 1);
    for (const AbcInstanceInfo& existing : file.instances) {
      if (existing.name == iface && !existing.is_interface()) {
        throw as3::Failure{1, 1, "'" + one.name + "' is a class, not an interface"};
      }
    }
    instance.interfaces.push_back(iface);
  }

  const auto depth = static_cast<std::uint32_t>(chain.size());
  const std::uint32_t cinit = new_method(file, AbcMethodInfo{}, 2 + depth);
  instance.iinit = new_method(file, AbcMethodInfo{}, 3 + depth);
  const std::uint32_t iinit = instance.iinit;
  const auto class_index = static_cast<std::uint32_t>(file.instances.size());
  file.instances.push_back(instance);
  file.classes.push_back(AbcClassInfo{cinit, {}});

  as3::Source constructor;
  constructor.imports = declared.imports;
  as3::Source statics;
  statics.imports = declared.imports;
  std::vector<std::pair<std::uint32_t, const as3::Source*>> pending;
  std::vector<Stmt> instance_fields;
  for (const as3::Source& member : declared.members) {
    const bool is_static =
        std::find(member.modifiers.begin(), member.modifiers.end(), "static") != member.modifiers.end();
    if (member.signature && member.words.size() == 1 && member.words.front() == declared.name) {
      if (is_static || constructor.signature)
        throw as3::Failure{1, 1, "write one constructor"};
      if (member.bodiless)
        throw as3::Failure{1, 1, "write a body for the constructor"};
      constructor.signature = member.signature;
      constructor.body = member.body;
      continue;
    }
    if (member.field && !constant_initializer(*member.field)) {
      as3::Source bare = member;
      bare.field->init.reset();
      declare_member(file, class_index, bare);
      (is_static ? statics.body : instance_fields).push_back(field_assignment(*member.field, !is_static));
      continue;
    }
    if (const auto method = declare_member(file, class_index, member))
      pending.emplace_back(*method, &member);
  }
  constructor.body.insert(constructor.body.begin(), instance_fields.begin(), instance_fields.end());

  std::vector<std::uint32_t> pending_ifaces(file.instances[class_index].interfaces.begin(),
                                            file.instances[class_index].interfaces.end());
  std::vector<std::uint32_t> seen_ifaces;
  for (std::size_t q = 0; q < pending_ifaces.size(); ++q) {
    const std::uint32_t wanted = pending_ifaces[q];
    if (std::find(seen_ifaces.begin(), seen_ifaces.end(), wanted) != seen_ifaces.end())
      continue;
    seen_ifaces.push_back(wanted);
    for (const AbcInstanceInfo& other : file.instances) {
      if (other.name != wanted || !other.is_interface())
        continue;
      for (const AbcTrait& required : other.traits) {
        const std::string method = file.string_at(file.pool.multinames[required.name].name);
        if (required.method_index >= file.methods.size() ||
            !provides(file, class_index, method, required.kind, file.methods[required.method_index])) {
          throw as3::Failure{1, 1, "the interface requires public '" + method + "' with a matching signature"};
        }
      }
      pending_ifaces.insert(pending_ifaces.end(), other.interfaces.begin(), other.interfaces.end());
    }
  }

  if (constructor.signature) {
    Compiler compiler(file, iinit, static_cast<std::uint32_t>(file.bodies.size() - 1));
    compiler.use_imports(declared.imports);
    file.methods[iinit] = compiler.method_info(*constructor.signature, 1, 1);
  }
  compile_parsed(file, cinit, statics);
  compile_parsed(file, iinit, constructor);
  for (const auto& [method, member] : pending)
    compile_parsed(file, method, *member);

  Compiler script(file, script_init, script_body);
  std::vector<std::uint8_t> code{0xD0, 0x30, 0x65, 0x00};
  const auto operand = [&code](std::uint8_t opcode, std::uint32_t value) {
    code.push_back(opcode);
    do {
      auto byte = static_cast<std::uint8_t>(value & 0x7Fu);
      value >>= 7;
      if (value != 0)
        byte |= 0x80u;
      code.push_back(byte);
    } while (value != 0);
  };
  for (const std::uint32_t ancestor : chain) {
    operand(0x60, ancestor);
    code.push_back(0x30);
  }
  operand(0x60, base);
  operand(0x58, class_index);
  for (std::size_t i = 0; i < chain.size(); ++i)
    code.push_back(0x1D);
  operand(0x68, name);
  code.push_back(0x47);
  std::string message;
  file.bodies[script_body].max_scope_depth = file.bodies[script_body].init_scope_depth;
  if (replace_body_code(file, script_body, code, message) != AbcEditStatus::Ok)
    throw as3::Failure{1, 1, message};

  publish_class(file, script_init, name, class_index);
}

bool implements(const AbcFile& file, const AbcInstanceInfo& type, std::uint32_t wanted, std::size_t) {
  std::vector<std::uint32_t> pending(type.interfaces.begin(), type.interfaces.end());
  std::vector<std::uint32_t> seen;
  while (!pending.empty()) {
    const std::uint32_t one = pending.back();
    pending.pop_back();
    if (one == wanted)
      return true;
    if (std::find(seen.begin(), seen.end(), one) != seen.end())
      continue;
    seen.push_back(one);
    for (const AbcInstanceInfo& other : file.instances) {
      if (other.name == one)
        pending.insert(pending.end(), other.interfaces.begin(), other.interfaces.end());
    }
  }
  return false;
}

void add_interface_member(AbcFile& file, std::uint32_t class_index, const as3::Source& parsed) {
  const auto& words = parsed.words;
  const bool accessor = words.size() == 2 && (words[0] == "get" || words[0] == "set");
  if (!parsed.signature || !parsed.bodiless || (words.size() != 1 && !accessor) || !parsed.modifiers.empty()) {
    throw as3::Failure{1, 1, "write an interface function as: function name(...):Type;"};
  }
  AbcTrait trait;
  trait.kind = !accessor ? AbcTraitKind::Method : words[0] == "get" ? AbcTraitKind::Getter : AbcTraitKind::Setter;
  const std::string& name = words.back();
  const AbcInstanceInfo& owner = file.instances[class_index];
  if (declares(file, owner.traits, name, trait.kind)) {
    throw as3::Failure{1, 1, "the interface already has a member named '" + name + "'"};
  }
  Compiler compiler(file, owner.iinit, 0);
  compiler.use_imports(parsed.imports);
  AbcMethodInfo info = compiler.method_info(*parsed.signature, 1, 1);
  info.name = intern_string(file, name);
  for (std::size_t i = 0; i < file.instances.size(); ++i) {
    const AbcInstanceInfo& other = file.instances[i];
    if (other.is_interface() || !implements(file, other, owner.name, 0))
      continue;
    if (!provides(file, i, name, trait.kind, info)) {
      throw as3::Failure{1, 1,
                         "add public '" + name +
                             "' with a matching signature to every class that implements this interface first"};
    }
  }
  std::uint32_t space = 0;
  if (!owner.traits.empty()) {
    space = file.pool.multinames[owner.traits.front().name].ns;
  } else {
    const AbcMultiname& type = file.pool.multinames[owner.name];
    const std::string package = file.namespace_at(type.ns);
    const std::string type_name = file.string_at(type.name);
    const std::uint32_t text = intern_string(file, package.empty() ? type_name : package + ":" + type_name);
    file.pool.namespaces.push_back(AbcNamespace{AbcNamespaceKind::Namespace, text});
    space = static_cast<std::uint32_t>(file.pool.namespaces.size() - 1);
  }
  AbcMultiname qualified;
  qualified.kind = AbcMultinameKind::QName;
  qualified.ns = space;
  qualified.name = intern_string(file, name);
  std::string message;
  if (intern_multiname(file, qualified, trait.name, message) != AbcEditStatus::Ok)
    throw as3::Failure{1, 1, message};
  trait.method_index = static_cast<std::uint32_t>(file.methods.size());
  file.methods.push_back(info);
  file.instances[class_index].traits.push_back(trait);
}

void build_interface(AbcFile& file, const as3::ClassSource& declared) {
  bool exported = false;
  for (const std::string& word : declared.modifiers) {
    if (word == "public")
      exported = true;
    else if (word != "internal")
      throw as3::Failure{1, 1, "'" + word + "' is not a supported interface modifier"};
  }

  const std::uint32_t script_init = new_method(file, AbcMethodInfo{}, 1);
  const auto script_body = static_cast<std::uint32_t>(file.bodies.size() - 1);
  Compiler names(file, script_init, script_body);
  names.use_imports(declared.imports);

  AbcInstanceInfo instance;
  instance.name = new_class_name(file, names, declared, exported);
  instance.flags = 0x01u | 0x04u;
  for (const TypeRef& one : declared.interfaces)
    instance.interfaces.push_back(names.declared_type(one, 1, 1));
  const std::uint32_t cinit = new_method(file, AbcMethodInfo{}, 2);
  instance.iinit = static_cast<std::uint32_t>(file.methods.size());
  file.methods.push_back(AbcMethodInfo{});
  const std::uint32_t name = instance.name;
  const auto class_index = static_cast<std::uint32_t>(file.instances.size());
  file.instances.push_back(instance);
  file.classes.push_back(AbcClassInfo{cinit, {}});
  for (const as3::Source& member : declared.members)
    add_interface_member(file, class_index, member);

  std::vector<std::uint8_t> code{0xD0, 0x30, 0x65, 0x00, 0x20};
  const auto operand = [&code](std::uint8_t opcode, std::uint32_t value) {
    code.push_back(opcode);
    do {
      auto byte = static_cast<std::uint8_t>(value & 0x7Fu);
      value >>= 7;
      if (value != 0)
        byte |= 0x80u;
      code.push_back(byte);
    } while (value != 0);
  };
  operand(0x58, class_index);
  operand(0x68, name);
  code.push_back(0x47);
  std::string message;
  file.bodies[script_body].max_scope_depth = file.bodies[script_body].init_scope_depth;
  if (replace_body_code(file, script_body, code, message) != AbcEditStatus::Ok)
    throw as3::Failure{1, 1, message};
  publish_class(file, script_init, name, class_index);
}

}  // namespace fo4::abc::as3
