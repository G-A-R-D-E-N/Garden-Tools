#include <fo4/papyrus/decompiler.hpp>
#include <fo4/pex/pex.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>
#include <fo4/papyrus/compile_script.hpp>
#include <fo4/papyrus/parser.hpp>
#include <fo4/papyrus/script_index.hpp>
#include <fo4/papyrus/vanilla_script_sources.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../reads/RadiclePluginScriptLookup.hpp"
#include "../../quest/RadiclePluginQuestInternal.hpp"
#include "../../common/RadiclePluginSupport.hpp"

namespace fo4ide::plugin {
namespace {

namespace fs = std::filesystem;

constexpr std::size_t kSourceLimit = 4u * 1024u * 1024u;
constexpr std::string_view kDecompileFailed = "[decompile failed:";
constexpr std::string_view kNameRule =
    "script name must be a Papyrus identifier, optionally namespaced with ':' (for example Fragments:Quests:QF_X)";

std::unexpected<Error> failure(std::string type, std::string message) {
    return std::unexpected(Error{std::move(type), std::move(message)});
}

std::vector<std::string> splitScriptName(const std::string& canonical) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    for (;;) {
        const auto at = canonical.find(':', start);
        parts.push_back(canonical.substr(start, at == std::string::npos ? std::string::npos : at - start));
        if (at == std::string::npos) return parts;
        start = at + 1;
    }
}

fs::path namespacedFile(const fs::path& root, const std::string& canonical, std::string_view extension) {
    const auto parts = splitScriptName(canonical);
    fs::path out = root;
    for (std::size_t i = 0; i + 1 < parts.size(); ++i) out /= parts[i];
    out /= parts.back() + std::string(extension);
    return out;
}

bool sameName(std::string_view a, std::string_view b) {
    return support::asciiLower(a) == support::asciiLower(b);
}

bool insideDirectory(const fs::path& path, const fs::path& root) {
    std::error_code ec;
    const auto canonical = fs::weakly_canonical(path, ec);
    if (ec || canonical.empty()) return false;
    const auto base = fs::weakly_canonical(root, ec);
    if (ec || base.empty()) return false;
    const auto end = std::mismatch(base.begin(), base.end(), canonical.begin(), canonical.end()).first;
    return end == base.end();
}

std::string decompilePex(const std::vector<std::uint8_t>& bytes, std::string_view name) {
    const auto pex = fo4::pex::PexFile::fromBytes(bytes);
    if (pex.objects.size() != 1) throw std::runtime_error("PEX must contain exactly one object");
    if (!sameName(pex.objects.front().name, name)) {
        throw std::runtime_error("PEX object " + pex.objects.front().name + " is not " + std::string(name));
    }
    auto source = fo4::papyrus::Decompiler::toSource(pex);
    const auto at = source.find(kDecompileFailed);
    if (at != std::string::npos) {
        const auto end = source.find('\n', at);
        throw std::runtime_error("decompilation failed: " + source.substr(at, end == std::string::npos
                                                                             ? std::string::npos
                                                                             : end - at));
    }
    return source;
}

struct ScriptSource {
    std::string text;
    std::string origin;
    std::string archive;
    bool archiveActive{true};
};

void requireInsideImports(const fs::path& file, const fs::path& imports) {
    if (!insideDirectory(file, imports)) {
        throw std::runtime_error("import file resolves outside the imports directory: " + file.string());
    }
}

std::optional<ScriptSource> loadQuestScriptSource(const fs::path& dataDirectory,
                                                  const std::vector<std::string>& pluginNames,
                                                  const std::optional<fs::path>& imports,
                                                  const std::string& canonical, bool allowInactiveArchive,
                                                  std::vector<std::string>& notes) {
    std::error_code ec;
    if (imports) {
        const auto psc = namespacedFile(*imports, canonical, ".psc");
        if (fs::is_regular_file(psc, ec)) {
            requireInsideImports(psc, *imports);
            return ScriptSource{script_lookup::readBoundedFile(psc, kSourceLimit), "imports_psc", {}};
        }
        const auto pex = namespacedFile(*imports, canonical, ".pex");
        if (fs::is_regular_file(pex, ec)) {
            requireInsideImports(pex, *imports);
            const auto raw = script_lookup::readBoundedFile(pex, script_lookup::kPexLimit);
            return ScriptSource{decompilePex(script_lookup::toBytes(raw), canonical), "imports_pex", {}};
        }
    }
    if (dataDirectory.empty()) {
        return std::nullopt;
    }
    auto found = script_lookup::findVanillaPex(dataDirectory, pluginNames, canonical, allowInactiveArchive, notes);
    if (!found) {
        return std::nullopt;
    }
    return ScriptSource{decompilePex(found->bytes, canonical), "vanilla_pex", found->archive, found->archiveActive};
}

struct TextEdit {
    std::string find;
    std::string replace;
};

std::expected<std::vector<TextEdit>, Error> parseEdits(const nlohmann::json& json) {
    if (!json.is_array() || json.empty()) return failure("QuestScriptEditFailed", "edits must be a nonempty array");
    std::vector<TextEdit> edits;
    for (const auto& item : json) {
        if (!item.is_object() || item.size() != 2 || !item.contains("find") || !item.contains("replace") ||
            !item["find"].is_string() || !item["replace"].is_string()) {
            return failure("QuestScriptEditFailed", "each edit must be an object with exactly find and replace strings");
        }
        auto find = item["find"].get<std::string>();
        if (find.empty()) return failure("QuestScriptEditFailed", "an edit find text must not be empty");
        edits.push_back({std::move(find), item["replace"].get<std::string>()});
    }
    return edits;
}

std::expected<std::string, Error> applyEdits(std::string text, const std::vector<TextEdit>& edits) {
    for (std::size_t i = 0; i < edits.size(); ++i) {
        const auto& edit = edits[i];
        const auto label = "edit " + std::to_string(i) + ": ";
        std::size_t matches = 0;
        std::size_t position = std::string::npos;
        for (auto at = text.find(edit.find); at != std::string::npos; at = text.find(edit.find, at + 1)) {
            if (++matches == 1) position = at;
        }
        if (matches == 0) return failure("QuestScriptEditNotFound", label + "find text does not match");
        if (matches > 1) {
            return failure("QuestScriptEditAmbiguous",
                           label + "find text matches " + std::to_string(matches) + " times; it must match exactly once");
        }
        text.replace(position, edit.find.size(), edit.replace);
    }
    return text;
}

bool extendsQuest(fo4::papyrus::ScriptIndex& index, const fo4::papyrus::Script& script) {
    const auto chain = index.baseChain(&script);
    return std::any_of(chain.begin() + 1, chain.end(),
                       [](const fo4::papyrus::Script* base) { return sameName(base->name, "Quest"); }) ||
           (script.extends && sameName(*script.extends, "Quest"));
}

std::string diagnosticsText(const std::vector<fo4::papyrus::Diagnostic>& diagnostics, std::string_view head) {
    std::string message(head);
    for (const auto& diagnostic : diagnostics) {
        if (diagnostic.severity == fo4::papyrus::Severity::Error) message += "\n" + diagnostic.toString();
    }
    return message;
}

}  // namespace

#ifdef FO4IDE_TEST_HOOKS
std::optional<std::pair<std::string, std::vector<std::uint8_t>>> RadiclePluginBackend::testStagedQuestScript(
    std::string_view plugin) const {
    OpLock lock(*this, OpLock::Mode::Read);
    const auto* loaded = findPlugin(std::string(plugin));
    if (!loaded || !loaded->stagedQuestFragments) return std::nullopt;
    return std::make_pair(loaded->stagedQuestFragments->source, loaded->stagedQuestFragments->pex);
}
#endif

Result<nlohmann::json> RadiclePluginBackend::getQuestScript(const nlohmann::json& args) const {
    try {
        if (!args.is_array() || args.empty() || !args[0].is_string()) {
            return failure("QuestScriptFailed", "invalid script arguments");
        }
        const auto name = script_lookup::canonicalScriptName(args[0].get<std::string>());
        if (!name) return failure("QuestScriptFailed", std::string(kNameRule));
        if (dataDirectory_.empty() && (args.size() < 2 || args[1].is_null())) {
            return failure("QuestScriptFailed", "game Data directory is not configured");
        }
        std::optional<std::filesystem::path> imports;
        if (args.size() > 1 && args[1].is_string() && !args[1].get<std::string>().empty()) {
            const std::filesystem::path requested(args[1].get<std::string>());
            imports = allowedLocalizationDirectory(requested);
            if (!imports) imports = questinternal::allowedVanillaFragmentImports(requested, dataDirectory_);
            if (!imports) return failure("QuestScriptFailed", "import directory is outside trusted writable roots");
        }
        std::vector<std::string> notes;
        const auto source = loadQuestScriptSource(dataDirectory_, archivePluginNames(), imports, *name, true, notes);
        if (!source) {
            std::string message = "no source for " + *name + " in imports or a vanilla BA2 under Data";
            for (const auto& note : notes) message += "; " + note;
            return failure("QuestScriptNotFound", message);
        }
        const auto parsed = fo4::papyrus::Parser::parse(source->text, *name + ".psc");
        return nlohmann::json{{"script", *name}, {"origin", source->origin}, {"archive", source->archive},
                              {"archiveActive", source->archiveActive}, {"source", source->text},
                              {"extends", parsed.extends.value_or("")},
                              {"parses", !parsed.hasErrors()}, {"notes", notes}};
    } catch (const std::exception& error) {
        return failure("QuestScriptFailed", error.what());
    }
}

Result<nlohmann::json> RadiclePluginBackend::editQuestScript(const nlohmann::json& args) {
    using namespace fo4::papyrus;
    try {
        if (!args.is_array() || args.size() < 3 || !args[0].is_string() || !args[1].is_string() ||
            !args[2].is_string()) return failure("QuestScriptFailed", "invalid script arguments");
        const auto pluginName = args[0].get<std::string>();
        const auto requestedName = args[1].get<std::string>();
        const auto outputDirectory = args[2].get<std::string>();
        const auto name = script_lookup::canonicalScriptName(requestedName);
        if (!name) return failure("QuestScriptFailed", std::string(kNameRule));
        std::optional<std::string> replacement;
        if (args.size() > 3 && !args[3].is_null()) {
            if (!args[3].is_string()) return failure("QuestScriptFailed", "source must be a string");
            replacement = args[3].get<std::string>();
        }
        std::optional<std::vector<TextEdit>> edits;
        if (args.size() > 4 && !args[4].is_null()) {
            if (!args[4].is_string()) return failure("QuestScriptFailed", "edits_json must be a JSON string");
            const auto parsedJson = nlohmann::json::parse(args[4].get<std::string>(), nullptr, false);
            if (parsedJson.is_discarded()) return failure("QuestScriptFailed", "edits_json is not valid JSON");
            auto parsedEdits = parseEdits(parsedJson);
            if (!parsedEdits) return std::unexpected(parsedEdits.error());
            edits = std::move(*parsedEdits);
        }
        if (!replacement && !edits) return failure("QuestScriptEditFailed", "no edits given: pass source and/or edits_json");
        std::optional<std::string> importsText;
        if (args.size() > 5 && args[5].is_string() && !args[5].get<std::string>().empty()) {
            importsText = args[5].get<std::string>();
        }

        if (dataDirectory_.empty()) return failure("QuestScriptFailed", "game Data directory is not configured");
        if (insideDirectory(outputDirectory, dataDirectory_)) {
            return failure("QuestScriptOutputInsideData", "output directory must be outside the game Data folder");
        }
        const auto directory = allowedLocalizationDirectory(std::filesystem::path(outputDirectory));
        if (!directory) return failure("QuestScriptFailed", "output directory is outside trusted writable roots");
        std::optional<std::filesystem::path> imports;
        if (importsText) {
            const std::filesystem::path requested(*importsText);
            imports = allowedLocalizationDirectory(requested);
            if (!imports) imports = questinternal::allowedVanillaFragmentImports(requested, dataDirectory_);
            if (!imports) return failure("QuestScriptFailed", "import directory is outside trusted writable roots");
        }

        OpLock lock(*this, OpLock::Mode::Write, {pluginName});
        auto* loaded = findPlugin(pluginName);
        if (!loaded) return failure("QuestScriptFailed", "plugin is not loaded");
        const auto pluginNames = archivePluginNamesLocked();
        if (const auto error = writeGuard(*loaded)) return std::unexpected(*error);

        const auto sourcePath = namespacedFile(*directory, *name, ".psc");
        const auto pexPath = namespacedFile(*directory, *name, ".pex");
        if (!insideDirectory(sourcePath, *directory) || !insideDirectory(pexPath, *directory) ||
            sourcePath.parent_path() != pexPath.parent_path() || sourcePath.stem() != pexPath.stem()) {
            return failure("QuestScriptFailed", "unsafe output path");
        }
        const auto* pending = loaded->stagedQuestFragments ? &*loaded->stagedQuestFragments : nullptr;
        if (pending && (pending->sourcePath != sourcePath || pending->pexPath != pexPath)) {
            return failure("QuestScriptFailed", "another quest fragment script is already staged for this plugin");
        }
        std::error_code ec;
        const bool diskSource = fs::is_regular_file(sourcePath, ec);
        const bool diskPex = fs::is_regular_file(pexPath, ec);
        if (diskSource != diskPex) return failure("QuestScriptFailed", "source and PEX must both exist or both be absent");

        std::optional<std::string> originalSource;
        std::optional<std::string> originalPex;
        std::string text;
        std::string origin;
        if (pending) {
            text = pending->source;
            origin = "staged";
            originalSource = pending->originalSource;
            originalPex = pending->originalPex;
        } else if (diskSource) {
            originalSource = script_lookup::readBoundedFile(sourcePath, kSourceLimit);
            originalPex = script_lookup::readBoundedFile(pexPath, script_lookup::kPexLimit);
            text = *originalSource;
            origin = "output_psc";
        } else {
            std::vector<std::string> notes;
            auto source = loadQuestScriptSource(dataDirectory_, pluginNames, imports, *name, false, notes);
            if (!source) {
                std::string message = "no source for " + *name + " in imports or a vanilla BA2 under Data";
                for (const auto& note : notes) message += "; " + note;
                return failure("QuestScriptNotFound", message);
            }
            text = std::move(source->text);
            origin = std::move(source->origin);
        }

        if (replacement) text = *replacement;
        if (edits) {
            auto applied = applyEdits(std::move(text), *edits);
            if (!applied) return std::unexpected(applied.error());
            text = std::move(*applied);
        }

        auto parsed = Parser::parse(text, *name + ".psc");
        if (parsed.hasErrors()) {
            return failure("QuestScriptCompileFailed", diagnosticsText(parsed.diagnostics, "Papyrus parse failed"));
        }
        if (!sameName(parsed.name, *name)) {
            return failure("QuestScriptNameMismatch", "source declares ScriptName " + parsed.name + ", not " + *name);
        }
        ScriptIndex index;
        if (imports) index.addSnapshot(*imports, readPscDirectory(*imports));
        addVanillaImports(index, dataDirectory_, kVanillaImportFolders);
        if (!extendsQuest(index, parsed)) {
            return failure("QuestScriptNotQuest", *name + " must extend Quest to be edited by edit_quest_script");
        }
        PapyrusCompileOptions options;
        options.emitDebugInfo = false;
        options.emitDebugOnlyCode = false;
        options.emitBetaOnlyCode = false;
        auto compiled = compileScript(index, &parsed, sourcePath.string(), options);
        if (!compiled.success() || !compiled.sourcesComplete) {
            return failure("QuestScriptCompileFailed",
                           diagnosticsText(compiled.diagnostics, compiled.sourcesComplete
                                                                     ? "Papyrus compilation failed"
                                                                     : "Papyrus compilation failed: imports incomplete"));
        }
        auto pexBytes = compiled.pex->toBytes();

        const auto questKey = pending ? pending->questKey : fo4::FormKey{};
        StagedQuestFragments staged{questKey, sourcePath, pexPath, text, std::move(pexBytes),
                                    originalSource, originalPex};
        auto mutated = loaded->plugin;
        if (!stageQuestFragmentMutationLocked(*loaded, std::move(mutated), std::move(staged))) {
            return failure("QuestScriptFailed", "script output is already staged by another plugin");
        }
        return nlohmann::json{{"script", *name}, {"origin", origin}, {"source", sourcePath.string()},
                              {"pex", pexPath.string()}};
    } catch (const std::exception& error) {
        return failure("QuestScriptFailed", error.what());
    }
}

}
