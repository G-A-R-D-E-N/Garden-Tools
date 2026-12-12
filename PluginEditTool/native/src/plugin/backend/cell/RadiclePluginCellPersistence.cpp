#include "../../common/RadiclePluginSupport.hpp"

#include <cstddef>
#include <exception>
#include <string>
#include <utility>
#include <vector>

#include <fo4/forms/cell_edit.hpp>

namespace fo4ide::plugin {

namespace {

std::optional<Error> persistenceError(const fo4::forms::PersistenceResult& result, const std::string& formKeyText) {
    using Status = fo4::forms::PersistenceStatus;
    switch (result.status) {
        case Status::changed:
        case Status::unchanged:
            return std::nullopt;
        case Status::reference_missing:
            return Error{"PlacedReferenceNotFound",
                         result.message.empty() ? "Placed reference is not present: " + formKeyText : result.message};
        case Status::reference_deleted:
            return Error{"PlacedReferenceDeleted", "Placed reference is deleted: " + formKeyText};
        case Status::not_a_placed_reference:
            return Error{"PlacedReferenceUnsupported", formKeyText + " is not a placed reference"};
        case Status::target_cell_missing:
            return Error{"PlacedReferenceTargetCellMissing",
                         "No exterior cell could be found or created to hold " + formKeyText};
    }
    return Error{"PlacedPersistenceFailed", formKeyText};
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::setPlacedReferencesPersistent(const nlohmann::json& arguments) {
    const auto keysArgument = support::argumentAt(arguments, 0);
    const auto patchName = support::stringArgument(arguments, 1);
    bool persistent = false;
    std::vector<std::string> keyTexts;
    if (keysArgument.is_string()) {
        keyTexts.push_back(keysArgument.get<std::string>());
    } else if (keysArgument.is_array()) {
        for (const auto& item : keysArgument) {
            if (item.is_string()) keyTexts.push_back(item.get<std::string>());
        }
        if (keyTexts.size() != keysArgument.size()) keyTexts.clear();
    }
    if (keyTexts.empty() || patchName.empty() || !support::tryBoolArgument(arguments, 2, persistent)) {
        return std::unexpected(Error{
            "PlacedPersistenceArgumentsMissing",
            "SetPlacedReferencesPersistent requires a FormKey or an array of FormKeys, a patch plugin and a persistent boolean"
        });
    }

    std::vector<fo4::FormKey> keys;
    keys.reserve(keyTexts.size());
    try {
        for (const auto& text : keyTexts) keys.push_back(fo4::FormKey::parse(text));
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
        std::size_t changed = 0;
        std::size_t unchanged = 0;
        for (std::size_t index = 0; index < keys.size(); ++index) {
            const auto result = fo4::forms::set_placed_reference_persistent(mutated, *env, keys[index], persistent);
            if (const auto error = persistenceError(result, keyTexts[index])) return std::unexpected(*error);
            if (result.status == fo4::forms::PersistenceStatus::changed) ++changed;
            else ++unchanged;
        }
        if (changed > 0) stageCellEditLocked(*patch, std::move(mutated));
        return nlohmann::json(nlohmann::json{
            {"plugin", patchName},
            {"persistent", persistent},
            {"changed", changed},
            {"unchanged", unchanged}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"PlacedPersistenceFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
