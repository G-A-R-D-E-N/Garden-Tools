#include "../common/RadiclePluginSupport.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fo4/environment/strings.hpp>
#include <fo4/patch/item_sorter.hpp>
#include <fo4/plugin/writer.hpp>

namespace fo4ide::plugin {

namespace {

constexpr std::size_t kMaxSorterRows = 20000;

std::string trimmed(std::string_view value) {
    std::size_t begin = 0;
    while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin]))) ++begin;
    std::size_t end = value.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) --end;
    return std::string(value.substr(begin, end - begin));
}

std::vector<std::string> splitList(std::string_view value) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= value.size()) {
        const auto comma = value.find(',', start);
        const auto end = comma == std::string_view::npos ? value.size() : comma;
        const auto item = trimmed(value.substr(start, end - start));
        if (!item.empty()) out.push_back(item);
        if (comma == std::string_view::npos) break;
        start = comma + 1;
    }
    return out;
}

class TableLookup final : public fo4::LocalizedStringLookup {
public:
    void add(std::size_t plugin, const std::vector<fo4::env::PluginStringTable>& tables) {
        auto& slot = tables_[plugin];
        for (const auto& table : tables) {
            auto& strings = slot[static_cast<std::size_t>(table.source)];
            for (const auto& entry : table.table.entries) {
                strings.emplace(entry.id, std::string(reinterpret_cast<const char*>(entry.text.data()),
                                                     entry.text.size()));
            }
        }
    }

    std::optional<std::string_view> lookup_field(std::size_t plugin, fo4::Signature record,
                                                 fo4::Signature subrecord,
                                                 std::uint32_t id) const noexcept override {
        const auto found = tables_.find(plugin);
        if (found == tables_.end()) return std::nullopt;
        const auto& strings = found->second[static_cast<std::size_t>(fo4::env::string_source(record, subrecord))];
        const auto text = strings.find(id);
        if (text == strings.end()) return std::nullopt;
        return std::string_view{text->second};
    }

private:
    std::map<std::size_t, std::array<std::unordered_map<std::uint32_t, std::string>, 3>> tables_;
};

nlohmann::json rowJson(const fo4::patch::SorterRow& row) {
    return {
        {"key", row.key.to_string()},
        {"type", row.signature.to_string()},
        {"editorId", row.editor_id},
        {"oldName", row.old_name},
        {"newName", row.new_name},
        {"rule", row.rule_id},
        {"status", std::string(fo4::patch::sorter_row_status_name(row.status))},
        {"reason", row.reason},
    };
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::buildSorterPatch(const nlohmann::json& arguments) {
    const auto patchArg = trimmed(support::stringArgument(arguments, 0));
    auto styleName = trimmed(support::stringArgument(arguments, 1));
    const auto pluginsCsv = support::stringArgument(arguments, 2);
    const auto excludedCsv = support::stringArgument(arguments, 3);
    const auto rulesPath = trimmed(support::stringArgument(arguments, 4));
    bool dryRun = true;
    if (arguments.is_array() && arguments.size() > 6 && !arguments[6].is_null() &&
        !support::tryBoolArgument(arguments, 6, dryRun)) {
        return std::unexpected(Error{"InvalidDryRunFlag", "dry_run must be boolean"});
    }

    if (patchArg.empty()) {
        return std::unexpected(Error{"PatchPluginMissing", "Provide patch_plugin."});
    }
    auto patchName = patchArg;
    const auto patchLower = support::asciiLower(patchName);
    if (!patchLower.ends_with(".esp") && !patchLower.ends_with(".esm") && !patchLower.ends_with(".esl")) {
        patchName += ".esp";
    }
    if (styleName.empty()) styleName = "bracket";
    const auto style = fo4::patch::parse_sorter_style(styleName);
    if (!style) {
        return std::unexpected(Error{"InvalidSorterStyle", "style must be bracket, icon_braces or icon_parens"});
    }
    const auto languageResult = support::stringLanguage(arguments, 5);
    if (!languageResult) return std::unexpected(languageResult.error());
    const auto& language = *languageResult;

    fo4::patch::SorterRules customRules;
    const fo4::patch::SorterRules* rules = &fo4::patch::default_sorter_rules();
    if (!rulesPath.empty()) {
        std::ifstream file(rulesPath, std::ios::binary);
        if (!file) return std::unexpected(Error{"SorterRulesUnreadable", "cannot read " + rulesPath});
        std::ostringstream text;
        text << file.rdbuf();
        try {
            customRules = fo4::patch::parse_sorter_rules(text.str());
        } catch (const std::exception& error) {
            return std::unexpected(Error{"SorterRulesInvalid", error.what()});
        }
        rules = &customRules;
    }

    OpLock lock(*this, dryRun ? OpLock::Mode::Read : OpLock::Mode::Write, {patchName});

    try {
        const auto env = borrowedEnvironment();

        fo4::patch::SorterOptions options;
        options.style = *style;
        options.plugins = splitList(pluginsCsv);
        options.excluded = splitList(excludedCsv);
        std::set<std::string> scope;
        for (const auto& name : options.plugins) scope.insert(support::asciiLower(name));

        TableLookup lookup;
        for (std::size_t index = 0; index < env->plugins().size(); ++index) {
            const auto& info = env->plugins()[index];
            if (!info.localized) continue;
            if (!scope.empty() && scope.count(support::asciiLower(info.key.filename())) == 0) continue;
            auto tables = readStringTables(plugins_[index], language);
            if (tables) lookup.add(index, *tables);
        }
        options.strings = &lookup;

        auto rows = fo4::patch::plan_sorter_rows(*env, *rules, options);

        std::map<std::string, std::size_t> counts;
        std::vector<fo4::patch::SorterRow> planned;
        for (const auto& row : rows) {
            ++counts[std::string(fo4::patch::sorter_row_status_name(row.status))];
            if (row.status == fo4::patch::SorterRowStatus::planned) planned.push_back(row);
        }
        const bool truncated = planned.size() > kMaxSorterRows;
        if (truncated) planned.resize(kMaxSorterRows);

        if (dryRun) {
            nlohmann::json shown = nlohmann::json::array();
            for (const auto& row : rows) {
                const auto status = row.status;
                if (status == fo4::patch::SorterRowStatus::no_name ||
                    status == fo4::patch::SorterRowStatus::already_tagged) continue;
                if (status == fo4::patch::SorterRowStatus::planned && shown.size() >= kMaxSorterRows) continue;
                shown.push_back(rowJson(row));
            }
            nlohmann::json report{
                {"patch", patchName},
                {"style", std::string(fo4::patch::sorter_style_name(*style))},
                {"counts", counts},
                {"truncated", truncated},
                {"rows", std::move(shown)},
            };
            return nlohmann::json(report.dump());
        }

        if (planned.empty()) {
            return nlohmann::json("Nothing to tag: no item name needs a tag with these rules and scope.");
        }

        auto* target = findPlugin(patchName);
        if (target == nullptr) {
            return std::unexpected(Error{"TargetPluginNotLoaded", "Target plugin is not loaded yet: " + patchName});
        }
        if (const auto guard = writeGuard(*target)) return std::unexpected(*guard);

        const bool freshPatch = target->plugin.groups.empty();
        auto built = fo4::patch::build_sorter_patch(*env, planned, target->plugin, &lookup);
        auto patch = freshPatch ? fo4::set_plugin_light_flag(std::move(built.patch), true) : std::move(built.patch);
        stagePluginMutationLocked(*target, std::move(patch));

        std::string result = "Sorter patch " + patchName + ": tagged " + std::to_string(built.written) +
                             " item(s)";
        if (freshPatch) result += ", ESL-flagged";
        if (built.skipped != 0) result += ", " + std::to_string(built.skipped) + " already in the patch";
        if (truncated) result += ", more items remain; run again to tag the rest";
        const auto innr = counts.find("innr_instance");
        if (innr != counts.end()) {
            result += ", " + std::to_string(innr->second) + " instance-named item(s) left alone";
        }
        const auto unresolved = counts.find("localized_unresolved");
        if (unresolved != counts.end()) {
            result += ", " + std::to_string(unresolved->second) + " skipped for missing string tables";
        }
        return nlohmann::json(result + ". Ensure " + patchName + " loads last. SavePlugin to persist.");
    } catch (const std::exception& error) {
        return std::unexpected(Error{"SorterPatchFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
