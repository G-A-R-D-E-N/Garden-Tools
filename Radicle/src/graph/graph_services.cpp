#include <fo4/graph/graph_tool_service.hpp>
#include <cctype>
#include <fstream>
#include <iterator>
#include <sstream>
#include <fo4/graph/graph_compiler.hpp>
#include <fo4/graph/graph_diagnostic.hpp>
#include <fo4/graph/graph_json_service.hpp>
#include <algorithm>
#include <optional>
#include <stdexcept>
#include <nlohmann/json.hpp>
#include <fo4/graph/graph_ir_json.hpp>
#include <fo4/graph/graph_script_loader.hpp>
#include <fo4/graph/node_palette.hpp>
#include <memory>
#include <vector>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <fo4/papyrus/decompiler.hpp>
#include <fo4/papyrus/parser.hpp>
#include <fo4/pex/pex.hpp>

namespace fo4::graph {

namespace {

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

std::string readText(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return std::string();
    return std::string((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
}

void writeText(const std::filesystem::path& path, const std::string& text) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
}

void writeBytes(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
}

bool tryLoad(const std::filesystem::path& path, std::optional<GraphDocument>& document,
             std::optional<std::string>& failure) {
    std::error_code errorCode;
    if (!std::filesystem::is_regular_file(path, errorCode)) {
        failure = "RESULT: FAILED. No graph document at " + path.string() + ".";
        return false;
    }

    auto loaded = documentJson::tryDeserialize(readText(path));
    if (loaded.document) {
        document = std::move(*loaded.document);
        return true;
    }

    failure = "RESULT: FAILED. " +
              (loaded.error ? loaded.error->message : std::string("malformed document"));
    return false;
}

std::string padRight(std::string text, std::size_t width) {
    if (text.size() >= width) return text;
    text.append(width - text.size(), ' ');
    return text;
}

std::string describe(const GraphDiagnostic& diagnostic, const GraphDocument& document) {
    std::string where;
    if (diagnostic.nodeId) {
        const auto* node = document.node(*diagnostic.nodeId);
        where = " [node " + *diagnostic.nodeId;
        if (node != nullptr) where += " " + node->definition;
        if (diagnostic.pinId) where += " pin " + *diagnostic.pinId;
        where += "]";
    }

    std::string related;
    if (!diagnostic.relatedNodes.empty()) {
        related = " (also ";
        for (std::size_t i = 0; i < diagnostic.relatedNodes.size(); ++i) {
            if (i > 0) related += ", ";
            related += diagnostic.relatedNodes[i];
        }
        related += ")";
    }

    const auto severity = diagnostic.severity == GraphSeverity::Error ? "error" : "warning";
    return std::string("  ") + severity + " " + diagnostic.code + ": " + diagnostic.message +
           where + related;
}

}

papyrus::ScriptIndex graphIndexFor(const std::filesystem::path* graphPath,
                                   const std::string* imports,
                                   const std::vector<std::filesystem::path>& baseImports) {
    std::vector<std::filesystem::path> roots;

    if (graphPath != nullptr && !graphPath->empty()) {
        roots.push_back(graphPath->parent_path());
    }

    if (imports != nullptr) {
        std::string current;
        for (const char ch : *imports) {
            if (ch == ';') {
                if (!current.empty()) roots.push_back(std::filesystem::path(current));
                current.clear();
            } else {
                current.push_back(ch);
            }
        }
        if (!current.empty()) roots.push_back(std::filesystem::path(current));
    }

    for (const auto& root : baseImports) roots.push_back(root);

    papyrus::ScriptIndex index;
    std::error_code errorCode;
    for (const auto& root : roots) {
        if (!std::filesystem::is_directory(root, errorCode)) continue;
        bool seen = false;
        for (const auto& existing : index.roots()) {
            if (iequals(existing.string(), root.string())) {
                seen = true;
                break;
            }
        }
        if (!seen) index.addRoot(root);
    }
    return index;
}

std::string GraphToolService::validate(const std::filesystem::path& graphPath,
                                       const std::string* imports,
                                       const std::vector<std::filesystem::path>& baseImports) {
    std::optional<GraphDocument> document;
    std::optional<std::string> failure;
    if (!tryLoad(graphPath, document, failure)) return *failure;

    auto index = graphIndexFor(&graphPath, imports, baseImports);
    NodePalette palette(index);
    GraphCompiler compiler(index, &palette);
    const auto validation = compiler.validate(*document);

    std::ostringstream text;
    const std::size_t errors = validation.errors().size();
    text << (validation.ok()
                 ? "RESULT: OK. " + std::to_string(document->nodes.size()) + " nodes, " +
                       std::to_string(document->wires.size()) + " wires, no errors."
                 : "RESULT: " + std::to_string(errors) + " error(s) in " +
                       graphPath.filename().string() + ".")
         << "\n";

    for (const auto& diagnostic : validation.diagnostics) {
        text << describe(diagnostic, *document) << "\n";
    }
    if (!validation.sourcesComplete) {
        text << "Note: some types are not on the import roots, so checking was incomplete.\n";
    }

    auto out = text.str();
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}

std::string GraphToolService::compile(const std::filesystem::path& graphPath,
                                      const std::filesystem::path* output,
                                      const std::string* imports, bool sourceOnly,
                                      const std::vector<std::filesystem::path>& baseImports) {
    std::optional<GraphDocument> document;
    std::optional<std::string> failure;
    if (!tryLoad(graphPath, document, failure)) return *failure;

    auto index = graphIndexFor(&graphPath, imports, baseImports);
    NodePalette palette(index);
    GraphCompiler compiler(index, &palette);
    GraphCompileOptions options;
    options.stopAfterSource = sourceOnly;
    auto documentValue = std::move(*document);
    const auto result = compiler.compile(documentValue, options);

    std::ostringstream text;
    const auto errors = result.errors();
    if (!errors.empty()) {
        text << "RESULT: FAILED. " << errors.size() << " error(s) in "
             << graphPath.filename().string() << ".\n";
        for (const auto& diagnostic : result.diagnostics) {
            text << describe(diagnostic, documentValue) << "\n";
        }
        if (result.source) text << "\nGenerated source:\n" << *result.source << "\n";
        auto out = text.str();
        while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
        return out;
    }

    std::vector<std::string> written;
    if (output != nullptr && !output->empty()) {
        std::filesystem::create_directories(*output);
        const auto& name = documentValue.header.scriptName;

        const auto pscPath = *output / (name + ".psc");
        writeText(pscPath, result.source.value_or(""));
        written.push_back(pscPath.string());

        if (result.pex != nullptr) {
            const auto pexPath = *output / (name + ".pex");
            writeBytes(pexPath, result.pex->toBytes());
            written.push_back(pexPath.string());
        }
    }

    text << (sourceOnly
                 ? "RESULT: OK. Generated source for " + documentValue.header.scriptName + "."
                 : "RESULT: OK. Compiled " + documentValue.header.scriptName + ".")
         << "\n";

    for (const auto& path : written) text << "Wrote " << path << "\n";
    for (const auto& diagnostic : result.diagnostics) {
        if (diagnostic.severity == GraphSeverity::Warning) {
            text << describe(diagnostic, documentValue) << "\n";
        }
    }

    if (written.empty() && result.source) text << "\n" << *result.source << "\n";

    auto out = text.str();
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}

std::string GraphToolService::searchPalette(const std::string& query,
                                            const std::string* imports, int limit,
                                            const std::vector<std::filesystem::path>& baseImports) {
    auto index = graphIndexFor(nullptr, imports, baseImports);
    NodePalette palette(index);
    const auto result = palette.search(query, limit <= 0 ? 30 : limit);

    std::ostringstream text;
    text << "RESULT: " << result.entries.size() << " of " << result.total << " match '" << query
         << "'.\n";
    for (const auto& entry : result.entries) {
        text << "  " << entry.id << "\n      " << entry.signature << "\n";
    }
    if (result.truncated()) {
        text << "(" << (result.total - static_cast<int>(result.entries.size()))
             << " more not shown.)\n";
    }

    auto out = text.str();
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}

std::string GraphToolService::describeNode(const std::string& nodeType,
                                           const std::string* imports,
                                           const std::vector<std::filesystem::path>& baseImports) {
    auto index = graphIndexFor(nullptr, imports, baseImports);
    NodePalette palette(index);
    const auto* definition = palette.find(nodeType);
    if (definition == nullptr) {
        return "RESULT: FAILED. No node type '" + nodeType + "' on this palette.";
    }

    std::ostringstream text;
    text << "RESULT: " << definition->id << "\n";
    text << "  " << definition->title << " (" << graphNodeKindName(definition->kind) << ", "
         << definition->category << ")\n";
    if (definition->summary) text << "  " << *definition->summary << "\n";
    text << (definition->isPure
                 ? "  Pure: evaluates inline, no control flow pins.\n"
                 : "  Sequenced: has control flow pins.\n");

    for (const auto& pin : definition->pins) {
        const auto kind = pin.kind == PinKind::Exec
                              ? std::string("exec")
                              : (pin.type ? pin.type->toString() : std::string("value"));
        std::string optional;
        if (pin.isOptional) {
            optional = " (optional, default " + (pin.declaredDefault.value_or("None")) + ")";
        }
        text << "    " << padRight(pin.direction == PinDirection::In ? "In" : "Out", 3) << " "
             << padRight(pin.id, 24) << " " << kind << optional << "\n";
    }

    auto out = text.str();
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}

}

namespace fo4::graph {

namespace {

using ojson = nlohmann::ordered_json;

GraphJsonResult done(const ojson& value) {
    return GraphJsonResult{GraphJsonStatus::Ok,
                           value.dump(2, ' ', false, ojson::error_handler_t::replace)};
}

GraphJsonResult failure(GraphJsonStatus status, std::string message) {
    return GraphJsonResult{status, std::move(message)};
}

std::string utf8(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return std::string(text.begin(), text.end());
}

std::string pascalKind(GraphNodeKind kind) {
    std::string name(graphNodeKindName(kind));
    if (!name.empty()) name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
    return name;
}

bool blank(std::string_view text) {
    return std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isspace(c); });
}

bool ordinalIgnoreCaseLess(const std::string& left, const std::string& right) {
    const auto size = std::min(left.size(), right.size());
    for (std::size_t i = 0; i < size; ++i) {
        const auto a = std::toupper(static_cast<unsigned char>(left[i]));
        const auto b = std::toupper(static_cast<unsigned char>(right[i]));
        if (a != b) return a < b;
    }
    return left.size() < right.size();
}

ojson diagnosticJson(const GraphDiagnostic& diagnostic) {
    ojson out = ojson::object();
    out["code"] = diagnostic.code;
    out["severity"] = diagnostic.severity == GraphSeverity::Error ? "error" : "warning";
    out["message"] = diagnostic.message;
    if (diagnostic.nodeId) out["nodeId"] = *diagnostic.nodeId;
    if (diagnostic.pinId) out["pinId"] = *diagnostic.pinId;
    if (diagnostic.wireId) out["wireId"] = *diagnostic.wireId;
    out["relatedNodes"] = diagnostic.relatedNodes;
    out["line"] = diagnostic.sourceLine;
    return out;
}

ojson diagnosticsJson(const std::vector<GraphDiagnostic>& diagnostics) {
    ojson out = ojson::array();
    for (const auto& diagnostic : diagnostics) out.push_back(diagnosticJson(diagnostic));
    return out;
}

bool hasError(const std::vector<GraphDiagnostic>& diagnostics) {
    return std::any_of(diagnostics.begin(), diagnostics.end(), [](const GraphDiagnostic& d) {
        return d.severity == GraphSeverity::Error;
    });
}

GraphJsonResult diagnosticsResult(const std::vector<GraphDiagnostic>& diagnostics) {
    ojson out = ojson::object();
    out["diagnostics"] = diagnosticsJson(diagnostics);
    out["ok"] = !hasError(diagnostics);
    return done(out);
}

GraphJsonResult loadFailureResult(const documentJson::LoadResult& loaded) {
    return diagnosticsResult(loaded.error ? std::vector<GraphDiagnostic>{*loaded.error}
                                          : std::vector<GraphDiagnostic>{});
}

GraphJsonResult parseFailure(const documentJson::LoadResult& loaded) {
    return failure(GraphJsonStatus::Parse,
                   loaded.error ? loaded.error->message
                                : std::string("The graph document could not be read."));
}

ojson pinJson(const PinDefinition& pin) {
    ojson out = ojson::object();
    out["id"] = pin.id;
    out["name"] = pin.label.empty() ? pin.id : pin.label;
    out["kind"] = pin.kind == PinKind::Exec ? "exec" : "data";
    out["dir"] = pin.direction == PinDirection::In ? "in" : "out";
    out["dataType"] = pin.type ? pin.type->toString() : std::string();
    out["optional"] = pin.isOptional;
    if (pin.declaredDefault) out["defaultLiteral"] = *pin.declaredDefault;
    if (pin.description) out["description"] = *pin.description;
    return out;
}

ojson definitionJson(const NodeDefinition& definition) {
    ojson out = ojson::object();
    out["type"] = definition.id;
    out["label"] = definition.title;
    out["category"] = definition.category;
    out["kind"] = pascalKind(definition.kind);
    if (definition.summary) out["summary"] = *definition.summary;
    out["isPure"] = definition.isPure;
    out["isGlobal"] = definition.isGlobal;
    if (definition.ownerScript) out["script"] = *definition.ownerScript;
    ojson pins = ojson::array();
    for (const auto& pin : definition.pins) pins.push_back(pinJson(pin));
    out["pins"] = std::move(pins);
    return out;
}

struct Session {
    papyrus::ScriptIndex index;
    NodePalette palette;
    GraphCompiler compiler;

    Session(const std::string* imports, const GraphJsonService::Roots& baseImports)
        : index(graphIndexFor(nullptr, imports, baseImports)),
          palette(index),
          compiler(index, &palette) {}
};

void writeTextChecked(const std::filesystem::path& path, const std::string& text) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    stream.flush();
    if (!stream) throw std::runtime_error("Could not write '" + utf8(path) + "'.");
}

}

GraphJsonResult GraphJsonService::validate(std::string_view json, const std::string* imports,
                                           const Roots& baseImports) {
    auto loaded = documentJson::tryDeserialize(json);
    if (!loaded.document) return loadFailureResult(loaded);

    Session session(imports, baseImports);
    return diagnosticsResult(session.compiler.validate(*loaded.document).diagnostics);
}

GraphJsonResult GraphJsonService::compile(std::string_view json,
                                          const std::filesystem::path* outputDir,
                                          const std::string* imports, bool sourceOnly,
                                          const Roots& baseImports) {
    auto loaded = documentJson::tryDeserialize(json);
    if (!loaded.document) return loadFailureResult(loaded);

    Session session(imports, baseImports);
    GraphCompileOptions options;
    options.stopAfterSource = sourceOnly;
    auto& document = *loaded.document;
    const auto result = session.compiler.compile(document, options);

    ojson out = ojson::object();
    if (result.source) out["source"] = *result.source;
    out["diagnostics"] = diagnosticsJson(result.diagnostics);
    out["ok"] = sourceOnly ? !hasError(result.diagnostics) : result.success();

    if (!sourceOnly && result.success() && outputDir != nullptr && !outputDir->empty()) {
        try {
            std::filesystem::create_directories(*outputDir);
            const auto& name = document.header.scriptName;
            const auto pexPath = *outputDir / (name + ".pex");
            const auto bytes = result.pex->toBytes();
            writeTextChecked(pexPath, std::string(bytes.begin(), bytes.end()));
            writeTextChecked(*outputDir / (name + ".psc"), result.source.value_or(""));
            out["written"] = utf8(pexPath);
        } catch (const std::exception& error) {
            return failure(GraphJsonStatus::Io, error.what());
        }
    }
    return done(out);
}

GraphJsonResult GraphJsonService::linearize(std::string_view json, const std::string* imports,
                                            const Roots& baseImports) {
    auto loaded = documentJson::tryDeserialize(json);
    if (!loaded.document) return loadFailureResult(loaded);

    Session session(imports, baseImports);
    GraphCompileOptions options;
    options.stopAfterSource = true;
    const auto result = session.compiler.compile(*loaded.document, options);

    ojson out = ojson::object();
    if (result.ir) out["ir"] = ojson::parse(irJson::serialize(*result.ir));
    out["diagnostics"] = diagnosticsJson(result.diagnostics);
    out["ok"] = result.ir != nullptr && !hasError(result.diagnostics);
    return done(out);
}

GraphJsonResult GraphJsonService::corePalette(const std::string* imports, const Roots& baseImports) {
    Session session(imports, baseImports);

    ojson builtins = ojson::array();
    for (const auto& definition : session.palette.builtins()) {
        builtins.push_back(definitionJson(definition));
    }

    auto names = session.palette.scriptNames();
    std::stable_sort(names.begin(), names.end(), ordinalIgnoreCaseLess);

    const auto stats = session.palette.wikiStats();
    ojson wiki = ojson::object();
    wiki["available"] = stats.available();
    wiki["pages"] = stats.pagesIndexed;

    ojson out = ojson::object();
    out["version"] = GraphDocument::kCurrentSchema;
    out["builtins"] = std::move(builtins);
    out["scripts"] = names;
    out["wiki"] = std::move(wiki);
    return done(out);
}

GraphJsonResult GraphJsonService::searchPalette(std::string_view kind, std::string_view query,
                                                std::string_view scriptFilter, int limit,
                                                const std::string* imports,
                                                const Roots& baseImports) {
    Session session(imports, baseImports);
    std::optional<std::string_view> filter;
    if (!blank(scriptFilter)) filter = scriptFilter;
    const auto result = session.palette.search(query, limit <= 0 ? 50 : limit, filter);

    const bool filterKind = !blank(kind) && kind != "any";
    ojson entries = ojson::array();
    for (const auto& entry : result.entries) {
        const auto entryKind = pascalKind(entry.kind);
        if (filterKind && !equalsIgnoreCase(entryKind, kind)) continue;
        ojson row = ojson::object();
        row["id"] = entry.id;
        row["title"] = entry.title;
        row["category"] = entry.category;
        row["kind"] = entryKind;
        row["signature"] = entry.signature;
        row["isPure"] = entry.isPure;
        entries.push_back(std::move(row));
    }

    ojson out = ojson::object();
    out["entries"] = std::move(entries);
    out["total"] = result.total;
    return done(out);
}

GraphJsonResult GraphJsonService::describeNode(const std::string& nodeType,
                                               const std::string* imports,
                                               const Roots& baseImports) {
    Session session(imports, baseImports);
    const auto* definition = session.palette.find(nodeType);
    if (definition == nullptr) {
        return failure(GraphJsonStatus::NotFound,
                       "no node type '" + nodeType + "' on this palette");
    }
    return done(definitionJson(*definition));
}

GraphJsonResult GraphJsonService::loadScript(const std::filesystem::path& scriptPath,
                                             const std::string* imports, const Roots& baseImports) {
    const auto index = graphIndexFor(&scriptPath, imports, baseImports);
    const auto loaded = GraphScriptLoader::load(scriptPath, index.roots());
    if (loaded.failure) return failure(GraphJsonStatus::Parse, *loaded.failure);

    ojson out = ojson::object();
    out["ok"] = loaded.success();
    if (loaded.document) out["document"] = ojson::parse(documentJson::serialize(*loaded.document));
    out["diagnostics"] = diagnosticsJson(loaded.diagnostics);
    return done(out);
}

GraphJsonResult GraphJsonService::normalize(std::string_view json) {
    const auto loaded = documentJson::tryDeserialize(json);
    if (!loaded.document) return parseFailure(loaded);
    return GraphJsonResult{GraphJsonStatus::Ok, documentJson::serialize(*loaded.document)};
}

GraphJsonResult GraphJsonService::loadDocument(const std::filesystem::path& path) {
    std::error_code errorCode;
    if (!std::filesystem::is_regular_file(path, errorCode)) {
        return failure(GraphJsonStatus::Io, "no file at " + utf8(path));
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return failure(GraphJsonStatus::Io, "could not read " + utf8(path));
    std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);

    const auto loaded = documentJson::tryDeserialize(text);
    if (!loaded.document) return parseFailure(loaded);
    return GraphJsonResult{GraphJsonStatus::Ok, std::move(text)};
}

GraphJsonResult GraphJsonService::save(std::string_view json, const std::filesystem::path& path) {
    const auto loaded = documentJson::tryDeserialize(json);
    if (!loaded.document) return parseFailure(loaded);
    try {
        documentJson::saveFile(*loaded.document, path);
    } catch (const std::exception& error) {
        return failure(GraphJsonStatus::Io, error.what());
    }
    return GraphJsonResult{};
}

}

namespace fo4::graph::irJson {

namespace {

using ojson = nlohmann::ordered_json;

ojson expression(const std::shared_ptr<ir::IrExpression>& value);
ojson statements(const std::vector<std::shared_ptr<ir::IrStatement>>& body);

void origin(ojson& out, const ir::IrNode& node) {
    if (node.nodeId) out["nodeId"] = *node.nodeId;
    if (node.pinId) out["pinId"] = *node.pinId;
}

void optionalText(ojson& out, const char* key, const std::optional<std::string>& value) {
    if (value) out[key] = *value;
}

void child(ojson& out, const char* key, const std::shared_ptr<ir::IrExpression>& value) {
    if (value) out[key] = expression(value);
}

const char* expressionKind(const ir::IrExpression& raw) {
    if (dynamic_cast<const ir::IrLiteral*>(&raw)) return "literal";
    if (dynamic_cast<const ir::IrName*>(&raw)) return "name";
    if (dynamic_cast<const ir::IrSelf*>(&raw)) return "self";
    if (dynamic_cast<const ir::IrParent*>(&raw)) return "parent";
    if (dynamic_cast<const ir::IrMember*>(&raw)) return "member";
    if (dynamic_cast<const ir::IrIndex*>(&raw)) return "index";
    if (dynamic_cast<const ir::IrCall*>(&raw)) return "call";
    if (dynamic_cast<const ir::IrUnary*>(&raw)) return "unary";
    if (dynamic_cast<const ir::IrBinary*>(&raw)) return "binary";
    if (dynamic_cast<const ir::IrCast*>(&raw)) return "cast";
    if (dynamic_cast<const ir::IrTypeCheck*>(&raw)) return "typeCheck";
    if (dynamic_cast<const ir::IrNewArray*>(&raw)) return "newArray";
    if (dynamic_cast<const ir::IrNewStruct*>(&raw)) return "newStruct";
    return "unknown";
}

ojson expression(const std::shared_ptr<ir::IrExpression>& value) {
    if (!value) return ojson(nullptr);
    const auto& raw = *value;
    ojson out = ojson::object();
    out["kind"] = expressionKind(raw);
    origin(out, raw);
    out["typeName"] = raw.typeName;
    out["isArray"] = raw.isArray;

    if (const auto* pLiteral = dynamic_cast<const ir::IrLiteral*>(&raw)) {
        out["text"] = pLiteral->text;
    } else if (const auto* pName = dynamic_cast<const ir::IrName*>(&raw)) {
        out["name"] = pName->name;
    } else if (const auto* pMember = dynamic_cast<const ir::IrMember*>(&raw)) {
        child(out, "target", pMember->target);
        out["name"] = pMember->name;
    } else if (const auto* pIndex = dynamic_cast<const ir::IrIndex*>(&raw)) {
        child(out, "target", pIndex->target);
        child(out, "index", pIndex->index);
    } else if (const auto* pCall = dynamic_cast<const ir::IrCall*>(&raw)) {
        child(out, "receiver", pCall->receiver);
        out["name"] = pCall->name;
        out["isGlobal"] = pCall->isGlobal;
        ojson arguments = ojson::array();
        for (const auto& argument : pCall->arguments) {
            ojson item = ojson::object();
            child(item, "value", argument.value);
            optionalText(item, "name", argument.name);
            arguments.push_back(std::move(item));
        }
        out["arguments"] = std::move(arguments);
    } else if (const auto* pUnary = dynamic_cast<const ir::IrUnary*>(&raw)) {
        out["op"] = pUnary->op;
        child(out, "operand", pUnary->operand);
    } else if (const auto* pBinary = dynamic_cast<const ir::IrBinary*>(&raw)) {
        out["op"] = pBinary->op;
        child(out, "left", pBinary->left);
        child(out, "right", pBinary->right);
    } else if (const auto* pCast = dynamic_cast<const ir::IrCast*>(&raw)) {
        child(out, "value", pCast->value);
        out["targetType"] = pCast->targetType;
        out["targetIsArray"] = pCast->targetIsArray;
    } else if (const auto* pTypeCheck = dynamic_cast<const ir::IrTypeCheck*>(&raw)) {
        child(out, "value", pTypeCheck->value);
        out["targetType"] = pTypeCheck->targetType;
        out["targetIsArray"] = pTypeCheck->targetIsArray;
    } else if (const auto* pNewArray = dynamic_cast<const ir::IrNewArray*>(&raw)) {
        out["elementType"] = pNewArray->elementType;
        child(out, "size", pNewArray->size);
    } else if (const auto* pNewStruct = dynamic_cast<const ir::IrNewStruct*>(&raw)) {
        out["structName"] = pNewStruct->structName;
    }
    return out;
}

ojson statement(const std::shared_ptr<ir::IrStatement>& value) {
    if (!value) return ojson(nullptr);
    const auto& raw = *value;
    ojson out = ojson::object();
    if (const auto* pDefine = dynamic_cast<const ir::IrDefine*>(&raw)) {
        out["kind"] = "define";
        origin(out, raw);
        out["name"] = pDefine->name;
        out["typeName"] = pDefine->typeName;
        out["isArray"] = pDefine->isArray;
        child(out, "value", pDefine->value);
    } else if (const auto* pAssign = dynamic_cast<const ir::IrAssign*>(&raw)) {
        out["kind"] = "assign";
        origin(out, raw);
        child(out, "target", pAssign->target);
        child(out, "value", pAssign->value);
    } else if (const auto* pExpressionStatement = dynamic_cast<const ir::IrExpressionStatement*>(&raw)) {
        out["kind"] = "expression";
        origin(out, raw);
        child(out, "expression", pExpressionStatement->expression);
    } else if (const auto* pReturn = dynamic_cast<const ir::IrReturn*>(&raw)) {
        out["kind"] = "return";
        origin(out, raw);
        child(out, "value", pReturn->value);
    } else if (const auto* pIf = dynamic_cast<const ir::IrIf*>(&raw)) {
        out["kind"] = "if";
        origin(out, raw);
        ojson branches = ojson::array();
        for (const auto& branch : pIf->branches) {
            ojson item = ojson::object();
            child(item, "condition", branch.condition);
            item["body"] = statements(branch.body);
            branches.push_back(std::move(item));
        }
        out["branches"] = std::move(branches);
        out["elseBody"] = statements(pIf->elseBody);
    } else if (const auto* pWhile = dynamic_cast<const ir::IrWhile*>(&raw)) {
        out["kind"] = "while";
        origin(out, raw);
        child(out, "condition", pWhile->condition);
        out["body"] = statements(pWhile->body);
    } else {
        out["kind"] = "unknown";
        origin(out, raw);
    }
    return out;
}

ojson statements(const std::vector<std::shared_ptr<ir::IrStatement>>& body) {
    ojson out = ojson::array();
    for (const auto& item : body) out.push_back(statement(item));
    return out;
}

template <typename Item>
ojson typedNames(const std::vector<Item>& items) {
    ojson out = ojson::array();
    for (const auto& item : items) {
        ojson row = ojson::object();
        row["name"] = item.name;
        row["typeName"] = item.typeName;
        row["isArray"] = item.isArray;
        out.push_back(std::move(row));
    }
    return out;
}

template <typename Item>
ojson declarations(const std::vector<Item>& items) {
    ojson out = ojson::array();
    for (const auto& item : items) {
        ojson row = ojson::object();
        row["name"] = item.name;
        row["typeName"] = item.typeName;
        row["isArray"] = item.isArray;
        row["flags"] = item.flags;
        optionalText(row, "initialText", item.initialText);
        out.push_back(std::move(row));
    }
    return out;
}

ojson callable(const ir::IrCallable& value) {
    ojson out = ojson::object();
    out["name"] = value.name;
    out["entryNodeId"] = value.entryNodeId;
    out["isEvent"] = value.isEvent;
    out["isGlobal"] = value.isGlobal;
    optionalText(out, "remoteObjectType", value.remoteObjectType);
    optionalText(out, "stateName", value.stateName);
    optionalText(out, "returnTypeName", value.returnTypeName);
    out["returnIsArray"] = value.returnIsArray;
    ojson parameters = ojson::array();
    for (const auto& parameter : value.parameters) {
        ojson row = ojson::object();
        row["name"] = parameter.name;
        row["typeName"] = parameter.typeName;
        row["isArray"] = parameter.isArray;
        optionalText(row, "defaultText", parameter.defaultText);
        parameters.push_back(std::move(row));
    }
    out["parameters"] = std::move(parameters);
    out["locals"] = typedNames(value.locals);
    out["body"] = statements(value.body);
    return out;
}

}

std::string serialize(const ir::IrScript& script, bool indented) {
    ojson out = ojson::object();
    out["name"] = script.name;
    optionalText(out, "extends", script.extends);
    out["flags"] = script.flags;
    out["imports"] = script.imports;
    optionalText(out, "docComment", script.docComment);

    ojson structs = ojson::array();
    for (const auto& item : script.structs) {
        ojson row = ojson::object();
        row["name"] = item.name;
        row["members"] = typedNames(item.members);
        structs.push_back(std::move(row));
    }
    out["structs"] = std::move(structs);
    out["variables"] = declarations(script.variables);
    out["properties"] = declarations(script.properties);

    ojson callables = ojson::array();
    for (const auto& item : script.callables) callables.push_back(callable(item));
    out["callables"] = std::move(callables);

    optionalText(out, "autoState", script.autoState);
    out["customEvents"] = script.customEvents;
    return out.dump(indented ? 2 : -1, ' ', false, ojson::error_handler_t::replace);
}

}

namespace fo4::graph {

namespace {

bool pathEquals(const std::filesystem::path& a, const std::filesystem::path& b) {
    return iequals(a.string(), b.string());
}

std::string lowerExtension(const std::filesystem::path& path) {
    const auto extension = path.extension().string();
    std::string out;
    for (const char ch : extension) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    return out;
}

std::vector<std::uint8_t> readBytes(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw std::runtime_error("could not read " + path.string());
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(stream)),
                                     std::istreambuf_iterator<char>());
}

std::string readTextChecked(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw std::runtime_error("could not read " + path.string());
    return std::string((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
}

}

bool GraphScriptLoader::isScript(const std::filesystem::path& path) {
    const auto extension = lowerExtension(path);
    return extension == ".psc" || extension == ".pex";
}

GraphScriptLoadResult GraphScriptLoader::load(
    const std::filesystem::path& path, const std::vector<std::filesystem::path>& roots) {
    std::error_code errorCode;
    if (!std::filesystem::is_regular_file(path, errorCode)) {
        return failed("There is no file at " + path.string() + ".");
    }

    const auto extension = lowerExtension(path);
    std::string text;
    if (extension == ".pex") {
        try {
            const auto pex = fo4::pex::PexFile::fromBytes(readBytes(path));
            text = papyrus::Decompiler::toSource(pex);
        } catch (const std::exception& e) {
            return failed(path.filename().string() + " could not be decompiled: " + e.what());
        }

        if (text.find(".code") != std::string::npos ||
            text.find("[decompile failed") != std::string::npos) {
            return failed(path.filename().string() +
                          " has a function the decompiler could not turn back into Papyrus, so it "
                          "came back as an assembly listing. Read it in the Papyrus panel instead.");
        }
    } else if (extension == ".psc") {
        try {
            text = readTextChecked(path);
        } catch (const std::exception& e) {
            return failed(path.filename().string() + " could not be read: " + e.what());
        }
    } else {
        return failed(path.filename().string() + " is not a .psc or a .pex.");
    }

    const auto fileName = path.filename().string();
    const auto parsed = papyrus::Parser::parse(text, fileName);
    papyrus::ScriptIndex index;
    for (const auto& root : rootsFor(path, roots)) index.addRoot(root);

    GraphLifter lifter(index);
    auto lifted = lifter.lift(parsed);

    GraphScriptLoadResult result;
    if (lifted.success()) result.document = std::move(lifted.document);
    result.diagnostics = std::move(lifted.diagnostics);
    return result;
}

std::vector<std::filesystem::path> GraphScriptLoader::rootsFor(
    const std::filesystem::path& path, const std::vector<std::filesystem::path>& roots) {
    std::vector<std::filesystem::path> list;
    std::error_code errorCode;
    for (const auto& root : roots) {
        if (std::filesystem::is_directory(root, errorCode)) list.push_back(root);
    }

    const auto folder = std::filesystem::absolute(path).parent_path();
    bool seen = false;
    for (const auto& existing : list) {
        if (pathEquals(existing, folder)) {
            seen = true;
            break;
        }
    }
    if (!seen) list.insert(list.begin(), folder);
    return list;
}

GraphScriptLoadResult GraphScriptLoader::failed(std::string message) {
    GraphScriptLoadResult result;
    result.failure = std::move(message);
    return result;
}

}
