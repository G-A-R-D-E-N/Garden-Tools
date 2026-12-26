#include <fo4/papyrus/parser.hpp>
#include <fo4/io/path_text.hpp>
#include <cctype>
#include <string_view>
#include <fo4/papyrus/ast.hpp>
#include <algorithm>
#include <stack>
#include <string>
#include <system_error>
#include <sstream>
#include <fo4/papyrus/code_generator.hpp>
#include <nlohmann/json.hpp>
#include <cstddef>
#include <vector>

// --- Merged from workspace/symbols.cpp ---
namespace fo4::papyrus {

namespace {

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto x = static_cast<unsigned char>(a[i]);
        const auto y = static_cast<unsigned char>(b[i]);
        if (std::tolower(x) != std::tolower(y)) return false;
    }
    return true;
}

std::string lower(std::string_view text) {
    std::string out(text);
    for (auto& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

bool isWhitespace(std::string_view text) {
    for (const char ch : text) {
        if (!std::isspace(static_cast<unsigned char>(ch))) return false;
    }
    return true;
}

std::string trim(std::string_view text) {
    std::size_t begin = 0;
    while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    std::size_t end = text.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return std::string(text.substr(begin, end - begin));
}

SymbolKind kindOf(const Declaration& decl) {
    if (dynamic_cast<const Script*>(&decl)) return SymbolKind::Script;
    if (dynamic_cast<const FunctionDecl*>(&decl)) return SymbolKind::Function;
    if (dynamic_cast<const EventDecl*>(&decl)) return SymbolKind::Event;
    if (dynamic_cast<const PropertyDecl*>(&decl)) return SymbolKind::Property;
    if (dynamic_cast<const StructDecl*>(&decl)) return SymbolKind::Struct;
    if (dynamic_cast<const GroupDecl*>(&decl)) return SymbolKind::Group;
    if (dynamic_cast<const StateDecl*>(&decl)) return SymbolKind::State;
    if (dynamic_cast<const CustomEventDecl*>(&decl)) return SymbolKind::CustomEvent;
    if (dynamic_cast<const Parameter*>(&decl)) return SymbolKind::Parameter;
    return SymbolKind::Variable;
}

Symbol make(const Declaration& decl, SymbolKind kind,
            const std::optional<std::string>& container,
            const std::optional<std::string>& file) {
    Symbol symbol;
    symbol.name = decl.name;
    symbol.kind = kind;
    symbol.signature = decl.signature();
    symbol.documentation = decl.documentation;
    symbol.container = container;
    symbol.file = file;
    symbol.span = decl.span;
    symbol.nameSpan = decl.nameSpan;
    return symbol;
}

Symbol localSymbol(const DefineStatement& define, const CallableDecl* callable,
                   const std::optional<std::string>& file) {
    Symbol symbol;
    symbol.name = define.name;
    symbol.kind = SymbolKind::Local;
    symbol.signature = define.type.toString() + " " + define.name;
    if (callable) symbol.container = callable->name;
    symbol.file = file;
    symbol.span = define.span;
    symbol.nameSpan = define.nameSpan;
    return symbol;
}

struct ChildRef {
    const Node* node{nullptr};
    const TypeRef* typeRef{nullptr};
};

void childrenOf(const Node& node, std::vector<ChildRef>& out) {
    switch (node.nodeKind()) {
        case NodeKind::Script: {
            const auto& script = static_cast<const Script&>(node);
            for (const auto& i : script.imports) out.push_back({&i, nullptr});
            for (const auto& s : script.structs) out.push_back({&s, nullptr});
            for (const auto& c : script.customEvents) out.push_back({&c, nullptr});
            for (const auto& v : script.variables) out.push_back({&v, nullptr});
            for (const auto& g : script.groups) out.push_back({&g, nullptr});

            for (const auto& p : script.properties) {
                if (!p.groupName) out.push_back({&p, nullptr});
            }
            for (const auto& f : script.functions) out.push_back({&f, nullptr});
            for (const auto& e : script.events) out.push_back({&e, nullptr});
            for (const auto& s : script.states) out.push_back({&s, nullptr});
            break;
        }

        case NodeKind::VariableDecl: {
            const auto& decl = static_cast<const VariableDecl&>(node);
            out.push_back({nullptr, &decl.type});
            if (decl.initializer) out.push_back({decl.initializer.get(), nullptr});
            break;
        }

        case NodeKind::StructDecl: {
            const auto& decl = static_cast<const StructDecl&>(node);
            for (const auto& member : decl.members) out.push_back({&member, nullptr});
            break;
        }

        case NodeKind::Parameter: {
            const auto& parameter = static_cast<const Parameter&>(node);
            out.push_back({nullptr, &parameter.type});
            if (parameter.defaultValue) out.push_back({parameter.defaultValue.get(), nullptr});
            break;
        }

        case NodeKind::FunctionDecl: {
            const auto& decl = static_cast<const FunctionDecl&>(node);
            if (decl.returnType) out.push_back({nullptr, &*decl.returnType});
            for (const auto& p : decl.parameters) out.push_back({&p, nullptr});
            for (const auto& statement : decl.body) out.push_back({statement.get(), nullptr});
            break;
        }

        case NodeKind::EventDecl: {
            const auto& decl = static_cast<const EventDecl&>(node);
            for (const auto& p : decl.parameters) out.push_back({&p, nullptr});
            for (const auto& statement : decl.body) out.push_back({statement.get(), nullptr});
            break;
        }

        case NodeKind::PropertyDecl: {
            const auto& decl = static_cast<const PropertyDecl&>(node);
            out.push_back({nullptr, &decl.type});
            if (decl.initializer) out.push_back({decl.initializer.get(), nullptr});
            if (decl.getter) out.push_back({&*decl.getter, nullptr});
            if (decl.setter) out.push_back({&*decl.setter, nullptr});
            break;
        }

        case NodeKind::GroupDecl: {
            const auto& decl = static_cast<const GroupDecl&>(node);
            for (const auto* property : decl.properties) out.push_back({property, nullptr});
            break;
        }

        case NodeKind::StateDecl: {
            const auto& decl = static_cast<const StateDecl&>(node);
            for (const auto& f : decl.functions) out.push_back({&f, nullptr});
            for (const auto& e : decl.events) out.push_back({&e, nullptr});
            break;
        }

        case NodeKind::DefineStatement: {
            const auto& define = static_cast<const DefineStatement&>(node);
            out.push_back({nullptr, &define.type});
            if (define.initializer) out.push_back({define.initializer.get(), nullptr});
            break;
        }

        case NodeKind::AssignStatement: {
            const auto& assign = static_cast<const AssignStatement&>(node);
            out.push_back({assign.target.get(), nullptr});
            out.push_back({assign.value.get(), nullptr});
            break;
        }

        case NodeKind::ExpressionStatement: {
            const auto& statement = static_cast<const ExpressionStatement&>(node);
            out.push_back({statement.expression.get(), nullptr});
            break;
        }

        case NodeKind::ReturnStatement: {
            const auto& statement = static_cast<const ReturnStatement&>(node);
            if (statement.value) out.push_back({statement.value.get(), nullptr});
            break;
        }

        case NodeKind::IfStatement: {

            if (const auto* branch = dynamic_cast<const IfBranch*>(&node)) {
                out.push_back({branch->condition.get(), nullptr});
                for (const auto& statement : branch->body) out.push_back({statement.get(), nullptr});
                break;
            }
            const auto& statement = static_cast<const IfStatement&>(node);
            for (const auto& branch : statement.branches) out.push_back({&branch, nullptr});
            for (const auto& statementChild : statement.elseBody) {
                out.push_back({statementChild.get(), nullptr});
            }
            break;
        }

        case NodeKind::WhileStatement: {
            const auto& statement = static_cast<const WhileStatement&>(node);
            out.push_back({statement.condition.get(), nullptr});
            for (const auto& child : statement.body) out.push_back({child.get(), nullptr});
            break;
        }

        case NodeKind::MemberExpression: {
            const auto& member = static_cast<const MemberExpression&>(node);
            out.push_back({member.target.get(), nullptr});
            break;
        }

        case NodeKind::IndexExpression: {
            const auto& index = static_cast<const IndexExpression&>(node);
            out.push_back({index.target.get(), nullptr});
            out.push_back({index.index.get(), nullptr});
            break;
        }

        case NodeKind::Argument: {
            const auto& argument = static_cast<const Argument&>(node);
            out.push_back({argument.value.get(), nullptr});
            break;
        }

        case NodeKind::CallExpression: {
            const auto& call = static_cast<const CallExpression&>(node);
            out.push_back({call.callee.get(), nullptr});
            for (const auto& argument : call.arguments) out.push_back({&argument, nullptr});
            break;
        }

        case NodeKind::UnaryExpression: {
            const auto& unary = static_cast<const UnaryExpression&>(node);
            out.push_back({unary.operand.get(), nullptr});
            break;
        }

        case NodeKind::BinaryExpression: {
            const auto& binary = static_cast<const BinaryExpression&>(node);
            out.push_back({binary.left.get(), nullptr});
            out.push_back({binary.right.get(), nullptr});
            break;
        }

        case NodeKind::CastExpression: {
            const auto& cast = static_cast<const CastExpression&>(node);
            out.push_back({cast.operand.get(), nullptr});
            out.push_back({nullptr, &cast.type});
            break;
        }

        case NodeKind::TypeCheckExpression: {
            const auto& check = static_cast<const TypeCheckExpression&>(node);
            out.push_back({check.operand.get(), nullptr});
            out.push_back({nullptr, &check.type});
            break;
        }

        case NodeKind::NewArrayExpression: {
            const auto& newArray = static_cast<const NewArrayExpression&>(node);
            out.push_back({nullptr, &newArray.elementType});
            out.push_back({newArray.size.get(), nullptr});
            break;
        }

        case NodeKind::NewStructExpression: {
            const auto& newStruct = static_cast<const NewStructExpression&>(node);
            out.push_back({nullptr, &newStruct.type});
            break;
        }

        default:
            break;
    }
}

bool walk(const Node* node, int offset, std::vector<AstPathEntry>& path) {
    if (!node->span.contains(offset)) return false;
    path.push_back({node, nullptr});

    std::vector<ChildRef> children;
    childrenOf(*node, children);
    for (const auto& child : children) {
        if (child.node) {
            if (walk(child.node, offset, path)) return true;
        } else if (child.typeRef && child.typeRef->span.contains(offset)) {
            path.push_back({nullptr, child.typeRef});
            return true;
        }
    }
    return true;
}

const CallableDecl* enclosingCallable(const std::vector<AstPathEntry>& path) {
    for (auto i = path.size(); i-- > 0;) {
        const auto& entry = path[i];
        if (!entry.node) continue;
        if (const auto* callable = dynamic_cast<const CallableDecl*>(entry.node)) {
            return callable;
        }
    }
    return nullptr;
}

void collectDefines(const std::vector<StatementPtr>& body, std::vector<const DefineStatement*>& out) {
    for (const auto& statement : body) {
        switch (statement->nodeKind()) {
            case NodeKind::DefineStatement:
                out.push_back(static_cast<const DefineStatement*>(statement.get()));
                break;
            case NodeKind::IfStatement: {
                const auto* iff = static_cast<const IfStatement*>(statement.get());
                for (const auto& branch : iff->branches) collectDefines(branch.body, out);
                collectDefines(iff->elseBody, out);
                break;
            }
            case NodeKind::WhileStatement:
                collectDefines(static_cast<const WhileStatement*>(statement.get())->body, out);
                break;
            default:
                break;
        }
    }
}

std::optional<Symbol> resolveTypeName(ScriptIndex& index, const Script& script,
                                      const std::string& name);

std::optional<Symbol> resolveIdentifier(ScriptIndex& index, const Script& script,
                                        const std::vector<AstPathEntry>& path,
                                        const std::string& name, int offset);

}

std::string_view symbolKindName(SymbolKind kind) {
    switch (kind) {
        case SymbolKind::Script: return "Script";
        case SymbolKind::Function: return "Function";
        case SymbolKind::Event: return "Event";
        case SymbolKind::Property: return "Property";
        case SymbolKind::Variable: return "Variable";
        case SymbolKind::Struct: return "Struct";
        case SymbolKind::StructMember: return "StructMember";
        case SymbolKind::Group: return "Group";
        case SymbolKind::State: return "State";
        case SymbolKind::CustomEvent: return "CustomEvent";
        case SymbolKind::Parameter: return "Parameter";
        case SymbolKind::Local: return "Local";
        case SymbolKind::Import: return "Import";
    }
    return "";
}

std::vector<AstPathEntry> pathTo(const Script& script, int offset) {
    std::vector<AstPathEntry> path;
    walk(&script, offset, path);
    return path;
}

std::vector<Symbol> Symbols::documentSymbols(const Script& script) {
    std::vector<Symbol> symbols;
    symbols.push_back(make(script, SymbolKind::Script, std::nullopt, script.filePath));

    for (const auto& import : script.imports) {
        Symbol symbol;
        symbol.name = import.name;
        symbol.kind = SymbolKind::Import;
        symbol.signature = "Import " + import.name;
        symbol.file = script.filePath;
        symbol.span = import.span;
        symbol.nameSpan = import.nameSpan;
        symbols.push_back(std::move(symbol));
    }

    for (const auto& s : script.structs) {
        symbols.push_back(make(s, SymbolKind::Struct, script.name, script.filePath));
        for (const auto& member : s.members) {
            symbols.push_back(make(member, SymbolKind::StructMember, s.name, script.filePath));
        }
    }

    for (const auto& c : script.customEvents) {
        symbols.push_back(make(c, SymbolKind::CustomEvent, script.name, script.filePath));
    }
    for (const auto& g : script.groups) {
        symbols.push_back(make(g, SymbolKind::Group, script.name, script.filePath));
    }
    for (const auto& p : script.properties) {
        symbols.push_back(
            make(p, SymbolKind::Property, p.groupName.value_or(script.name), script.filePath));
    }
    for (const auto& v : script.variables) {
        symbols.push_back(make(v, SymbolKind::Variable, script.name, script.filePath));
    }
    for (const auto& f : script.functions) {
        symbols.push_back(make(f, SymbolKind::Function, script.name, script.filePath));
    }
    for (const auto& e : script.events) {
        symbols.push_back(make(e, SymbolKind::Event, script.name, script.filePath));
    }

    for (const auto& state : script.states) {
        symbols.push_back(make(state, SymbolKind::State, script.name, script.filePath));
        for (const auto& f : state.functions) {
            symbols.push_back(make(f, SymbolKind::Function, state.name, script.filePath));
        }
        for (const auto& e : state.events) {
            symbols.push_back(make(e, SymbolKind::Event, state.name, script.filePath));
        }
    }

    return symbols;
}

namespace {

std::optional<Symbol> resolveTypeName(ScriptIndex& index, const Script& script,
                                      const std::string& name) {
    if (name.empty()) return std::nullopt;

    const auto key = lower(name);
    if (key == "int" || key == "float" || key == "bool" || key == "string" || key == "var" ||
        key == "scripteventname" || key == "customeventname" || key == "structvarname") {
        return std::nullopt;
    }

    const auto colon = name.find_last_of(":#");
    if (colon != std::string::npos && colon > 0) {
        const auto ownerName = name.substr(0, colon);
        const auto structName = name.substr(colon + 1);
        const Script* owner = index.resolve(ownerName);
        if (owner) {
            const Declaration* member = ScriptIndex::findMemberOn(owner, structName);
            if (const auto* s = dynamic_cast<const StructDecl*>(member)) {
                return make(*s, SymbolKind::Struct, owner->name, owner->filePath);
            }
        }
    } else {
        for (const auto& local : script.structs) {
            if (iequals(local.name, name)) {
                return make(local, SymbolKind::Struct, script.name, script.filePath);
            }
        }
    }

    const Script* target = index.resolve(name);
    if (!target) return std::nullopt;
    return make(*target, SymbolKind::Script, std::nullopt, target->filePath);
}

std::optional<Symbol> resolveIdentifier(ScriptIndex& index, const Script& script,
                                        const std::vector<AstPathEntry>& path,
                                        const std::string& name, int offset) {
    const CallableDecl* callable = enclosingCallable(path);
    if (callable) {
        for (const auto& parameter : callable->parameters) {
            if (iequals(parameter.name, name)) {
                return make(parameter, SymbolKind::Parameter, callable->name, script.filePath);
            }
        }

        std::vector<const DefineStatement*> defines;
        collectDefines(callable->body, defines);
        const DefineStatement* best = nullptr;
        for (const auto* define : defines) {
            if (define->span.start >= offset) continue;
            if (!iequals(define->name, name)) continue;
            if (!best || define->span.start > best->span.start) best = define;
        }
        if (best) return localSymbol(*best, callable, script.filePath);
    }

    const Script* owner = nullptr;
    const Declaration* member = index.findMember(&script, name, owner);
    if (member && owner) return make(*member, kindOf(*member), owner->name, owner->filePath);

    for (const auto& import : script.imports) {
        const Script* imported = index.resolve(import.name);
        if (!imported) continue;
        const Declaration* hit = ScriptIndex::findMemberOn(imported, name);
        if (hit) return make(*hit, kindOf(*hit), imported->name, imported->filePath);
    }

    return resolveTypeName(index, script, name);
}

}

std::optional<Symbol> Symbols::findDefinition(ScriptIndex& index, const Script& script,
                                              int offset) {
    const auto path = pathTo(script, offset);
    if (path.empty()) return std::nullopt;

    for (auto i = path.size(); i-- > 0;) {
        const auto& entry = path[i];
        if (!entry.node) continue;
        if (const auto* decl = dynamic_cast<const Declaration*>(entry.node)) {
            if (decl->nameSpan.length > 0 && decl->nameSpan.contains(offset)) {
                return make(*decl, kindOf(*decl), script.name, script.filePath);
            }
        }
        if (const auto* define = dynamic_cast<const DefineStatement*>(entry.node)) {
            if (define->nameSpan.contains(offset)) {
                return localSymbol(*define, enclosingCallable(path), script.filePath);
            }
        }
    }

    const auto& innermost = path.back();
    if (innermost.typeRef) return resolveTypeName(index, script, innermost.typeRef->name);

    if (script.extends && script.extendsSpan.contains(offset)) {
        return resolveTypeName(index, script, *script.extends);
    }

    if (innermost.node) {
        if (const auto* identifier = dynamic_cast<const IdentifierExpression*>(innermost.node)) {
            return resolveIdentifier(index, script, path, identifier->name, offset);
        }
    }

    for (auto i = path.size(); i-- > 0;) {
        const auto& entry = path[i];
        if (!entry.node) continue;
        const auto* member = dynamic_cast<const MemberExpression*>(entry.node);
        if (!member) continue;
        if (!member->nameSpan.contains(offset)) continue;

        if (const auto* receiver = dynamic_cast<const IdentifierExpression*>(member->target.get())) {
            const Script* receiverScript = index.resolve(receiver->name);
            if (receiverScript) {
                const Declaration* onReceiver = ScriptIndex::findMemberOn(receiverScript, member->name);
                if (onReceiver) {
                    return make(*onReceiver, kindOf(*onReceiver), receiverScript->name,
                                receiverScript->filePath);
                }
            }
        }

        const Script* owner = nullptr;
        const Declaration* own = index.findMember(&script, member->name, owner);
        if (own && owner) return make(*own, kindOf(*own), owner->name, owner->filePath);
        return std::nullopt;
    }

    return std::nullopt;
}

std::optional<std::string> Symbols::hover(ScriptIndex& index, const Script& script, int offset) {
    const auto symbol = findDefinition(index, script, offset);
    if (!symbol) return std::nullopt;
    if (!symbol->documentation || isWhitespace(*symbol->documentation)) return symbol->signature;
    return symbol->signature + "\n\n" + trim(*symbol->documentation);
}

}

// --- Merged from workspace/file_walk.cpp ---
namespace fo4::papyrus {

std::vector<std::filesystem::path> enumeratePapyrusFiles(const std::filesystem::path& root,
                                                         const std::function<bool()>& cancelled) {
    std::vector<std::filesystem::path> files;
    if (root.empty() || !std::filesystem::is_directory(root)) return files;

    std::stack<std::filesystem::path> pending;
    pending.push(root);
    while (!pending.empty()) {
        if (cancelled && cancelled()) break;
        const auto dir = pending.top();
        pending.pop();

        std::error_code error;
        for (auto it = std::filesystem::directory_iterator(dir, error);
             !error && it != std::filesystem::directory_iterator(); it.increment(error)) {
            std::error_code entryError;
            if (it->is_regular_file(entryError)) {
                if (iequals(fo4::io::utf8(it->path().extension()), ".psc")) {
                    files.push_back(it->path());
                }
            } else if (it->is_directory(entryError) && !it->is_symlink(entryError)) {
                pending.push(it->path());
            }
        }
    }

    std::sort(files.begin(), files.end(),
              [](const auto& a, const auto& b) { return lower(fo4::io::utf8(a)) < lower(fo4::io::utf8(b)); });
    return files;
}

}

// --- Merged from workspace/script_names.cpp ---
namespace fo4::papyrus {

std::string extractScriptName(const std::string& text) {
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) {
        std::istringstream tokens(line);
        std::string keyword;
        tokens >> keyword;
        if (keyword.empty() || keyword.front() == ';') continue;
        std::transform(keyword.begin(), keyword.end(), keyword.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (keyword != "scriptname") return "";
        std::string name;
        tokens >> name;
        return name;
    }
    return "";
}

}

namespace fo4::papyrus {

namespace {

struct Candidate {
    int rank{0};
    Symbol symbol;
};

std::string lowerText(std::string_view text) {
    std::string out(text);
    for (auto& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

bool isWordStart(std::string_view name, std::size_t i) {
    if (i == 0) return true;
    const auto previous = name[i - 1];
    if (previous == '_' || previous == ':') return true;
    return std::isupper(static_cast<unsigned char>(name[i])) != 0 &&
           std::isupper(static_cast<unsigned char>(previous)) == 0;
}

int matchRank(std::string_view name, std::string_view query) {
    const auto lowered = lowerText(name);
    const auto wanted = lowerText(query);
    if (lowered == wanted) return 0;
    if (lowered.compare(0, wanted.size(), wanted) == 0) return 1;

    std::size_t next = 0;
    for (std::size_t i = 0; i < lowered.size() && next < wanted.size(); ++i) {
        if (isWordStart(name, i) && lowered[i] == wanted[next]) ++next;
    }
    if (next == wanted.size()) return 2;

    std::size_t matched = 0;
    for (const char ch : lowered) {
        if (matched < wanted.size() && ch == wanted[matched]) ++matched;
    }
    return matched == wanted.size() ? 3 : -1;
}

}

std::string AnalysisService::workspaceSymbolsJson(const std::string& query, int limit,
                                                  const std::string* imports,
                                                  const std::vector<std::filesystem::path>& baseImports,
                                                  const WorkspaceSymbolFilter& filter) {
    auto index = buildIndex(std::string(), imports, baseImports);
    const auto wantedKind = lowerText(filter.kind);
    const auto wantedContainer = lowerText(filter.container);

    // Constraint: "Script.member" filters by the owning script before the result cap.
    const auto dot = query.find('.');
    const auto owner = dot == std::string::npos ? std::string() : lowerText(query.substr(0, dot));
    const auto member = dot == std::string::npos ? query : query.substr(dot + 1);

    std::vector<Candidate> candidates;
    for (const auto& name : index.scriptNames()) {
        const Script* script = index.resolve(name);
        if (!script || (!owner.empty() && lowerText(script->name) != owner)) continue;
        for (auto& symbol : Symbols::documentSymbols(*script)) {
            if (symbol.kind == SymbolKind::Import) continue;
            if (!wantedKind.empty() && lowerText(symbolKindName(symbol.kind)) != wantedKind) continue;
            if (!wantedContainer.empty() &&
                (!symbol.container || lowerText(*symbol.container) != wantedContainer)) {
                continue;
            }
            const int rank = matchRank(symbol.name, member);
            if (rank >= 0) candidates.push_back({rank, std::move(symbol)});
        }
    }

    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const Candidate& a, const Candidate& b) {
                         if (a.rank != b.rank) return a.rank < b.rank;
                         return lowerText(a.symbol.name) < lowerText(b.symbol.name);
                     });

    const auto cap = static_cast<std::size_t>(
        limit <= 0 ? k_defaultWorkspaceLimit : std::min(limit, k_maxWorkspaceLimit));
    nlohmann::json results = nlohmann::json::array();
    for (std::size_t i = 0; i < candidates.size() && i < cap; ++i) {
        const auto& symbol = candidates[i].symbol;
        results.push_back({
            {"name", symbol.name},
            {"kind", std::string(symbolKindName(symbol.kind))},
            {"signature", symbol.signature},
            {"container",
             symbol.container ? nlohmann::json(*symbol.container) : nlohmann::json(nullptr)},
            {"file", symbol.file ? nlohmann::json(*symbol.file) : nlohmann::json(nullptr)},
            {"line", symbol.nameSpan.line},
            {"column", symbol.nameSpan.column},
            {"start", symbol.nameSpan.start},
            {"length", symbol.nameSpan.length},
        });
    }

    nlohmann::json payload;
    payload["truncated"] = candidates.size() > cap;
    payload["results"] = std::move(results);
    return payload.dump();
}

}
