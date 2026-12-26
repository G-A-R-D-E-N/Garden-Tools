#include "compile_as3_compiler.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <string>

namespace fo4::abc::as3 {

namespace {

std::uint8_t binary_opcode(const std::string& text) {
  static const std::map<std::string, std::uint8_t> kOps = {
      {"+", op::kAdd},
      {"-", op::kSubtract},
      {"*", op::kMultiply},
      {"/", op::kDivide},
      {"%", op::kModulo},
      {"<<", op::kLShift},
      {">>", op::kRShift},
      {">>>", op::kURShift},
      {"&", op::kBitAnd},
      {"|", op::kBitOr},
      {"^", op::kBitXor},
      {"==", op::kEquals},
      {"!=", op::kEquals},
      {"===", op::kStrictEquals},
      {"!==", op::kStrictEquals},
      {"<", op::kLessThan},
      {"<=", op::kLessEquals},
      {">", op::kGreaterThan},
      {">=", op::kGreaterEquals},
      {"instanceof", op::kInstanceOf},
      {"is", op::kIsTypeLate},
      {"as", op::kAsTypeLate},
      {"in", op::kIn},
  };
  return kOps.at(text);
}

}  // namespace

void Compiler::literal_xml(const Expr& expr) {
  const std::uint32_t type = top_level_type(expr.text, expr.line, expr.column);
  emit(op::kFindPropStrict, type);
  bool joined = false;
  if (expr.args.empty() || expr.args.front().kind != ExprKind::String) {
    emit(op::kPushString, text_index(""));
    joined = true;
  }
  for (const Expr& piece : expr.args) {
    if (piece.kind == ExprKind::String) {
      emit(op::kPushString, text_index(piece.text));
    } else {
      value(piece.args[0]);
      emit(piece.text == "elem" ? op::kEscXElem : piece.text == "attr" ? op::kEscXAttr : op::kConvertS);
    }
    if (joined)
      emit(op::kAdd);
    joined = true;
  }
  emit(op::kConstructProp, type, 1);
}

void Compiler::filter(const Expr& expr) {
  const std::uint32_t source = temporary();
  const std::uint32_t index = temporary();
  const std::uint32_t item = temporary();
  const std::uint32_t result = temporary();
  value(expr.args[0]);
  emit(op::kCheckFilter);
  emit(op::kCoerceA);
  set_local(source);
  const std::uint32_t type = top_level_type("XMLList", expr.line, expr.column);
  emit(op::kFindPropStrict, type);
  emit(op::kPushString, text_index(""));
  emit(op::kConstructProp, type, 1);
  emit(op::kCoerceA);
  set_local(result);
  push_byte(0);
  set_local(index);
  const int top = new_label();
  const int test = new_label();
  const int skip = new_label();
  branch(op::kJump, test);
  place(top);
  emit(op::kLabel);
  get_local(source);
  get_local(index);
  emit(op::kNextValue);
  emit(op::kCoerceA);
  emit(op::kDup);
  set_local(item);
  emit(op::kPushWith);
  with_.push_back(item);
  value(expr.args[1]);
  unwind(with_.size() - 1);
  branch(op::kIfFalse, skip);
  get_local(result);
  get_local(index);
  get_local(item);
  emit(op::kSetProperty, late_name());
  place(skip);
  place(test);
  emit(op::kHasNext2, source, index);
  branch(op::kIfTrue, top);
  get_local(result);
}

void Compiler::check_literal(const Type& type, const Expr& given) const {
  const bool negated = given.kind == ExprKind::Unary && given.text == "-";
  const Expr& literal = negated ? given.args[0] : given;
  const bool text = literal.kind == ExprKind::String;
  const bool number = literal.kind == ExprKind::Int || literal.kind == ExprKind::Number;
  if (!text && !number)
    return;
  const bool numeric = type.slot == Slot::Int || type.slot == Slot::Uint || type.slot == Slot::Number;
  bool wrong = (text && numeric) || (number && type.slot == Slot::String);
  if (type.slot == Slot::Named && type.multiname < file_.pool.multinames.size()) {
    wrong = local_part(file_.pool.multinames[type.multiname]) != "Object";
  }
  if (wrong) {
    fail(literal, std::string("a ") + (text ? "String" : "number") + " cannot be used where another type is declared");
  }
}

void Compiler::check_call(std::uint32_t method, const Expr& call) const {
  if (method >= file_.methods.size())
    return;
  const AbcMethodInfo& info = file_.methods[method];
  const std::size_t given = call.args.size() - 1;
  const std::size_t optional = info.has_optional() ? info.options.size() : 0;
  const std::size_t least = optional <= info.param_count ? info.param_count - optional : 0;
  const bool open = info.needs_rest() || info.needs_arguments();
  if (given < least || (!open && given > info.param_count)) {
    fail(call, "wrong number of arguments: " + std::to_string(given) + " given, " + std::to_string(least) +
                   (open ? " or more" : " to " + std::to_string(info.param_count)) + " expected");
  }
  for (std::size_t i = 0; i < given && i < info.param_types.size(); ++i) {
    check_literal(type_from_multiname(info.param_types[i]), call.args[i + 1]);
  }
}

void Compiler::coerce(const Type& type) {
  switch (type.slot) {
  case Slot::Any:
    emit(op::kCoerceA);
    break;
  case Slot::Int:
    emit(op::kConvertI);
    break;
  case Slot::Uint:
    emit(op::kConvertU);
    break;
  case Slot::Number:
    emit(op::kConvertD);
    break;
  case Slot::Boolean:
    emit(op::kConvertB);
    break;
  case Slot::String:
    emit(op::kCoerceS);
    break;
  case Slot::Named:
    emit(op::kCoerce, type.multiname);
    break;
  }
}

void Compiler::default_value(const Type& type) {
  switch (type.slot) {
  case Slot::Int:
    push_byte(0);
    return;
  case Slot::Uint:
    push_byte(0);
    emit(op::kConvertU);
    return;
  case Slot::Number:
    emit(op::kPushNan);
    return;
  case Slot::Boolean:
    emit(op::kPushFalse);
    return;
  case Slot::Any:
    emit(op::kPushUndefined);
    break;
  default:
    emit(op::kPushNull);
    break;
  }
  coerce(type);
}

void Compiler::base(const Ref& ref, bool write_only) {
  switch (ref.kind) {
  case Ref::Kind::Local:
    return;
  case Ref::Kind::ThisMember:
  case Ref::Kind::Super:
    emit(op::kGetLocal0);
    return;
  case Ref::Kind::Scoped:
    emit(write_only ? op::kFindProperty : op::kFindPropStrict, ref.multiname);
    return;
  case Ref::Kind::Property:
    value(*ref.base);
    return;
  case Ref::Kind::Indexed:
    value(*ref.base);
    value(*ref.index);
    return;
  case Ref::Kind::Lexical:
    value(*ref.index);
    emit(write_only ? op::kFindProperty : op::kFindPropStrict, ref.multiname);
    value(*ref.index);
    return;
  }
}

void Compiler::duplicate_base(const Ref& ref) {
  if (ref.kind == Ref::Kind::Local)
    return;
  if (ref.kind != Ref::Kind::Indexed && ref.kind != Ref::Kind::Lexical) {
    emit(op::kDup);
    return;
  }
  const std::uint32_t index = temporary();
  set_local(index);
  emit(op::kDup);
  get_local(index);
  emit(op::kSwap);
  get_local(index);
}

void Compiler::load(const Ref& ref) {
  switch (ref.kind) {
  case Ref::Kind::Local:
    get_local(ref.reg);
    return;
  case Ref::Kind::Super:
    emit(op::kGetSuper, ref.multiname);
    return;
  default:
    emit(op::kGetProperty, ref.multiname);
    return;
  }
}

void Compiler::finish(const Ref& ref, const Expr& at, bool want) {
  if (ref.is_method)
    fail(at, "a method cannot be assigned to");
  if (ref.is_const && !ref.may_initialize)
    fail(at, "a constant can only be set by its initializer");
  if (ref.kind == Ref::Kind::Local) {
    coerce(ref.type);
    if (want)
      emit(op::kDup);
    set_local(ref.reg);
    return;
  }
  std::uint32_t kept = 0;
  if (want) {
    kept = temporary();
    emit(op::kDup);
    set_local(kept);
  }
  if (ref.kind == Ref::Kind::Super) {
    emit(op::kSetSuper, ref.multiname);
  } else {
    emit(ref.is_const ? op::kInitProperty : op::kSetProperty, ref.multiname);
  }
  if (want)
    get_local(kept);
}

void Compiler::assign(const Expr& expr, bool want) {
  const Ref ref = resolve(expr.args[0]);
  const Expr& source = expr.args[1];
  if (expr.text == "=") {
    check_literal(ref.kind == Ref::Kind::Local ? ref.type : type_from_multiname(ref.declared), source);
    base(ref, true);
    value(source);
  } else {
    base(ref, false);
    duplicate_base(ref);
    load(ref);
    const std::string operation = expr.text.substr(0, expr.text.size() - 1);
    if (operation == "&&" || operation == "||") {
      short_circuit(operation, source);
    } else {
      value(source);
      emit(binary_opcode(operation));
    }
  }
  finish(ref, expr, want);
}

void Compiler::step(const Expr& expr, bool want) {
  const Ref ref = resolve(expr.args[0]);
  const bool postfix = expr.kind == ExprKind::Postfix;
  base(ref, false);
  duplicate_base(ref);
  load(ref);
  emit(op::kConvertD);
  std::uint32_t before = 0;
  if (postfix && want) {
    before = temporary();
    emit(op::kDup);
    set_local(before);
  }
  emit(expr.text == "++" ? op::kIncrement : op::kDecrement);
  finish(ref, expr, want && !postfix);
  if (postfix && want)
    get_local(before);
}

void Compiler::short_circuit(const std::string& operation, const Expr& right) {
  const int done = new_label();
  emit(op::kCoerceA);
  emit(op::kDup);
  branch(operation == "&&" ? op::kIfFalse : op::kIfTrue, done);
  emit(op::kPop);
  value(right);
  emit(op::kCoerceA);
  place(done);
}

void Compiler::push_byte(int number) {
  emit(op::kPushByte);
  code_.push_back(static_cast<std::uint8_t>(number));
}

void Compiler::push_number(double number, bool integral) {
  if (std::isnan(number)) {
    emit(op::kPushNan);
  } else if (integral && number >= -128.0 && number <= 127.0) {
    push_byte(static_cast<int>(number));
  } else if (integral && number >= std::numeric_limits<std::int32_t>::min() &&
             number <= std::numeric_limits<std::int32_t>::max()) {
    emit(op::kPushInt, intern_int(file_, static_cast<std::int32_t>(number)));
  } else if (integral && number > 0.0 && number <= std::numeric_limits<std::uint32_t>::max()) {
    emit(op::kPushUint, intern_uint(file_, static_cast<std::uint32_t>(number)));
  } else if (number == 0.0 && !std::signbit(number)) {
    push_byte(0);
    emit(op::kConvertD);
  } else {
    emit(op::kPushDouble, intern_double(file_, number));
  }
}

std::uint32_t Compiler::arguments(const Expr& call) {
  for (std::size_t i = 1; i < call.args.size(); ++i)
    value(call.args[i]);
  return static_cast<std::uint32_t>(call.args.size() - 1);
}

void Compiler::call_named(const Expr& expr, std::uint32_t name, bool want) {
  const std::uint32_t count = arguments(expr);
  emit(want ? op::kCallProperty : op::kCallPropVoid, name, count);
}

bool Compiler::conversion(const Expr& expr, const std::string& name) {
  static const std::map<std::string, std::uint8_t> kConversions = {
      {"int", op::kConvertI},     {"uint", op::kConvertU},   {"Number", op::kConvertD},
      {"Boolean", op::kConvertB}, {"String", op::kConvertS},
  };
  const auto found = kConversions.find(name);
  if (found == kConversions.end() || expr.args.size() != 2)
    return false;
  value(expr.args[1]);
  emit(found->second);
  return true;
}

void Compiler::invoke_value(const Expr& expr, bool want) {
  const std::uint32_t count = arguments(expr);
  emit(op::kCall, count);
  if (!want)
    emit(op::kPop);
}

void Compiler::call(const Expr& expr, bool want) {
  const Expr& callee = expr.args[0];
  if (callee.kind == ExprKind::Super) {
    if (!is_constructor_)
      fail(expr, "super() can only be called from a constructor");
    if (want)
      fail(expr, "super() has no value");
    if (class_index_ < file_.instances.size()) {
      const std::uint32_t parent = file_.instances[class_index_].super_index;
      const auto found = std::find_if(file_.instances.begin(), file_.instances.end(),
                                      [parent](const AbcInstanceInfo& one) { return one.name == parent; });
      if (parent != 0 && found != file_.instances.end())
        check_call(found->iinit, expr);
    }
    emit(op::kGetLocal0);
    const std::uint32_t count = arguments(expr);
    emit(op::kConstructSuper, count);
    return;
  }
  if (callee.kind == ExprKind::Name && !callee.package) {
    const bool is_value = locals_.contains(callee.text) || (!dynamic() && scoped_.contains(callee.text)) ||
                          (callee.text == "arguments" && !members_.contains(callee.text));
    if (!dynamic() && !is_value && !members_.contains(callee.text) && conversion(expr, callee.text)) {
      if (!want)
        emit(op::kPop);
      return;
    }
    if (!is_value) {
      const Ref ref = resolve(callee);
      if (ref.is_method)
        check_call(ref.method, expr);
      base(ref, false);
      call_named(expr, ref.multiname, want);
      return;
    }
  }
  if (callee.kind == ExprKind::Name && callee.package) {
    const Ref ref = resolve(callee);
    if (ref.is_method)
      check_call(ref.method, expr);
    base(ref, false);
    call_named(expr, ref.multiname, want);
    return;
  }
  if (callee.kind == ExprKind::Member) {
    const Ref ref = resolve(callee);
    if (ref.is_method)
      check_call(ref.method, expr);
    base(ref, false);
    if (ref.kind == Ref::Kind::Super) {
      const std::uint32_t count = arguments(expr);
      emit(want ? op::kCallSuper : op::kCallSuperVoid, ref.multiname, count);
    } else {
      call_named(expr, ref.multiname, want);
    }
    return;
  }
  if (callee.kind == ExprKind::Index) {
    const std::uint32_t receiver = temporary();
    value(callee.args[0]);
    emit(op::kDup);
    set_local(receiver);
    value(callee.args[1]);
    emit(op::kGetProperty, late_name());
    get_local(receiver);
    invoke_value(expr, want);
    return;
  }
  value(callee);
  emit(op::kGetGlobalScope);
  invoke_value(expr, want);
}

void Compiler::apply_vector(const Expr& expr) {
  const std::uint32_t applied = vector_name(expr.types.front(), expr.line, expr.column);
  const std::uint32_t base = file_.pool.multinames[applied].name;
  const std::uint32_t element = file_.pool.multinames[applied].params.front();
  emit(op::kGetLex, base);
  if (element == 0)
    emit(op::kPushNull);
  else
    emit(op::kGetLex, element);
  emit(op::kApplyType, 1);
}

void Compiler::construct(const Expr& expr) {
  const Expr& callee = expr.args[0];
  std::optional<std::uint32_t> name;
  if (callee.kind == ExprKind::Name && callee.package) {
    const Ref ref = resolve(callee);
    if (ref.kind == Ref::Kind::Scoped)
      name = ref.multiname;
  } else if (callee.kind == ExprKind::Name && !dynamic() && !locals_.contains(callee.text) &&
             !scoped_.contains(callee.text) && !members_.contains(callee.text)) {
    name = global_name(callee);
  } else if (const auto packaged = package_member(callee)) {
    name = *packaged;
  }
  if (name) {
    for (const AbcInstanceInfo& instance : file_.instances) {
      if (instance.name == *name)
        check_call(instance.iinit, expr);
    }
    emit(op::kFindPropStrict, *name);
    const std::uint32_t count = arguments(expr);
    emit(op::kConstructProp, *name, count);
    return;
  }
  value(callee);
  const std::uint32_t count = arguments(expr);
  emit(op::kConstruct, count);
}

void Compiler::unary(const Expr& expr) {
  const Expr& operand = expr.args[0];
  if (expr.text == "delete") {
    if (operand.kind != ExprKind::Member && operand.kind != ExprKind::Index) {
      fail(expr, "delete needs a property or an element");
    }
    const Ref ref = resolve(operand);
    if (ref.kind == Ref::Kind::Super)
      fail(expr, "a super property cannot be deleted");
    base(ref, false);
    emit(op::kDeleteProperty, ref.multiname);
    return;
  }
  if (expr.text == "-" && (operand.kind == ExprKind::Int || operand.kind == ExprKind::Number) &&
      operand.number != 0.0) {
    push_number(-operand.number, operand.kind == ExprKind::Int);
    return;
  }
  value(operand);
  if (expr.text == "!") {
    emit(op::kNot);
  } else if (expr.text == "-") {
    emit(op::kNegate);
  } else if (expr.text == "+") {
    emit(op::kConvertD);
  } else if (expr.text == "~") {
    emit(op::kBitNot);
  } else if (expr.text == "typeof") {
    emit(op::kTypeOf);
  } else {
    emit(op::kPop);
    emit(op::kPushUndefined);
  }
}

void Compiler::value(const Expr& expr) {
  switch (expr.kind) {
  case ExprKind::Int:
    push_number(expr.number, true);
    return;
  case ExprKind::Number:
    push_number(expr.number, false);
    return;
  case ExprKind::String:
    emit(op::kPushString, text_index(expr.text));
    return;
  case ExprKind::Constant:
    if (expr.text == "true")
      emit(op::kPushTrue);
    else if (expr.text == "false")
      emit(op::kPushFalse);
    else if (expr.text == "null")
      emit(op::kPushNull);
    else if (expr.text == "undefined")
      emit(op::kPushUndefined);
    else if (expr.text == "NaN")
      emit(op::kPushNan);
    else
      push_number(std::numeric_limits<double>::infinity(), false);
    return;
  case ExprKind::This:
    emit(op::kGetLocal0);
    return;
  case ExprKind::Function:
    closure(expr);
    return;
  case ExprKind::RegExp: {
    const std::uint32_t name = top_level_type("RegExp", expr.line, expr.column);
    emit(op::kFindPropStrict, name);
    emit(op::kPushString, text_index(expr.text));
    emit(op::kPushString, text_index(expr.package.value_or("")));
    emit(op::kConstructProp, name, 2);
    return;
  }
  case ExprKind::TypeApply:
    apply_vector(expr);
    return;
  case ExprKind::VectorLiteral: {
    apply_vector(expr);
    push_number(static_cast<double>(expr.args.size()), true);
    emit(op::kConstruct, 1);
    const std::uint32_t item = late_name();
    for (std::size_t i = 0; i < expr.args.size(); ++i) {
      emit(op::kDup);
      push_number(static_cast<double>(i), true);
      value(expr.args[i]);
      emit(op::kSetProperty, item);
    }
    return;
  }
  case ExprKind::Xml:
    literal_xml(expr);
    return;
  case ExprKind::Escape:
    fail(expr, "'{' is only valid inside XML");
  case ExprKind::Descendants:
    value(expr.args[0]);
    emit(op::kGetDescendants, xml_name(expr.text));
    return;
  case ExprKind::Filter:
    filter(expr);
    return;
  case ExprKind::Super:
    fail(expr, "super is only valid before '.' or '('");
  case ExprKind::Name:
  case ExprKind::Member:
  case ExprKind::Index: {
    const Ref ref = resolve(expr);
    if (ref.kind == Ref::Kind::Scoped) {
      emit(op::kGetLex, ref.multiname);
      return;
    }
    base(ref, false);
    load(ref);
    return;
  }
  case ExprKind::Call:
    call(expr, true);
    return;
  case ExprKind::New:
    construct(expr);
    return;
  case ExprKind::Array:
    for (const Expr& item : expr.args)
      value(item);
    emit(op::kNewArray, static_cast<std::uint32_t>(expr.args.size()));
    return;
  case ExprKind::Object:
    for (const Expr& item : expr.args)
      value(item);
    emit(op::kNewObject, static_cast<std::uint32_t>(expr.args.size() / 2));
    return;
  case ExprKind::Unary:
    unary(expr);
    return;
  case ExprKind::Prefix:
  case ExprKind::Postfix:
    step(expr, true);
    return;
  case ExprKind::Binary:
    value(expr.args[0]);
    value(expr.args[1]);
    emit(binary_opcode(expr.text));
    if (expr.text == "!=" || expr.text == "!==")
      emit(op::kNot);
    return;
  case ExprKind::Logical:
    value(expr.args[0]);
    short_circuit(expr.text, expr.args[1]);
    return;
  case ExprKind::Conditional: {
    const int other = new_label();
    const int done = new_label();
    value(expr.args[0]);
    branch(op::kIfFalse, other);
    value(expr.args[1]);
    emit(op::kCoerceA);
    branch(op::kJump, done);
    place(other);
    value(expr.args[2]);
    emit(op::kCoerceA);
    place(done);
    return;
  }
  case ExprKind::Assign:
    assign(expr, true);
    return;
  case ExprKind::Comma:
    for (std::size_t i = 0; i + 1 < expr.args.size(); ++i)
      effect(expr.args[i]);
    value(expr.args.back());
    return;
  }
}

void Compiler::effect(const Expr& expr) {
  switch (expr.kind) {
  case ExprKind::Assign:
    assign(expr, false);
    return;
  case ExprKind::Prefix:
  case ExprKind::Postfix:
    step(expr, false);
    return;
  case ExprKind::Call:
    call(expr, false);
    return;
  case ExprKind::Comma:
    for (const Expr& item : expr.args)
      effect(item);
    return;
  default:
    value(expr);
    emit(op::kPop);
    return;
  }
}

}  // namespace fo4::abc::as3
