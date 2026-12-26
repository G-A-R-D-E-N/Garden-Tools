#include "compile_as3_internal.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <utility>

namespace fo4::abc::as3 {

namespace {

constexpr std::size_t kMaxSourceBytes = 1u << 20;
constexpr int kMaxNesting = 200;

enum class TokenKind { Name, Number, String, Regex, Xml, Hole, Punct, End };

struct Token {
  TokenKind kind{TokenKind::End};
  std::string text;
  std::string flags;
  double number{0.0};
  bool integral{false};
  bool newline_before{false};
  bool spaced{false};
  std::size_t line{1};
  std::size_t column{1};
  std::vector<Token> parts;
};

constexpr std::array<std::string_view, 55> kPunctuators = {
    ">>>=", "===", "!==", ">>>", "<<=", ">>=", "...", "&&=", "||=", "==", "!=", "<=", ">=", "&&",
    "||",   "++",  "--",  "<<",  ">>",  "+=",  "-=",  "*=",  "/=",  "%=", "&=", "|=", "^=", "::",
    "..",   ".<",  "{",   "}",   "(",   ")",   "[",   "]",   ";",   ",",  "<",  ">",  "+",  "-",
    "*",    "/",   "%",   "&",   "|",   "^",   "!",   "~",   "?",   ":",  "=",  ".",  "@",
};

bool name_start(char c) {
  const auto byte = static_cast<unsigned char>(c);
  return std::isalpha(byte) != 0 || c == '_' || c == '$' || byte >= 0x80;
}

bool name_part(char c) {
  return name_start(c) || std::isdigit(static_cast<unsigned char>(c)) != 0;
}

void append_utf8(std::string& out, std::uint32_t code) {
  if (code < 0x80) {
    out += static_cast<char>(code);
  } else if (code < 0x800) {
    out += static_cast<char>(0xC0 | (code >> 6));
    out += static_cast<char>(0x80 | (code & 0x3F));
  } else if (code >= 0x10000) {
    out += static_cast<char>(0xF0 | (code >> 18));
    out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (code & 0x3F));
  } else {
    out += static_cast<char>(0xE0 | (code >> 12));
    out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (code & 0x3F));
  }
}

class Lexer {
 public:
  explicit Lexer(std::string_view text) : text_(text) {}

  std::vector<Token> run() {
    std::vector<Token> tokens;
    for (;;) {
      tokens.push_back(lex(tokens));
      if (tokens.back().kind == TokenKind::End)
        return tokens;
    }
  }

 private:
  Token lex(const std::vector<Token>& tokens) {
    Token token;
    const std::size_t before = pos_;
    token.newline_before = skip_blank();
    token.spaced = pos_ != before;
    token.line = line_;
    token.column = pos_ - line_start_ + 1;
    if (pos_ >= text_.size())
      return token;
    const char c = text_[pos_];
    if (name_start(c)) {
      const std::size_t begin = pos_;
      while (pos_ < text_.size() && name_part(text_[pos_]))
        ++pos_;
      token.kind = TokenKind::Name;
      token.text = std::string(text_.substr(begin, pos_ - begin));
    } else if (std::isdigit(static_cast<unsigned char>(c)) != 0 ||
               (c == '.' && std::isdigit(static_cast<unsigned char>(peek(1))) != 0)) {
      number(token);
    } else if (c == '"' || c == '\'') {
      string(token);
    } else if (c == '/' && regex_may_start(tokens)) {
      regex(token);
    } else if (c == '<' && (name_start(peek(1)) || peek(1) == '>' || peek(1) == '{') && regex_may_start(tokens)) {
      xml(token);
    } else {
      punct(token);
    }
    return token;
  }

  void keep(std::string& literal, std::size_t length) {
    for (std::size_t i = 0; i < length && pos_ < text_.size(); ++i) {
      const char c = text_[pos_++];
      literal += c;
      if (c == '\n')
        newline();
    }
  }

  void keep_through(std::string& literal, std::string_view terminator) {
    const std::size_t end = text_.find(terminator, pos_);
    if (end == std::string_view::npos)
      fail("this XML is never closed");
    keep(literal, end + terminator.size() - pos_);
  }

  void flush_literal(Token& token, std::string& literal) {
    if (literal.empty())
      return;
    Token piece;
    piece.kind = TokenKind::String;
    piece.line = token.line;
    piece.column = token.column;
    piece.text = std::move(literal);
    token.parts.push_back(std::move(piece));
    literal.clear();
  }

  void hole(Token& token, std::string& literal, const char* mode) {
    flush_literal(token, literal);
    Token piece;
    piece.kind = TokenKind::Hole;
    piece.text = mode;
    piece.line = line_;
    piece.column = pos_ - line_start_ + 1;
    ++pos_;
    int braces = 0;
    for (;;) {
      Token inner = lex(piece.parts);
      if (inner.kind == TokenKind::End)
        fail("a '{' inside this XML is never closed");
      if (inner.kind == TokenKind::Punct && inner.text == "{")
        ++braces;
      if (inner.kind == TokenKind::Punct && inner.text == "}" && braces-- == 0) {
        Token end;
        end.line = inner.line;
        end.column = inner.column;
        piece.parts.push_back(std::move(end));
        break;
      }
      piece.parts.push_back(std::move(inner));
    }
    token.parts.push_back(std::move(piece));
  }

  bool tag(Token& token, std::string& literal) {
    const bool closing = peek(1) == '/';
    keep(literal, closing ? 2 : 1);
    char quote = '\0';
    char last = '\0';
    while (pos_ < text_.size()) {
      const char c = text_[pos_];
      if (quote != '\0') {
        if (c == quote)
          quote = '\0';
        keep(literal, 1);
      } else if (c == '{') {
        if (last == '=') {
          literal += '"';
          hole(token, literal, "attr");
          literal += '"';
        } else {
          hole(token, literal, "raw");
        }
        last = '}';
      } else if (c == '/' && peek(1) == '>') {
        keep(literal, 2);
        return false;
      } else if (c == '>') {
        keep(literal, 1);
        return !closing;
      } else {
        if (c == '"' || c == '\'')
          quote = c;
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n')
          last = c;
        keep(literal, 1);
      }
    }
    fail("this XML tag is never closed");
  }

  void xml(Token& token) {
    if (++xml_depth_ > kMaxNesting)
      fail("this XML is nested too deeply");
    token.kind = TokenKind::Xml;
    std::string literal;
    const bool list = text_.substr(pos_).starts_with("<>");
    token.text = list ? "XMLList" : "XML";
    int open = 0;
    if (list) {
      pos_ += 2;
      open = 1;
    }
    do {
      if (pos_ >= text_.size())
        fail("this XML is never closed");
      const std::string_view rest = text_.substr(pos_);
      if (list && open == 1 && rest.starts_with("</>")) {
        pos_ += 3;
        open = 0;
      } else if (rest.starts_with("<!--")) {
        keep_through(literal, "-->");
      } else if (rest.starts_with("<![CDATA[")) {
        keep_through(literal, "]]>");
      } else if (rest.starts_with("<?")) {
        keep_through(literal, "?>");
      } else if (rest.starts_with("</")) {
        tag(token, literal);
        --open;
      } else if (rest.front() == '<') {
        if (tag(token, literal))
          ++open;
      } else if (rest.front() == '{') {
        hole(token, literal, "elem");
      } else {
        keep(literal, 1);
      }
    } while (open > 0);
    flush_literal(token, literal);
    --xml_depth_;
  }

  static bool regex_may_start(const std::vector<Token>& tokens) {
    if (tokens.empty())
      return true;
    const Token& last = tokens.back();
    if (last.kind == TokenKind::Punct) {
      return last.text != ")" && last.text != "]" && last.text != "}" && last.text != "++" && last.text != "--";
    }
    return last.kind == TokenKind::Name && (last.text == "return" || last.text == "typeof" || last.text == "case" ||
                                            last.text == "throw" || last.text == "delete" || last.text == "in" ||
                                            last.text == "void" || last.text == "else" || last.text == "do");
  }

  void regex(Token& token) {
    token.kind = TokenKind::Regex;
    ++pos_;
    bool in_class = false;
    for (;;) {
      if (pos_ >= text_.size() || text_[pos_] == '\n' || text_[pos_] == '\r') {
        throw Failure{token.line, token.column, "this regular expression is not closed"};
      }
      const char c = text_[pos_++];
      if (c == '/' && !in_class)
        break;
      token.text += c;
      if (c == '\\' && pos_ < text_.size() && text_[pos_] != '\n' && text_[pos_] != '\r') {
        token.text += text_[pos_++];
      } else if (c == '[') {
        in_class = true;
      } else if (c == ']') {
        in_class = false;
      }
    }
    while (pos_ < text_.size() && name_part(text_[pos_]))
      token.flags += text_[pos_++];
  }

  char peek(std::size_t ahead) const { return pos_ + ahead < text_.size() ? text_[pos_ + ahead] : '\0'; }

  [[noreturn]] void fail(const std::string& message) const { throw Failure{line_, pos_ - line_start_ + 1, message}; }

  void newline() {
    ++line_;
    line_start_ = pos_;
  }

  bool skip_blank() {
    bool crossed = false;
    while (pos_ < text_.size()) {
      const char c = text_[pos_];
      if (c == '\n') {
        ++pos_;
        newline();
        crossed = true;
      } else if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
        ++pos_;
      } else if (c == '/' && peek(1) == '/') {
        while (pos_ < text_.size() && text_[pos_] != '\n')
          ++pos_;
      } else if (c == '/' && peek(1) == '*') {
        const std::size_t end = text_.find("*/", pos_ + 2);
        if (end == std::string_view::npos)
          fail("this comment is never closed");
        if (text_.substr(pos_, end - pos_).find("refused:") != std::string_view::npos) {
          fail("the decompiler could not recover this code; write it before compiling");
        }
        while (pos_ < end + 2) {
          if (text_[pos_++] == '\n') {
            newline();
            crossed = true;
          }
        }
      } else {
        break;
      }
    }
    return crossed;
  }

  void number(Token& token) {
    token.kind = TokenKind::Number;
    const std::size_t begin = pos_;
    if (text_[pos_] == '0' && (peek(1) == 'x' || peek(1) == 'X')) {
      pos_ += 2;
      std::uint64_t value = 0;
      const auto* first = text_.data() + pos_;
      const auto result = std::from_chars(first, text_.data() + text_.size(), value, 16);
      if (result.ec != std::errc{} || result.ptr == first)
        fail("this hexadecimal number is not valid");
      pos_ += static_cast<std::size_t>(result.ptr - first);
      token.number = static_cast<double>(value);
      token.integral = value <= 0xFFFFFFFFull;
    } else {
      bool integral = true;
      if (text_[pos_] == '0' && std::isdigit(static_cast<unsigned char>(peek(1))) != 0) {
        fail("a number cannot start with 0; octal is not supported");
      }
      while (std::isdigit(static_cast<unsigned char>(peek(0))) != 0)
        ++pos_;
      const auto digit = [this](std::size_t ahead) {
        return std::isdigit(static_cast<unsigned char>(peek(ahead))) != 0;
      };
      const bool exponent =
          (peek(1) == 'e' || peek(1) == 'E') && (digit(2) || ((peek(2) == '+' || peek(2) == '-') && digit(3)));
      if (peek(0) == '.' && (digit(1) || exponent)) {
        integral = false;
        ++pos_;
        while (std::isdigit(static_cast<unsigned char>(peek(0))) != 0)
          ++pos_;
      }
      if (peek(0) == 'e' || peek(0) == 'E') {
        integral = false;
        ++pos_;
        if (peek(0) == '+' || peek(0) == '-')
          ++pos_;
        if (std::isdigit(static_cast<unsigned char>(peek(0))) == 0)
          fail("this number has no exponent");
        while (std::isdigit(static_cast<unsigned char>(peek(0))) != 0)
          ++pos_;
      }
      const std::string digits(text_.substr(begin, pos_ - begin));
      token.number = std::strtod(digits.c_str(), nullptr);
      token.integral = integral && token.number <= 4294967295.0;
    }
    if (name_part(peek(0)))
      fail("a name cannot start with a digit");
  }

  std::uint32_t hex(std::size_t digits) {
    if (pos_ + digits > text_.size())
      fail("this escape is too short");
    std::uint32_t value = 0;
    const auto* first = text_.data() + pos_;
    const auto result = std::from_chars(first, first + digits, value, 16);
    if (result.ec != std::errc{} || result.ptr != first + digits)
      fail("this escape is not hexadecimal");
    pos_ += digits;
    return value;
  }

  void string(Token& token) {
    token.kind = TokenKind::String;
    const char quote = text_[pos_++];
    for (;;) {
      if (pos_ >= text_.size() || text_[pos_] == '\n' || text_[pos_] == '\r') {
        fail("this string is never closed");
      }
      const char c = text_[pos_++];
      if (c == quote)
        return;
      if (c != '\\') {
        token.text += c;
        continue;
      }
      if (pos_ >= text_.size())
        fail("this string is never closed");
      const char escape = text_[pos_++];
      switch (escape) {
      case 'n':
        token.text += '\n';
        break;
      case 'r':
        token.text += '\r';
        break;
      case 't':
        token.text += '\t';
        break;
      case 'b':
        token.text += '\b';
        break;
      case 'f':
        token.text += '\f';
        break;
      case 'v':
        token.text += '\v';
        break;
      case '0':
        token.text += '\0';
        break;
      case '\n':
      case '\r':
        fail("a string cannot continue onto the next line");
      case 'x': {
        const std::uint32_t value = hex(2);
        append_utf8(token.text, value);
        break;
      }
      case 'u': {
        std::uint32_t value = hex(4);
        if (value >= 0xD800 && value <= 0xDBFF && peek(0) == '\\' && peek(1) == 'u') {
          pos_ += 2;
          const std::uint32_t low = hex(4);
          if (low < 0xDC00 || low > 0xDFFF)
            fail("this surrogate pair is not complete");
          value = 0x10000 + ((value - 0xD800) << 10) + (low - 0xDC00);
        } else if (value >= 0xD800 && value <= 0xDFFF) {
          fail("half of a surrogate pair cannot be stored; write both halves");
        }
        append_utf8(token.text, value);
        break;
      }
      default:
        token.text += escape;
        break;
      }
    }
  }

  void punct(Token& token) {
    token.kind = TokenKind::Punct;
    for (const std::string_view candidate : kPunctuators) {
      if (text_.substr(pos_).starts_with(candidate)) {
        token.text = std::string(candidate);
        pos_ += candidate.size();
        return;
      }
    }
    fail("this character is not part of ActionScript");
  }

  std::string_view text_;
  std::size_t pos_{0};
  std::size_t line_{1};
  std::size_t line_start_{0};
  int xml_depth_{0};
};

int precedence(const Token& token, bool allow_in) {
  const std::string& op = token.text;
  if (token.kind == TokenKind::Name) {
    if (op == "is" || op == "as" || op == "instanceof" || (op == "in" && allow_in))
      return 7;
    return 0;
  }
  if (token.kind != TokenKind::Punct)
    return 0;
  if (op == "||")
    return 1;
  if (op == "&&")
    return 2;
  if (op == "|")
    return 3;
  if (op == "^")
    return 4;
  if (op == "&")
    return 5;
  if (op == "==" || op == "!=" || op == "===" || op == "!==")
    return 6;
  if (op == "<" || op == ">" || op == "<=" || op == ">=")
    return 7;
  if (op == "<<" || op == ">>" || op == ">>>")
    return 8;
  if (op == "+" || op == "-")
    return 9;
  if (op == "*" || op == "/" || op == "%")
    return 10;
  return 0;
}

bool is_assignment(const std::string& op) {
  static constexpr std::array<std::string_view, 14> kOps = {
      "=", "+=", "-=", "*=", "/=", "%=", "<<=", ">>=", ">>>=", "&=", "|=", "^=", "&&=", "||=",
  };
  return std::find(kOps.begin(), kOps.end(), op) != kOps.end();
}

bool reserved(const std::string& word) {
  static constexpr std::array<std::string_view, 29> kWords = {
      "var",    "const",    "if",     "else",  "while", "do",    "for",        "switch", "case",     "default",
      "break",  "continue", "return", "throw", "try",   "catch", "finally",    "with",   "function", "new",
      "delete", "typeof",   "void",   "in",    "is",    "as",    "instanceof", "class",  "import",
  };
  return std::find(kWords.begin(), kWords.end(), word) != kWords.end();
}

void refuse_namespace_sets(const std::vector<Token>& tokens) {
  for (std::size_t i = 0; i < tokens.size(); ++i) {
    if (tokens[i].text != "::")
      continue;
    std::size_t first = i;
    while (first > 0 && !tokens[first].spaced &&
           (tokens[first - 1].kind == TokenKind::Name || tokens[first - 1].text == ".")) {
      --first;
    }
    if (first > 0 && tokens[first - 1].text == "|" && !tokens[first].spaced && !tokens[first - 1].spaced) {
      throw Failure{tokens[first].line, tokens[first].column,
                    "this is a namespace set from the decompiler; write the plain name"};
    }
  }
}

class Parser {
 public:
  explicit Parser(std::vector<Token> tokens) : tokens_(std::move(tokens)) {}

  Expr only_expression() {
    Expr result = expression(true);
    if (peek().kind != TokenKind::End)
      fail("expected '}'");
    return result;
  }

  Source run() {
    Source source;
    if (starts_declaration() && !starts_body_with_function()) {
      declaration(source);
      if (peek().kind != TokenKind::End)
        fail("only one function can be compiled at a time");
    } else {
      while (peek().kind != TokenKind::End)
        source.body.push_back(statement());
    }
    return source;
  }

  Source member_declaration() {
    Source source = one_member();
    if (peek().kind != TokenKind::End)
      fail("only one member can be added at a time");
    return source;
  }

  ClassSource class_declaration() {
    ClassSource out;
    const bool packaged = accept("package");
    if (packaged) {
      while (!accept("{")) {
        out.package += name();
        if (accept("."))
          out.package += ".";
        else if (!is("{"))
          fail("expected '{'");
      }
    }
    while (accept("import")) {
      out.imports.push_back(type(true));
      accept(";");
    }
    while (peek().kind == TokenKind::Name && !is("class") && !is("interface"))
      out.modifiers.push_back(next().text);
    out.is_interface = accept("interface");
    if (!out.is_interface && !accept("class"))
      fail("expected 'class' or 'interface'");
    out.name = name();
    while (accept(".")) {
      out.package += (out.package.empty() ? "" : ".") + out.name;
      out.name = name();
    }
    if (!out.is_interface && accept("extends"))
      out.base = type();
    if (accept(out.is_interface ? "extends" : "implements")) {
      do
        out.interfaces.push_back(type());
      while (accept(","));
    }
    expect("{");
    while (!accept("}")) {
      if (accept(";"))
        continue;
      if (peek().kind == TokenKind::End)
        fail("expected '}'");
      out.members.push_back(one_member());
      out.members.back().imports = out.imports;
    }
    if (packaged)
      expect("}");
    if (peek().kind != TokenKind::End)
      fail("only one class can be added at a time");
    return out;
  }

  Source one_member() {
    Source source;
    while (peek().kind == TokenKind::Name && !is("function") && !is("var") && !is("const")) {
      source.modifiers.push_back(next().text);
    }
    if (is("function")) {
      declaration(source);
    } else {
      VarDecl field;
      field.line = peek().line;
      field.column = peek().column;
      field.is_const = is("const");
      if (!accept("var") && !accept("const"))
        fail("expected 'function', 'var' or 'const'");
      field.name = name();
      if (accept(":"))
        field.type = type();
      if (accept("="))
        field.init = assignment(true);
      accept(";");
      source.field = std::move(field);
    }
    return source;
  }

 private:
  struct Depth {
    explicit Depth(Parser& parser) : parser_(parser) {
      if (++parser_.depth_ > kMaxNesting)
        parser_.fail("this code is nested too deeply");
    }
    ~Depth() { --parser_.depth_; }
    Parser& parser_;
  };

  const Token& peek(std::size_t ahead = 0) const { return tokens_[std::min(pos_ + ahead, tokens_.size() - 1)]; }

  Token next() {
    Token token = peek();
    if (pos_ + 1 < tokens_.size())
      ++pos_;
    return token;
  }

  [[noreturn]] void fail(const std::string& message) const { throw Failure{peek().line, peek().column, message}; }

  bool is(std::string_view text) const {
    return (peek().kind == TokenKind::Punct || peek().kind == TokenKind::Name) && peek().text == text;
  }

  bool accept(std::string_view text) {
    if (!is(text))
      return false;
    next();
    return true;
  }

  void expect(std::string_view text) {
    if (!accept(text))
      fail("expected '" + std::string(text) + "'");
  }

  std::string name() {
    if (peek().kind != TokenKind::Name || reserved(peek().text))
      fail("expected a name");
    return next().text;
  }

  bool starts_declaration() const {
    for (std::size_t i = 0; i < tokens_.size(); ++i) {
      const Token& token = tokens_[i];
      if (token.kind != TokenKind::Name)
        return false;
      if (token.text == "function")
        return true;
      if (reserved(token.text))
        return false;
    }
    return false;
  }

  bool starts_body_with_function() const {
    if (tokens_.front().text != "function")
      return false;
    std::size_t at = 0;
    const auto skip = [this, &at](std::string_view open, std::string_view close) {
      while (at < tokens_.size() - 1 && tokens_[at].text != open)
        ++at;
      int depth = 0;
      for (; at < tokens_.size() - 1; ++at) {
        if (tokens_[at].kind != TokenKind::Punct)
          continue;
        if (tokens_[at].text == open)
          ++depth;
        if (tokens_[at].text == close && --depth == 0)
          return;
      }
    };
    skip("(", ")");
    skip("{", "}");
    return at + 1 < tokens_.size() && tokens_[at + 1].kind != TokenKind::End;
  }

  void declaration(Source& source) {
    while (!accept("function"))
      source.modifiers.push_back(next().text);
    while (peek().kind != TokenKind::End && !is("("))
      source.words.push_back(next().text);
    signature_and_body(source);
  }

  void signature_and_body(Source& source) {
    const Depth depth(*this);
    Signature signature;
    expect("(");
    while (!accept(")")) {
      if (accept("...")) {
        signature.rest = name();
        if (accept(":"))
          type();
        if (!is(")"))
          fail("the rest parameter must be the last parameter");
      } else {
        signature.names.push_back(name());
        signature.types.push_back(accept(":") ? std::optional<TypeRef>(type()) : std::nullopt);
        signature.defaults.push_back(accept("=") ? std::optional<Expr>(assignment(true)) : std::nullopt);
      }
      if (!is(")"))
        expect(",");
    }
    if (accept(":"))
      signature.result = type();
    if (!is("{") && (is(";") || peek().kind == TokenKind::End)) {
      accept(";");
      source.bodiless = true;
      source.signature = std::move(signature);
      return;
    }
    expect("{");
    while (!accept("}")) {
      if (peek().kind == TokenKind::End)
        fail("expected '}'");
      source.body.push_back(statement());
    }
    source.signature = std::move(signature);
  }

  TypeRef type(bool wildcard = false) {
    TypeRef type;
    if (accept("*"))
      return type;
    if (accept("void")) {
      type.name = "void";
      return type;
    }
    type.name = name();
    while (accept(".")) {
      type.package += (type.package.empty() ? "" : ".") + type.name;
      type.qualified = true;
      if (wildcard && accept("*")) {
        type.name = "*";
        return type;
      }
      type.name = name();
    }
    if (accept("::")) {
      type.package += (type.package.empty() ? "" : ".") + type.name;
      type.name = name();
      type.qualified = true;
    }
    if (type.name == "Vector" && (accept(".<") || accept("<")))
      type.params.push_back(element_type());
    return type;
  }

  TypeRef element_type() {
    const Depth depth(*this);
    TypeRef element = type();
    close_angle();
    return element;
  }

  void close_angle() {
    if (peek().kind != TokenKind::Punct || peek().text.front() != '>')
      fail("expected '>'");
    if (peek().text.size() == 1) {
      next();
    } else {
      tokens_[pos_].text.erase(0, 1);
    }
  }

  void end_statement() {
    if (accept(";"))
      return;
    if (is("}") || peek().kind == TokenKind::End || peek().newline_before)
      return;
    fail("expected ';'");
  }

  Stmt block() {
    Stmt stmt = make(StmtKind::Block);
    expect("{");
    while (!accept("}")) {
      if (peek().kind == TokenKind::End)
        fail("expected '}'");
      stmt.body.push_back(statement());
    }
    return stmt;
  }

  Stmt make(StmtKind kind) const {
    Stmt stmt;
    stmt.kind = kind;
    stmt.line = peek().line;
    stmt.column = peek().column;
    return stmt;
  }

  Expr condition() {
    expect("(");
    Expr value = expression(true);
    expect(")");
    return value;
  }

  VarDecl variable(bool allow_in) {
    VarDecl decl;
    decl.line = peek().line;
    decl.column = peek().column;
    decl.name = name();
    if (accept(":"))
      decl.type = type();
    if (accept("="))
      decl.init = assignment(allow_in);
    return decl;
  }

  Stmt statement() {
    const Depth depth(*this);
    if (is("{"))
      return block();
    Stmt stmt = make(StmtKind::Expression);
    if (accept(";")) {
      stmt.kind = StmtKind::Empty;
      return stmt;
    }
    if (peek().kind == TokenKind::Name && !reserved(peek().text) && peek(1).kind == TokenKind::Punct &&
        peek(1).text == ":") {
      const std::string label = next().text;
      next();
      Stmt inner = statement();
      if (!inner.label.empty())
        fail("a statement can have only one label");
      inner.label = label;
      return inner;
    }
    if (is("function") && peek(1).kind == TokenKind::Name) {
      const Token at = next();
      Stmt fn_stmt;
      fn_stmt.kind = StmtKind::Function;
      fn_stmt.line = at.line;
      fn_stmt.column = at.column;
      VarDecl decl;
      decl.line = at.line;
      decl.column = at.column;
      decl.name = name();
      Expr value = node(ExprKind::Function, at);
      value.function = std::make_shared<Source>();
      signature_and_body(*value.function);
      decl.init = std::move(value);
      fn_stmt.vars.push_back(std::move(decl));
      return fn_stmt;
    }
    if (is("class"))
      fail("'class' is not supported inside a method yet");
    if (accept("with")) {
      stmt.kind = StmtKind::With;
      stmt.exprs.push_back(condition());
      stmt.body.push_back(statement());
    } else if (is("var") || is("const")) {
      const bool fixed = next().text == "const";
      stmt.kind = StmtKind::Var;
      do {
        stmt.vars.push_back(variable(true));
        stmt.vars.back().is_const = fixed;
      } while (accept(","));
      end_statement();
    } else if (is("default") && peek(1).text == "xml") {
      next();
      next();
      expect("namespace");
      expect("=");
      stmt.kind = StmtKind::Dxns;
      stmt.exprs.push_back(expression(true));
      end_statement();
    } else if (accept("try")) {
      protection(stmt);
    } else if (accept("import")) {
      stmt.kind = StmtKind::Import;
      stmt.imported = type(true);
      end_statement();
    } else if (accept("if")) {
      stmt.kind = StmtKind::If;
      stmt.exprs.push_back(condition());
      stmt.body.push_back(statement());
      if (accept("else"))
        stmt.body.push_back(statement());
    } else if (accept("while")) {
      stmt.kind = StmtKind::While;
      stmt.exprs.push_back(condition());
      stmt.body.push_back(statement());
    } else if (accept("do")) {
      stmt.kind = StmtKind::DoWhile;
      stmt.body.push_back(statement());
      expect("while");
      stmt.exprs.push_back(condition());
      accept(";");
    } else if (accept("for")) {
      loop(stmt);
    } else if (accept("switch")) {
      cases(stmt);
    } else if (accept("break")) {
      stmt.kind = StmtKind::Break;
      jump_target(stmt);
    } else if (accept("continue")) {
      stmt.kind = StmtKind::Continue;
      jump_target(stmt);
    } else if (accept("return")) {
      stmt.kind = StmtKind::Return;
      if (!is(";") && !is("}") && peek().kind != TokenKind::End && !peek().newline_before) {
        stmt.exprs.push_back(expression(true));
      }
      end_statement();
    } else if (accept("throw")) {
      stmt.kind = StmtKind::Throw;
      stmt.exprs.push_back(expression(true));
      end_statement();
    } else {
      stmt.exprs.push_back(expression(true));
      end_statement();
    }
    return stmt;
  }

  void jump_target(Stmt& stmt) {
    if (peek().kind == TokenKind::Name && !reserved(peek().text) && !peek().newline_before)
      stmt.target = next().text;
    end_statement();
  }

  void protection(Stmt& stmt) {
    stmt.kind = StmtKind::Try;
    stmt.body.push_back(block());
    while (is("catch")) {
      CatchClause clause;
      clause.line = peek().line;
      clause.column = peek().column;
      next();
      expect("(");
      clause.name = name();
      if (accept(":"))
        clause.type = type();
      expect(")");
      clause.body = std::move(block().body);
      stmt.catches.push_back(std::move(clause));
    }
    if (accept("finally")) {
      stmt.has_finally = true;
      stmt.body.push_back(block());
    }
    if (stmt.catches.empty() && !stmt.has_finally)
      fail("try needs a catch or a finally");
  }

  void loop(Stmt& stmt) {
    stmt.each = accept("each");
    expect("(");
    Stmt init = make(StmtKind::Empty);
    if (accept("var")) {
      init.kind = StmtKind::Var;
      init.vars.push_back(variable(false));
      while (accept(","))
        init.vars.push_back(variable(false));
    } else if (!is(";")) {
      init.kind = StmtKind::Expression;
      init.exprs.push_back(expression(false));
    }
    if (accept("in")) {
      stmt.kind = StmtKind::ForIn;
      if (init.kind == StmtKind::Empty ||
          (init.kind == StmtKind::Var && (init.vars.size() != 1 || init.vars[0].init))) {
        fail("for-in needs exactly one variable without a value");
      }
      stmt.exprs.push_back(expression(true));
      expect(")");
      stmt.body.push_back(std::move(init));
      stmt.body.push_back(statement());
      return;
    }
    if (stmt.each)
      fail("for each needs 'in'");
    stmt.kind = StmtKind::For;
    expect(";");
    if (!is(";"))
      stmt.condition = expression(true);
    expect(";");
    if (!is(")"))
      stmt.update = expression(true);
    expect(")");
    stmt.body.push_back(std::move(init));
    stmt.body.push_back(statement());
  }

  void cases(Stmt& stmt) {
    stmt.kind = StmtKind::Switch;
    stmt.exprs.push_back(condition());
    expect("{");
    bool has_default = false;
    while (!accept("}")) {
      SwitchCase one;
      if (accept("case")) {
        one.value = expression(true);
      } else {
        expect("default");
        if (has_default)
          fail("a switch has only one default");
        has_default = true;
      }
      expect(":");
      while (!is("case") && !is("default") && !is("}")) {
        if (peek().kind == TokenKind::End)
          fail("expected '}'");
        one.body.push_back(statement());
      }
      stmt.cases.push_back(std::move(one));
    }
  }

  Expr node(ExprKind kind, const Token& at, std::string text = {}) const {
    Expr expr;
    expr.kind = kind;
    expr.text = std::move(text);
    expr.line = at.line;
    expr.column = at.column;
    return expr;
  }

  Expr expression(bool allow_in) {
    Expr first = assignment(allow_in);
    if (!is(","))
      return first;
    Expr list = node(ExprKind::Comma, peek());
    list.args.push_back(std::move(first));
    while (accept(","))
      list.args.push_back(assignment(allow_in));
    return list;
  }

  Expr assignment(bool allow_in) {
    const Depth depth(*this);
    Expr target = conditional(allow_in);
    if (peek().kind != TokenKind::Punct || !is_assignment(peek().text))
      return target;
    if (target.kind != ExprKind::Name && target.kind != ExprKind::Member && target.kind != ExprKind::Index) {
      fail("this cannot be assigned to");
    }
    const Token op = next();
    Expr result = node(ExprKind::Assign, op, op.text);
    result.args.push_back(std::move(target));
    result.args.push_back(assignment(allow_in));
    return result;
  }

  Expr conditional(bool allow_in) {
    Expr test = binary(1, allow_in);
    if (!is("?"))
      return test;
    Expr result = node(ExprKind::Conditional, next());
    result.args.push_back(std::move(test));
    result.args.push_back(assignment(true));
    expect(":");
    result.args.push_back(assignment(allow_in));
    return result;
  }

  Expr binary(int minimum, bool allow_in) {
    Expr left = unary();
    int length = 0;
    for (;;) {
      const int level = precedence(peek(), allow_in);
      if (level < minimum || level == 0)
        return left;
      if (++length > kMaxNesting * 5)
        fail("this expression is too long");
      const Token op = next();
      Expr result = node(op.text == "&&" || op.text == "||" ? ExprKind::Logical : ExprKind::Binary, op, op.text);
      result.args.push_back(std::move(left));
      result.args.push_back(binary(level + 1, allow_in));
      left = std::move(result);
    }
  }

  Expr unary() {
    const Depth depth(*this);
    if (is("!") || is("-") || is("+") || is("~") || is("typeof") || is("void") || is("delete")) {
      const Token op = next();
      Expr result = node(ExprKind::Unary, op, op.text);
      result.args.push_back(unary());
      return result;
    }
    if (is("++") || is("--")) {
      const Token op = next();
      Expr result = node(ExprKind::Prefix, op, op.text);
      result.args.push_back(unary());
      return result;
    }
    Expr value = postfix(primary());
    if ((is("++") || is("--")) && !peek().newline_before) {
      const Token op = next();
      Expr result = node(ExprKind::Postfix, op, op.text);
      result.args.push_back(std::move(value));
      return result;
    }
    return value;
  }

  void arguments(Expr& call) {
    expect("(");
    while (!accept(")")) {
      call.args.push_back(assignment(true));
      if (!is(")"))
        expect(",");
    }
  }

  std::string attribute_or_any(const std::string& prefix) {
    if (accept("*"))
      return prefix + "*";
    return prefix + name();
  }

  Expr member(Expr object) {
    if (is("(")) {
      Expr result = node(ExprKind::Filter, next());
      result.args.push_back(std::move(object));
      result.args.push_back(expression(true));
      expect(")");
      return result;
    }
    if (accept("@")) {
      if (is("[")) {
        Expr result = node(ExprKind::Index, next(), "@");
        result.args.push_back(std::move(object));
        result.args.push_back(expression(true));
        expect("]");
        return result;
      }
      Expr result = node(ExprKind::Member, peek());
      result.text = attribute_or_any("@");
      result.args.push_back(std::move(object));
      return result;
    }
    if (is("*")) {
      Expr result = node(ExprKind::Member, next(), "*");
      result.args.push_back(std::move(object));
      return result;
    }
    const Token at = peek();
    Expr result = node(ExprKind::Member, at);
    result.text = name();
    if (accept("::")) {
      std::string package;
      if (object.kind == ExprKind::This) {
        result.package = result.text;
        result.text = name();
        result.args.push_back(std::move(object));
        return result;
      }
      const Expr* walk = &object;
      while (walk->kind == ExprKind::Member) {
        if (walk->package)
          fail("only package names can stand before '::'");
        package = walk->text + (package.empty() ? "" : "." + package);
        walk = &walk->args[0];
      }
      if (walk->kind != ExprKind::Name || walk->package)
        fail("only package names can stand before '::'");
      package = walk->text + (package.empty() ? "" : "." + package);
      Expr qualified = node(ExprKind::Name, at, name());
      qualified.package = package + "." + result.text;
      return qualified;
    }
    result.args.push_back(std::move(object));
    return result;
  }

  Expr postfix(Expr value) {
    int length = 0;
    for (;;) {
      if (++length > kMaxNesting * 5)
        fail("this expression is too long");
      if (accept(".")) {
        value = member(std::move(value));
      } else if (accept("..")) {
        Expr result = node(ExprKind::Descendants, peek());
        result.text = attribute_or_any(accept("@") ? "@" : "");
        result.args.push_back(std::move(value));
        value = std::move(result);
      } else if (is("[")) {
        Expr result = node(ExprKind::Index, next());
        result.args.push_back(std::move(value));
        result.args.push_back(expression(true));
        expect("]");
        value = std::move(result);
      } else if (is("(")) {
        Expr result = node(ExprKind::Call, peek());
        result.args.push_back(std::move(value));
        arguments(result);
        value = std::move(result);
      } else {
        return value;
      }
    }
  }

  Expr construction(const Token& at) {
    const Depth depth(*this);
    Expr callee;
    if (is("new")) {
      const Token inner = next();
      callee = construction(inner);
    } else {
      callee = primary();
    }
    int length = 0;
    for (;;) {
      if (++length > kMaxNesting * 5)
        fail("this expression is too long");
      if (accept(".")) {
        callee = member(std::move(callee));
      } else if (is("[")) {
        Expr result = node(ExprKind::Index, next());
        result.args.push_back(std::move(callee));
        result.args.push_back(expression(true));
        expect("]");
        callee = std::move(result);
      } else {
        break;
      }
    }
    Expr result = node(ExprKind::New, at);
    result.args.push_back(std::move(callee));
    if (is("("))
      arguments(result);
    return result;
  }

  Expr primary() {
    const Token token = peek();
    if (token.kind == TokenKind::Number) {
      next();
      Expr result = node(token.integral ? ExprKind::Int : ExprKind::Number, token);
      result.number = token.number;
      return result;
    }
    if (token.kind == TokenKind::String) {
      next();
      return node(ExprKind::String, token, token.text);
    }
    if (token.kind == TokenKind::Xml) {
      next();
      Expr result = node(ExprKind::Xml, token, token.text);
      for (const Token& part : token.parts) {
        if (part.kind == TokenKind::String) {
          result.args.push_back(node(ExprKind::String, part, part.text));
          continue;
        }
        Expr piece = node(ExprKind::Escape, part, part.text);
        Parser inner(part.parts);
        piece.args.push_back(inner.only_expression());
        result.args.push_back(std::move(piece));
      }
      return result;
    }
    if (accept("@"))
      return node(ExprKind::Name, token, attribute_or_any("@"));
    if (accept("(")) {
      Expr value = expression(true);
      expect(")");
      return value;
    }
    if (accept("[")) {
      Expr result = node(ExprKind::Array, token);
      while (!accept("]")) {
        result.args.push_back(assignment(true));
        if (!is("]"))
          expect(",");
      }
      return result;
    }
    if (accept("{")) {
      Expr result = node(ExprKind::Object, token);
      while (!accept("}")) {
        const Token key = next();
        if (key.kind == TokenKind::Number) {
          if (!key.integral)
            fail("write a number used as a property name in quotes");
          result.args.push_back(node(ExprKind::String, key, std::to_string(static_cast<long long>(key.number))));
        } else if (key.kind == TokenKind::Name || key.kind == TokenKind::String) {
          result.args.push_back(node(ExprKind::String, key, key.text));
        } else {
          fail("expected a property name");
        }
        expect(":");
        result.args.push_back(assignment(true));
        if (!is("}"))
          expect(",");
      }
      return result;
    }
    if (accept("new")) {
      if (!accept("<"))
        return construction(token);
      Expr result = node(ExprKind::VectorLiteral, token);
      result.types.push_back(element_type());
      expect("[");
      while (!accept("]")) {
        result.args.push_back(assignment(true));
        if (!is("]"))
          expect(",");
      }
      return result;
    }
    if (token.kind == TokenKind::Regex) {
      next();
      Expr result = node(ExprKind::RegExp, token, token.text);
      result.package = token.flags;
      return result;
    }
    if (token.kind != TokenKind::Name)
      fail("expected a value");
    if (token.text == "Vector" && peek(1).kind == TokenKind::Punct && peek(1).text == ".<") {
      next();
      next();
      Expr result = node(ExprKind::TypeApply, token);
      result.types.push_back(element_type());
      return result;
    }
    if (token.text == "function") {
      next();
      Expr result = node(ExprKind::Function, token);
      if (!is("("))
        result.text = name();
      result.function = std::make_shared<Source>();
      signature_and_body(*result.function);
      return result;
    }
    if (token.text == "true" || token.text == "false" || token.text == "null" || token.text == "undefined" ||
        token.text == "NaN" || token.text == "Infinity") {
      next();
      return node(ExprKind::Constant, token, token.text);
    }
    if (accept("this"))
      return node(ExprKind::This, token);
    if (accept("super"))
      return node(ExprKind::Super, token);
    Expr result = node(ExprKind::Name, token, name());
    if (accept("::")) {
      result.package = result.text;
      result.text = name();
    }
    return result;
  }

  std::vector<Token> tokens_;
  std::size_t pos_{0};
  int depth_{0};
};

}  // namespace

Source parse_source(std::string_view text) {
  if (text.size() > kMaxSourceBytes)
    throw Failure{1, 1, "the source is larger than one megabyte"};
  std::vector<Token> tokens = Lexer(text).run();
  refuse_namespace_sets(tokens);
  return Parser(std::move(tokens)).run();
}

Source parse_member(std::string_view text) {
  if (text.size() > kMaxSourceBytes)
    throw Failure{1, 1, "the source is larger than one megabyte"};
  std::vector<Token> tokens = Lexer(text).run();
  refuse_namespace_sets(tokens);
  return Parser(std::move(tokens)).member_declaration();
}

ClassSource parse_class(std::string_view text) {
  if (text.size() > kMaxSourceBytes)
    throw Failure{1, 1, "the source is larger than one megabyte"};
  std::vector<Token> tokens = Lexer(text).run();
  refuse_namespace_sets(tokens);
  return Parser(std::move(tokens)).class_declaration();
}

}  // namespace fo4::abc::as3
