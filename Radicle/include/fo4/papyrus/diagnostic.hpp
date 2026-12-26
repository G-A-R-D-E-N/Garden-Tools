#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fo4::papyrus {

// The offset is a 0-based character index into the source text that produced the span.
struct Span {
    int start{0};
    int length{0};
    int line{1};
    int column{1};

    int end() const { return start + length; }
    bool contains(int offset) const { return offset >= start && offset <= end(); }

    // The union of two spans must keep the earlier position as its anchor.
    Span to(const Span& other) const {
        const auto begin = start < other.start ? start : other.start;
        const auto finish = end() > other.end() ? end() : other.end();
        if (start <= other.start) {
            return Span{begin, finish - begin, line, column};
        }
        return Span{begin, finish - begin, other.line, other.column};
    }

    bool operator==(const Span&) const = default;

    std::string toString() const {
        return "(" + std::to_string(line) + "," + std::to_string(column) + ")+" +
               std::to_string(length);
    }
};

enum class Severity { Warning, Error };

// The code strings must stay identical to the C# PapyrusDiagnosticCodes values.
enum class DiagnosticCode {
    UnterminatedString,
    UnterminatedBlockComment,
    UnterminatedDocComment,
    UnexpectedCharacter,
    MalformedNumber,
    ExpectedToken,
    ExpectedScriptName,
    ExpectedIdentifier,
    ExpectedType,
    ExpectedExpression,
    UnexpectedToken,
    UnterminatedBlock,
    PropertyNeedsAccessor,
    StructNeedsMember,
    TooManyErrors,
    DuplicateDeclaration,
    InheritanceCycle,
    UnresolvedName,
    UnknownMember,
    TypeMismatch,
    ArgumentCount,
    UnknownArgumentName,
    InvalidCast,
    OverrideMismatch,
    ParameterOrder,
    CannotEmit,
    UnknownCallTarget,
    NonConstantInitializer,
    ArrayLengthLimit,
    ReleaseDebugCall,
};

constexpr std::string_view codeString(DiagnosticCode code) {
    switch (code) {
        case DiagnosticCode::UnterminatedString: return "PAP0001";
        case DiagnosticCode::UnterminatedBlockComment: return "PAP0002";
        case DiagnosticCode::UnterminatedDocComment: return "PAP0003";
        case DiagnosticCode::UnexpectedCharacter: return "PAP0004";
        case DiagnosticCode::MalformedNumber: return "PAP0005";
        case DiagnosticCode::ExpectedToken: return "PAP0010";
        case DiagnosticCode::ExpectedScriptName: return "PAP0011";
        case DiagnosticCode::ExpectedIdentifier: return "PAP0012";
        case DiagnosticCode::ExpectedType: return "PAP0013";
        case DiagnosticCode::ExpectedExpression: return "PAP0014";
        case DiagnosticCode::UnexpectedToken: return "PAP0015";
        case DiagnosticCode::UnterminatedBlock: return "PAP0016";
        case DiagnosticCode::PropertyNeedsAccessor: return "PAP0017";
        case DiagnosticCode::StructNeedsMember: return "PAP0018";
        case DiagnosticCode::TooManyErrors: return "PAP0019";
        case DiagnosticCode::DuplicateDeclaration: return "PAP0020";
        case DiagnosticCode::InheritanceCycle: return "PAP0021";
        case DiagnosticCode::UnresolvedName: return "PAP0030";
        case DiagnosticCode::UnknownMember: return "PAP0031";
        case DiagnosticCode::TypeMismatch: return "PAP0040";
        case DiagnosticCode::ArgumentCount: return "PAP0041";
        case DiagnosticCode::UnknownArgumentName: return "PAP0042";
        case DiagnosticCode::InvalidCast: return "PAP0043";
        case DiagnosticCode::OverrideMismatch: return "PAP0044";
        case DiagnosticCode::ParameterOrder: return "PAP0045";
        case DiagnosticCode::CannotEmit: return "PAP0050";
        case DiagnosticCode::UnknownCallTarget: return "PAP0051";
        case DiagnosticCode::NonConstantInitializer: return "PAP0052";
        case DiagnosticCode::ArrayLengthLimit: return "PAP0053";
        case DiagnosticCode::ReleaseDebugCall: return "PAP0054";
    }
    return "PAP????";
}

// A reported diagnostic must carry severity, message, span and an optional file.
struct Diagnostic {
    DiagnosticCode code;
    Severity severity{Severity::Error};
    std::string message;
    Span span;
    std::optional<std::string> file;

    std::string toString() const {
        const auto where = file ? *file : std::string("<text>");
        const auto kind = severity == Severity::Error ? "error" : "warning";
        return where + "(" + std::to_string(span.line) + "," +
               std::to_string(span.column) + "): " + kind + " " +
               std::string(codeString(code)) + ": " + message;
    }
};

// The bag must cap at 200 items and then append exactly one TooManyErrors entry.
class DiagnosticBag {
public:
    static constexpr int k_maxDiagnostics = 200;

    void report(DiagnosticCode code, std::string message, Span span,
                Severity severity = Severity::Error) {
        if (capped_) return;
        if (items_.size() >= static_cast<std::size_t>(k_maxDiagnostics)) {
            capped_ = true;
            items_.push_back(Diagnostic{
                DiagnosticCode::TooManyErrors, Severity::Error,
                "More than " + std::to_string(k_maxDiagnostics) +
                    " errors; not reporting the rest.",
                span, std::nullopt});
            return;
        }
        items_.push_back(Diagnostic{code, severity, std::move(message), span, std::nullopt});
    }

    const std::vector<Diagnostic>& items() const { return items_; }

    bool hasErrors() const {
        for (const auto& item : items_) {
            if (item.severity == Severity::Error) return true;
        }
        return false;
    }

    void truncateTo(std::size_t count) {
        if (capped_) return;
        if (count < items_.size()) items_.resize(count);
    }

    void setFile(std::string_view file) {
        for (auto& item : items_) item.file = std::string(file);
    }

private:
    std::vector<Diagnostic> items_;
    bool capped_{false};
};

}

namespace fo4::papyrus {

enum class Status : std::uint8_t {
    Ok = 0,
    UnknownOpcode,
    UnsupportedOpcode,
    UnknownIdentifier,
    TypeMismatch,
    DivisionByZero,
    IndexOutOfRange,
    InvalidCount,
    ArrayTooLong,
    NullArray,
    NullObject,
    BadJumpTarget,
    StackUnderflow,
    CallDepthExceeded,
    InstructionBudgetExceeded,
    FunctionNotFound,
    ArgumentCountMismatch,
    HostError,
    InternalError,
    StringTooLong,
    GateRefused,
    Paused,
    Latent,
};

const char* statusName(Status status);
bool isFatal(Status status);

}

namespace fo4::papyrus {

enum class TypeKind {
    None,
    Bool,
    Int,
    Float,
    String,
    Var,
    Object,
    Struct,
    Array,
    Error,
};

struct Type {
    TypeKind kind{TypeKind::Error};
    std::string name;
    std::shared_ptr<const Type> element;

    static const Type& none();
    static const Type& bool_();
    static const Type& int_();
    static const Type& float_();
    static const Type& string_();
    static const Type& var_();
    static const Type& error();

    static Type object(std::string scriptName);
    static Type structOf(std::string owningScript, std::string structName);
    static Type arrayOf(Type element);

    static const Type* primitive(std::string_view name);

    bool isArray() const { return kind == TypeKind::Array; }
    bool isReference() const {
        return kind == TypeKind::Object || kind == TypeKind::Struct || kind == TypeKind::Array;
    }

    std::string toString() const;

    bool operator==(const Type& other) const;
    bool operator!=(const Type& other) const { return !(*this == other); }
};

bool isImplicit(const Type& from, const Type& to,
                const std::function<bool(const std::string&, const std::string&)>& inherits = {});
bool isExplicit(const Type& from, const Type& to,
                const std::function<bool(const std::string&, const std::string&)>& inherits = {});

}

namespace fo4::papyrus {

// The enumeration order must stay identical to the C# PapyrusTokenKind.
enum class TokenKind {
    EndOfFile,

    Newline,

    Identifier,
    IntLiteral,
    FloatLiteral,
    StringLiteral,

    DocComment,

    As,
    Auto,
    AutoReadOnly,
    BetaOnly,
    Bool,
    Const,
    CustomEvent,
    CustomEventName,
    DebugOnly,
    Else,
    ElseIf,
    EndEvent,
    EndFunction,
    EndGroup,
    EndIf,
    EndProperty,
    EndState,
    EndStruct,
    EndWhile,
    Event,
    Extends,
    False,
    Float,
    Function,
    Global,
    Group,
    If,
    Import,
    Is,
    Int,
    Length,
    Native,
    New,
    None,
    Property,
    Return,
    ScriptName,
    ScriptEventName,
    State,
    String,
    Struct,
    StructVarName,
    True,
    Var,
    While,

    LParen,
    RParen,
    LBracket,
    RBracket,
    Comma,
    Dot,
    Colon,
    Hash,
    Assign,
    PlusAssign,
    MinusAssign,
    StarAssign,
    SlashAssign,
    PercentAssign,
    Equal,
    NotEqual,
    Less,
    Greater,
    LessEqual,
    GreaterEqual,
    Or,
    And,
    Not,
    Plus,
    Minus,
    Star,
    Slash,
    Percent,
};

constexpr std::string_view tokenKindName(TokenKind kind) {
    switch (kind) {
        case TokenKind::EndOfFile: return "EndOfFile";
        case TokenKind::Newline: return "Newline";
        case TokenKind::Identifier: return "Identifier";
        case TokenKind::IntLiteral: return "IntLiteral";
        case TokenKind::FloatLiteral: return "FloatLiteral";
        case TokenKind::StringLiteral: return "StringLiteral";
        case TokenKind::DocComment: return "DocComment";
        case TokenKind::As: return "As";
        case TokenKind::Auto: return "Auto";
        case TokenKind::AutoReadOnly: return "AutoReadOnly";
        case TokenKind::BetaOnly: return "BetaOnly";
        case TokenKind::Bool: return "Bool";
        case TokenKind::Const: return "Const";
        case TokenKind::CustomEvent: return "CustomEvent";
        case TokenKind::CustomEventName: return "CustomEventName";
        case TokenKind::DebugOnly: return "DebugOnly";
        case TokenKind::Else: return "Else";
        case TokenKind::ElseIf: return "ElseIf";
        case TokenKind::EndEvent: return "EndEvent";
        case TokenKind::EndFunction: return "EndFunction";
        case TokenKind::EndGroup: return "EndGroup";
        case TokenKind::EndIf: return "EndIf";
        case TokenKind::EndProperty: return "EndProperty";
        case TokenKind::EndState: return "EndState";
        case TokenKind::EndStruct: return "EndStruct";
        case TokenKind::EndWhile: return "EndWhile";
        case TokenKind::Event: return "Event";
        case TokenKind::Extends: return "Extends";
        case TokenKind::False: return "False";
        case TokenKind::Float: return "Float";
        case TokenKind::Function: return "Function";
        case TokenKind::Global: return "Global";
        case TokenKind::Group: return "Group";
        case TokenKind::If: return "If";
        case TokenKind::Import: return "Import";
        case TokenKind::Is: return "Is";
        case TokenKind::Int: return "Int";
        case TokenKind::Length: return "Length";
        case TokenKind::Native: return "Native";
        case TokenKind::New: return "New";
        case TokenKind::None: return "None";
        case TokenKind::Property: return "Property";
        case TokenKind::Return: return "Return";
        case TokenKind::ScriptName: return "ScriptName";
        case TokenKind::ScriptEventName: return "ScriptEventName";
        case TokenKind::State: return "State";
        case TokenKind::String: return "String";
        case TokenKind::Struct: return "Struct";
        case TokenKind::StructVarName: return "StructVarName";
        case TokenKind::True: return "True";
        case TokenKind::Var: return "Var";
        case TokenKind::While: return "While";
        case TokenKind::LParen: return "LParen";
        case TokenKind::RParen: return "RParen";
        case TokenKind::LBracket: return "LBracket";
        case TokenKind::RBracket: return "RBracket";
        case TokenKind::Comma: return "Comma";
        case TokenKind::Dot: return "Dot";
        case TokenKind::Colon: return "Colon";
        case TokenKind::Hash: return "Hash";
        case TokenKind::Assign: return "Assign";
        case TokenKind::PlusAssign: return "PlusAssign";
        case TokenKind::MinusAssign: return "MinusAssign";
        case TokenKind::StarAssign: return "StarAssign";
        case TokenKind::SlashAssign: return "SlashAssign";
        case TokenKind::PercentAssign: return "PercentAssign";
        case TokenKind::Equal: return "Equal";
        case TokenKind::NotEqual: return "NotEqual";
        case TokenKind::Less: return "Less";
        case TokenKind::Greater: return "Greater";
        case TokenKind::LessEqual: return "LessEqual";
        case TokenKind::GreaterEqual: return "GreaterEqual";
        case TokenKind::Or: return "Or";
        case TokenKind::And: return "And";
        case TokenKind::Not: return "Not";
        case TokenKind::Plus: return "Plus";
        case TokenKind::Minus: return "Minus";
        case TokenKind::Star: return "Star";
        case TokenKind::Slash: return "Slash";
        case TokenKind::Percent: return "Percent";
    }
    return "?";
}

// The text must be the exact source slice the lexer consumed.
struct Token {
    TokenKind kind{TokenKind::EndOfFile};
    std::string text;
    Span span;

    std::string toString() const {
        return std::string(tokenKindName(kind)) + " '" + text + "' " + span.toString();
    }
};

// The table must hold 45 keywords and match them case-insensitively.
class Keywords {
public:
    static bool tryGet(std::string_view word, TokenKind& kind) {
        const auto it = map().find(lower(word));
        if (it == map().end()) return false;
        kind = it->second;
        return true;
    }

    static const std::unordered_map<std::string, TokenKind>& all() { return map(); }

private:
    static std::string lower(std::string_view word) {
        std::string out(word);
        for (auto& ch : out) {
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        }
        return out;
    }

    static const std::unordered_map<std::string, TokenKind>& map() {
        static const std::unordered_map<std::string, TokenKind> k_map{
            {"as", TokenKind::As},
            {"auto", TokenKind::Auto},
            {"autoreadonly", TokenKind::AutoReadOnly},
            {"betaonly", TokenKind::BetaOnly},
            {"bool", TokenKind::Bool},
            {"const", TokenKind::Const},
            {"customevent", TokenKind::CustomEvent},
            {"customeventname", TokenKind::CustomEventName},
            {"debugonly", TokenKind::DebugOnly},
            {"else", TokenKind::Else},
            {"elseif", TokenKind::ElseIf},
            {"endevent", TokenKind::EndEvent},
            {"endfunction", TokenKind::EndFunction},
            {"endgroup", TokenKind::EndGroup},
            {"endif", TokenKind::EndIf},
            {"endproperty", TokenKind::EndProperty},
            {"endstate", TokenKind::EndState},
            {"endstruct", TokenKind::EndStruct},
            {"endwhile", TokenKind::EndWhile},
            {"event", TokenKind::Event},
            {"extends", TokenKind::Extends},
            {"false", TokenKind::False},
            {"float", TokenKind::Float},
            {"function", TokenKind::Function},
            {"global", TokenKind::Global},
            {"group", TokenKind::Group},
            {"if", TokenKind::If},
            {"import", TokenKind::Import},
            {"is", TokenKind::Is},
            {"int", TokenKind::Int},
            {"length", TokenKind::Length},
            {"native", TokenKind::Native},
            {"new", TokenKind::New},
            {"none", TokenKind::None},
            {"property", TokenKind::Property},
            {"return", TokenKind::Return},
            {"scriptname", TokenKind::ScriptName},
            {"scripteventname", TokenKind::ScriptEventName},
            {"state", TokenKind::State},
            {"string", TokenKind::String},
            {"struct", TokenKind::Struct},
            {"structvarname", TokenKind::StructVarName},
            {"true", TokenKind::True},
            {"var", TokenKind::Var},
            {"while", TokenKind::While},
        };
        return k_map;
    }
};

}

namespace fo4::papyrus {

struct LexResult {
    std::vector<Token> tokens;
    std::vector<Diagnostic> diagnostics;
};

// Keyword matching must stay case-insensitive and spans must stay 1-based (line, column).
class Lexer {
public:
    static LexResult lex(std::string_view text);

    // The caller-owned bag must receive the diagnostics, not a private copy.
    static std::vector<Token> lex(std::string_view text, DiagnosticBag& diagnostics);

private:
    Lexer(std::string_view text, DiagnosticBag& diagnostics);

    std::vector<Token> lexAll();
    Token next();

    void skipTrivia();
    bool isContinuation();
    void skipContinuation();
    void skipBlockComment();
    void consumeNewline();

    Token lexWord(int start, int line, int column);
    Token lexNumber(int start, int line, int column);
    Token lexString(int start, int line, int column);
    Token lexDocComment(int start, int line, int column);
    std::optional<Token> lexOperator(int start, int line, int column);

    char current() const { return pos_ < text_.size() ? text_[pos_] : '\0'; }
    char peek(int offset = 1) const {
        return pos_ + offset < text_.size() ? text_[pos_ + offset] : '\0';
    }
    bool atEnd() const { return pos_ >= text_.size(); }
    int column() const { return static_cast<int>(pos_ - lineStart_) + 1; }
    Span spanFrom(int start, int line, int column) const {
        return Span{start, static_cast<int>(pos_ - start), line, column};
    }

    std::string_view text_;
    DiagnosticBag& diagnostics_;
    std::size_t pos_{0};
    int line_{1};
    std::size_t lineStart_{0};
};

}
