#include "../../common/RadiclePluginSupport.hpp"

#include <array>
#include <cstddef>
#include <exception>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <fo4/forms/cell_edit.hpp>

namespace fo4ide::plugin {

namespace {

struct PasteItem {
    std::string formKeyText;
    fo4::FormKey key;
    fo4::forms::PositionRotation transform;
};

std::optional<fo4::forms::PositionRotation> itemTransform(const nlohmann::json& item) {
    std::array<float, 6> values{};
    constexpr std::array<const char*, 6> names{"x", "y", "z", "rx", "ry", "rz"};
    for (std::size_t index = 0; index < names.size(); ++index) {
        const auto found = item.find(names[index]);
        if (found == item.end() || !found->is_number()) return std::nullopt;
        values[index] = found->get<float>();
    }
    return fo4::forms::PositionRotation{
        .x = values[0], .y = values[1], .z = values[2], .rx = values[3], .ry = values[4], .rz = values[5]};
}

std::optional<Error> pasteError(fo4::forms::PasteStatus status, const std::string& formKeyText,
                                const std::string& cellText) {
    using Status = fo4::forms::PasteStatus;
    switch (status) {
        case Status::pasted:
            return std::nullopt;
        case Status::reference_missing:
            return Error{"PlacedReferenceNotFound", "Placed reference is not present: " + formKeyText};
        case Status::reference_deleted:
            return Error{"PlacedReferenceDeleted", "Placed reference is deleted: " + formKeyText};
        case Status::unsupported_signature:
            return Error{"PlacedReferenceUnsupported", formKeyText + " is not a placed reference"};
        case Status::target_cell_missing:
            return Error{"PasteTargetCellMissing", "Target cell is not a live CELL: " + cellText};
        case Status::outside_worldspace:
            return Error{"PastePositionOutsideWorld",
                         "The paste position of " + formKeyText + " is outside every cell of the worldspace"};
    }
    return Error{"PlacedReferencePasteFailed", formKeyText};
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::pastePlacedReferences(const nlohmann::json& arguments) {
    const auto patchName = support::stringArgument(arguments, 0);
    const auto cellText = support::stringArgument(arguments, 1);
    auto items = support::argumentAt(arguments, 2);
    if (items.is_string()) items = nlohmann::json::parse(items.get<std::string>(), nullptr, false);
    const Error missing{
        "PlacedPasteArgumentsMissing",
        "PastePlacedReferences requires a patch plugin, a target CELL FormKey and a non-empty array of "
        "{formKey, x, y, z, rx, ry, rz}"};
    if (patchName.empty() || cellText.empty() || !items.is_array() || items.empty()) {
        return std::unexpected(missing);
    }

    fo4::FormKey cell;
    std::vector<PasteItem> parsed;
    parsed.reserve(items.size());
    try {
        cell = fo4::FormKey::parse(cellText);
        for (const auto& item : items) {
            if (!item.is_object() || !item.contains("formKey") || !item.at("formKey").is_string()) {
                return std::unexpected(missing);
            }
            const auto transform = itemTransform(item);
            if (!transform) return std::unexpected(missing);
            const auto text = item.at("formKey").get<std::string>();
            parsed.push_back(PasteItem{text, fo4::FormKey::parse(text), *transform});
        }
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }

    OpLock lock(*this, OpLock::Mode::Write, {patchName});
    auto* patch = findPlugin(patchName);
    if (patch == nullptr) {
        return std::unexpected(Error{"TargetPluginNotLoaded", "Patch plugin is not loaded yet: " + patchName});
    }
    if (auto guard = writeGuard(*patch); guard.has_value()) return std::unexpected(*guard);

    try {
        CommitScope commit;
        const auto env = borrowedEnvironment();
        auto mutated = patch->plugin;
        nlohmann::json pasted = nlohmann::json::array();
        for (const auto& item : parsed) {
            const auto result = fo4::forms::paste_placed_reference(
                mutated, *env, item.key, {.target_cell = cell, .transform = item.transform});
            if (const auto error = pasteError(result.status, item.formKeyText, cellText)) {
                return std::unexpected(*error);
            }
            pasted.push_back({{"formKey", item.formKeyText}, {"newFormKey", result.new_reference.to_string()}});
        }
        stageCellEditLocked(*patch, std::move(mutated));
        return nlohmann::json(nlohmann::json{
            {"plugin", patchName},
            {"cell", cellText},
            {"pasted", std::move(pasted)}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"PlacedReferencePasteFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
