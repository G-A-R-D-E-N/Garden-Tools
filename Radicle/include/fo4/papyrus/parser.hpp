#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "fo4/papyrus/ast.hpp"
#include "fo4/papyrus/diagnostic.hpp"
#include "fo4/pex/pex.hpp"

namespace fo4::papyrus {

enum class BindingKind {
    Local,
    Parameter,
    ScriptVariable,
    Property,
    Function,
    Event,
    CustomEvent,
    Struct,
    StructMember,
    Script,
    ArrayMember,
    SelfKeyword,
    ParentKeyword,
};

struct Binding {
    BindingKind kind{};
    std::string name;
    Type type;
    const Declaration* declaration{nullptr};
    const Script* owner{nullptr};

    std::string toString() const;
};

// Invariant: the Script must outlive the Resolution, because bindings and types are keyed by node address.
struct Resolution {
    const Script* script{nullptr};
    std::unordered_map<const Node*, Binding> bindings;
    std::unordered_map<const Node*, Type> types;
    std::unordered_map<const TypeRef*, Type> typeRefs;
    std::vector<Diagnostic> diagnostics;
    bool baseChainComplete{true};

    const Binding* bindingFor(const Node* node) const;
    const Type* typeOf(const Node* node) const;
    const Type* typeOf(const TypeRef* reference) const;
};

}

namespace fo4::papyrus {

// Recovery must cost only the broken line: a malformed member must not swallow what follows.
class Parser {
public:
    static Script parse(std::string_view text, std::optional<std::string> filePath = std::nullopt);

    // An unreadable file must return nullopt instead of a partial script.
    static std::optional<Script> parseFile(const std::filesystem::path& path);
    // A maxBytes of zero must mean unbounded; a file over the bound must return nullopt.
    static std::optional<Script> parseFile(const std::filesystem::path& path,
                                           std::size_t maxBytes, std::size_t* bytesRead);

private:
    Parser(const std::vector<Token>& tokens, DiagnosticBag& diagnostics);

    Script parseScript();
    void parseHeader(Script& script);
    void parseScriptMember(Script& script);

    void parseImport(Script& script);
    void parseCustomEvent(Script& script);
    StructDecl parseStruct();
    PropertyDecl parseProperty(TypeRef type, std::optional<std::string> groupName);
    VariableDecl parseVariable(TypeRef type, bool allowDocumentation);
    void parseGroup(Script& script);
    StateDecl parseState();
    FunctionDecl parseFunction(std::optional<TypeRef> returnType,
                               std::optional<std::string> stateName);
    EventDecl parseEvent(std::optional<std::string> stateName);
    void parseParameterList(std::vector<Parameter>& into);

    std::vector<StatementPtr> parseBlock(TokenKind terminator);
    StatementPtr parseStatement();
    bool tryParseDefine(StatementPtr& statement);
    StatementPtr parseIf();
    StatementPtr parseWhile();
    StatementPtr parseReturn();

    template <typename Operand>
    ExpressionPtr parseLeftAssociative(Operand operand,
                                       std::initializer_list<TokenKind> operators);

    ExpressionPtr parseExpression();
    ExpressionPtr parseOr();
    ExpressionPtr parseAnd();
    ExpressionPtr parseComparison();
    ExpressionPtr parseAdditive();
    ExpressionPtr parseMultiplicative();
    ExpressionPtr parseUnary();
    ExpressionPtr parseCast();
    ExpressionPtr parseDotChain();
    ExpressionPtr parsePostfix(ExpressionPtr expression);
    void parseArgumentList(std::vector<Argument>& into, Span& closeSpan);
    ExpressionPtr parseAtom();

    // The cursor helpers must mirror the C# token index semantics exactly.
    const Token& current() const { return tokens_[index_]; }
    TokenKind kind() const { return tokens_[index_].kind; }
    const Token& peek(int offset) const {
        const auto i = static_cast<std::size_t>(static_cast<int>(index_) + offset);
        return i < tokens_.size() ? tokens_[i] : tokens_.back();
    }
    bool atEnd() const { return kind() == TokenKind::EndOfFile; }
    const Token& advance() {
        const auto& token = tokens_[index_];
        if (index_ < tokens_.size() - 1) ++index_;
        return token;
    }
    bool match(TokenKind expected) {
        if (kind() != expected) return false;
        advance();
        return true;
    }
    Token expect(TokenKind expected, std::string_view what);
    void skipNewlines();
    void expectEndOfLine();
    void skipToNextLine();
    std::optional<std::string> takeDocComment();
    void parseFlags(std::vector<std::string>& into);

    std::string parseQualifiedName(Span& span);
    bool tryParseType(TypeRef& type);
    TypeRef parseType();
    static bool isTypeStart(TokenKind candidate);
    static bool isAssignmentOperator(TokenKind candidate);
    static bool isBlockTerminator(TokenKind candidate);
    Span expectBlockEnd(TokenKind expected, std::string_view what, const Span& openedAt);
    static std::string describe(const Token& token);

    static constexpr int kMaxExpressionDepth = 128;
    static constexpr int kMaxBlockDepth = 128;

    const std::vector<Token>& tokens_;
    DiagnosticBag& diagnostics_;
    std::size_t index_{0};
    int expressionDepth_{0};
    int blockDepth_{0};
};

}

namespace fo4::papyrus {

// Invariant: the index owns every parsed Script and must outlive the bindings and resolutions that point into them.
class ScriptIndex {
public:
    // Invariant: snapshot and filesystem roots must never mix in one index.
    void addSnapshot(const std::filesystem::path& root, const std::vector<SnapshotSource>& sources);
    void addRoot(const std::filesystem::path& root, std::size_t maxEntries = 0);
    // Invariant: the script is not owned and must outlive every use of the index.
    void addExternal(const Script* script);
    // Invariant: read limits must be set before anything is parsed.
    void setReadLimits(std::size_t maxFileBytes, std::size_t maxTotalBytes);

    bool snapshotOnly() const { return snapshotOnly_; }
    const std::optional<std::string>& snapshotFlags() const { return snapshotFlags_; }

    std::size_t count() const { return byQualifiedName_.size(); }
    const std::vector<std::filesystem::path>& roots() const { return roots_; }
    std::vector<std::string> scriptNames() const;

    std::optional<std::filesystem::path> findFile(std::string_view scriptName) const;

    const Script* resolve(std::string_view scriptName);

    const Script* parseCached(const std::filesystem::path& path);

    void invalidate(const std::filesystem::path& path);

    std::vector<const Script*> baseChain(const Script* script);

    const Declaration* findMember(const Script* script, std::string_view memberName,
                                  const Script*& owner);

    static const Declaration* findMemberOn(const Script* script, std::string_view memberName);

    static const Declaration* findCallableOn(const Script* script, std::string_view memberName);

private:
    bool snapshotOnly_{false};
    std::optional<std::string> snapshotFlags_;
    std::unordered_map<std::string, std::unique_ptr<Script>> snapshots_;
    std::vector<std::filesystem::path> roots_;
    std::unordered_map<std::string, const Script*> external_;

    std::unordered_map<std::string, std::filesystem::path> byQualifiedName_;
    std::unordered_map<std::string, std::filesystem::path> byBaseName_;

    struct CacheEntry {
        std::uintmax_t size{0};
        std::filesystem::file_time_type mtime{};
        std::uint64_t contentHash{0};
        std::unique_ptr<Script> script;
    };

    std::unordered_map<std::string, CacheEntry> parsed_;
    std::vector<std::unique_ptr<Script>> retired_;
    std::size_t maxFileBytes_{0};
    std::size_t maxTotalBytes_{0};
};

}

namespace fo4::papyrus {

class UserFlagTable {
public:
    std::uint32_t maskFor(std::string_view flagName) const;
    bool knows(std::string_view flagName) const;
    std::uint32_t maskFor(const std::vector<std::string>& written) const;

    const std::vector<fo4::pex::PexUserFlag>& flags() const { return flags_; }

    static UserFlagTable fallout4Default();
    static UserFlagTable parse(std::string_view text);
    static UserFlagTable fromFileOrDefault(const std::filesystem::path& path);
    static std::optional<std::filesystem::path> findFlagFile(
        const std::vector<std::filesystem::path>& roots);

private:
    void declare(std::string name, std::uint8_t bit);
    void declareComposite(std::string name, std::uint32_t mask);
    void sort();

    std::unordered_map<std::string, std::uint32_t> masks_;
    std::vector<fo4::pex::PexUserFlag> flags_;
};

}  // namespace fo4::papyrus

namespace fo4::papyrus {

class Resolver {
public:
    explicit Resolver(ScriptIndex& index) : index_(index) {}

    Resolution resolve(const Script* script) const;

    static std::optional<Type> resolveTypeName(ScriptIndex& index, const std::string& name,
                                               const Script* relativeTo);

private:
    struct Context {
        const Script* script{nullptr};
        std::vector<const Script*> chain;
        std::vector<const Script*> imports;
        std::unordered_map<const Node*, Binding> bindings;
        std::unordered_map<const Node*, Type> types;
        std::unordered_map<const TypeRef*, Type> typeRefs;
        std::vector<Diagnostic> diagnostics;
        bool baseChainComplete{true};

        std::vector<std::unordered_map<std::string, Binding>> scopes;
        std::optional<Type> selfType;

        std::deque<Binding> ownedBindings;
        std::deque<Type> ownedTypes;
    };

    void resolveDeclarations(Context& ctx) const;
    void resolveBodies(Context& ctx) const;

    void resolveCallable(Context& ctx, const CallableDecl& callable, bool isGlobal) const;
    void resolveBlock(Context& ctx, const std::vector<StatementPtr>& body) const;
    void resolveStatement(Context& ctx, const Statement* statement) const;

    const Type* resolveMemberTarget(Context& ctx, const Node* target) const;
    const Type* resolveCallee(Context& ctx, const Node* callee) const;
    const Type* resolveMemberExpression(Context& ctx, const MemberExpression* member,
                                        bool callPosition) const;
    const Type* resolveExpression(Context& ctx, const Node* expression) const;
    const Type* computeType(Context& ctx, const Node* expression) const;

    static Type binaryResult(TokenKind op, const Type& left, const Type& right);

    const Binding* lookupName(Context& ctx, const std::string& name, bool inCallPosition) const;
    const Binding* lookupOnChain(Context& ctx, const std::vector<const Script*>& chain,
                                 const std::string& name, bool globalsOnly,
                                 bool callPosition = false) const;
    const Binding* lookupMember(Context& ctx, const Node* target, const Type& targetType,
                                const std::string& name, bool callPosition = false) const;
    static std::optional<Binding> arrayMember(const Type& arrayType, const std::string& name);

    const Binding* bindingFor(Context& ctx, const Declaration* declaration,
                              const Script* owner) const;
    const Type* typeOfRef(Context& ctx, const TypeRef& reference,
                          const Script* relativeTo = nullptr) const;

    static void reportUnresolved(Context& ctx, const std::string& name, const Span& span);
    static void reportUnknownMember(Context& ctx, const std::string& name, const Type& targetType,
                                    const Span& span);

    ScriptIndex& index_;
};

}

namespace fo4::papyrus {

enum class SymbolKind {
    Script,
    Function,
    Event,
    Property,
    Variable,
    Struct,
    StructMember,
    Group,
    State,
    CustomEvent,
    Parameter,
    Local,
    Import,
};

std::string_view symbolKindName(SymbolKind kind);

struct Symbol {
    std::string name;
    SymbolKind kind{SymbolKind::Script};
    std::string signature;
    std::optional<std::string> documentation;
    std::optional<std::string> container;
    std::optional<std::string> file;
    Span span;
    Span nameSpan;

    std::string toString() const {
        return std::string(symbolKindName(kind)) + " " + name;
    }
};

struct AstPathEntry {
    const Node* node{nullptr};
    const TypeRef* typeRef{nullptr};
};

std::vector<AstPathEntry> pathTo(const Script& script, int offset);

class Symbols {
public:
    static std::vector<Symbol> documentSymbols(const Script& script);

    static std::optional<Symbol> findDefinition(ScriptIndex& index, const Script& script,
                                                int offset);

    static std::optional<std::string> hover(ScriptIndex& index, const Script& script,
                                            int offset);
};

}

namespace fo4::papyrus {

class TypeChecker {
public:
    explicit TypeChecker(ScriptIndex& index) : index_(index) {}

    std::vector<Diagnostic> check(const Resolution& resolution);

private:
    struct State {
        const Resolution* resolution{nullptr};
        std::optional<std::string> file;
        std::vector<Diagnostic> diagnostics;
        std::optional<Type> returnType;

        void report(DiagnosticCode code, std::string message, const Span& span,
                    Severity severity = Severity::Error);
    };

    void checkCallable(State& state, const CallableDecl& callable);
    void checkOverride(State& state, const FunctionDecl& fn);
    void checkStatements(State& state, const std::vector<StatementPtr>& body);
    void checkStatement(State& state, const Statement* statement);
    void checkInitializer(State& state, const TypeRef& declared, const Node* initializer);
    void checkExpression(State& state, const Node* expression);
    void checkCall(State& state, const CallExpression& call);
    Type parameterType(const Parameter& parameter, const Script* owner);
    void checkAssignable(State& state, const Type& target, const Type& value, const Span& span,
                         std::string_view what);
    void checkComparable(State& state, const Type& left, const Type& right, const Span& span);
    bool comparable(const Type& left, const Type& right);
    bool inherits(const std::string& child, const std::string& ancestor);

    ScriptIndex& index_;
    std::unordered_map<std::string, bool> inheritsCache_;
};

}
