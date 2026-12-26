#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/graph/graph_diagnostic.hpp"
#include "fo4/graph/graph_document.hpp"
#include "fo4/graph/node_definition.hpp"
#include "fo4/papyrus/code_generator.hpp"
#include "fo4/papyrus/diagnostic.hpp"
#include "fo4/papyrus/parser.hpp"
#include "fo4/pex/pex.hpp"

namespace fo4::graph {

class GraphExecFlow {
public:
    GraphExecFlow(const GraphDocument& document,
                  const std::map<std::string, const NodeDefinition*>& definitions,
                  std::string entryNodeId);

    const std::string& entryNodeId() const { return entryNodeId_; }

    const std::vector<std::string>& reachable() const { return reverseFinish_; }

    const std::set<std::pair<std::string, std::string>>& backEdges() const {
        return backEdges_;
    }

    const std::map<std::string, std::optional<std::string>>& immediatePostDominator() const {
        return immediatePostDominator_;
    }

    const std::vector<std::pair<std::string, std::string>>& successorsOf(
        std::string_view nodeId) const;

    std::optional<std::string> targetOf(std::string_view nodeId, std::string_view pinId) const;

    bool isReachable(std::string_view nodeId) const;

    const std::map<std::string, std::string>& immediateDominator() const {
        return immediateDominator_;
    }

    bool dominates(std::string_view dominator, std::string_view node) const;

    std::vector<std::string> predecessorsOf(std::string_view nodeId) const;

    std::vector<std::string> pathsLeavingWithoutReturn(
        const std::map<std::string, const NodeDefinition*>& definitions,
        const std::optional<std::string>& start) const;

    std::vector<GraphDiagnostic> checkStructured(
        const std::map<std::string, const NodeDefinition*>& definitions) const;

    static std::vector<GraphDiagnostic> checkReachability(
        const GraphDocument& document,
        const std::map<std::string, const NodeDefinition*>& definitions,
        const std::vector<const GraphExecFlow*>& flows);

private:
    void build(const GraphDocument& document,
               const std::map<std::string, const NodeDefinition*>& definitions);
    void walk(std::string_view entry);
    void computePostDominators();
    void computeDominators();

    static constexpr std::string_view kExit{"\0exit", 5};

    std::string entryNodeId_;
    std::map<std::string, std::vector<std::pair<std::string, std::string>>> successors_;
    std::map<std::string, std::vector<std::string>> predecessors_;
    std::map<std::string, int> order_;
    std::vector<std::string> reverseFinish_;
    std::set<std::pair<std::string, std::string>> backEdges_;
    std::map<std::string, std::optional<std::string>> immediatePostDominator_;
    std::map<std::string, std::string> immediateDominator_;
    std::set<std::string> openExit_;
};

}

namespace fo4::graph {

struct GenericBinding {
    std::map<std::string, std::pair<std::string, bool>> bound;

    bool tryGet(std::string_view variable, std::string& typeName, bool& isArray) const;
    void bind(std::string_view variable, std::string typeName, bool isArray);
    bool isBound(std::string_view variable) const;
};

class GraphTypeResolver {
public:
    GraphTypeResolver(papyrus::ScriptIndex& index, std::string selfType,
                      std::optional<std::string> selfExtends = std::nullopt);

    bool sourcesComplete() const { return sourcesComplete_; }

    bool inheritsFrom(std::string_view child, std::string_view ancestor);

    std::pair<std::string, bool> typeOf(const PinTypeExpr* type,
                                        const GenericBinding& generics);

    std::optional<papyrus::Type> resolve(std::string_view typeName, bool isArray,
                                         const papyrus::Script* relativeTo);

    enum class WireVerdict { Implicit, NeedsCast, Incompatible, Unknown };

    WireVerdict judge(std::string_view fromType, bool fromArray, std::string_view toType,
                      bool toArray, const papyrus::Script* relativeTo);

    GenericBinding solveGenerics(const GraphNode& node, const NodeDefinition& definition,
                                 const GraphDocument& document,
                                 const std::function<std::optional<std::pair<std::string, bool>>(
                                     const PinRef&)>& typeOfSource);

private:
    papyrus::ScriptIndex& index_;
    std::string selfType_;
    std::optional<std::string> selfExtends_;
    std::map<std::pair<std::string, std::string>, bool> inherits_;
    mutable bool sourcesComplete_{true};
};

}

namespace fo4::graph {

struct GraphSourceMapEntry {
    int start{0};
    int length{0};
    int line{1};
    int depth{0};
    std::string nodeId;
    std::optional<std::string> pinId;

    bool contains(int offset) const {
        return offset >= start && offset < start + length;
    }
};

class GraphSourceMap {
public:
    const std::vector<GraphSourceMapEntry>& entries() const { return entries_; }

    void add(GraphSourceMapEntry entry) { entries_.push_back(std::move(entry)); }

    std::optional<GraphSourceMapEntry> find(int offset) const {
        std::optional<GraphSourceMapEntry> best;
        for (const auto& entry : entries_) {
            if (!entry.contains(offset)) continue;
            if (!best || entry.depth > best->depth) best = entry;
        }
        return best;
    }

    std::optional<GraphSourceMapEntry> findByLine(int line) const {
        std::optional<GraphSourceMapEntry> best;
        for (const auto& entry : entries_) {
            if (entry.line != line) continue;
            if (!best || entry.depth > best->depth) best = entry;
        }
        return best;
    }

    std::optional<GraphSourceMapEntry> functionAt(int offset) const {
        std::optional<GraphSourceMapEntry> best;
        for (const auto& entry : entries_) {
            if (entry.depth != 0 || !entry.contains(offset)) continue;
            if (!best || entry.start > best->start) best = entry;
        }
        return best;
    }

private:
    std::vector<GraphSourceMapEntry> entries_;
};

struct PapyrusSourceWriterOptions {
    std::string indent = "\t";
    std::string newLine = "\n";
    bool emitHeaderComment{true};
    std::optional<std::string> generatorNote;
};

class PapyrusSourceWriter {
public:
    static constexpr int kUnaryPrecedence = 6;
    static constexpr int kCastPrecedence = 7;
    static constexpr int kPostfixPrecedence = 8;

    explicit PapyrusSourceWriter(PapyrusSourceWriterOptions options = {});

    std::string write(const ir::IrScript& script, GraphSourceMap& map);

private:
    static int precedence(std::string_view op);
    static std::string typeText(std::string_view typeName, bool isArray);
    static std::string declarationText(const ir::IrVariable& variable);
    static std::string propertyText(const ir::IrProperty& property);
    static std::string parameterText(const ir::IrParameter& parameter);

    void line(std::string text);
    void blank();

    void writeHeaderComment();
    void writeHeaderLine(const ir::IrScript& script);
    void writeStruct(const ir::IrStruct& declared);
    void writeCallable(const ir::IrCallable& callable);
    void writeStatement(const ir::IrStatement& statement);
    void writeIf(const ir::IrIf& branch);
    std::string expression(const ir::IrExpression& expression, int parentPrecedence);

    PapyrusSourceWriterOptions options_;
    std::string text_;
    GraphSourceMap map_;
    int depth_{0};
    int line_{1};
};

}

namespace fo4::graph {

namespace definiteAssignment {

struct Source {
    std::string producer;
    std::string node;
    std::string pin;
};

std::vector<Source> sources(const GraphDocument& document,
                            const std::map<std::string, const NodeDefinition*>& definitions,
                            const GraphNode& consumer,
                            const NodeDefinition& consumerDefinition);

std::vector<GraphDiagnostic> check(
    const GraphDocument& document,
    const std::map<std::string, const NodeDefinition*>& definitions,
    const GraphExecFlow& flow);

}

}

namespace fo4::graph {

struct GraphValidation {
    std::vector<GraphDiagnostic> diagnostics;
    std::map<std::string, const NodeDefinition*> definitions;
    std::map<std::string, GenericBinding> generics;
    bool sourcesComplete{true};

    bool ok() const {
        for (const auto& diagnostic : diagnostics) {
            if (diagnostic.severity == GraphSeverity::Error) return false;
        }
        return true;
    }

    std::vector<const GraphDiagnostic*> errors() const {
        std::vector<const GraphDiagnostic*> out;
        for (const auto& diagnostic : diagnostics) {
            if (diagnostic.severity == GraphSeverity::Error) out.push_back(&diagnostic);
        }
        return out;
    }
};

class GraphValidator {
public:
    GraphValidator(papyrus::ScriptIndex& index, NodePalette& palette);

    GraphValidation validate(GraphDocument& document);

    static std::string entryNameOf(const GraphNode& node, const NodeDefinition& definition);

    static bool isIdentifier(std::string_view text);

private:
    std::optional<papyrus::Script> ownerScriptFor(const GraphDocument& document) const;
    void validateHeader(const GraphDocument& document, std::vector<GraphDiagnostic>& problems) const;
    void resolveDefinitions(const GraphDocument& document,
                            std::map<std::string, const NodeDefinition*>& definitions,
                            std::vector<GraphDiagnostic>& problems) const;
    void validateWires(const GraphDocument& document,
                       const std::map<std::string, const NodeDefinition*>& definitions,
                       std::vector<GraphDiagnostic>& problems) const;
    void validateDataCycles(const GraphDocument& document,
                            const std::map<std::string, const NodeDefinition*>& definitions,
                            std::vector<GraphDiagnostic>& problems) const;
    void validateDeclarations(const GraphDocument& document,
                              std::vector<GraphDiagnostic>& problems) const;
    std::map<std::string, GenericBinding> solveGenerics(
        const GraphDocument& document,
        const std::map<std::string, const NodeDefinition*>& definitions,
        GraphTypeResolver& types) const;
    void validateWireTypes(const GraphDocument& document,
                           const std::map<std::string, const NodeDefinition*>& definitions,
                           const std::map<std::string, GenericBinding>& generics,
                           GraphTypeResolver& types, const papyrus::Script* owner,
                           std::vector<GraphDiagnostic>& problems) const;
    void validateRequiredInputs(const GraphDocument& document,
                                const std::map<std::string, const NodeDefinition*>& definitions,
                                std::vector<GraphDiagnostic>& problems) const;
    void validateEntries(const GraphDocument& document,
                         const std::map<std::string, const NodeDefinition*>& definitions,
                         std::vector<GraphDiagnostic>& problems) const;
    void validateStates(const GraphDocument& document, const std::vector<const GraphNode*>& entries,
                        std::vector<GraphDiagnostic>& problems) const;
    void validateCustomEvents(const GraphDocument& document,
                              std::vector<GraphDiagnostic>& problems) const;

    papyrus::ScriptIndex& index_;
    NodePalette& palette_;
};

}

namespace fo4::graph {

class GraphLinearizer {
public:
    GraphLinearizer(const GraphDocument& document, const GraphValidation& validation,
                    GraphTypeResolver& types, const papyrus::Script* owner);

    const std::vector<GraphDiagnostic>& diagnostics() const { return problems_; }

    std::unique_ptr<ir::IrScript> lower(papyrus::ScriptIndex& index);

private:
    struct Frame {
        GraphNameTable names;
        GraphExecFlow flow;
        std::map<std::string, std::string> resultLocals;
        std::vector<ir::IrLocal> locals;
        std::set<std::string> declaredLocals;
        std::set<std::string> activePureNodes;
        std::optional<std::string> returnTypeName;
        bool returnIsArray{false};
        struct Loop {
            std::string nodeId;
            std::optional<std::string> sentinel;
        };
        std::vector<Loop> loops;

        Frame(const GraphDocument& document,
              const std::map<std::string, const NodeDefinition*>& definitions,
              std::string entryNodeId, GraphNameTable names)
            : names(std::move(names)), flow(document, definitions, std::move(entryNodeId)) {}
    };

    std::unique_ptr<ir::IrCallable> lowerCallable(const GraphNode& entry,
                                                  const NodeDefinition& definition,
                                                  papyrus::ScriptIndex& index,
                                                  std::vector<GraphExecFlow>& flows);

    std::vector<std::shared_ptr<ir::IrStatement>> lowerRegion(std::string nodeId,
                                                              std::string stopAt,
                                                              Frame& frame);
    std::vector<std::shared_ptr<ir::IrStatement>> lowerForEach(const GraphNode& node,
                                                               Frame& frame,
                                                               std::vector<std::shared_ptr<ir::IrStatement>>& into);
    std::vector<std::shared_ptr<ir::IrStatement>> lowerSimple(
        const GraphNode& node, const NodeDefinition& definition, Frame& frame,
        std::vector<std::shared_ptr<ir::IrStatement>>& into);

    void collapseTemporaries(std::vector<std::shared_ptr<ir::IrStatement>>& body, Frame& frame);
    void collapseIn(std::vector<std::shared_ptr<ir::IrStatement>>& block,
                    std::vector<std::shared_ptr<ir::IrStatement>>& whole, Frame& frame);
    static int countReads(const std::vector<std::shared_ptr<ir::IrStatement>>& body,
                          std::string_view name);

    std::optional<std::string> step(std::string_view nodeId, std::string_view pinId,
                                    Frame& frame) const;
    bool inLoop(std::string_view nodeId, std::string_view what, Frame& frame);
    static std::string declareSentinel(Frame& frame);
    static std::shared_ptr<ir::IrExpression> guardedBy(
        const Frame::Loop& loop, std::shared_ptr<ir::IrExpression> condition,
        std::vector<std::shared_ptr<ir::IrStatement>>& before);
    std::optional<std::string> nextOf(std::string_view nodeId, const NodeDefinition& definition,
                                      Frame& frame) const;
    static std::shared_ptr<ir::IrIf> fold(std::shared_ptr<ir::IrExpression> condition,
                                          std::vector<std::shared_ptr<ir::IrStatement>> thenBody,
                                          std::vector<std::shared_ptr<ir::IrStatement>> elseBody,
                                          std::string_view nodeId);
    static std::shared_ptr<ir::IrExpression> negate(std::shared_ptr<ir::IrExpression> condition);

    std::shared_ptr<ir::IrExpression> pull(const PinRef& pin, Frame& frame,
                                           std::vector<std::shared_ptr<ir::IrStatement>>& into);
    std::shared_ptr<ir::IrExpression> buildPure(const GraphNode& node,
                                                const NodeDefinition& definition,
                                                std::string_view outputPin, Frame& frame,
                                                std::vector<std::shared_ptr<ir::IrStatement>>& into);
    std::shared_ptr<ir::IrCall> buildCall(const GraphNode& node, const NodeDefinition& definition,
                                          Frame& frame,
                                          std::vector<std::shared_ptr<ir::IrStatement>>& into);
    std::shared_ptr<ir::IrExpression> pullReceiver(const GraphNode& node,
                                                   const NodeDefinition& definition, Frame& frame,
                                                   std::vector<std::shared_ptr<ir::IrStatement>>& into);
    std::string bind(std::string_view nodeId, Frame& frame, std::string_view hint,
                     std::string_view typeName, bool isArray, std::shared_ptr<ir::IrExpression> value,
                     std::vector<std::shared_ptr<ir::IrStatement>>& into, bool declareOnly = false);

    GenericBinding genericsFor(std::string_view nodeId) const;
    std::shared_ptr<ir::IrExpression> literalFor(const PinRef& pin);
    static std::string literalTextOf(const GraphNode& node, const NodeDefinition& definition);
    static std::string baseType(std::string_view written);
    static bool isArray(std::string_view written);

    const GraphDocument& document_;
    const GraphValidation& validation_;
    GraphTypeResolver& types_;
    const papyrus::Script* owner_;
    std::vector<GraphDiagnostic> problems_;
};

}

namespace fo4::graph {

struct GraphCompileOptions {
    papyrus::PapyrusCompileOptions papyrus;
    PapyrusSourceWriterOptions writer;
    bool stopAfterSource{false};
    bool treatPapyrusErrorsAsInternalFaults{false};
};

struct GraphCompileResult {
    std::optional<std::string> source;
    std::optional<GraphSourceMap> sourceMap;
    std::unique_ptr<ir::IrScript> ir;
    std::unique_ptr<fo4::pex::PexFile> pex;
    std::vector<GraphDiagnostic> diagnostics;
    std::vector<papyrus::Diagnostic> papyrusDiagnostics;
    bool sourcesComplete{true};

    bool success() const { return pex != nullptr; }

    std::vector<const GraphDiagnostic*> errors() const {
        std::vector<const GraphDiagnostic*> out;
        for (const auto& diagnostic : diagnostics) {
            if (diagnostic.severity == GraphSeverity::Error) out.push_back(&diagnostic);
        }
        return out;
    }
};

class GraphCompiler {
public:
    GraphCompiler(papyrus::ScriptIndex& index, NodePalette* palette = nullptr);

    static papyrus::ScriptIndex indexFor(const std::vector<std::filesystem::path>& roots);

    static std::filesystem::path scratchRoot();
    static void clearScratch();

    NodePalette& palette() { return *palette_; }

    GraphValidation validate(GraphDocument& document);

    GraphCompileResult compile(GraphDocument& document, GraphCompileOptions options = {});

    GraphCompileResult compileFile(const std::filesystem::path& graphPath,
                                   GraphCompileOptions options = {});

    GraphCompileResult compileToFile(GraphDocument& document,
                                     const std::filesystem::path& pscPath,
                                     std::optional<std::filesystem::path> pexPath = std::nullopt,
                                     GraphCompileOptions options = {});

private:
    void publishForSelfReference(const std::string& scriptName, const std::string& source);
    std::optional<papyrus::Script> ownerScriptFor(const GraphDocument& document) const;
    static GraphDiagnostic mapBack(const papyrus::Diagnostic& diagnostic,
                                   const GraphSourceMap& map,
                                   const GraphCompileOptions& options);

    papyrus::ScriptIndex& index_;
    NodePalette* palette_{nullptr};
    std::unique_ptr<NodePalette> ownedPalette_;
    std::map<std::string, std::filesystem::path> scratchRoots_;
};

}
