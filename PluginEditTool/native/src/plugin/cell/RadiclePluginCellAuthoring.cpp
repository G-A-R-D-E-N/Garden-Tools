#include "../common/RadiclePluginSupport.hpp"

#include <fo4ide/plugin/BaseObjectTypes.hpp>

#include <array>
#include <cmath>
#include <set>
#include <utility>
#include <string>
#include <vector>

#include <fo4/environment/environment.hpp>
#include <fo4/forms/placed_reference_batch.hpp>
#include <fo4/forms/placed_reference_collection.hpp>
#include <fo4/schema/form_link_mixed.hpp>

namespace fo4ide::plugin {

namespace {

constexpr std::size_t k_preview_sample = 50;

struct ParsedBatch {
    fo4::forms::BatchSelection selection;
    fo4::forms::BatchAction action;
};

Result<fo4::FormKey> batchKey(const nlohmann::json& value, const char* what) {
    if (!value.is_string()) return std::unexpected(Error{"BatchArgumentsInvalid", std::string(what) + " must be a FormKey"});
    return support::formKeyArgument(value.get<std::string>());
}

std::string signatureOf(const fo4::env::Environment& env, const fo4::FormKey& key) {
    const auto* winner = env.winner(key);
    if (winner == nullptr || winner->record == nullptr) return {};
    return winner->record->header.signature.to_string();
}

Result<ParsedBatch> parseBatch(const nlohmann::json& request, bool withAction) {
    if (!request.is_object() || !request.contains("scope") || !request.at("scope").is_string()) {
        return std::unexpected(Error{"BatchArgumentsInvalid", "The batch request needs a scope"});
    }
    ParsedBatch parsed;
    const auto scope = request.at("scope").get<std::string>();
    if (scope == "references") {
        parsed.selection.scope = fo4::forms::BatchScope::references;
        if (!request.contains("references") || !request.at("references").is_array()) {
            return std::unexpected(Error{"BatchArgumentsInvalid", "The references scope needs a references array"});
        }
        for (const auto& item : request.at("references")) {
            auto key = batchKey(item, "references item");
            if (!key) return std::unexpected(key.error());
            parsed.selection.references.push_back(*key);
        }
    } else if (scope == "cell") {
        parsed.selection.scope = fo4::forms::BatchScope::cell;
        auto key = batchKey(request.value("cell", nlohmann::json()), "cell");
        if (!key) return std::unexpected(key.error());
        parsed.selection.cell = *key;
    } else if (scope == "loaded") {
        parsed.selection.scope = fo4::forms::BatchScope::loaded;
    } else {
        return std::unexpected(Error{"BatchArgumentsInvalid", "scope must be references, cell or loaded"});
    }
    if (request.contains("matchBase") && !request.at("matchBase").is_null()) {
        auto key = batchKey(request.at("matchBase"), "matchBase");
        if (!key) return std::unexpected(key.error());
        parsed.selection.match_base = *key;
    }
    if (parsed.selection.scope == fo4::forms::BatchScope::loaded && !parsed.selection.match_base) {
        return std::unexpected(Error{"BatchArgumentsInvalid", "Searching every loaded cell needs a base object to match"});
    }
    if (!withAction) return parsed;

    const auto action = request.contains("action") ? request.at("action") : nlohmann::json();
    if (!action.is_object()) return std::unexpected(Error{"BatchArgumentsInvalid", "The batch request needs an action object"});
    if (action.contains("replaceBase")) {
        auto key = batchKey(action.at("replaceBase"), "replaceBase");
        if (!key) return std::unexpected(key.error());
        parsed.action.replace_base = *key;
    }
    if (action.contains("enableParent")) {
        const auto& parent = action.at("enableParent");
        parsed.action.enable_parent.emplace();
        if (!parent.is_null()) {
            if (!parent.is_object() || !parent.contains("parent")) {
                return std::unexpected(Error{"BatchArgumentsInvalid", "enableParent must be null or {parent, flags}"});
            }
            auto key = batchKey(parent.at("parent"), "enableParent.parent");
            if (!key) return std::unexpected(key.error());
            const auto flags = parent.contains("flags") ? support::integerValue<int>(parent.at("flags")) : std::optional<int>{0};
            if (!flags || *flags < 0 || *flags > 255) {
                return std::unexpected(Error{"BatchArgumentsInvalid", "enableParent flags must be 0-255"});
            }
            parsed.action.enable_parent->emplace(fo4::forms::EnableParentEdit{*key, static_cast<std::uint8_t>(*flags)});
        }
    }
    if (action.contains("layer")) {
        parsed.action.layer.emplace();
        if (!action.at("layer").is_null()) {
            auto key = batchKey(action.at("layer"), "layer");
            if (!key) return std::unexpected(key.error());
            parsed.action.layer->emplace(*key);
        }
    }
    if (action.contains("persistent")) {
        if (!action.at("persistent").is_boolean()) {
            return std::unexpected(Error{"BatchArgumentsInvalid", "persistent must be a boolean"});
        }
        parsed.action.persistent = action.at("persistent").get<bool>();
    }
    const auto& a = parsed.action;
    if (!a.replace_base && !a.enable_parent && !a.layer && !a.persistent) {
        return std::unexpected(Error{"BatchArgumentsInvalid", "The action needs replaceBase, enableParent, layer or persistent"});
    }
    return parsed;
}

std::optional<Error> actionRefusal(const fo4::env::Environment& env, const fo4::forms::BatchAction& action) {
    if (action.replace_base) {
        const auto signature = signatureOf(env, *action.replace_base);
        if (signature.empty()) return Error{"PlacedBaseMissing", "Base object not found: " + action.replace_base->to_string()};
        if (!placeableBaseTypeName(signature)) {
            return Error{"PlacedBaseNotPlaceable", action.replace_base->to_string() + " (" + signature + ") cannot be placed"};
        }
    }
    if (action.layer && action.layer->has_value() && signatureOf(env, **action.layer) != "LAYR") {
        return Error{"BatchLayerInvalid", (*action.layer)->to_string() + " is not a LAYR record"};
    }
    if (action.enable_parent && action.enable_parent->has_value() && (*action.enable_parent)->parent) {
        const auto signature = signatureOf(env, *(*action.enable_parent)->parent);
        if (!fo4::is_placed_reference_signature(fo4::Signature::from_string(signature))) {
            return Error{"BatchParentInvalid", (*action.enable_parent)->parent->to_string() + " is not a placed reference"};
        }
    }
    return std::nullopt;
}

struct ParsedCollection {
    fo4::forms::CollectionKind kind{fo4::forms::CollectionKind::static_collection};
    std::vector<fo4::FormKey> references;
    std::optional<fo4::FormKey> cell;
    std::optional<fo4::FormKey> matchBase;
    std::optional<std::array<float, 3>> pivot;
    fo4::forms::CollectionOptions options;
};

Result<ParsedCollection> parseCollection(const nlohmann::json& request, bool forCreate) {
    if (!request.is_object() || !request.contains("kind") || !request.at("kind").is_string() ||
        !request.contains("references") || !request.at("references").is_array()) {
        return std::unexpected(Error{"CollectionArgumentsInvalid", "The request needs kind and a references array"});
    }
    const bool gathering = request.contains("cell") && !request.at("cell").is_null();
    ParsedCollection parsed;
    const auto kind = request.at("kind").get<std::string>();
    if (kind == "scol") {
        parsed.kind = fo4::forms::CollectionKind::static_collection;
    } else if (kind == "pkin") {
        parsed.kind = fo4::forms::CollectionKind::pack_in;
    } else {
        return std::unexpected(Error{"CollectionArgumentsInvalid", "kind must be scol or pkin"});
    }
    for (const auto& item : request.at("references")) {
        auto key = batchKey(item, "references item");
        if (!key) return std::unexpected(key.error());
        parsed.references.push_back(*key);
    }
    if (gathering) {
        auto cell = batchKey(request.at("cell"), "cell");
        if (!cell) return std::unexpected(cell.error());
        auto base = batchKey(request.value("matchBase", nlohmann::json()), "matchBase");
        if (!base) return std::unexpected(Error{"CollectionArgumentsInvalid", "Gathering a cell's references needs a base to match"});
        parsed.cell = *cell;
        parsed.matchBase = *base;
    }
    if (request.contains("pivot") && !request.at("pivot").is_null()) {
        const auto& pivot = request.at("pivot");
        std::array<float, 3> at{};
        const char* names[] = {"x", "y", "z"};
        for (std::size_t i = 0; i < 3; ++i) {
            if (!pivot.is_object() || !pivot.contains(names[i]) || !pivot.at(names[i]).is_number()) {
                return std::unexpected(Error{"CollectionArgumentsInvalid", "pivot needs numeric x, y and z"});
            }
            at[i] = pivot.at(names[i]).get<float>();
            if (!std::isfinite(at[i])) return std::unexpected(Error{"CollectionArgumentsInvalid", "pivot must be finite"});
        }
        parsed.pivot = at;
    }
    if (forCreate) {
        parsed.options.editor_id = request.value("editorId", std::string());
        if (parsed.options.editor_id.empty()) {
            return std::unexpected(Error{"CollectionArgumentsInvalid", "The collection needs an editor ID"});
        }
        parsed.options.replace_members = request.value("replaceMembers", false);
    }
    return parsed;
}

std::vector<fo4::FormKey> collectionReferences(const fo4::env::Environment& env, const ParsedCollection& parsed) {
    auto references = parsed.references;
    if (parsed.cell) {
        fo4::forms::BatchSelection selection;
        selection.scope = fo4::forms::BatchScope::cell;
        selection.cell = *parsed.cell;
        selection.match_base = parsed.matchBase;
        for (const auto& key : fo4::forms::collect_batch_targets(env, selection).references) references.push_back(key);
    }
    return references;
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::findPlacedBatchTargets(const nlohmann::json& arguments) const {
    auto parsed = parseBatch(support::argumentAt(arguments, 0), false);
    if (!parsed) return std::unexpected(parsed.error());
    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        const auto targets = fo4::forms::collect_batch_targets(*env, parsed->selection);
        nlohmann::json sample = nlohmann::json::array();
        for (std::size_t i = 0; i < targets.references.size() && i < k_preview_sample; ++i) {
            sample.push_back(targets.references[i].to_string());
        }
        return nlohmann::json(nlohmann::json{
            {"matched", targets.references.size()},
            {"cells", targets.cells},
            {"limit", fo4::forms::k_batch_target_limit},
            {"overLimit", targets.references.size() > fo4::forms::k_batch_target_limit},
            {"sample", std::move(sample)},
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"BatchPreviewFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::applyPlacedBatch(const nlohmann::json& arguments) {
    const auto patchName = support::stringArgument(arguments, 0);
    if (patchName.empty()) return std::unexpected(Error{"BatchArgumentsInvalid", "ApplyPlacedBatch requires a patch plugin"});
    auto parsed = parseBatch(support::argumentAt(arguments, 1), true);
    if (!parsed) return std::unexpected(parsed.error());

    OpLock lock(*this, OpLock::Mode::Write, {patchName});
    auto* patch = findPlugin(patchName);
    if (patch == nullptr) {
        return std::unexpected(Error{"TargetPluginNotLoaded", "Patch plugin is not loaded yet: " + patchName});
    }
    if (auto guard = writeGuard(*patch); guard.has_value()) return std::unexpected(*guard);

    try {
        CommitScope commit;
        const auto env = borrowedEnvironment();
        if (const auto refusal = actionRefusal(*env, parsed->action)) return std::unexpected(*refusal);
        const auto targets = fo4::forms::collect_batch_targets(*env, parsed->selection);
        if (targets.references.empty()) {
            return std::unexpected(Error{"BatchNothingMatched", "No placed reference matched the batch"});
        }
        if (targets.references.size() > fo4::forms::k_batch_target_limit) {
            return std::unexpected(Error{"BatchTooLarge", "The batch matches more than " +
                                                              std::to_string(fo4::forms::k_batch_target_limit) +
                                                              " references; narrow it"});
        }
        auto mutated = patch->plugin;
        const auto& action = parsed->action;
        if (action.replace_base) support::ensureOwnerMaster(mutated, action.replace_base->owner(), plugins_);
        if (action.layer && action.layer->has_value()) support::ensureOwnerMaster(mutated, (*action.layer)->owner(), plugins_);
        if (action.enable_parent && action.enable_parent->has_value() && (*action.enable_parent)->parent) {
            support::ensureOwnerMaster(mutated, (*action.enable_parent)->parent->owner(), plugins_);
        }
        const auto result = fo4::forms::apply_placed_batch(mutated, *env, targets.references, action);
        if (result.changed > 0) stageCellEditLocked(*patch, std::move(mutated));
        return nlohmann::json(nlohmann::json{
            {"plugin", patchName},
            {"matched", targets.references.size()},
            {"changed", result.changed},
            {"skipped", result.skipped},
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"BatchApplyFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::planCollection(const nlohmann::json& arguments) const {
    auto parsed = parseCollection(support::argumentAt(arguments, 0), false);
    if (!parsed) return std::unexpected(parsed.error());
    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        const auto plan = fo4::forms::plan_collection(*env, parsed->kind, collectionReferences(*env, *parsed), parsed->pivot);
        nlohmann::json members = nlohmann::json::array();
        for (const auto& member : plan.members) {
            members.push_back({{"reference", member.reference.to_string()}, {"base", member.base.to_string()},
                               {"baseType", member.base_type}});
        }
        return nlohmann::json(nlohmann::json{
            {"cell", plan.members.empty() ? std::string() : plan.cell.to_string()},
            {"pivot", {{"x", plan.pivot[0]}, {"y", plan.pivot[1]}, {"z", plan.pivot[2]}}},
            {"members", std::move(members)},
            {"refused", plan.refused},
            {"skipped", plan.skipped},
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CollectionPlanFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::createCollection(const nlohmann::json& arguments) {
    const auto patchName = support::stringArgument(arguments, 0);
    if (patchName.empty()) return std::unexpected(Error{"CollectionArgumentsInvalid", "CreateCollection requires a patch plugin"});
    auto parsed = parseCollection(support::argumentAt(arguments, 1), true);
    if (!parsed) return std::unexpected(parsed.error());

    OpLock lock(*this, OpLock::Mode::Write, {patchName});
    auto* patch = findPlugin(patchName);
    if (patch == nullptr) {
        return std::unexpected(Error{"TargetPluginNotLoaded", "Patch plugin is not loaded yet: " + patchName});
    }
    if (auto guard = writeGuard(*patch); guard.has_value()) return std::unexpected(*guard);

    try {
        CommitScope commit;
        const auto env = borrowedEnvironment();
        const auto plan = fo4::forms::plan_collection(*env, parsed->kind, collectionReferences(*env, *parsed), parsed->pivot);
        if (!plan.refused.empty()) return std::unexpected(Error{"CollectionMemberRefused", plan.refused.front()});
        if (plan.members.empty()) return std::unexpected(Error{"CollectionEmpty", "No usable placed reference was chosen"});
        auto mutated = patch->plugin;
        for (const auto& member : plan.members) support::ensureOwnerMaster(mutated, member.base.owner(), plugins_);
        const auto result = fo4::forms::apply_collection(mutated, *env, plan, parsed->options);
        stageCellEditLocked(*patch, std::move(mutated));
        return nlohmann::json(nlohmann::json{
            {"plugin", patchName},
            {"record", result.record.to_string()},
            {"cell", result.pack_in_cell ? result.pack_in_cell->to_string() : std::string()},
            {"replacement", result.replacement ? result.replacement->to_string() : std::string()},
            {"members", result.members},
            {"skipped", result.skipped},
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CollectionCreateFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
