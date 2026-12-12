#include "../common/RadiclePluginSupport.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fo4/io/atomic_write.hpp>
#include <fo4/plugin/merge.hpp>
#include <fo4/plugin_core/reader.hpp>

namespace fo4ide::plugin {

namespace {

constexpr std::size_t kReportLineLimit = 50;
constexpr std::size_t kReplacedKeyLimit = 5;

std::string trimText(std::string_view value) {
    std::size_t begin = 0;
    while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin]))) ++begin;
    std::size_t end = value.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) --end;
    return std::string(value.substr(begin, end - begin));
}

std::string withPluginExtension(std::string name) {
    if (name.empty()) return name;
    const auto lowered = support::asciiLower(name);
    if (!lowered.ends_with(".esp") && !lowered.ends_with(".esm") && !lowered.ends_with(".esl")) {
        name += ".esp";
    }
    return name;
}

std::vector<std::string> splitSources(std::string_view csv) {
    std::vector<std::string> out;
    std::set<std::string> seen;
    std::size_t start = 0;
    while (start <= csv.size()) {
        auto comma = csv.find(',', start);
        if (comma == std::string_view::npos) comma = csv.size();
        const auto name = withPluginExtension(trimText(csv.substr(start, comma - start)));
        if (!name.empty() && seen.insert(support::asciiLower(name)).second) out.push_back(name);
        start = comma + 1;
    }
    return out;
}

std::string refusalLines(const fo4::PluginMergeReport& report) {
    std::string text;
    const auto shown = std::min(report.refused.size(), kReportLineLimit);
    for (std::size_t i = 0; i < shown; ++i) {
        const auto& item = report.refused[i];
        text += "\n  " + std::string(item.source.filename());
        if (item.record == fo4::FormKey{}) {
            text += ": ";
        } else {
            text += " " + item.signature.to_string() + " " + item.record.to_string() + ": ";
        }
        text += item.reason;
    }
    if (report.refused.size() > shown) {
        text += "\n  ...and " + std::to_string(report.refused.size() - shown) + " more.";
    }
    return text;
}

std::string summaryLines(const fo4::PluginMergeReport& report, std::string_view targetName, bool dryRun) {
    std::string text = std::to_string(report.native_records_copied) + " new record(s) copied, " +
                       std::to_string(report.override_records_copied) + " override record(s) copied (" +
                       std::to_string(report.overrides_replaced) + " replaced earlier copies), " +
                       std::to_string(report.renumbered.size()) + " renumbered, " +
                       std::to_string(report.masters_added.size()) + " master(s) added.";
    if (!report.target_replaced.empty()) {
        text += std::string("\n  ") + (dryRun ? "would replace " : "replaced ") +
                std::to_string(report.target_replaced.size()) + " record(s) already in " +
                std::string(targetName) + ":";
        const auto keys = std::min(report.target_replaced.size(), kReplacedKeyLimit);
        for (std::size_t i = 0; i < keys; ++i) text += " " + report.target_replaced[i].to_string();
        if (report.target_replaced.size() > keys) text += " ...";
    }
    const auto shown = std::min(report.renumbered.size(), kReportLineLimit);
    for (std::size_t i = 0; i < shown; ++i) {
        const auto& item = report.renumbered[i];
        text += "\n  renumbered " + item.signature.to_string() + " " + item.from.to_string() + " -> " +
                item.to.to_string();
    }
    if (report.renumbered.size() > shown) {
        text += "\n  ...and " + std::to_string(report.renumbered.size() - shown) + " more renumbered.";
    }
    for (const auto& master : report.masters_added) {
        text += "\n  master added " + std::string(master.filename());
    }
    return text;
}

std::filesystem::path formIdMapPath(const std::filesystem::path& targetPath) {
    return targetPath.parent_path() / (targetPath.stem().string() + ".formid-map.txt");
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::mergePlugins(const nlohmann::json& arguments) {
    const auto sourceNames = splitSources(support::stringArgument(arguments, 0));
    const auto targetArg = trimText(support::stringArgument(arguments, 1));
    bool apply = false;
    support::tryBoolArgument(arguments, 2, apply);

    if (targetArg.empty()) {
        return std::unexpected(Error{"TargetPluginMissing", "Choose a target plugin to merge into."});
    }
    const auto targetName = withPluginExtension(targetArg);
    const auto targetLower = support::asciiLower(targetName);
    if (sourceNames.empty()) {
        return std::unexpected(Error{"MergeNeedsSources", "Choose at least one source plugin to merge."});
    }
    for (const auto& name : sourceNames) {
        if (support::asciiLower(name) == targetLower) {
            return std::unexpected(Error{"MergeTargetIsSource",
                                         "The target plugin cannot also be a source: " + targetName});
        }
    }

    OpLock lock(*this, OpLock::Mode::Write, {targetName});

    std::vector<const LoadedPlugin*> sources;
    for (const auto& name : sourceNames) {
        const auto* loaded = findPlugin(name);
        if (loaded == nullptr) {
            return std::unexpected(Error{"SourcePluginNotLoaded", "Source plugin is not loaded: " + name});
        }
        sources.push_back(loaded);
    }
    std::sort(sources.begin(), sources.end());

    auto* target = findPlugin(targetName);
    if (target == nullptr && apply) {
        return std::unexpected(Error{"TargetPluginNotLoaded", "Target plugin is not loaded yet: " + targetName});
    }
    if (target != nullptr) {
        if (const auto guard = writeGuard(*target)) return std::unexpected(*guard);
    } else if (const auto nameError = support::newPluginNameError(targetName)) {
        return std::unexpected(*nameError);
    }

    try {
        auto merged = target != nullptr ? target->plugin : support::emptyPluginFor(targetName);
        std::vector<const fo4::Plugin*> inputs;
        inputs.reserve(sources.size());
        for (const auto* source : sources) inputs.push_back(&source->plugin);
        const auto report = fo4::merge_plugins(
            merged, std::span<const fo4::Plugin* const>(inputs), support::loadOrderTypeLookup(plugins_));
        const bool done = report.status == fo4::PluginMergeStatus::merged;

        if (!apply) {
            if (!done) {
                return nlohmann::json("DRY RUN: REFUSED. " + report.message + "." + refusalLines(report));
            }
            return nlohmann::json("DRY RUN: would merge " + std::to_string(sources.size()) + " plugin(s) into " +
                                  targetName + ". " + summaryLines(report, targetName, true) +
                                  "\n" + std::to_string(report.moved.size()) +
                                  " record(s) would be listed in a FormID map next to " + targetName +
                                  ".\nRe-run with apply=true to write them.");
        }

        if (!done) {
            return std::unexpected(Error{"MergePluginsRefused", report.message + "." + refusalLines(report)});
        }
        const auto mapPath = formIdMapPath(target->path);
        const auto mapText = fo4::format_merge_form_id_map(report);
        fo4::io::write_file_atomic(mapPath, std::as_bytes(std::span(mapText)));
        stagePluginMutationLocked(*target, std::move(merged));
        return nlohmann::json("Merged plugins into " + targetName + ": " + summaryLines(report, targetName, false) +
                              "\nFormID map (" + std::to_string(report.moved.size()) + " record(s)): " +
                              mapPath.string() + "\nSources were not modified. SavePlugin to persist " + targetName + ".");
    } catch (const std::exception& error) {
        return std::unexpected(Error{"MergePluginsFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
