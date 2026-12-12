#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <cstdint>
#include <exception>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

#include "../../common/RadiclePluginSupport.hpp"
#include "../../journal/RadiclePluginJournalSession.hpp"

#include <fo4ide/plugin/ConditionCodec.hpp>

namespace fo4ide::plugin {

using support::editorId;
using support::joinNames;

namespace {

bool sameSceneConditions(std::span<const fo4::CtdaCondition> before,
                         std::span<const fo4::CtdaCondition> after, bool ignorePadding) {
    if (before.size() != after.size()) return false;
    for (std::size_t i = 0; i < before.size(); ++i) {
        auto left = before[i], right = after[i];
        if (ignorePadding) { left.padding = {}; right.padding = {}; }
        if (fo4::serialize_ctda_condition(left) != fo4::serialize_ctda_condition(right) ||
            left.parameter1_string != right.parameter1_string || left.parameter2_string != right.parameter2_string)
            return false;
    }
    return true;
}

bool paddedSceneRowsPreserved(const nlohmann::json& document, const fo4::Plugin& plugin,
                              std::span<const fo4::CtdaCondition> before) {
    std::vector<bool> used(document.size(), false);
    for (const auto& condition : before) {
        if (std::all_of(condition.padding.begin(), condition.padding.end(),
                        [](std::byte value) { return value == std::byte{0}; })) continue;
        const auto native = describeCondition(condition, plugin)["_native"];
        std::size_t i = 0;
        for (; i < document.size(); ++i) {
            if (!used[i] && document[i].is_object() && document[i].contains("_native") &&
                document[i]["_native"] == native) break;
        }
        if (i == document.size()) return false;
        used[i] = true;
    }
    return true;
}

}

Result<nlohmann::json> RadiclePluginBackend::setConditionsAtPath(
    const nlohmann::json& arguments) {
    const auto pluginName = support::stringArgument(arguments, 0);
    const auto recordId = support::stringArgument(arguments, 1);
    const auto path = support::stringArgument(arguments, 2);
    const auto conditionsJson = support::stringArgument(arguments, 3);
    if (pluginName.empty()) {
        return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    }
    if (recordId.empty()) {
        return std::unexpected(Error{"RecordMissing", "Record FormKey is empty"});
    }
    if (conditionsJson.empty()) {
        return std::unexpected(Error{
            "InvalidConditionsJson",
            "conditions JSON is empty; pass [] to clear"
        });
    }

    OpLock lock(*this, OpLock::Mode::Write, {pluginName});
    auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) {
        return std::unexpected(Error{
            "PluginNotLoaded",
            "Plugin is not loaded: " + pluginName
        });
    }
    if (!isEditable(*loaded)) {
        return std::unexpected(Error{
            "PluginReadOnly",
            "Refusing to edit protected or game-Data plugin: " + loaded->name
        });
    }
    if (!fileUnchangedSinceLoad(*loaded)) {
        return std::unexpected(Error{
            "PluginChangedOnDisk",
            "Plugin was modified on disk after it was loaded; reload it before writing: " +
                loaded->path.string()
        });
    }

    const MasterEnsurer ensureMaster = [this](fo4::Plugin& target, const fo4::PluginKey& owner) {
        support::ensureOwnerMaster(target, owner, plugins_);
    };
    const auto resolveEditorId = [&](std::string_view text)
        -> std::optional<fo4::FormKey> {
        for (const auto& candidate : plugins_) {
            for (const auto* record : fo4::collect_records(candidate.plugin)) {
                const auto id = editorId(*record);
                if (id.empty()) continue;
                std::string lowerId = id;
                std::string lowerText(text);
                std::transform(lowerId.begin(), lowerId.end(), lowerId.begin(),
                               [](unsigned char ch) {
                                   return static_cast<char>(std::tolower(ch));
                               });
                std::transform(lowerText.begin(), lowerText.end(), lowerText.begin(),
                               [](unsigned char ch) {
                                   return static_cast<char>(std::tolower(ch));
                               });
                if (lowerId == lowerText) return record->form_key;
            }
        }
        return std::nullopt;
    };

    nlohmann::json document;
    std::size_t writtenCount = 0;
    try {
        document = nlohmann::json::parse(conditionsJson);
        if (!document.is_array()) {
            return std::unexpected(Error{"InvalidConditionsJson", "Could not parse conditions JSON: expected an array."});
        }
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidConditionsJson", "Could not parse conditions JSON: " + std::string(error.what())});
    }

    fo4::FormKey key;
    try {
        key = fo4::FormKey::parse(recordId);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }

    try {
        auto mutated = loaded->plugin;
        fo4::assign_record_form_keys(mutated);
        const auto* record = fo4::find_record(mutated, key);
        if (record == nullptr) {
            return std::unexpected(Error{
                "RecordNotFound",
                "Record '" + recordId + "' not found in " + pluginName + "."
            });
        }
        const auto scoped =
            fo4::schema::scoped_condition_path(record->header.signature, path);
        if (!scoped.has_value()) {
            return std::unexpected(Error{
                "ConditionPathUnsupported",
                "Native condition editing does not represent path '" + path +
                    "' on " + record->header.signature.to_string() + " records"
            });
        }
        const auto existing = fo4::schema::read_scoped_conditions(
            *record, scoped->descriptor, scoped->container_index, scoped->inner_index);
        auto status = existing.error;
        bool sceneNoOp = false;
        if (existing.ok) {
            std::string failure;
            const auto built = buildConditions(document, mutated, existing.conditions, resolveEditorId, failure, ensureMaster);
            if (!built) return std::unexpected(Error{"InvalidConditionsJson", failure});
            writtenCount = built->size();
            const auto kind = scoped->descriptor.kind;
            const bool sceneScope = kind == fo4::schema::ConditionScopeKind::scene_phase_start ||
                kind == fo4::schema::ConditionScopeKind::scene_phase_completion ||
                kind == fo4::schema::ConditionScopeKind::scene_start_scene_conditions;
            const bool hasMetadata = std::any_of(document.begin(), document.end(), [](const auto& row) {
                return row.is_object() && row.contains("_native");
            });
            sceneNoOp = sceneScope && (sameSceneConditions(existing.conditions, *built, false) ||
                (!hasMetadata && sameSceneConditions(existing.conditions, *built, true)));
            if (sceneNoOp) {
                status = fo4::schema::ScopedConditionStatus::unchanged;
            } else if (sceneScope && !paddedSceneRowsPreserved(document, loaded->plugin, existing.conditions)) {
                status = fo4::schema::ScopedConditionStatus::unrepresentable;
            } else {
                status = fo4::schema::set_record_scoped_conditions(
                    mutated, key, scoped->descriptor, scoped->container_index,
                    std::span<const fo4::CtdaCondition>{*built}, scoped->inner_index);
            }
        }
        if (status == fo4::schema::ScopedConditionStatus::unrepresentable) {
            return std::unexpected(Error{"ConditionPayloadUnsupported", "Condition bytes cannot round-trip in this scope"});
        }
        if (status == fo4::schema::ScopedConditionStatus::container_index_out_of_range) {
            return std::unexpected(Error{
                "ConditionScopeOutOfRange",
                "Container index for '" + path + "' is out of range on record '" +
                    recordId + "'"
            });
        }
        if (status == fo4::schema::ScopedConditionStatus::record_missing ||
            status == fo4::schema::ScopedConditionStatus::record_mismatch) {
            return std::unexpected(Error{
                "RecordNotFound",
                "Record '" + recordId + "' not found in " + pluginName + "."
            });
        }
        if (status == fo4::schema::ScopedConditionStatus::element_not_conditioned) {
            return std::unexpected(Error{
                "ConditionScopeNotConditioned",
                "'" + path + "' addresses an element that carries no conditions on record '" +
                    recordId + "'"
            });
        }
        if (status == fo4::schema::ScopedConditionStatus::alias_structure_invalid) {
            if (scoped->descriptor.record == fo4::Signature::from_string("SCEN")) {
                return std::unexpected(Error{"ConditionSceneMalformed", "Record '" + recordId + "' has malformed scene conditions for path '" + path + "'"});
            }
            return std::unexpected(Error{"ConditionAliasMalformed", "Record '" + recordId + "' has a malformed alias array for path '" + path + "'"});
        }
        if (status == fo4::schema::ScopedConditionStatus::multiple_lists)
            return std::unexpected(Error{"ConditionScopeMultipleLists", "'" + path + "' spans more than one condition list on record '" + recordId + "'"});
        if (!sceneNoOp) stagePluginMutationLocked(*loaded, std::move(mutated));
    } catch (const support::MasterOrderError& error) {
        return std::unexpected(Error{"MasterOrder", error.what()});
    } catch (const std::exception& error) {
        return std::unexpected(Error{"SetConditionsFailed", error.what()});
    }

    auto message = "Set " + std::to_string(writtenCount) +
                   " condition(s) at " + path + " on " + recordId + " in " +
                   pluginName + ". SavePlugin to persist.";
    return nlohmann::json(std::move(message));
}

}
