#include <fo4/papyrus/quest_fragment_source.hpp>
#include <fo4/papyrus/parser.hpp>

#include <algorithm>
#include <cctype>
#include <iomanip>
#include <optional>
#include <sstream>

namespace fo4::papyrus {
namespace {
constexpr std::string_view marker = "; GardenTools managed quest fragments\n";
constexpr std::string_view infoMarker = "; GardenTools managed topic info fragments\n";
constexpr std::string_view sceneMarker = "; GardenTools managed scene fragments\n";
constexpr std::string_view packageMarker = "; GardenTools managed package fragments\n";
constexpr std::string_view terminalMarker = "; GardenTools managed terminal fragments\n";
constexpr std::string_view perkMarker = "; GardenTools managed perk fragments\n";

struct FragmentShape {
    std::string_view marker;
    std::string_view extends;
    std::string_view parameters;
    std::size_t parameterCount{0};
};

constexpr FragmentShape questShape{marker, "Quest", "", 0};
constexpr FragmentShape infoShape{infoMarker, "TopicInfo", "ObjectReference akSpeakerRef", 1};
constexpr FragmentShape sceneShape{sceneMarker, "Scene", "", 0};
constexpr FragmentShape packageShape{packageMarker, "Package", "Actor akActor", 1};
constexpr FragmentShape terminalShape{terminalMarker, "Terminal", "ObjectReference akTerminalRef", 1};
constexpr FragmentShape perkShape{perkMarker, "Perk", "ObjectReference akTargetRef, Actor akActor", 2};

const FragmentShape& shapeOf(RecordFragmentKind kind) {
    switch (kind) {
        case RecordFragmentKind::TopicInfo: return infoShape;
        case RecordFragmentKind::Scene: return sceneShape;
        case RecordFragmentKind::Package: return packageShape;
        case RecordFragmentKind::Terminal: return terminalShape;
        case RecordFragmentKind::Perk: return perkShape;
    }
    return infoShape;
}

bool validScriptName(std::string_view name) {
    bool first = true;
    for (const unsigned char ch : name) {
        if (ch == ':') {
            if (first) return false;
            first = true;
        } else {
            if (!(std::isalpha(ch) || ch == '_' || (!first && std::isdigit(ch))) || ch > 127) return false;
            first = false;
        }
    }
    return !first;
}

bool sameName(std::string_view left, std::string_view right) {
    return left.size() == right.size() &&
           std::equal(left.begin(), left.end(), right.begin(), [](unsigned char a, unsigned char b) {
               return std::tolower(a) == std::tolower(b);
           });
}

std::string fragmentFunctionName(std::uint16_t stage, std::uint32_t index) {
    std::ostringstream name;
    name << "Fragment_Stage_" << std::setfill('0') << std::setw(4) << stage
         << "_Item_" << std::setw(2) << index;
    return name.str();
}

std::string boolText(bool value) {
    return value ? "true" : "false";
}

bool hasFlags(const QuestFragmentAction& action) {
    return action.visible || action.force || action.completed;
}

std::expected<std::string, std::string> normalizedCode(std::string_view text) {
    if (text.size() > kMaxQuestFragmentCode) return std::unexpected("fragment code is too long");
    std::string code;
    code.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char ch = text[i];
        if (ch == '\0') return std::unexpected("fragment code contains a NUL character");
        if (ch == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') continue;
            code.push_back('\n');
            continue;
        }
        code.push_back(ch);
    }
    while (!code.empty() && (code.back() == '\n' || code.back() == ' ' || code.back() == '\t')) code.pop_back();
    if (code.find_first_not_of(" \t\n") == std::string::npos) return std::unexpected("fragment code is empty");
    return code;
}

std::string indented(std::string_view code) {
    std::string out;
    std::size_t start = 0;
    while (start <= code.size()) {
        const auto end = code.find('\n', start);
        const auto line = code.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
        if (!line.empty()) out += "    ";
        out += line;
        out += '\n';
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return out;
}

std::optional<std::string> codeProblem(std::string_view body) {
    const auto parsed = Parser::parse("Scriptname GardenToolsFragmentCheck Extends Quest Hidden Const\n"
                                      "Function GardenToolsFragmentBody()\n" + std::string(body) + "EndFunction\n");
    if (parsed.hasErrors()) {
        for (const auto& diagnostic : parsed.diagnostics) {
            if (diagnostic.severity == Severity::Error) return "fragment code does not parse: " + diagnostic.message;
        }
        return "fragment code does not parse";
    }
    if (parsed.functions.size() != 1 || !parsed.events.empty() || !parsed.states.empty() ||
        !parsed.properties.empty() || !parsed.variables.empty() || !parsed.structs.empty() ||
        !parsed.imports.empty() || !parsed.groups.empty() || !parsed.customEvents.empty()) {
        return "fragment code must hold statements only";
    }
    return std::nullopt;
}

std::expected<std::string, std::string> actionCall(const QuestFragmentAction& action) {
    const auto number = std::to_string(action.value);
    if (action.kind != QuestFragmentActionKind::Code && (!action.code.empty() || action.kmyQuest)) {
        return std::unexpected("code and kmyQuest apply only to code actions");
    }
    switch (action.kind) {
        case QuestFragmentActionKind::Display:
            if (action.completed) return std::unexpected("completed applies only to complete actions");
            if (!action.visible && !action.force) return "SetObjectiveDisplayed(" + number + ")";
            return "SetObjectiveDisplayed(" + number + ", " + boolText(action.visible.value_or(true)) + ", " +
                   boolText(action.force.value_or(false)) + ")";
        case QuestFragmentActionKind::Complete:
            if (action.visible || action.force) return std::unexpected("visible and force apply only to display actions");
            if (!action.completed) return "SetObjectiveCompleted(" + number + ")";
            return "SetObjectiveCompleted(" + number + ", " + boolText(*action.completed) + ")";
        case QuestFragmentActionKind::SetStage:
            if (action.visible || action.force || action.completed) return std::unexpected("SetStage takes no flags");
            return "SetStage(" + number + ")";
        case QuestFragmentActionKind::Code: {
            if (hasFlags(action)) return std::unexpected("code actions take no flags");
            auto code = normalizedCode(action.code);
            if (!code) return std::unexpected(code.error());
            return indented(*code);
        }
    }
    return std::unexpected("unknown fragment action");
}

std::expected<const FunctionDecl*, std::string> findFragmentFunction(const FragmentShape& shape, const Script& parsed,
                                                                    std::string_view scriptName, std::string_view name) {
    if (parsed.hasErrors() || !sameName(parsed.name, scriptName) ||
        !parsed.extends || !sameName(*parsed.extends, shape.extends)) {
        return std::unexpected("fragment source is malformed or names a different script");
    }
    const FunctionDecl* existing = nullptr;
    for (const auto& candidate : parsed.functions) {
        if (!sameName(candidate.name, name)) continue;
        if (existing || candidate.isNative || candidate.isGlobal || candidate.returnType ||
            candidate.parameters.size() != shape.parameterCount) {
            return std::unexpected("fragment function is ambiguous");
        }
        existing = &candidate;
    }
    return existing;
}

std::expected<std::string, std::string> placeFragmentFunction(const FragmentShape& shape, std::string_view source,
                                                              std::string_view scriptName, std::string_view name,
                                                              const std::string& body) {
    if (const auto problem = codeProblem(body)) return std::unexpected(*problem);
    std::ostringstream function;
    function << "Function " << name << "(" << shape.parameters << ")\n" << body << "EndFunction\n";
    if (source.empty()) {
        return std::string(shape.marker) + "Scriptname " + std::string(scriptName) + " Extends " +
               std::string(shape.extends) + " Hidden Const\n\n" + function.str();
    }
    if (!source.starts_with(shape.marker)) return std::unexpected("fragment source is not managed");
    const auto parsed = Parser::parse(source);
    const auto existing = findFragmentFunction(shape, parsed, scriptName, name);
    if (!existing) return std::unexpected(existing.error());
    std::string result(source);
    if (!*existing) return result + "\n" + function.str();
    const auto begin = static_cast<std::size_t>((*existing)->span.start);
    const auto length = static_cast<std::size_t>((*existing)->span.length);
    if (begin > result.size() || length > result.size() - begin) {
        return std::unexpected("fragment function has an invalid source span");
    }
    result.replace(begin, length, function.str());
    return result;
}

std::optional<std::string> scriptNameProblem(const FragmentShape& shape, std::string_view scriptName) {
    if (!validScriptName(scriptName)) return "invalid fragment input";
    const auto header = Parser::parse("Scriptname " + std::string(scriptName) + " Extends " +
                                      std::string(shape.extends) + " Hidden Const\n");
    if (header.hasErrors() || !sameName(header.name, scriptName)) return "invalid script name";
    return std::nullopt;
}

}

bool isManagedQuestFragmentSource(std::string_view source) {
    return source.starts_with(marker);
}

std::expected<std::string, std::string> updateQuestFragmentSource(
    std::string_view source, std::string_view scriptName, std::uint16_t stage, std::uint32_t index,
    const std::vector<QuestFragmentAction>& actions) {
    if (actions.empty()) return std::unexpected("invalid fragment input");
    if (const auto problem = scriptNameProblem(questShape, scriptName)) return std::unexpected(*problem);
    const auto name = fragmentFunctionName(stage, index);
    std::optional<std::string> kmyQuest;
    for (const auto& action : actions) {
        if (action.kind != QuestFragmentActionKind::Code || !action.kmyQuest) continue;
        if (!validScriptName(*action.kmyQuest)) return std::unexpected("invalid kmyQuest type");
        if (kmyQuest && !sameName(*kmyQuest, *action.kmyQuest)) {
            return std::unexpected("a fragment can name only one kmyQuest type");
        }
        kmyQuest = *action.kmyQuest;
    }
    std::ostringstream body;
    if (kmyQuest) {
        body << "    Quest __temp = self as Quest\n";
        body << "    " << *kmyQuest << " kmyQuest = __temp as " << *kmyQuest << "\n";
    }
    for (const auto& action : actions) {
        auto call = actionCall(action);
        if (!call) return std::unexpected(call.error());
        if (action.kind == QuestFragmentActionKind::Code) {
            body << *call;
        } else {
            body << "    " << *call << "\n";
        }
    }
    return placeFragmentFunction(questShape, source, scriptName, name, body.str());
}

bool isManagedTopicInfoFragmentSource(std::string_view source) {
    return isManagedRecordFragmentSource(RecordFragmentKind::TopicInfo, source);
}

bool isManagedRecordFragmentSource(RecordFragmentKind kind, std::string_view source) {
    return source.starts_with(shapeOf(kind).marker);
}

std::string sceneFragmentFunction(std::optional<std::uint32_t> phase, bool end) {
    const std::string_view when = end ? "End" : "Begin";
    if (!phase) return "Fragment_" + std::string(when);
    std::ostringstream name;
    name << "Fragment_Phase_" << std::setfill('0') << std::setw(2) << (static_cast<std::uint64_t>(*phase) + 1) << "_"
         << when;
    return name.str();
}

std::string packageFragmentFunction(std::uint32_t event) {
    if (event == 1) return "Fragment_End";
    if (event == 2) return "Fragment_Change";
    return "Fragment_Begin";
}

std::string terminalFragmentFunction(std::uint32_t item) {
    std::ostringstream name;
    name << "Fragment_Terminal_" << std::setfill('0') << std::setw(2) << item;
    return name.str();
}

std::string perkFragmentFunction(std::uint32_t entry) {
    std::ostringstream name;
    name << "Fragment_Entry_" << std::setfill('0') << std::setw(2) << entry;
    return name.str();
}

std::expected<std::string, std::string> updateRecordFragmentSource(
    RecordFragmentKind kind, std::string_view source, std::string_view scriptName, std::string_view function,
    std::string_view code, const std::optional<std::string>& kmyQuest) {
    const auto& shape = shapeOf(kind);
    if (const auto problem = scriptNameProblem(shape, scriptName)) return std::unexpected(*problem);
    if (function.empty() || function.find(':') != std::string_view::npos || !validScriptName(function)) {
        return std::unexpected("invalid fragment function name");
    }
    if (kmyQuest && !validScriptName(*kmyQuest)) return std::unexpected("invalid kmyQuest type");
    if (kmyQuest && (kind == RecordFragmentKind::Terminal || kind == RecordFragmentKind::Perk)) {
        return std::unexpected("terminal and perk fragments have no owning quest, so kmyQuest is not allowed");
    }
    auto normalized = normalizedCode(code);
    if (!normalized) return std::unexpected(normalized.error());
    std::string body;
    if (kind == RecordFragmentKind::TopicInfo) body += "    Actor akSpeaker = akSpeakerRef as Actor\n";
    if (kmyQuest) body += "    " + *kmyQuest + " kmyQuest = GetOwningQuest() as " + *kmyQuest + "\n";
    body += indented(*normalized);
    return placeFragmentFunction(shape, source, scriptName, function, body);
}

std::string topicInfoFragmentFunction(bool end) {
    return end ? "Fragment_End" : "Fragment_Begin";
}

std::expected<std::string, std::string> updateTopicInfoFragmentSource(
    std::string_view source, std::string_view scriptName, bool end, std::string_view code,
    const std::optional<std::string>& kmyQuest) {
    return updateRecordFragmentSource(RecordFragmentKind::TopicInfo, source, scriptName,
                                      topicInfoFragmentFunction(end), code, kmyQuest);
}

std::expected<std::string, std::string> removeQuestFragmentSource(
    std::string_view source, std::string_view scriptName, std::uint16_t stage, std::uint32_t index) {
    if (!validScriptName(scriptName)) return std::unexpected("invalid fragment input");
    if (!isManagedQuestFragmentSource(source)) return std::unexpected("fragment source is not managed");
    const auto parsed = Parser::parse(source);
    const auto name = fragmentFunctionName(stage, index);
    const auto existing = findFragmentFunction(questShape, parsed, scriptName, name);
    if (!existing) return std::unexpected(existing.error());
    if (!*existing) return std::unexpected("fragment function is missing");
    const auto begin = static_cast<std::size_t>((*existing)->span.start);
    const auto length = static_cast<std::size_t>((*existing)->span.length);
    if (begin > source.size() || length > source.size() - begin) {
        return std::unexpected("fragment function has an invalid source span");
    }
    std::string result(source);
    result.erase(begin, length);
    if (begin < result.size() && result[begin] == '\n') result.erase(begin, 1);
    return result;
}

}
