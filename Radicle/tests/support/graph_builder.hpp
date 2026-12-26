#pragma once

#include "support_test_common.hpp"
#include <cctype>
#include <fo4/graph/graph_compiler.hpp>
#include <fo4/graph/graph_document.hpp>
#include <fo4/graph/node_definition.hpp>
#include <fo4/papyrus/parser.hpp>

// --- graph_builder.hpp ---
namespace fo4::graph::test {

inline std::filesystem::path fixtureRoot(std::string_view name) {
    return std::filesystem::path(FO4_TESTDATA_DIR) / "graph" / std::string(name);
}

inline std::filesystem::path baseStubs() { return fixtureRoot("BaseStubs"); }
inline std::filesystem::path graphScripts() { return fixtureRoot("GraphScripts"); }

struct GraphBuilder {
    GraphDocument document;
    int sequence{0};

    GraphBuilder(std::string scriptName = "Fixture",
                 std::optional<std::string> extends = std::nullopt) {
        document.id = "test";
        document.header.scriptName = std::move(scriptName);
        document.header.extends = std::move(extends);
    }

    GraphBuilder& autoState(std::string state) {
        document.header.autoState = std::move(state);
        return *this;
    }

    GraphBuilder& customEvent(std::string name) {
        document.customEvents.push_back(std::move(name));
        return *this;
    }

    GraphBuilder& variable(std::string name, std::string type, bool isProperty = false,
                           std::optional<std::string> initial = std::nullopt) {
        GraphVariable v;
        v.name = std::move(name);
        v.type = std::move(type);
        v.isProperty = isProperty;
        v.initial = std::move(initial);
        document.variables.push_back(std::move(v));
        return *this;
    }

    std::string node(NodePalette& palette, std::string_view definitionId,
                     std::vector<std::pair<std::string, std::string>> config = {}) {
        const auto* definition = palette.find(definitionId);
        if (definition == nullptr) throw std::runtime_error("unknown node definition " + std::string(definitionId));
        return nodeRaw(definitionId, definition->kind, std::move(config));
    }

    std::string nodeRaw(std::string_view definitionId, GraphNodeKind kind,
                        std::vector<std::pair<std::string, std::string>> config = {}) {
        const auto id = "n" + std::to_string(++sequence);
        GraphNode node;
        node.id = id;
        node.definition = std::string(definitionId);
        node.kind = kind;
        for (auto& [key, value] : config) node.config.set(key, std::move(value));
        document.nodes.push_back(std::move(node));
        document.invalidate();
        return id;
    }

    GraphBuilder& value(const std::string& nodeId, std::string_view pinId, std::string type,
                        std::string value) {
        const auto* node = document.node(nodeId);
        if (node == nullptr) throw std::runtime_error("unknown node " + nodeId);
        GraphPinValue pin;
        pin.type = std::move(type);
        pin.value = std::move(value);
        document.node(nodeId)->pinValues[std::string(pinId)] = std::move(pin);
        return *this;
    }

    GraphBuilder& wire(const std::string& fromNode, std::string_view fromPin,
                       const std::string& toNode, std::string_view toPin) {
        GraphWire w;
        w.id = "w" + std::to_string(++sequence);
        w.from.node = fromNode;
        w.from.pin = std::string(fromPin);
        w.to.node = toNode;
        w.to.pin = std::string(toPin);
        document.wires.push_back(std::move(w));
        return *this;
    }
};

struct Env {
    papyrus::ScriptIndex index;
    NodePalette palette;

    Env(bool withGraphScripts = false) : palette(index) {
        index.addRoot(baseStubs());
        if (withGraphScripts) index.addRoot(graphScripts());
    }
};

}

// --- graph_compile_support.hpp ---
namespace fo4::graph::test {

inline std::string describe(const std::vector<GraphDiagnostic>& diagnostics) {
    std::string out;
    for (const auto& diagnostic : diagnostics) {
        if (!out.empty()) out += " | ";
        out += diagnostic.toString();
    }
    return out;
}

inline bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

inline int occurrences(const std::string& text, std::string_view needle) {
    int count = 0;
    std::size_t at = 0;
    while ((at = text.find(needle, at)) != std::string::npos) {
        ++count;
        at += needle.size();
    }
    return count;
}

inline bool hasCode(const std::vector<GraphDiagnostic>& diagnostics, std::string_view code) {
    return std::any_of(diagnostics.begin(), diagnostics.end(),
                       [&](const GraphDiagnostic& d) { return d.code == code; });
}

inline const GraphDiagnostic* firstError(const std::vector<GraphDiagnostic>& diagnostics,
                                         std::string_view code) {
    for (const auto& diagnostic : diagnostics) {
        if (diagnostic.severity == GraphSeverity::Error && diagnostic.code == code) {
            return &diagnostic;
        }
    }
    return nullptr;
}

inline GraphCompileResult compileDoc(Env& env, GraphBuilder& graph, bool stopAfterSource = false) {
    GraphCompiler compiler(env.index, &env.palette);
    GraphCompileOptions options;
    options.stopAfterSource = stopAfterSource;
    options.treatPapyrusErrorsAsInternalFaults = true;
    graph.document.invalidate();
    return compiler.compile(graph.document, options);
}

inline std::string sourceOf(Env& env, GraphBuilder& graph) {
    const auto result = compileDoc(env, graph);
    EXPECT_TRUE(result.success()) << describe(result.diagnostics);
    return result.source.value_or("");
}

inline std::vector<std::string> trimmedLines(const std::string& text) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start <= text.size()) {
        auto end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        auto begin = start;
        auto stop = end;
        while (begin < stop && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
        while (stop > begin && std::isspace(static_cast<unsigned char>(text[stop - 1]))) --stop;
        lines.push_back(text.substr(begin, stop - begin));
        start = end + 1;
    }
    return lines;
}

inline int indexOfLine(const std::vector<std::string>& lines, std::string_view wanted) {
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (lines[i] == wanted) return static_cast<int>(i);
    }
    return -1;
}

}
