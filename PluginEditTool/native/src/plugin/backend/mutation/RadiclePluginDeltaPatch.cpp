#include "../../common/RadiclePluginSupport.hpp"

#include <exception>
#include <string>
#include <utility>

#include <fo4/plugin/plugin_delta.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/plugin_core/visit.hpp>

namespace fo4ide::plugin {

Result<nlohmann::json> RadiclePluginBackend::createDeltaPatch(const nlohmann::json& arguments) {
    const auto olderName = support::stringArgument(arguments, 0);
    const auto newerName = support::stringArgument(arguments, 1);
    const auto targetName = support::stringArgument(arguments, 2);
    const bool apply = support::boolArgument(arguments, 3, false);
    if (olderName.empty() || newerName.empty() || targetName.empty()) {
        return std::unexpected(Error{"DeltaPatchArgumentsMissing",
                                      "CreateDeltaPatch requires the older plugin, the newer plugin and the target patch plugin"});
    }
    if (support::asciiLower(olderName) == support::asciiLower(newerName)) {
        return std::unexpected(Error{"DeltaPatchSamePlugin", "The older and newer plugin must differ"});
    }

    OpLock lock(*this, OpLock::Mode::Write, {targetName});
    const auto* older = findPlugin(olderName);
    const auto* newer = findPlugin(newerName);
    auto* target = findPlugin(targetName);
    if (older == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + olderName});
    if (newer == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + newerName});
    if (target == nullptr) {
        return std::unexpected(Error{"TargetPluginNotLoaded", "Target patch plugin is not loaded yet: " + targetName});
    }
    if (target == older || target == newer) {
        return std::unexpected(Error{"DeltaPatchTargetIsSource", "The target patch must be neither the older nor the newer plugin"});
    }
    bool targetEmpty = true;
    for (const auto& group : target->plugin.groups) {
        fo4::visit_group_records(group, [&](const fo4::Record&) { targetEmpty = false; });
    }
    if (!targetEmpty) {
        return std::unexpected(Error{"DeltaPatchTargetNotEmpty",
                                      "The target patch already has records; use an empty plugin: " + targetName});
    }
    if (apply) {
        if (const auto error = writeGuard(*target)) return std::unexpected(*error);
    }

    fo4::PluginDeltaResult delta;
    try {
        delta = fo4::create_plugin_delta(older->plugin, newer->plugin);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"DeltaPatchFailed", error.what()});
    }

    const std::string summary = std::to_string(delta.kept) + " record(s) kept, " +
        std::to_string(delta.removed_identical) + " identical to " + olderName + " removed, " +
        std::to_string(delta.deleted_added) + " deleted record(s) added, " +
        std::to_string(delta.skipped_nested_deleted) + " nested deletion(s) skipped";
    if (!apply) {
        return nlohmann::json("DRY RUN: delta of " + newerName + " against " + olderName + " into " + targetName + ": " + summary);
    }

    auto mutated = std::move(delta.plugin);
    mutated.key = target->plugin.key;
    mutated.path = target->plugin.path;
    mutated.original_data = target->plugin.original_data;
    mutated.original_range.clear();
    mutated.original_structure_fingerprint = 0;
    mutated.tes4_after_hedr_repair.reset();
    mutated.tes4_repaired_bytes.clear();
    fo4::visit_records(mutated, [](fo4::Record& record) {
        record.original_range.clear();
        record.subrecords.detach();
    });
    fo4::assign_record_form_keys(mutated);
    stagePluginMutationLocked(*target, std::move(mutated));
    return nlohmann::json("Created delta patch " + targetName + ": " + summary + ". SavePlugin to persist it.");
}

}  // namespace fo4ide::plugin
