#include <fo4/graph/builtin_node_definitions.hpp>
#include <fo4/graph/wiki_docs.hpp>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <regex>
#include <sstream>
#include <string_view>
#include <vector>

namespace fo4::graph {
namespace builtinDefinitions {
namespace {

PinDefinition execIn() {
    return PinDefinition{std::string(pinIds::kExec), "", PinDirection::In, PinKind::Exec,
                         std::nullopt, false, std::nullopt, std::nullopt};
}

PinDefinition execOut(std::string_view id, std::string_view label) {
    return PinDefinition{std::string(id), std::string(label), PinDirection::Out, PinKind::Exec,
                         std::nullopt, false, std::nullopt, std::nullopt};
}

PinDefinition dataIn(std::string_view id, std::string_view label, PinTypeExpr type,
                     bool optional = false) {
    return PinDefinition{std::string(id), std::string(label), PinDirection::In, PinKind::Data,
                         std::move(type), optional, std::nullopt, std::nullopt};
}

PinDefinition dataOut(std::string_view id, std::string_view label, PinTypeExpr type) {
    return PinDefinition{std::string(id), std::string(label), PinDirection::Out, PinKind::Data,
                         std::move(type), false, std::nullopt, std::nullopt};
}

NodeDefinition make(std::string id, GraphNodeKind kind, std::string title, std::string category,
                    std::vector<PinDefinition> pins, std::optional<std::string> summary = std::nullopt,
                    bool isPure = false, std::optional<std::string> localNameHint = std::nullopt,
                    std::optional<std::string> memberName = std::nullopt) {
    NodeDefinition definition;
    definition.id = std::move(id);
    definition.kind = kind;
    definition.title = std::move(title);
    definition.category = std::move(category);
    definition.summary = std::move(summary);
    definition.isPure = isPure;
    definition.localNameHint = std::move(localNameHint);
    definition.memberName = std::move(memberName);
    definition.pins = std::move(pins);
    return definition;
}

struct ArrayMember {
    std::string_view name;
    std::string_view result;
    bool pure;
};

constexpr ArrayMember kArrayMembers[] = {
    {"Length", "int", true},
    {"Find", "int", false},
    {"RFind", "int", false},
    {"FindStruct", "int", false},
    {"RFindStruct", "int", false},
    {"Add", "None", false},
    {"Insert", "None", false},
    {"Remove", "None", false},
    {"RemoveLast", "None", false},
    {"Clear", "None", false},
    {"GetMatchingStructs", "array", false},
};

struct BinaryOperator {
    std::string_view id;
    std::string_view title;
    std::string_view token;
    std::string_view result;
};

constexpr BinaryOperator kBinaryOperators[] = {
    {"add", "Add", "+", ""},
    {"sub", "Subtract", "-", ""},
    {"mul", "Multiply", "*", ""},
    {"div", "Divide", "/", ""},
    {"mod", "Modulo", "%", ""},
    {"eq", "Equal", "==", "bool"},
    {"ne", "Not Equal", "!=", "bool"},
    {"lt", "Less Than", "<", "bool"},
    {"le", "Less Or Equal", "<=", "bool"},
    {"gt", "Greater Than", ">", "bool"},
    {"ge", "Greater Or Equal", ">=", "bool"},
    {"and", "And", "&&", "bool"},
    {"or", "Or", "||", "bool"},
};

struct UnaryOperator {
    std::string_view id;
    std::string_view title;
    std::string_view token;
    std::string_view type;
};

constexpr UnaryOperator kUnaryOperators[] = {
    {"not", "Not", "!", "bool"},
    {"neg", "Negate", "-", ""},
};

struct Literal {
    std::string_view type;
};

constexpr Literal kLiterals[] = {
    {"int"},
    {"float"},
    {"bool"},
    {"string"},
};

std::vector<NodeDefinition> build() {
    std::vector<NodeDefinition> all;

    all.push_back(make(std::string(builtinDefs::kBranch), GraphNodeKind::Branch, "Branch", "Flow",
                       {execIn(),
                        dataIn(pinIds::kCondition, "Condition", PinTypeExpr::concrete("bool")),
                        execOut(pinIds::kThen, "True"), execOut(pinIds::kElse, "False")},
                       "Runs one of two paths depending on a condition."));

    all.push_back(make(std::string(builtinDefs::kWhile), GraphNodeKind::While, "While", "Flow",
                       {execIn(),
                        dataIn(pinIds::kCondition, "Condition", PinTypeExpr::concrete("bool")),
                        execOut(pinIds::kBody, "Body"), execOut(pinIds::kCompleted, "Completed")},
                       "Repeats the body while the condition holds."));

    all.push_back(make(std::string(builtinDefs::kForEach), GraphNodeKind::ForEach, "For Each", "Flow",
                       {execIn(), dataIn(pinIds::kArray, "Array", PinTypeExpr::arrayOfGeneric()),
                        execOut(pinIds::kBody, "Body"),
                        dataOut(pinIds::kElement, "Element", PinTypeExpr::elementOfGeneric()),
                        dataOut(pinIds::kIndex, "Index", PinTypeExpr::concrete("int")),
                        execOut(pinIds::kCompleted, "Completed")},
                       "Walks an array. Lowered to a While loop over an index."));

    all.push_back(make(std::string(builtinDefs::kReturn), GraphNodeKind::Return, "Return", "Flow",
                       {execIn(), dataIn(pinIds::kValue, "Value", PinTypeExpr::any(), true)},
                       "Leaves the function, optionally with a value."));

    all.push_back(make(std::string(builtinDefs::kLocalDeclare), GraphNodeKind::LocalDeclare, "Local",
                       "Flow",
                       {execIn(), dataIn(pinIds::kValue, "Value", PinTypeExpr::any(), true),
                        execOut(pinIds::kThen, "")},
                       "Declares a variable that lives for one call of this function."));

    all.push_back(make(std::string(builtinDefs::kBreak), GraphNodeKind::Break, "Break", "Flow",
                       {execIn()}, "Leaves the enclosing loop."));

    all.push_back(make(std::string(builtinDefs::kContinue), GraphNodeKind::Continue, "Continue", "Flow",
                       {execIn()}, "Skips the rest of this pass and tests the loop again."));

    {
        auto reroute = make(std::string(builtinDefs::kReroute), GraphNodeKind::Reroute, "Reroute",
                            "Flow",
                            {dataIn(pinIds::kValue, "", PinTypeExpr::generic()),
                             dataOut(std::string(pinIds::kValue) + ".out", "", PinTypeExpr::generic())},
                            "Tidies a wire. Emits nothing.", true);
        all.push_back(std::move(reroute));
    }

    all.push_back(make(std::string(builtinDefs::kSelf), GraphNodeKind::Self, "Self", "Values",
                       {dataOut(pinIds::kValue, "Self", PinTypeExpr::selfType())},
                       std::nullopt, true, "self"));

    all.push_back(make(std::string(builtinDefs::kParent), GraphNodeKind::Parent, "Parent", "Values",
                       {dataOut(pinIds::kValue, "Parent", PinTypeExpr::selfType())},
                       std::nullopt, true));

    all.push_back(make(std::string(builtinDefs::kNoneValue), GraphNodeKind::NoneValue, "None", "Values",
                       {dataOut(pinIds::kValue, "None", PinTypeExpr::concrete("None"))},
                       std::nullopt, true));

    all.push_back(make(std::string(builtinDefs::kCast), GraphNodeKind::Cast, "Cast", "Values",
                       {dataIn(pinIds::kValue, "Value", PinTypeExpr::any()),
                        dataOut(pinIds::kReturn, "Result", PinTypeExpr::any())},
                       "Converts a value to another type with 'as'.", true, "cast"));

    all.push_back(make(std::string(builtinDefs::kTypeCheck), GraphNodeKind::TypeCheck, "Is", "Values",
                       {dataIn(pinIds::kValue, "Value", PinTypeExpr::any()),
                        dataOut(pinIds::kReturn, "Result", PinTypeExpr::concrete("bool"))},
                       "Tests whether a value is of a type.", true, "isType"));

    all.push_back(make(std::string(builtinDefs::kNewArray), GraphNodeKind::NewArray, "New Array",
                       "Array",
                       {dataIn(pinIds::kIndex, "Size", PinTypeExpr::concrete("int")),
                        dataOut(pinIds::kReturn, "Array", PinTypeExpr::arrayOfGeneric())},
                       std::nullopt, true, "array"));

    all.push_back(make(std::string(builtinDefs::kIndexGet), GraphNodeKind::IndexGet, "Get At", "Array",
                       {dataIn(pinIds::kArray, "Array", PinTypeExpr::arrayOfGeneric()),
                        dataIn(pinIds::kIndex, "Index", PinTypeExpr::concrete("int")),
                        dataOut(pinIds::kReturn, "Value", PinTypeExpr::elementOfGeneric())},
                       std::nullopt, true, "item"));

    all.push_back(make(std::string(builtinDefs::kIndexSet), GraphNodeKind::IndexSet, "Set At", "Array",
                       {execIn(), dataIn(pinIds::kArray, "Array", PinTypeExpr::arrayOfGeneric()),
                        dataIn(pinIds::kIndex, "Index", PinTypeExpr::concrete("int")),
                        dataIn(pinIds::kValue, "Value", PinTypeExpr::elementOfGeneric()),
                        execOut(pinIds::kThen, "")}));

    all.push_back(make(std::string(builtinDefs::kStructNew), GraphNodeKind::StructNew, "New Struct",
                       "Struct", {dataOut(pinIds::kReturn, "Struct", PinTypeExpr::any())},
                       std::nullopt, true));

    all.push_back(make(std::string(builtinDefs::kStructGet), GraphNodeKind::StructGet, "Get Member",
                       "Struct",
                       {dataIn(pinIds::kTarget, "Struct", PinTypeExpr::any()),
                        dataOut(pinIds::kValue, "Value", PinTypeExpr::any())},
                       std::nullopt, true));

    all.push_back(make(std::string(builtinDefs::kStructSet), GraphNodeKind::StructSet, "Set Member",
                       "Struct",
                       {execIn(), dataIn(pinIds::kTarget, "Struct", PinTypeExpr::any()),
                        dataIn(pinIds::kValue, "Value", PinTypeExpr::any()),
                        execOut(pinIds::kThen, "")}));

    all.push_back(make(std::string(builtinDefs::kVariableGet), GraphNodeKind::VariableGet,
                       "Get Variable", "Variables",
                       {dataOut(pinIds::kValue, "Value", PinTypeExpr::any())},
                       std::nullopt, true));

    all.push_back(make(std::string(builtinDefs::kVariableSet), GraphNodeKind::VariableSet,
                       "Set Variable", "Variables",
                       {execIn(), dataIn(pinIds::kValue, "Value", PinTypeExpr::any()),
                        execOut(pinIds::kThen, "")}));

    all.push_back(make(std::string(builtinDefs::kFunctionEntry), GraphNodeKind::FunctionEntry,
                       "Function", "Flow", {execOut(pinIds::kExec, "")},
                       "Declares a function this script provides."));

    for (const auto& literal : kLiterals) {
        const std::string id = std::string(builtinDefs::kLiteralPrefix) + std::string(literal.type);
        all.push_back(make(id, GraphNodeKind::Literal, std::string(literal.type), "Values",
                           {dataOut(pinIds::kValue, "Value",
                                    PinTypeExpr::concrete(std::string(literal.type)))},
                           std::nullopt, true, std::string(literal.type)));
    }

    for (const auto& op : kBinaryOperators) {
        const std::string id = std::string(builtinDefs::kOperatorPrefix) + std::string(op.id);
        std::vector<PinDefinition> pins{
            dataIn(pinIds::kLeft, "A", PinTypeExpr::generic()),
            dataIn(pinIds::kRight, "B", PinTypeExpr::generic()),
        };
        pins.push_back(dataOut(pinIds::kReturn, "Result",
                               op.result.empty() ? PinTypeExpr::generic()
                                                 : PinTypeExpr::concrete(std::string(op.result))));
        all.push_back(make(id, GraphNodeKind::Binary, std::string(op.title), "Math", std::move(pins),
                           std::nullopt, true, std::string(op.id)));
    }

    for (const auto& op : kUnaryOperators) {
        const std::string id = std::string(builtinDefs::kOperatorPrefix) + std::string(op.id);
        std::vector<PinDefinition> pins{
            dataIn(pinIds::kValue, "Value",
                   op.type.empty() ? PinTypeExpr::generic()
                                   : PinTypeExpr::concrete(std::string(op.type))),
            dataOut(pinIds::kReturn, "Result",
                    op.type.empty() ? PinTypeExpr::generic()
                                    : PinTypeExpr::concrete(std::string(op.type))),
        };
        all.push_back(make(id, GraphNodeKind::Unary, std::string(op.title), "Math", std::move(pins),
                           std::nullopt, true, std::string(op.id)));
    }

    for (const auto& member : kArrayMembers) {
        std::vector<PinDefinition> pins;
        if (!member.pure) pins.push_back(execIn());
        pins.push_back(dataIn(pinIds::kArray, "Array", PinTypeExpr::arrayOfGeneric()));

        const auto name = member.name;
        if (name == "Find" || name == "RFind") {
            pins.push_back(dataIn(pinIds::kValue, "Value", PinTypeExpr::elementOfGeneric()));
            pins.push_back(dataIn(pinIds::kIndex, "Start Index", PinTypeExpr::concrete("int"),
                                  true));
        } else if (name == "FindStruct" || name == "RFindStruct" || name == "GetMatchingStructs") {
            pins.push_back(dataIn("member", "Member Name", PinTypeExpr::concrete("string")));
            pins.push_back(dataIn(pinIds::kValue, "Value", PinTypeExpr::any()));
            pins.push_back(dataIn(pinIds::kIndex, "Start Index", PinTypeExpr::concrete("int"),
                                  true));
        } else if (name == "Add" || name == "Insert") {
            pins.push_back(dataIn(pinIds::kElement, "Element", PinTypeExpr::elementOfGeneric()));
            pins.push_back(dataIn(pinIds::kIndex, "Index", PinTypeExpr::concrete("int"),
                                  true));
        } else if (name == "Remove") {
            pins.push_back(dataIn(pinIds::kIndex, "Index", PinTypeExpr::concrete("int")));
            pins.push_back(dataIn("count", "Count", PinTypeExpr::concrete("int"), true));
        }

        if (member.result == "array") {
            pins.push_back(dataOut(pinIds::kReturn, "Result", PinTypeExpr::arrayOfGeneric()));
        } else if (member.result != "None") {
            pins.push_back(
                dataOut(pinIds::kReturn, "Result", PinTypeExpr::concrete(std::string(member.result))));
        }

        if (!member.pure) pins.push_back(execOut(pinIds::kThen, ""));

        std::string id = std::string(builtinDefs::kArrayPrefix);
        for (const char c : member.name) id.push_back(static_cast<char>(std::tolower(c)));
        std::string lowerName;
        for (const char c : member.name) lowerName.push_back(static_cast<char>(std::tolower(c)));
        all.push_back(make(id, GraphNodeKind::ArrayOp, std::string(member.name), "Array",
                           std::move(pins), std::nullopt, member.pure, lowerName,
                           std::string(member.name)));
    }

    return all;
}

}

const std::vector<NodeDefinition>& all() {
    static const std::vector<NodeDefinition> catalog = build();
    return catalog;
}

const NodeDefinition* find(std::string_view id) {
    if (id.empty()) return nullptr;
    for (const auto& definition : all()) {
        if (equalsIgnoreCase(definition.id, id)) return &definition;
    }
    return nullptr;
}

std::optional<std::string_view> operatorToken(std::string_view definitionId) {
    const std::string_view prefix = builtinDefs::kOperatorPrefix;
    if (definitionId.size() <= prefix.size() ||
        !startsWithIgnoreCase(definitionId, prefix)) {
        return std::nullopt;
    }
    const auto suffix = definitionId.substr(prefix.size());
    for (const auto& op : kBinaryOperators) {
        if (equalsIgnoreCase(op.id, suffix)) return op.token;
    }
    for (const auto& op : kUnaryOperators) {
        if (equalsIgnoreCase(op.id, suffix)) return op.token;
    }
    return std::nullopt;
}

std::optional<std::string_view> arrayMemberName(std::string_view definitionId) {
    const std::string_view prefix = builtinDefs::kArrayPrefix;
    if (definitionId.size() <= prefix.size() ||
        !startsWithIgnoreCase(definitionId, prefix)) {
        return std::nullopt;
    }
    const auto suffix = definitionId.substr(prefix.size());
    for (const auto& member : kArrayMembers) {
        if (equalsIgnoreCase(member.name, suffix)) return member.name;
    }
    return std::nullopt;
}

const std::vector<std::string>& arrayMemberNames() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> out;
        out.reserve(std::size(kArrayMembers));
        for (const auto& member : kArrayMembers) out.emplace_back(member.name);
        return out;
    }();
    return names;
}

}
}

namespace fo4::graph {
namespace {

std::string trim(std::string value) {
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front()))) {
        value.erase(value.begin());
    }
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) {
        value.pop_back();
    }
    return value;
}

std::string lower(std::string_view value) {
    std::string out;
    out.reserve(value.size());
    for (const char c : value) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

std::string ciKey(std::string_view value) { return lower(value); }

std::string htmlDecode(std::string_view html) {
    std::string out;
    out.reserve(html.size());
    for (std::size_t i = 0; i < html.size();) {
        if (html[i] != '&') {
            out.push_back(html[i++]);
            continue;
        }
        const auto semi = html.find(';', i);
        if (semi == std::string_view::npos || semi - i > 12) {
            out.push_back(html[i++]);
            continue;
        }
        const auto entity = html.substr(i, semi - i + 1);
        std::string decoded;
        if (entity == "&amp;") decoded = "&";
        else if (entity == "&lt;") decoded = "<";
        else if (entity == "&gt;") decoded = ">";
        else if (entity == "&quot;") decoded = "\"";
        else if (entity == "&apos;") decoded = "'";
        else if (entity == "&nbsp;") decoded = " ";
        else if (entity.size() > 3 && entity[1] == '#') {
            const auto body = entity.substr(2, entity.size() - 3);
            try {
                const auto isHex = !body.empty() && (body[0] == 'x' || body[0] == 'X');
                const auto number = static_cast<unsigned long long>(std::stoul(
                    std::string(isHex ? body.substr(1) : body), nullptr, isHex ? 16 : 10));
                if (number <= 0x7F) decoded.assign(1, static_cast<char>(number));
            } catch (const std::exception&) {
            }
        }
        if (!decoded.empty()) {
            out += decoded;
            i = semi + 1;
        } else {
            out.push_back(html[i++]);
        }
    }
    return out;
}

std::string urlDecode(std::string_view value) {
    std::string out;
    out.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '%' && i + 2 < value.size()) {
            const auto hex = value.substr(i + 1, 2);
            const auto isHexDigit = [](char c) {
                return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                       (c >= 'A' && c <= 'F');
            };
            if (isHexDigit(hex[0]) && isHexDigit(hex[1])) {
                out.push_back(static_cast<char>(std::stoul(std::string(hex), nullptr, 16)));
                i += 2;
                continue;
            }
        }
        out.push_back(value[i]);
    }
    return out;
}

bool wildcardMatch(std::string_view name, std::string_view pattern) {
    if (pattern == "*") return true;
    if (pattern.find('*') == std::string_view::npos) return name == pattern;
    const auto star = pattern.find('*');
    if (star == 0) {
        return name.size() >= pattern.size() - 1 &&
               name.substr(name.size() - (pattern.size() - 1)) == pattern.substr(1);
    }
    return name.size() >= pattern.size() - 1 &&
           name.substr(0, star) == pattern.substr(0, star) &&
           name.substr(name.size() - (pattern.size() - star - 1)) ==
               pattern.substr(star + 1);
}

std::vector<std::filesystem::path> enumerateHtml(const std::filesystem::path& root) {
    std::vector<std::filesystem::path> matches;
    std::vector<std::filesystem::path> stack{root};
    std::error_code ec;
    while (!stack.empty()) {
        const auto dir = stack.back();
        stack.pop_back();
        for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end;
             it.increment(ec)) {
            std::error_code statusEc;
            const auto& entry = *it;
            if (entry.is_symlink(statusEc)) continue;
            if (entry.is_directory(statusEc)) {
                stack.push_back(entry.path());
            } else if (entry.is_regular_file(statusEc) &&
                       wildcardMatch(entry.path().filename().string(), "*.html")) {
                matches.push_back(entry.path());
            }
        }
    }
    std::sort(matches.begin(), matches.end());
    return matches;
}

std::optional<std::string> readAllText(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return std::nullopt;
    return std::string((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
}

std::string clean(const std::string& html) {
    std::string text = std::regex_replace(html, std::regex(R"(<[^>]+>)"), " ");
    text = htmlDecode(text);
    std::replace(text.begin(), text.end(), static_cast<char>(0xA0), ' ');
    text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
    return text;
}

std::optional<std::string> firstParagraph(const std::string& html) {
    std::smatch match;
    if (!std::regex_search(html, match, std::regex(R"(<p>(.*?)</p>)", std::regex::icase | std::regex::ECMAScript))) {
        return std::nullopt;
    }
    const auto text = trim(clean(match[1].str()));
    return text.empty() ? std::nullopt : std::optional<std::string>(text);
}

}

CkWikiDocProvider::CkWikiDocProvider(std::optional<std::filesystem::path> wikiRoot) {
    if (wikiRoot && std::filesystem::is_directory(*wikiRoot)) {
        root_ = std::move(wikiRoot);
        buildIndexes();
    }
}

void CkWikiDocProvider::buildIndexes() {
    if (!root_) return;
    for (const auto& path : enumerateHtml(*root_)) {
        const auto name = urlDecode(path.stem().string());
        const std::string separator = "_-_";
        const auto separatorPos = name.find(separator);
        if (separatorPos != std::string::npos && separatorPos > 0) {
            const auto function = name.substr(0, separatorPos);
            const auto script = name.substr(separatorPos + separator.size());
            byFunction_[ciKey(function + "|" + script)] = path;
        }
        const std::string scriptSuffix = "_Script";
        if (name.size() > scriptSuffix.size() &&
            lower(name.substr(name.size() - scriptSuffix.size())) == lower(scriptSuffix)) {
            byScript_[ciKey(name.substr(0, name.size() - scriptSuffix.size()))] = path;
        }
    }
}

const WikiFunctionDoc* CkWikiDocProvider::function(std::string_view scriptName,
                                                   std::string_view functionName) {
    if (!root_) return nullptr;
    const auto key = ciKey(std::string(functionName) + "|" + std::string(scriptName));
    const auto cached = functions_.find(key);
    if (cached != functions_.end()) {
        return cached->second ? &*cached->second : nullptr;
    }

    const auto page = byFunction_.find(key);
    if (page == byFunction_.end()) return nullptr;

    auto doc = readFunction(scriptName, functionName);
    const auto inserted = functions_.emplace(key, std::move(doc));
    const auto& stored = inserted.first->second;
    return stored ? &*stored : nullptr;
}

const WikiScriptDoc* CkWikiDocProvider::script(std::string_view scriptName) {
    if (!root_) return nullptr;
    const auto key = ciKey(scriptName);
    const auto cached = scripts_.find(key);
    if (cached != scripts_.end()) return &cached->second;

    const auto page = byScript_.find(key);
    if (page == byScript_.end()) return nullptr;

    const auto text = readAllText(page->second);
    if (!text) {
        recordFailure();
        return nullptr;
    }
    const auto summary = firstParagraph(*text);
    const auto [it, _] = scripts_.emplace(
        key, WikiScriptDoc{summary ? *summary : std::optional<std::string>{}});
    return &it->second;
}

WikiDocStats CkWikiDocProvider::stats() const {
    if (!root_) return WikiDocStats::empty();
    return WikiDocStats{static_cast<int>(byFunction_.size()), parsed_, failed_};
}

std::optional<WikiFunctionDoc> CkWikiDocProvider::readFunction(std::string_view scriptName,
                                                               std::string_view functionName) {
    const auto key = ciKey(std::string(functionName) + "|" + std::string(scriptName));
    const auto page = byFunction_.find(key);
    if (page == byFunction_.end()) return std::nullopt;

    const auto text = readAllText(page->second);
    if (!text) {
        recordFailure();
        return std::nullopt;
    }
    const auto& html = *text;

    WikiFunctionDoc doc;
    std::optional<std::string> syntax;
    std::optional<std::string> returnValue;

    const std::regex sectionPattern(
        R"re(<span[^>]*id="(Syntax|Parameters|Return_Value)"[^>]*>.*?</h2>(.*?)(?:<h2|<div id="catlinks))re",
        std::regex::icase | std::regex::ECMAScript);
    const std::regex liPattern(R"(<li>(.*?)</li>)", std::regex::icase | std::regex::ECMAScript);
    const std::regex defaultPattern(R"(Default:\s*([^<]+))", std::regex::icase);

    for (std::sregex_iterator it(html.begin(), html.end(), sectionPattern), end;
         it != end; ++it) {
        const auto& match = *it;
        const auto sectionId = lower(match[1].str());
        const auto body = match[2].str();
        if (sectionId == "syntax") {
            const auto cleaned = clean(body);
            const auto newline = cleaned.find('\n');
            const auto line = newline == std::string::npos ? cleaned : cleaned.substr(0, newline);
            syntax = trim(line);
        } else if (sectionId == "return_value") {
            returnValue = trim(clean(body));
        } else if (sectionId == "parameters") {
            for (std::sregex_iterator lit(body.begin(), body.end(), liPattern), lend;
                 lit != lend; ++lit) {
                const auto raw = (*lit)[1].str();
                const auto cleaned = trim(clean(raw));
                if (cleaned.empty()) continue;

                const auto colon = cleaned.find(':');
                const auto name = trim(colon != std::string::npos
                                           ? cleaned.substr(0, colon)
                                           : cleaned);
                if (name.empty() || name.find(' ') != std::string::npos) continue;

                const auto described = colon != std::string::npos
                                           ? std::optional<std::string>(trim(cleaned.substr(colon + 1)))
                                           : std::nullopt;
                std::optional<std::string> defaulted;
                std::smatch defaultMatch;
                if (std::regex_search(raw, defaultMatch, defaultPattern)) {
                    defaulted = trim(defaultMatch[1].str());
                }
                doc.parameters[ciKey(name)] = WikiParameterDoc{described, defaulted};
            }
        }
    }

    ++parsed_;
    doc.summary = firstParagraph(html);
    doc.syntaxLine = syntax;
    doc.returnValue = returnValue;
    return doc;
}

void CkWikiDocProvider::recordFailure() { ++failed_; }

}
