#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "../../common/RadiclePluginSupport.hpp"

#include <fo4ide/core/JsonInt.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <system_error>
#include <exception>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <fo4/io/path_text.hpp>
#include <fo4/plugin/mutation.hpp>
#include <fo4/forms/patch_rules.hpp>
#include <fo4/text/encoding.hpp>

namespace fo4ide::plugin {

using support::asciiLower;

namespace {

constexpr std::size_t kDefaultPreviewRows = 200;
constexpr std::size_t kMaxPreviewRows = 5000;
constexpr std::size_t kShownSkips = 50;
constexpr std::size_t kShownErrors = 5;
constexpr std::uintmax_t kMaxRuleFileBytes = 4u * 1024u * 1024u;

std::string trimmedText(std::string_view value) {
    std::size_t begin = 0;
    while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin]))) ++begin;
    std::size_t end = value.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) --end;
    return std::string(value.substr(begin, end - begin));
}

Result<fo4::PatchRuleSet> loadRuleSet(const std::string& inlineJson, const std::string& pathText) {
    std::string text = inlineJson;
    if (trimmedText(text).empty()) {
        if (pathText.empty()) return std::unexpected(Error{"RulesMissing", "Provide rules_json or rules_path."});
        const auto path = fo4::io::from_utf8(pathText);
        std::error_code ec;
        const auto size = std::filesystem::file_size(path, ec);
        if (ec) return std::unexpected(Error{"RulesFileUnreadable", "Cannot read the rules file: " + pathText});
        if (size > kMaxRuleFileBytes) return std::unexpected(Error{"RulesFileTooLarge", "The rules file is over 4 MiB."});
        std::ifstream stream(path, std::ios::binary);
        if (!stream) return std::unexpected(Error{"RulesFileUnreadable", "Cannot read the rules file: " + pathText});
        text.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    }
    auto parsed = fo4::parse_patch_rule_set(text);
    if (!parsed) return std::unexpected(Error{parsed.error().code, parsed.error().message});
    return std::move(*parsed);
}

std::string skippedNote(const fo4::PatchPlan& plan) {
    if (plan.skipped.empty()) return {};
    std::string note = "\n" + std::to_string(plan.skipped.size()) + " rule action(s) were skipped:";
    for (std::size_t i = 0; i < std::min(plan.skipped.size(), kShownErrors); ++i) {
        const auto& skip = plan.skipped[i];
        note += "\n  " + (skip.editor_id.empty() ? skip.key.to_string() : skip.editor_id) + " [" + skip.key.to_string() + "] " +
                skip.rule + ": " + skip.reason;
    }
    if (plan.skipped.size() > kShownErrors) note += "\n  ... run patch_rules_preview to see the rest.";
    return note;
}

}

Result<nlohmann::json> RadiclePluginBackend::patchRulesPreview(const nlohmann::json& arguments) {
    return patchRules(arguments, false);
}

Result<nlohmann::json> RadiclePluginBackend::patchRulesApply(const nlohmann::json& arguments) {
    return patchRules(arguments, true);
}

Result<nlohmann::json> RadiclePluginBackend::patchRules(const nlohmann::json& arguments, bool apply) {
    const std::size_t patchIndex = apply ? 0 : 2;
    const std::size_t jsonIndex = apply ? 1 : 0;
    const std::size_t pathIndex = apply ? 2 : 1;
    const auto patchName = trimmedText(support::stringArgument(arguments, patchIndex));
    if (apply && patchName.empty()) return std::unexpected(Error{"PatchPluginMissing", "Provide patch_plugin."});

    std::size_t rowLimit = kDefaultPreviewRows;
    if (!apply && arguments.is_array() && arguments.size() > 3 && !arguments[3].is_null()) {
        const auto parsed = core::jsonIntSaturated(arguments[3]);
        if (!parsed || *parsed <= 0) return std::unexpected(Error{"InvalidLimit", "limit must be a positive integer"});
        rowLimit = std::min(static_cast<std::size_t>(*parsed), kMaxPreviewRows);
    }

    const auto rules = loadRuleSet(support::stringArgument(arguments, jsonIndex), trimmedText(support::stringArgument(arguments, pathIndex)));
    if (!rules) return std::unexpected(rules.error());

    std::vector<std::string_view> owners;
    if (!patchName.empty()) owners.push_back(patchName);
    OpLock lock(*this, apply ? OpLock::Mode::Write : OpLock::Mode::Read, owners);

    LoadedPlugin* target = patchName.empty() ? nullptr : findPlugin(patchName);
    if (apply) {
        if (target == nullptr) return std::unexpected(Error{"TargetPluginNotLoaded", "Target plugin is not loaded yet: " + patchName});
        if (const auto guard = writeGuard(*target)) return std::unexpected(*guard);
    }

    std::vector<const fo4::Plugin*> loadOrder;
    loadOrder.reserve(plugins_.size());
    for (const auto& loaded : plugins_) {
        if (!patchName.empty() && asciiLower(loaded.name) == asciiLower(patchName)) continue;
        loadOrder.push_back(&loaded.plugin);
    }

    fo4::PatchRuleHost host;
    host.resolve_value = [this](std::string_view value) { return resolveListValue(value); };
    host.winner_signature = [this](const fo4::FormKey& key) -> std::optional<fo4::Signature> {
        const auto* winner = (*graph_).winner(key);
        if (winner == nullptr) return std::nullopt;
        return winner->signature;
    };
    host.ensure_master = [this](fo4::Plugin& plugin, const fo4::PluginKey& owner) {
        support::ensureOwnerMaster(plugin, owner, plugins_);
    };
    host.display_name = [this](const fo4::Plugin& plugin, const fo4::Record& record) -> std::optional<std::string> {
        const auto full = fo4::record_full_name(plugin, record);
        if (full.state != fo4::RecordNameState::present) return std::nullopt;
        if (!full.value.localized()) return fo4::text::bytes_to_utf8(full.value.inline_text());
        for (const auto& loaded : plugins_) {
            if (&loaded.plugin != &plugin) continue;
            const auto names = searchNameTables(loaded);
            if (!names) return std::nullopt;
            const auto found = names->find(*full.value.id);
            if (found == names->end() || found->second.empty()) return std::nullopt;
            return found->second;
        }
        return std::nullopt;
    };

    const bool patchLocalized = target != nullptr && target->plugin.header.tes4_flags.is_localized();
    const auto plan = fo4::plan_patch_rules(loadOrder, *rules, host, patchLocalized);
    if (!plan) return std::unexpected(Error{plan.error().code, plan.error().message});

    if (!apply) {
        nlohmann::json rows = nlohmann::json::array();
        for (std::size_t i = 0; i < std::min(plan->changes.size(), rowLimit); ++i) {
            const auto& change = plan->changes[i];
            rows.push_back({{"formKey", change.key.to_string()},
                            {"editorId", change.editor_id},
                            {"signature", change.signature.to_string()},
                            {"plugin", change.plugin},
                            {"rule", change.rule},
                            {"field", change.field},
                            {"oldValue", change.old_value},
                            {"newValue", change.new_value}});
        }
        nlohmann::json skipped = nlohmann::json::array();
        for (std::size_t i = 0; i < std::min(plan->skipped.size(), kShownSkips); ++i) {
            const auto& skip = plan->skipped[i];
            skipped.push_back({{"formKey", skip.key.to_string()},
                               {"editorId", skip.editor_id},
                               {"rule", skip.rule},
                               {"reason", skip.reason}});
        }
        return nlohmann::json{{"dryRun", true},
                              {"recordsMatched", plan->records_matched},
                              {"changeCount", plan->changes.size()},
                              {"unchanged", plan->unchanged},
                              {"skippedCount", plan->skipped.size()},
                              {"truncated", plan->changes.size() > rows.size()},
                              {"rows", std::move(rows)},
                              {"skipped", std::move(skipped)}};
    }

    if (plan->changes.empty()) {
        if (!plan->skipped.empty()) return nlohmann::json("No change was made." + skippedNote(*plan));
        return nlohmann::json("No change: no record matches the rules or every matched value is already as requested.");
    }
    try {
        auto applied = fo4::apply_patch_plan(target->plugin, *plan, host);
        if (applied.failed != 0) {
            std::string message = std::to_string(applied.failed) + " change(s) failed; nothing was staged.";
            for (std::size_t i = 0; i < std::min(applied.errors.size(), kShownErrors); ++i) message += "\n  " + applied.errors[i];
            return std::unexpected(Error{"PatchRulesFailed", std::move(message)});
        }
        if (!applied.plugin) {
            return nlohmann::json("No change: '" + patchName + "' already has these values." + skippedNote(*plan));
        }
        stagePluginMutationLocked(*target, std::move(*applied.plugin));
        return nlohmann::json("Patch rules applied to " + std::to_string(applied.records) + " record(s) in '" + patchName + "' (" +
                              std::to_string(applied.applied) + " change(s), " + std::to_string(applied.inserted) +
                              " new override(s)). SavePlugin to persist." + skippedNote(*plan));
    } catch (const std::exception& error) {
        return std::unexpected(Error{"PatchRulesFailed", error.what()});
    }
}

}
