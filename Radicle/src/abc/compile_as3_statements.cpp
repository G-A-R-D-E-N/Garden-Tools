#include "compile_as3_compiler.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fo4::abc::as3 {

namespace {

std::vector<Range> segments(std::size_t begin, std::size_t end, std::vector<Range> holes) {
  std::sort(holes.begin(), holes.end());
  std::vector<Range> out;
  std::size_t at = begin;
  for (const auto& [from, to] : holes) {
    if (to <= at || from >= end) continue;
    if (from > at) out.emplace_back(at, from);
    at = std::max(at, to);
  }
  if (at < end) out.emplace_back(at, end);
  return out;
}

}  // namespace

[[noreturn]] void Compiler::fail(std::size_t line, std::size_t column, const std::string& message) {
  throw Failure{line, column, message};
}

void Compiler::u30(std::uint32_t value) {
  do {
    std::uint8_t byte = value & 0x7F;
    value >>= 7;
    if (value != 0) byte |= 0x80;
    code_.push_back(byte);
  } while (value != 0);
}

void Compiler::emit(std::uint8_t opcode, std::uint32_t first) {
  emit(opcode);
  u30(first);
}

void Compiler::emit(std::uint8_t opcode, std::uint32_t first, std::uint32_t second) {
  emit(opcode, first);
  u30(second);
}

void Compiler::get_local(std::uint32_t reg) {
  if (reg < 4) {
    emit(static_cast<std::uint8_t>(op::kGetLocal0 + reg));
  } else {
    emit(op::kGetLocal, reg);
  }
}

void Compiler::set_local(std::uint32_t reg) {
  if (reg < 4) {
    emit(static_cast<std::uint8_t>(op::kSetLocal0 + reg));
  } else {
    emit(op::kSetLocal, reg);
  }
}

int Compiler::new_label() {
  labels_.push_back(0);
  return static_cast<int>(labels_.size() - 1);
}

void Compiler::branch(std::uint8_t opcode, int label) {
  emit(opcode);
  fixups_.emplace_back(code_.size(), label);
  code_.insert(code_.end(), 3, 0);
}

void Compiler::patch() {
  for (const auto& [at, label] : fixups_) {
    const auto offset = static_cast<std::int64_t>(labels_[label]) - static_cast<std::int64_t>(at + 3);
    if (offset < -(1 << 23) || offset >= (1 << 23)) fail(1, 1, "the method is too large for one branch");
    const auto bits = static_cast<std::uint32_t>(offset);
    code_[at] = static_cast<std::uint8_t>(bits);
    code_[at + 1] = static_cast<std::uint8_t>(bits >> 8);
    code_[at + 2] = static_cast<std::uint8_t>(bits >> 16);
  }
}

void Compiler::loop_body(const Stmt& body, int brk, int cont, const std::string& label) {
  loops_.push_back({brk, cont, label, false, with_.size()});
  statement(body);
  loops_.pop_back();
}

void Compiler::statement(const Stmt& stmt) {
  const bool repeats = stmt.kind == StmtKind::While || stmt.kind == StmtKind::DoWhile ||
                       stmt.kind == StmtKind::For || stmt.kind == StmtKind::ForIn || stmt.kind == StmtKind::Switch;
  if (stmt.label.empty() || repeats) {
    plain_statement(stmt);
    return;
  }
  const int done = new_label();
  loops_.push_back({done, -1, stmt.label, true, with_.size()});
  plain_statement(stmt);
  loops_.pop_back();
  place(done);
}

bool Compiler::finishing() const {
  return std::any_of(guards_.begin(), guards_.end(), [](const Guard& guard) { return guard.stmt->has_finally; });
}

void Compiler::run_finally(std::size_t index) {
  const Stmt& stmt = *guards_[index].stmt;
  const std::size_t depth = guards_[index].loop_depth;
  const std::vector<Guard> inner(guards_.begin() + index, guards_.end());
  const std::vector<Loop> loops(loops_.begin() + depth, loops_.end());
  guards_.resize(index);
  loops_.resize(depth);
  statement(stmt.body[1]);
  guards_.insert(guards_.end(), inner.begin(), inner.end());
  loops_.insert(loops_.end(), loops.begin(), loops.end());
}

void Compiler::run_finallies(std::size_t depth) {
  for (std::size_t i = guards_.size(); i-- > 0;) {
    if (guards_[i].loop_depth < depth) break;
    if (!guards_[i].stmt->has_finally) continue;
    const std::size_t from = code_.size();
    unwind(guards_[i].scopes);
    run_finally(i);
    for (std::size_t k = i; k < guards_.size(); ++k) guards_[k].holes.emplace_back(from, code_.size());
  }
}

void Compiler::leave(const Stmt& stmt) {
  const bool again = stmt.kind == StmtKind::Continue;
  for (std::size_t i = loops_.size(); i-- > 0;) {
    const Loop& loop = loops_[i];
    if (again && loop.cont < 0) continue;
    if (stmt.target.empty() ? loop.plain : loop.label != stmt.target) continue;
    const int destination = again ? loop.cont : loop.brk;
    const std::size_t scopes = loop.scopes;
    const std::vector<std::uint32_t> open = with_;
    run_finallies(i + 1);
    unwind(scopes);
    branch(op::kJump, destination);
    with_ = open;
    return;
  }
  fail(stmt, again ? "continue has no loop to go to" : "break has no loop, switch or label to leave");
}

std::uint32_t Compiler::catch_type(const as3::CatchClause& clause) {
  if (clause.type.name == "*" && !clause.type.qualified) return 0;
  const Type type = type_from_ref(clause.type, clause.line, clause.column);
  return type.slot == Slot::Named ? type.multiname : qualified_name("", clause.type.name);
}

void Compiler::add_handlers(const std::vector<Range>& ranges, std::size_t target, std::uint32_t type) {
  for (const auto& [from, to] : ranges) {
    exceptions_.push_back(AbcException{static_cast<std::uint32_t>(from), static_cast<std::uint32_t>(to),
                                       static_cast<std::uint32_t>(target), type, 0});
  }
}

std::uint32_t Compiler::enter_handler() {
  emit(op::kGetLocal0);
  emit(op::kPushScope);
  if (activation_reg_ != 0) {
    get_local(activation_reg_);
    emit(op::kPushScope);
  }
  for (const std::uint32_t object : with_) {
    get_local(object);
    emit(op::kPushWith);
  }
  return temporary();
}

void Compiler::unwind(std::size_t depth) {
  while (with_.size() > depth) {
    emit(op::kPopScope);
    with_.pop_back();
  }
}

void Compiler::default_namespace(const Stmt& stmt) {
  uses_dxns_ = true;
  if (stmt.exprs[0].kind == ExprKind::String) {
    emit(op::kDxns, text_index(stmt.exprs[0].text));
    return;
  }
  value(stmt.exprs[0]);
  emit(op::kDxnsLate);
}

void Compiler::within(const Stmt& stmt) {
  const std::uint32_t object = temporary();
  value(stmt.exprs[0]);
  emit(op::kDup);
  set_local(object);
  emit(op::kPushWith);
  with_.push_back(object);
  statement(stmt.body[0]);
  unwind(with_.size() - 1);
}

void Compiler::protect(const Stmt& stmt) {
  const std::size_t begin = code_.size();
  const int done = new_label();
  guards_.push_back({&stmt, loops_.size(), {}, with_.size()});
  const std::size_t self = guards_.size() - 1;
  statement(stmt.body[0]);
  const std::vector<Range> tried = segments(begin, code_.size(), guards_[self].holes);
  std::vector<Range> covered = tried;
  if (stmt.has_finally) run_finally(self);
  branch(op::kJump, done);
  if (!tried.empty()) {
    for (const as3::CatchClause& clause : stmt.catches) {
      const std::uint32_t type = catch_type(clause);
      const std::size_t target = code_.size();
      const std::uint32_t reg = enter_handler();
      if (type == 0) {
        emit(op::kCoerceA);
      } else {
        emit(op::kCoerce, type);
      }
      set_local(reg);
      add_handlers(tried, target, type);
      std::optional<Local> hidden;
      const auto found = locals_.find(clause.name);
      if (found != locals_.end()) hidden = found->second;
      locals_[clause.name] = Local{reg, type == 0 ? Type{} : Type{Slot::Named, type}, {}};
      for (const Stmt& child : clause.body) statement(child);
      if (hidden) {
        locals_[clause.name] = *hidden;
      } else {
        locals_.erase(clause.name);
      }
      for (const Range& range : segments(target, code_.size(), guards_[self].holes)) covered.push_back(range);
      if (stmt.has_finally) run_finally(self);
      branch(op::kJump, done);
    }
    if (stmt.has_finally) {
      const std::size_t target = code_.size();
      const std::uint32_t thrown = enter_handler();
      set_local(thrown);
      run_finally(self);
      get_local(thrown);
      emit(op::kThrow);
      add_handlers(covered, target, 0);
    }
  }
  guards_.pop_back();
  place(done);
}

void Compiler::leave_method(const Stmt& stmt) {
  const bool valued = !stmt.exprs.empty();
  if (valued) {
    if (initializer_) fail(stmt, "an initializer cannot return a value");
    if (parameter_type_name(file_.methods[method_].return_type) == "void") {
      fail(stmt, "a void method cannot return a value");
    }
    const Type ret_type = type_from_multiname(file_.methods[method_].return_type);
    check_literal(ret_type, stmt.exprs[0]);
    value(stmt.exprs[0]);
    if (ret_type.slot == Slot::Int) emit(op::kConvertI);
  }
  if (finishing()) {
    const std::uint32_t kept = valued ? temporary() : 0;
    if (valued) {
      emit(op::kCoerceA);
      set_local(kept);
    }
    const std::vector<std::uint32_t> open = with_;
    run_finallies(0);
    with_ = open;
    if (valued) get_local(kept);
  }
  emit(valued ? op::kReturnValue : op::kReturnVoid);
}

void Compiler::plain_statement(const Stmt& stmt) {
  switch (stmt.kind) {
    case StmtKind::Block:
      for (const Stmt& child : stmt.body) statement(child);
      return;
    case StmtKind::Var:
      for (const auto& decl : stmt.vars) {
        if (decl.init) store_variable(decl.name, *decl.init);
      }
      return;
    case StmtKind::Expression: effect(stmt.exprs[0]); return;
    case StmtKind::Return: leave_method(stmt); return;
    case StmtKind::Throw:
      value(stmt.exprs[0]);
      emit(op::kThrow);
      return;
    case StmtKind::If: conditional(stmt); return;
    case StmtKind::While: {
      const int top = new_label();
      const int test = new_label();
      const int done = new_label();
      branch(op::kJump, test);
      place(top);
      emit(op::kLabel);
      loop_body(stmt.body[0], done, test, stmt.label);
      place(test);
      value(stmt.exprs[0]);
      branch(op::kIfTrue, top);
      place(done);
      return;
    }
    case StmtKind::DoWhile: {
      const int top = new_label();
      const int test = new_label();
      const int done = new_label();
      place(top);
      emit(op::kLabel);
      loop_body(stmt.body[0], done, test, stmt.label);
      place(test);
      value(stmt.exprs[0]);
      branch(op::kIfTrue, top);
      place(done);
      return;
    }
    case StmtKind::For: counted_loop(stmt); return;
    case StmtKind::ForIn: enumeration(stmt); return;
    case StmtKind::Switch: choice(stmt); return;
    case StmtKind::Break:
    case StmtKind::Continue: leave(stmt); return;
    case StmtKind::Try: protect(stmt); return;
    case StmtKind::With: within(stmt); return;
    case StmtKind::Dxns: default_namespace(stmt); return;
    case StmtKind::Function:
    case StmtKind::Import:
    case StmtKind::Empty: return;
  }
}

void Compiler::conditional(const Stmt& stmt) {
  const int other = new_label();
  value(stmt.exprs[0]);
  branch(op::kIfFalse, other);
  statement(stmt.body[0]);
  if (stmt.body.size() < 2) {
    place(other);
    return;
  }
  const int done = new_label();
  branch(op::kJump, done);
  place(other);
  statement(stmt.body[1]);
  place(done);
}

void Compiler::counted_loop(const Stmt& stmt) {
  const int top = new_label();
  const int test = new_label();
  const int next = new_label();
  const int done = new_label();
  statement(stmt.body[0]);
  branch(op::kJump, test);
  place(top);
  emit(op::kLabel);
  loop_body(stmt.body[1], done, next, stmt.label);
  place(next);
  if (stmt.update) effect(*stmt.update);
  place(test);
  if (stmt.condition) {
    value(*stmt.condition);
    branch(op::kIfTrue, top);
  } else {
    branch(op::kJump, top);
  }
  place(done);
}

void Compiler::enumeration(const Stmt& stmt) {
  const int top = new_label();
  const int test = new_label();
  const int done = new_label();
  const std::uint32_t object = temporary();
  const std::uint32_t index = temporary();
  value(stmt.exprs[0]);
  emit(op::kCoerceA);
  set_local(object);
  push_byte(0);
  set_local(index);
  branch(op::kJump, test);
  place(top);
  emit(op::kLabel);
  const Stmt& target = stmt.body[0];
  Expr named;
  if (target.kind == StmtKind::Var) {
    named.kind = ExprKind::Name;
    named.text = target.vars[0].name;
    named.line = target.vars[0].line;
    named.column = target.vars[0].column;
  }
  const Expr& into = target.kind == StmtKind::Var ? named : target.exprs[0];
  const Ref ref = resolve(into);
  base(ref, true);
  get_local(object);
  get_local(index);
  emit(stmt.each ? op::kNextValue : op::kNextName);
  finish(ref, into, false);
  loop_body(stmt.body[1], done, test, stmt.label);
  place(test);
  emit(op::kHasNext2, object, index);
  branch(op::kIfTrue, top);
  place(done);
}

void Compiler::choice(const Stmt& stmt) {
  const std::uint32_t subject = temporary();
  value(stmt.exprs[0]);
  emit(op::kCoerceA);
  set_local(subject);
  std::vector<int> targets;
  for (std::size_t i = 0; i < stmt.cases.size(); ++i) targets.push_back(new_label());
  const int done = new_label();
  int fallback = done;
  for (std::size_t i = 0; i < stmt.cases.size(); ++i) {
    if (!stmt.cases[i].value) {
      fallback = targets[i];
      continue;
    }
    get_local(subject);
    value(*stmt.cases[i].value);
    branch(op::kIfStrictEq, targets[i]);
  }
  branch(op::kJump, fallback);
  loops_.push_back({done, -1, stmt.label, false, with_.size()});
  for (std::size_t i = 0; i < stmt.cases.size(); ++i) {
    place(targets[i]);
    for (const Stmt& child : stmt.cases[i].body) statement(child);
  }
  loops_.pop_back();
  place(done);
}

}  // namespace fo4::abc::as3
