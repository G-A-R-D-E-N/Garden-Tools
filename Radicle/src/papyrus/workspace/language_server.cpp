#include <fo4/papyrus/language_server.hpp>

#include <fo4/io/path_text.hpp>
#include <fo4/papyrus/code_generator.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <exception>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

namespace fo4::papyrus {

namespace {

using Json = nlohmann::json;

constexpr int k_parseError = -32700;
constexpr int k_invalidRequest = -32600;
constexpr int k_methodNotFound = -32601;
constexpr int k_invalidParams = -32602;
constexpr int k_internalError = -32603;
constexpr int k_notInitialized = -32002;

std::string dumped(const Json& value) {
    return value.dump(-1, ' ', false, Json::error_handler_t::replace);
}

std::string response(const Json& id, Json result) {
    return dumped(Json{{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(result)}});
}

std::string errorResponse(const Json& id, int code, const std::string& message) {
    return dumped(Json{{"jsonrpc", "2.0"},
                       {"id", id},
                       {"error", {{"code", code}, {"message", message}}}});
}

std::string notification(const char* method, Json params) {
    return dumped(Json{{"jsonrpc", "2.0"}, {"method", method}, {"params", std::move(params)}});
}

std::size_t sequenceLength(unsigned char lead) {
    if (lead >= 0xF0) return 4;
    if (lead >= 0xE0) return 3;
    if (lead >= 0xC0) return 2;
    return 1;
}

std::size_t lineStartOf(std::string_view text, std::size_t line) {
    std::size_t start = 0;
    for (std::size_t i = 0; i < line; ++i) {
        const auto newline = text.find('\n', start);
        if (newline == std::string_view::npos) return text.size();
        start = newline + 1;
    }
    return start;
}

std::size_t offsetAt(std::string_view text, const Json& position, bool utf8) {
    const auto line = static_cast<std::size_t>(std::max(0, position.value("line", 0)));
    const auto character = static_cast<std::size_t>(std::max(0, position.value("character", 0)));
    std::size_t offset = lineStartOf(text, line);
    auto end = text.find('\n', offset);
    if (end == std::string_view::npos) end = text.size();
    if (end > offset && text[end - 1] == '\r') --end;
    if (utf8) return std::min(offset + character, end);

    std::size_t units = 0;
    while (offset < end && units < character) {
        const auto length = sequenceLength(static_cast<unsigned char>(text[offset]));
        units += length == 4 ? 2 : 1;
        offset += length;
    }
    return std::min(offset, end);
}

Json positionAt(std::string_view text, std::size_t offset, bool utf8) {
    offset = std::min(offset, text.size());
    std::size_t line = 0;
    std::size_t start = 0;
    for (std::size_t i = 0; i < offset; ++i) {
        if (text[i] == '\n') {
            ++line;
            start = i + 1;
        }
    }
    std::size_t character = offset - start;
    if (!utf8) {
        character = 0;
        for (std::size_t i = start; i < offset;) {
            const auto length = sequenceLength(static_cast<unsigned char>(text[i]));
            character += length == 4 ? 2 : 1;
            i += length;
        }
    }
    return Json{{"line", line}, {"character", character}};
}

Json rangeOf(std::string_view text, int start, int length, bool utf8) {
    const auto begin = static_cast<std::size_t>(std::max(0, start));
    const auto end = begin + static_cast<std::size_t>(std::max(0, length));
    return Json{{"start", positionAt(text, begin, utf8)}, {"end", positionAt(text, end, utf8)}};
}

std::optional<std::string> readText(const std::string& path) {
    std::ifstream stream(fo4::io::from_utf8(path), std::ios::binary);
    if (!stream) return std::nullopt;
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

int completionKind(const std::string& kind) {
    static const std::map<std::string, int> kinds = {
        {"Function", 3},  {"StructMember", 5}, {"Local", 6},   {"Parameter", 6},
        {"Variable", 6},  {"Script", 7},       {"Type", 7},    {"Property", 10},
        {"Keyword", 14},  {"Struct", 22},      {"Event", 23},  {"CustomEvent", 23},
    };
    const auto found = kinds.find(kind);
    return found == kinds.end() ? 1 : found->second;
}

std::string textOr(const Json& object, const char* key) {
    const auto found = object.find(key);
    return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

std::string joinedImports(const Json& value) {
    if (value.is_string()) return value.get<std::string>();
    std::string joined;
    if (value.is_array()) {
        for (const auto& entry : value) {
            if (!entry.is_string()) continue;
            if (!joined.empty()) joined += ';';
            joined += entry.get<std::string>();
        }
    }
    return joined;
}

}  // namespace

struct LanguageServer::Session {
    LanguageServer& server;

    const std::string* imports() const {
        return server.options_.imports.empty() ? nullptr : &server.options_.imports;
    }

    std::vector<std::filesystem::path> rootsFor(const Document& document) const {
        std::vector<std::filesystem::path> roots;
        if (!document.path.empty()) {
            const auto folder = fo4::io::from_utf8(document.path).parent_path();
            roots = AnalysisService::naturalRootsFor(folder);
        }
        roots.insert(roots.end(), server.options_.baseImports.begin(),
                     server.options_.baseImports.end());
        return roots;
    }

    static const std::string* pathOf(const Document& document) {
        return document.path.empty() ? nullptr : &document.path;
    }

    struct OpenScripts {
        std::vector<Script> scripts;
        std::vector<const Script*> pointers;
    };

    OpenScripts otherScripts(const Document& current) const {
        OpenScripts open;
        for (const auto& [uri, document] : server.documents_) {
            if (&document == &current || document.path.empty()) continue;
            try {
                open.scripts.push_back(
                    Parser::parse(document.text, std::optional<std::string>(document.path)));
            } catch (const std::exception&) {
                continue;
            }
        }
        for (const auto& script : open.scripts) open.pointers.push_back(&script);
        return open;
    }

    void publish(const std::string& uri, Document& document, std::vector<std::string>& out) const {
        document.published = diagnosticsFor(uri, document);
        out.push_back(document.published);
    }

    void republishOthers(const std::string& changed, std::vector<std::string>& out) const {
        for (auto& [uri, document] : server.documents_) {
            if (uri == changed) continue;
            auto next = diagnosticsFor(uri, document);
            if (next == document.published) continue;
            document.published = std::move(next);
            out.push_back(document.published);
        }
    }

    std::string diagnosticsFor(const std::string& uri, const Document& document) const {
        const bool utf8 = server.utf8Positions_;
        Json list = Json::array();
        try {
            const auto open = otherScripts(document);
            const auto reply = Json::parse(AnalysisService::checkTextJson(
                document.text, pathOf(document), document.version, imports(), rootsFor(document),
                open.pointers));
            for (const auto* key : {"diagnostics", "hints"}) {
                for (const auto& item : reply.at(key)) {
                    const auto severity = textOr(item, "severity");
                    Json entry{
                        {"range", rangeOf(document.text, item.value("start", 0),
                                          item.value("length", 0), utf8)},
                        {"severity", severity == "error" ? 1 : severity == "warning" ? 2 : 4},
                        {"code", textOr(item, "code")},
                        {"source", "papyrus"},
                        {"message", textOr(item, "message")},
                    };
                    if (severity == "hint") entry["tags"] = Json::array({1});
                    list.push_back(std::move(entry));
                }
            }
            if (!reply.value("complete", true) && reply.at("diagnostics").empty()) {
                list.push_back(Json{
                    {"range", rangeOf(document.text, 0, 0, utf8)},
                    {"severity", 3},
                    {"source", "papyrus"},
                    {"message",
                     "Name and type checking is off: a parent script is not on the import roots."},
                });
            }
        } catch (const std::exception& failure) {
            list.push_back(Json{{"range", rangeOf(document.text, 0, 0, utf8)},
                                {"severity", 2},
                                {"source", "papyrus"},
                                {"message", std::string("Analysis failed: ") + failure.what()}});
        }
        return notification("textDocument/publishDiagnostics",
                            Json{{"uri", uri},
                                 {"version", document.version},
                                 {"diagnostics", std::move(list)}});
    }

    Json initialize(const Json& params) const {
        const auto capabilities = params.value("capabilities", Json::object());
        const auto general = capabilities.value("general", Json::object());
        for (const auto& encoding : general.value("positionEncodings", Json::array())) {
            if (encoding.is_string() && encoding.get<std::string>() == "utf-8") {
                server.utf8Positions_ = true;
            }
        }

        const auto options = params.find("initializationOptions");
        if (options != params.end() && options->is_object()) {
            const auto extra = joinedImports(options->value("imports", Json()));
            if (!extra.empty()) {
                auto& joined = server.options_.imports;
                if (!joined.empty()) joined += ';';
                joined += extra;
            }
        }
        server.initialized_ = true;

        return Json{
            {"capabilities",
             {{"positionEncoding", server.utf8Positions_ ? "utf-8" : "utf-16"},
              {"textDocumentSync", {{"openClose", true}, {"change", 1}, {"save", true}}},
              {"completionProvider", {{"triggerCharacters", Json::array({"."})}}},
              {"hoverProvider", true},
              {"signatureHelpProvider", {{"triggerCharacters", Json::array({"(", ","})}}},
              {"definitionProvider", true}}},
            {"serverInfo", {{"name", "radicle-papyrus"}}},
        };
    }

    Json completion(const Document& document, int offset) const {
        const auto open = otherScripts(document);
        const auto reply = Json::parse(AnalysisService::completionJson(
            document.text, pathOf(document), offset, imports(), rootsFor(document),
            open.pointers));
        const auto range = rangeOf(document.text, reply.value("replaceStart", offset),
                                   reply.value("replaceLength", 0), server.utf8Positions_);
        Json items = Json::array();
        for (const auto& item : reply.value("items", Json::array())) {
            const auto label = textOr(item, "label");
            Json entry{{"label", label},
                       {"kind", completionKind(textOr(item, "kind"))},
                       {"detail", textOr(item, "detail")},
                       {"textEdit", {{"range", range}, {"newText", textOr(item, "insertText")}}}};
            const auto documentation = textOr(item, "documentation");
            if (!documentation.empty()) entry["documentation"] = documentation;
            items.push_back(std::move(entry));
        }
        const bool truncated =
            items.size() >= static_cast<std::size_t>(AnalysisService::k_maxCompletions);
        return Json{{"isIncomplete", truncated}, {"items", std::move(items)}};
    }

    Json symbolAt(const Document& document, int offset) const {
        const auto open = otherScripts(document);
        return Json::parse(AnalysisService::symbolAtJson(document.text, pathOf(document), offset,
                                                         imports(), rootsFor(document),
                                                         open.pointers));
    }

    Json signatureHelp(const Document& document, int offset) const {
        const auto open = otherScripts(document);
        const auto reply = Json::parse(AnalysisService::signatureHelpJson(
            document.text, pathOf(document), offset, imports(), rootsFor(document), open.pointers));
        if (!reply.value("active", false)) return nullptr;
        const auto documented = [](const Json& source) {
            Json entry{{"label", textOr(source, "label")}};
            const auto documentation = textOr(source, "documentation");
            if (!documentation.empty()) entry["documentation"] = documentation;
            return entry;
        };
        Json signatures = Json::array();
        for (const auto& item : reply.at("signatures")) {
            auto signature = documented(item);
            Json parameters = Json::array();
            for (const auto& parameter : item.at("parameters")) {
                parameters.push_back(documented(parameter));
            }
            signature["parameters"] = std::move(parameters);
            signatures.push_back(std::move(signature));
        }
        return Json{{"signatures", std::move(signatures)},
                    {"activeSignature", reply.value("activeSignature", 0)},
                    {"activeParameter", reply.value("activeParameter", 0)}};
    }

    Json hover(const Document& document, int offset) const {
        const auto symbol = symbolAt(document, offset);
        if (!symbol.value("resolved", false)) return nullptr;
        std::string value = "```papyrus\n" + textOr(symbol, "signature") + "\n```";
        const auto container = textOr(symbol, "container");
        if (!container.empty()) value += "\n\nin `" + container + "`";
        const auto documentation = textOr(symbol, "documentation");
        if (!documentation.empty()) value += "\n\n" + documentation;
        return Json{{"contents", {{"kind", "markdown"}, {"value", value}}}};
    }

    Json definition(const std::string& uri, const Document& document, int offset) const {
        const auto symbol = symbolAt(document, offset);
        if (!symbol.value("resolved", false)) return nullptr;
        const int length = symbol.value("length", 0);
        const bool utf8 = server.utf8Positions_;
        if (symbol.value("sameFile", false)) {
            return Json{{"uri", uri},
                        {"range", rangeOf(document.text, symbol.value("start", 0), length, utf8)}};
        }

        const auto path = textOr(symbol, "file");
        auto target = path.empty() ? std::nullopt : readText(path);
        for (const auto& [openUri, other] : server.documents_) {
            if (!path.empty() && other.path == path) target = other.text;
        }
        if (!target) return nullptr;
        const auto line = static_cast<std::size_t>(std::max(1, symbol.value("line", 1)) - 1);
        const auto column = static_cast<std::size_t>(std::max(1, symbol.value("column", 1)) - 1);
        const auto start = static_cast<int>(lineStartOf(*target, line) + column);
        std::error_code error;
        const auto absolute = std::filesystem::absolute(fo4::io::from_utf8(path), error);
        const auto full = error ? path : fo4::io::utf8(absolute);
        return Json{{"uri", LanguageServer::pathToUri(full)},
                    {"range", rangeOf(*target, start, length, utf8)}};
    }

    void notify(const std::string& method, const Json& params, std::vector<std::string>& out) const {
        if (method == "textDocument/didOpen") {
            const auto& item = params.at("textDocument");
            const auto uri = item.at("uri").get<std::string>();
            Document document{item.at("text").get<std::string>(), LanguageServer::uriToPath(uri),
                              item.value("version", 0)};
            auto& stored = server.documents_[uri] = std::move(document);
            publish(uri, stored, out);
            republishOthers(uri, out);
        } else if (method == "textDocument/didChange") {
            const auto uri = params.at("textDocument").at("uri").get<std::string>();
            const auto found = server.documents_.find(uri);
            const auto& changes = params.at("contentChanges");
            if (found == server.documents_.end() || !changes.is_array() || changes.empty()) return;
            found->second.text = changes.back().at("text").get<std::string>();
            found->second.version = params.at("textDocument").value("version", 0);
            publish(uri, found->second, out);
            republishOthers(uri, out);
        } else if (method == "textDocument/didSave") {
            for (auto& [uri, document] : server.documents_) publish(uri, document, out);
        } else if (method == "textDocument/didClose") {
            const auto uri = params.at("textDocument").at("uri").get<std::string>();
            if (server.documents_.erase(uri) != 0) {
                out.push_back(notification("textDocument/publishDiagnostics",
                                           Json{{"uri", uri}, {"diagnostics", Json::array()}}));
                republishOthers(uri, out);
            }
        }
    }

    std::string request(const Json& id, const std::string& method, const Json& params) const {
        if (method == "initialize") return response(id, initialize(params));
        if (method == "shutdown") {
            server.shutdown_ = true;
            return response(id, nullptr);
        }
        const bool completes = method == "textDocument/completion";
        const bool hovers = method == "textDocument/hover";
        const bool signs = method == "textDocument/signatureHelp";
        if (!completes && !hovers && !signs && method != "textDocument/definition") {
            return errorResponse(id, k_methodNotFound, "Method not found: " + method);
        }

        const auto uri = params.at("textDocument").at("uri").get<std::string>();
        const auto found = server.documents_.find(uri);
        if (found == server.documents_.end()) {
            return errorResponse(id, k_invalidParams, "The document is not open: " + uri);
        }
        const auto& document = found->second;
        const auto offset = static_cast<int>(
            offsetAt(document.text, params.at("position"), server.utf8Positions_));
        if (completes) return response(id, completion(document, offset));
        if (hovers) return response(id, hover(document, offset));
        if (signs) return response(id, signatureHelp(document, offset));
        return response(id, definition(uri, document, offset));
    }
};

LanguageServer::LanguageServer(LanguageServerOptions options) : options_(std::move(options)) {}

std::vector<std::string> LanguageServer::handle(std::string_view message) {
    std::vector<std::string> out;
    const auto parsed = Json::parse(message, nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object()) {
        out.push_back(errorResponse(nullptr, k_parseError, "Invalid JSON-RPC message"));
        return out;
    }

    const auto method = textOr(parsed, "method");
    const bool isRequest = parsed.contains("id");
    const auto id = isRequest ? parsed.at("id") : Json();
    if (method.empty()) return out;
    if (method == "exit") {
        exitCode_ = shutdown_ ? 0 : 1;
        return out;
    }

    if (shutdown_ || (!initialized_ && method != "initialize")) {
        if (isRequest) {
            out.push_back(shutdown_
                              ? errorResponse(id, k_invalidRequest, "The server is shutting down")
                              : errorResponse(id, k_notInitialized, "Send initialize first"));
        }
        return out;
    }

    const auto params = parsed.value("params", Json::object());
    const Session session{*this};
    try {
        if (isRequest) {
            out.push_back(session.request(id, method, params));
        } else {
            session.notify(method, params, out);
        }
    } catch (const Json::exception& failure) {
        if (isRequest) out.push_back(errorResponse(id, k_invalidParams, failure.what()));
    } catch (const std::exception& failure) {
        if (isRequest) {
            out.push_back(errorResponse(id, k_internalError, failure.what()));
        } else {
            out.push_back(notification("window/logMessage",
                                       Json{{"type", 1}, {"message", failure.what()}}));
        }
    }
    return out;
}

std::string LanguageServer::uriToPath(std::string_view uri) {
    constexpr std::string_view k_scheme = "file://";
    if (!uri.starts_with(k_scheme)) return {};
    const auto hex = [](char ch) {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
        if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
        return -1;
    };
    const auto rest = uri.substr(k_scheme.size());
    std::string decoded;
    for (std::size_t i = 0; i < rest.size(); ++i) {
        if (rest[i] == '%' && i + 2 < rest.size() && hex(rest[i + 1]) >= 0 && hex(rest[i + 2]) >= 0) {
            decoded += static_cast<char>(hex(rest[i + 1]) * 16 + hex(rest[i + 2]));
            i += 2;
        } else {
            decoded += rest[i];
        }
    }
    if (decoded.empty()) return {};
    if (decoded.front() != '/') return "//" + decoded;
    if (decoded.size() >= 3 && decoded[2] == ':' &&
        std::isalpha(static_cast<unsigned char>(decoded[1])) != 0) {
        decoded.erase(0, 1);
    }
    return decoded;
}

std::string LanguageServer::pathToUri(std::string_view path) {
    constexpr std::string_view k_digits = "0123456789ABCDEF";
    std::string generic(path);
    std::replace(generic.begin(), generic.end(), '\\', '/');
    std::string uri = generic.starts_with("//")  ? "file:"
                      : generic.starts_with("/") ? "file://"
                                                 : "file:///";
    for (const char ch : generic) {
        const auto byte = static_cast<unsigned char>(ch);
        const bool plain = (byte < 0x80 && std::isalnum(byte) != 0) || ch == '/' || ch == '-' ||
                           ch == '_' || ch == '.' || ch == '~' || ch == ':';
        if (plain) {
            uri += ch;
        } else {
            uri += '%';
            uri += k_digits[byte >> 4];
            uri += k_digits[byte & 0x0F];
        }
    }
    return uri;
}

}  // namespace fo4::papyrus
