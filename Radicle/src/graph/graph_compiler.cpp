#include <fo4/graph/graph_compiler.hpp>
#include <fo4/io/path_text.hpp>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>
#include <fo4/io/atomic_write.hpp>
#include <fo4/papyrus/parser.hpp>
#include <fo4/graph/graph_diagnostic.hpp>
#include <climits>
#include <fo4/papyrus/diagnostic.hpp>
#include <algorithm>

namespace fo4::graph {

namespace {

bool isBlank(std::string_view text) {
    for (const char ch : text) {
        if (!std::isspace(static_cast<unsigned char>(ch))) return false;
    }
    return true;
}

std::string lower(std::string_view text) {
    std::string out(text);
    for (auto& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

std::string randomHex() {
    std::random_device device;
    std::string out;
    out.reserve(32);
    for (int i = 0; i < 32; ++i) {
        const auto value = device() & 0x0F;
        out.push_back(value < 10 ? static_cast<char>('0' + value)
                                 : static_cast<char>('a' + value - 10));
    }
    return out;
}

void writeTextFile(const std::filesystem::path& path, const std::string& text) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) throw std::runtime_error("Could not write " + fo4::io::utf8(path));
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
}

class ScratchBase {
public:
    ~ScratchBase() { clear(); }

    std::filesystem::path root() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (root_.empty()) {
            const auto parent = parentPath();
            sweepOld(parent);
            root_ = parent / ("p-" + randomHex());
        }
        return root_;
    }

    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (root_.empty()) return;
        std::error_code ignored;
        std::filesystem::remove_all(root_, ignored);
        root_.clear();
    }

    static std::filesystem::path parentPath() {
        return std::filesystem::temp_directory_path() / "fo4re-graph-scratch";
    }

private:
    static void sweepOld(const std::filesystem::path& parent) {
        std::error_code error;
        const auto cutoff = std::filesystem::file_time_type::clock::now() - std::chrono::hours(24);
        std::size_t examined = 0;
        for (std::filesystem::directory_iterator it(parent, error), end;
             !error && it != end && examined < 64; it.increment(error)) {
            std::error_code entryError;
            if (!it->is_directory(entryError)) continue;
            ++examined;
            if (std::filesystem::last_write_time(it->path(), entryError) < cutoff && !entryError) {
                std::filesystem::remove_all(it->path(), entryError);
            }
        }
    }

    std::mutex mutex_;
    std::filesystem::path root_;
};

ScratchBase& scratchBase() {
    static ScratchBase base;
    return base;
}

bool hasError(const std::vector<GraphDiagnostic>& diagnostics) {
    for (const auto& diagnostic : diagnostics) {
        if (diagnostic.severity == GraphSeverity::Error) return true;
    }
    return false;
}

}

std::filesystem::path GraphCompiler::scratchRoot() { return scratchBase().root(); }

void GraphCompiler::clearScratch() { scratchBase().clear(); }

GraphCompiler::GraphCompiler(papyrus::ScriptIndex& index, NodePalette* palette)
    : index_(index) {
    if (palette) {
        palette_ = palette;
    } else {
        ownedPalette_ = std::make_unique<NodePalette>(index);
        palette_ = ownedPalette_.get();
    }
}

papyrus::ScriptIndex GraphCompiler::indexFor(
    const std::vector<std::filesystem::path>& roots) {
    papyrus::ScriptIndex index;
    for (const auto& root : roots) index.addRoot(root);
    return index;
}

GraphValidation GraphCompiler::validate(GraphDocument& document) {
    GraphValidator validator(index_, *palette_);
    return validator.validate(document);
}

GraphCompileResult GraphCompiler::compile(GraphDocument& document, GraphCompileOptions options) {
    auto validation = validate(document);
    std::vector<GraphDiagnostic> problems = validation.diagnostics;
    if (!validation.ok()) {
        GraphCompileResult result;
        result.diagnostics = std::move(problems);
        result.sourcesComplete = validation.sourcesComplete;
        return result;
    }

    const auto owner = ownerScriptFor(document);
    GraphTypeResolver types(index_, document.header.scriptName, document.header.extends);
    GraphLinearizer linearizer(document, validation, types,
                               owner ? &*owner : nullptr);

    auto ir = linearizer.lower(index_);
    const auto& linearizerDiagnostics = linearizer.diagnostics();
    problems.insert(problems.end(), linearizerDiagnostics.begin(), linearizerDiagnostics.end());

    if (ir == nullptr || hasError(problems)) {
        GraphCompileResult result;
        result.ir = std::move(ir);
        result.diagnostics = std::move(problems);
        result.sourcesComplete = types.sourcesComplete();
        return result;
    }

    PapyrusSourceWriter writer(options.writer);
    GraphSourceMap map;
    const std::string source = writer.write(*ir, map);
    if (options.stopAfterSource) {
        GraphCompileResult result;
        result.source = source;
        result.sourceMap = std::move(map);
        result.ir = std::move(ir);
        result.diagnostics = std::move(problems);
        result.sourcesComplete = types.sourcesComplete();
        return result;
    }

    const auto fileName = document.header.scriptName + ".psc";
    publishForSelfReference(document.header.scriptName, source);

    auto parsed = papyrus::Parser::parse(source, fileName);
    auto compiled = papyrus::compileScript(index_, &parsed, fileName, options.papyrus);

    auto papyrusDiagnostics = std::move(compiled.diagnostics);
    for (const auto& diagnostic : papyrusDiagnostics) {
        problems.push_back(mapBack(diagnostic, map, options));
    }

    GraphCompileResult result;
    result.source = source;
    result.sourceMap = std::move(map);
    result.ir = std::move(ir);
    result.pex = std::move(compiled.pex);
    result.diagnostics = std::move(problems);
    result.papyrusDiagnostics = std::move(papyrusDiagnostics);
    result.sourcesComplete = types.sourcesComplete() && compiled.sourcesComplete;
    return result;
}

GraphCompileResult GraphCompiler::compileFile(const std::filesystem::path& graphPath,
                                              GraphCompileOptions options) {
    std::ifstream stream(graphPath, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(stream)),
                           std::istreambuf_iterator<char>());
    auto loaded = documentJson::tryDeserialize(text);

    if (!loaded.document) {
        GraphCompileResult result;
        if (loaded.error) result.diagnostics.push_back(*loaded.error);
        return result;
    }

    return compile(*loaded.document, std::move(options));
}

GraphCompileResult GraphCompiler::compileToFile(GraphDocument& document,
                                                const std::filesystem::path& pscPath,
                                                std::optional<std::filesystem::path> pexPath,
                                                GraphCompileOptions options) {
    auto result = compile(document, std::move(options));
    if (!result.source) return result;

    const auto directory = pscPath.parent_path();
    if (!directory.empty()) std::filesystem::create_directories(directory);
    writeTextFile(pscPath, *result.source);

    if (!result.pex) return result;
    auto target = pexPath.value_or(pscPath);
    if (!pexPath) target.replace_extension(".pex");
    const auto bytes = result.pex->toBytes();
    fo4::io::write_file_atomic(target, std::as_bytes(std::span(bytes)));
    return result;
}

void GraphCompiler::publishForSelfReference(const std::string& scriptName,
                                            const std::string& source) {
    if (isBlank(scriptName)) return;

    try {
        const auto fileName = [&] {
            std::string out;
            out.reserve(scriptName.size());
            for (const char ch : scriptName) out.push_back(ch == ':' ? '_' : ch);
            return out + ".psc";
        }();

        const auto key = lower(scriptName);
        const auto known = scratchRoots_.find(key);
        if (known != scratchRoots_.end()) {
            const auto existing = known->second / fo4::io::from_utf8(fileName);
            std::filesystem::create_directories(known->second);
            writeTextFile(existing, source);
            index_.invalidate(existing);
            return;
        }

        const auto root = scratchBase().root() / randomHex();
        std::filesystem::create_directories(root);

        const auto path = root / fo4::io::from_utf8(fileName);
        writeTextFile(path, source);

        index_.addRoot(root);
        scratchRoots_[key] = root;
    } catch (const std::exception&) {
    }
}

std::optional<papyrus::Script> GraphCompiler::ownerScriptFor(
    const GraphDocument& document) const {
    if (isBlank(document.header.scriptName)) return std::nullopt;

    std::string header = "Scriptname " + document.header.scriptName;
    if (document.header.extends && !isBlank(*document.header.extends)) {
        header += " extends " + *document.header.extends;
    }
    for (const auto& import : document.header.imports) header += "\nImport " + import;
    header += "\n";
    return papyrus::Parser::parse(header, document.header.scriptName + ".psc");
}

GraphDiagnostic GraphCompiler::mapBack(const papyrus::Diagnostic& diagnostic,
                                       const GraphSourceMap& map,
                                       const GraphCompileOptions& options) {
    const auto severity = diagnostic.severity == papyrus::Severity::Error
                              ? GraphSeverity::Error
                              : GraphSeverity::Warning;

    auto entry = map.find(diagnostic.span.start);
    if (!entry) entry = map.findByLine(diagnostic.span.line);
    if (!entry) entry = map.functionAt(diagnostic.span.start);

    if (entry) {
        const std::string note =
            options.treatPapyrusErrorsAsInternalFaults && severity == GraphSeverity::Error
                ? " The graph validator should have caught this."
                : "";

        GraphDiagnostic result;
        result.code = std::string(codes::kInternalEmitterFault);
        result.severity = severity;
        result.message = diagnostic.message + note;
        result.nodeId = entry->nodeId;
        result.pinId = entry->pinId;
        result.sourceLine = diagnostic.span.line;
        result.papyrusCode = std::string(papyrus::codeString(diagnostic.code));
        return result;
    }

    GraphDiagnostic result;
    result.code = std::string(codes::kInternalEmitterFault);
    result.severity = severity;
    result.message = diagnostic.message + " (generated line " +
                     std::to_string(diagnostic.span.line) +
                     ", which no node claims: this is a defect in the compiler)";
    result.sourceLine = diagnostic.span.line;
    result.papyrusCode = std::string(papyrus::codeString(diagnostic.code));
    return result;
}

}

namespace fo4::graph {
namespace {

}

GraphNameTable::GraphNameTable(papyrus::ScriptIndex* index, const papyrus::Script* owner) {
    for (const auto& [word, kind] : papyrus::Keywords::all()) taken_.insert(word);

    if (index == nullptr || owner == nullptr) return;

    const auto chain = index->baseChain(owner);
    for (const auto* script : chain) {
        for (const auto& function : script->functions) taken_.insert(lower(function.name));
        for (const auto& property : script->properties) taken_.insert(lower(property.name));
        for (const auto& variable : script->variables) taken_.insert(lower(variable.name));
    }
}

void GraphNameTable::reserve(std::string_view name) {
    if (name.empty()) return;
    bool whitespaceOnly = true;
    for (const char c : name) {
        if (!std::isspace(static_cast<unsigned char>(c))) {
            whitespaceOnly = false;
            break;
        }
    }
    if (!whitespaceOnly) taken_.insert(lower(name));
}

bool GraphNameTable::isReserved(std::string_view name) const {
    return !name.empty() && taken_.contains(lower(name));
}

std::string GraphNameTable::allocate(std::string_view hint) {
    const auto stem = clean(hint);

    if (taken_.insert(lower(stem)).second) return stem;

    for (int suffix = 2; suffix < INT_MAX; ++suffix) {
        const auto candidate = stem + std::to_string(suffix);
        if (taken_.insert(lower(candidate)).second) return candidate;
    }

    throw std::runtime_error("Ran out of names, which should not be reachable.");
}

std::string GraphNameTable::clean(std::string_view hint) {
    if (hint.empty()) return "value";
    bool whitespaceOnly = true;
    for (const char c : hint) {
        if (!std::isspace(static_cast<unsigned char>(c))) {
            whitespaceOnly = false;
            break;
        }
    }
    if (whitespaceOnly) return "value";

    std::string kept;
    for (const char c : hint) {
        const auto u = static_cast<unsigned char>(c);
        if (std::isalnum(u) || c == '_') kept.push_back(c);
    }
    if (kept.empty()) return "value";
    if (std::isdigit(static_cast<unsigned char>(kept[0]))) kept = "_" + kept;
    return kept;
}

}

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

bool isBlank(const std::optional<std::string>& text) {
    return !text || std::all_of(text->begin(), text->end(),
                                [](unsigned char c) { return std::isspace(c) != 0; });
}

}

PapyrusSourceWriter::PapyrusSourceWriter(PapyrusSourceWriterOptions options)
    : options_(std::move(options)) {}

int PapyrusSourceWriter::precedence(std::string_view op) {
    if (op == "||") return 1;
    if (op == "&&") return 2;
    if (op == "==" || op == "!=" || op == "<" || op == "<=" || op == ">" || op == ">=") return 3;
    if (op == "+" || op == "-") return 4;
    if (op == "*" || op == "/" || op == "%") return 5;
    return 6;
}

std::string PapyrusSourceWriter::typeText(std::string_view typeName, bool isArray) {
    std::string out = typeName.empty() ? "var" : std::string(typeName);
    if (isArray) out += "[]";
    return out;
}

std::string PapyrusSourceWriter::declarationText(const ir::IrVariable& variable) {
    std::string text = typeText(variable.typeName, variable.isArray) + " " + variable.name;
    if (variable.initialText) text += " = " + *variable.initialText;
    for (const auto& flag : variable.flags) text += " " + flag;
    return text;
}

std::string PapyrusSourceWriter::propertyText(const ir::IrProperty& property) {
    std::string text = typeText(property.typeName, property.isArray) + " Property " + property.name;
    if (property.initialText) text += " = " + *property.initialText;

    const bool autoFlagged = std::any_of(
        property.flags.begin(), property.flags.end(), [](const std::string& flag) {
            return iequals(flag, "Auto") || iequals(flag, "AutoReadOnly");
        });
    if (!autoFlagged) text += " Auto";

    for (const auto& flag : property.flags) text += " " + flag;
    return text;
}

std::string PapyrusSourceWriter::parameterText(const ir::IrParameter& parameter) {
    std::string text = typeText(parameter.typeName, parameter.isArray) + " " + parameter.name;
    return parameter.defaultText ? text + " = " + *parameter.defaultText : text;
}

void PapyrusSourceWriter::line(std::string text) {
    for (int i = 0; i < depth_; ++i) text_.append(options_.indent);
    text_.append(text).append(options_.newLine);
    ++line_;
}

void PapyrusSourceWriter::blank() {
    text_.append(options_.newLine);
    ++line_;
}

void PapyrusSourceWriter::writeHeaderComment() {
    blank();
}

void PapyrusSourceWriter::writeHeaderLine(const ir::IrScript& script) {
    std::string header = "Scriptname " + script.name;
    if (!isBlank(script.extends)) header += " extends " + *script.extends;
    for (const auto& flag : script.flags) header += " " + flag;
    line(std::move(header));
}

void PapyrusSourceWriter::writeStruct(const ir::IrStruct& declared) {
    blank();
    line("struct " + declared.name);
    ++depth_;
    for (const auto& member : declared.members) {
        line(typeText(member.typeName, member.isArray) + " " + member.name);
    }
    depth_--;
    line("endstruct");
}

void PapyrusSourceWriter::writeCallable(const ir::IrCallable& callable) {
    const int start = static_cast<int>(text_.size());
    const int startLine = line_;

    const std::string keyword = callable.isEvent ? "Event" : "Function";
    std::string signature;
    if (!callable.isEvent && callable.returnTypeName) {
        signature += typeText(*callable.returnTypeName, callable.returnIsArray) + " ";
    }
    signature += keyword + " ";
    if (!isBlank(callable.remoteObjectType)) {
        signature += *callable.remoteObjectType + ".";
    }
    signature += callable.name + "(";
    for (std::size_t i = 0; i < callable.parameters.size(); ++i) {
        if (i > 0) signature += ", ";
        signature += parameterText(callable.parameters[i]);
    }
    signature += ")";
    if (callable.isGlobal) signature += " global";

    line(std::move(signature));
    ++depth_;

    for (const auto& local : callable.locals) {
        line(typeText(local.typeName, local.isArray) + " " + local.name);
    }
    if (!callable.locals.empty() && !callable.body.empty()) blank();

    for (const auto& statement : callable.body) writeStatement(*statement);

    depth_--;
    line(callable.isEvent ? "EndEvent" : "EndFunction");

    GraphSourceMapEntry entry;
    entry.start = start;
    entry.length = static_cast<int>(text_.size()) - start;
    entry.line = startLine;
    entry.depth = 0;
    entry.nodeId = callable.entryNodeId;
    map_.add(std::move(entry));
}

void PapyrusSourceWriter::writeStatement(const ir::IrStatement& statement) {
    const int start = static_cast<int>(text_.size());
    const int startLine = line_;

    if (const auto* define = dynamic_cast<const ir::IrDefine*>(&statement)) {
        std::string text = typeText(define->typeName, define->isArray) + " " + define->name;
        if (define->value) text += " = " + expression(*define->value, 0);
        line(std::move(text));
    } else if (const auto* assign = dynamic_cast<const ir::IrAssign*>(&statement)) {
        line(expression(*assign->target, kPostfixPrecedence) + " = " + expression(*assign->value, 0));
    } else if (const auto* exprStmt = dynamic_cast<const ir::IrExpressionStatement*>(&statement)) {
        line(expression(*exprStmt->expression, 0));
    } else if (const auto* ret = dynamic_cast<const ir::IrReturn*>(&statement)) {
        line(ret->value ? "Return " + expression(*ret->value, 0) : "Return");
    } else if (const auto* branch = dynamic_cast<const ir::IrIf*>(&statement)) {
        writeIf(*branch);
    } else if (const auto* loop = dynamic_cast<const ir::IrWhile*>(&statement)) {
        line("While (" + expression(*loop->condition, 0) + ")");
        ++depth_;
        for (const auto& inner : loop->body) writeStatement(*inner);
        depth_--;
        line("EndWhile");
    }

    if (statement.nodeId) {
        GraphSourceMapEntry entry;
        entry.start = start;
        entry.length = static_cast<int>(text_.size()) - start;
        entry.line = startLine;
        entry.depth = depth_ + 1;
        entry.nodeId = *statement.nodeId;
        entry.pinId = statement.pinId;
        map_.add(std::move(entry));
    }
}

void PapyrusSourceWriter::writeIf(const ir::IrIf& branch) {
    for (std::size_t i = 0; i < branch.branches.size(); ++i) {
        const auto& arm = branch.branches[i];
        line((i == 0 ? "If (" : "ElseIf (") + expression(*arm.condition, 0) + ")");
        ++depth_;
        for (const auto& statement : arm.body) writeStatement(*statement);
        depth_--;
    }

    if (!branch.elseBody.empty()) {
        line("Else");
        ++depth_;
        for (const auto& statement : branch.elseBody) writeStatement(*statement);
        depth_--;
    }

    line("EndIf");
}

std::string PapyrusSourceWriter::expression(const ir::IrExpression& expr, int parentPrecedence) {
    if (const auto* literal = dynamic_cast<const ir::IrLiteral*>(&expr)) {
        return literal->text;
    }
    if (const auto* name = dynamic_cast<const ir::IrName*>(&expr)) {
        return name->name;
    }
    if (dynamic_cast<const ir::IrSelf*>(&expr) != nullptr) {
        return "Self";
    }
    if (dynamic_cast<const ir::IrParent*>(&expr) != nullptr) {
        return "Parent";
    }
    if (const auto* member = dynamic_cast<const ir::IrMember*>(&expr)) {
        return expression(*member->target, kPostfixPrecedence) + "." + member->name;
    }
    if (const auto* index = dynamic_cast<const ir::IrIndex*>(&expr)) {
        return expression(*index->target, kPostfixPrecedence) + "[" +
               expression(*index->index, 0) + "]";
    }
    if (const auto* call = dynamic_cast<const ir::IrCall*>(&expr)) {
        std::string arguments;
        for (std::size_t i = 0; i < call->arguments.size(); ++i) {
            if (i > 0) arguments += ", ";
            const auto& argument = call->arguments[i];
            if (argument.name) {
                arguments += *argument.name + " = " + expression(*argument.value, 0);
            } else {
                arguments += expression(*argument.value, 0);
            }
        }
        std::string target;
        if (call->receiver) target = expression(*call->receiver, kPostfixPrecedence) + ".";
        return target + call->name + "(" + arguments + ")";
    }
    if (const auto* unary = dynamic_cast<const ir::IrUnary*>(&expr)) {
        const std::string text = unary->op + expression(*unary->operand, kUnaryPrecedence);
        return parentPrecedence > kUnaryPrecedence ? "(" + text + ")" : text;
    }
    if (const auto* binary = dynamic_cast<const ir::IrBinary*>(&expr)) {
        const int prec = precedence(binary->op);
        const std::string text = expression(*binary->left, prec) + " " + binary->op + " " +
                                 expression(*binary->right, prec + 1);
        return parentPrecedence > prec ? "(" + text + ")" : text;
    }
    if (const auto* cast = dynamic_cast<const ir::IrCast*>(&expr)) {
        const std::string text = expression(*cast->value, kCastPrecedence) + " as " +
                                 typeText(cast->targetType, cast->targetIsArray);
        return parentPrecedence > kCastPrecedence ? "(" + text + ")" : text;
    }
    if (const auto* check = dynamic_cast<const ir::IrTypeCheck*>(&expr)) {
        const std::string text = expression(*check->value, kCastPrecedence) + " is " +
                                 typeText(check->targetType, check->targetIsArray);
        return parentPrecedence > kCastPrecedence ? "(" + text + ")" : text;
    }
    if (const auto* array = dynamic_cast<const ir::IrNewArray*>(&expr)) {
        return "new " + array->elementType + "[" + expression(*array->size, 0) + "]";
    }
    if (const auto* structure = dynamic_cast<const ir::IrNewStruct*>(&expr)) {
        return "new " + structure->structName;
    }
    return "None";
}

std::string PapyrusSourceWriter::write(const ir::IrScript& script, GraphSourceMap& map) {
    text_.clear();
    map_ = GraphSourceMap{};
    depth_ = 0;
    line_ = 1;

    if (options_.emitHeaderComment) writeHeaderComment();
    writeHeaderLine(script);

    for (const auto& declared : script.structs) writeStruct(declared);

    if (!script.imports.empty()) {
        blank();
        for (const auto& import : script.imports) line("Import " + import);
    }

    if (!script.customEvents.empty()) {
        blank();
        for (const auto& declared : script.customEvents) line("CustomEvent " + declared);
    }

    if (!script.variables.empty() || !script.properties.empty()) blank();
    for (const auto& variable : script.variables) line(declarationText(variable));
    for (const auto& property : script.properties) line(propertyText(property));

    for (const auto& callable : script.callables) {
        if (!isBlank(callable.stateName)) continue;
        blank();
        writeCallable(callable);
    }

    std::vector<std::string> stateOrder;
    for (const auto& callable : script.callables) {
        if (isBlank(callable.stateName)) continue;
        const bool seen = std::any_of(stateOrder.begin(), stateOrder.end(),
                                      [&](const std::string& existing) {
                                          return iequals(existing, *callable.stateName);
                                      });
        if (!seen) stateOrder.push_back(*callable.stateName);
    }

    for (const auto& state : stateOrder) {
        blank();
        const bool isAuto =
            script.autoState && iequals(*script.autoState, state);
        line((isAuto ? "Auto State " : "State ") + state);
        ++depth_;
        bool first = true;
        for (const auto& callable : script.callables) {
            if (isBlank(callable.stateName) || !iequals(*callable.stateName, state)) continue;
            if (!first) blank();
            writeCallable(callable);
            first = false;
        }
        depth_--;
        line("EndState");
    }

    map = map_;
    return text_;
}

}
