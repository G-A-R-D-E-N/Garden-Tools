#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::abc::as3 {

struct Failure {
  std::size_t line{0};
  std::size_t column{0};
  std::string message;
};

struct TypeRef {
  std::string package;
  std::string name{"*"};
  bool qualified{false};
  std::vector<TypeRef> params;
};

enum class ExprKind {
  Int, Number, String, Constant, This, Super, Name, Member, Index, Call, New, Array, Object,
  Unary, Prefix, Postfix, Binary, Logical, Conditional, Assign, Comma,
  TypeApply, VectorLiteral, RegExp, Function, Xml, Escape, Descendants, Filter,
};

struct Expr {
  ExprKind kind{ExprKind::Constant};
  std::string text;
  std::optional<std::string> package;
  std::vector<TypeRef> types;
  std::shared_ptr<struct Source> function;
  double number{0.0};
  std::vector<Expr> args;
  std::size_t line{0};
  std::size_t column{0};
};

enum class StmtKind {
  Block, Var, Expression, Return, If, While, DoWhile, For, ForIn, Switch, Break, Continue, Throw,
  Import, Empty, Try, Function, With, Dxns,
};

struct VarDecl {
  std::string name;
  TypeRef type;
  std::optional<Expr> init;
  bool is_const{false};
  std::size_t line{0};
  std::size_t column{0};
};

struct Stmt;

struct SwitchCase {
  std::optional<Expr> value;
  std::vector<Stmt> body;
};

struct CatchClause {
  std::string name;
  TypeRef type;
  std::vector<Stmt> body;
  std::size_t line{0};
  std::size_t column{0};
};

struct Stmt {
  StmtKind kind{StmtKind::Empty};
  std::vector<Expr> exprs;
  std::vector<Stmt> body;
  std::vector<VarDecl> vars;
  std::vector<SwitchCase> cases;
  std::optional<Expr> condition;
  std::optional<Expr> update;
  TypeRef imported;
  bool each{false};
  std::vector<CatchClause> catches;
  bool has_finally{false};
  std::string label;
  std::string target;
  std::size_t line{0};
  std::size_t column{0};
};

struct Signature {
  std::vector<std::string> names;
  std::vector<std::optional<TypeRef>> types;
  std::vector<std::optional<Expr>> defaults;
  std::optional<std::string> rest;
  std::optional<TypeRef> result;
};

struct Source {
  std::vector<TypeRef> imports;
  std::vector<std::string> modifiers;
  std::vector<std::string> words;
  std::optional<VarDecl> field;
  std::optional<Signature> signature;
  std::vector<Stmt> body;
  bool bodiless{false};
};

/* Requires a method body or one whole function declaration; a syntax error throws Failure. */
Source parse_source(std::string_view text);

/* Requires one function or one var or const declaration with its modifiers. */
Source parse_member(std::string_view text);

struct ClassSource {
  std::string package;
  std::string name;
  std::vector<std::string> modifiers;
  std::vector<TypeRef> imports;
  std::optional<TypeRef> base;
  std::vector<TypeRef> interfaces;
  std::vector<Source> members;
  bool is_interface{false};
};

/* Requires one class declaration, optionally inside a package block. */
ClassSource parse_class(std::string_view text);

}  // namespace fo4::abc::as3
