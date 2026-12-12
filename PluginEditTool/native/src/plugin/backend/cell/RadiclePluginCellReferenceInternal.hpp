#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include <fo4/environment/cell_view.hpp>
#include <fo4/environment/environment.hpp>
#include <fo4/environment/placed.hpp>
#include <fo4/forms/placed_reference.hpp>
#include <fo4/forms/cell_edit.hpp>

namespace fo4ide::plugin::referenceinternal {

std::optional<std::string> referenceEditRefusal(const fo4::env::Environment& env,
                                                const fo4::FormKey& reference,
                                                const fo4::forms::PlacedReferenceEdit& edit);

std::string displayText(std::string_view value);

nlohmann::json scolPartsJson(const fo4::env::BaseObjectInfo& base);

struct ActorFields {
    nlohmann::json parts;
    nlohmann::json pose;
};

// Requires: byNpc lives for one listing, so every reference of an actor shows the same parts and pose.
ActorFields actorFields(const fo4::env::Environment& env,
                        const fo4::env::CellReferenceListing& ref,
                        std::map<fo4::FormKey, ActorFields>& byNpc);

inline nlohmann::json keyListJson(const std::vector<fo4::FormKey>& keys) {
    auto out = nlohmann::json::array();
    for (const auto& key : keys) out.push_back(key.to_string());
    return out;
}

inline nlohmann::json primitiveJson(const std::optional<fo4::env::Primitive>& primitive) {
    if (!primitive) return nullptr;
    return {
        {"type", primitive->type},
        {"bounds", {{"x", primitive->bounds[0]}, {"y", primitive->bounds[1]}, {"z", primitive->bounds[2]}}},
        {"color", primitive->color}
    };
}

inline nlohmann::json splineJson(const std::optional<fo4::env::Spline>& spline) {
    if (!spline) return nullptr;
    return {
        {"slack", spline->slack},
        {"thickness", spline->thickness},
        {"halfExtents", {{"x", spline->half_extents[0]}, {"y", spline->half_extents[1]}, {"z", spline->half_extents[2]}}},
        {"windDetachedEnd", spline->wind_detached_end ? nlohmann::json(*spline->wind_detached_end) : nlohmann::json(nullptr)}
    };
}

}
