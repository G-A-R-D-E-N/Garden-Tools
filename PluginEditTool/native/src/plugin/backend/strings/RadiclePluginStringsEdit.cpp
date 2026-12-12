#include "../../common/RadiclePluginSupport.hpp"
#include "RadiclePluginStringsInternal.hpp"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <fo4/environment/strings.hpp>
#include <fo4/io/path_text.hpp>
#include <fo4/localization/strings.hpp>

namespace fo4ide::plugin {

namespace {

using StringSource = fo4::env::StringSource;
using StringTable = fo4::localization::LocalizedStringTable;
using stringsinternal::effectiveTable;
using stringsinternal::encodeStringText;
using stringsinternal::pendingLocalizationError;
using stringsinternal::tableKind;

#ifdef FO4IDE_TEST_HOOKS
LocalizedStringAfterReadHook localizedStringAfterReadHook = nullptr;
#endif

struct StringTarget {
    std::string plugin;
    std::string language;
    StringSource source;
};

struct ImportRow {
    std::uint32_t id;
    std::string text;
    std::string encoded;
};

Result<StringSource> stringSourceArgument(std::string_view label) {
    for (const auto source : {StringSource::normal, StringSource::dl, StringSource::il}) {
        if (fo4::env::string_source_extension(source) == label) return source;
    }
    return std::unexpected(Error{
        "StringTableUnavailable",
        "Unknown string table: " + std::string(label)
    });
}

Result<StringTarget> stringTargetArguments(const nlohmann::json& arguments) {
    auto plugin = support::stringArgument(arguments, 0);
    if (plugin.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    auto language = support::stringLanguage(arguments);
    if (!language) return std::unexpected(language.error());
    const auto source = stringSourceArgument(support::stringArgument(arguments, 2));
    if (!source) return std::unexpected(source.error());
    return StringTarget{std::move(plugin), std::move(*language), *source};
}

Error missingStringId(const StringTarget& target, std::uint32_t id) {
    return Error{
        "StringIdMissing",
        "No string ID " + std::to_string(id) + " in " + target.plugin + " " + target.language + " " +
            std::string(fo4::env::string_source_extension(target.source))
    };
}

Result<std::vector<ImportRow>> parseImportRows(const std::string& json_text, std::string_view language) {
    nlohmann::json document;
    try {
        document = nlohmann::json::parse(json_text);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"ImportInvalid", std::string("import is not valid JSON: ") + error.what()});
    }
    if (!document.is_object() || !document.contains("rows") || !document["rows"].is_array()) {
        return std::unexpected(Error{"ImportInvalid", "import must be an object with a rows array"});
    }
    std::vector<ImportRow> rows;
    std::set<std::uint32_t> seen;
    for (const auto& row : document["rows"]) {
        const auto id = support::integerField<std::uint32_t>(row, "id");
        if (!id) return std::unexpected(Error{"ImportInvalid", "each import row needs a 32-bit integer id"});
        if (!row.contains("text") || !row["text"].is_string()) {
            return std::unexpected(Error{"ImportInvalid", "each import row needs a text string"});
        }
        if (!seen.insert(*id).second) {
            return std::unexpected(Error{
                "ImportDuplicateId",
                "import lists string ID " + std::to_string(*id) + " more than once"
            });
        }
        auto text = row["text"].get<std::string>();
        auto encoded = encodeStringText(language, text);
        if (!encoded) return std::unexpected(encoded.error());
        rows.push_back(ImportRow{*id, std::move(text), std::move(*encoded)});
    }
    return rows;
}

Error localizationStatusError(fo4::PluginLocalizationStatus status) {
    switch (status) {
        case fo4::PluginLocalizationStatus::already_localized:
            return Error{"PluginAlreadyLocalized", "Plugin is already localized"};
        case fo4::PluginLocalizationStatus::not_localized:
            return Error{"PluginNotLocalized", "Plugin is not localized"};
        case fo4::PluginLocalizationStatus::unconvertible_field:
            return Error{
                "LocalizedFieldUnconvertible",
                "A localized field payload is not one NUL-terminated string or a string ID"
            };
        case fo4::PluginLocalizationStatus::unresolved_string_id:
            return Error{"StringIdMissing", "A string ID is missing from the string tables"};
        case fo4::PluginLocalizationStatus::converted:
            break;
    }
    return Error{"PluginLocalizationFailed", "Unknown plugin localization status"};
}

fo4::localization::LocalizationTables localizationTables(
    const std::vector<fo4::env::PluginStringTable>& tables) {
    fo4::localization::LocalizationTables out;
    out.strings = effectiveTable(tables, StringSource::normal);
    out.dlstrings = effectiveTable(tables, StringSource::dl);
    out.ilstrings = effectiveTable(tables, StringSource::il);
    return out;
}

bool tableChanged(const StringTable& before, const StringTable& after) {
    return fo4::localization::write_string_table(before) != fo4::localization::write_string_table(after);
}

}

#ifdef FO4IDE_TEST_HOOKS
void setLocalizedStringAfterReadHook(LocalizedStringAfterReadHook hook) { localizedStringAfterReadHook = hook; }
#endif

Result<nlohmann::json> RadiclePluginBackend::setString(const nlohmann::json& arguments) {
    const auto target = stringTargetArguments(arguments);
    if (!target) return std::unexpected(target.error());
    const auto id = support::integerArgument<std::uint32_t>(arguments, 3);
    if (!id) return std::unexpected(Error{"InvalidStringId", "String ID must be a 32-bit integer"});
    const auto utf8 = support::argumentAt(arguments, 4);
    if (!utf8.is_string()) return std::unexpected(Error{"StringTextMissing", "String text must be a string"});
    const auto text = encodeStringText(target->language, utf8.get<std::string>());
    if (!text) return std::unexpected(text.error());

    OpLock lock(*this, OpLock::Mode::Write, {target->plugin});
    const auto* loaded = findPlugin(target->plugin);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + target->plugin});
    }
    std::vector<fo4::env::PluginStringTableSnapshot> snapshots;
    auto tables = readStringTables(*loaded, target->language, nullptr, &snapshots);
    if (!tables) return std::unexpected(tables.error());
#ifdef FO4IDE_TEST_HOOKS
    if (localizedStringAfterReadHook != nullptr) localizedStringAfterReadHook();
#endif
    auto table = effectiveTable(*tables, target->source);
    if (!fo4::localization::set_string(table, *id, *text)) return std::unexpected(missingStringId(*target, *id));
    if (const auto staged = stageStringTable(loaded->name, target->language, target->source, std::move(table), {}, nullptr, &snapshots); !staged) {
        return std::unexpected(staged.error());
    }
    return support::dumpPayload({{"id", *id}, {"pending", true}});
}

Result<nlohmann::json> RadiclePluginBackend::addString(const nlohmann::json& arguments) {
    const auto target = stringTargetArguments(arguments);
    if (!target) return std::unexpected(target.error());
    const auto utf8 = support::argumentAt(arguments, 3);
    if (!utf8.is_string()) return std::unexpected(Error{"StringTextMissing", "String text must be a string"});
    const auto text = encodeStringText(target->language, utf8.get<std::string>());
    if (!text) return std::unexpected(text.error());
    if (text->empty()) return std::unexpected(Error{"StringTextEmpty", "A new string must have text"});

    OpLock lock(*this, OpLock::Mode::Write, {target->plugin});
    const auto* loaded = findPlugin(target->plugin);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + target->plugin});
    }
    std::vector<fo4::env::PluginStringTableSnapshot> snapshots;
    auto tables = readStringTables(*loaded, target->language, nullptr, &snapshots);
    if (!tables) return std::unexpected(tables.error());
    auto table = effectiveTable(*tables, target->source);
    LocalizedStringAllocation allocation; allocation.language = target->language; allocation.sourceSnapshots = snapshots;
    const auto next = nextLocalizedStringId(*loaded, &allocation);
    if (!next) return std::unexpected(next.error());
#ifdef FO4IDE_TEST_HOOKS
    if (localizedStringAfterReadHook != nullptr) localizedStringAfterReadHook();
#endif
    try {
        fo4::localization::insert_string(table, *next, *text);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"StringEditFailed", error.what()});
    }
    allocation.tables.emplace(target->source, std::move(table)); allocation.touched.insert(target->source);
    if (const auto staged = stageAllocatedStringTable(loaded->name, std::move(allocation), target->source); !staged) {
        return std::unexpected(staged.error());
    }
    return support::dumpPayload({{"id", *next}, {"pending", true}});
}

Result<nlohmann::json> RadiclePluginBackend::removeString(const nlohmann::json& arguments) {
    const auto target = stringTargetArguments(arguments);
    if (!target) return std::unexpected(target.error());
    const auto id = support::integerArgument<std::uint32_t>(arguments, 3);
    if (!id) return std::unexpected(Error{"InvalidStringId", "String ID must be a 32-bit integer"});

    OpLock lock(*this, OpLock::Mode::Write, {target->plugin});
    const auto* loaded = findPlugin(target->plugin);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + target->plugin});
    }
    std::vector<fo4::env::PluginStringTableSnapshot> snapshots;
    auto tables = readStringTables(*loaded, target->language, nullptr, &snapshots);
    if (!tables) return std::unexpected(tables.error());
#ifdef FO4IDE_TEST_HOOKS
    if (localizedStringAfterReadHook != nullptr) localizedStringAfterReadHook();
#endif
    auto table = effectiveTable(*tables, target->source);
    if (!fo4::localization::remove_string(table, *id)) return std::unexpected(missingStringId(*target, *id));
    if (auto valid = validateStringIdsRetained(*loaded, target->language, target->source, table, {*id});
        !valid) return std::unexpected(valid.error());
    if (const auto staged = stageStringTable(loaded->name, target->language, target->source, std::move(table), {}, nullptr, &snapshots); !staged) {
        return std::unexpected(staged.error());
    }
    return support::dumpPayload({{"id", *id}, {"pending", true}});
}

Result<nlohmann::json> RadiclePluginBackend::importStrings(const nlohmann::json& arguments) {
    const auto target = stringTargetArguments(arguments);
    if (!target) return std::unexpected(target.error());
    const auto mode = support::stringArgument(arguments, 4);
    if (mode != "merge" && mode != "replace") {
        return std::unexpected(Error{"ImportModeInvalid", "Import mode must be merge or replace"});
    }
    const auto rows = parseImportRows(support::stringArgument(arguments, 3), target->language);
    if (!rows) return std::unexpected(rows.error());

    OpLock lock(*this, OpLock::Mode::Write, {target->plugin});
    const auto* loaded = findPlugin(target->plugin);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + target->plugin});
    }
    std::vector<fo4::env::PluginStringTableSnapshot> snapshots;
    auto tables = readStringTables(*loaded, target->language, nullptr, &snapshots);
    if (!tables) return std::unexpected(tables.error());
#ifdef FO4IDE_TEST_HOOKS
    if (localizedStringAfterReadHook != nullptr) localizedStringAfterReadHook();
#endif
    auto table = effectiveTable(*tables, target->source);
    std::set<std::uint32_t> removed;
    if (mode == "replace") {
        std::set<std::uint32_t> listed;
        for (const auto& row : *rows) listed.insert(row.id);
        std::vector<std::uint32_t> unlisted;
        for (const auto& entry : table.entries) {
            if (!listed.contains(entry.id)) unlisted.push_back(entry.id);
        }
        for (const auto id : unlisted) {
            removed.insert(id);
            fo4::localization::remove_string(table, id);
        }
    }
    for (const auto& row : *rows) {
        const auto* existing = fo4::localization::find_string(table, row.id);
        if (existing == nullptr) {
            fo4::localization::insert_string(table, row.id, row.encoded);
        } else if (support::displayText(existing->text) != row.text) {
            fo4::localization::set_string(table, row.id, row.encoded);
        }
    }
    if (auto valid = validateStringIdsRetained(*loaded, target->language, target->source, table, removed);
        !valid) return std::unexpected(valid.error());
    if (const auto staged = stageStringTable(loaded->name, target->language, target->source, std::move(table), {}, nullptr, &snapshots); !staged) {
        return std::unexpected(staged.error());
    }
    return support::dumpPayload({{"rows", rows->size()}, {"mode", mode}, {"pending", true}});
}

Result<nlohmann::json> RadiclePluginBackend::exportStrings(const nlohmann::json& arguments) const {
    const auto target = stringTargetArguments(arguments);
    if (!target) return std::unexpected(target.error());

    OpLock lock(*this, OpLock::Mode::Read);
    const auto* loaded = findPlugin(target->plugin);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + target->plugin});
    }
    auto tables = readStringTables(*loaded, target->language);
    if (!tables) return std::unexpected(tables.error());
    auto entries = effectiveTable(*tables, target->source).entries;
    std::sort(entries.begin(), entries.end(), [](const auto& lhs, const auto& rhs) {
        return lhs.id < rhs.id;
    });
    nlohmann::json rows = nlohmann::json::array();
    for (const auto& entry : entries) {
        rows.push_back({
            {"id", entry.id},
            {"text", support::displayText(entry.text)}
        });
    }
    return support::dumpPayload({
        {"kind", std::string(fo4::env::string_source_extension(target->source))},
        {"language", target->language},
        {"rows", rows}
    });
}

Result<nlohmann::json> RadiclePluginBackend::saveStringTables(const nlohmann::json& arguments) {
    const auto pluginName = support::stringArgument(arguments, 0);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    const auto language = support::stringLanguage(arguments);
    if (!language) return std::unexpected(language.error());

    OpLock lock(*this, OpLock::Mode::Write, {pluginName});
    auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    }
    if (!isEditable(*loaded)) {
        return std::unexpected(Error{
            "StringSaveProtected",
            "Refusing to write string tables for protected or game-Data plugin: " + pluginName
        });
    }
    if (loaded->stagedPluginLanguages.contains(*language)) return std::unexpected(pendingLocalizationError());
    std::vector<StagedStringTable> pending;
    {
        std::scoped_lock staged(stagedStringsMutex_);
        for (const auto& [key, table] : stagedStrings_) {
            const auto& [name, lang, source, path] = key;
            static_cast<void>(source);
            static_cast<void>(path);
            if (name == loaded->name && lang == *language) pending.push_back(table);
        }
    }
    if (!pending.empty()) {
        if (!testJournalRoot_.empty()) {
            std::vector<std::string> paths;
            for (const auto& table : pending) paths.push_back(fo4::io::utf8(table.file.path));
            auto response = support::dumpPayload({{"saved", paths}});
            auto saved = persistJournalLocked(*loaded, loaded->path, *language);
            if (!saved) return std::unexpected(saved.error());
            return response;
        }
        return std::unexpected(Error{"LocalizedSaveUnavailable", "Pending string tables require recoverable publication."});
    }
    std::vector<std::string> written;
    for (const auto& table : pending) {
        const auto& path = table.file.path;
        try {
            std::filesystem::create_directories(path.parent_path());
            fo4::localization::write_string_table_file(table.table, path);
        } catch (const std::exception& error) {
            return std::unexpected(Error{
                "StringSaveFailed",
                "could not write " + fo4::io::utf8(path) + ": " + error.what()
            });
        }
        written.push_back(fo4::io::utf8(path));
    }
    {
        std::scoped_lock staged(stagedStringsMutex_);
        std::erase_if(stagedStrings_, [&loaded, &language](const auto& entry) {
            return std::get<0>(entry.first) == loaded->name && std::get<1>(entry.first) == *language;
        });
    }
    return support::dumpPayload({{"saved", written}});
}

Result<nlohmann::json> RadiclePluginBackend::discardStringEdits(const nlohmann::json& arguments) {
    const auto pluginName = support::stringArgument(arguments, 0);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    const auto language = support::stringLanguage(arguments);
    if (!language) return std::unexpected(language.error());
    OpLock lock(*this, OpLock::Mode::Write, {pluginName});
    auto* loaded = findPlugin(pluginName);
    if (loaded && loaded->stagedPluginLanguages.contains(*language))
        return std::unexpected(Error{"LocalizedPendingPluginEdit", "Discard the plugin edit before discarding its string tables"});
    const auto name = loaded ? loaded->name : pluginName;
    CommitScope commit;
    std::scoped_lock staged(stagedStringsMutex_);
    const auto discarded = std::erase_if(stagedStrings_, [&name, &language](const auto& entry) {
        return std::get<0>(entry.first) == name && std::get<1>(entry.first) == *language;
    });
    if (loaded && loaded->stagedPluginLanguages.empty() && std::none_of(stagedStrings_.begin(), stagedStrings_.end(),
        [&name](const auto& entry) { return std::get<0>(entry.first) == name; })) loaded->stagedAllocation.reset();
    if (discarded) {
        ++mutationEpoch_;
        ++baseMutationEpoch_;
    }
    return support::dumpPayload({{"discarded", discarded}});
}

Result<nlohmann::json> RadiclePluginBackend::localizePlugin(const nlohmann::json& arguments) {
    return convertPluginLocalization(arguments, true);
}

Result<nlohmann::json> RadiclePluginBackend::delocalizePlugin(const nlohmann::json& arguments) {
    return convertPluginLocalization(arguments, false);
}

Result<nlohmann::json> RadiclePluginBackend::convertPluginLocalization(const nlohmann::json& arguments,
                                                                       bool localize) {
    const auto pluginName = support::stringArgument(arguments, 0);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    const auto language = support::stringLanguage(arguments);
    if (!language) return std::unexpected(language.error());

    OpLock lock(*this, OpLock::Mode::Write, {pluginName});
    auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    }
    if (!isEditable(*loaded)) {
        return std::unexpected(Error{
            "PluginReadOnly",
            "Refusing to edit protected or game-Data plugin: " + loaded->name
        });
    }
    if (loaded->stagedLocalization.has_value()) return std::unexpected(pendingLocalizationError());
    auto tables = readStringTables(*loaded, *language);
    if (!tables) return std::unexpected(tables.error());
    const auto original = localizationTables(*tables);
    auto working = original;

    auto mutated = loaded->plugin;
    fo4::PluginLocalizationResult result;
    try {
        result = localize ? fo4::localize_plugin(mutated, working)
                          : fo4::delocalize_plugin(mutated, working);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"PluginLocalizationFailed", error.what()});
    }
    if (result.status != fo4::PluginLocalizationStatus::converted) {
        return std::unexpected(localizationStatusError(result.status));
    }
    std::vector<std::pair<StringSource, StringTable>> changed;
    for (const auto source : {StringSource::normal, StringSource::dl, StringSource::il}) {
        const auto kind = tableKind(source);
        const auto& before = fo4::localization::table_for(original, kind);
        const auto& after = fo4::localization::table_for(working, kind);
        if (tableChanged(before, after)) changed.emplace_back(source, after);
    }
    auto staged = stageLocalizedConversion(loaded->name, *language, changed, std::move(mutated));
    if (!staged) return std::unexpected(staged.error());
    return support::dumpPayload({
        {"converted", result.converted},
        {"emptyText", result.empty_text},
        {"pending", true}
    });
}

}
