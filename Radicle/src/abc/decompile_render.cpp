#include "decompile_eval.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>
#include <algorithm>

// --- Merged from decompile_render.cpp ---
namespace fo4::abc {

const char* expr_kind_name(AbcExprKind kind) noexcept {
  switch (kind) {
    case AbcExprKind::Literal:
      return "literal";
    case AbcExprKind::Local:
      return "local";
    case AbcExprKind::This:
      return "this";
    case AbcExprKind::Super:
      return "super";
    case AbcExprKind::Name:
      return "name";
    case AbcExprKind::Member:
      return "member";
    case AbcExprKind::Index:
      return "index";
    case AbcExprKind::Descendants:
      return "descendants";
    case AbcExprKind::Call:
      return "call";
    case AbcExprKind::Construct:
      return "construct";
    case AbcExprKind::ApplyType:
      return "applytype";
    case AbcExprKind::Unary:
      return "unary";
    case AbcExprKind::Postfix:
      return "postfix";
    case AbcExprKind::Binary:
      return "binary";
    case AbcExprKind::Conditional:
      return "conditional";
    case AbcExprKind::Cast:
      return "cast";
    case AbcExprKind::ArrayLiteral:
      return "array";
    case AbcExprKind::ObjectLiteral:
      return "object";
    case AbcExprKind::Assign:
      return "assign";
    case AbcExprKind::ScopeRef:
      return "scoperef";
    case AbcExprKind::GlobalScope:
      return "globalscope";
    case AbcExprKind::Activation:
      return "activation";
    case AbcExprKind::CatchScope:
      return "catchscope";
  }
  return "unknown";
}

std::string dump_function(const AbcFunction& function) {
  std::string out;
  for (const std::string& name : function.locals) {
    out += "var " + name + ";\n";
  }
  detail::render_statements(out, function.statements, 0);
  return out;
}

}  // namespace fo4::abc

namespace fo4::abc::detail {

int binary_precedence(const std::string& op) {
  if (op == "*" || op == "/" || op == "%") {
    return 13;
  }
  if (op == "+" || op == "-") {
    return 12;
  }
  if (op == "<<" || op == ">>" || op == ">>>") {
    return 11;
  }
  if (op == "<" || op == "<=" || op == ">" || op == ">=" || op == "instanceof" || op == "in" ||
      op == "is" || op == "as") {
    return 10;
  }
  if (op == "==" || op == "!=" || op == "===" || op == "!==") {
    return 9;
  }
  if (op == "&") {
    return 8;
  }
  if (op == "^") {
    return 7;
  }
  if (op == "|") {
    return 6;
  }
  if (op == "&&") {
    return 5;
  }
  return 4;
}

int precedence(const AbcExpr& expr) {
  switch (expr.kind) {
    case AbcExprKind::Literal:
      return !expr.text.empty() && expr.text[0] == '-' ? kUnaryPrec : kPrimaryPrec;
    case AbcExprKind::Unary:
      return kUnaryPrec;
    case AbcExprKind::Postfix:
      return kPostfixPrec;
    case AbcExprKind::Binary:
      return binary_precedence(expr.text);
    case AbcExprKind::Conditional:
      return kConditionalPrec;
    case AbcExprKind::Assign:
      return kAssignPrec;
    case AbcExprKind::Member:
    case AbcExprKind::Index:
    case AbcExprKind::Descendants:
    case AbcExprKind::Call:
    case AbcExprKind::Construct:
    case AbcExprKind::ApplyType:
    case AbcExprKind::Cast:
      return kMemberPrec;
    default:
      return kPrimaryPrec;
  }
}

namespace {

std::string wrap(const AbcExpr& expr, int minimum) {
  std::string text = render_expr(expr);
  if (precedence(expr) < minimum) {
    return "(" + text + ")";
  }
  return text;
}

std::string join_args(const std::vector<AbcExpr>& args, std::size_t from) {
  std::string out;
  for (std::size_t i = from; i < args.size(); ++i) {
    if (i != from) {
      out += ", ";
    }
    out += wrap(args[i], kAssignPrec);
  }
  return out;
}

bool plain_callee(const AbcExpr& expr) {
  switch (expr.kind) {
    case AbcExprKind::Name:
      return true;
    case AbcExprKind::Member:
      return !expr.args.empty() && plain_callee(expr.args[0]);
    case AbcExprKind::ApplyType:
      return !expr.args.empty() && plain_callee(expr.args[0]);
    default:
      return false;
  }
}

bool is_identifier(const std::string& text) {
  if (text.empty() || (text[0] >= '0' && text[0] <= '9')) {
    return false;
  }
  for (const char c : text) {
    const bool word = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                      c == '_' || c == '$';
    if (!word) {
      return false;
    }
  }
  return true;
}

std::string object_key(const AbcExpr& key) {
  if (key.text.size() >= 2 && key.text.front() == '"') {
    const std::string inner = key.text.substr(1, key.text.size() - 2);
    if (is_identifier(inner)) {
      return inner;
    }
  }
  return key.text;
}

void indent(std::string& out, std::size_t depth) { out.append(depth * 2, ' '); }

void render_if(std::string& out, const AbcStmt& stmt, std::size_t depth) {
  const AbcStmt* current = &stmt;
  indent(out, depth);
  out += "if (" + render_expr(current->expr) + ") {\n";
  render_statements(out, current->body, depth + 1);
  while (!current->other.empty()) {
    indent(out, depth);
    if (current->other.size() == 1 && current->other[0].kind == AbcStmtKind::If) {
      current = &current->other[0];
      out += "} else if (" + render_expr(current->expr) + ") {\n";
      render_statements(out, current->body, depth + 1);
    } else {
      out += "} else {\n";
      render_statements(out, current->other, depth + 1);
      break;
    }
  }
  indent(out, depth);
  out += "}\n";
}

void render_stmt(std::string& out, const AbcStmt& stmt, std::size_t depth) {
  switch (stmt.kind) {
    case AbcStmtKind::Expr:
      indent(out, depth);
      out += render_expr(stmt.expr) + ";\n";
      return;
    case AbcStmtKind::Return:
      indent(out, depth);
      out += stmt.has_expr ? "return " + render_expr(stmt.expr) + ";\n" : "return;\n";
      return;
    case AbcStmtKind::Throw:
      indent(out, depth);
      out += "throw " + render_expr(stmt.expr) + ";\n";
      return;
    case AbcStmtKind::Break:
      indent(out, depth);
      out += "break;\n";
      return;
    case AbcStmtKind::Continue:
      indent(out, depth);
      out += "continue;\n";
      return;
    case AbcStmtKind::If:
      render_if(out, stmt, depth);
      return;
    case AbcStmtKind::While:
    case AbcStmtKind::With:
      indent(out, depth);
      out += std::string(stmt.kind == AbcStmtKind::While ? "while" : "with") + " (" +
             render_expr(stmt.expr) + ") {\n";
      render_statements(out, stmt.body, depth + 1);
      indent(out, depth);
      out += "}\n";
      return;
    case AbcStmtKind::Loop:
      indent(out, depth);
      out += "while (true) {\n";
      render_statements(out, stmt.body, depth + 1);
      indent(out, depth);
      out += "}\n";
      return;
    case AbcStmtKind::DoWhile:
      indent(out, depth);
      out += "do {\n";
      render_statements(out, stmt.body, depth + 1);
      indent(out, depth);
      out += "} while (" + render_expr(stmt.expr) + ");\n";
      return;
    case AbcStmtKind::Switch:
      indent(out, depth);
      out += "switch (" + render_expr(stmt.expr) + ") {\n";
      for (const AbcStmtCase& one : stmt.cases) {
        for (const std::uint32_t value : one.values) {
          indent(out, depth + 1);
          out += "case " + std::to_string(value) + ":\n";
        }
        if (one.is_default) {
          indent(out, depth + 1);
          out += "default:\n";
        }
        render_statements(out, one.body, depth + 2);
      }
      indent(out, depth);
      out += "}\n";
      return;
    case AbcStmtKind::Try:
      indent(out, depth);
      out += "try {\n";
      render_statements(out, stmt.body, depth + 1);
      for (const AbcStmtCatch& one : stmt.catches) {
        indent(out, depth);
        out += "} catch (" + one.variable + ":" + one.type + ") {\n";
        render_statements(out, one.body, depth + 1);
      }
      indent(out, depth);
      out += "}\n";
      return;
  }
}

}  // namespace

std::string quote_string(const std::string& text) {
  std::string out = "\"";
  for (const char c : text) {
    const unsigned char byte = static_cast<unsigned char>(c);
    switch (c) {
      case '\\':
        out += "\\\\";
        break;
      case '"':
        out += "\\\"";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (byte < 0x20 || byte == 0x7F) {
          char buffer[8];
          std::snprintf(buffer, sizeof(buffer), "\\x%02X", static_cast<unsigned>(byte));
          out += buffer;
        } else {
          out += c;
        }
        break;
    }
  }
  out += '"';
  return out;
}

std::string format_double(double value) {
  if (std::isnan(value)) {
    return "NaN";
  }
  if (std::isinf(value)) {
    return value < 0 ? "-Infinity" : "Infinity";
  }
  char buffer[40];
  if (value == 0) {
    return "0";
  }
  if (std::fabs(value) < 1e15 && std::floor(value) == value) {
    std::snprintf(buffer, sizeof(buffer), "%.0f", value);
    return buffer;
  }
  for (int precision = 1; precision <= 17; ++precision) {
    std::snprintf(buffer, sizeof(buffer), "%.*g", precision, value);
    if (std::strtod(buffer, nullptr) == value) {
      break;
    }
  }
  return buffer;
}

std::string render_expr(const AbcExpr& expr) {
  const std::vector<AbcExpr>& args = expr.args;
  switch (expr.kind) {
    case AbcExprKind::Literal:
    case AbcExprKind::Local:
      return expr.text;
    case AbcExprKind::This:
      return "this";
    case AbcExprKind::Super:
      return "super";
    case AbcExprKind::Name:
      return expr.attribute ? "@" + expr.text : expr.text;
    case AbcExprKind::Member: {
      std::string out = wrap(args[0], kMemberPrec) + (expr.attribute ? ".@" : ".");
      if (args.size() > 1) {
        out += wrap(args[1], kPrimaryPrec) + "::";
      }
      return out + expr.text;
    }
    case AbcExprKind::Index: {
      std::string out = wrap(args[0], kMemberPrec);
      if (args.size() > 2) {
        out += expr.attribute ? ".@" : ".";
        return out + wrap(args[1], kPrimaryPrec) + "::[" + render_expr(args[2]) + "]";
      }
      return out + (expr.attribute ? ".@[" : "[") + render_expr(args[1]) + "]";
    }
    case AbcExprKind::Descendants:
      return wrap(args[0], kMemberPrec) + (expr.attribute ? "..@" : "..") + expr.text;
    case AbcExprKind::Call:
      return wrap(args[0], kMemberPrec) + "(" + join_args(args, 1) + ")";
    case AbcExprKind::Construct: {
      const std::string callee = plain_callee(args[0]) ? render_expr(args[0]) : "(" + render_expr(args[0]) + ")";
      return "new " + callee + "(" + join_args(args, 1) + ")";
    }
    case AbcExprKind::ApplyType: {
      std::string out = wrap(args[0], kMemberPrec) + ".<";
      for (std::size_t i = 1; i < args.size(); ++i) {
        if (i != 1) {
          out += ", ";
        }
        out += render_expr(args[i]);
      }
      return out + ">";
    }
    case AbcExprKind::Unary: {
      std::string operand = wrap(args[0], kUnaryPrec);
      if (!operand.empty() && !expr.text.empty() && operand[0] == expr.text.back() &&
          (operand[0] == '-' || operand[0] == '+')) {
        operand = "(" + operand + ")";
      }
      return expr.text + operand;
    }
    case AbcExprKind::Postfix:
      return wrap(args[0], kMemberPrec) + expr.text;
    case AbcExprKind::Binary: {
      const int level = binary_precedence(expr.text);
      return wrap(args[0], level) + " " + expr.text + " " + wrap(args[1], level + 1);
    }
    case AbcExprKind::Conditional:
      return wrap(args[0], 4) + " ? " + wrap(args[1], kAssignPrec) + " : " + wrap(args[2], kConditionalPrec);
    case AbcExprKind::Cast:
      return expr.text + "(" + render_expr(args[0]) + ")";
    case AbcExprKind::ArrayLiteral:
      return "[" + join_args(args, 0) + "]";
    case AbcExprKind::ObjectLiteral: {
      std::string out = "{";
      for (std::size_t i = 0; i + 1 < args.size(); i += 2) {
        if (i != 0) {
          out += ", ";
        }
        out += object_key(args[i]) + ": " + wrap(args[i + 1], kAssignPrec);
      }
      return out + "}";
    }
    case AbcExprKind::Assign:
      return render_expr(args[0]) + " = " + wrap(args[1], kAssignPrec);
    case AbcExprKind::ScopeRef:
    case AbcExprKind::GlobalScope:
    case AbcExprKind::Activation:
    case AbcExprKind::CatchScope:
      return std::string("<") + expr_kind_name(expr.kind) + ">";
  }
  return std::string{};
}

void render_statements(std::string& out, const std::vector<AbcStmt>& list, std::size_t depth) {
  for (const AbcStmt& stmt : list) {
    render_stmt(out, stmt, depth);
  }
}

}  // namespace fo4::abc::detail

// --- Merged from decompile_regions.cpp ---
namespace fo4::abc::detail {

namespace {

bool contains(const std::vector<std::uint32_t>& list, std::uint32_t value) {
  return std::find(list.begin(), list.end(), value) != list.end();
}

bool is_single(const std::vector<AbcNode>& arm, AbcNodeKind kind) {
  return arm.size() == 1 && arm[0].kind == kind;
}

}  // namespace

bool contains_continue(const std::vector<AbcNode>& nodes) {
  for (const AbcNode& node : nodes) {
    switch (node.kind) {
      case AbcNodeKind::Continue:
        return true;
      case AbcNodeKind::If:
        if (contains_continue(node.body) || contains_continue(node.other)) {
          return true;
        }
        break;
      case AbcNodeKind::Switch:
        for (const AbcSwitchCase& one : node.cases) {
          if (contains_continue(one.body)) {
            return true;
          }
        }
        break;
      case AbcNodeKind::Try:
        if (contains_continue(node.body)) {
          return true;
        }
        for (const AbcCatch& one : node.catches) {
          if (contains_continue(one.body)) {
            return true;
          }
        }
        break;
      default:
        break;
    }
  }
  return false;
}

void trim_tail_continue(std::vector<AbcNode>& nodes) {
  if (nodes.empty()) {
    return;
  }
  AbcNode& last = nodes.back();
  if (last.kind == AbcNodeKind::Continue) {
    nodes.pop_back();
  } else if (last.kind == AbcNodeKind::If) {
    trim_tail_continue(last.body);
    trim_tail_continue(last.other);
  }
}

void Structurer::shape_loop(AbcNode& loop, std::uint32_t header) {
  std::vector<AbcNode>& body = loop.body;
  if (!body.empty() && body.front().kind == AbcNodeKind::If && body.front().block == header &&
      body.front().body.empty() && is_single(body.front().other, AbcNodeKind::Break)) {
    loop.loop_form = AbcLoopForm::While;
    loop.cond = std::move(body.front().cond);
    loop.block = header;
    loop.skip = body.front().skip;
    body.erase(body.begin());
    trim_tail_continue(body);
    return;
  }
  if (!body.empty() && body.back().kind == AbcNodeKind::If &&
      is_single(body.back().body, AbcNodeKind::Continue) &&
      is_single(body.back().other, AbcNodeKind::Break)) {
    AbcNode tail = std::move(body.back());
    body.pop_back();
    if (!contains_continue(body)) {
      loop.loop_form = AbcLoopForm::DoWhile;
      loop.cond = std::move(tail.cond);
      loop.block = tail.block;
      loop.skip = tail.skip;
      return;
    }
    body.push_back(std::move(tail));
  }
  loop.loop_form = AbcLoopForm::Infinite;
  trim_tail_continue(body);
}

bool Structurer::structure_loop(std::uint32_t h, std::vector<AbcNode>& out, std::uint32_t& next) {
  loop_started_[h] = true;
  std::vector<std::uint32_t> exits;
  for (const std::uint32_t member : f_.region[h]) {
    for (const std::uint32_t target : f_.succ[member]) {
      if (f_.in_region(h, target)) {
        continue;
      }
      const std::uint32_t resolved = resolve(target, false);
      if (!contains(exits, resolved)) {
        exits.push_back(resolved);
      }
    }
  }
  if (exits.size() > 1) {
    return fail(AbcDecompileStatus::UnstructuredFlow, h,
                "the loop at " + hex_offset(blk(h).start_offset) +
                    " has several exits, which would need a labeled break");
  }
  const std::uint32_t exit_block = exits.empty() ? kNone : exits[0];
  AbcNode node;
  node.kind = AbcNodeKind::Loop;
  node.block = h;
  Frame frame;
  frame.is_loop = true;
  frame.header = h;
  frame.exit = exit_block;
  frames_.push_back(frame);
  const bool ok = region(h, kNone, node.body);
  frames_.pop_back();
  if (!ok) {
    return false;
  }
  shape_loop(node, h);
  out.push_back(std::move(node));
  next = exit_block;
  return true;
}

bool Structurer::structure_switch(std::uint32_t b, std::vector<AbcNode>& out, std::uint32_t& next) {
  const AbcDecodedOperand* operand = nullptr;
  for (const AbcDecodedOperand& one : last_of(b).operands) {
    if (one.role == AbcOperandRole::Switch) {
      operand = &one;
    }
  }
  if (operand == nullptr) {
    return fail(AbcDecompileStatus::UnsupportedSwitch, b, "a switch block has no switch operand");
  }
  const std::uint32_t default_raw = s_.graph.block_index_at(static_cast<std::uint32_t>(operand->target));
  std::vector<std::uint32_t> case_raw;
  for (const std::int32_t target : operand->case_targets) {
    case_raw.push_back(s_.graph.block_index_at(static_cast<std::uint32_t>(target)));
  }
  if (default_raw == kNone || contains(case_raw, kNone)) {
    return fail(AbcDecompileStatus::UnsupportedSwitch, b, "a switch target is not a block start");
  }
  AbcNode node;
  node.kind = AbcNodeKind::Switch;
  node.block = b;
  node.skip = take_skip(b);
  mark(b);
  const std::uint32_t join = valid_join(b);
  const std::uint32_t default_target = resolve(default_raw, true);
  std::vector<std::uint32_t> case_target;
  for (const std::uint32_t raw : case_raw) {
    case_target.push_back(resolve(raw, true));
  }
  std::vector<std::uint32_t> distinct;
  const auto note_target = [&](std::uint32_t target) {
    if (target != join && !contains(distinct, target)) {
      distinct.push_back(target);
    }
  };
  note_target(default_target);
  for (const std::uint32_t target : case_target) {
    note_target(target);
  }
  std::sort(distinct.begin(), distinct.end());
  Frame frame;
  frame.exit = join;
  frames_.push_back(frame);
  for (std::size_t i = 0; i < distinct.size(); ++i) {
    AbcSwitchCase one;
    for (std::size_t k = 0; k < case_target.size(); ++k) {
      if (case_target[k] == distinct[i]) {
        one.values.push_back(static_cast<std::uint32_t>(k));
      }
    }
    one.is_default = default_target == distinct[i];
    const std::uint32_t case_stop = i + 1 < distinct.size() ? distinct[i + 1] : join;
    if (!region(distinct[i], case_stop, one.body)) {
      frames_.pop_back();
      return false;
    }
    node.cases.push_back(std::move(one));
  }
  frames_.pop_back();
  if (join != kNone) {
    AbcSwitchCase tail;
    for (std::size_t k = 0; k < case_target.size(); ++k) {
      if (case_target[k] == join) {
        tail.values.push_back(static_cast<std::uint32_t>(k));
      }
    }
    if (!tail.values.empty()) {
      node.cases.push_back(std::move(tail));
    }
  }
  out.push_back(std::move(node));
  next = join;
  return true;
}

std::uint32_t catch_prologue_length(const AbcStructure& structure, std::uint32_t block,
                                    std::uint32_t exception) {
  const AbcBasicBlock& info = structure.graph.blocks[block];
  const std::uint32_t count = info.instruction_count;
  const auto at = [&](std::uint32_t i) -> const AbcInstruction& {
    return structure.instructions[info.first_instruction + i];
  };
  std::uint32_t i = 0;
  std::uint32_t pairs = 0;
  while (i + 1 < count && is_get_local(at(i).opcode) && at(i + 1).opcode == 0x30) {
    i += 2;
    ++pairs;
  }
  if (pairs == 0 || i + 7 > count) {
    return 0;
  }
  std::uint32_t index = 0;
  if (at(i).opcode != 0x5A || !u30_operand(at(i), 0, AbcOperandRole::Count, index) || index != exception) {
    return 0;
  }
  const bool shape = at(i + 1).opcode == 0x2A && is_set_local(at(i + 2).opcode) &&
                     at(i + 3).opcode == 0x2A && at(i + 4).opcode == 0x30 &&
                     at(i + 5).opcode == 0x2B && at(i + 6).opcode == 0x6D;
  return shape ? i + 7 : 0;
}

bool Structurer::catch_prologue(std::uint32_t b, std::uint32_t exception) const {
  return catch_prologue_length(s_, b, exception) != 0;
}

bool Structurer::structure_try(TryGroup& group, std::vector<AbcNode>& out, std::uint32_t& next) {
  group.started = true;
  std::vector<std::uint32_t> handler_blocks;
  for (const std::uint32_t index : group.exceptions) {
    const AbcExceptionRegion& handler = s_.exceptions[index];
    if (handler.variable_name == 0) {
      return fail(AbcDecompileStatus::UnsupportedTry, group.from_block,
                  "try at " + hex_offset(group.from) +
                      " has a finally or catch-all handler, whose layout is not recognised");
    }
    const std::uint32_t handler_block = s_.graph.block_index_at(handler.target);
    if (handler_block == kNone || !f_.live[handler_block] || emitted_[handler_block] ||
        contains(handler_blocks, handler_block)) {
      return fail(AbcDecompileStatus::UnsupportedTry, group.from_block,
                  "a handler of the try at " + hex_offset(group.from) + " is not a fresh block");
    }
    if (!catch_prologue(handler_block, index)) {
      return fail(AbcDecompileStatus::UnsupportedTry, handler_block,
                  "the handler at " + hex_offset(handler.target) + " does not start with the catch prologue");
    }
    handler_blocks.push_back(handler_block);
  }
  const std::uint32_t join = valid_join(group.from_block);
  const std::uint32_t arm_stop = join != kNone ? join : stops_.back();
  AbcNode node;
  node.kind = AbcNodeKind::Try;
  node.block = group.from_block;
  const std::size_t log_start = emit_log_.size();
  if (!region(group.from_block, arm_stop, node.body)) {
    return false;
  }
  for (std::size_t i = log_start; i < emit_log_.size(); ++i) {
    const std::uint32_t offset = blk(emit_log_[i]).start_offset;
    if (offset < group.from || offset >= group.to) {
      return fail(AbcDecompileStatus::UnsupportedTry, emit_log_[i],
                  "the try body at " + hex_offset(group.from) + " runs outside its protected range");
    }
  }
  for (std::uint32_t b = 0; b < f_.count; ++b) {
    const std::uint32_t offset = blk(b).start_offset;
    if (f_.live[b] && !emitted_[b] && offset >= group.from && offset < group.to) {
      return fail(AbcDecompileStatus::UnsupportedTry, b,
                  "the protected range at " + hex_offset(group.from) + " holds a block the body never reaches");
    }
  }
  for (std::size_t i = 0; i < group.exceptions.size(); ++i) {
    AbcCatch one;
    one.exception = group.exceptions[i];
    one.handler_block = handler_blocks[i];
    if (!region(handler_blocks[i], arm_stop, one.body)) {
      return false;
    }
    node.catches.push_back(std::move(one));
  }
  out.push_back(std::move(node));
  next = join;
  return true;
}

}  // namespace fo4::abc::detail
