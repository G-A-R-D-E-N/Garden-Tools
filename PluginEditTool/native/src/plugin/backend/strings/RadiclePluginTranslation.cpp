#include "../../common/RadiclePluginSupport.hpp"
#include "RadiclePluginStringsInternal.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fo4/environment/strings.hpp>
#include <fo4/localization/strings.hpp>
#include <fo4/localization/translation.hpp>

namespace fo4ide::plugin {

namespace {

namespace tr = fo4::translation;
using StringSource = fo4::env::StringSource;
using stringsinternal::effectiveTable;
using stringsinternal::pendingLocalizationError;
using stringsinternal::tableKind;

constexpr std::string_view k_inline_language = "en";
constexpr std::array<StringSource, 3> k_sources{StringSource::normal, StringSource::dl, StringSource::il};

fo4::localization::LocalizationTables tablesOf(const std::vector<fo4::env::PluginStringTable>& tables) {
    fo4::localization::LocalizationTables out;
    out.strings = effectiveTable(tables, StringSource::normal);
    out.dlstrings = effectiveTable(tables, StringSource::dl);
    out.ilstrings = effectiveTable(tables, StringSource::il);
    return out;
}

Result<std::string> optionalLanguage(const nlohmann::json& arguments, std::size_t index) {
    if (support::stringArgument(arguments, index).empty()) return std::string{};
    return support::stringLanguage(arguments, index);
}

std::size_t clampedArgument(const nlohmann::json& arguments, std::size_t index, std::int64_t fallback,
                            std::int64_t low, std::int64_t high) {
    return static_cast<std::size_t>(std::clamp<std::int64_t>(
        support::integerArgument<std::int64_t>(arguments, index).value_or(fallback), low, high));
}

std::string rowStatusName(tr::RowStatus status) { return std::string(tr::row_status_name(status)); }

nlohmann::json statusCounts(const std::vector<tr::RowStatus>& outcomes) {
    std::map<std::string, std::size_t> counts;
    for (const auto outcome : outcomes) ++counts[rowStatusName(outcome)];
    nlohmann::json out = nlohmann::json::object();
    for (const auto& [name, count] : counts) out[name] = count;
    return out;
}

void stripOwner(std::vector<tr::TextEntry>& entries, const fo4::PluginKey& key) {
    for (auto& entry : entries) {
        if (!(entry.form_key.owner() == key)) continue;
        const auto colon = entry.key.find(':');
        const auto bar = entry.key.find('|');
        if (colon != std::string::npos && bar != std::string::npos && colon < bar) entry.key.erase(colon, bar - colon);
    }
}

}

Result<nlohmann::json> RadiclePluginBackend::translationCollect(const nlohmann::json& arguments) const {
    const auto pluginName = support::stringArgument(arguments, 0);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    const auto source = support::stringLanguage(arguments, 1);
    if (!source) return std::unexpected(source.error());
    const auto target = optionalLanguage(arguments, 2);
    if (!target) return std::unexpected(target.error());
    const auto filter = support::asciiLower(support::stringArgument(arguments, 3));
    const auto state = support::asciiLower(support::stringArgument(arguments, 4));
    if (!state.empty() && state != "all" && state != "translated" && state != "untranslated") {
        return std::unexpected(Error{"InvalidTranslationState", "state must be all, translated or untranslated"});
    }
    const auto offset = clampedArgument(arguments, 5, 0, 0, 10000000);
    const auto limit = clampedArgument(arguments, 6, 200, 1, 2000);
    const auto dictionaryName = support::stringArgument(arguments, 7);
    const auto format = support::asciiLower(support::stringArgument(arguments, 8));
    if (!format.empty() && format != "json" && format != "csv") {
        return std::unexpected(Error{"InvalidTranslationFormat", "format must be json or csv"});
    }

    OpLock lock(*this, OpLock::Mode::Read);
    const auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    }
    const bool localized = loaded->plugin.header.tes4_flags.is_localized();
    std::vector<tr::TextEntry> sourceEntries;
    std::vector<tr::TextEntry> targetEntries;
    try {
        if (localized) {
            const auto sourceTables = readStringTables(*loaded, *source);
            if (!sourceTables) return std::unexpected(sourceTables.error());
            const auto sourceSet = tablesOf(*sourceTables);
            sourceEntries = tr::collect_translatable(loaded->plugin, &sourceSet);
            if (!target->empty()) {
                const auto targetTables = readStringTables(*loaded, *target);
                if (!targetTables) return std::unexpected(targetTables.error());
                const auto targetSet = tablesOf(*targetTables);
                targetEntries = tr::collect_translatable(loaded->plugin, &targetSet);
            }
        } else {
            sourceEntries = tr::collect_translatable(loaded->plugin);
        }
    } catch (const std::exception& error) {
        return std::unexpected(Error{"TranslationCollectFailed", error.what()});
    }

    std::shared_ptr<const tr::Dictionary> dictionary;
    if (!dictionaryName.empty()) {
        std::scoped_lock guard(translationMutex_);
        const auto found = translationDictionaries_.find(dictionaryName);
        if (found == translationDictionaries_.end()) {
            return std::unexpected(Error{"TranslationDictionaryMissing", "No dictionary named " + dictionaryName});
        }
        dictionary = found->second.dictionary;
    }

    struct Row {
        const tr::TextEntry* entry;
        std::string target;
        std::string status;
    };
    std::vector<Row> rows;
    rows.reserve(sourceEntries.size());
    std::size_t translated = 0;
    std::size_t untranslated = 0;
    for (std::size_t index = 0; index < sourceEntries.size(); ++index) {
        const auto& entry = sourceEntries[index];
        Row row{&entry, {}, "unavailable"};
        if (index < targetEntries.size() && targetEntries[index].state == tr::TextState::ok) {
            row.target = targetEntries[index].text;
        }
        if (entry.state == tr::TextState::ok) {
            if (!row.target.empty() && row.target != entry.text) {
                row.status = "translated";
                ++translated;
            } else {
                row.status = "untranslated";
                ++untranslated;
            }
        }
        rows.push_back(std::move(row));
    }

    std::vector<const Row*> matched;
    for (const auto& row : rows) {
        if (state == "translated" && row.status != "translated") continue;
        if (state == "untranslated" && row.status != "untranslated") continue;
        if (!filter.empty() && support::asciiLower(row.entry->key).find(filter) == std::string::npos &&
            support::asciiLower(row.entry->editor_id).find(filter) == std::string::npos &&
            support::asciiLower(row.entry->text).find(filter) == std::string::npos &&
            support::asciiLower(row.target).find(filter) == std::string::npos) {
            continue;
        }
        matched.push_back(&row);
    }

    nlohmann::json page = nlohmann::json::array();
    for (std::size_t index = offset; index < matched.size() && page.size() < limit; ++index) {
        const auto& row = *matched[index];
        const auto& entry = *row.entry;
        nlohmann::json item{
            {"key", entry.key},
            {"formKey", entry.form_key.to_string()},
            {"record", entry.record.to_string()},
            {"subrecord", entry.subrecord.to_string()},
            {"index", entry.index},
            {"editorId", entry.editor_id},
            {"state", std::string(tr::text_state_name(entry.state))},
            {"source", entry.text},
            {"target", row.target},
            {"status", row.status}
        };
        if (entry.string_id) item["stringId"] = *entry.string_id;
        if (dictionary && row.status == "untranslated" && row.target.empty() && !entry.text.empty()) {
            if (const auto* suggestion = dictionary->find(entry.text)) {
                item["suggestion"] = suggestion->target;
                item["suggestionCount"] = suggestion->count;
            }
        }
        page.push_back(std::move(item));
    }

    nlohmann::json payload{
        {"plugin", loaded->name},
        {"localized", localized},
        {"sourceLanguage", *source},
        {"targetLanguage", *target},
        {"total", matched.size()},
        {"offset", offset},
        {"limit", limit},
        {"counts", {{"all", rows.size()}, {"translated", translated}, {"untranslated", untranslated}}},
        {"rows", page}
    };
    if (!target->empty()) {
        bool pending = false;
        for (const auto table : k_sources) pending = pending || stringTablePending(loaded->name, *target, table);
        if (pending) payload["pending"] = true;
    }
    if (!format.empty()) {
        std::vector<tr::TranslationRow> exported;
        exported.reserve(matched.size());
        for (const auto* row : matched) {
            exported.push_back(tr::TranslationRow{row->entry->key, row->entry->text, row->target, row->status});
        }
        std::string text;
        if (format == "csv") {
            text = tr::rows_to_csv(exported);
        } else {
            tr::Document document{loaded->name, *source, *target, std::move(exported)};
            text = tr::document_to_json(document);
        }
        payload["export"] = {{"format", format}, {"text", text}};
    }
    return support::dumpPayload(payload);
}

Result<nlohmann::json> RadiclePluginBackend::translationApply(const nlohmann::json& arguments) {
    const auto pluginName = support::stringArgument(arguments, 0);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    const auto rowsArgument = support::argumentAt(arguments, 1);
    std::vector<tr::TranslationRow> rows;
    try {
        if (rowsArgument.is_string()) {
            rows = tr::rows_from_text(rowsArgument.get<std::string>());
        } else if (rowsArgument.is_array() || rowsArgument.is_object()) {
            rows = tr::rows_from_text(rowsArgument.dump());
        } else {
            return std::unexpected(Error{"TranslationRowsMissing", "rows must be an array, an object or text"});
        }
    } catch (const std::exception& error) {
        return std::unexpected(Error{"TranslationInvalid", error.what()});
    }
    if (rows.empty()) return std::unexpected(Error{"TranslationRowsEmpty", "No translation rows were given"});
    const auto source = support::stringLanguage(arguments, 2);
    if (!source) return std::unexpected(source.error());
    const auto target = optionalLanguage(arguments, 3);
    if (!target) return std::unexpected(target.error());
    const bool fill = support::boolArgument(arguments, 4, true);
    const bool dryRun = support::boolArgument(arguments, 5, false);

    OpLock lock(*this, OpLock::Mode::Write, {pluginName});
    auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    }
    if (!dryRun) {
        if (const auto error = writeGuard(*loaded)) return std::unexpected(*error);
        if (loaded->stagedLocalization.has_value()) return std::unexpected(pendingLocalizationError());
    }

    const bool localized = loaded->plugin.header.tes4_flags.is_localized();
    std::vector<tr::RowStatus> outcomes;
    std::size_t applied = 0;
    std::size_t filled = 0;
    std::vector<std::string> staged;
    try {
        if (localized) {
            if (target->empty()) {
                return std::unexpected(Error{"TargetLanguageMissing", "A localized plugin needs target_language"});
            }
            if (*target == *source) {
                return std::unexpected(Error{
                    "TranslationSameLanguage",
                    "target_language must differ from source_language; use strings_set to edit one language"
                });
            }
            if (!dryRun && loaded->stagedPluginLanguages.contains(*target)) {
                return std::unexpected(pendingLocalizationError());
            }
            const auto sourceTables = readStringTables(*loaded, *source);
            if (!sourceTables) return std::unexpected(sourceTables.error());
            const auto targetTables = readStringTables(*loaded, *target);
            if (!targetTables) return std::unexpected(targetTables.error());
            auto result = tr::apply_to_tables(loaded->plugin, tablesOf(*sourceTables), tablesOf(*targetTables),
                                              rows, *target, fill);
            outcomes = std::move(result.outcomes);
            applied = result.applied;
            filled = result.filled;
            for (const auto table : k_sources) {
                const auto kind = tableKind(table);
                if (!result.changed[static_cast<std::size_t>(kind)]) continue;
                staged.emplace_back(fo4::env::string_source_extension(table));
                if (dryRun) continue;
                if (const auto done = stageStringTable(loaded->name, *target, table,
                                                       fo4::localization::table_for(result.tables, kind), {},
                                                       nullptr, nullptr);
                    !done) {
                    return std::unexpected(done.error());
                }
            }
        } else {
            auto mutated = loaded->plugin;
            auto result = tr::apply_inline(mutated, rows, k_inline_language);
            outcomes = std::move(result.outcomes);
            applied = result.applied;
            if (!dryRun && applied > 0) stagePluginMutationLocked(*loaded, std::move(mutated));
        }
    } catch (const std::exception& error) {
        return std::unexpected(Error{"TranslationApplyFailed", error.what()});
    }

    nlohmann::json results = nlohmann::json::array();
    for (std::size_t index = 0; index < rows.size(); ++index) {
        results.push_back({
            {"key", rows[index].key},
            {"source", rows[index].source},
            {"target", rows[index].target},
            {"status", rowStatusName(outcomes[index])}
        });
    }
    nlohmann::json payload{
        {"plugin", loaded->name},
        {"mode", localized ? "tables" : "inline"},
        {"dryRun", dryRun},
        {"applied", applied},
        {"filled", filled},
        {"counts", statusCounts(outcomes)},
        {"tables", staged},
        {"results", results}
    };
    if (!dryRun && (applied > 0 || filled > 0)) payload["pending"] = true;
    return support::dumpPayload(payload);
}

Result<nlohmann::json> RadiclePluginBackend::translationDictionaryBuild(const nlohmann::json& arguments) {
    const auto pluginName = support::stringArgument(arguments, 0);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    const auto source = support::stringLanguage(arguments, 1);
    if (!source) return std::unexpected(source.error());
    const auto target = optionalLanguage(arguments, 2);
    if (!target) return std::unexpected(target.error());
    if (target->empty()) return std::unexpected(Error{"TargetLanguageMissing", "target_language is required"});
    const auto targetPluginName = support::stringArgument(arguments, 3);
    const auto offset = clampedArgument(arguments, 4, 0, 0, 10000000);
    const auto limit = clampedArgument(arguments, 5, 100, 1, 2000);

    OpLock lock(*this, OpLock::Mode::Read);
    const auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    }
    const auto* targetLoaded = loaded;
    if (!targetPluginName.empty()) {
        targetLoaded = findPlugin(targetPluginName);
        if (targetLoaded == nullptr) {
            return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + targetPluginName});
        }
    }
    const bool samePlugin = targetLoaded == loaded;
    if (samePlugin && !loaded->plugin.header.tes4_flags.is_localized()) {
        return std::unexpected(Error{
            "TranslationDictionarySourceMissing",
            "A plugin that is not localized needs target_plugin to build a dictionary from"
        });
    }
    if (samePlugin && *source == *target) {
        return std::unexpected(Error{"TranslationSameLanguage", "source_language and target_language must differ"});
    }

    const auto entriesFor = [this](const LoadedPlugin& plugin,
                                   const std::string& language) -> Result<std::vector<tr::TextEntry>> {
        try {
            if (!plugin.plugin.header.tes4_flags.is_localized()) return tr::collect_translatable(plugin.plugin);
            const auto tables = readStringTables(plugin, language);
            if (!tables) return std::unexpected(tables.error());
            const auto set = tablesOf(*tables);
            return tr::collect_translatable(plugin.plugin, &set);
        } catch (const std::exception& error) {
            return std::unexpected(Error{"TranslationCollectFailed", error.what()});
        }
    };
    auto sourceEntries = entriesFor(*loaded, *source);
    if (!sourceEntries) return std::unexpected(sourceEntries.error());
    auto targetEntries = entriesFor(*targetLoaded, *target);
    if (!targetEntries) return std::unexpected(targetEntries.error());
    if (!samePlugin) {
        stripOwner(*sourceEntries, loaded->plugin.key);
        stripOwner(*targetEntries, targetLoaded->plugin.key);
    }

    auto added = tr::dictionary_pairs(*sourceEntries, *targetEntries);
    const auto name = *source + ">" + *target;
    const auto addedCount = added.size();
    std::scoped_lock guard(translationMutex_);
    auto& state = translationDictionaries_[name];
    state.contributions[pluginName + "|" + targetPluginName] = std::move(added);
    std::vector<tr::DictionaryEntry> pairs;
    for (const auto& [owner, owned] : state.contributions) pairs.insert(pairs.end(), owned.begin(), owned.end());
    state.dictionary = std::make_shared<const tr::Dictionary>(tr::Dictionary(pairs));

    const auto& entries = state.dictionary->entries();
    nlohmann::json page = nlohmann::json::array();
    for (std::size_t index = offset; index < entries.size() && page.size() < limit; ++index) {
        page.push_back({
            {"source", entries[index].source},
            {"target", entries[index].target},
            {"count", entries[index].count},
            {"variants", entries[index].variants}
        });
    }
    return support::dumpPayload({
        {"name", name},
        {"sourceLanguage", *source},
        {"targetLanguage", *target},
        {"pairsAdded", addedCount},
        {"total", entries.size()},
        {"offset", offset},
        {"limit", limit},
        {"rows", page}
    });
}


Result<nlohmann::json> RadiclePluginBackend::mcmTranslationCollect(const nlohmann::json& arguments) const {
    const auto text = support::stringArgument(arguments, 0);
    if (text.empty()) return std::unexpected(Error{"McmTextMissing", "MCM config text is empty"});
    nlohmann::json rows = nlohmann::json::array();
    try {
        for (const auto& entry : tr::collect_mcm_texts(text)) {
            rows.push_back({{"key", entry.pointer}, {"source", entry.text}, {"target", ""}, {"status", "untranslated"}});
        }
    } catch (const std::exception& error) {
        return std::unexpected(Error{"McmConfigInvalid", error.what()});
    }
    return support::dumpPayload(nlohmann::json{{"total", rows.size()}, {"rows", rows}});
}

Result<nlohmann::json> RadiclePluginBackend::mcmTranslationApply(const nlohmann::json& arguments) const {
    const auto text = support::stringArgument(arguments, 0);
    if (text.empty()) return std::unexpected(Error{"McmTextMissing", "MCM config text is empty"});
    const auto rowsArgument = support::argumentAt(arguments, 1);
    std::vector<tr::TranslationRow> rows;
    try {
        if (rowsArgument.is_string()) rows = tr::rows_from_text(rowsArgument.get<std::string>());
        else if (rowsArgument.is_array() || rowsArgument.is_object()) rows = tr::rows_from_text(rowsArgument.dump());
        else return std::unexpected(Error{"TranslationRowsMissing", "rows must be an array, an object or text"});
    } catch (const std::exception& error) {
        return std::unexpected(Error{"TranslationInvalid", error.what()});
    }
    if (rows.empty()) return std::unexpected(Error{"TranslationRowsEmpty", "No translation rows were given"});
    tr::McmApplyResult result;
    try {
        result = tr::apply_mcm_translations(text, rows);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"McmConfigInvalid", error.what()});
    }
    nlohmann::json results = nlohmann::json::array();
    for (std::size_t index = 0; index < rows.size(); ++index) {
        results.push_back({{"key", rows[index].key}, {"source", rows[index].source},
                           {"target", rows[index].target}, {"status", rowStatusName(result.outcomes[index])}});
    }
    return support::dumpPayload(nlohmann::json{{"applied", result.applied}, {"counts", statusCounts(result.outcomes)},
                                               {"results", results}, {"json", result.json}});
}

}
