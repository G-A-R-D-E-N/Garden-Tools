#include <fo4/papyrus/diagnostic.hpp>
#include <algorithm>
#include <utility>
#include <fo4/papyrus/parser.hpp>
#include "parser_detail.hpp"
#include <fo4/papyrus/ast.hpp>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::papyrus {
namespace {

bool isLetter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool isDigit(char c) {
    return c >= '0' && c <= '9';
}

bool isLetterOrDigit(char c) {
    return isLetter(c) || isDigit(c);
}

bool isHexDigit(char c) {
    return isDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

}

LexResult Lexer::lex(std::string_view text) {
    DiagnosticBag bag;
    auto tokens = lex(text, bag);
    return LexResult{std::move(tokens), bag.items()};
}

std::vector<Token> Lexer::lex(std::string_view text, DiagnosticBag& diagnostics) {
    return Lexer(text, diagnostics).lexAll();
}

Lexer::Lexer(std::string_view text, DiagnosticBag& diagnostics)
    : text_(text), diagnostics_(diagnostics) {}

std::vector<Token> Lexer::lexAll() {
    std::vector<Token> tokens;
    tokens.reserve(std::max<std::size_t>(16, text_.size() / 4));
    while (true) {
        auto token = next();
        tokens.push_back(std::move(token));
        if (tokens.back().kind == TokenKind::EndOfFile) break;
    }
    return tokens;
}

Token Lexer::next() {
    while (true) {
        skipTrivia();

        const auto start = static_cast<int>(pos_);
        const auto line = line_;
        const auto col = column();

        if (atEnd()) {
            return Token{TokenKind::EndOfFile, "", spanFrom(start, line, col)};
        }

        const auto c = current();

        if (c == '\r' || c == '\n') {
            consumeNewline();
            return Token{TokenKind::Newline, "\n", spanFrom(start, line, col)};
        }

        if (c == '_' || isLetter(c)) return lexWord(start, line, col);

        if (isDigit(c)) return lexNumber(start, line, col);

        if (c == '"') return lexString(start, line, col);

        if (c == '{') return lexDocComment(start, line, col);

        if (auto token = lexOperator(start, line, col)) return *token;
    }
}

void Lexer::skipTrivia() {
    while (!atEnd()) {
        const auto c = current();

        if (c == ' ' || c == '\t') {
            ++pos_;
            continue;
        }

        if (c == ';' && peek() == '/') {
            skipBlockComment();
            continue;
        }

        if (c == ';') {
            while (!atEnd() && current() != '\r' && current() != '\n') ++pos_;
            continue;
        }

        if (c == '\\' && isContinuation()) {
            skipContinuation();
            continue;
        }

        return;
    }
}

bool Lexer::isContinuation() {
    auto i = pos_ + 1;
    while (i < text_.size() && (text_[i] == ' ' || text_[i] == '\t')) ++i;

    if (i < text_.size() && text_[i] == ';' && !(i + 1 < text_.size() && text_[i + 1] == '/')) {
        while (i < text_.size() && text_[i] != '\r' && text_[i] != '\n') ++i;
    }
    return i >= text_.size() || text_[i] == '\r' || text_[i] == '\n';
}

void Lexer::skipContinuation() {
    ++pos_;
    while (!atEnd() && current() != '\r' && current() != '\n') ++pos_;
    if (!atEnd()) consumeNewline();
}

void Lexer::skipBlockComment() {
    const auto start = static_cast<int>(pos_);
    const auto line = line_;
    const auto col = column();
    pos_ += 2;
    while (!atEnd()) {
        if (current() == '/' && peek() == ';') {
            pos_ += 2;
            return;
        }
        if (current() == '\r' || current() == '\n') consumeNewline();
        else ++pos_;
    }
    diagnostics_.report(
        DiagnosticCode::UnterminatedBlockComment,
        "Block comment is never closed; expected '/;'.",
        spanFrom(start, line, col));
}

void Lexer::consumeNewline() {
    if (current() == '\r' && peek() == '\n') pos_ += 2;
    else ++pos_;
    ++line_;
    lineStart_ = pos_;
}

Token Lexer::lexWord(int start, int line, int column) {
    while (!atEnd() && (current() == '_' || isLetterOrDigit(current()))) ++pos_;
    const auto text = std::string(text_.substr(static_cast<std::size_t>(start),
                                               pos_ - static_cast<std::size_t>(start)));
    TokenKind kind;
    const auto kind2 = Keywords::tryGet(text, kind) ? kind : TokenKind::Identifier;
    return Token{kind2, text, spanFrom(start, line, column)};
}

Token Lexer::lexNumber(int start, int line, int column) {
    if (current() == '0' && (peek() == 'x' || peek() == 'X')) {
        pos_ += 2;
        auto digits = 0;
        while (!atEnd() && isHexDigit(current())) {
            ++pos_;
            ++digits;
        }
        const auto hex = std::string(text_.substr(static_cast<std::size_t>(start),
                                                  pos_ - static_cast<std::size_t>(start)));
        if (digits == 0) {
            diagnostics_.report(
                DiagnosticCode::MalformedNumber,
                "Hexadecimal literal has no digits after '0x'.",
                spanFrom(start, line, column));
        }
        return Token{TokenKind::IntLiteral, hex, spanFrom(start, line, column)};
    }

    while (!atEnd() && isDigit(current())) ++pos_;

    auto isFloat = false;

    if (current() == '.' && isDigit(peek())) {
        isFloat = true;
        ++pos_;
        while (!atEnd() && isDigit(current())) ++pos_;
    }

    if (current() == 'f' || current() == 'F') {
        isFloat = true;
        ++pos_;
    }

    const auto text = std::string(text_.substr(static_cast<std::size_t>(start),
                                               pos_ - static_cast<std::size_t>(start)));
    return Token{isFloat ? TokenKind::FloatLiteral : TokenKind::IntLiteral,
                 text, spanFrom(start, line, column)};
}

Token Lexer::lexString(int start, int line, int column) {
    ++pos_;
    std::string text;
    auto terminated = false;

    while (!atEnd()) {
        const auto c = current();
        if (c == '"') {
            ++pos_;
            terminated = true;
            break;
        }
        if (c == '\r' || c == '\n') break;

        if (c == '\\' && pos_ + 1 < text_.size()) {
            ++pos_;
            const auto esc = current();
            ++pos_;
            switch (esc) {
                case 'n': text.push_back('\n'); break;
                case 't': text.push_back('\t'); break;
                case 'r': text.push_back('\r'); break;
                case '\\': text.push_back('\\'); break;
                case '"': text.push_back('"'); break;
                default:
                    text.push_back('\\');
                    text.push_back(esc);
                    break;
            }
            continue;
        }

        text.push_back(c);
        ++pos_;
    }

    if (!terminated) {
        diagnostics_.report(
            DiagnosticCode::UnterminatedString,
            "String literal is never closed.",
            spanFrom(start, line, column));
    }

    return Token{TokenKind::StringLiteral, std::move(text), spanFrom(start, line, column)};
}

Token Lexer::lexDocComment(int start, int line, int column) {
    ++pos_;
    const auto contentStart = pos_;
    auto terminated = false;
    while (!atEnd()) {
        if (current() == '}') {
            terminated = true;
            break;
        }
        if (current() == '\r' || current() == '\n') consumeNewline();
        else ++pos_;
    }

    const auto content = std::string(text_.substr(contentStart, pos_ - contentStart));
    if (terminated) ++pos_;
    else {
        diagnostics_.report(
            DiagnosticCode::UnterminatedDocComment,
            "Documentation comment is never closed; expected '}'.",
            spanFrom(start, line, column));
    }

    return Token{TokenKind::DocComment, content, spanFrom(start, line, column)};
}

std::optional<Token> Lexer::lexOperator(int start, int line, int column) {
    const auto c = current();
    const auto two = pos_ + 1 < text_.size()
                         ? std::string(text_.substr(pos_, 2))
                         : std::string{};

    auto kind = TokenKind::EndOfFile;
    if (two == "==") kind = TokenKind::Equal;
    else if (two == "!=") kind = TokenKind::NotEqual;
    else if (two == "<=") kind = TokenKind::LessEqual;
    else if (two == ">=") kind = TokenKind::GreaterEqual;
    else if (two == "||") kind = TokenKind::Or;
    else if (two == "&&") kind = TokenKind::And;
    else if (two == "+=") kind = TokenKind::PlusAssign;
    else if (two == "-=") kind = TokenKind::MinusAssign;
    else if (two == "*=") kind = TokenKind::StarAssign;
    else if (two == "/=") kind = TokenKind::SlashAssign;
    else if (two == "%=") kind = TokenKind::PercentAssign;

    if (kind != TokenKind::EndOfFile) {
        pos_ += 2;
        return Token{kind, two, spanFrom(start, line, column)};
    }

    switch (c) {
        case '(': kind = TokenKind::LParen; break;
        case ')': kind = TokenKind::RParen; break;
        case '[': kind = TokenKind::LBracket; break;
        case ']': kind = TokenKind::RBracket; break;
        case ',': kind = TokenKind::Comma; break;
        case '.': kind = TokenKind::Dot; break;
        case ':': kind = TokenKind::Colon; break;
        case '#': kind = TokenKind::Hash; break;
        case '=': kind = TokenKind::Assign; break;
        case '<': kind = TokenKind::Less; break;
        case '>': kind = TokenKind::Greater; break;
        case '!': kind = TokenKind::Not; break;
        case '+': kind = TokenKind::Plus; break;
        case '-': kind = TokenKind::Minus; break;
        case '*': kind = TokenKind::Star; break;
        case '/': kind = TokenKind::Slash; break;
        case '%': kind = TokenKind::Percent; break;
        default:
            ++pos_;
            diagnostics_.report(
                DiagnosticCode::UnexpectedCharacter,
                "Unexpected character '" + std::string(1, c) + "'.",
                spanFrom(start, line, column));
            return std::nullopt;
    }

    ++pos_;
    return Token{kind, std::string(1, c), spanFrom(start, line, column)};
}

}

namespace fo4::papyrus {

namespace {

struct ExpressionDepthGuard {
    int& depth;
    explicit ExpressionDepthGuard(int& d) : depth(d) { ++depth; }
    ~ExpressionDepthGuard() { --depth; }
};

}

ExpressionPtr Parser::parseExpression() {
    if (expressionDepth_ >= kMaxExpressionDepth) {
        diagnostics_.report(
            DiagnosticCode::ExpectedExpression,
            "Expression nesting exceeds maximum depth.",
            current().span);
        auto error = std::make_unique<ErrorExpression>();
        error->span = Span{current().span.start, 0, current().span.line, current().span.column};
        return error;
    }
    const ExpressionDepthGuard guard(expressionDepth_);
    return parseOr();
}

template <typename Operand>
ExpressionPtr Parser::parseLeftAssociative(Operand operand,
                                           std::initializer_list<TokenKind> operators) {
    auto left = operand();
    while (std::find(operators.begin(), operators.end(), kind()) != operators.end()) {
        const auto op = advance();
        auto right = operand();
        auto binary = std::make_unique<BinaryExpression>();
        binary->left = std::move(left);
        binary->op = op.kind;
        binary->right = std::move(right);
        binary->span = binary->left->span.to(binary->right->span);
        left = std::move(binary);
    }
    return left;
}

ExpressionPtr Parser::parseOr() {
    return parseLeftAssociative([this] { return parseAnd(); }, {TokenKind::Or});
}

ExpressionPtr Parser::parseAnd() {
    return parseLeftAssociative([this] { return parseComparison(); }, {TokenKind::And});
}

ExpressionPtr Parser::parseComparison() {
    return parseLeftAssociative([this] { return parseAdditive(); },
                                {TokenKind::Equal, TokenKind::NotEqual, TokenKind::Less,
                                 TokenKind::Greater, TokenKind::LessEqual, TokenKind::GreaterEqual});
}

ExpressionPtr Parser::parseAdditive() {
    return parseLeftAssociative([this] { return parseMultiplicative(); },
                                {TokenKind::Plus, TokenKind::Minus});
}

ExpressionPtr Parser::parseMultiplicative() {
    return parseLeftAssociative([this] { return parseUnary(); },
                                {TokenKind::Star, TokenKind::Slash, TokenKind::Percent});
}

ExpressionPtr Parser::parseUnary() {
    if (kind() == TokenKind::Minus || kind() == TokenKind::Not) {
        const auto op = advance();
        if (expressionDepth_ >= kMaxExpressionDepth) {
            diagnostics_.report(
                DiagnosticCode::ExpectedExpression,
                "Expression nesting exceeds maximum depth.",
                op.span);
            auto error = std::make_unique<ErrorExpression>();
            error->span = op.span;
            return error;
        }
        const ExpressionDepthGuard guard(expressionDepth_);
        auto operand = parseUnary();
        auto unary = std::make_unique<UnaryExpression>();
        unary->op = op.kind;
        unary->operand = std::move(operand);
        unary->span = op.span.to(unary->operand->span);
        return unary;
    }
    return parseCast();
}

ExpressionPtr Parser::parseCast() {
    auto expression = parseDotChain();
    while (kind() == TokenKind::As || kind() == TokenKind::Is) {
        const auto op = advance();
        auto type = parseType();
        if (op.kind == TokenKind::As) {
            auto cast = std::make_unique<CastExpression>();
            cast->operand = std::move(expression);
            cast->type = std::move(type);
            cast->span = cast->operand->span.to(cast->type.span);
            expression = std::move(cast);
        } else {
            auto check = std::make_unique<TypeCheckExpression>();
            check->operand = std::move(expression);
            check->type = std::move(type);
            check->span = check->operand->span.to(check->type.span);
            expression = std::move(check);
        }
    }
    return expression;
}

ExpressionPtr Parser::parseDotChain() {
    auto expression = parsePostfix(parseAtom());

    while (kind() == TokenKind::Dot) {
        advance();

        Token name;
        if (kind() == TokenKind::Identifier || kind() == TokenKind::Length) {
            name = advance();
        } else {
            diagnostics_.report(
                DiagnosticCode::ExpectedIdentifier,
                "Expected a member name after '.', found '" + describe(current()) + "'.",
                current().span);
            name = Token{TokenKind::Identifier, "", current().span};
        }

        auto member = std::make_unique<MemberExpression>();
        member->target = std::move(expression);
        member->name = name.text;
        member->nameSpan = name.span;
        member->span = member->target->span.to(name.span);
        expression = parsePostfix(std::move(member));
    }

    return expression;
}

ExpressionPtr Parser::parsePostfix(ExpressionPtr expression) {
    while (true) {
        if (kind() == TokenKind::LParen) {
            auto call = std::make_unique<CallExpression>();
            call->callee = std::move(expression);
            Span closeSpan;
            parseArgumentList(call->arguments, closeSpan);
            call->span = call->callee->span.to(closeSpan);
            expression = std::move(call);
            continue;
        }

        if (kind() == TokenKind::LBracket) {
            advance();
            auto index = parseExpression();
            const auto close = expect(TokenKind::RBracket, "']'");
            auto indexed = std::make_unique<IndexExpression>();
            indexed->target = std::move(expression);
            indexed->index = std::move(index);
            indexed->span = indexed->target->span.to(close.span);
            expression = std::move(indexed);
            continue;
        }

        return expression;
    }
}

void Parser::parseArgumentList(std::vector<Argument>& into, Span& closeSpan) {
    const auto open = expect(TokenKind::LParen, "'('");
    closeSpan = open.span;

    if (kind() == TokenKind::RParen) {
        closeSpan = advance().span;
        return;
    }

    while (true) {
        const auto before = index_;
        Argument argument;

        if (kind() == TokenKind::Identifier && peek(1).kind == TokenKind::Assign) {
            const auto name = advance();
            advance();
            argument.name = name.text;
            argument.nameSpan = name.span;
        }

        argument.value = parseExpression();
        argument.span = argument.name ? argument.nameSpan.to(argument.value->span)
                                     : argument.value->span;
        into.push_back(std::move(argument));

        if (match(TokenKind::Comma)) {
            if (index_ == before) advance();
            continue;
        }
        break;
    }

    const auto close = expect(TokenKind::RParen, "')'");
    closeSpan = close.span;
}

namespace {

ExpressionPtr makeLiteralExpression(const Token& token) {
    auto literal = std::make_unique<LiteralExpression>();
    literal->span = token.span;
    switch (token.kind) {
        case TokenKind::IntLiteral:
            literal->kind = LiteralKind::Int;
            literal->text = token.text;
            break;
        case TokenKind::FloatLiteral:
            literal->kind = LiteralKind::Float;
            literal->text = token.text;
            break;
        case TokenKind::StringLiteral:
            literal->kind = LiteralKind::String;
            literal->text = token.text;
            break;
        case TokenKind::True:
        case TokenKind::False:
            literal->kind = LiteralKind::Bool;
            literal->text = detail::lower(token.text);
            break;
        case TokenKind::None:
            literal->kind = LiteralKind::None;
            literal->text = "none";
            break;
        default:
            break;
    }
    return literal;
}

}  // namespace

ExpressionPtr Parser::parseAtom() {
    const auto& token = current();
    switch (kind()) {
        case TokenKind::LParen: {
            advance();
            auto inner = parseExpression();
            expect(TokenKind::RParen, "')'");
            return inner;
        }

        case TokenKind::New: {
            advance();
            auto type = parseType();
            if (kind() == TokenKind::LBracket) {
                advance();
                auto size = parseExpression();
                const auto close = expect(TokenKind::RBracket, "']'");
                auto array = std::make_unique<NewArrayExpression>();
                array->elementType = std::move(type);
                array->size = std::move(size);
                array->span = token.span.to(close.span);
                return array;
            }
            auto created = std::make_unique<NewStructExpression>();
            created->type = std::move(type);
            created->span = token.span.to(created->type.span);
            return created;
        }

        case TokenKind::IntLiteral:
        case TokenKind::FloatLiteral:
        case TokenKind::StringLiteral:
        case TokenKind::True:
        case TokenKind::False:
        case TokenKind::None: {
            advance();
            return makeLiteralExpression(token);
        }

        case TokenKind::Identifier: {
            Span span;
            auto name = parseQualifiedName(span);
            auto identifier = std::make_unique<IdentifierExpression>();
            identifier->name = std::move(name);
            identifier->span = span;
            return identifier;
        }

        case TokenKind::Length:
        case TokenKind::ScriptEventName:
        case TokenKind::CustomEventName:
        case TokenKind::StructVarName: {
            advance();
            auto identifier = std::make_unique<IdentifierExpression>();
            identifier->name = token.text;
            identifier->span = token.span;
            return identifier;
        }

        default: {
            diagnostics_.report(
                DiagnosticCode::ExpectedExpression,
                "Expected an expression, found '" + describe(token) + "'.",
                token.span);
            auto error = std::make_unique<ErrorExpression>();
            error->span = Span{token.span.start, 0, token.span.line, token.span.column};
            return error;
        }
    }
}

}
