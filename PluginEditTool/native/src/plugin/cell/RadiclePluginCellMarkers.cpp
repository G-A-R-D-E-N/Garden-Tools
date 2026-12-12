#include "../common/RadiclePluginSupport.hpp"

#include <fo4ide/plugin/BaseObjectTypes.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include <fo4/environment/environment.hpp>
#include <fo4/forms/placed_reference_authoring.hpp>
#include <fo4/forms/placed_reference_workshop.hpp>

namespace fo4ide::plugin {

namespace {

constexpr const char* k_primitive_keyword = "WorkshopLinkedPrimitive";
constexpr const char* k_default_primitive_base = "DefaultEmptyTrigger";
constexpr std::array<const char*, 4> k_recommended_keywords{"WorkshopLinkCenter", "WorkshopLinkSpawn",
                                                           "WorkshopLinkSandbox", "WorkshopLinkContainer"};

Result<fo4::FormKey> keyOf(const nlohmann::json& value, const char* what) {
    if (!value.is_string()) return std::unexpected(Error{"AuthoringArgumentsInvalid", std::string(what) + " must be a FormKey"});
    return support::formKeyArgument(value.get<std::string>());
}

Result<std::optional<fo4::FormKey>> optionalKey(const nlohmann::json& object, const char* name) {
    if (!object.is_object() || !object.contains(name) || object.at(name).is_null()) return std::optional<fo4::FormKey>{};
    auto key = keyOf(object.at(name), name);
    if (!key) return std::unexpected(key.error());
    return std::optional<fo4::FormKey>{*key};
}

std::optional<float> numberOf(const nlohmann::json& object, const char* name) {
    if (!object.is_object() || !object.contains(name) || !object.at(name).is_number()) return std::nullopt;
    const auto value = object.at(name).get<float>();
    return std::isfinite(value) ? std::optional<float>{value} : std::nullopt;
}

std::optional<std::array<float, 3>> triple(const nlohmann::json& object, const char* name) {
    if (!object.is_object() || !object.contains(name)) return std::nullopt;
    const auto& value = object.at(name);
    const auto x = numberOf(value, "x");
    const auto y = numberOf(value, "y");
    const auto z = numberOf(value, "z");
    if (!x || !y || !z) return std::nullopt;
    return std::array<float, 3>{*x, *y, *z};
}

std::optional<fo4::FormKey> byEditorId(const fo4::env::Environment& env, const char* editorId, const char* signature) {
    const auto* found = env.find_by_editor_id(editorId, fo4::Signature::from_string(signature));
    if (found == nullptr || found->record == nullptr) return std::nullopt;
    return found->record->form_key;
}

std::string signatureOf(const fo4::env::Environment& env, const fo4::FormKey& key) {
    const auto* winner = env.winner(key);
    return winner == nullptr || winner->record == nullptr ? std::string() : winner->record->header.signature.to_string();
}

struct MarkerKind {
    const char* name;
    fo4::forms::AuthoredKind kind;
    const char* markerId;
};

constexpr std::array<MarkerKind, 5> k_kinds{{
    {"room", fo4::forms::AuthoredKind::room, "RoomMarker"},
    {"portal", fo4::forms::AuthoredKind::portal, "PortalMarker"},
    {"occlusionPlane", fo4::forms::AuthoredKind::occlusion_plane, "PlaneMarker"},
    {"multibound", fo4::forms::AuthoredKind::multibound, "MultiBoundMarker"},
    {"primitive", fo4::forms::AuthoredKind::primitive, nullptr},
}};

Result<fo4::forms::AuthoredSpec> parseAuthored(const fo4::env::Environment& env, const nlohmann::json& request) {
    if (!request.is_object() || !request.contains("kind") || !request.at("kind").is_string()) {
        return std::unexpected(Error{"AuthoringArgumentsInvalid", "The request needs a kind"});
    }
    const auto name = request.at("kind").get<std::string>();
    const MarkerKind* kind = nullptr;
    for (const auto& candidate : k_kinds) {
        if (name == candidate.name) kind = &candidate;
    }
    if (kind == nullptr) return std::unexpected(Error{"AuthoringArgumentsInvalid", "Unknown kind: " + name});

    fo4::forms::AuthoredSpec spec;
    spec.kind = kind->kind;
    auto cell = keyOf(request.value("cell", nlohmann::json()), "cell");
    if (!cell) return std::unexpected(cell.error());
    spec.cell = *cell;
    const auto cellSignature = signatureOf(env, spec.cell);
    if (cellSignature != "CELL") return std::unexpected(Error{"PlacedCellNotFound", "Cell not found: " + spec.cell.to_string()});

    const auto transform = request.contains("transform") ? request.at("transform") : nlohmann::json();
    const auto x = numberOf(transform, "x");
    const auto y = numberOf(transform, "y");
    const auto z = numberOf(transform, "z");
    if (!x || !y || !z) return std::unexpected(Error{"AuthoringArgumentsInvalid", "transform needs numeric x, y and z"});
    spec.transform = fo4::forms::PositionRotation{*x, *y, *z, numberOf(transform, "rx").value_or(0.0f),
                                                  numberOf(transform, "ry").value_or(0.0f), numberOf(transform, "rz").value_or(0.0f)};
    if (const auto size = triple(request, "size")) spec.size = *size;
    if (request.contains("color") && request.at("color").is_array() && request.at("color").size() == 4) {
        for (std::size_t i = 0; i < 4; ++i) {
            const auto& item = request.at("color")[i];
            if (!item.is_number()) return std::unexpected(Error{"AuthoringArgumentsInvalid", "color must be four numbers"});
            spec.color[i] = item.get<float>();
        }
    }
    spec.primitive_type = static_cast<std::uint32_t>(request.value("primitiveType", 1));
    spec.width = numberOf(request, "width").value_or(0.0f);
    spec.height = numberOf(request, "height").value_or(0.0f);
    spec.editor_id = request.value("editorId", std::string());

    auto explicitBase = optionalKey(request, "base");
    if (!explicitBase) return std::unexpected(explicitBase.error());
    std::optional<fo4::FormKey> base = *explicitBase;
    if (!base) {
        const char* wanted = kind->markerId != nullptr ? kind->markerId : k_default_primitive_base;
        base = byEditorId(env, wanted, kind->markerId != nullptr ? "STAT" : "ACTI");
        if (!base && kind->markerId != nullptr) base = byEditorId(env, wanted, "MSTT");
        if (!base) {
            return std::unexpected(Error{"AuthoringBaseMissing", std::string("No base was chosen and ") + wanted +
                                                                     " is not in the load order"});
        }
    }
    spec.base = *base;
    if (spec.kind == fo4::forms::AuthoredKind::primitive && signatureOf(env, spec.base) != "ACTI") {
        return std::unexpected(Error{"AuthoringBaseInvalid", "A primitive needs an ACTI base: " + spec.base.to_string()});
    }
    if (spec.kind == fo4::forms::AuthoredKind::portal) {
        auto a = keyOf(request.value("roomA", nlohmann::json()), "roomA");
        auto b = keyOf(request.value("roomB", nlohmann::json()), "roomB");
        if (!a) return std::unexpected(a.error());
        if (!b) return std::unexpected(b.error());
        spec.room_a = *a;
        spec.room_b = *b;
    }
    return spec;
}

nlohmann::json issuesJson(const fo4::forms::WorkshopReport& report) {
    nlohmann::json issues = nlohmann::json::array();
    for (const auto& issue : report.issues) {
        issues.push_back({{"code", issue.code}, {"message", issue.message}, {"fixable", issue.fixable}, {"fixed", issue.fixed}});
    }
    return issues;
}

struct WorkshopContext {
    fo4::forms::WorkshopSetup setup;
    nlohmann::json keywords = nlohmann::json::array();
};

Result<WorkshopContext> parseWorkshop(const fo4::env::Environment& env, const nlohmann::json& request) {
    WorkshopContext context;
    auto workbench = keyOf(request.value("workbench", nlohmann::json()), "workbench");
    if (!workbench) return std::unexpected(workbench.error());
    context.setup.workbench = *workbench;
    const auto keyword = byEditorId(env, k_primitive_keyword, "KYWD");
    context.keywords.push_back({{"name", k_primitive_keyword}, {"required", true}, {"found", keyword.has_value()}});
    if (!keyword) {
        return std::unexpected(Error{"WorkshopKeywordMissing", std::string("The required keyword ") + k_primitive_keyword +
                                                                    " is not in the load order"});
    }
    context.setup.primitive_keyword = *keyword;
    for (const auto* name : k_recommended_keywords) {
        context.keywords.push_back({{"name", name}, {"required", false}, {"found", byEditorId(env, name, "KYWD").has_value()}});
    }
    auto primitive = optionalKey(request, "primitive");
    auto location = optionalKey(request, "location");
    auto base = optionalKey(request, "primitiveBase");
    if (!primitive) return std::unexpected(primitive.error());
    if (!location) return std::unexpected(location.error());
    if (!base) return std::unexpected(base.error());
    context.setup.primitive = *primitive;
    context.setup.location = *location;
    context.setup.primitive_base = *base ? *base : byEditorId(env, k_default_primitive_base, "ACTI");
    if (const auto size = triple(request, "size")) context.setup.primitive_size = *size;
    if (context.setup.location && signatureOf(env, *context.setup.location) != "LCTN") {
        return std::unexpected(Error{"WorkshopLocationInvalid", context.setup.location->to_string() + " is not a LCTN record"});
    }
    return context;
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::createAuthoredReference(const nlohmann::json& arguments) {
    const auto patchName = support::stringArgument(arguments, 0);
    if (patchName.empty()) return std::unexpected(Error{"AuthoringArgumentsInvalid", "CreateAuthoredReference requires a patch plugin"});
    OpLock lock(*this, OpLock::Mode::Write, {patchName});
    auto* patch = findPlugin(patchName);
    if (patch == nullptr) {
        return std::unexpected(Error{"TargetPluginNotLoaded", "Patch plugin is not loaded yet: " + patchName});
    }
    if (auto guard = writeGuard(*patch); guard.has_value()) return std::unexpected(*guard);
    try {
        CommitScope commit;
        const auto env = borrowedEnvironment();
        auto request = support::argumentAt(arguments, 1);
        const bool box = request.is_object() && request.value("kind", std::string()) == "occlusionBox";
        if (box) request["kind"] = "occlusionPlane";
        auto spec = parseAuthored(*env, request);
        if (!spec) return std::unexpected(spec.error());
        auto mutated = patch->plugin;
        support::ensureOwnerMaster(mutated, spec->base.owner(), plugins_);
        if (box) {
            const auto keys = fo4::forms::create_occlusion_box(mutated, *env, {spec->cell, spec->base, spec->transform, spec->size});
            stageCellEditLocked(*patch, std::move(mutated));
            nlohmann::json references = nlohmann::json::array();
            for (const auto& key : keys) references.push_back(key.to_string());
            return nlohmann::json(nlohmann::json{{"plugin", patchName}, {"reference", keys.front().to_string()},
                                                 {"base", spec->base.to_string()}, {"references", std::move(references)}}.dump());
        }
        if (spec->kind == fo4::forms::AuthoredKind::portal) {
            support::ensureOwnerMaster(mutated, spec->room_a.owner(), plugins_);
            support::ensureOwnerMaster(mutated, spec->room_b.owner(), plugins_);
        }
        const auto key = fo4::forms::create_authored_reference(mutated, *env, *spec);
        stageCellEditLocked(*patch, std::move(mutated));
        return nlohmann::json(nlohmann::json{{"plugin", patchName}, {"reference", key.to_string()}, {"base", spec->base.to_string()}}.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"AuthoringCreateFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::applyMultibound(const nlohmann::json& arguments) {
    const auto patchName = support::stringArgument(arguments, 0);
    const auto request = support::argumentAt(arguments, 1);
    if (patchName.empty() || !request.is_object() || !request.contains("references") || !request.at("references").is_array()) {
        return std::unexpected(Error{"AuthoringArgumentsInvalid", "ApplyMultibound requires a patch plugin and a references array"});
    }
    auto multibound = optionalKey(request, "multibound");
    if (!multibound) return std::unexpected(multibound.error());
    std::vector<fo4::FormKey> references;
    for (const auto& item : request.at("references")) {
        auto key = keyOf(item, "references item");
        if (!key) return std::unexpected(key.error());
        references.push_back(*key);
    }
    if (references.empty() || references.size() > 2000) {
        return std::unexpected(Error{"AuthoringArgumentsInvalid", "Choose between 1 and 2000 references"});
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
        if (*multibound) support::ensureOwnerMaster(mutated, (*multibound)->owner(), plugins_);
        const auto result = fo4::forms::assign_multibound(mutated, *env, *multibound, references);
        if (result.changed > 0) stageCellEditLocked(*patch, std::move(mutated));
        return nlohmann::json(nlohmann::json{{"plugin", patchName}, {"changed", result.changed}, {"skipped", result.skipped}}.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"AuthoringAssignFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::validateWorkshopSetup(const nlohmann::json& arguments) const {
    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        auto context = parseWorkshop(*env, support::argumentAt(arguments, 0));
        if (!context) return std::unexpected(context.error());
        const auto report = fo4::forms::validate_workshop_setup(*env, context->setup);
        return nlohmann::json(nlohmann::json{
            {"issues", issuesJson(report)},
            {"keywords", context->keywords},
            {"linkedPrimitive", report.linked_primitive ? report.linked_primitive->to_string() : std::string()},
            {"location", report.location ? report.location->to_string() : std::string()},
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"WorkshopValidateFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::applyWorkshopSetup(const nlohmann::json& arguments) {
    const auto patchName = support::stringArgument(arguments, 0);
    if (patchName.empty()) return std::unexpected(Error{"AuthoringArgumentsInvalid", "ApplyWorkshopSetup requires a patch plugin"});
    OpLock lock(*this, OpLock::Mode::Write, {patchName});
    auto* patch = findPlugin(patchName);
    if (patch == nullptr) {
        return std::unexpected(Error{"TargetPluginNotLoaded", "Patch plugin is not loaded yet: " + patchName});
    }
    if (auto guard = writeGuard(*patch); guard.has_value()) return std::unexpected(*guard);
    try {
        CommitScope commit;
        const auto env = borrowedEnvironment();
        auto context = parseWorkshop(*env, support::argumentAt(arguments, 1));
        if (!context) return std::unexpected(context.error());
        auto mutated = patch->plugin;
        const auto& setup = context->setup;
        support::ensureOwnerMaster(mutated, setup.primitive_keyword.owner(), plugins_);
        if (setup.primitive) support::ensureOwnerMaster(mutated, setup.primitive->owner(), plugins_);
        if (setup.location) support::ensureOwnerMaster(mutated, setup.location->owner(), plugins_);
        if (setup.primitive_base) support::ensureOwnerMaster(mutated, setup.primitive_base->owner(), plugins_);
        const auto report = fo4::forms::apply_workshop_setup(mutated, *env, setup);
        const bool changed = std::any_of(report.issues.begin(), report.issues.end(), [](const auto& issue) { return issue.fixed; });
        if (changed) stageCellEditLocked(*patch, std::move(mutated));
        return nlohmann::json(nlohmann::json{
            {"plugin", patchName},
            {"issues", issuesJson(report)},
            {"keywords", context->keywords},
            {"changed", changed},
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"WorkshopApplyFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
