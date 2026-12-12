#include "../../common/RadiclePluginSupport.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <exception>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fo4/plugin/innr_merge.hpp>

namespace fo4ide::plugin {

namespace {

constexpr std::size_t kInnrLineLimit = 50;

std::vector<std::string> splitNames(std::string_view csv) {
    std::vector<std::string> out;
    std::set<std::string> seen;
    std::size_t start = 0;
    while (start <= csv.size()) {
        auto comma = csv.find(',', start);
        if (comma == std::string_view::npos) comma = csv.size();
        auto part = csv.substr(start, comma - start);
        while (!part.empty() && std::isspace(static_cast<unsigned char>(part.front()))) part.remove_prefix(1);
        while (!part.empty() && std::isspace(static_cast<unsigned char>(part.back()))) part.remove_suffix(1);
        if (!part.empty() && seen.insert(support::asciiLower(std::string(part))).second) out.emplace_back(part);
        start = comma + 1;
    }
    return out;
}

template <class Loaded, class Plugins>
void sortByLoadOrder(Loaded& loaded, const Plugins& plugins) {
    const auto indexOf = [&plugins](const auto* item) {
        return static_cast<std::size_t>(
            std::find_if(plugins.begin(), plugins.end(), [item](const auto& candidate) { return &candidate == item; }) -
            plugins.begin());
    };
    std::sort(loaded.begin(), loaded.end(), [&indexOf](const auto* a, const auto* b) { return indexOf(a) < indexOf(b); });
}

std::string skipLine(const fo4::InnrSkip& item) {
    std::string text = "\n  skipped ";
    if (item.key != fo4::FormKey{}) text += item.key.to_string() + " ";
    if (!item.plugin.empty()) text += "(" + std::string(item.plugin.filename()) + ") ";
    return text + "- " + item.reason;
}

std::string skipLines(const std::vector<fo4::InnrSkip>& skipped) {
    std::string text;
    const auto shown = std::min(skipped.size(), kInnrLineLimit);
    for (std::size_t i = 0; i < shown; ++i) text += skipLine(skipped[i]);
    if (skipped.size() > shown) text += "\n  ...and " + std::to_string(skipped.size() - shown) + " more skipped.";
    return text;
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::mergeInnr(const nlohmann::json& arguments) {
    const auto names = splitNames(support::stringArgument(arguments, 0));
    const auto patchName = support::stringArgument(arguments, 1);
    const bool apply = support::boolArgument(arguments, 2, false);
    if (patchName.empty()) return std::unexpected(Error{"PatchPluginMissing", "Choose the patch plugin to write into."});
    if (names.size() < 2) {
        return std::unexpected(Error{"InnrNeedsSources", "Choose at least two source plugins that override INNR records."});
    }

    OpLock lock(*this, OpLock::Mode::Write, {patchName});
    auto* patch = findPlugin(patchName);
    if (patch == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Patch plugin is not loaded (create it first): " + patchName});
    }
    if (const auto guard = writeGuard(*patch)) return std::unexpected(*guard);

    std::vector<const LoadedPlugin*> loaded;
    for (const auto& name : names) {
        const auto* source = findPlugin(name);
        if (source == nullptr) return std::unexpected(Error{"SourcePluginNotLoaded", "Source plugin is not loaded: " + name});
        if (source == patch) return std::unexpected(Error{"InnrPatchIsSource", "The patch cannot also be a source: " + name});
        loaded.push_back(source);
    }
    sortByLoadOrder(loaded, plugins_);
    std::vector<const fo4::Plugin*> sources;
    sources.reserve(loaded.size());
    for (const auto* source : loaded) sources.push_back(&source->plugin);

    try {
        auto mutated = patch->plugin;
        const fo4::InnrHost host{[this](fo4::Plugin& target, const fo4::PluginKey& owner) {
            support::ensureOwnerMaster(target, owner, plugins_);
        }};
        const auto report = fo4::merge_innr_into_patch(mutated, sources, apply, host);
        if (report.status != fo4::InnrStatus::ok) return std::unexpected(Error{"MergeInnrFailed", report.message});

        std::string text = std::string(apply ? "" : "DRY RUN: ") + (apply ? "Merged " : "would merge ") +
                           std::to_string(report.written) + " INNR record(s) into " + patchName + " (" +
                           std::to_string(report.single_source) + " held by one plugin left alone).";
        const auto shown = std::min(report.entries.size(), kInnrLineLimit);
        for (std::size_t i = 0; i < shown; ++i) {
            const auto& entry = report.entries[i];
            text += "\n  " + entry.key.to_string() + " " + entry.editor_id + ": " + std::to_string(entry.rules_total) +
                    " rule(s), +" + std::to_string(entry.rules_added) + " added, " +
                    std::to_string(entry.rules_replaced) + " replaced by a later plugin";
            if (entry.winner_complete) text += " [last plugin already holds all of them, not written]";
            if (entry.replaces_patch_record) text += " [replaces the record already in the patch]";
        }
        if (report.entries.size() > shown) text += "\n  ...and " + std::to_string(report.entries.size() - shown) + " more.";
        text += skipLines(report.skipped);
        if (!apply) return nlohmann::json(text + "\nRe-run with apply=true to write.");
        if (report.written == 0) return nlohmann::json(text + "\nNothing to write.");
        stagePluginMutationLocked(*patch, std::move(mutated));
        return nlohmann::json(text + "\nSavePlugin to persist " + patchName + ".");
    } catch (const std::exception& error) {
        return std::unexpected(Error{"MergeInnrFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::exportInnr(const nlohmann::json& arguments) const {
    const auto names = splitNames(support::stringArgument(arguments, 0));
    if (names.empty()) return std::unexpected(Error{"InnrNeedsSources", "Choose at least one plugin to export."});

    OpLock lock(*this, OpLock::Mode::Read);
    std::vector<const LoadedPlugin*> loaded;
    for (const auto& name : names) {
        const auto* source = findPlugin(name);
        if (source == nullptr) return std::unexpected(Error{"SourcePluginNotLoaded", "Plugin is not loaded: " + name});
        loaded.push_back(source);
    }
    sortByLoadOrder(loaded, plugins_);
    std::vector<const fo4::Plugin*> plugins;
    plugins.reserve(loaded.size());
    for (const auto* source : loaded) plugins.push_back(&source->plugin);

    try {
        const auto exported = fo4::export_innr_json(plugins);
        if (exported.status != fo4::InnrStatus::ok) return std::unexpected(Error{"ExportInnrFailed", exported.message});
        nlohmann::json skipped = nlohmann::json::array();
        for (const auto& item : exported.skipped) skipped.push_back(skipLine(item).substr(3));
        return nlohmann::json{{"records", exported.records},
                              {"skipped", std::move(skipped)},
                              {"json", nlohmann::json::parse(exported.json)}};
    } catch (const std::exception& error) {
        return std::unexpected(Error{"ExportInnrFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::importInnr(const nlohmann::json& arguments) {
    const auto jsonText = support::stringArgument(arguments, 0);
    const auto patchName = support::stringArgument(arguments, 1);
    const bool apply = support::boolArgument(arguments, 2, false);
    if (jsonText.empty()) return std::unexpected(Error{"InnrJsonMissing", "Paste the INNR JSON document to import."});
    if (patchName.empty()) return std::unexpected(Error{"PatchPluginMissing", "Choose the patch plugin to write into."});

    OpLock lock(*this, OpLock::Mode::Write, {patchName});
    auto* patch = findPlugin(patchName);
    if (patch == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Patch plugin is not loaded (create it first): " + patchName});
    }
    if (const auto guard = writeGuard(*patch)) return std::unexpected(*guard);

    std::vector<const fo4::Plugin*> loadOrder;
    loadOrder.reserve(plugins_.size());
    for (const auto& candidate : plugins_) loadOrder.push_back(&candidate.plugin);

    try {
        auto mutated = patch->plugin;
        const fo4::InnrHost host{[this](fo4::Plugin& target, const fo4::PluginKey& owner) {
            support::ensureOwnerMaster(target, owner, plugins_);
        }};
        const auto report = fo4::import_innr_json(mutated, loadOrder, jsonText, apply, host);
        if (report.status != fo4::InnrStatus::ok) return std::unexpected(Error{"ImportInnrFailed", report.message});

        std::string text = std::string(apply ? "Imported " : "DRY RUN: would import ") + std::to_string(report.written) +
                           " INNR record(s) into " + patchName + ".";
        const auto shown = std::min(report.entries.size(), kInnrLineLimit);
        for (std::size_t i = 0; i < shown; ++i) {
            const auto& entry = report.entries[i];
            text += "\n  " + entry.key.to_string() + ": " + std::to_string(entry.rules_total) + " rule(s)" +
                    (entry.unchanged ? " [same as the loaded record, not written]" : "");
        }
        if (report.entries.size() > shown) text += "\n  ...and " + std::to_string(report.entries.size() - shown) + " more.";
        text += skipLines(report.skipped);
        if (!apply) return nlohmann::json(text + "\nRe-run with apply=true to write.");
        if (report.written == 0) return nlohmann::json(text + "\nNothing to write.");
        stagePluginMutationLocked(*patch, std::move(mutated));
        return nlohmann::json(text + "\nSavePlugin to persist " + patchName + ".");
    } catch (const std::exception& error) {
        return std::unexpected(Error{"ImportInnrFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
