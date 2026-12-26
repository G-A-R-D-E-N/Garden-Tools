#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/placed.hpp"
#include "fo4/schema/ctda.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>

namespace fo4::papyrus {

// Context for evaluating pure ESM/data CTDA conditions inside the Papyrus VM without host callbacks.
// Any condition requiring live world/alias/package state is marked unevaluable (never silently false).
struct PureCtdaContext {
    const env::Environment* environment{nullptr};
    std::optional<FormKey> subject;
    std::optional<FormKey> target;
    std::optional<FormKey> subjectLocation;
    const std::map<FormKey, float>* globalOverrides{nullptr};
    std::function<std::optional<std::int32_t>(const FormKey& quest)> questStage;
    std::function<std::optional<bool>(const FormKey& quest, std::int32_t stage)> questStageDone;
    std::function<std::optional<bool>(const FormKey& quest)> questRunning;
    std::function<std::optional<bool>(const FormKey& quest)> questCompleted;
};

// Evaluates CTDA rows from ownerRecord against pure ESM data and optional VM session state.
env::ConditionEvaluation evaluatePureConditions(const PureCtdaContext& context,
                                                const env::RecordRef& ownerRecord,
                                                std::span<const CtdaCondition> rows);

}  // namespace fo4::papyrus
