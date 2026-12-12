#include "../common/RadiclePluginSupport.hpp"

#include <fo4ide/core/JsonInt.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <exception>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <fo4/environment/environment.hpp>
#include <fo4/forms/components.hpp>
#include <fo4/patch/list_merge.hpp>
#include <fo4/plugin/master_usage.hpp>
#include <fo4/plugin/mutation.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/plugin/writer.hpp>

// Invariant: RevertOverrides and CreateMergedPatch: two bulk override -> patch drivers, faithful ports of C# WriteService.RevertOverridesFrom / CreateMergedPatch. Both compose over fo4::copy_record_as_override, forwarding many records into one patch plugin, then writing the patch a single time (rather than the per-record write the single-record CopyAsOverride path performs).
namespace fo4ide::plugin {

using support::editorId;

namespace {

int intArgument(const nlohmann::json& args, std::size_t index, int fallback) {
    if (!args.is_array() || index >= args.size()) return fallback;
    return core::jsonIntSaturated(args[index]).value_or(fallback);
}

std::string asciiLower(std::string_view value) {
    std::string out(value);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return out;
}

std::string trim(std::string_view value) {
    std::size_t begin = 0;
    while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin]))) ++begin;
    std::size_t end = value.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) --end;
    return std::string(value.substr(begin, end - begin));
}

std::string normalizePluginName(std::string name) {
    if (name.empty()) return name;
    const auto lowered = asciiLower(name);
    if (!lowered.ends_with(".esp") && !lowered.ends_with(".esm") && !lowered.ends_with(".esl")) {
        name += ".esp";
    }
    return name;
}

std::vector<std::string> splitCsv(std::string_view value) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (true) {
        const auto comma = value.find(',', start);
        if (comma == std::string_view::npos) {
            out.emplace_back(value.substr(start));
            break;
        }
        out.emplace_back(value.substr(start, comma - start));
        start = comma + 1;
    }
    return out;
}

std::string copyStatusText(fo4::RecordCopyStatus status) {
    switch (status) {
        case fo4::RecordCopyStatus::source_missing:
            return "record not present in the source plugin";
        case fo4::RecordCopyStatus::source_containment_unsupported:
            return "record has an unsupported nested containment";
        case fo4::RecordCopyStatus::already_exists:
            return "already present in the patch";
        case fo4::RecordCopyStatus::inserted:
        case fo4::RecordCopyStatus::replaced:
            return "ok";
    }
    return "unknown copy status";
}

std::vector<std::string> orderArgument(const nlohmann::json& args, std::size_t index) {
    std::vector<std::string> names;
    if (!args.is_array() || index >= args.size()) return names;
    const auto add = [&](const nlohmann::json& item) {
        if (!item.is_string()) return;
        const auto name = trim(item.get<std::string>());
        if (!name.empty()) names.push_back(name);
    };
    const auto& value = args[index];
    if (value.is_array()) {
        for (const auto& item : value) add(item);
    } else if (value.is_string()) {
        const auto text = trim(value.get<std::string>());
        const auto parsed = text.starts_with('[')
            ? nlohmann::json::parse(text, nullptr, false)
            : nlohmann::json(nlohmann::json::value_t::discarded);
        if (parsed.is_array()) {
            for (const auto& item : parsed) add(item);
        } else {
            for (const auto& raw : splitCsv(text)) add(nlohmann::json(raw));
        }
    }
    return names;
}

bool sameSubrecords(const fo4::Record& left, const fo4::Record& right) {
    if (left.subrecords.size() != right.subrecords.size()) return false;
    for (std::size_t i = 0; i < left.subrecords.size(); ++i) {
        if (left.subrecords[i].signature != right.subrecords[i].signature ||
            left.subrecords[i].data != right.subrecords[i].data) {
            return false;
        }
    }
    return true;
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::createMergedPatch(const nlohmann::json& arguments) {
    const auto pluginsCsv = support::stringArgument(arguments, 0);
    const auto patchArg = trim(support::stringArgument(arguments, 1));
    bool apply = false;
    support::tryBoolArgument(arguments, 2, apply);

    if (patchArg.empty()) {
        return std::unexpected(Error{
            "PatchPluginMissing", "Choose a patch plugin to write the merged records into."});
    }
    const auto patchName = normalizePluginName(patchArg);
    const auto patchLower = asciiLower(patchName);

    std::set<std::string> selected;
    for (const auto& raw : splitCsv(pluginsCsv)) {
        const auto name = trim(raw);
        if (!name.empty()) selected.insert(asciiLower(name));
    }
    const auto isSelected = [&](std::string_view name) {
        const auto lowered = asciiLower(name);
        if (lowered == patchLower) return false;
        return selected.empty() || selected.count(lowered) != 0;
    };

    OpLock lock(*this, OpLock::Mode::Write, {patchName});

    std::set<std::string> selectedPresent;
    for (const auto& plugin : plugins_) {
        if (isSelected(plugin.name)) selectedPresent.insert(asciiLower(plugin.name));
    }
    if (selectedPresent.size() < 2) {
        return std::unexpected(Error{
            "MergedPatchNeedsSources",
            "A merged patch needs at least two source plugins; matched " +
                std::to_string(selectedPresent.size()) + "."});
    }

    struct Contest {
        fo4::FormKey key;
        std::string winner;
    };
    std::vector<Contest> contested;
    for (const auto& key : (*graph_).conflicts()) {
        int selectedCount = 0;
        std::string winner;
        for (const auto& version : (*graph_).versions(key)) {
            const auto name = std::string(version.plugin.filename());
            if (!isSelected(name)) continue;
            ++selectedCount;
            winner = name;
        }
        if (selectedCount >= 2) contested.push_back({key, std::move(winner)});
    }

    if (contested.empty()) {
        return nlohmann::json(
            "No records are touched by two or more of the " +
            std::to_string(selectedPresent.size()) + " selected plugin(s); nothing to merge.");
    }

    const auto& work = contested;

    if (!apply) {
        std::map<std::string, int> byWinner;
        for (const auto& contest : work) ++byWinner[contest.winner];
        std::vector<std::pair<std::string, int>> ordered(byWinner.begin(), byWinner.end());
        std::stable_sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) {
            return a.second > b.second;
        });

        std::string message = "DRY RUN: " + std::to_string(work.size()) + " conflicting record(s)";
        message += " across " + std::to_string(selectedPresent.size()) +
                   " plugin(s) would be forwarded into " + patchName + ".\n";
        bool first = true;
        for (const auto& [winner, count] : ordered) {
            if (!first) message += "\n";
            first = false;
            message += "  " + winner + ": " + std::to_string(count) + " record(s) win";
        }
        message += "\nRe-run with apply=true to write them.";
        return nlohmann::json(message);
    }

    auto* target = findPlugin(patchName);
    if (target == nullptr) {
        return std::unexpected(Error{
            "TargetPluginNotLoaded", "Target plugin is not loaded yet: " + patchName});
    }
    if (const auto guard = writeGuard(*target)) return std::unexpected(*guard);

    try {
        auto mutated = target->plugin;
        int forwarded = 0;
        std::vector<std::string> failures;
        for (const auto& contest : work) {
            const auto* winner = findPlugin(contest.winner);
            if (winner == nullptr) {
                failures.push_back(contest.key.to_string() + ": winning plugin not loaded");
                continue;
            }
            const auto status =
                fo4::copy_record_as_override(mutated, winner->plugin, contest.key, /*overwrite=*/false);
            if (status == fo4::RecordCopyStatus::inserted ||
                status == fo4::RecordCopyStatus::replaced) {
                ++forwarded;
            } else {
                failures.push_back(contest.key.to_string() + ": " + copyStatusText(status));
            }
        }

        stagePluginMutationLocked(*target, std::move(mutated));

        std::string result = "Merged patch " + patchName + ": forwarded " +
                             std::to_string(forwarded) + " of " + std::to_string(work.size()) +
                             " conflicting record(s). Ensure " + patchName +
                             " loads last. SavePlugin to persist.";
        if (!failures.empty()) {
            result += " " + std::to_string(failures.size()) + " failed: ";
            for (std::size_t i = 0; i < failures.size() && i < std::size_t{5}; ++i) {
                if (i != 0) result += "; ";
                result += failures[i];
            }
            result += ".";
        }
        return nlohmann::json(result);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"MergedPatchFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::createListMergePatch(const nlohmann::json& arguments) {
    const auto pluginsCsv = support::stringArgument(arguments, 0);
    const auto patchArg = trim(support::stringArgument(arguments, 1));
    bool apply = false;
    support::tryBoolArgument(arguments, 2, apply);
    const auto orderNames = orderArgument(arguments, 3);

    if (patchArg.empty()) {
        return std::unexpected(Error{
            "PatchPluginMissing", "Choose a patch plugin to write the merged lists into."});
    }
    const auto patchName = normalizePluginName(patchArg);
    const auto patchLower = asciiLower(patchName);

    std::set<std::string> selected;
    for (const auto& raw : splitCsv(pluginsCsv)) {
        const auto name = trim(raw);
        if (!name.empty()) selected.insert(asciiLower(name));
    }

    OpLock lock(*this, OpLock::Mode::Write, {patchName});

    const auto withMasters = [&](std::set<std::string> needed) {
        for (auto it = plugins_.rbegin(); it != plugins_.rend(); ++it) {
            if (needed.count(asciiLower(it->name)) == 0) continue;
            for (const auto& master : it->plugin.header.masters) {
                needed.insert(asciiLower(std::string(master.key.filename())));
            }
        }
        needed.erase(patchLower);
        return needed;
    };

    constexpr std::array<fo4::Signature, 4> signatures{
        fo4::sig_lvli, fo4::sig_lvln, fo4::sig_lvsp, fo4::sig_flst};
    std::vector<fo4::patch::ListMergeResult> built;
    std::size_t merged = 0;
    std::size_t unchanged = 0;
    std::size_t skipped = 0;
    std::vector<std::string> problems;
    std::string orderText = "load order";
    std::shared_ptr<const fo4::env::Environment> environment;
    try {
        std::vector<const fo4::Plugin*> order;
        if (!orderNames.empty()) {
            std::vector<const LoadedPlugin*> chain;
            std::set<fo4::PluginKey> chosen;
            std::set<std::string> chainNames;
            for (const auto& name : orderNames) {
                if (asciiLower(name) == patchLower) continue;
                const LoadedPlugin* loaded = findPlugin(name);
                if (loaded == nullptr) {
                    return std::unexpected(Error{
                        "ListMergeOrderUnknownPlugin", "'" + name + "' is not loaded."});
                }
                if (chosen.insert(loaded->plugin.key).second) {
                    chain.push_back(loaded);
                    chainNames.insert(asciiLower(loaded->name));
                }
            }
            if (chain.size() < 2) {
                return std::unexpected(Error{
                    "ListMergeNeedsSources",
                    "A list merge needs at least two source plugins; the order names " +
                        std::to_string(chain.size()) + "."});
            }
            for (std::size_t i = 0; i < chain.size(); ++i) {
                for (const auto& master : chain[i]->plugin.header.masters) {
                    for (std::size_t j = i + 1; j < chain.size(); ++j) {
                        if (!(chain[j]->plugin.key == master.key)) continue;
                        return std::unexpected(Error{
                            "ListMergeOrderBeforeMaster",
                            "'" + chain[i]->name + "' is placed before its master '" + chain[j]->name +
                                "'; a plugin must come after the plugins it overrides."});
                    }
                }
            }
            // Invariant: masters outside the chosen order go first in load order so each source can be diffed against the version it overrides.
            const auto needed = withMasters(chainNames);
            for (const auto& plugin : plugins_) {
                if (needed.count(asciiLower(plugin.name)) != 0 && chosen.count(plugin.plugin.key) == 0) {
                    order.push_back(&plugin.plugin);
                }
            }
            orderText = "first loses, last wins:";
            for (const auto* loaded : chain) {
                order.push_back(&loaded->plugin);
                orderText += " " + loaded->name;
            }
        } else {
            std::set<std::string> sources;
            for (const auto& plugin : plugins_) {
                const auto lowered = asciiLower(plugin.name);
                if (lowered == patchLower) continue;
                if (selected.empty() || selected.count(lowered) != 0) sources.insert(lowered);
            }
            if (!selected.empty() && sources.size() < 2) {
                return std::unexpected(Error{
                    "ListMergeNeedsSources",
                    "A list merge needs at least two source plugins; matched " +
                        std::to_string(sources.size()) + "."});
            }
            // Invariant: the sources' loaded masters stay in the environment so each source can be diffed against the version it overrides.
            const auto needed = withMasters(std::move(sources));
            for (const auto& plugin : plugins_) {
                if (needed.count(asciiLower(plugin.name)) != 0) order.push_back(&plugin.plugin);
            }
        }
        environment = std::make_shared<const fo4::env::Environment>(fo4::env::Environment::borrow(order));
        for (const auto signature : signatures) {
            built.push_back(fo4::patch::build_list_merge_patch(*environment, signature, patchName));
            merged += built.back().counts.merged;
            unchanged += built.back().counts.unchanged;
            skipped += built.back().counts.faulty + built.back().counts.failed;
            problems.insert(problems.end(), built.back().problems.begin(), built.back().problems.end());
        }
    } catch (const std::exception& error) {
        return std::unexpected(Error{"ListMergePatchFailed", error.what()});
    }

    auto* target = findPlugin(patchName);
    if (apply) {
        if (target == nullptr) {
            return std::unexpected(Error{
                "TargetPluginNotLoaded", "Target plugin is not loaded yet: " + patchName});
        }
        if (const auto guard = writeGuard(*target)) return std::unexpected(*guard);
    }

    try {
        const fo4::FormLinkTypeLookup typeLookup =
            [&environment](const fo4::FormKey& key) -> std::optional<fo4::Signature> {
                const auto* winner = environment->winner(key);
                if (winner == nullptr || winner->record == nullptr) return std::nullopt;
                return winner->record->header.signature;
            };
        auto mutated = target != nullptr ? target->plugin : fo4::Plugin{};
        std::array<std::size_t, 4> fresh{};
        std::size_t current = 0;
        int forwarded = 0;
        std::vector<std::string> failures;
        for (std::size_t i = 0; i < signatures.size() && target != nullptr; ++i) {
            fo4::assign_record_form_keys(built[i].patch);
            for (const auto* record : fo4::collect_records(built[i].patch)) {
                if (record->header.signature != signatures[i]) continue;
                const auto key = record->form_key;
                const auto* existing = fo4::find_record(target->plugin, key);
                const auto status = fo4::copy_record_as_override(
                    mutated, built[i].patch, key, /*overwrite=*/true, typeLookup);
                if (status != fo4::RecordCopyStatus::inserted &&
                    status != fo4::RecordCopyStatus::replaced) {
                    failures.push_back(key.to_string() + ": " + copyStatusText(status));
                    continue;
                }
                const auto* written = fo4::find_record(mutated, key);
                if (existing != nullptr && written != nullptr &&
                    mutated.header.masters.size() == target->plugin.header.masters.size() &&
                    sameSubrecords(*existing, *written)) {
                    ++current;
                    continue;
                }
                ++forwarded;
                ++fresh[i];
            }
        }
        if (target == nullptr) {
            for (std::size_t i = 0; i < signatures.size(); ++i) fresh[i] = built[i].counts.merged;
        }
        const auto pending = merged - current;
        std::string skippedText;
        if (skipped > 0) {
            skippedText = "\n" + std::to_string(skipped) + " list(s) could not be merged and keep their winner: ";
            for (std::size_t i = 0; i < problems.size() && i < std::size_t{5}; ++i) {
                if (i != 0) skippedText += "; ";
                skippedText += problems[i];
            }
            skippedText += ".";
        }

        if (pending == 0) {
            return nlohmann::json(
                "No leveled list or form list needs merging (" + std::to_string(unchanged) +
                " already match their winner, " + std::to_string(current) + " already merged in " +
                patchName + "); nothing to merge." + skippedText);
        }

        if (!apply) {
            std::string message = "DRY RUN: " + std::to_string(pending) +
                                  " list(s) would be merged into " + patchName + " (" +
                                  std::to_string(unchanged + current) +
                                  " more already match their winner or the patch).";
            for (std::size_t i = 0; i < signatures.size(); ++i) {
                if (fresh[i] == 0) continue;
                message += "\n  " + signatures[i].to_string() + ": " + std::to_string(fresh[i]) +
                           " list(s) merged";
            }
            message += "\nMerge order: " + orderText + ".";
            message += skippedText;
            message += "\nRe-run with apply=true to write them.";
            return nlohmann::json(message);
        }

        if (forwarded > 0) {
            std::vector<fo4::PluginKey> loadOrder;
            loadOrder.reserve(plugins_.size());
            for (const auto& loaded : plugins_) loadOrder.push_back(loaded.plugin.key);
            const bool everyMasterLoaded =
                std::ranges::all_of(mutated.header.masters, [&](const auto& master) {
                    return std::ranges::find(loadOrder, master.key) != loadOrder.end();
                });
            if (everyMasterLoaded) {
                mutated = fo4::sort_plugin_masters(std::move(mutated), loadOrder, typeLookup);
            }
            stagePluginMutationLocked(*target, std::move(mutated));
        }

        std::string result = "List merge patch " + patchName + ": forwarded " +
                             std::to_string(forwarded) + " of " + std::to_string(pending) +
                             " merged list(s). Ensure " + patchName +
                             " loads last. SavePlugin to persist.";
        if (!failures.empty()) {
            result += " " + std::to_string(failures.size()) + " failed: ";
            for (std::size_t i = 0; i < failures.size() && i < std::size_t{5}; ++i) {
                if (i != 0) result += "; ";
                result += failures[i];
            }
            result += ".";
        }
        result += skippedText;
        return nlohmann::json(result);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"ListMergePatchFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::createFullMergedPatch(const nlohmann::json& arguments) {
    const auto pluginsCsv = support::stringArgument(arguments, 0);
    const auto patchArg = trim(support::stringArgument(arguments, 1));
    bool apply = false;
    support::tryBoolArgument(arguments, 2, apply);

    if (patchArg.empty()) {
        return std::unexpected(Error{
            "PatchPluginMissing", "Choose a patch plugin to write the merged lists into."});
    }
    const auto patchName = normalizePluginName(patchArg);
    const auto patchLower = asciiLower(patchName);

    std::set<std::string> selected;
    for (const auto& raw : splitCsv(pluginsCsv)) {
        const auto name = trim(raw);
        if (!name.empty()) selected.insert(asciiLower(name));
    }

    OpLock lock(*this, OpLock::Mode::Write, {patchName});

    std::set<std::string> needed;
    std::size_t sources = 0;
    for (const auto& plugin : plugins_) {
        const auto lowered = asciiLower(plugin.name);
        if (lowered == patchLower) continue;
        if (selected.empty() || selected.count(lowered) != 0) {
            needed.insert(lowered);
            ++sources;
        }
    }
    if (sources < 2) {
        return std::unexpected(Error{
            "MergedPatchNeedsSources",
            "A list-merge patch needs at least two source plugins; matched " +
                std::to_string(sources) + "."});
    }

    for (auto it = plugins_.rbegin(); it != plugins_.rend(); ++it) {
        if (needed.count(asciiLower(it->name)) == 0) continue;
        for (const auto& master : it->plugin.header.masters) {
            needed.insert(asciiLower(master.key.filename()));
        }
    }
    std::vector<const fo4::Plugin*> order;
    for (const auto& plugin : plugins_) {
        const auto lowered = asciiLower(plugin.name);
        if (lowered != patchLower && needed.count(lowered) != 0) order.push_back(&plugin.plugin);
    }

    auto* target = apply ? findPlugin(patchName) : nullptr;
    if (apply) {
        if (target == nullptr) {
            return std::unexpected(Error{
                "TargetPluginNotLoaded", "Target plugin is not loaded yet: " + patchName});
        }
        if (const auto guard = writeGuard(*target)) return std::unexpected(*guard);
    }

    try {
        const auto env = fo4::env::Environment::borrow(order);
        auto mutated = apply ? target->plugin : support::emptyPluginFor(patchName);
        const auto signatures = fo4::patch::list_merge_signatures();
        const auto report = fo4::patch::merge_lists_into(env, signatures, mutated);

        std::string summary = std::to_string(report.counts.merged) + " record(s) merged";
        for (const auto& [signature, count] : report.merged_by_signature) {
            summary += (signature == report.merged_by_signature.begin()->first ? ": " : ", ") +
                       signature + " " + std::to_string(count);
        }
        summary += "; " + std::to_string(report.counts.unchanged) + " unchanged, " +
                   std::to_string(report.counts.faulty) + " faulty, " +
                   std::to_string(report.counts.failed) + " failed";
        std::string problems;
        for (std::size_t i = 0; i < report.problems.size() && i < std::size_t{5}; ++i) {
            problems += (i == 0 ? "" : "; ") + report.problems[i];
        }
        if (!problems.empty()) summary += " (" + problems + ")";

        if (report.counts.merged == 0) {
            return nlohmann::json("No list needs merging into " + patchName + " (" + summary +
                                  "); nothing to merge.");
        }

        if (!apply) {
            return nlohmann::json("DRY RUN: list merge of " + std::to_string(sources) +
                                  " plugin(s) into " + patchName + ": " + summary +
                                  ".\nRe-run with apply=true to write them.");
        }

        std::string cleaned;
        const auto usage = fo4::scan_master_usage(mutated);
        if (usage.complete()) {
            auto kept = fo4::used_masters(mutated, usage);
            if (kept.size() != mutated.header.masters.size()) {
                const auto before = mutated.header.masters.size();
                mutated = fo4::remap_plugin_masters(mutated, std::move(kept));
                cleaned = " Removed " + std::to_string(before - mutated.header.masters.size()) +
                          " unused master(s).";
            }
        }
        stagePluginMutationLocked(*target, std::move(mutated));
        return nlohmann::json("Merged patch " + patchName + ": " + summary + "." + cleaned +
                              " Ensure " + patchName + " loads last. SavePlugin to persist.");
    } catch (const std::exception& error) {
        return std::unexpected(Error{"FullMergedPatchFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::revertOverrides(const nlohmann::json& arguments) {
    const auto badPlugin = trim(support::stringArgument(arguments, 0));
    const auto patchArg = trim(support::stringArgument(arguments, 1));
    const auto signature = trim(support::stringArgument(arguments, 2));
    const auto containsComponent = trim(support::stringArgument(arguments, 3));
    bool apply = false;
    support::tryBoolArgument(arguments, 4, apply);
    int limit = intArgument(arguments, 5, 50);
    if (limit <= 0) limit = 50;

    if (badPlugin.empty()) {
        return std::unexpected(Error{
            "BadPluginMissing", "Provide the plugin whose overrides to revert."});
    }
    const auto badLower = asciiLower(badPlugin);
    const auto signatureLower = asciiLower(signature);
    const auto patchName = normalizePluginName(patchArg);

    OpLock lock(*this, OpLock::Mode::Write, {patchName});

    const auto* bad = findPlugin(badPlugin);
    if (bad == nullptr) {
        return std::unexpected(Error{"BadPluginNotLoaded", "'" + badPlugin + "' is not loaded."});
    }

    std::optional<fo4::FormKey> componentFk;
    if (!containsComponent.empty()) {
        componentFk = resolveListValue(containsComponent);
        if (!componentFk) {
            return std::unexpected(Error{
                "ComponentNotResolved",
                "'" + containsComponent + "' is not a FormKey/EditorID of a loaded record."});
        }
    }

    // Invariant: Each override of badPlugin that also wins (is the top context) is a revert candidate; the record is restored from the version immediately below badPlugin in load order.
    struct Revert {
        fo4::FormKey key;
        std::string prior;
        std::string editor;
        std::string signature;
    };
    std::vector<Revert> reverts;
    int overridesFound = 0;
    int skipped = 0;
    for (const auto& key : (*graph_).conflicts()) {
        const auto& versions = (*graph_).versions(key);
        if (versions.size() < 2) continue;

        std::optional<std::size_t> badIndex;
        for (std::size_t i = 0; i < versions.size(); ++i) {
            if (asciiLower(std::string(versions[i].plugin.filename())) == badLower) {
                badIndex = i;
                break;
            }
        }
        if (!badIndex || *badIndex == 0) continue;  // absent, or the origin (not an override)

        const auto recordSig = versions[*badIndex].signature.to_string();
        if (!signatureLower.empty() && asciiLower(recordSig) != signatureLower) continue;
        ++overridesFound;

        if (*badIndex != versions.size() - 1) {  // a later plugin already wins
            ++skipped;
            continue;
        }
        if (componentFk) {
            bool uses = false;
            if (fo4::forms::record_supports_components(versions[*badIndex].signature)) {
                try {
                    for (const auto& entry : fo4::forms::decode_components(bad->plugin, key)) {
                        if (entry.component == *componentFk) { uses = true; break; }
                    }
                } catch (const std::exception&) {
                    uses = false;
                }
            }
            if (!uses) { ++skipped; continue; }
        }
        const auto& prior = versions[versions.size() - 2];
        std::string editor;
        if (const auto* record = fo4::find_record(bad->plugin, key)) editor = editorId(*record);
        reverts.push_back({key, std::string(prior.plugin.filename()), std::move(editor), recordSig});
    }

    if (overridesFound == 0) {
        return nlohmann::json(
            "'" + badPlugin + "' carries no override records" +
            (signature.empty() ? std::string{} : (" of type " + signature)) +
            " (or it isn't loaded).");
    }

    if (!apply) {
        std::string message = "DRY RUN -- " + std::to_string(reverts.size()) +
                             " record(s) where " + badPlugin +
                             " is the winner would be reverted to the prior version" +
                             (componentFk ? (" (filtered to ones using " + containsComponent + ")")
                                          : std::string{}) +
                             ".\n";
        if (skipped > 0) {
            message += "(" + std::to_string(skipped) + " of " + badPlugin +
                       "'s overrides skipped -- a later plugin already wins, or filtered out.)\n";
        }
        const auto previewCount = std::min<std::size_t>(reverts.size(), static_cast<std::size_t>(limit));
        for (std::size_t i = 0; i < previewCount; ++i) {
            const auto& revert = reverts[i];
            message += "  " + revert.editor + " [" + revert.key.to_string() + "] (" +
                       revert.signature + ") -> restore " + revert.prior + "'s version\n";
        }
        if (reverts.size() > previewCount) {
            message += "  ...and " + std::to_string(reverts.size() - previewCount) + " more.\n";
        }
        message += "Run revert_overrides again with apply=true to write these into '" + patchName + "'.";
        return nlohmann::json(message);
    }

    if (patchArg.empty()) {
        return std::unexpected(Error{
            "PatchPluginMissing", "Provide a patch plugin to write the reverts into."});
    }
    auto* target = findPlugin(patchName);
    if (target == nullptr) {
        return std::unexpected(Error{
            "TargetPluginNotLoaded", "Target plugin is not loaded yet: " + patchName});
    }
    if (const auto guard = writeGuard(*target)) return std::unexpected(*guard);

    try {
        auto mutated = target->plugin;
        int reverted = 0;
        for (const auto& revert : reverts) {
            const auto* prior = findPlugin(revert.prior);
            if (prior == nullptr) continue;
            const auto status =
                fo4::copy_record_as_override(mutated, prior->plugin, revert.key, /*overwrite=*/false);
            if (status == fo4::RecordCopyStatus::inserted ||
                status == fo4::RecordCopyStatus::already_exists) {
                ++reverted;
            } else {
                ++skipped;
            }
        }

        stagePluginMutationLocked(*target, std::move(mutated));

        std::string result = "Reverted " + std::to_string(reverted) + " record(s) that " +
                             badPlugin + " was overriding, into " + patchName + ". ";
        if (skipped > 0) {
            result += std::to_string(skipped) + " skipped (not the winner / filtered out). ";
        }
        result += "SavePlugin to persist " + patchName + ". Load " + patchName +
                  " AFTER " + badPlugin + " so the reverts win.";
        return nlohmann::json(result);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"RevertOverridesFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
