#include <fo4/papyrus/parser.hpp>
#include <fo4/core/hash.hpp>
#include <fo4/io/file_io.hpp>
#include <fo4/io/path_text.hpp>
#include <algorithm>
#include <cctype>
#include <set>
#include <stack>
#include <stdexcept>
#include <system_error>
#include <fo4/papyrus/papyrus_log.hpp>
#include <iomanip>
#include <optional>
#include <sstream>

namespace fo4::papyrus {

namespace {

std::string lower(std::string_view text) {
    std::string out(text);
    for (auto& ch : out) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return out;
}

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto x = static_cast<unsigned char>(a[i]);
        const auto y = static_cast<unsigned char>(b[i]);
        if (std::tolower(x) != std::tolower(y)) return false;
    }
    return true;
}

bool hasSuffix(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() &&
           text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::string qualifiedNameOf(const std::filesystem::path& path,
                            const std::string& fallbackKey,
                            const std::vector<std::filesystem::path>& roots, bool lexical) {
    std::error_code error;
    for (const auto& root : roots) {
        auto relative = lexical ? path.lexically_relative(root) : std::filesystem::relative(path, root, error);
        if (error) {
            error.clear();
            continue;
        }
        const auto text = fo4::io::generic_utf8(relative);
        if (text.starts_with("..")) continue;
        if (!hasSuffix(lower(text), ".psc")) continue;
        auto qualified = text.substr(0, text.size() - 4);
        std::replace(qualified.begin(), qualified.end(), '/', ':');
        return qualified;
    }
    return fallbackKey;
}

}

void ScriptIndex::addSnapshot(const std::filesystem::path& root, const std::vector<SnapshotSource>& sources) {
    if (!roots_.empty() && !snapshotOnly_) throw std::runtime_error("cannot mix snapshot and filesystem roots");
    std::error_code error;
    const auto full = std::filesystem::absolute(root, error).lexically_normal();
    if (error || full.empty()) throw std::runtime_error("invalid snapshot root");
    std::unordered_map<std::string, std::unique_ptr<Script>> captured;
    std::optional<std::string> capturedFlags;
    std::unordered_map<std::string, std::filesystem::path> qualified, bareNames;
    for (const auto& source : sources) {
        const auto& rel = source.relativePath;
        if (rel.empty() || rel.is_absolute() || rel.has_root_name() || rel.has_root_directory()) throw std::runtime_error("invalid snapshot path");
        for (const auto& part : rel) if (part == "." || part == "..") throw std::runtime_error("invalid snapshot path");
        auto text = fo4::io::generic_utf8(rel);
#ifdef _WIN32
        const bool isFlags = lower(text) == "institute_papyrus_flags.flg";
#else
        const bool isFlags = text == "Institute_Papyrus_Flags.flg";
#endif
        if (isFlags) {
            if (capturedFlags) throw std::runtime_error("duplicate snapshot flag file");
            capturedFlags = source.text;
            continue;
        }
        if (!hasSuffix(lower(text), ".psc")) throw std::runtime_error("invalid snapshot extension");
        text.resize(text.size() - 4);
        std::replace(text.begin(), text.end(), '/', ':');
        const auto path = (full / rel).lexically_normal();
        const auto key = lower(text);
        const auto bare = text.substr(text.find_last_of(':') + 1);
        if (qualified.contains(key)) throw std::runtime_error("duplicate snapshot script");
        qualified.emplace(key, path);
        bareNames.try_emplace(lower(bare), path);
        captured.emplace(fo4::io::utf8(path), std::make_unique<Script>(Parser::parse(source.text, fo4::io::utf8(path))));
    }
    for (auto& [key, path] : qualified) byQualifiedName_.try_emplace(key, std::move(path));
    for (auto& [key, path] : bareNames) byBaseName_.try_emplace(key, std::move(path));
    for (auto& [key, script] : captured) snapshots_.try_emplace(key, std::move(script));
    roots_.push_back(full);
    if (!snapshotFlags_ && capturedFlags) snapshotFlags_ = std::move(capturedFlags);
    snapshotOnly_ = true;
}

void ScriptIndex::addRoot(const std::filesystem::path& root, std::size_t maxEntries) {
    if (snapshotOnly_) throw std::runtime_error("cannot mix snapshot and filesystem roots");
    std::error_code error;
    const auto full = std::filesystem::absolute(root, error);
    if (error || !std::filesystem::is_directory(full, error) || error) return;

    for (const auto& existing : roots_) {
        if (iequals(fo4::io::utf8(existing), fo4::io::utf8(full))) return;
    }
    std::unordered_map<std::string, std::filesystem::path> qualified;
    std::unordered_map<std::string, std::filesystem::path> bareNames;
    std::size_t entries = 0;

    std::stack<std::filesystem::path> pending;
    pending.push(full);
    while (!pending.empty()) {
        const auto dir = pending.top();
        pending.pop();

        std::vector<std::filesystem::path> subdirs;
        std::error_code walkError;
        for (auto it = std::filesystem::directory_iterator(dir, walkError);
             !walkError && it != std::filesystem::directory_iterator(); it.increment(walkError)) {
            if (maxEntries && ++entries > maxEntries) throw std::runtime_error("Papyrus import tree exceeds its entry limit");
            const auto& entry = *it;
            std::error_code entryError;
            const auto status = entry.symlink_status(entryError);
            if (entryError) {
                if (maxEntries) throw std::runtime_error("cannot inspect Papyrus import entry");
                continue;
            }

            if (std::filesystem::is_regular_file(status)) {
                const auto filename = fo4::io::utf8(entry.path().filename());
                if (hasSuffix(lower(filename), ".psc")) {
                    std::error_code relError;
                    auto relative = std::filesystem::relative(entry.path(), full, relError);
                    if (relError) continue;
                    auto text = fo4::io::generic_utf8(relative);

                    if (text.starts_with("..")) continue;
                    if (!hasSuffix(lower(text), ".psc")) continue;
                    text.resize(text.size() - 4);
                    std::replace(text.begin(), text.end(), '/', ':');
                    if (!qualified.contains(lower(text))) {
                        qualified[lower(text)] = entry.path();
                    }
                    const auto bare = text.substr(text.find_last_of(':') + 1);
                    if (!bareNames.contains(lower(bare))) bareNames[lower(bare)] = entry.path();
                }
            } else if (std::filesystem::is_directory(status)) {

                if (std::filesystem::is_symlink(status)) continue;
                subdirs.push_back(entry.path());
            }
        }
        if (walkError && maxEntries) throw std::runtime_error("cannot scan Papyrus import directory");
        for (auto it = subdirs.rbegin(); it != subdirs.rend(); ++it) pending.push(*it);
    }
    for (auto& [key, path] : qualified) byQualifiedName_.try_emplace(key, std::move(path));
    for (auto& [key, path] : bareNames) byBaseName_.try_emplace(key, std::move(path));
    roots_.push_back(full);
}

std::vector<std::string> ScriptIndex::scriptNames() const {
    std::vector<std::string> names;
    names.reserve(byQualifiedName_.size());
    for (const auto& [key, path] : byQualifiedName_) {
        names.push_back(qualifiedNameOf(path, key, roots_, snapshotOnly_));
    }

    std::sort(names.begin(), names.end(),
              [](const std::string& a, const std::string& b) { return lower(a) < lower(b); });
    return names;
}

std::optional<std::filesystem::path> ScriptIndex::findFile(std::string_view scriptName) const {
    if (scriptName.empty()) return std::nullopt;
    const auto it = byQualifiedName_.find(lower(scriptName));
    if (it != byQualifiedName_.end()) return it->second;
    const auto text = std::string(scriptName);
    const auto bare = text.substr(text.find_last_of(':') + 1);
    const auto fallback = byBaseName_.find(lower(bare));
    if (fallback != byBaseName_.end()) return fallback->second;
    return std::nullopt;
}

void ScriptIndex::addExternal(const Script* script) {
    if (script && !script->name.empty()) external_[lower(script->name)] = script;
}

const Script* ScriptIndex::resolve(std::string_view scriptName) {
    if (const auto own = external_.find(lower(scriptName)); own != external_.end()) return own->second;
    const auto file = findFile(scriptName);
    return file ? parseCached(*file) : nullptr;
}

void ScriptIndex::setReadLimits(std::size_t maxFileBytes, std::size_t maxTotalBytes) {
    if (!parsed_.empty()) throw std::logic_error("Papyrus read limits must be set before parsing");
    maxFileBytes_ = maxFileBytes;
    maxTotalBytes_ = maxTotalBytes;
}

const Script* ScriptIndex::parseCached(const std::filesystem::path& path) {
    const auto snapshot = snapshots_.find(fo4::io::utf8(path));
    if (snapshot != snapshots_.end()) return snapshot->second.get();
    if (snapshotOnly_) return nullptr;
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error) return nullptr;
    const auto mtime = std::filesystem::last_write_time(path, error);
    if (error) return nullptr;

    const auto key = fo4::io::utf8(std::filesystem::absolute(path, error));
    if (error) return nullptr;

    const auto cached = parsed_.find(key);
    const bool sameStamp = cached != parsed_.end() && cached->second.size == size && cached->second.mtime == mtime;

    // Constraint: a bound of zero means an empty file, not an unbounded read.
    std::optional<std::size_t> bound;
    if (sameStamp)
      bound = static_cast<std::size_t>(size);
    else if (maxFileBytes_)
      bound = maxFileBytes_;
    if (!sameStamp && maxTotalBytes_) {
      std::size_t used = 0;
      for (const auto& [cachedKey, entry] : parsed_) {
        if (cachedKey == key)
          continue;
        if (entry.size > maxTotalBytes_ - used)
          return nullptr;
        used += static_cast<std::size_t>(entry.size);
      }
      const auto remaining = maxTotalBytes_ - used;
      if (remaining == 0)
        return nullptr;
      bound = bound ? std::min(*bound, remaining) : remaining;
    }
    if (bound && size > *bound)
      return nullptr;
    std::string text;
    try {
      text = bound ? fo4::io::read_file_text(path, *bound) : fo4::io::read_file_text(path);
    } catch (const std::exception&) {
      return nullptr;
    }
    const auto contentHash = fo4::fnv1a64(text);
    if (sameStamp && cached->second.contentHash == contentHash)
      return cached->second.script.get();
    auto parsed = std::make_unique<Script>(Parser::parse(text, fo4::io::utf8(path)));

    auto& entry = parsed_[key];
    if (entry.script) retired_.push_back(std::move(entry.script));
    entry.size = text.size();
    entry.mtime = mtime;
    entry.contentHash = contentHash;
    entry.script = std::move(parsed);
    return entry.script.get();
}

void ScriptIndex::invalidate(const std::filesystem::path& path) {
    std::error_code error;
    const auto key = fo4::io::utf8(std::filesystem::absolute(path, error));
    if (!error) {
        const auto it = parsed_.find(key);
        if (it != parsed_.end()) {
            if (it->second.script) retired_.push_back(std::move(it->second.script));
            parsed_.erase(it);
        }
    }
}

std::vector<const Script*> ScriptIndex::baseChain(const Script* script) {
    std::vector<const Script*> chain;
    if (!script) return chain;
    chain.push_back(script);
    std::set<std::string, std::less<>> seen;
    seen.insert(lower(script->name));

    const Script* current = script;
    while (current->extends) {
        const auto extendsKey = lower(*current->extends);
        if (!seen.insert(extendsKey).second) break;
        const Script* parent = resolve(*current->extends);
        if (!parent) break;
        chain.push_back(parent);
        current = parent;
    }
    return chain;
}

const Declaration* ScriptIndex::findMember(const Script* script, std::string_view memberName,
                                           const Script*& owner) {
    owner = nullptr;
    if (!script || memberName.empty()) return nullptr;
    for (const auto* level : baseChain(script)) {
        if (const auto* hit = findMemberOn(level, memberName)) {
            owner = level;
            return hit;
        }
    }
    return nullptr;
}

const Declaration* ScriptIndex::findMemberOn(const Script* script, std::string_view memberName) {
    if (!script || memberName.empty()) return nullptr;
    const auto match = [&](const auto& decl) {
        return iequals(decl.name, memberName);
    };

    if (const auto it = std::find_if(script->properties.begin(), script->properties.end(), match);
        it != script->properties.end()) {
        return &*it;
    }
    if (const auto it = std::find_if(script->variables.begin(), script->variables.end(), match);
        it != script->variables.end()) {
        return &*it;
    }
    if (const auto it = std::find_if(script->functions.begin(), script->functions.end(), match);
        it != script->functions.end()) {
        return &*it;
    }
    if (const auto it = std::find_if(script->events.begin(), script->events.end(), match);
        it != script->events.end()) {
        return &*it;
    }
    if (const auto it = std::find_if(script->structs.begin(), script->structs.end(), match);
        it != script->structs.end()) {
        return &*it;
    }
    if (const auto it = std::find_if(script->customEvents.begin(), script->customEvents.end(), match);
        it != script->customEvents.end()) {
        return &*it;
    }

    for (const auto& state : script->states) {
        if (const auto it = std::find_if(state.functions.begin(), state.functions.end(), match);
            it != state.functions.end()) {
            return &*it;
        }
        if (const auto it = std::find_if(state.events.begin(), state.events.end(), match);
            it != state.events.end()) {
            return &*it;
        }
    }
    return nullptr;
}

const Declaration* ScriptIndex::findCallableOn(const Script* script, std::string_view memberName) {
    if (!script || memberName.empty()) return nullptr;
    const auto match = [&](const auto& decl) {
        return iequals(decl.name, memberName);
    };

    if (const auto it = std::find_if(script->functions.begin(), script->functions.end(), match);
        it != script->functions.end()) {
        return &*it;
    }
    if (const auto it = std::find_if(script->events.begin(), script->events.end(), match);
        it != script->events.end()) {
        return &*it;
    }
    for (const auto& state : script->states) {
        if (const auto it = std::find_if(state.functions.begin(), state.functions.end(), match);
            it != state.functions.end()) {
            return &*it;
        }
        if (const auto it = std::find_if(state.events.begin(), state.events.end(), match);
            it != state.events.end()) {
            return &*it;
        }
    }
    return nullptr;
}

}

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
