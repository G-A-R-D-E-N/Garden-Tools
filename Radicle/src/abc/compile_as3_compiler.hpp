#pragma once

#include <fo4/abc/abc.hpp>

#include "compile_as3_internal.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::abc::as3 {

namespace op {
inline constexpr std::uint8_t kThrow = 0x03, kGetSuper = 0x04, kSetSuper = 0x05, kLabel = 0x09, kJump = 0x10,
                              kIfTrue = 0x11, kIfFalse = 0x12, kIfStrictEq = 0x19, kNextName = 0x1E, kPushNull = 0x20,
                              kPushUndefined = 0x21, kNextValue = 0x23, kPushByte = 0x24, kPushTrue = 0x26,
                              kPushFalse = 0x27, kPushNan = 0x28, kPop = 0x29, kDup = 0x2A, kSwap = 0x2B,
                              kPushString = 0x2C, kPushInt = 0x2D, kPushUint = 0x2E, kPushDouble = 0x2F,
                              kPushScope = 0x30, kPushWith = 0x1C, kPopScope = 0x1D, kHasNext2 = 0x32, kCall = 0x41,
                              kConstruct = 0x42,
                              kApplyType = 0x53,
                              kNewFunction = 0x40, kNewActivation = 0x57,
                              kCallSuper = 0x45, kCallProperty = 0x46, kReturnVoid = 0x47, kReturnValue = 0x48,
                              kConstructSuper = 0x49, kConstructProp = 0x4A, kCallSuperVoid = 0x4E,
                              kCallPropVoid = 0x4F, kNewObject = 0x55, kNewArray = 0x56, kFindPropStrict = 0x5D,
                              kFindProperty = 0x5E, kGetLex = 0x60, kSetProperty = 0x61, kGetLocal = 0x62,
                              kSetLocal = 0x63, kGetGlobalScope = 0x64, kGetProperty = 0x66, kInitProperty = 0x68, kDeleteProperty = 0x6A,
                              kConvertS = 0x70, kEscXElem = 0x71, kEscXAttr = 0x72, kConvertI = 0x73,
                              kDxns = 0x06, kDxnsLate = 0x07, kGetDescendants = 0x59, kCheckFilter = 0x78, kConvertU = 0x74,
                              kConvertD = 0x75,
                              kConvertB = 0x76, kCoerce = 0x80, kCoerceA = 0x82, kCoerceS = 0x85,
                              kAsTypeLate = 0x87, kNegate = 0x90, kIncrement = 0x91, kDecrement = 0x93,
                              kTypeOf = 0x95, kNot = 0x96, kBitNot = 0x97, kAdd = 0xA0, kSubtract = 0xA1,
                              kMultiply = 0xA2, kDivide = 0xA3, kModulo = 0xA4, kLShift = 0xA5, kRShift = 0xA6,
                              kURShift = 0xA7, kBitAnd = 0xA8, kBitOr = 0xA9, kBitXor = 0xAA, kEquals = 0xAB,
                              kStrictEquals = 0xAC, kLessThan = 0xAD, kLessEquals = 0xAE, kGreaterThan = 0xAF,
                              kGreaterEquals = 0xB0, kInstanceOf = 0xB1, kIsTypeLate = 0xB3, kIn = 0xB4,
                              kGetLocal0 = 0xD0, kSetLocal0 = 0xD4;
}

inline constexpr std::uint8_t kFlagNeedsArguments = 0x01;
inline constexpr std::uint8_t kFlagNeedsActivation = 0x02;
inline constexpr std::uint8_t kFlagSetsDxns = 0x40;

enum class Slot { Any, Int, Uint, Number, Boolean, String, Named };

struct Type {
  Slot slot{Slot::Any};
  std::uint32_t multiname{0};
};

struct Local {
  std::uint32_t reg{0};
  Type type;
  std::string declared;
  bool is_const{false};
};

struct Captured {
  std::uint32_t multiname{0};
  Type type;
  bool is_const{false};
};

struct Member {
  std::uint32_t multiname{0};
  bool on_this{false};
  bool is_const{false};
  bool is_method{false};
  bool may_initialize{false};
  bool ambiguous{false};
  std::uint32_t declared{0};
  std::uint32_t method{0};
};

struct Ref {
  enum class Kind { Local, ThisMember, Scoped, Property, Indexed, Super, Lexical } kind{Kind::Local};
  std::uint32_t multiname{0};
  std::uint32_t reg{0};
  Type type;
  bool is_const{false};
  bool is_method{false};
  bool may_initialize{false};
  std::uint32_t method{0};
  std::uint32_t declared{0};
  const Expr* base{nullptr};
  const Expr* index{nullptr};
};

struct Loop {
  int brk{0};
  int cont{-1};
  std::string label;
  bool plain{false};
  std::size_t scopes{0};
};

using Range = std::pair<std::size_t, std::size_t>;

struct Guard {
  const Stmt* stmt{nullptr};
  std::size_t loop_depth{0};
  std::vector<Range> holes;
  std::size_t scopes{0};
};

template <typename OnExpr, typename OnStmt>
void walk(const Expr& expr, const OnExpr& on_expr, const OnStmt& on_stmt) {
  on_expr(expr);
  for (const Expr& child : expr.args) walk(child, on_expr, on_stmt);
}

template <typename OnExpr, typename OnStmt>
void walk(const Stmt& stmt, const OnExpr& on_expr, const OnStmt& on_stmt) {
  on_stmt(stmt);
  for (const Expr& expr : stmt.exprs) walk(expr, on_expr, on_stmt);
  if (stmt.condition) walk(*stmt.condition, on_expr, on_stmt);
  if (stmt.update) walk(*stmt.update, on_expr, on_stmt);
  for (const auto& decl : stmt.vars) {
    if (decl.init) walk(*decl.init, on_expr, on_stmt);
  }
  for (const Stmt& child : stmt.body) walk(child, on_expr, on_stmt);
  for (const auto& one : stmt.cases) {
    if (one.value) walk(*one.value, on_expr, on_stmt);
    for (const Stmt& child : one.body) walk(child, on_expr, on_stmt);
  }
  for (const auto& clause : stmt.catches) {
    for (const Stmt& child : clause.body) walk(child, on_expr, on_stmt);
  }
}

class Compiler {
 public:
  Compiler(AbcFile& file, std::uint32_t method, std::uint32_t body)
      : file_(file), method_(method), body_(body) {
    for (const AbcMultiname& entry : file_.pool.multinames) {
      if (entry.kind == AbcMultinameKind::QName || entry.kind == AbcMultinameKind::Multiname) {
        known_.insert(file_.string_at(entry.name));
      }
    }
  }
  std::uint32_t declared_type(const std::optional<TypeRef>& type, std::size_t line, std::size_t column);
  AbcOptionalValue constant_value(const Expr& written);
  std::vector<std::uint8_t> run(const as3::Source& source);
  void use_imports(const std::vector<TypeRef>& imports);
  void use_import(const TypeRef& one);
  std::uint32_t qualified(const std::string& package, const std::string& name);
  AbcEditStatus commit(const std::vector<std::uint8_t>& code, std::string& message);
  AbcMethodInfo method_info(const as3::Signature& signature, std::size_t line, std::size_t column);

 private:
  void plan_captures(const as3::Source& source);
  bool is_declared_local(const std::string& name) const;
  std::uint32_t primitive_slot_name(const Type& type);
  static void collect_nested_names(const std::vector<Stmt>& body, bool inside, std::set<std::string>& out);
  void open_activation();
  void store_variable(const std::string& name, const Expr& given);
  void hoist_functions(const as3::Source& source);
  void closure(const Expr& expr);
  [[noreturn]] static void fail(std::size_t line, std::size_t column, const std::string& message);
  [[noreturn]] static void fail(const Expr& at, const std::string& message) { fail(at.line, at.column, message); }
  [[noreturn]] static void fail(const Stmt& at, const std::string& message) { fail(at.line, at.column, message); }
  void emit(std::uint8_t opcode) { code_.push_back(opcode); }
  void u30(std::uint32_t value);
  void emit(std::uint8_t opcode, std::uint32_t first);
  void emit(std::uint8_t opcode, std::uint32_t first, std::uint32_t second);
  void get_local(std::uint32_t reg);
  void set_local(std::uint32_t reg);
  std::uint32_t temporary() { return next_reg_++; }
  int new_label();
  void place(int label) { labels_[label] = code_.size(); }
  void branch(std::uint8_t opcode, int label);
  void patch();
  std::uint32_t text_index(const std::string& text);
  std::uint32_t package_namespace(const std::string& package);
  std::uint32_t multiname(const AbcMultiname& value);
  std::uint32_t qualified_name(const std::string& package, const std::string& name);
  std::uint32_t open_name(const std::string& name);
  std::uint32_t late_name();
  std::string local_part(const AbcMultiname& value) const { return file_.string_at(value.name); }
  std::uint32_t packaged_name(const std::string& name, std::size_t line, std::size_t column) const;
  std::uint32_t global_name(const Expr& at);
  std::uint32_t declared_name(const std::string& space, const std::string& name, std::size_t line,
                              std::size_t column) const;
  std::uint32_t existing_name(const Expr& expr) const;
  bool dynamic() const { return outer_dynamic_ || !with_.empty(); }
  std::uint32_t xml_name(const std::string& text);
  std::uint32_t late_attribute();
  static bool is_xml_selector(const std::string& text) { return text.starts_with('@') || text == "*"; }
  void literal_xml(const Expr& expr);
  void filter(const Expr& expr);
  std::uint32_t with_name(const std::string& name, const Expr& at);
  Ref dynamic_ref(const Expr& expr);
  void add_members(const std::vector<AbcTrait>& traits, bool on_this, bool may_initialize);
  bool owns(const std::vector<AbcTrait>& traits) const;
  void find_context();
  void build_open_set();
  std::uint32_t namespace_set(const std::vector<std::uint32_t>& spaces);
  Type primitive_or(const std::string& name, std::uint32_t multiname) const;
  Type type_from_multiname(std::uint32_t index) const;
  std::uint32_t top_level_type(const std::string& name, std::size_t line, std::size_t column);
  std::uint32_t vector_name(const TypeRef& element, std::size_t line, std::size_t column);
  std::uint32_t element_name(const TypeRef& type, std::size_t line, std::size_t column);
  std::uint32_t top_level_type_or_primitive(const std::string& name, std::size_t line, std::size_t column);
  Type type_from_ref(const TypeRef& type, std::size_t line, std::size_t column);
  void check_literal(const Type& type, const Expr& given) const;
  void check_call(std::uint32_t method, const Expr& call) const;
  void coerce(const Type& type);
  void default_value(const Type& type);
  std::string parameter_type_name(std::uint32_t index) const;
  static std::string written_type_name(const TypeRef& type);
  bool same_default(const Expr& written, const AbcOptionalValue& option) const;
  void bind_parameters(const as3::Source& source);
  void declare_locals(const as3::Source& source);
  static bool calls_super(const as3::Source& source);
  bool shadowed(const std::string& name) const;
  std::optional<std::uint32_t> package_member(const Expr& expr) const;
  Ref resolve(const Expr& expr);
  bool is_variable(const std::string& name) const;
  const Expr& written_name(const std::string& text, const Expr& at, const Expr* object);
  Ref qualified_path(const Expr& expr);
  Ref runtime_ref(const Expr* object, const std::string& space, const Expr& at);
  static Ref member_ref(const Member& member, const Expr& at);
  void base(const Ref& ref, bool write_only);
  void duplicate_base(const Ref& ref);
  void load(const Ref& ref);
  void finish(const Ref& ref, const Expr& at, bool want);
  void assign(const Expr& expr, bool want);
  void step(const Expr& expr, bool want);
  void short_circuit(const std::string& operation, const Expr& right);
  void push_byte(int number);
  void push_number(double number, bool integral);
  std::uint32_t arguments(const Expr& call);
  void call_named(const Expr& expr, std::uint32_t name, bool want);
  bool conversion(const Expr& expr, const std::string& name);
  void invoke_value(const Expr& expr, bool want);
  void call(const Expr& expr, bool want);
  void apply_vector(const Expr& expr);
  void construct(const Expr& expr);
  void unary(const Expr& expr);
  void value(const Expr& expr);
  void effect(const Expr& expr);
  void loop_body(const Stmt& body, int brk, int cont, const std::string& label);
  void statement(const Stmt& stmt);
  bool finishing() const;
  void run_finally(std::size_t index);
  void run_finallies(std::size_t depth);
  void leave(const Stmt& stmt);
  std::uint32_t catch_type(const as3::CatchClause& clause);
  void add_handlers(const std::vector<Range>& ranges, std::size_t target, std::uint32_t type);
  std::uint32_t enter_handler();
  void unwind(std::size_t depth);
  void default_namespace(const Stmt& stmt);
  void within(const Stmt& stmt);
  void protect(const Stmt& stmt);
  void leave_method(const Stmt& stmt);
  void plain_statement(const Stmt& stmt);
  void conditional(const Stmt& stmt);
  void counted_loop(const Stmt& stmt);
  void enumeration(const Stmt& stmt);
  void choice(const Stmt& stmt);

  AbcFile& file_;
  std::uint32_t method_;
  std::uint32_t body_;
  std::size_t class_index_{std::numeric_limits<std::size_t>::max()};
  bool is_constructor_{false};
  bool instance_{false};
  bool initializer_{false};
  bool uses_arguments_{false};
  bool uses_dxns_{false};
  std::uint32_t open_set_{0};
  std::uint32_t next_reg_{1};
  std::uint32_t arguments_reg_{0};
  std::set<std::string> known_;
  std::map<std::string, Member> members_;
  std::map<std::string, Local> locals_;
  std::map<std::string, Captured> scoped_;
  std::vector<AbcTrait> activation_traits_;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> captured_parameters_;
  std::uint32_t activation_reg_{0};
  bool nested_{false};
  bool outer_dynamic_{false};
  std::map<std::string, Captured> outer_;
  std::vector<std::uint32_t> with_;
  std::map<std::string, std::uint32_t> imports_;
  std::set<std::string> wildcards_;
  std::deque<Expr> written_;
  std::vector<std::string> local_order_;
  std::vector<std::uint8_t> code_;
  std::vector<std::size_t> labels_;
  std::vector<std::pair<std::size_t, int>> fixups_;
  std::vector<Loop> loops_;
  std::vector<Guard> guards_;
  std::vector<AbcException> exceptions_;
};

bool declares(const AbcFile& file, const std::vector<AbcTrait>& traits, const std::string& name,
              AbcTraitKind kind);
bool inherits(const AbcFile& file, std::size_t class_index, const std::string& name, AbcTraitKind kind);
void compile_parsed(AbcFile& file, std::uint32_t method_index, const as3::Source& source);
std::optional<std::uint32_t> declare_member(AbcFile& edited, std::uint32_t class_index, const as3::Source& parsed);
void build_class(AbcFile& file, const as3::ClassSource& declared);
bool implements(const AbcFile& file, const AbcInstanceInfo& type, std::uint32_t wanted, std::size_t depth);
void remove_member(AbcFile& file, std::uint32_t class_index, std::string_view written);
void rename_member(AbcFile& file, std::uint32_t class_index, std::string_view written, const std::string& renamed);
void replace_member(AbcFile& file, std::uint32_t class_index, const as3::Source& parsed);
void add_interface_member(AbcFile& file, std::uint32_t class_index, const as3::Source& parsed);
void build_interface(AbcFile& file, const as3::ClassSource& declared);

}  // namespace fo4::abc::as3
