#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/graph/graph_diagnostic.hpp"
#include "fo4/graph/graph_document.hpp"
#include "fo4/graph/node_definition.hpp"
#include "fo4/papyrus/ast.hpp"
#include "fo4/papyrus/parser.hpp"

namespace fo4::graph {

enum class GraphJsonStatus { Ok, Invalid, NotFound, Parse, Io };

struct GraphJsonResult {
    GraphJsonStatus status{GraphJsonStatus::Ok};
    std::string text;

    bool ok() const { return status == GraphJsonStatus::Ok; }
};

class GraphJsonService {
public:
    using Roots = std::vector<std::filesystem::path>;

    static GraphJsonResult validate(std::string_view json, const std::string* imports,
                                    const Roots& baseImports);

    static GraphJsonResult compile(std::string_view json, const std::filesystem::path* outputDir,
                                   const std::string* imports, bool sourceOnly,
                                   const Roots& baseImports);

    static GraphJsonResult linearize(std::string_view json, const std::string* imports,
                                     const Roots& baseImports);

    static GraphJsonResult corePalette(const std::string* imports, const Roots& baseImports);

    static GraphJsonResult searchPalette(std::string_view kind, std::string_view query,
                                         std::string_view scriptFilter, int limit,
                                         const std::string* imports, const Roots& baseImports);

    static GraphJsonResult describeNode(const std::string& nodeType, const std::string* imports,
                                        const Roots& baseImports);

    static GraphJsonResult loadScript(const std::filesystem::path& scriptPath,
                                      const std::string* imports, const Roots& baseImports);

    static GraphJsonResult normalize(std::string_view json);

    static GraphJsonResult loadDocument(const std::filesystem::path& path);

    static GraphJsonResult save(std::string_view json, const std::filesystem::path& path);
};

}

namespace fo4::graph {

struct GraphLiftResult {
    std::optional<GraphDocument> document;
    std::vector<GraphDiagnostic> diagnostics;

    bool success() const {
        if (!document) return false;
        for (const auto& diagnostic : diagnostics) {
            if (diagnostic.severity == GraphSeverity::Error) return false;
        }
        return true;
    }
};

class GraphLifter {
public:
    explicit GraphLifter(papyrus::ScriptIndex& index);

    GraphLiftResult lift(const papyrus::Script& script);

private:
    struct Value {
        std::optional<PinRef> pin;
        std::optional<GraphPinValue> literal;
    };

    void liftHeader();
    void liftDeclarations();

    std::optional<std::string> entryNode(const papyrus::Declaration& declaration,
                                         const std::optional<std::string>& state);
    std::optional<std::string> declaringScriptOf(const std::string& eventName);

    std::vector<PinRef> liftBlock(const std::vector<papyrus::StatementPtr>& body,
                                  std::vector<PinRef> open);
    std::vector<PinRef> liftStatement(const papyrus::Statement& statement,
                                      std::vector<PinRef> open);
    std::vector<PinRef> liftAssign(const papyrus::AssignStatement& assign,
                                   std::vector<PinRef> open);
    std::vector<PinRef> liftIf(const papyrus::IfStatement& statement,
                               std::vector<PinRef> open, std::size_t arm);
    std::vector<PinRef> liftWhile(const papyrus::WhileStatement& loop,
                                  std::vector<PinRef> open);
    static bool containsCall(const papyrus::Node& node);

    std::optional<Value> liftExpression(const papyrus::Expression& expression,
                                        std::vector<PinRef>& open);
    std::optional<Value> liftIdentifier(const papyrus::IdentifierExpression& name);
    std::optional<Value> liftMember(const papyrus::MemberExpression& member,
                                    std::vector<PinRef>& open);
    std::optional<Value> liftCall(const papyrus::CallExpression& call,
                                  std::vector<PinRef>& open);

    std::string node(std::string_view definitionId, GraphNodeKind kind);
    void config(const std::string& nodeId, std::string_view key,
                const std::optional<std::string>& value);
    void enter(std::vector<PinRef>& open, const std::string& nodeId);
    void wire(const PinRef& from, const PinRef& to);
    void attach(const Value& value, const PinRef& target);

    void refuse(const std::string& message, const papyrus::Span& span);
    std::string typeName(const papyrus::Node& node);
    static std::string written(const papyrus::TypeRef* type);
    static bool isNone(const papyrus::TypeRef& type);
    static std::optional<std::string> text(const papyrus::Node* node);
    static std::string literalText(const papyrus::LiteralExpression& literal);
    static std::string literalType(const papyrus::LiteralExpression& literal);
    static std::optional<std::string> compoundId(papyrus::TokenKind op);
    static std::optional<std::string> binaryId(papyrus::TokenKind op);

    papyrus::ScriptIndex& index_;
    const papyrus::Script* script_{nullptr};
    std::optional<papyrus::Resolution> resolution_;
    std::optional<GraphDocument> doc_;
    std::vector<GraphDiagnostic> problems_;
    int sequence_{0};
    double penX_{0};
    double penY_{0};
};

}

namespace fo4::graph {

class GraphToolService {
public:
    static std::string validate(const std::filesystem::path& graphPath,
                                const std::string* imports = nullptr,
                                const std::vector<std::filesystem::path>& baseImports = {});

    static std::string compile(const std::filesystem::path& graphPath,
                               const std::filesystem::path* output = nullptr,
                               const std::string* imports = nullptr, bool sourceOnly = false,
                               const std::vector<std::filesystem::path>& baseImports = {});

    static std::string searchPalette(const std::string& query,
                                     const std::string* imports = nullptr, int limit = 30,
                                     const std::vector<std::filesystem::path>& baseImports = {});

    static std::string describeNode(const std::string& nodeType,
                                    const std::string* imports = nullptr,
                                    const std::vector<std::filesystem::path>& baseImports = {});
};

papyrus::ScriptIndex graphIndexFor(const std::filesystem::path* graphPath,
                                   const std::string* imports,
                                   const std::vector<std::filesystem::path>& baseImports);

}

namespace fo4::graph {

struct GraphScriptLoadResult {
    std::optional<GraphDocument> document;
    std::vector<GraphDiagnostic> diagnostics;
    std::optional<std::string> failure;

    bool success() const { return document.has_value(); }
};

class GraphScriptLoader {
public:
    static bool isScript(const std::filesystem::path& path);

    static GraphScriptLoadResult load(const std::filesystem::path& path,
                                      const std::vector<std::filesystem::path>& roots);

private:
    static std::vector<std::filesystem::path> rootsFor(
        const std::filesystem::path& path, const std::vector<std::filesystem::path>& roots);
    static GraphScriptLoadResult failed(std::string message);
};

}
