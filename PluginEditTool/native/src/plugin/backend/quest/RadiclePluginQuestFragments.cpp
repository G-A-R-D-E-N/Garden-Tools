#include <fo4ide/plugin/RadiclePluginBackend.hpp>
#include <fo4/papyrus/compile_script.hpp>
#include <fo4/papyrus/parser.hpp>
#include <fo4/papyrus/quest_fragment_source.hpp>

#include <fo4/forms/quest.hpp>
#include <fo4/forms/scene_read.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/plugin/vmad_writer.hpp>
#include <fo4/schema/vmad.hpp>
#include <fo4ide/core/ProtectedWriteName.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <sstream>
#include <string>

#include "../../quest/RadiclePluginQuestInternal.hpp"
#include "../../common/RadiclePluginSupport.hpp"

namespace fo4ide::plugin {
namespace questinternal {

std::optional<std::filesystem::path> allowedVanillaFragmentImports(
    const std::filesystem::path& candidate, const std::filesystem::path& dataDirectory) {
    if (candidate.empty() || dataDirectory.empty()) return std::nullopt;
    std::error_code ec;
    const auto data = std::filesystem::weakly_canonical(dataDirectory, ec);
    if (ec || data.empty() || !std::filesystem::is_directory(data, ec) || ec) return std::nullopt;
    for (const auto* leaf : {"Base", "User"}) {
        const auto root = std::filesystem::weakly_canonical(data / "Scripts" / "Source" / leaf, ec);
        if (ec || root.empty() || !std::filesystem::is_directory(root, ec) || ec) {
            ec.clear();
            continue;
        }
        const auto expected = (data / "Scripts" / "Source" / leaf).lexically_normal();
        if (root != expected) continue;
        if (std::filesystem::equivalent(candidate, root, ec) && !ec) return root;
        ec.clear();
    }
    return std::nullopt;
}

}
namespace {

std::string readFile(const std::filesystem::path& path, std::size_t limit) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot read " + path.string());
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || size > limit) throw std::runtime_error("fragment file exceeds its read limit");
    std::string contents(static_cast<std::size_t>(size), '\0');
    if (size && !in.read(contents.data(), static_cast<std::streamsize>(size))) {
        throw std::runtime_error("cannot read " + path.string());
    }
    if (in.peek() != std::char_traits<char>::eof()) throw std::runtime_error("fragment file changed while reading");
    return contents;
}

bool regularOrMissing(const std::filesystem::path& path) {
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path, ec);
    return (!ec && (status.type() == std::filesystem::file_type::not_found ||
                    status.type() == std::filesystem::file_type::regular)) ||
           ec == std::errc::no_such_file_or_directory;
}

std::string functionName(std::uint16_t stage, std::uint32_t index) {
    std::ostringstream out;
    out << "Fragment_Stage_" << std::setfill('0') << std::setw(4) << stage
        << "_Item_" << std::setw(2) << index;
    return out.str();
}

bool sourceHasFunction(const fo4::papyrus::Script& script, std::string_view name) {
    const auto wanted = support::asciiLower(name);
    return std::count_if(script.functions.begin(), script.functions.end(), [&](const auto& fn) {
        return support::asciiLower(fn.name) == wanted;
    }) == 1;
}

struct RecordFragmentNoun {
    fo4::Signature signature;
    std::string_view record;
    std::string_view owner;
    std::string_view errorPrefix;
};

RecordFragmentNoun recordFragmentNoun(fo4::papyrus::RecordFragmentKind kind) {
    using fo4::papyrus::RecordFragmentKind;
    if (kind == RecordFragmentKind::Scene) return {fo4::sig_scen, "scene", "scene", "Scene"};
    if (kind == RecordFragmentKind::Package) return {fo4::sig_pack, "package", "package", "Package"};
    if (kind == RecordFragmentKind::Terminal) return {fo4::sig_term, "terminal", "terminal", "Terminal"};
    if (kind == RecordFragmentKind::Perk) return {fo4::sig_perk, "perk", "perk", "Perk"};
    return {fo4::sig_info, "topic info", "reply", "Info"};
}

struct RecordFragmentBinding {
    std::string script;
    std::string function;
    bool atSlot{false};
};

struct RecordFragmentBindings {
    std::string script;
    std::vector<RecordFragmentBinding> entries;
};

// Requires: extras is the VMAD tail after the script list of a record of this kind.
std::optional<RecordFragmentBindings> recordFragmentBindings(fo4::papyrus::RecordFragmentKind kind,
                                                             std::span<const std::byte> extras,
                                                             std::int16_t objectFormat, std::uint32_t flag,
                                                             std::optional<std::uint32_t> phase) {
    using fo4::papyrus::RecordFragmentKind;
    RecordFragmentBindings out;
    if (kind == RecordFragmentKind::Scene) {
        const auto read = fo4::read_scene_vmad_extras(extras, objectFormat);
        if (read.unsupported || !read.fully_consumed) return std::nullopt;
        out.script = read.script.name;
        if (read.on_begin) out.entries.push_back({read.on_begin->script, read.on_begin->function, !phase && flag == 0});
        if (read.on_end) out.entries.push_back({read.on_end->script, read.on_end->function, !phase && flag == 1});
        for (const auto& entry : read.phases) {
            out.entries.push_back({entry.script, entry.function,
                                   phase && entry.index == *phase && entry.flag == flag + 1});
        }
        return out;
    }
    if (kind == RecordFragmentKind::Package) {
        const auto read = fo4::read_pack_vmad_extras(extras, objectFormat);
        if (read.unsupported || !read.fully_consumed) return std::nullopt;
        out.script = read.script_name;
        for (const auto& entry : read.fragments) {
            out.entries.push_back({entry.script, entry.function, entry.flag == (1u << flag)});
        }
        return out;
    }
    if (kind == RecordFragmentKind::Terminal || kind == RecordFragmentKind::Perk) {
        const auto read = kind == RecordFragmentKind::Terminal ? fo4::read_term_vmad_extras(extras, objectFormat)
                                                               : fo4::read_perk_vmad_extras(extras, objectFormat);
        if (read.unsupported || !read.fully_consumed) return std::nullopt;
        out.script = read.script_name;
        for (const auto& entry : read.fragments) {
            out.entries.push_back({entry.script, entry.function, entry.index == flag});
        }
        return out;
    }
    const auto read = fo4::read_info_vmad_extras(extras, objectFormat);
    if (read.unsupported || !read.fully_consumed) return std::nullopt;
    out.script = read.script.name;
    std::size_t next = 0;
    for (std::uint32_t bit = 0; bit < 8 && next < read.fragments.size(); ++bit) {
        if ((read.flags & (1u << bit)) == 0) continue;
        const auto& entry = read.fragments[next++];
        out.entries.push_back({entry.script, entry.function, bit == flag});
    }
    if (next != read.fragments.size()) return std::nullopt;
    return out;
}

Result<fo4::papyrus::QuestFragmentAction> parseFragmentAction(const nlohmann::json& item) {
    using fo4::papyrus::QuestFragmentAction;
    using fo4::papyrus::QuestFragmentActionKind;
    const auto fail = [](std::string message) -> Result<QuestFragmentAction> {
        return std::unexpected(Error{"QuestFragmentFailed", std::move(message)});
    };
    if (!item.is_object() || !item.contains("kind") || !item["kind"].is_string()) return fail("invalid action");
    const auto kind = item["kind"].get<std::string>();
    QuestFragmentAction action;
    if (kind == "code") {
        for (const auto& entry : item.items()) {
            if (entry.key() != "kind" && entry.key() != "code" && entry.key() != "kmyQuest") {
                return fail("action field " + entry.key() + " is not allowed for code");
            }
        }
        if (!item.contains("code") || !item["code"].is_string()) return fail("code must be a string");
        action.kind = QuestFragmentActionKind::Code;
        action.code = item["code"].get<std::string>();
        if (action.code.size() > fo4::papyrus::kMaxQuestFragmentCode) return fail("fragment code is too long");
        if (item.contains("kmyQuest")) {
            if (!item["kmyQuest"].is_string()) return fail("kmyQuest must be a string");
            auto type = item["kmyQuest"].get<std::string>();
            if (!type.empty()) action.kmyQuest = std::move(type);
        }
        return action;
    }
    if (!item.contains("value") || !item["value"].is_number_integer()) return fail("invalid action");
    const auto value = item["value"].get<std::int64_t>();
    if (value < 0 || value > 65535) return fail("action value out of range");
    action.value = static_cast<std::uint16_t>(value);
    std::vector<std::string_view> allowed{"kind", "value"};
    if (kind == "display") {
        action.kind = QuestFragmentActionKind::Display;
        allowed.insert(allowed.end(), {"visible", "force"});
    } else if (kind == "complete") {
        action.kind = QuestFragmentActionKind::Complete;
        allowed.push_back("completed");
    } else if (kind == "stage") {
        action.kind = QuestFragmentActionKind::SetStage;
    } else {
        return fail("unknown action kind");
    }
    for (const auto& entry : item.items()) {
        if (std::find(allowed.begin(), allowed.end(), entry.key()) == allowed.end()) {
            return fail("action field " + entry.key() + " is not allowed for " + kind);
        }
    }
    const auto readFlag = [&](const char* name, std::optional<bool>& target) -> std::optional<std::string> {
        if (!item.contains(name)) return std::nullopt;
        if (!item[name].is_boolean()) return std::string(name) + " must be a boolean";
        target = item[name].get<bool>();
        return std::nullopt;
    };
    std::optional<std::string> problem;
    if (action.kind == QuestFragmentActionKind::Display) {
        problem = readFlag("visible", action.visible);
        if (!problem) problem = readFlag("force", action.force);
    } else if (action.kind == QuestFragmentActionKind::Complete) {
        problem = readFlag("completed", action.completed);
    }
    if (problem) return fail(*problem);
    return action;
}

Result<std::vector<fo4::papyrus::QuestFragmentAction>> parseFragmentActions(const nlohmann::json& actionJson) {
    if (!actionJson.is_array() || actionJson.empty()) {
        return std::unexpected(Error{"QuestFragmentFailed", "actions must be a nonempty array"});
    }
    std::vector<fo4::papyrus::QuestFragmentAction> actions;
    for (const auto& item : actionJson) {
        auto action = parseFragmentAction(item);
        if (!action) return std::unexpected(action.error());
        actions.push_back(*action);
    }
    return actions;
}

bool wellFormedFragmentArguments(const nlohmann::json& args, std::size_t count) {
    return args.is_array() && args.size() >= count && args[0].is_string() && args[1].is_string() &&
           args[2].is_number_integer() && args[3].is_number_integer() && args[4].is_string() &&
           args[5].is_string() && args[6].is_string();
}

}

#ifdef FO4IDE_TEST_HOOKS
Result<nlohmann::json> RadiclePluginBackend::testSetQuestFragment(const nlohmann::json& args) {
    return setQuestFragment(args);
}
#endif

Result<RadiclePluginBackend::QuestFragmentWrite> RadiclePluginBackend::prepareFragmentFilesLocked(
    const LoadedPlugin& loaded, const fo4::FormKey& key, std::string_view scriptName,
    std::string_view outputDirectory, std::string_view importsDirectory) const {
    const auto fail = [](std::string message) -> Result<QuestFragmentWrite> {
        return std::unexpected(Error{"QuestFragmentFailed", std::move(message)});
    };
    const std::string name(scriptName);
    if (name.find(':') != std::string::npos) return fail("namespaced fragment scripts are not supported");
    if (const auto problem = core::unsafeScriptFileStem(name)) return fail("fragment script name " + *problem);
    const auto directory = allowedLocalizationDirectory(std::filesystem::path(outputDirectory));
    if (!directory) return fail("output directory is outside trusted writable roots");
    const std::filesystem::path importsPath(importsDirectory);
    auto imports = allowedLocalizationDirectory(importsPath);
    if (!imports) imports = questinternal::allowedVanillaFragmentImports(importsPath, dataDirectory_);
    if (!imports) return fail("import directory is outside trusted writable roots");

    QuestFragmentWrite write;
    write.key = key;
    write.scriptName = name;
    write.sourcePath = *directory / (name + ".psc");
    write.pexPath = *directory / (name + ".pex");
    write.imports = *imports;
    if (write.sourcePath.parent_path() != *directory || write.pexPath.parent_path() != *directory ||
        !regularOrMissing(write.sourcePath) || !regularOrMissing(write.pexPath)) return fail("unsafe output path");
    const auto* pending = loaded.stagedQuestFragments ? &*loaded.stagedQuestFragments : nullptr;
    if (pending && (pending->questKey != key || pending->sourcePath != write.sourcePath ||
                    pending->pexPath != write.pexPath)) {
        return fail("another fragment script is already staged for this plugin; save or discard it first");
    }
    const bool diskSource = std::filesystem::exists(write.sourcePath);
    const bool diskPex = std::filesystem::exists(write.pexPath);
    if (diskSource != diskPex) return fail("source and PEX must both exist or both be absent");
    write.hasSource = pending || diskSource;
    if (pending) {
        write.source = pending->source;
        write.originalSource = pending->originalSource;
        write.originalPex = pending->originalPex;
    } else if (diskSource) {
        write.source = readFile(write.sourcePath, 4u * 1024u * 1024u);
        write.originalSource = write.source;
        write.originalPex = readFile(write.pexPath, 64u * 1024u * 1024u);
    }
    return write;
}

Result<RadiclePluginBackend::QuestFragmentWrite> RadiclePluginBackend::prepareQuestFragmentLocked(
    const LoadedPlugin& loaded, const fo4::FormKey& key, std::uint16_t stage, std::uint32_t index,
    std::string_view scriptName, std::string_view outputDirectory, std::string_view importsDirectory) const {
    using namespace fo4::papyrus;
    const auto fail = [](std::string message) -> Result<QuestFragmentWrite> {
        return std::unexpected(Error{"QuestFragmentFailed", std::move(message)});
    };
    auto files = prepareFragmentFilesLocked(loaded, key, scriptName, outputDirectory, importsDirectory);
    if (!files) return std::unexpected(files.error());
    auto write = std::move(*files);
    const std::string name(scriptName);
    write.function = functionName(stage, index);

    auto mutated = loaded.plugin;
    const auto* record = fo4::find_record(mutated, key);
    if (!record || record->header.signature != fo4::sig_qust) return fail("quest not found");
    const fo4::Subrecord* vmad = nullptr;
    for (const auto& sub : record->subrecords) {
        if (sub.signature != fo4::Signature::from_string("VMAD")) continue;
        if (vmad) return fail("duplicate quest VMAD");
        vmad = &sub;
    }
    if (vmad) {
        const auto scripts = fo4::read_vmad_scripts(vmad->data);
        if (scripts.trailing_bytes) {
            const auto extras = fo4::read_quest_vmad_extras(
                std::span<const std::byte>(vmad->data).last(scripts.trailing_bytes), scripts.object_format);
            if (extras.unsupported || !extras.fully_consumed) return fail("unsupported quest extras");
            write.hasHeader = !extras.script_name.empty();
            if (write.hasHeader && support::asciiLower(extras.script_name) != support::asciiLower(name)) {
                return fail("quest fragment script differs from the requested script");
            }
            if (write.hasHeader && !write.hasSource) return fail("existing fragment source is unavailable");
            const auto parsed = Parser::parse(write.source);
            for (const auto& binding : extras.fragments) {
                if (support::asciiLower(binding.script) != support::asciiLower(name) ||
                    !sourceHasFunction(parsed, binding.function)) return fail("existing fragment source cannot be preserved");
                if (binding.stage == stage && binding.stage_index == static_cast<std::int32_t>(index)) {
                    if (write.hasBinding || support::asciiLower(binding.function) != support::asciiLower(write.function)) {
                        return fail("existing fragment binding is ambiguous");
                    }
                    write.hasBinding = true;
                }
            }
        }
    }
    if (!write.hasHeader && write.hasSource) return fail("existing fragment files are not bound to this quest");
    write.mutated = std::move(mutated);
    return write;
}

Result<RadiclePluginBackend::QuestFragmentWrite> RadiclePluginBackend::prepareRecordFragmentLocked(
    const LoadedPlugin& loaded, const fo4::FormKey& key, fo4::papyrus::RecordFragmentKind kind, std::uint32_t flag,
    std::optional<std::uint32_t> phase, std::string_view scriptName, std::string_view outputDirectory,
    std::string_view importsDirectory) const {
    using namespace fo4::papyrus;
    const auto noun = recordFragmentNoun(kind);
    const auto fail = [&](std::string message) -> Result<QuestFragmentWrite> {
        return std::unexpected(Error{std::string(noun.errorPrefix) + "FragmentFailed", std::move(message)});
    };
    auto files = prepareFragmentFilesLocked(loaded, key, scriptName, outputDirectory, importsDirectory);
    if (!files) return std::unexpected(files.error());
    auto write = std::move(*files);
    write.function = kind == RecordFragmentKind::TopicInfo ? topicInfoFragmentFunction(flag == 1)
        : kind == RecordFragmentKind::Scene ? sceneFragmentFunction(phase, flag == 1)
        : kind == RecordFragmentKind::Terminal ? terminalFragmentFunction(flag)
        : kind == RecordFragmentKind::Perk ? perkFragmentFunction(flag)
        : packageFragmentFunction(flag);
    const auto name = support::asciiLower(scriptName);
    const auto* record = fo4::find_record(loaded.plugin, key);
    if (!record || record->header.signature != noun.signature) return fail(std::string(noun.record) + " not found");
    if (phase) {
        const auto scene = fo4::forms::read_scene(*record);
        if (!scene || *phase >= scene->phases.size()) return fail("scene phase " + std::to_string(*phase) + " does not exist");
    }
    if (kind == RecordFragmentKind::Terminal &&
        std::none_of(record->subrecords.begin(), record->subrecords.end(), [&](const fo4::Subrecord& sub) {
            return sub.signature == fo4::Signature::from_string("ITID") && sub.data.size() == 2 &&
                   (std::to_integer<std::uint32_t>(sub.data[0]) | (std::to_integer<std::uint32_t>(sub.data[1]) << 8)) == flag;
        })) {
        return fail("terminal menu item " + std::to_string(flag) + " does not exist");
    }
    const fo4::Subrecord* vmad = nullptr;
    for (const auto& sub : record->subrecords) {
        if (sub.signature != fo4::Signature::from_string("VMAD")) continue;
        if (vmad) return fail(std::string("duplicate ") + std::string(noun.record) + " VMAD");
        vmad = &sub;
    }
    if (vmad) {
        const auto scripts = fo4::read_vmad_scripts(vmad->data);
        if (scripts.unsupported || scripts.stopped) return fail(std::string(noun.record) + " VMAD cannot be read");
        if (scripts.trailing_bytes) {
            auto bindings = recordFragmentBindings(kind, std::span<const std::byte>(vmad->data).last(scripts.trailing_bytes),
                                                   scripts.object_format, flag, phase);
            if (!bindings) return fail(std::string("unsupported ") + std::string(noun.record) + " fragment data");
            write.hasHeader = !bindings->script.empty();
            if (write.hasHeader && support::asciiLower(bindings->script) != name) {
                return fail("this " + std::string(noun.owner) + "'s fragments already use script " + bindings->script);
            }
            if (write.hasHeader && !write.hasSource) return fail("existing fragment source is unavailable");
            const auto parsed = Parser::parse(write.source);
            for (const auto& binding : bindings->entries) {
                if (support::asciiLower(binding.script) != name || !sourceHasFunction(parsed, binding.function)) {
                    return fail("existing fragment source cannot be preserved");
                }
                if (!binding.atSlot) continue;
                if (support::asciiLower(binding.function) != support::asciiLower(write.function)) {
                    return fail("this fragment is bound to " + binding.function + "; rebind or remove it first");
                }
                write.hasBinding = true;
            }
        }
    }
    if (!write.hasHeader && write.hasSource) {
        return fail("existing fragment files are not bound to this " + std::string(noun.owner));
    }
    if (write.hasSource && !isManagedRecordFragmentSource(kind, write.source)) {
        return std::unexpected(Error{"Unmanaged" + std::string(noun.errorPrefix) + "FragmentSource",
            "fragment script " + std::string(scriptName) + " was not written by GardenTools; edit it as a script instead"});
    }
    write.mutated = loaded.plugin;
    return write;
}

Result<nlohmann::json> RadiclePluginBackend::stageQuestFragmentWriteLocked(
    LoadedPlugin& loaded, QuestFragmentWrite write, const std::string& source) {
    using namespace fo4::papyrus;
    const auto fail = [](std::string message) -> Result<nlohmann::json> {
        return std::unexpected(Error{"QuestFragmentFailed", std::move(message)});
    };
    auto parsed = Parser::parse(source);
    ScriptIndex scriptIndex;
    scriptIndex.setReadLimits(4u * 1024u * 1024u, 64u * 1024u * 1024u);
    scriptIndex.addRoot(write.imports, 10000);
    for (const auto* leaf : {"Base", "User"}) {
        const auto vanilla = questinternal::allowedVanillaFragmentImports(
            dataDirectory_ / "Scripts" / "Source" / leaf, dataDirectory_);
        if (vanilla) scriptIndex.addRoot(*vanilla, 10000);
    }
    scriptIndex.addExternal(&parsed);
    PapyrusCompileOptions options;
    auto compiled = compileScript(scriptIndex, &parsed, write.sourcePath.string(), options);
    if (!compiled.success()) {
        std::string message = "Papyrus compilation failed";
        for (const auto& diagnostic : compiled.diagnostics) {
            if (diagnostic.severity == Severity::Error) message += "\n" + diagnostic.toString();
        }
        return fail(message);
    }
    nlohmann::json result{{"script", write.scriptName}, {"function", write.function},
                          {"source", write.sourcePath.string()}, {"pex", write.pexPath.string()}};
    StagedQuestFragments staged{write.key, write.sourcePath, write.pexPath, source, compiled.pex->toBytes(),
                                 write.originalSource, write.originalPex};
    if (!stageQuestFragmentMutationLocked(loaded, std::move(write.mutated), std::move(staged))) {
        return fail("fragment output is already staged by another plugin");
    }
    return result;
}

Result<nlohmann::json> RadiclePluginBackend::setQuestFragment(const nlohmann::json& args) {
    using namespace fo4::papyrus;
    const auto fail = [](std::string message) -> Result<nlohmann::json> {
        return std::unexpected(Error{"QuestFragmentFailed", std::move(message)});
    };
    try {
        if (!wellFormedFragmentArguments(args, 8)) return fail("invalid fragment arguments");
        const auto pluginName = args[0].get<std::string>();
        const auto key = fo4::FormKey::parse(args[1].get<std::string>());
        const auto stageValue = args[2].get<std::int64_t>();
        const auto indexValue = args[3].get<std::int64_t>();
        if (stageValue < 0 || stageValue > 65535 || indexValue < 0 ||
            indexValue > std::numeric_limits<std::int32_t>::max()) return fail("stage or index out of range");
        const auto stage = static_cast<std::uint16_t>(stageValue);
        const auto index = static_cast<std::uint32_t>(indexValue);
        const auto scriptName = args[4].get<std::string>();
        auto actionJson = args[7].is_string() ? nlohmann::json::parse(args[7].get<std::string>()) : args[7];
        auto actions = parseFragmentActions(actionJson);
        if (!actions) return std::unexpected(actions.error());

        OpLock lock(*this, OpLock::Mode::Write, {pluginName});
        auto* loaded = findPlugin(pluginName);
        if (!loaded) return fail("plugin is not loaded");
        if (const auto error = writeGuard(*loaded)) return std::unexpected(*error);
        auto write = prepareQuestFragmentLocked(*loaded, key, stage, index, scriptName,
                                                args[5].get<std::string>(), args[6].get<std::string>());
        if (!write) return std::unexpected(write.error());
        const auto stages = fo4::forms::decode_quest_stages(write->mutated, key);
        if (std::none_of(stages.stages.begin(), stages.stages.end(), [&](const auto& value) {
                return value.index == stage;
            })) return fail("quest stage not found");
        auto updatedSource = updateQuestFragmentSource(write->source, scriptName, stage, index, *actions);
        if (!updatedSource) return fail(updatedSource.error());
        const auto status = !write->hasHeader
            ? fo4::bootstrap_quest_vmad_fragment(write->mutated, key, stage, static_cast<std::int32_t>(index), scriptName, write->function)
            : write->hasBinding
                ? fo4::set_quest_vmad_fragment(write->mutated, key, stage, static_cast<std::int32_t>(index), scriptName, write->function)
                : fo4::add_quest_vmad_fragment(write->mutated, key, stage, static_cast<std::int32_t>(index), scriptName, write->function);
        if (status != fo4::VmadStructureMutationStatus::updated && status != fo4::VmadStructureMutationStatus::unchanged) {
            return fail("quest fragment binding could not be updated");
        }
        return stageQuestFragmentWriteLocked(*loaded, std::move(*write), *updatedSource);
    } catch (const std::exception& error) {
        return fail(error.what());
    }
}

Result<nlohmann::json> RadiclePluginBackend::setInfoFragmentCode(const nlohmann::json& args) {
    return writeRecordFragmentCode(args, fo4::papyrus::RecordFragmentKind::TopicInfo);
}

Result<nlohmann::json> RadiclePluginBackend::setSceneFragmentCode(const nlohmann::json& args) {
    return writeRecordFragmentCode(args, fo4::papyrus::RecordFragmentKind::Scene);
}

Result<nlohmann::json> RadiclePluginBackend::setPackageFragmentCode(const nlohmann::json& args) {
    return writeRecordFragmentCode(args, fo4::papyrus::RecordFragmentKind::Package);
}

Result<nlohmann::json> RadiclePluginBackend::setTerminalFragmentCode(const nlohmann::json& args) {
    return writeRecordFragmentCode(args, fo4::papyrus::RecordFragmentKind::Terminal);
}

Result<nlohmann::json> RadiclePluginBackend::setPerkFragmentCode(const nlohmann::json& args) {
    return writeRecordFragmentCode(args, fo4::papyrus::RecordFragmentKind::Perk);
}

Result<nlohmann::json> RadiclePluginBackend::writeRecordFragmentCode(const nlohmann::json& args,
                                                                     fo4::papyrus::RecordFragmentKind kind) {
    using namespace fo4::papyrus;
    const auto noun = recordFragmentNoun(kind);
    const auto fail = [&](std::string message) -> Result<nlohmann::json> {
        return std::unexpected(Error{std::string(noun.errorPrefix) + "FragmentFailed", std::move(message)});
    };
    try {
        const std::size_t shift = kind == RecordFragmentKind::Scene ? 1 : 0;
        const std::size_t required = 7 + shift;
        if (!args.is_array() || args.size() < required) return fail("invalid fragment arguments");
        for (std::size_t i = 0; i < required; ++i) {
            const bool integer = i == 2 || (shift == 1 && i == 3);
            if (integer ? !args[i].is_number_integer() : !args[i].is_string()) return fail("invalid fragment arguments");
        }
        const auto pluginName = args[0].get<std::string>();
        const auto key = fo4::FormKey::parse(args[1].get<std::string>());
        std::optional<std::uint32_t> phase;
        if (shift == 1) {
            const auto value = args[2].get<std::int64_t>();
            if (value < -1 || value > std::numeric_limits<std::int32_t>::max()) return fail("scene phase is out of range");
            if (value >= 0) phase = static_cast<std::uint32_t>(value);
        }
        const auto slot = args[2 + shift].get<std::int64_t>();
        const bool indexed = kind == RecordFragmentKind::Terminal || kind == RecordFragmentKind::Perk;
        const std::int64_t slots = indexed ? 65536 : kind == RecordFragmentKind::Package ? 3 : 2;
        if (slot < 0 || slot >= slots) {
            return fail(indexed ? std::string(noun.record) + " fragment index must be 0 to 65535"
                        : kind == RecordFragmentKind::Package ? "package fragments are 0 (begin), 1 (end) or 2 (change)"
                                                              : "fragments are 0 (begin) or 1 (end)");
        }
        const auto flag = static_cast<std::uint32_t>(slot);
        const auto scriptName = args[3 + shift].get<std::string>();
        const auto code = args[6 + shift].get<std::string>();
        if (code.size() > kMaxQuestFragmentCode) return fail("fragment code is too long");
        std::optional<std::string> kmyQuest;
        if (args.size() > required && !args[required].is_null()) {
            if (!args[required].is_string()) return fail("kmyQuest must be a string");
            if (!args[required].get<std::string>().empty()) kmyQuest = args[required].get<std::string>();
        }

        OpLock lock(*this, OpLock::Mode::Write, {pluginName});
        auto* loaded = findPlugin(pluginName);
        if (!loaded) return fail("plugin is not loaded");
        if (const auto error = writeGuard(*loaded)) return std::unexpected(*error);
        auto write = prepareRecordFragmentLocked(*loaded, key, kind, flag, phase, scriptName,
                                                 args[4 + shift].get<std::string>(), args[5 + shift].get<std::string>());
        if (!write) return std::unexpected(write.error());
        auto updatedSource = updateRecordFragmentSource(kind, write->source, scriptName, write->function, code, kmyQuest);
        if (!updatedSource) return fail(updatedSource.error());
        auto& mutated = write->mutated;
        const auto& function = write->function;
        const auto bind = [&](bool exists) {
            if (phase) {
                const auto phaseFlag = static_cast<std::uint8_t>(flag + 1);
                return exists ? fo4::set_scene_vmad_phase_fragment(mutated, key, *phase, phaseFlag, scriptName, function)
                              : fo4::add_scene_vmad_phase_fragment(mutated, key, *phase, phaseFlag, scriptName, function);
            }
            return exists ? fo4::set_vmad_fragment(mutated, key, flag, scriptName, function)
                          : fo4::add_vmad_fragment(mutated, key, flag, scriptName, function);
        };
        auto status = write->hasHeader ? bind(write->hasBinding) : fo4::VmadStructureMutationStatus::binding_missing;
        if (status == fo4::VmadStructureMutationStatus::binding_missing ||
            status == fo4::VmadStructureMutationStatus::subrecord_missing) {
            const auto bootstrapped = fo4::bootstrap_vmad_fragment_section(mutated, key, scriptName);
            if (bootstrapped != fo4::VmadStructureMutationStatus::updated &&
                bootstrapped != fo4::VmadStructureMutationStatus::already_present) {
                return fail(std::string(noun.record) + " fragment section could not be created");
            }
            status = bind(false);
        }
        if (status == fo4::VmadStructureMutationStatus::already_present) status = bind(true);
        if (status != fo4::VmadStructureMutationStatus::updated && status != fo4::VmadStructureMutationStatus::unchanged) {
            return fail(std::string(noun.record) + " fragment binding could not be updated");
        }
        return stageQuestFragmentWriteLocked(*loaded, std::move(*write), *updatedSource);
    } catch (const std::exception& error) {
        return fail(error.what());
    }
}

Result<nlohmann::json> RadiclePluginBackend::removeQuestFragment(const nlohmann::json& args) {
    using namespace fo4::papyrus;
    const auto fail = [](std::string message) -> Result<nlohmann::json> {
        return std::unexpected(Error{"QuestFragmentFailed", std::move(message)});
    };
    try {
        if (!wellFormedFragmentArguments(args, 7)) return fail("invalid fragment arguments");
        const auto pluginName = args[0].get<std::string>();
        const auto key = fo4::FormKey::parse(args[1].get<std::string>());
        const auto stageValue = args[2].get<std::int64_t>();
        const auto indexValue = args[3].get<std::int64_t>();
        if (stageValue < 0 || stageValue > 65535 || indexValue < 0 ||
            indexValue > std::numeric_limits<std::int32_t>::max()) return fail("stage or index out of range");
        const auto stage = static_cast<std::uint16_t>(stageValue);
        const auto index = static_cast<std::uint32_t>(indexValue);
        const auto scriptName = args[4].get<std::string>();

        OpLock lock(*this, OpLock::Mode::Write, {pluginName});
        auto* loaded = findPlugin(pluginName);
        if (!loaded) return fail("plugin is not loaded");
        if (const auto error = writeGuard(*loaded)) return std::unexpected(*error);
        auto write = prepareQuestFragmentLocked(*loaded, key, stage, index, scriptName,
                                                args[5].get<std::string>(), args[6].get<std::string>());
        if (!write) return std::unexpected(write.error());
        if (!write->hasBinding) return fail("quest fragment binding not found");
        if (!isManagedQuestFragmentSource(write->source)) {
            return std::unexpected(Error{"UnmanagedQuestFragmentSource",
                "quest fragment script " + scriptName + " is not GardenTools managed source; remove_quest_fragment only removes managed fragment functions"});
        }
        auto updatedSource = removeQuestFragmentSource(write->source, scriptName, stage, index);
        if (!updatedSource) return fail(updatedSource.error());
        if (fo4::remove_quest_vmad_fragment(write->mutated, key, stage, static_cast<std::int32_t>(index)) !=
            fo4::VmadStructureMutationStatus::updated) {
            return fail("quest fragment binding could not be removed");
        }
        return stageQuestFragmentWriteLocked(*loaded, std::move(*write), *updatedSource);
    } catch (const std::exception& error) {
        return fail(error.what());
    }
}

Result<nlohmann::json> RadiclePluginBackend::getQuestFragments(const nlohmann::json& args) const {
    const auto fail = [](std::string message) -> Result<nlohmann::json> {
        return std::unexpected(Error{"QuestFragmentFailed", std::move(message)});
    };
    if (!args.is_array() || args.size() < 2 || !args[0].is_string() || !args[1].is_string()) {
        return fail("invalid fragment arguments");
    }
    try {
        const auto pluginName = args[0].get<std::string>();
        OpLock lock(*this, OpLock::Mode::Read);
        const auto* loaded = findPlugin(pluginName);
        if (!loaded) return fail("plugin is not loaded");
        const auto key = fo4::FormKey::parse(args[1].get<std::string>());
        const auto* record = fo4::find_record(loaded->plugin, key);
        if (!record || record->header.signature != fo4::sig_qust) return fail("quest not found");
        const fo4::Subrecord* vmad = nullptr;
        for (const auto& sub : record->subrecords) {
            if (sub.signature != fo4::Signature::from_string("VMAD")) continue;
            if (vmad) return fail("duplicate quest VMAD");
            vmad = &sub;
        }
        nlohmann::json out = nlohmann::json::array();
        if (vmad == nullptr) return out;
        const auto layout = fo4::inspect_quest_vmad(vmad->data);
        if (layout.unparseable || layout.unsupported) return fail("quest VMAD fragments cannot be inspected");
        const auto scripts = fo4::read_vmad_scripts(vmad->data);
        if (scripts.trailing_bytes == 0) return out;
        const auto extras = fo4::read_quest_vmad_extras(
            std::span<const std::byte>(vmad->data).last(scripts.trailing_bytes), scripts.object_format);
        if (extras.unsupported || !extras.fully_consumed) return fail("unsupported quest extras");
        for (const auto& binding : extras.fragments) {
            out.push_back({{"stage", binding.stage}, {"logEntryIndex", binding.stage_index},
                           {"script", binding.script}, {"function", binding.function},
                           {"fragmentScript", extras.script_name}});
        }
        return out;
    } catch (const std::exception& error) {
        return fail(error.what());
    }
}

}
