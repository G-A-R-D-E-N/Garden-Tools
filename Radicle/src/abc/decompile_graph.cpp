#include "decompile_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>
#include "decompile_write.hpp"
#include "fo4/core/hash.hpp"
#include <cstdio>

// --- Merged from decompile_graph.cpp ---
namespace fo4::abc::detail {

namespace {

using Adjacency = std::vector<std::vector<std::uint32_t>>;

void add_unique(std::vector<std::uint32_t>& list, std::uint32_t value) {
  if (std::find(list.begin(), list.end(), value) == list.end()) {
    list.push_back(value);
  }
}

AbcDecompileStatus refuse(AbcDecompileIssue& issue, AbcDecompileStatus status, std::uint32_t offset,
                          std::string message) {
  issue.status = status;
  issue.offset = offset;
  issue.message = std::move(message);
  return status;
}

std::uint32_t intersect(const std::vector<std::uint32_t>& idom, const std::vector<std::uint32_t>& order,
                        std::uint32_t a, std::uint32_t b) {
  while (a != b) {
    while (order[a] > order[b]) {
      a = idom[a];
    }
    while (order[b] > order[a]) {
      b = idom[b];
    }
  }
  return a;
}

/* Constraint: cooper-harvey-kennedy over reverse postorder; unreached nodes keep kNone. */
void compute_idoms(std::uint32_t nodes, std::uint32_t root, const Adjacency& succ,
                   const Adjacency& pred, std::vector<std::uint32_t>& idom,
                   std::vector<std::uint32_t>& rpo) {
  idom.assign(nodes, kNone);
  rpo.assign(nodes, kNone);
  std::vector<std::uint32_t> post;
  post.reserve(nodes);
  std::vector<bool> seen(nodes, false);
  std::vector<std::pair<std::uint32_t, std::size_t>> stack;
  stack.emplace_back(root, 0);
  seen[root] = true;
  while (!stack.empty()) {
    const std::uint32_t top = stack.back().first;
    if (stack.back().second < succ[top].size()) {
      const std::uint32_t next = succ[top][stack.back().second];
      ++stack.back().second;
      if (!seen[next]) {
        seen[next] = true;
        stack.emplace_back(next, 0);
      }
    } else {
      post.push_back(top);
      stack.pop_back();
    }
  }
  const std::size_t total = post.size();
  for (std::size_t i = 0; i < total; ++i) {
    rpo[post[i]] = static_cast<std::uint32_t>(total - 1 - i);
  }
  idom[root] = root;
  bool changed = true;
  while (changed) {
    changed = false;
    for (std::size_t i = total; i-- > 0;) {
      const std::uint32_t node = post[i];
      if (node == root) {
        continue;
      }
      std::uint32_t candidate = kNone;
      for (const std::uint32_t p : pred[node]) {
        if (rpo[p] == kNone || idom[p] == kNone) {
          continue;
        }
        candidate = candidate == kNone ? p : intersect(idom, rpo, p, candidate);
      }
      if (candidate != kNone && idom[node] != candidate) {
        idom[node] = candidate;
        changed = true;
      }
    }
  }
}

}  // namespace

bool FlowFacts::dominates(std::uint32_t a, std::uint32_t b) const {
  if (b >= idom.size() || idom[b] == kNone) {
    return false;
  }
  for (;;) {
    if (b == a) {
      return true;
    }
    if (idom[b] == b || idom[b] == kNone) {
      return false;
    }
    b = idom[b];
  }
}

bool FlowFacts::in_region(std::uint32_t header, std::uint32_t block) const {
  if (header >= region.size()) {
    return false;
  }
  return std::binary_search(region[header].begin(), region[header].end(), block);
}

bool is_conditional_branch(std::uint8_t opcode) {
  return opcode >= 0x0C && opcode <= 0x1A && opcode != 0x10;
}

bool is_noise_opcode(std::uint8_t opcode) {
  switch (opcode) {
    case 0x02:
    case 0x09:
    case 0xEF:
    case 0xF0:
    case 0xF1:
    case 0xF2:
    case 0xF3:
      return true;
    default:
      return false;
  }
}

bool is_get_local(std::uint8_t opcode) { return opcode == 0x62 || (opcode >= 0xD0 && opcode <= 0xD3); }

bool is_set_local(std::uint8_t opcode) { return opcode == 0x63 || (opcode >= 0xD4 && opcode <= 0xD7); }

/* Constraint: a condition-only block holds none of these, so merging it into a condition drops no statement. */
bool is_condition_hostile(std::uint8_t opcode) {
  if (is_set_local(opcode)) {
    return true;
  }
  switch (opcode) {
    case 0x03:
    case 0x05:
    case 0x06:
    case 0x07:
    case 0x08:
    case 0x1C:
    case 0x1D:
    case 0x29:
    case 0x30:
    case 0x32:
    case 0x3A:
    case 0x3B:
    case 0x3C:
    case 0x3D:
    case 0x3E:
    case 0x47:
    case 0x48:
    case 0x49:
    case 0x4E:
    case 0x4F:
    case 0x5A:
    case 0x61:
    case 0x68:
    case 0x69:
    case 0x6A:
    case 0x6B:
    case 0x6D:
    case 0x6F:
    case 0x92:
    case 0x94:
    case 0xC2:
    case 0xC3:
      return true;
    default:
      return false;
  }
}

AbcDecompileStatus compute_depths(const AbcFile& file, const AbcStructure& structure,
                                  const std::vector<HandlerEdge>& handlers, FlowFacts& facts,
                                  AbcDecompileIssue& issue) {
  const std::uint32_t count = static_cast<std::uint32_t>(structure.graph.blocks.size());
  facts.count = count;
  facts.depth.assign(count, kNone);
  facts.exit_depth.assign(count, kNone);
  if (count == 0) {
    return AbcDecompileStatus::Ok;
  }
  std::vector<std::uint32_t> pending;
  facts.depth[0] = 0;
  pending.push_back(0);
  while (!pending.empty()) {
    const std::uint32_t index = pending.back();
    pending.pop_back();
    const AbcBasicBlock& block = structure.graph.blocks[index];
    std::uint64_t depth = facts.depth[index];
    for (std::uint32_t i = 0; i < block.instruction_count; ++i) {
      const AbcInstruction& instruction = structure.instructions[block.first_instruction + i];
      std::uint64_t pops = 0;
      std::uint64_t pushes = 0;
      AbcFlowIssue flow_issue;
      if (stack_effect(file, instruction, pops, pushes, flow_issue) != AbcFlowStatus::Ok) {
        return refuse(issue, AbcDecompileStatus::StackShape,
                      static_cast<std::uint32_t>(instruction.offset), flow_issue.message);
      }
      if (pops > depth) {
        return refuse(issue, AbcDecompileStatus::StackShape,
                      static_cast<std::uint32_t>(instruction.offset),
                      std::string(mnemonic_of(instruction)) + " pops below the stack floor");
      }
      depth = depth - pops + pushes;
    }
    facts.exit_depth[index] = static_cast<std::uint32_t>(depth);
    const auto reach = [&](std::uint32_t target, std::uint64_t at) {
      if (target == kNone) {
        return true;
      }
      if (facts.depth[target] == kNone) {
        facts.depth[target] = static_cast<std::uint32_t>(at);
        pending.push_back(target);
        return true;
      }
      return static_cast<std::uint64_t>(facts.depth[target]) == at;
    };
    for (const AbcControlFlowEdge& edge : block.successors) {
      if (!reach(edge.block, depth)) {
        return refuse(issue, AbcDecompileStatus::StackShape, edge.target,
                      "stack depth differs between two paths into one block");
      }
    }
    for (const HandlerEdge& handler : handlers) {
      if (handler.from_block == index && !reach(handler.handler_block, 1)) {
        return refuse(issue, AbcDecompileStatus::StackShape, block.start_offset,
                      "an exception handler is also entered with another stack depth");
      }
    }
  }
  return AbcDecompileStatus::Ok;
}

AbcDecompileStatus analyse_flow(const AbcStructure& structure,
                                const std::vector<HandlerEdge>& handlers, FlowFacts& facts,
                                AbcDecompileIssue& issue) {
  const std::uint32_t count = facts.count;
  const std::vector<AbcBasicBlock>& blocks = structure.graph.blocks;
  facts.live.assign(count, false);
  for (std::uint32_t b = 0; b < count; ++b) {
    facts.live[b] = facts.depth[b] != kNone;
  }
  facts.succ.assign(count, {});
  facts.pred.assign(count, {});
  for (std::uint32_t b = 0; b < count; ++b) {
    if (!facts.live[b]) {
      continue;
    }
    for (const AbcControlFlowEdge& edge : blocks[b].successors) {
      if (edge.block != kNone && facts.live[edge.block]) {
        add_unique(facts.succ[b], edge.block);
      }
    }
  }
  for (std::uint32_t b = 0; b < count; ++b) {
    for (const std::uint32_t target : facts.succ[b]) {
      facts.pred[target].push_back(b);
    }
  }
  Adjacency forward_succ = facts.succ;
  Adjacency forward_pred = facts.pred;
  for (const HandlerEdge& handler : handlers) {
    if (facts.live[handler.from_block] && facts.live[handler.handler_block]) {
      add_unique(forward_succ[handler.from_block], handler.handler_block);
      add_unique(forward_pred[handler.handler_block], handler.from_block);
    }
  }
  compute_idoms(count, 0, forward_succ, forward_pred, facts.idom, facts.rpo);

  facts.is_header.assign(count, false);
  facts.latches.assign(count, {});
  std::vector<std::vector<bool>> natural(count);
  for (std::uint32_t u = 0; u < count; ++u) {
    if (!facts.live[u] || facts.rpo[u] == kNone) {
      continue;
    }
    for (const std::uint32_t v : forward_succ[u]) {
      if (facts.rpo[v] > facts.rpo[u]) {
        continue;
      }
      if (!facts.dominates(v, u)) {
        return refuse(issue, AbcDecompileStatus::IrreducibleFlow, blocks[v].start_offset,
                      "irreducible control flow: a loop is entered at more than one block (back edge " +
                          hex_offset(blocks[u].start_offset) + " to " +
                          hex_offset(blocks[v].start_offset) + ")");
      }
      facts.is_header[v] = true;
      add_unique(facts.latches[v], u);
      if (natural[v].empty()) {
        natural[v].assign(count, false);
      }
      natural[v][v] = true;
      std::vector<std::uint32_t> work;
      if (!natural[v][u]) {
        natural[v][u] = true;
        work.push_back(u);
      }
      while (!work.empty()) {
        const std::uint32_t x = work.back();
        work.pop_back();
        for (const std::uint32_t p : forward_pred[x]) {
          if (!natural[v][p]) {
            natural[v][p] = true;
            work.push_back(p);
          }
        }
      }
    }
  }

  facts.region.assign(count, {});
  for (std::uint32_t h = 0; h < count; ++h) {
    if (!facts.is_header[h]) {
      continue;
    }
    std::uint32_t low = std::numeric_limits<std::uint32_t>::max();
    std::uint32_t high = 0;
    for (std::uint32_t m = 0; m < count; ++m) {
      if (natural[h][m]) {
        low = std::min(low, blocks[m].start_offset);
        high = std::max(high, blocks[m].end_offset);
      }
    }
    for (std::uint32_t b = 0; b < count; ++b) {
      if (!facts.live[b]) {
        continue;
      }
      const bool inside = blocks[b].start_offset >= low && blocks[b].start_offset < high &&
                          facts.dominates(h, b);
      if (natural[h][b] || inside) {
        facts.region[h].push_back(b);
      }
    }
  }

  const std::uint32_t exit_node = count;
  Adjacency reverse_succ(count + 1);
  Adjacency reverse_pred(count + 1);
  for (std::uint32_t b = 0; b < count; ++b) {
    if (!facts.live[b]) {
      continue;
    }
    for (const std::uint32_t p : facts.pred[b]) {
      reverse_succ[b].push_back(p);
    }
    if (facts.succ[b].empty()) {
      reverse_succ[exit_node].push_back(b);
    }
  }
  std::vector<bool> reaches_exit(count + 1, false);
  const auto flood = [&](std::uint32_t start) {
    std::vector<std::uint32_t> work{start};
    reaches_exit[start] = true;
    while (!work.empty()) {
      const std::uint32_t x = work.back();
      work.pop_back();
      for (const std::uint32_t y : reverse_succ[x]) {
        if (!reaches_exit[y]) {
          reaches_exit[y] = true;
          work.push_back(y);
        }
      }
    }
  };
  flood(exit_node);
  for (std::uint32_t b = count; b-- > 0;) {
    if (facts.live[b] && !reaches_exit[b]) {
      reverse_succ[exit_node].push_back(b);
      flood(b);
    }
  }
  for (std::uint32_t from = 0; from <= count; ++from) {
    for (const std::uint32_t to : reverse_succ[from]) {
      reverse_pred[to].push_back(from);
    }
  }
  std::vector<std::uint32_t> post_order;
  compute_idoms(count + 1, exit_node, reverse_succ, reverse_pred, facts.ipdom, post_order);
  return AbcDecompileStatus::Ok;
}

}  // namespace fo4::abc::detail

// --- Merged from decompile_as3.cpp ---
namespace fo4::abc {

std::uint64_t as3_text_hash(const std::string& text) {
  return fnv1a64(text);
}

std::string as3_hash_hex(std::uint64_t hash) {
  char buffer[24];
  std::snprintf(buffer, sizeof(buffer), "%016llx", static_cast<unsigned long long>(hash));
  return buffer;
}

namespace {

std::string pad(std::size_t depth) { return std::string(depth * 2, ' '); }

std::string simple_name(const std::string& full) {
  const std::size_t at = full.rfind("::");
  return at == std::string::npos ? full : full.substr(at + 2);
}

class As3Writer {
public:
  As3Writer(const AbcFile& file, AbcAs3Output& out)
      : file_(file), out_(out), written_(file.instances.size(), false) {}

  void run() {
    for (const AbcScriptInfo& script : file_.scripts) {
      for (const AbcTrait& trait : script.traits) {
        write_trait(0, trait, false);
        text_ += "\n";
      }
      write_function(0, "", "$init", script.init, true, true);
    }
    for (std::uint32_t i = 0; i < file_.instances.size(); ++i) {
      if (!written_[i]) {
        write_class(i, 0);
        text_ += "\n";
      }
    }
    finish();
  }

  void run_class(std::uint32_t index) {
    if (index < file_.instances.size()) {
      write_class(index, 0);
    }
    finish();
  }

  void run_method(std::uint32_t method) {
    if (method < file_.methods.size()) {
      write_owned(detail::find_method_owner(file_, method), method);
    }
    finish();
  }

private:
  const AbcFile& file_;
  AbcAs3Output& out_;
  std::vector<bool> written_;
  std::string text_;

  void finish() {
    out_.text = std::move(text_);
    out_.hash = as3_text_hash(out_.text);
  }

  void write_owned(const detail::MethodOwner& owner, std::uint32_t method) {
    using Kind = detail::MethodOwner::Kind;
    switch (owner.kind) {
      case Kind::None:
        write_function(0, "", "$method" + std::to_string(method), method, true, false);
        return;
      case Kind::Script:
        if (owner.trait != nullptr) {
          write_trait(0, *owner.trait, false);
        } else {
          write_function(0, "", "$init", method, true, false);
        }
        return;
      case Kind::Instance:
        if (owner.trait != nullptr) {
          write_trait(0, *owner.trait, false);
        } else {
          write_function(0, "", simple_name(file_.class_name(owner.index)), method, false, false);
        }
        return;
      case Kind::Class:
        if (owner.trait != nullptr) {
          write_trait(0, *owner.trait, true);
        } else {
          write_function(0, "static ", "$cinit", method, true, false);
        }
        return;
    }
  }

  std::string type_text(std::uint32_t index) const {
    return index == 0 ? std::string{"*"} : file_.multiname_at(index);
  }

  std::string value_text(AbcValueKind kind, std::uint32_t index) const {
    if (kind == AbcValueKind::Utf8) {
      return detail::quote_string(file_.string_at(index));
    }
    if (kind == AbcValueKind::Double && index < file_.pool.doubles.size()) {
      return detail::format_double(file_.pool.doubles[index]);
    }
    return file_.optional_value_at(AbcOptionalValue{kind, index});
  }

  std::string signature(std::uint32_t method, bool with_return) const {
    if (method >= file_.methods.size()) {
      return with_return ? "():*" : "()";
    }
    const AbcMethodInfo& info = file_.methods[method];
    const std::size_t optional = info.has_optional() ? info.options.size() : 0;
    const std::size_t first_optional =
        optional <= info.param_count ? info.param_count - optional : info.param_count;
    std::string out = "(";
    for (std::uint32_t i = 0; i < info.param_count; ++i) {
      if (i != 0) {
        out += ", ";
      }
      std::string name;
      if (info.has_param_names() && i < info.param_names.size()) {
        name = file_.string_at(info.param_names[i]);
      }
      out += name.empty() ? "arg" + std::to_string(i + 1) : name;
      out += ":" + type_text(i < info.param_types.size() ? info.param_types[i] : 0);
      if (i >= first_optional && i - first_optional < optional) {
        const AbcOptionalValue& value = info.options[i - first_optional];
        out += " = " + value_text(value.kind, value.index);
      }
    }
    if (info.needs_rest()) {
      out += info.param_count == 0 ? "...rest" : ", ...rest";
    }
    out += ")";
    return with_return ? out + ":" + type_text(info.return_type) : out;
  }

  void append_indented(const std::string& block, std::size_t depth) {
    std::size_t start = 0;
    while (start < block.size()) {
      std::size_t end = block.find('\n', start);
      if (end == std::string::npos) {
        end = block.size();
      }
      text_ += pad(depth) + block.substr(start, end - start) + "\n";
      start = end + 1;
    }
  }

  void write_function(std::size_t depth, const std::string& modifiers, const std::string& head,
                      std::uint32_t method, bool with_return, bool skip_empty) {
    const bool native = method < file_.methods.size() && file_.methods[method].is_native();
    const std::string line = pad(depth) + modifiers + (native ? "native " : "") + "function " + head +
                             signature(method, with_return);
    const AbcMethodBody* body = file_.body_for(method);
    if (body == nullptr) {
      if (!skip_empty) {
        text_ += line + ";\n";
      }
      return;
    }
    ++out_.functions;
    AbcFunction function;
    AbcDecompileIssue issue;
    const std::uint32_t index = static_cast<std::uint32_t>(body - file_.bodies.data());
    if (decompile_body(file_, index, function, issue) == AbcDecompileStatus::Ok) {
      const std::string inner = dump_function(function);
      if (inner.empty() && skip_empty) {
        return;
      }
      text_ += line + " {\n";
      append_indented(inner, depth + 1);
      text_ += pad(depth) + "}\n";
      return;
    }
    std::string marker = std::string("/* refused: ") + decompile_status_name(issue.status);
    if (issue.offset != kNoFlowIndex) {
      marker += " at offset " + std::to_string(issue.offset);
    }
    marker += ": " + issue.message + " */";
    out_.refused.push_back(issue);
    text_ += line + " {\n" + pad(depth + 1) + marker + "\n" + pad(depth) + "}\n";
  }

  void write_trait(std::size_t depth, const AbcTrait& trait, bool is_static) {
    const std::string name = file_.multiname_at(trait.name);
    std::string modifiers;
    if (trait.is_final()) {
      modifiers += "final ";
    }
    if (trait.is_override()) {
      modifiers += "override ";
    }
    if (is_static) {
      modifiers += "static ";
    }
    switch (trait.kind) {
      case AbcTraitKind::Slot:
      case AbcTraitKind::Const: {
        text_ += pad(depth) + modifiers + (trait.kind == AbcTraitKind::Const ? "const " : "var ") + name +
                 ":" + type_text(trait.type_name);
        if (trait.value_index != 0) {
          text_ += " = " + value_text(trait.value_kind, trait.value_index);
        }
        text_ += ";\n";
        return;
      }
      case AbcTraitKind::Method:
        write_function(depth, modifiers, name, trait.method_index, true, false);
        return;
      case AbcTraitKind::Getter:
        write_function(depth, modifiers, "get " + name, trait.method_index, true, false);
        return;
      case AbcTraitKind::Setter:
        write_function(depth, modifiers, "set " + name, trait.method_index, true, false);
        return;
      case AbcTraitKind::Function:
        write_function(depth, modifiers, name, trait.class_index, true, false);
        return;
      case AbcTraitKind::Class:
        if (trait.class_index < file_.instances.size() && !written_[trait.class_index]) {
          write_class(trait.class_index, depth);
        } else {
          text_ += pad(depth) + "/* class " + name + " -> " + file_.class_name(trait.class_index) + " */\n";
        }
        return;
    }
  }

  void write_class(std::uint32_t index, std::size_t depth) {
    written_[index] = true;
    const AbcInstanceInfo& instance = file_.instances[index];
    const std::string name = file_.multiname_at(instance.name);
    std::string head = pad(depth);
    std::string relation = " implements ";
    if (instance.is_interface()) {
      head += "interface ";
      relation = " extends ";
    } else {
      head += instance.is_final() ? "final " : "";
      head += instance.is_sealed() ? "" : "dynamic ";
      head += "class ";
    }
    head += name;
    if (!instance.is_interface() && instance.super_index != 0) {
      head += " extends " + type_text(instance.super_index);
    }
    for (std::size_t i = 0; i < instance.interfaces.size(); ++i) {
      head += (i == 0 ? relation : ", ") + type_text(instance.interfaces[i]);
    }
    text_ += head + " {\n";
    if (!instance.is_interface()) {
      write_function(depth + 1, "", simple_name(name), instance.iinit, false, false);
    }
    for (const AbcTrait& trait : instance.traits) {
      write_trait(depth + 1, trait, false);
    }
    if (index < file_.classes.size()) {
      for (const AbcTrait& trait : file_.classes[index].traits) {
        write_trait(depth + 1, trait, true);
      }
      write_function(depth + 1, "static ", "$cinit", file_.classes[index].cinit, true, true);
    }
    text_ += pad(depth) + "}\n";
  }
};

}  // namespace

AbcAs3Output write_as3(const AbcFile& file) {
  AbcAs3Output out;
  As3Writer writer(file, out);
  writer.run();
  return out;
}

AbcAs3Output write_as3_class(const AbcFile& file, std::uint32_t class_index) {
  AbcAs3Output out;
  As3Writer writer(file, out);
  writer.run_class(class_index);
  return out;
}

AbcAs3Output write_as3_method(const AbcFile& file, std::uint32_t method_index) {
  AbcAs3Output out;
  As3Writer writer(file, out);
  writer.run_method(method_index);
  return out;
}

namespace detail {

MethodOwner find_method_owner(const AbcFile& file, std::uint32_t method) {
  const auto names = [method](const AbcTrait& trait) {
    switch (trait.kind) {
      case AbcTraitKind::Method:
      case AbcTraitKind::Getter:
      case AbcTraitKind::Setter:
        return trait.method_index == method;
      case AbcTraitKind::Function:
        return trait.class_index == method;
      default:
        return false;
    }
  };
  const auto scan = [&](MethodOwner::Kind kind, std::uint32_t index, std::uint32_t init,
                        const std::vector<AbcTrait>& traits, MethodOwner& found) {
    if (init == method) {
      found = MethodOwner{kind, index, nullptr};
      return true;
    }
    for (const AbcTrait& trait : traits) {
      if (names(trait)) {
        found = MethodOwner{kind, index, &trait};
        return true;
      }
    }
    return false;
  };
  MethodOwner found;
  for (std::uint32_t i = 0; i < file.scripts.size(); ++i) {
    if (scan(MethodOwner::Kind::Script, i, file.scripts[i].init, file.scripts[i].traits, found)) {
      return found;
    }
  }
  for (std::uint32_t i = 0; i < file.instances.size(); ++i) {
    if (scan(MethodOwner::Kind::Instance, i, file.instances[i].iinit, file.instances[i].traits, found)) {
      return found;
    }
  }
  for (std::uint32_t i = 0; i < file.classes.size(); ++i) {
    if (scan(MethodOwner::Kind::Class, i, file.classes[i].cinit, file.classes[i].traits, found)) {
      return found;
    }
  }
  return MethodOwner{};
}

}  // namespace detail

}  // namespace fo4::abc
