#include "fo4/papyrus/value.hpp"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <utility>
#include "fo4/papyrus/runtime.hpp"
#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

// --- Merged from vm/value.cpp ---
namespace fo4::papyrus {
namespace {

constexpr float kFloatEpsilon = 9.999995e-05F;
constexpr float kFloatBoolFloor = 9.9999997e-06F;

}

Value noneValue() { return Value{}; }

Value stringValue(std::string text) {
    Value value;
    value.type = ValueType::String;
    value.str = std::move(text);
    return value;
}

Value integerValue(std::int32_t number) {
    Value value;
    value.type = ValueType::Integer;
    value.integer = number;
    return value;
}

Value floatValue(float number) {
    Value value;
    value.type = ValueType::Float;
    value.real = number;
    return value;
}

Value boolValue(bool flag) {
    Value value;
    value.type = ValueType::Bool;
    value.boolean = flag;
    return value;
}

Value objectValue(std::uint64_t handle, std::string type, std::string state) {
    Value value;
    value.type = ValueType::Object;
    value.object = std::make_shared<ObjectRef>();
    value.object->handle = handle;
    value.object->type = std::move(type);
    value.object->state = std::move(state);
    return value;
}

Value arrayValue(std::shared_ptr<Array> array) {
    Value value;
    value.type = ValueType::Array;
    value.array = std::move(array);
    return value;
}

Value structValue(std::shared_ptr<Struct> structure) {
    Value value;
    value.type = ValueType::Struct;
    value.structure = std::move(structure);
    return value;
}

bool isNoneLike(const Value& value) {
    if (value.type == ValueType::None) return true;
    if (value.type == ValueType::Object) return value.object == nullptr;
    if (value.type == ValueType::Array) return value.array == nullptr;
    if (value.type == ValueType::Struct) return value.structure == nullptr;
    return false;
}

std::string lowerAscii(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (const char ch : text) {
        out.push_back(ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch);
    }
    return out;
}

bool sameName(const std::string& left, const std::string& right) {
    if (left.size() != right.size()) return false;
    for (std::size_t i = 0; i < left.size(); ++i) {
        const char a = left[i] >= 'A' && left[i] <= 'Z' ? static_cast<char>(left[i] - 'A' + 'a') : left[i];
        const char b = right[i] >= 'A' && right[i] <= 'Z' ? static_cast<char>(right[i] - 'A' + 'a') : right[i];
        if (a != b) return false;
    }
    return true;
}

std::string typeName(ValueType type) {
    switch (type) {
        case ValueType::None:
            return "None";
        case ValueType::String:
            return "String";
        case ValueType::Integer:
            return "Int";
        case ValueType::Float:
            return "Float";
        case ValueType::Bool:
            return "Bool";
        case ValueType::Object:
            return "Object";
        case ValueType::Array:
            return "Array";
        case ValueType::Struct:
            return "Struct";
    }
    return "None";
}

bool isArrayTypeName(const std::string& declaredType) {
    return declaredType.size() >= 2 && declaredType.compare(declaredType.size() - 2, 2, "[]") == 0;
}

std::string arrayElementTypeName(const std::string& declaredType) {
    if (!isArrayTypeName(declaredType)) return declaredType;
    return declaredType.substr(0, declaredType.size() - 2);
}

ValueType declaredValueType(const std::string& declaredType) {
    if (isArrayTypeName(declaredType)) return ValueType::Array;
    const std::string folded = lowerAscii(declaredType);
    if (folded == "int") return ValueType::Integer;
    if (folded == "float") return ValueType::Float;
    if (folded == "bool") return ValueType::Bool;
    if (folded == "string") return ValueType::String;
    if (folded == "var" || folded == "none" || folded.empty()) return ValueType::None;
    return ValueType::Object;
}

Value defaultValueFor(const std::string& declaredType) {
    switch (declaredValueType(declaredType)) {
        case ValueType::String:
            return stringValue(std::string());
        case ValueType::Integer:
            return integerValue(0);
        case ValueType::Float:
            return floatValue(0.0F);
        case ValueType::Bool:
            return boolValue(false);
        case ValueType::Array:
            return arrayValue(nullptr);
        case ValueType::Struct:
            return structValue(nullptr);
        case ValueType::Object:
        case ValueType::None:
            return noneValue();
    }
    return noneValue();
}

bool equalFloats(float left, float right) {
    const float difference = left - right;
    const float magnitude = difference < 0.0F ? -difference : difference;
    return magnitude <= kFloatEpsilon;
}

void parseInteger(const std::string& text, std::int32_t& out) {
    std::size_t index = 0;
    while (index < text.size() && (text[index] == ' ' || text[index] == '\t' || text[index] == '\n' ||
                                   text[index] == '\r' || text[index] == '\f' || text[index] == '\v')) {
        ++index;
    }
    bool negative = false;
    if (index < text.size() && (text[index] == '+' || text[index] == '-')) {
        negative = text[index] == '-';
        ++index;
    }
    std::uint64_t accumulated = 0;
    std::size_t digits = 0;
    while (index < text.size() && text[index] >= '0' && text[index] <= '9') {
        accumulated = accumulated * 10u + static_cast<std::uint64_t>(text[index] - '0');
        ++index;
        ++digits;
    }
    if (digits == 0) {
        out = 0;
        return;
    }
    const auto wrapped = static_cast<std::uint32_t>(accumulated);
    const auto bits = negative ? static_cast<std::uint32_t>(0u - wrapped) : wrapped;
    out = static_cast<std::int32_t>(bits);
}

void parseFloat(const std::string& text, float& out) {
    out = std::strtof(text.c_str(), nullptr);
}

bool castScalar(const Value& source, ValueType target, Value& out) {
    switch (target) {
        case ValueType::Integer:
            switch (source.type) {
                case ValueType::Integer:
                    out = source;
                    return true;
                case ValueType::Float: {
                    const float number = source.real;
                    if (number != number || number == std::numeric_limits<float>::infinity() ||
                        number == -std::numeric_limits<float>::infinity() ||
                        number >= 2147483648.0F || number < -2147483648.0F) {
                        out = integerValue(std::numeric_limits<std::int32_t>::min());
                        return true;
                    }
                    out = integerValue(static_cast<std::int32_t>(number));
                    return true;
                }
                case ValueType::Bool:
                    out = integerValue(source.boolean ? 1 : 0);
                    return true;
                case ValueType::String: {
                    std::int32_t number = 0;
                    parseInteger(source.str, number);
                    out = integerValue(number);
                    return true;
                }
                default:
                    return false;
            }
        case ValueType::Float:
            switch (source.type) {
                case ValueType::Float:
                    out = source;
                    return true;
                case ValueType::Integer:
                    out = floatValue(static_cast<float>(source.integer));
                    return true;
                case ValueType::Bool:
                    out = floatValue(source.boolean ? 1.0F : 0.0F);
                    return true;
                case ValueType::String: {
                    float number = 0.0F;
                    parseFloat(source.str, number);
                    out = floatValue(number);
                    return true;
                }
                default:
                    return false;
            }
        case ValueType::Bool:
            switch (source.type) {
                case ValueType::Bool:
                    out = source;
                    return true;
                case ValueType::Integer:
                    out = boolValue(source.integer != 0);
                    return true;
                case ValueType::Float: {
                    const float magnitude = source.real < 0.0F ? -source.real : source.real;
                    out = boolValue(!(magnitude <= kFloatBoolFloor));
                    return true;
                }
                case ValueType::String:
                    return false;
                default:
                    return false;
            }
        case ValueType::String: {
            switch (source.type) {
                case ValueType::String:
                    out = source;
                    return true;
                case ValueType::Integer:
                    out = stringValue(std::to_string(source.integer));
                    return true;
                case ValueType::Float: {
                    char buffer[64];
                    std::snprintf(buffer, sizeof(buffer), "%f", static_cast<double>(source.real));
                    out = stringValue(std::string(buffer));
                    return true;
                }
                case ValueType::Bool:
                    out = stringValue(source.boolean ? "True" : "False");
                    return true;
                default:
                    return false;
            }
        }
        default:
            return false;
    }
}

std::string valueToString(const Value& value) {
    switch (value.type) {
        case ValueType::None:
            return "None";
        case ValueType::String:
            return value.str;
        case ValueType::Integer:
            return std::to_string(value.integer);
        case ValueType::Float: {
            char buffer[64];
            std::snprintf(buffer, sizeof(buffer), "%f", static_cast<double>(value.real));
            return std::string(buffer);
        }
        case ValueType::Bool:
            return value.boolean ? "True" : "False";
        case ValueType::Object:
            return value.object == nullptr ? "None" : "[Object]";
        case ValueType::Array: {
            if (value.array == nullptr) return "[]";
            std::string text = "[";
            for (std::size_t i = 0; i < value.array->elements.size(); ++i) {
                if (i > 0) text += ", ";
                const Value& element = value.array->elements[i];
                if (element.type == ValueType::String) {
                    text += "\"" + element.str + "\"";
                } else {
                    text += valueToString(element);
                }
            }
            text += "]";
            return text;
        }
        case ValueType::Struct:
            return value.structure == nullptr ? "None" : "[Struct]";
    }
    return "None";
}

namespace {

constexpr int kMaxEqualDepth = 32;
constexpr int kMaxEqualStructVisits = 4096;

bool equalValuesWithin(const Value& left, const Value& right, int depth, int& budget) {
    if (depth > kMaxEqualDepth) return false;
    const bool leftNone = isNoneLike(left);
    const bool rightNone = isNoneLike(right);
    if (leftNone || rightNone) return leftNone && rightNone;

    if (left.type == ValueType::Integer && right.type == ValueType::Float) {
        return equalFloats(static_cast<float>(left.integer), right.real);
    }
    if (left.type == ValueType::Float && right.type == ValueType::Integer) {
        return equalFloats(left.real, static_cast<float>(right.integer));
    }
    if (left.type != right.type) return false;

    switch (left.type) {
        case ValueType::Integer:
            return left.integer == right.integer;
        case ValueType::Float:
            return equalFloats(left.real, right.real);
        case ValueType::Bool:
            return left.boolean == right.boolean;
        case ValueType::String:
            return lowerAscii(left.str) == lowerAscii(right.str);
        case ValueType::Object:
            return left.object->handle == right.object->handle &&
                   sameName(left.object->type, right.object->type);
        case ValueType::Array:
            if (left.array->elements.size() != right.array->elements.size()) return false;
            for (std::size_t i = 0; i < left.array->elements.size(); ++i) {
                if (!equalValuesWithin(left.array->elements[i], right.array->elements[i],
                                       depth + 1, budget)) {
                    return false;
                }
            }
            return true;
        case ValueType::Struct: {
            if (left.structure == right.structure) return true;
            if (!sameName(left.structure->typeName, right.structure->typeName)) return false;
            if (left.structure->members.size() != right.structure->members.size()) return false;
            if (--budget < 0) return false;
            for (const auto& entry : left.structure->members) {
                const auto found = right.structure->members.find(entry.first);
                if (found == right.structure->members.end()) return false;
                if (!equalValuesWithin(entry.second, found->second, depth + 1, budget)) {
                    return false;
                }
            }
            return true;
        }
        case ValueType::None:
            return true;
    }
    return false;
}

}

bool equalValues(const Value& left, const Value& right) {
    int budget = kMaxEqualStructVisits;
    return equalValuesWithin(left, right, 0, budget);
}

bool orderValues(const Value& left, const Value& right, int& order) {
    if (isNoneLike(left) || isNoneLike(right)) return false;

    if (left.type == ValueType::String && right.type == ValueType::String) {
        const std::string a = lowerAscii(left.str);
        const std::string b = lowerAscii(right.str);
        order = a == b ? 0 : (a < b ? -1 : 1);
        return true;
    }
    if (left.type == ValueType::Integer && right.type == ValueType::Integer) {
        order = left.integer == right.integer ? 0 : (left.integer < right.integer ? -1 : 1);
        return true;
    }
    if ((left.type == ValueType::Float || left.type == ValueType::Integer) &&
        (right.type == ValueType::Float || right.type == ValueType::Integer)) {
        const float a = left.type == ValueType::Float ? left.real : static_cast<float>(left.integer);
        const float b = right.type == ValueType::Float ? right.real : static_cast<float>(right.integer);
        if (equalFloats(a, b)) {
            order = 0;
            return true;
        }
        order = a < b ? -1 : 1;
        return true;
    }
    if (left.type == ValueType::Bool && right.type == ValueType::Bool) {
        if (left.boolean == right.boolean) {
            order = 0;
            return true;
        }
        order = left.boolean ? 1 : -1;
        return true;
    }
    return false;
}

}

// --- Merged from vm/scheduler.cpp ---
namespace fo4::papyrus {

namespace {

class SteppingScope {
public:
    explicit SteppingScope(bool& flag) : flag_(flag) { flag_ = true; }
    ~SteppingScope() { flag_ = false; }
    SteppingScope(const SteppingScope&) = delete;
    SteppingScope& operator=(const SteppingScope&) = delete;

private:
    bool& flag_;
};

}

SchedulerStepResult Runtime::runStep(std::int32_t budget) {
    SchedulerStepResult step;
    if (stepping_) return step;
    const SteppingScope scope(stepping_);
    if (budget <= 0) budget = 1;
    if (!gate("vm.scheduler.instruction_budget")) {
        step.refused = static_cast<std::int32_t>(ready_.size());
        refusedEvents_ += step.refused;
        for (Execution& execution : ready_) {
            Instance* instance = findInstance(execution.instance);
            if (instance != nullptr) {
                if (execution.holdsLock) {
                    releaseInstanceLock(*instance, execution.executionId, true);
                    execution.holdsLock = false;
                }
                if (execution.isOnInit) failOnInit(*instance, Status::GateRefused);
            }
            settleCall(execution.ticket, CallState::Failed, Status::GateRefused);
        }
        ready_.clear();
        step.waiting = static_cast<std::int32_t>(waiting_.size());
        return step;
    }

    for (auto it = waiting_.begin(); it != waiting_.end();) {
        Waiting& waiting = it->second;
        Instance* instance = findInstance(waiting.execution.instance);
        if (instance == nullptr || instance->detached) {
            settleCall(waiting.execution.ticket, CallState::Dropped, Status::HostError);
            it = waiting_.erase(it);
            continue;
        }
        if (!waiting.completion.has_value()) {
            ++it;
            continue;
        }
        Execution execution = std::move(waiting.execution);
        execution.resumeToken = it->first;
        execution.resumeValue = std::move(waiting.completion);
        ready_.push_back(std::move(execution));
        it = waiting_.erase(it);
    }

    std::int32_t spent = 0;
    const std::size_t count = ready_.size();
    for (std::size_t index = 0; index < count && spent < budget && !ready_.empty(); ++index) {
        Execution execution = std::move(ready_.front());
        ready_.erase(ready_.begin());
        if (execution.executionId == 0) execution.executionId = nextExecutionId_++;
        Instance* instance = findInstance(execution.instance);
        if (instance == nullptr || instance->detached) {
            if (instance != nullptr && execution.holdsLock) {
                releaseInstanceLock(*instance, execution.executionId, true);
                execution.holdsLock = false;
            }
            settleCall(execution.ticket, CallState::Dropped, Status::HostError);
            continue;
        }
        if (isLockedByOther(*instance, execution.executionId)) {
            ready_.push_back(std::move(execution));
            continue;
        }
        const std::size_t remaining = count - index;
        const std::int32_t left = budget - spent;
        const std::size_t share = std::max<std::size_t>(
            1, static_cast<std::size_t>(left) / std::max<std::size_t>(1, remaining));
        spent += runSlice(std::move(execution), *instance, share, step);
    }

    step.spent = spent;
    step.waiting = static_cast<std::int32_t>(waiting_.size());
    return step;
}

std::optional<SchedulerStepResult> Runtime::runCall(std::uint64_t ticket, std::int32_t budget) {
    if (ticket == 0 || stepping_) return std::nullopt;
    const SteppingScope scope(stepping_);
    const auto found = std::find_if(ready_.begin(), ready_.end(),
                                    [ticket](const Execution& execution) { return execution.ticket == ticket; });
    if (found == ready_.end()) return std::nullopt;
    if (budget <= 0) budget = 1;
    Execution execution = std::move(*found);
    ready_.erase(found);
    if (execution.executionId == 0) execution.executionId = nextExecutionId_++;
    SchedulerStepResult step;
    Instance* instance = findInstance(execution.instance);
    if (!gate("vm.scheduler.instruction_budget")) {
        if (instance != nullptr && execution.holdsLock) {
            releaseInstanceLock(*instance, execution.executionId, true);
            execution.holdsLock = false;
        }
        step.refused = 1;
        refusedEvents_ += 1;
        settleCall(execution.ticket, CallState::Failed, Status::GateRefused);
    } else if (instance == nullptr || instance->detached) {
        if (instance != nullptr && execution.holdsLock) {
            releaseInstanceLock(*instance, execution.executionId, true);
            execution.holdsLock = false;
        }
        settleCall(execution.ticket, CallState::Dropped, Status::HostError);
    } else if (isLockedByOther(*instance, execution.executionId)) {
        ready_.push_back(std::move(execution));
        return std::nullopt;
    } else {
        step.spent = runSlice(std::move(execution), *instance, static_cast<std::size_t>(budget), step);
    }
    step.waiting = static_cast<std::int32_t>(waiting_.size());
    return step;
}

std::int32_t Runtime::runSlice(Execution execution, Instance& instance, std::size_t share,
                               SchedulerStepResult& step) {
    if (!execution.holdsLock) {
        if (!acquireInstanceLock(instance, execution.executionId)) {
            ready_.push_back(std::move(execution));
            return 0;
        }
        execution.holdsLock = true;
    }
    if (execution.interpreter == nullptr) {
        execution.interpreter = std::make_unique<Interpreter>(static_cast<Host&>(*this));
    }
    Result result;
    try {
        if (execution.resumeToken.has_value() && execution.resumeValue.has_value()) {
            result = execution.interpreter->completeLatent(*execution.resumeToken,
                                                           *execution.resumeValue, share);
            execution.resumeToken.reset();
            execution.resumeValue.reset();
        } else if (execution.lastInstructions == 0 && execution.interpreter->suspended()) {
            result = execution.interpreter->resumeSlice(share);
        } else if (execution.lastInstructions == 0) {
            result = execution.interpreter->startFunction(
                fo4::papyrus::objectValue(instance.id, instance.script, instance.state),
                execution.function, execution.arguments, share);
        } else {
            result = execution.interpreter->resumeSlice(share);
        }
    } catch (...) {
        releaseInstanceLock(instance, execution.executionId, true);
        execution.holdsLock = false;
        if (execution.isOnInit) failOnInit(instance, Status::HostError);
        step.refused += 1;
        refusedEvents_ += 1;
        settleCall(execution.ticket, CallState::Failed, Status::HostError, Value{}, execution.lastInstructions,
                   "host threw while running the call");
        return 0;
    }
    const std::size_t total = result.instructions;
    const std::size_t delta = total > execution.lastInstructions ? total - execution.lastInstructions : 0;
    execution.lastInstructions = total;

    switch (result.status) {
        case Status::Latent: {
            releaseInstanceLock(instance, execution.executionId, true);
            execution.holdsLock = false;
            const std::uint64_t token = result.latentToken;
            issued_.erase(token);
            if (token == 0 || usedTokens_.count(token) != 0) {
                if (execution.isOnInit) failOnInit(instance, Status::HostError);
                step.refused += 1;
                refusedEvents_ += 1;
                settleCall(execution.ticket, CallState::Failed, Status::HostError);
                early_.erase(token);
                break;
            }
            usedTokens_[token] = true;
            settleCall(execution.ticket, CallState::Waiting, Status::Ok);
            Waiting waiting;
            waiting.execution = std::move(execution);
            const auto early = early_.find(token);
            if (early != early_.end()) {
                waiting.completion = std::move(early->second);
                early_.erase(early);
            }
            waiting_[token] = std::move(waiting);
            waitingEvents_ += 1;
            break;
        }
        case Status::Ok:
            releaseInstanceLock(instance, execution.executionId, true);
            execution.holdsLock = false;
            if (execution.isOnInit) completeOnInit(instance);
            step.completed += 1;
            completedEvents_ += 1;
            settleCall(execution.ticket, CallState::Done, Status::Ok, std::move(result.value), total);
            break;
        case Status::Paused: {
            step.paused += 1;
            pausedEvents_ += 1;
            execution.parks += 1;
            if (maxParksPerEvent_ > 0 && execution.parks >= maxParksPerEvent_) {
                releaseInstanceLock(instance, execution.executionId, true);
                execution.holdsLock = false;
                if (execution.isOnInit) failOnInit(instance, Status::Paused);
                step.dropped += 1;
                droppedEvents_ += 1;
                settleCall(execution.ticket, CallState::Dropped, Status::Paused);
            } else {
                step.parked += 1;
                parkedEvents_ += 1;
                ready_.push_back(std::move(execution));
            }
            break;
        }
        default:
            releaseInstanceLock(instance, execution.executionId, true);
            execution.holdsLock = false;
            if (execution.isOnInit) failOnInit(instance, result.status);
            step.refused += 1;
            refusedEvents_ += 1;
            settleCall(execution.ticket, CallState::Failed, result.status, Value{}, total, std::move(result.detail));
            break;
    }
    return static_cast<std::int32_t>(delta);
}

bool Runtime::completeLatent(std::uint64_t token, const Value& value) {
    const auto found = waiting_.find(token);
    if (found != waiting_.end()) {
        if (found->second.completion.has_value()) {
            refusedCompletions_ += 1;
            return false;
        }
        found->second.completion = value;
        return true;
    }
    if (issued_.count(token) != 0 && early_.count(token) == 0) {
        early_.emplace(token, value);
        return true;
    }
    refusedCompletions_ += 1;
    return false;
}

}

// --- Merged from vm/host.cpp ---
namespace fo4::papyrus {

bool Host::gate(std::string_view key) {
    (void)key;
    return true;
}

bool Host::setState(ObjectRef& object, const std::string& state, Status& status) {
    object.state = state;
    status = Status::Ok;
    return true;
}

std::string Host::getState(const ObjectRef& object) { return object.state; }

bool Host::callLatent(const std::string& script, const std::string& function,
                      const std::vector<Value>& args, Status& status, std::uint64_t& token) {
    (void)script;
    (void)function;
    (void)args;
    status = Status::Ok;
    token = 0;
    return false;
}

bool Host::callNativeEx(const NativeCall& call, NativeResult& result) {
    result = NativeResult{};
    std::uint64_t token = 0;
    Status latentStatus = Status::Ok;
    if (call.mayPark && callLatent(call.script, call.function, call.args, latentStatus, token)) {
        result.latentToken = token;
        return true;
    }
    Value out;
    Status status = Status::Ok;
    if (callNative(call.script, call.function, call.args, out, status)) {
        result.value = std::move(out);
        return true;
    }
    result.status = status;
    return false;
}

void Host::unboundNative(const UnboundNativeSite& site) { (void)site; }

bool Host::getVariable(const ObjectRef& object, const std::string& name, Value& out, Status& status) {
    (void)object;
    (void)name;
    (void)out;
    status = Status::UnknownIdentifier;
    return false;
}

bool Host::setVariable(const ObjectRef& object, const std::string& name, const Value& value,
                       Status& status) {
    (void)object;
    (void)name;
    (void)value;
    status = Status::UnknownIdentifier;
    return false;
}

bool Host::castEngineHandle(const ObjectRef& object, const std::string& targetType, Value& out) {
    (void)object;
    (void)targetType;
    (void)out;
    return false;
}

}
