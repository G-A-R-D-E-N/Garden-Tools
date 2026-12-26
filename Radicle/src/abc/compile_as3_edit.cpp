#include <fo4/abc/opcodes.hpp>

#include "compile_as3_compiler.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::abc::as3 {

namespace {

struct Reference {
  std::uint32_t multiname{0};
  std::uint32_t method{0};
  std::optional<std::uint32_t> arguments;
};

struct Usage {
  std::vector<Reference> names;
  std::set<std::string> strings;
  std::set<std::uint32_t> slots;
};

Usage live_usage(const AbcFile& file) {
  std::vector<std::uint32_t> pending;
  const auto push_trait = [&](const AbcTrait& trait) {
    if (trait.kind == AbcTraitKind::Function) {
      pending.push_back(trait.class_index);
    } else if (trait.kind == AbcTraitKind::Method || trait.kind == AbcTraitKind::Getter ||
               trait.kind == AbcTraitKind::Setter) {
      pending.push_back(trait.method_index);
    }
  };
  for (const AbcInstanceInfo& instance : file.instances) {
    pending.push_back(instance.iinit);
    for (const AbcTrait& trait : instance.traits) push_trait(trait);
  }
  for (const AbcClassInfo& info : file.classes) {
    pending.push_back(info.cinit);
    for (const AbcTrait& trait : info.traits) push_trait(trait);
  }
  for (const AbcScriptInfo& script : file.scripts) {
    pending.push_back(script.init);
    for (const AbcTrait& trait : script.traits) push_trait(trait);
  }
  Usage usage;
  std::set<std::uint32_t> seen;
  while (!pending.empty()) {
    const std::uint32_t method = pending.back();
    pending.pop_back();
    if (!seen.insert(method).second)
      continue;
    for (const AbcMethodBody& body : file.bodies) {
      if (body.method != method)
        continue;
      std::vector<AbcInstruction> code;
      if (decode_code(body.code, code, body.exceptions) != AbcStatus::Ok) {
        throw as3::Failure{1, 1, "method " + std::to_string(method) + " cannot be read, so uses cannot be checked"};
      }
      for (const AbcInstruction& instruction : code) {
        if ((instruction.opcode == 0x6C || instruction.opcode == 0x6D) && !instruction.operands.empty()) {
          usage.slots.insert(instruction.operands.front().value);
        }
        for (std::size_t i = 0; i < instruction.operands.size(); ++i) {
          const AbcDecodedOperand& operand = instruction.operands[i];
          if (operand.role == AbcOperandRole::Method)
            pending.push_back(operand.value);
          if (operand.role == AbcOperandRole::String)
            usage.strings.insert(file.string_at(operand.value));
          if (operand.role != AbcOperandRole::Multiname)
            continue;
          Reference reference{operand.value, method, std::nullopt};
          if (i + 1 < instruction.operands.size() && instruction.operands[i + 1].role == AbcOperandRole::Count) {
            reference.arguments = instruction.operands[i + 1].value;
          }
          usage.names.push_back(reference);
        }
      }
    }
  }
  return usage;
}

std::string local_name(const AbcFile& file, std::uint32_t multiname) {
  if (multiname >= file.pool.multinames.size())
    return {};
  const AbcMultiname& value = file.pool.multinames[multiname];
  if (value.kind == AbcMultinameKind::TypeName || value.kind == AbcMultinameKind::MultinameL ||
      value.kind == AbcMultinameKind::MultinameLA || value.kind == AbcMultinameKind::RTQNameL ||
      value.kind == AbcMultinameKind::RTQNameLA) {
    return {};
  }
  return file.string_at(value.name);
}

std::size_t declarations(const AbcFile& file, const std::string& name) {
  const auto count = [&](const std::vector<AbcTrait>& traits) {
    return static_cast<std::size_t>(std::count_if(
        traits.begin(), traits.end(), [&](const AbcTrait& trait) { return local_name(file, trait.name) == name; }));
  };
  std::size_t total = 0;
  for (const AbcInstanceInfo& instance : file.instances)
    total += count(instance.traits);
  for (const AbcClassInfo& info : file.classes)
    total += count(info.traits);
  for (const AbcScriptInfo& script : file.scripts)
    total += count(script.traits);
  return total;
}

struct Target {
  std::vector<AbcTrait>* traits{nullptr};
  std::vector<AbcTrait> found;
  std::string name;
};

Target find_member(AbcFile& file, std::uint32_t class_index, std::string_view written) {
  if (class_index >= file.instances.size() || class_index >= file.classes.size()) {
    throw as3::Failure{1, 1, "no such class"};
  }
  Target target;
  const bool is_static = written.starts_with("static ");
  target.name = std::string(is_static ? written.substr(7) : written);
  target.traits = is_static ? &file.classes[class_index].traits : &file.instances[class_index].traits;
  for (const AbcTrait& trait : *target.traits) {
    if (local_name(file, trait.name) == target.name)
      target.found.push_back(trait);
  }
  if (target.found.empty()) {
    throw as3::Failure{
        1, 1, "the class has no " + std::string(is_static ? "static " : "") + "member named '" + target.name + "'"};
  }
  return target;
}

void require_unused_interface_name(const AbcFile& file, std::uint32_t class_index, const std::string& name) {
  for (const AbcInstanceInfo& other : file.instances) {
    if (!other.is_interface() || !implements(file, file.instances[class_index], other.name, 0))
      continue;
    for (const AbcTrait& trait : other.traits) {
      if (local_name(file, trait.name) == name) {
        throw as3::Failure{1, 1, "an interface of this class requires '" + name + "'"};
      }
    }
  }
}

bool same_access(const AbcFile& file, std::uint32_t multiname, const std::string& access) {
  const std::uint32_t space = file.pool.multinames[multiname].ns;
  if (space >= file.pool.namespaces.size())
    return false;
  const AbcNamespaceKind kind = file.pool.namespaces[space].kind;
  if (access == "private")
    return kind == AbcNamespaceKind::Private;
  if (access == "protected")
    return kind == AbcNamespaceKind::Protected;
  if (access == "internal")
    return kind == AbcNamespaceKind::PackageInternal;
  return kind == AbcNamespaceKind::Package && file.namespace_at(space).empty();
}

bool matches_target_qname(const AbcFile& file, std::uint32_t multiname, std::uint32_t space, const std::string& name,
                          std::size_t depth = 0) {
  if (multiname == 0 || multiname >= file.pool.multinames.size() || depth > 16)
    return false;
  const AbcMultiname& value = file.pool.multinames[multiname];
  if (value.kind == AbcMultinameKind::TypeName) {
    if (matches_target_qname(file, value.name, space, name, depth + 1))
      return true;
    for (const std::uint32_t param : value.params) {
      if (matches_target_qname(file, param, space, name, depth + 1))
        return true;
    }
    return false;
  }
  return value.kind == AbcMultinameKind::QName && value.ns == space && file.string_at(value.name) == name;
}

bool used_as_type_name(const AbcFile& file, std::uint32_t space, const std::string& name) {
  const auto hit = [&](std::uint32_t mn) { return matches_target_qname(file, mn, space, name); };
  const auto check_traits = [&](const std::vector<AbcTrait>& traits) {
    return std::any_of(traits.begin(), traits.end(), [&](const AbcTrait& trait) { return hit(trait.type_name); });
  };
  for (const AbcMethodInfo& method : file.methods) {
    if (hit(method.return_type))
      return true;
    for (const std::uint32_t param : method.param_types) {
      if (hit(param))
        return true;
    }
  }
  for (const AbcInstanceInfo& instance : file.instances) {
    if (hit(instance.name) || hit(instance.super_index) || check_traits(instance.traits))
      return true;
    for (const std::uint32_t iface : instance.interfaces) {
      if (hit(iface))
        return true;
    }
  }
  for (const AbcClassInfo& info : file.classes) {
    if (check_traits(info.traits))
      return true;
  }
  for (const AbcScriptInfo& script : file.scripts) {
    if (check_traits(script.traits))
      return true;
  }
  for (const AbcMethodBody& body : file.bodies) {
    if (check_traits(body.traits))
      return true;
    for (const AbcException& ex : body.exceptions) {
      if (hit(ex.exc_type) || hit(ex.var_name))
        return true;
    }
  }
  return false;
}

}  // namespace

void remove_member(AbcFile& file, std::uint32_t class_index, std::string_view written) {
  const Target target = find_member(file, class_index, written);
  require_unused_interface_name(file, class_index, target.name);
  std::set<std::uint32_t> removed;
  for (const AbcTrait& trait : target.found) {
    if (trait.kind != AbcTraitKind::Slot && trait.kind != AbcTraitKind::Const)
      removed.insert(trait.method_index);
  }
  std::set<std::uint32_t> own{file.instances[class_index].iinit, file.classes[class_index].cinit};
  for (const AbcTrait& trait : file.instances[class_index].traits)
    own.insert(trait.method_index);
  for (const AbcTrait& trait : file.classes[class_index].traits)
    own.insert(trait.method_index);
  const bool shared = declarations(file, target.name) > target.found.size();
  const std::uint32_t space = file.pool.multinames[target.found.front().name].ns;
  const bool hidden =
      space < file.pool.namespaces.size() && file.pool.namespaces[space].kind == AbcNamespaceKind::Private;
  const Usage usage = live_usage(file);
  if (usage.strings.contains(target.name)) {
    throw as3::Failure{1, 1, "'" + target.name + "' also appears as a string, so it cannot be removed safely"};
  }
  for (const AbcTrait& trait : target.found) {
    const bool field = trait.kind == AbcTraitKind::Slot || trait.kind == AbcTraitKind::Const;
    if (field && trait.slot_id != 0 && usage.slots.contains(trait.slot_id)) {
      throw as3::Failure{1, 1, "'" + target.name + "' may be read by slot number, so it cannot be removed safely"};
    }
  }
  for (const Reference& reference : usage.names) {
    if (local_name(file, reference.multiname) != target.name || removed.contains(reference.method))
      continue;
    if (shared && hidden && !own.contains(reference.method))
      continue;
    throw as3::Failure{1, 1, "'" + target.name + "' is still used by method " + std::to_string(reference.method)};
  }
  std::erase_if(*target.traits, [&](const AbcTrait& trait) { return local_name(file, trait.name) == target.name; });
}

void rename_member(AbcFile& file, std::uint32_t class_index, std::string_view written, const std::string& renamed) {
  const Target target = find_member(file, class_index, written);
  const bool identifier = !renamed.empty() && std::isdigit(static_cast<unsigned char>(renamed.front())) == 0 &&
                          std::all_of(renamed.begin(), renamed.end(), [](char ch) {
                            return std::isalnum(static_cast<unsigned char>(ch)) != 0 || ch == '_' || ch == '$';
                          });
  if (!identifier)
    throw as3::Failure{1, 1, "write the new name as one plain identifier"};
  require_unused_interface_name(file, class_index, target.name);
  if (declares(file, *target.traits, renamed, AbcTraitKind::Slot) ||
      inherits(file, class_index, renamed, AbcTraitKind::Slot)) {
    throw as3::Failure{1, 1, "the class already has a member named '" + renamed + "'"};
  }
  if (declarations(file, target.name) > target.found.size()) {
    throw as3::Failure{1, 1,
                       "'" + target.name +
                           "' is also declared elsewhere (an override, an interface or "
                           "another class), so it cannot be renamed safely"};
  }
  const std::uint32_t space = file.pool.multinames[target.found.front().name].ns;
  if (used_as_type_name(file, space, target.name)) {
    throw as3::Failure{1, 1, "'" + target.name + "' is also used as a type name, so it cannot be renamed safely"};
  }
  const Usage usage = live_usage(file);
  for (const Reference& reference : usage.names) {
    if (local_name(file, reference.multiname) != target.name)
      continue;
    const AbcMultiname& value = file.pool.multinames[reference.multiname];
    if (value.kind != AbcMultinameKind::QName || value.ns != space) {
      throw as3::Failure{1, 1,
                         "method " + std::to_string(reference.method) + " looks '" + target.name +
                             "' up by name at run time, so it cannot be renamed safely"};
    }
  }
  if (usage.strings.contains(target.name)) {
    throw as3::Failure{1, 1, "'" + target.name + "' also appears as a string, so it cannot be renamed safely"};
  }
  const std::uint32_t text = intern_string(file, renamed);
  for (AbcMultiname& value : file.pool.multinames) {
    if (value.kind == AbcMultinameKind::QName && value.ns == space && file.string_at(value.name) == target.name) {
      value.name = text;
    }
  }
}

void replace_member(AbcFile& file, std::uint32_t class_index, const as3::Source& parsed) {
  const auto& words = parsed.words;
  const bool accessor = words.size() == 2 && (words[0] == "get" || words[0] == "set");
  if (!parsed.signature || (words.size() != 1 && !accessor)) {
    throw as3::Failure{1, 1, "write the whole function with its new signature"};
  }
  const AbcTraitKind kind = !accessor           ? AbcTraitKind::Method
                            : words[0] == "get" ? AbcTraitKind::Getter
                                                : AbcTraitKind::Setter;
  const bool is_static =
      std::find(parsed.modifiers.begin(), parsed.modifiers.end(), "static") != parsed.modifiers.end();
  const Target target = find_member(file, class_index, (is_static ? "static " : "") + words.back());
  const auto found = std::find_if(target.found.begin(), target.found.end(),
                                  [kind](const AbcTrait& trait) { return trait.kind == kind; });
  if (found == target.found.end())
    throw as3::Failure{1, 1, "that member is not this kind of function"};
  for (const std::string& word : parsed.modifiers) {
    if (word == "static")
      continue;
    const bool access = word == "public" || word == "private" || word == "protected" || word == "internal";
    const bool kept = access ? same_access(file, found->name, word)
                             : (word == "override" && found->is_override()) || (word == "final" && found->is_final());
    if (!kept)
      throw as3::Failure{1, 1, "'" + word + "' differs from the member; modifiers cannot be changed"};
  }
  const std::uint32_t method = found->method_index;
  if (method >= file.methods.size())
    throw as3::Failure{1, 1, "that member has no method"};
  const AbcMethodInfo before = file.methods[method];
  Compiler compiler(file, method, 0);
  compiler.use_imports(parsed.imports);
  AbcMethodInfo after = compiler.method_info(*parsed.signature, 1, 1);
  after.name = before.name;
  if (kind == AbcTraitKind::Getter && (after.param_count != 0 || after.needs_rest())) {
    throw as3::Failure{1, 1, "a getter cannot take parameters"};
  }
  if (kind == AbcTraitKind::Setter && (after.param_count != 1 || after.needs_rest())) {
    throw as3::Failure{1, 1, "a setter must take exactly one parameter"};
  }
  const bool changed = after.param_types != before.param_types || after.return_type != before.return_type ||
                       after.options.size() != before.options.size() || after.needs_rest() != before.needs_rest();
  if (changed) {
    require_unused_interface_name(file, class_index, target.name);
    if (declarations(file, target.name) > target.found.size()) {
      throw as3::Failure{1, 1, "'" + target.name + "' is also declared elsewhere, so its signature cannot change"};
    }
    const std::size_t required = after.param_count - after.options.size();
    for (const Reference& reference : live_usage(file).names) {
      if (kind != AbcTraitKind::Method || reference.method == method)
        continue;
      if (local_name(file, reference.multiname) != target.name)
        continue;
      if (!reference.arguments) {
        throw as3::Failure{1, 1,
                           "method " + std::to_string(reference.method) + " references '" + target.name +
                               "' as a value, so its signature cannot change safely"};
      }
      if (*reference.arguments < required || (!after.needs_rest() && *reference.arguments > after.param_count)) {
        throw as3::Failure{1, 1,
                           "method " + std::to_string(reference.method) + " calls it with " +
                               std::to_string(*reference.arguments) + " arguments"};
      }
    }
  }
  file.methods[method] = after;
  if (file.instances[class_index].is_interface()) {
    if (!parsed.bodiless)
      throw as3::Failure{1, 1, "an interface function has no body"};
    return;
  }
  compile_parsed(file, method, parsed);
}

}  // namespace fo4::abc::as3
