#include <fo4/papyrus/code_generator.hpp>

#include <fo4/papyrus/parser.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <exception>
#include <fstream>
#include <sstream>
#include <fo4/papyrus/papyrus_log.hpp>
#include <tuple>
#include <fo4/papyrus/ast.hpp>
#include <fo4/io/path_text.hpp>
#include <fo4/text/encoding.hpp>
#include <set>
#include <stdexcept>
#include <system_error>

// --- Merged from workspace/references.cpp ---
namespace fo4::papyrus {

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

bool isIdentifierChar(char ch) {
    return std::isalnum(static_cast<unsigned char>(ch)) != 0 || ch == '_';
}

bool isIdentifier(std::string_view name) {
    if (name.empty()) return false;
    const auto first = static_cast<unsigned char>(name.front());
    if (std::isalpha(first) == 0 && first != '_') return false;
    for (const char ch : name) {
        if (!isIdentifierChar(ch)) return false;
    }
    return true;
}

std::optional<std::string> pathOf(const std::string* filePath) {
    if (!filePath || filePath->find_first_not_of(" \t\r\n") == std::string::npos) {
        return std::nullopt;
    }
    return *filePath;
}

std::string fullPath(const std::string& path) {
    std::error_code error;
    const auto absolute = std::filesystem::absolute(fo4::io::from_utf8(path), error);
    return error ? path : fo4::io::utf8(absolute);
}

std::string canonicalPath(const std::string& path) {
    std::error_code error;
    const auto source = fo4::io::from_utf8(path);
    const auto absolute = std::filesystem::absolute(source, error);
    auto text = fo4::io::generic_utf8((error ? source : absolute).lexically_normal());
    while (text.size() > 1 && text.back() == '/') text.pop_back();
    return text;
}

bool sameFile(const std::optional<std::string>& a, const std::optional<std::string>& b) {
    if (!a || !b) return !a && !b;
    return iequals(canonicalPath(*a), canonicalPath(*b));
}

bool underBaseRoot(const std::string& file, const std::vector<std::filesystem::path>& baseImports) {
    const auto target = fo4::io::from_utf8(canonicalPath(file));
    for (const auto& root : baseImports) {
        const auto relative = target.lexically_relative(fo4::io::from_utf8(canonicalPath(fo4::io::utf8(root))));
        if (!relative.empty() && *relative.begin() != "..") return true;
    }
    return false;
}

std::optional<std::string> readText(const std::string& path) {
    std::ifstream in(fo4::io::from_utf8(path), std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

void lineAndColumn(std::string_view text, int offset, int& line, int& column) {
    line = 1;
    std::size_t lineStart = 0;
    const auto limit = std::min(static_cast<std::size_t>(offset), text.size());
    for (std::size_t i = 0; i < limit; ++i) {
        const char ch = text[i];
        const bool crlf = ch == '\r' && i + 1 < text.size() && text[i + 1] == '\n';
        if (ch == '\n' || (ch == '\r' && !crlf)) {
            ++line;
            lineStart = i + 1;
        }
    }
    column = offset - static_cast<int>(lineStart) + 1;
}

std::vector<int> wordOccurrences(std::string_view text, std::string_view word, int from, int to) {
    std::vector<int> starts;
    if (word.empty()) return starts;
    const auto limit = std::min(static_cast<std::size_t>(to), text.size());
    for (auto i = static_cast<std::size_t>(from); i + word.size() <= limit; ++i) {
        if (!iequals(text.substr(i, word.size()), word)) continue;
        if (i > 0 && isIdentifierChar(text[i - 1])) continue;
        const auto after = i + word.size();
        if (after < text.size() && isIdentifierChar(text[after])) continue;
        starts.push_back(static_cast<int>(i));
    }
    return starts;
}

std::string bareName(const std::string& name) {
    const auto split = name.find_last_of(":#");
    return split == std::string::npos ? name : name.substr(split + 1);
}

bool isSearchable(const Symbol& symbol) {
    return symbol.kind == SymbolKind::Script || symbol.kind == SymbolKind::Local ||
           symbol.kind == SymbolKind::Parameter;
}

std::optional<Symbol> targetAt(ScriptIndex& index, const Script& script, int offset) {
    if (auto symbol = Symbols::findDefinition(index, script, offset)) return symbol;
    for (const auto& import : script.imports) {
        if (!import.nameSpan.contains(offset)) continue;
        const Script* imported = index.resolve(import.name);
        if (!imported) return std::nullopt;
        Symbol symbol;
        symbol.name = imported->name;
        symbol.kind = SymbolKind::Script;
        symbol.signature = imported->signature();
        symbol.file = imported->filePath;
        symbol.span = imported->span;
        symbol.nameSpan = imported->nameSpan;
        return symbol;
    }
    return std::nullopt;
}

std::optional<Span> bodyOf(const Script& script, int offset) {
    std::optional<Span> body;
    for (const auto& entry : pathTo(script, offset)) {
        if (const auto* callable = dynamic_cast<const CallableDecl*>(entry.node)) {
            body = callable->span;
        }
    }
    return body;
}

struct Hit {
    std::optional<std::string> file;
    int start{0};
    int length{0};
    int line{1};
    int column{1};
    bool declaration{false};
};

bool importedHere(ScriptIndex& index, const Script& script, int offset, const Symbol& target) {
    if (target.kind != SymbolKind::Script) return false;
    for (const auto& import : script.imports) {
        if (!import.nameSpan.contains(offset)) continue;
        const Script* imported = index.resolve(import.name);
        return imported && sameFile(imported->filePath, target.file);
    }
    return false;
}

bool namesTarget(ScriptIndex& index, const Script& script, const std::optional<std::string>& file,
                 std::string_view text, int offset, const Symbol& target, bool& declaration) {
    declaration = false;
    const auto found = Symbols::findDefinition(index, script, offset);
    if (!found) return importedHere(index, script, offset, target);
    if (target.kind == SymbolKind::Script && found->kind == SymbolKind::Struct) {
        const auto end = static_cast<std::size_t>(offset) + bareName(target.name).size();
        return sameFile(found->file, target.file) && end < text.size() &&
               (text[end] == ':' || text[end] == '#');
    }
    if (found->kind != target.kind || !sameFile(found->file, target.file)) return false;
    if (target.kind != SymbolKind::Script && found->nameSpan.start != target.nameSpan.start) {
        return false;
    }
    declaration = sameFile(file, target.file) && found->nameSpan.start <= offset &&
                  offset < found->nameSpan.end();
    return true;
}

void collectHits(ScriptIndex& index, const Script& script, const std::optional<std::string>& file,
                 std::string_view text, int from, int to, const Symbol& target,
                 std::vector<Hit>& hits) {
    const auto word = bareName(target.name);
    for (const int start : wordOccurrences(text, word, from, to)) {
        bool declaration = false;
        if (!namesTarget(index, script, file, text, start, target, declaration)) continue;
        Hit hit;
        hit.file = file;
        hit.start = start;
        hit.length = static_cast<int>(word.size());
        lineAndColumn(text, start, hit.line, hit.column);
        hit.declaration = declaration;
        hits.push_back(std::move(hit));
    }
}

void collectOtherScripts(ScriptIndex& index, const std::optional<std::string>& bufferFile,
                         const Symbol& target, const std::vector<std::filesystem::path>& baseImports,
                         std::vector<Hit>& hits) {
    const auto word = bareName(target.name);
    for (const auto& name : index.scriptNames()) {
        const auto path = index.findFile(name);
        if (!path) continue;
        const std::optional<std::string> file = fullPath(fo4::io::utf8(*path));
        if (sameFile(file, bufferFile) || underBaseRoot(*file, baseImports)) continue;
        const auto content = readText(*file);
        if (!content || wordOccurrences(*content, word, 0, static_cast<int>(content->size())).empty()) {
            continue;
        }
        const Script* candidate = nullptr;
        try {
            candidate = index.parseCached(*path);
        } catch (const std::exception&) {
            continue;
        }
        if (!candidate) continue;
        collectHits(index, *candidate, file, *content, 0, static_cast<int>(content->size()), target,
                    hits);
    }
}

void dropRepeats(std::vector<Hit>& hits) {
    std::vector<Hit> unique;
    for (auto& hit : hits) {
        const bool seen = std::any_of(unique.begin(), unique.end(), [&hit](const Hit& kept) {
            return kept.start == hit.start && sameFile(kept.file, hit.file);
        });
        if (!seen) unique.push_back(std::move(hit));
    }
    hits = std::move(unique);
}

std::vector<Hit> findHits(ScriptIndex& index, const Script& script,
                          const std::optional<std::string>& file, const std::string& text,
                          const Symbol& target, const std::vector<std::filesystem::path>& baseImports) {
    std::vector<Hit> hits;
    if (target.kind == SymbolKind::Script) {
        collectHits(index, script, file, text, 0, static_cast<int>(text.size()), target, hits);
        collectOtherScripts(index, file, target, baseImports, hits);
    } else if (const auto body = bodyOf(script, target.nameSpan.start)) {
        collectHits(index, script, file, text, body->start, body->end(), target, hits);
    }
    dropRepeats(hits);
    return hits;
}

bool afterDot(const std::string& text, int start) {
    if (start <= 0) return false;
    const auto before = text.find_last_not_of(" \t", static_cast<std::size_t>(start) - 1);
    return before != std::string::npos && text[before] == '.';
}

std::optional<std::string> collision(ScriptIndex& index, const Script& script, const std::string& text,
                                     const Span& body, const Symbol& target, const std::string& newName) {
    for (const int start : wordOccurrences(text, newName, body.start, body.end())) {
        const auto found = Symbols::findDefinition(index, script, start);
        if (!found) continue;
        if ((found->kind == SymbolKind::Local || found->kind == SymbolKind::Parameter) &&
            found->nameSpan.start != target.nameSpan.start) {
            return "'" + newName + "' is already a local or parameter in this function.";
        }
        const bool member = found->kind == SymbolKind::Property ||
                            found->kind == SymbolKind::Variable ||
                            found->kind == SymbolKind::Function || found->kind == SymbolKind::Script;
        if (member && !afterDot(text, start)) {
            return "'" + newName +
                   "' would shadow a property, variable, function or script name used in this function.";
        }
    }
    return std::nullopt;
}

nlohmann::json fileJson(const std::optional<std::string>& file) {
    return file ? nlohmann::json(*file) : nlohmann::json(nullptr);
}

nlohmann::json declarationJson(const Symbol& symbol) {
    return {
        {"name", symbol.name},
        {"kind", std::string(symbolKindName(symbol.kind))},
        {"signature", symbol.signature},
        {"file", fileJson(symbol.file)},
        {"line", symbol.nameSpan.line},
        {"column", symbol.nameSpan.column},
        {"start", symbol.nameSpan.start},
        {"length", symbol.nameSpan.length},
    };
}

std::string unresolved(const std::string& reason) {
    return nlohmann::json{{"resolved", false}, {"reason", reason}}.dump();
}

std::string refused(const std::string& reason) {
    return nlohmann::json{{"ok", false}, {"reason", reason}}.dump();
}

}

std::string AnalysisService::referencesJson(const std::string& text, const std::string* filePath,
                                            int offset, const std::string* imports,
                                            const std::vector<std::filesystem::path>& baseImports) {
    const auto file = pathOf(filePath);
    const auto script = Parser::parse(text, file);
    auto index = buildIndex(file ? *file : std::string(), imports, baseImports);

    const auto target = targetAt(index, script, offset);
    if (!target) return unresolved("unresolved");
    if (!isSearchable(*target)) return unresolved("unsupported");

    nlohmann::json references = nlohmann::json::array();
    for (const auto& hit : findHits(index, script, file, text, *target, baseImports)) {
        references.push_back({
            {"file", fileJson(hit.file)},
            {"line", hit.line},
            {"column", hit.column},
            {"start", hit.start},
            {"length", hit.length},
            {"isDeclaration", hit.declaration},
        });
    }

    nlohmann::json payload;
    payload["declaration"] = declarationJson(*target);
    payload["references"] = std::move(references);
    return payload.dump();
}

std::string AnalysisService::renameJson(const std::string& text, const std::string* filePath,
                                        int offset, const std::string& newName,
                                        const std::string* imports,
                                        const std::vector<std::filesystem::path>& baseImports) {
    const auto file = pathOf(filePath);
    const auto script = Parser::parse(text, file);
    auto index = buildIndex(file ? *file : std::string(), imports, baseImports);

    const auto target = targetAt(index, script, offset);
    if (!target) return refused("No declaration is at that position.");
    if (!isSearchable(*target)) {
        return refused("Only locals, parameters and script names can be renamed; '" + target->name +
                       "' is a " + std::string(symbolKindName(target->kind)) + ".");
    }
    if (!isIdentifier(newName)) return refused("'" + newName + "' is not a Papyrus identifier.");
    TokenKind keyword{};
    if (Keywords::tryGet(newName, keyword)) return refused("'" + newName + "' is a Papyrus keyword.");

    if (target->kind == SymbolKind::Script) {
        if (target->file && underBaseRoot(*target->file, baseImports)) {
            return refused("'" + target->name + "' is a base script, so it is not renamed.");
        }
        const auto existing = index.findFile(newName);
        if (existing && !sameFile(fullPath(fo4::io::utf8(*existing)), target->file)) {
            return refused("A script named '" + newName + "' already exists.");
        }
    } else if (const auto body = bodyOf(script, target->nameSpan.start)) {
        if (const auto reason = collision(index, script, text, *body, *target, newName)) {
            return refused(*reason);
        }
    }

    nlohmann::json edits = nlohmann::json::array();
    for (const auto& hit : findHits(index, script, file, text, *target, baseImports)) {
        edits.push_back({
            {"file", fileJson(hit.file)},
            {"start", hit.start},
            {"length", hit.length},
            {"newText", newName},
        });
    }

    nlohmann::json fileRename;
    if (target->kind == SymbolKind::Script && target->file) {
        const auto from = fo4::io::from_utf8(*target->file);
        fileRename = nlohmann::json{
            {"from", fo4::io::utf8(from)},
            {"to", fo4::io::utf8(from.parent_path() / (newName + ".psc"))},
        };
    }

    nlohmann::json payload;
    payload["ok"] = true;
    payload["edits"] = std::move(edits);
    payload["fileRename"] = fileRename;
    return payload.dump();
}

}

// --- Merged from workspace/source_summary.cpp ---
namespace fo4::papyrus {

namespace {

template <typename Item>
void appendUnique(std::vector<Item>& out, const Item& value) {
    if (std::find(out.begin(), out.end(), value) == out.end()) out.push_back(value);
}

std::string typeText(std::string_view text, const TypeRef& type) {
    const auto start = static_cast<std::size_t>(type.span.start);
    const auto length = static_cast<std::size_t>(type.span.length);
    if (type.span.start < 0 || start + length > text.size()) return type.name;
    std::string written(text.substr(start, length));
    const auto bracket = written.find('[');
    if (bracket != std::string::npos) written.resize(bracket);
    while (!written.empty() && (written.back() == ' ' || written.back() == '\t')) written.pop_back();
    return written.empty() ? type.name : written;
}

std::vector<SummaryParameter> parametersOf(std::string_view text, const std::vector<Parameter>& parameters) {
    std::vector<SummaryParameter> out;
    out.reserve(parameters.size());
    for (const auto& parameter : parameters) {
        out.push_back({parameter.name, typeText(text, parameter.type), parameter.type.isArray});
    }
    return out;
}

std::string eventName(const EventDecl& event) {
    return event.remoteObjectType ? *event.remoteObjectType + "." + event.name : event.name;
}

struct Callable {
    int start{0};
    const FunctionDecl* function{nullptr};
    const EventDecl* event{nullptr};
};

std::vector<Callable> inSourceOrder(const std::vector<FunctionDecl>& functions,
                                    const std::vector<EventDecl>& events) {
    std::vector<Callable> out;
    out.reserve(functions.size() + events.size());
    for (const auto& function : functions) out.push_back({function.span.start, &function, nullptr});
    for (const auto& event : events) out.push_back({event.span.start, nullptr, &event});
    std::stable_sort(out.begin(), out.end(),
                     [](const Callable& left, const Callable& right) { return left.start < right.start; });
    return out;
}

void addScope(SourceSummary& summary, std::string_view text, const std::string& state,
              const std::vector<FunctionDecl>& functions, const std::vector<EventDecl>& events,
              const std::vector<CustomEventDecl>& custom) {
    for (const auto& item : inSourceOrder(functions, events)) {
        if (item.function != nullptr) {
            summary.functions.push_back({item.function->name, state, item.function->isNative, false});
        } else {
            summary.functions.push_back({eventName(*item.event), state, item.event->isNative, true});
            summary.events.push_back(
                {eventName(*item.event), state, false, parametersOf(text, item.event->parameters)});
        }
    }
    for (const auto& event : custom) {
        summary.functions.push_back({event.name, state, false, true});
        summary.events.push_back({event.name, state, true, {}});
    }
}

}

SourceSummary summarizeSource(std::string_view text) {
    const Script script = Parser::parse(text);
    SourceSummary summary;
    const Diagnostic* first = nullptr;
    for (const auto& diagnostic : script.diagnostics) {
        if (diagnostic.severity != Severity::Error) continue;
        if (!first || std::tie(diagnostic.span.line, diagnostic.span.column) < std::tie(first->span.line, first->span.column)) first = &diagnostic;
    }
    if (first) {
        summary.ok = false;
        summary.errorLine = first->span.line;
        summary.errorColumn = first->span.column;
        summary.errorMessage = first->message;
        return summary;
    }

    summary.name = script.name;
    summary.extends = script.extends ? *script.extends : std::string();
    for (const auto& import : script.imports) summary.imports.push_back(import.name);

    for (const auto& property : script.properties) {
        const bool isAuto = property.kind != PropertyKind::Full;
        const auto known = std::find_if(summary.properties.begin(), summary.properties.end(),
                                        [&](const SummaryProperty& item) { return item.name == property.name; });
        if (known == summary.properties.end()) summary.properties.push_back({property.name, isAuto});
        else known->isAuto = known->isAuto || isAuto;
        std::vector<const FunctionDecl*> accessors;
        if (property.getter) accessors.push_back(&*property.getter);
        if (property.setter) accessors.push_back(&*property.setter);
        std::stable_sort(accessors.begin(), accessors.end(), [](const FunctionDecl* left, const FunctionDecl* right) {
            return left->span.start < right->span.start;
        });
        for (const FunctionDecl* accessor : accessors) {
            summary.functions.push_back({property.name + "." + accessor->name, std::string(), accessor->isNative, false});
        }
    }
    addScope(summary, text, std::string(), script.functions, script.events, script.customEvents);
    for (const auto& state : script.states) {
        appendUnique(summary.states, state.name);
        if (state.isAuto && summary.autoState.empty()) summary.autoState = state.name;
        addScope(summary, text, state.name, state.functions, state.events, {});
    }
    return summary;
}

}

// --- Merged from workspace/source_search.cpp ---
namespace fo4::papyrus {

namespace {

constexpr std::uintmax_t k_max_source_bytes = 4u * 1024u * 1024u;
constexpr std::size_t k_cancel_line_interval = 256;
constexpr std::size_t k_max_line_chars = 240;

char fold(char ch) noexcept {
    return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch;
}

bool contains(std::string_view line, std::string_view needle) {
    return std::search(line.begin(), line.end(), needle.begin(), needle.end(),
                       [](char a, char b) { return fold(a) == fold(b); }) != line.end();
}

std::string trimmed(std::string_view line) {
    const auto first = line.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) return {};
    const auto last = line.find_last_not_of(" \t\r");
    auto text = std::string(line.substr(first, last - first + 1));
    if (text.size() > k_max_line_chars) {
        std::size_t cut = k_max_line_chars;
        while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0u) == 0x80u) --cut;
        text.resize(cut);
    }
    return text;
}

std::string relative_key(const std::filesystem::path& root, const std::filesystem::path& file) {
    std::error_code error;
    auto relative = std::filesystem::relative(file, root, error);
    auto key = fo4::io::generic_utf8(error ? file : relative);
    std::transform(key.begin(), key.end(), key.begin(), [](char ch) { return fold(ch); });
    return key;
}

}

SourceSearchResult search_papyrus_sources(std::span<const std::filesystem::path> roots,
                                          const std::string& text,
                                          std::size_t limit,
                                          const std::function<bool()>& cancelled) {
    if (text.empty()) throw std::invalid_argument("source search needs text to look for");
    if (limit == 0) throw std::invalid_argument("source search limit must be positive");

    SourceSearchResult result;
    std::set<std::string> seen;
    bool stopped = false;
    const auto poll = [&] {
        stopped = stopped || (cancelled && cancelled());
        return stopped;
    };
    for (const auto& root : roots) {
        const auto files = enumeratePapyrusFiles(root, poll);
        if (stopped || poll()) {
            result.cancelled = true;
            return result;
        }
        for (const auto& file : files) {
            if (poll()) {
                result.cancelled = true;
                return result;
            }
            if (!seen.insert(relative_key(root, file)).second) continue;
            std::error_code sizeError;
            const auto size = std::filesystem::file_size(file, sizeError);
            if (sizeError || size > k_max_source_bytes) continue;
            std::ifstream in(file, std::ios::binary);
            if (!in) continue;
            ++result.files_scanned;

            std::string line;
            std::size_t number = 0;
            while (std::getline(in, line)) {
                ++number;
                if (number % k_cancel_line_interval == 0 && poll()) {
                    result.cancelled = true;
                    return result;
                }
                if (!fo4::text::is_valid_utf8(line)) line = fo4::text::windows1252_to_utf8(line);
                if (!contains(line, text)) continue;
                if (result.hits.size() == limit) {
                    result.truncated = true;
                    return result;
                }
                result.hits.push_back({file, fo4::io::utf8(file.stem()), number, trimmed(line)});
            }
        }
    }
    return result;
}

}
