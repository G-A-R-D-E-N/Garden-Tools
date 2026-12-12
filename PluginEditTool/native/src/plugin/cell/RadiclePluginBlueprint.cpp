#include "../common/RadiclePluginSupport.hpp"

#include <fo4ide/plugin/BaseObjectTypes.hpp>

#include <algorithm>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <fo4/environment/cell_view.hpp>
#include <fo4/environment/environment.hpp>
#include <fo4/forms/settlement_blueprint.hpp>

namespace fo4ide::plugin {

namespace {

constexpr std::size_t k_listed_rows = 500;

std::filesystem::path utf8Path(const std::string& text) {
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

nlohmann::json vectorJson(float x, float y, float z) {
    return {{"x", x}, {"y", y}, {"z", z}};
}

nlohmann::json placementJson(const fo4::forms::BlueprintPlacement& placement) {
    nlohmann::json row{
        {"index", placement.index},
        {"name", placement.name},
        {"baseFormKey", placement.base.to_string()},
        {"cellFormKey", placement.cell.to_string()},
        {"position", vectorJson(placement.transform.x, placement.transform.y, placement.transform.z)},
        {"rotationRadians", vectorJson(placement.transform.rx, placement.transform.ry, placement.transform.rz)},
    };
    if (placement.scale) row["scale"] = *placement.scale;
    return row;
}

nlohmann::json skippedJson(const fo4::forms::BlueprintSkipped& skipped) {
    return {
        {"index", skipped.index},
        {"name", skipped.name},
        {"pluginName", skipped.plugin_name},
        {"formId", skipped.form_id},
        {"reason", std::string(fo4::forms::blueprint_skip_reason_name(skipped.reason))},
    };
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::importSettlementBlueprint(const nlohmann::json& arguments) {
    const auto blueprintPath = support::stringArgument(arguments, 0);
    const auto patchName = support::stringArgument(arguments, 1);
    const auto cellText = support::stringArgument(arguments, 2);
    const bool dryRun = support::boolArgument(arguments, 3, true);
    if (blueprintPath.empty() || (patchName.empty() && !dryRun)) {
        return std::unexpected(Error{"BlueprintArgumentsMissing",
                                     "ImportSettlementBlueprint requires a blueprint path and, to place, a patch plugin"});
    }

    fo4::forms::SettlementBlueprint blueprint;
    try {
        blueprint = fo4::forms::read_settlement_blueprint(utf8Path(blueprintPath));
    } catch (const fo4::forms::BlueprintError& error) {
        return std::unexpected(Error{"BlueprintInvalid", error.what()});
    } catch (const std::exception&) {
        return std::unexpected(Error{"BlueprintInvalid", "Blueprint file could not be read"});
    }

    fo4::forms::BlueprintPlan plan;
    {
        OpLock lock(*this, OpLock::Mode::Read);
        if (!dryRun) {
            const auto* patch = findPlugin(patchName);
            if (patch == nullptr) {
                return std::unexpected(Error{"TargetPluginNotLoaded", "Patch plugin is not loaded yet: " + patchName});
            }
            if (auto guard = writeGuard(*patch); guard.has_value()) return std::unexpected(*guard);
        }
        try {
            const auto env = borrowedEnvironment();
            std::optional<fo4::FormKey> cell;
            if (!cellText.empty()) {
                cell = fo4::env::resolve_cell_id(*env, cellText);
            } else {
                cell = fo4::forms::blueprint_header_cell(*env, blueprint);
            }
            const auto* winner = cell ? env->winner(*cell) : nullptr;
            if (winner == nullptr || winner->record == nullptr ||
                winner->record->header.signature != fo4::Signature::from_string("CELL") ||
                winner->record->header.flags.is_deleted()) {
                return std::unexpected(Error{"BlueprintCellNotFound",
                                             cellText.empty() ? "The blueprint cell is not loaded; choose a cell"
                                                              : "Cell not found: " + cellText});
            }
            plan = fo4::forms::plan_settlement_blueprint(*env, blueprint, *cell, [](std::string_view signature) {
                return placeableBaseTypeName(signature).has_value();
            });
        } catch (const std::exception& error) {
            return std::unexpected(Error{"BlueprintPlanFailed", error.what()});
        }
    }

    std::map<std::string, std::size_t> byReason;
    for (const auto& skipped : plan.skipped) ++byReason[std::string(fo4::forms::blueprint_skip_reason_name(skipped.reason))];

    nlohmann::json report{
        {"dryRun", dryRun},
        {"plugin", patchName},
        {"settlementName", blueprint.settlement_name},
        {"cellFormKey", plan.cell.to_string()},
        {"interior", plan.interior},
        {"itemCount", blueprint.items.size()},
        {"placeCount", plan.placements.size()},
        {"skippedCount", plan.skipped.size()},
        {"skippedByReason", byReason},
        {"connectedObjectsSkipped", plan.connected_objects_skipped},
        {"extraDataSkipped", plan.extra_data_skipped},
        {"placements", nlohmann::json::array()},
        {"skipped", nlohmann::json::array()},
        {"listTruncated", plan.placements.size() > k_listed_rows || plan.skipped.size() > k_listed_rows},
    };
    for (std::size_t index = 0; index < std::min(plan.placements.size(), k_listed_rows); ++index) {
        report["placements"].push_back(placementJson(plan.placements[index]));
    }
    for (std::size_t index = 0; index < std::min(plan.skipped.size(), k_listed_rows); ++index) {
        report["skipped"].push_back(skippedJson(plan.skipped[index]));
    }
    if (dryRun) return nlohmann::json(report.dump());

    if (plan.placements.empty()) {
        return std::unexpected(Error{"BlueprintNothingToPlace", "No blueprint item can be placed; run a dry run to see why"});
    }
    nlohmann::json items = nlohmann::json::array();
    for (const auto& placement : plan.placements) {
        nlohmann::json item{
            {"baseFormKey", placement.base.to_string()},
            {"cell", placement.cell.to_string()},
            {"transform", {{"x", placement.transform.x}, {"y", placement.transform.y}, {"z", placement.transform.z},
                           {"rx", placement.transform.rx}, {"ry", placement.transform.ry}, {"rz", placement.transform.rz}}},
        };
        if (placement.scale) item["scale"] = *placement.scale;
        items.push_back(std::move(item));
    }
    const auto placed = placeReferencesImpl(
        nlohmann::json::array({patchName, plan.cell.to_string(), std::move(items), nlohmann::json::object()}),
        fo4::forms::k_blueprint_item_limit);
    if (!placed) return std::unexpected(placed.error());
    try {
        report["created"] = nlohmann::json::parse(placed->get<std::string>()).at("created").size();
    } catch (const std::exception& error) {
        return std::unexpected(Error{"BlueprintPlaceFailed", error.what()});
    }
    return nlohmann::json(report.dump());
}

}  // namespace fo4ide::plugin
