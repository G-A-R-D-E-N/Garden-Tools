#include "fo4/papyrus/value.hpp"
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "fo4/papyrus/runtime.hpp"
#include "../sha256.hpp"
#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace fo4::papyrus {
const pex::PexStruct* Interpreter::findStruct(const pex::PexObject* object,
                                              const std::string& name) const {
    if (const auto hash = name.find('#'); hash != std::string::npos) {
        const pex::PexObject* owner = host_.findObject(name.substr(0, hash));
        return owner ? findStruct(owner, name.substr(hash + 1)) : nullptr;
    }
    const pex::PexObject* current = object;
    for (int hop = 0; current != nullptr && hop < kMaxInheritanceHops; ++hop) {
        for (const pex::PexStruct& structure : current->structs) {
            if (sameName(structure.name, name)) return &structure;
        }
        if (current->parentClassName.empty()) return nullptr;
        current = host_.findObject(current->parentClassName);
    }
    return nullptr;
}

Status Interpreter::makeStruct(const pex::PexObject* object, const std::string& typeName,
                               Value& out) const {
    const pex::PexStruct* definition = findStruct(object, typeName);
    if (definition == nullptr) return Status::UnknownIdentifier;
    auto structure = std::make_shared<Struct>();
    structure->typeName = typeName.find('#') != std::string::npos ? typeName : definition->name;
    for (const pex::PexStructMember& member : definition->members) {
        Value memberValue = defaultValueFor(member.type);
        if (member.defaultValue.has_value() &&
            member.defaultValue->type != pex::PexValueType::Identifier) {
            Value literal;
            const pex::PexValue& source = *member.defaultValue;
            switch (source.type) {
                case pex::PexValueType::None:
                    literal = noneValue();
                    break;
                case pex::PexValueType::String:
                    literal = stringValue(source.str);
                    break;
                case pex::PexValueType::Integer:
                    literal = integerValue(source.int_);
                    break;
                case pex::PexValueType::Float:
                    literal = floatValue(source.float_);
                    break;
                case pex::PexValueType::Bool:
                    literal = boolValue(source.bool_);
                    break;
                case pex::PexValueType::Identifier:
                    literal = noneValue();
                    break;
            }
            if (!isNoneLike(literal)) {
                const Status coerced = coerce(literal, member.type, memberValue);
                if (coerced != Status::Ok) return coerced;
            }
        }
        structure->members.emplace(lowerAscii(member.name), std::move(memberValue));
    }
    out = structValue(std::move(structure));
    return Status::Ok;
}

Status Interpreter::structGet(Frame& frame, const pex::PexValue& destination,
                              const pex::PexValue& structureOperand, const std::string& member) {
    Value structure;
    Status status = readOperand(frame, structureOperand, structure);
    if (status != Status::Ok) return status;
    if (isNoneLike(structure)) return Status::NullObject;
    if (structure.type != ValueType::Struct) return Status::TypeMismatch;
    const auto found = structure.structure->members.find(lowerAscii(member));
    if (found == structure.structure->members.end()) return Status::UnknownIdentifier;
    return storeResult(frame, destination, found->second);
}

Status Interpreter::structSet(Frame& frame, const pex::PexValue& structureOperand,
                              const std::string& member, const pex::PexValue& valueOperand) {
    Value structure;
    Status status = readOperand(frame, structureOperand, structure);
    if (status != Status::Ok) return status;
    if (isNoneLike(structure)) return Status::NullObject;
    if (structure.type != ValueType::Struct) return Status::TypeMismatch;
    const pex::PexStruct* definition = findStruct(frame.object, structure.structure->typeName);
    if (definition == nullptr) return Status::UnknownIdentifier;
    const pex::PexStructMember* memberDefinition = nullptr;
    for (const pex::PexStructMember& candidate : definition->members) {
        if (sameName(candidate.name, member)) {
            memberDefinition = &candidate;
            break;
        }
    }
    if (memberDefinition == nullptr) return Status::UnknownIdentifier;
    Value value;
    status = readOperand(frame, valueOperand, value);
    if (status != Status::Ok) return status;
    Value coerced;
    status = coerce(value, memberDefinition->type, coerced);
    if (status != Status::Ok) return status;
    structure.structure->members[lowerAscii(memberDefinition->name)] = std::move(coerced);
    return Status::Ok;
}

Status Interpreter::findStructInArray(Frame& frame, const pex::PexInstruction& instruction,
                                      bool reverse) {
    Value array;
    Status status = readOperand(frame, instruction.args[0], array);
    if (status != Status::Ok) return status;
    if (instruction.args[2].type != pex::PexValueType::String) return Status::TypeMismatch;
    const std::string member = lowerAscii(instruction.args[2].str);
    Value wanted;
    status = readOperand(frame, instruction.args[3], wanted);
    if (status != Status::Ok) return status;
    Value start;
    status = readOperand(frame, instruction.args[4], start);
    if (status != Status::Ok) return status;
    if (isNoneLike(array)) return storeResult(frame, instruction.args[1], integerValue(-1));
    if (array.type != ValueType::Array) return Status::TypeMismatch;

    const std::int32_t size = static_cast<std::int32_t>(array.array->elements.size());
    if (size == 0) return storeResult(frame, instruction.args[1], integerValue(-1));
    const pex::PexStruct* definition = findStruct(frame.object, array.array->elementTypeName);
    if (definition == nullptr) return Status::TypeMismatch;
    std::int32_t position = reverse ? size - 1 : 0;
    if (!isNoneLike(start)) {
        if (start.type != ValueType::Integer) return Status::TypeMismatch;
        position = start.integer;
        if (reverse && position == -1) position = size - 1;
    }
    const pex::PexStructMember* declared = nullptr;
    for (const pex::PexStructMember& candidate : definition->members) {
        if (sameName(candidate.name, instruction.args[2].str)) {
            declared = &candidate;
            break;
        }
    }
    const std::int32_t step = reverse ? -1 : 1;
    for (std::int32_t i = position; i >= 0 && i < size; i += step) {
        const Value& element = array.array->elements[static_cast<std::size_t>(i)];
        if (isNoneLike(element)) {
            if (isNoneLike(wanted)) return storeResult(frame, instruction.args[1], integerValue(i));
            continue;
        }
        if (element.type != ValueType::Struct) return Status::TypeMismatch;
        if (declared == nullptr) return Status::UnknownIdentifier;
        const auto found = element.structure->members.find(member);
        if (found == element.structure->members.end()) return Status::UnknownIdentifier;
        const ValueType expected = findStruct(frame.object, declared->type) != nullptr
                                       ? ValueType::Struct
                                       : declaredValueType(declared->type);
        if (!isNoneLike(wanted) && expected != ValueType::None && expected != wanted.type) {
            return Status::TypeMismatch;
        }
        if (equalValues(found->second, wanted)) {
            return storeResult(frame, instruction.args[1], integerValue(i));
        }
    }
    return storeResult(frame, instruction.args[1], integerValue(-1));
}

Status Interpreter::getAllMatchingStructsInArray(Frame& frame,
                                                 const pex::PexInstruction& instruction) {
    Value source;
    Status status = readOperand(frame, instruction.args[0], source);
    if (status != Status::Ok) return status;
    if (instruction.args[2].type != pex::PexValueType::String) return Status::TypeMismatch;
    const std::string member = lowerAscii(instruction.args[2].str);
    Value wanted;
    status = readOperand(frame, instruction.args[3], wanted);
    if (status != Status::Ok) return status;
    Value start;
    status = readOperand(frame, instruction.args[4], start);
    if (status != Status::Ok) return status;

    const std::string destDeclared = declaredOperandType(frame, instruction.args[1]);
    std::string elementTypeName = arrayElementTypeName(destDeclared);
    if (source.type == ValueType::Array && source.array != nullptr && !source.array->elementTypeName.empty()) {
        elementTypeName = source.array->elementTypeName;
    }
    auto matched = std::make_shared<Array>();
    matched->elementTypeName = elementTypeName;
    matched->elementType = declaredValueType(elementTypeName);

    if (isNoneLike(source)) {
        return storeResult(frame, instruction.args[1], arrayValue(std::move(matched)));
    }
    if (source.type != ValueType::Array) return Status::TypeMismatch;

    const std::int32_t size = static_cast<std::int32_t>(source.array->elements.size());
    if (size == 0) {
        return storeResult(frame, instruction.args[1], arrayValue(std::move(matched)));
    }
    const pex::PexStruct* definition = findStruct(frame.object, source.array->elementTypeName);
    if (definition == nullptr) return Status::TypeMismatch;

    std::int32_t position = 0;
    if (!isNoneLike(start)) {
        if (start.type != ValueType::Integer) return Status::TypeMismatch;
        position = start.integer < 0 ? 0 : start.integer;
    }

    const pex::PexStructMember* declared = nullptr;
    for (const pex::PexStructMember& candidate : definition->members) {
        if (sameName(candidate.name, instruction.args[2].str)) {
            declared = &candidate;
            break;
        }
    }
    for (std::int32_t i = position; i < size; ++i) {
        const Value& element = source.array->elements[static_cast<std::size_t>(i)];
        if (isNoneLike(element)) {
            if (isNoneLike(wanted)) matched->elements.push_back(element);
            continue;
        }
        if (element.type != ValueType::Struct) return Status::TypeMismatch;
        if (declared == nullptr) return Status::UnknownIdentifier;
        const auto found = element.structure->members.find(member);
        if (found == element.structure->members.end()) return Status::UnknownIdentifier;
        const ValueType expected = findStruct(frame.object, declared->type) != nullptr
                                       ? ValueType::Struct
                                       : declaredValueType(declared->type);
        if (!isNoneLike(wanted) && expected != ValueType::None && expected != wanted.type) {
            return Status::TypeMismatch;
        }
        if (equalValues(found->second, wanted)) {
            matched->elements.push_back(element);
        }
    }
    return storeResult(frame, instruction.args[1], arrayValue(std::move(matched)));
}


}

// --- Merged from vm/event_fanout.cpp ---
namespace fo4::papyrus {
namespace {

constexpr const char* kEventKeyPrefix = "event.";

void tally(FanOutReport& report, FanOutOutcome outcome) {
    switch (outcome.result) {
        case FanOutResult::Delivered:
            report.delivered += 1;
            break;
        case FanOutResult::Refused:
            report.refused += 1;
            break;
        case FanOutResult::SkippedParked:
            report.skippedParked += 1;
            break;
        case FanOutResult::NoHandler:
            report.noHandler += 1;
            break;
        case FanOutResult::UnknownOwner:
            report.unknownOwner += 1;
            break;
    }
    report.outcomes.push_back(std::move(outcome));
}

}

std::string eventHandlerName(const std::string& eventName) {
    const std::size_t dot = eventName.find('.');
    if (dot == std::string::npos) return eventName;
    return "::remote_" + eventName.substr(0, dot) + "_" + eventName.substr(dot + 1);
}

const char* fanOutResultName(FanOutResult result) {
    switch (result) {
        case FanOutResult::Delivered:
            return "delivered";
        case FanOutResult::Refused:
            return "refused";
        case FanOutResult::SkippedParked:
            return "skippedparked";
        case FanOutResult::NoHandler:
            return "nohandler";
        case FanOutResult::UnknownOwner:
            return "unknownowner";
    }
    return "refused";
}

std::string FanOutReport::toReport() const {
    std::string text = "event=" + eventName + " delivered=" + std::to_string(delivered) +
                       " refused=" + std::to_string(refused) +
                       " skipped-parked=" + std::to_string(skippedParked) +
                       " no-handler=" + std::to_string(noHandler) +
                       " unknown-owner=" + std::to_string(unknownOwner) + "\n";
    for (const FanOutOutcome& outcome : outcomes) {
        text += "  " + outcome.owner.key() + " instance=" + std::to_string(outcome.instance) + " script=" +
                outcome.script + " " + fanOutResultName(outcome.result) + " " + outcome.reason + "\n";
    }
    return text;
}

std::string FanOutReport::digest() const { return sha256Hex(toReport()); }

std::vector<InstanceId> Runtime::instancesForOwner(const OwnerId& owner) const {
    std::vector<InstanceId> found;
    for (const auto& [id, instance] : instances_) {
        if (instance.owner == owner) found.push_back(id);
    }
    return found;
}

bool Runtime::hasScript(const std::string& name) const { return findObject(name) != nullptr; }

bool Runtime::hasInvalidParentChain(const std::string& name) const {
    std::set<std::string> seen;
    const pex::PexObject* current = findObject(name);
    while (current != nullptr) {
        if (!seen.insert(lowerAscii(current->name)).second) return true;
        if (current->parentClassName.empty()) return false;
        current = findObject(current->parentClassName);
    }
    return true;
}

bool Runtime::instanceDeclares(InstanceId instance, const std::string& function) const {
    const Instance* found = findInstance(instance);
    if (found == nullptr) return false;
    const pex::PexObject* object = findObject(found->script);
    if (object == nullptr) return false;
    return findFunctionInHierarchy(*this, *object, found->state, function) != nullptr;
}

bool Runtime::instanceDetached(InstanceId instance) const {
    const Instance* found = findInstance(instance);
    return found == nullptr || found->detached;
}

void Runtime::parkOwner(const OwnerId& owner) { parked_.insert(owner); }

void Runtime::unparkOwner(const OwnerId& owner) { parked_.erase(owner); }

bool Runtime::ownerParked(const OwnerId& owner) const { return parked_.contains(owner); }

void Runtime::fanOutOwner(FanOutReport& report, const OwnerId& owner, const std::vector<Value>& args) {
    const bool allowed = gate(kEventKeyPrefix + report.eventName);
    const std::vector<InstanceId> instances = instancesForOwner(owner);
    if (instances.empty()) {
        FanOutOutcome outcome;
        outcome.owner = owner;
        outcome.result = !allowed ? FanOutResult::Refused
                         : ownerParked(owner) ? FanOutResult::SkippedParked
                                              : FanOutResult::UnknownOwner;
        outcome.reason = !allowed ? "the event is not allowed by the evidence gate"
                         : ownerParked(owner) ? "the owner is parked, so its scripts are not attached"
                                              : "no instance is registered for this owner";
        tally(report, std::move(outcome));
        return;
    }
    for (const InstanceId id : instances) {
        FanOutOutcome outcome;
        outcome.owner = owner;
        outcome.instance = id;
        outcome.script = instanceScript(id);
        if (!allowed) {
            outcome.result = FanOutResult::Refused;
            outcome.reason = "the event is not allowed by the evidence gate";
        } else if (ownerParked(owner) || instanceDetached(id)) {
            outcome.result = FanOutResult::SkippedParked;
            outcome.reason = "the owner is parked or detached, so its scripts are not attached";
        } else if (!instanceDeclares(id, report.handler)) {
            outcome.result = FanOutResult::NoHandler;
            outcome.reason = "the script " + outcome.script + " does not declare " + report.handler;
        } else {
            outcome.status = sendEvent(id, report.handler, args);
            if (outcome.status == Status::Ok) {
                outcome.result = FanOutResult::Delivered;
            } else {
                outcome.result = FanOutResult::Refused;
                outcome.reason = std::string("the instance refused the event: ") + statusName(outcome.status);
            }
        }
        tally(report, std::move(outcome));
    }
}

FanOutReport Runtime::fanOutEvent(const OwnerId& owner, const std::string& eventName,
                                  const std::vector<Value>& args) {
    FanOutReport report;
    report.eventName = eventName;
    report.handler = eventHandlerName(eventName);
    fanOutOwner(report, owner, args);
    return report;
}

FanOutReport Runtime::broadcastEvent(const std::string& eventName, const std::vector<Value>& args) {
    FanOutReport report;
    report.eventName = eventName;
    report.handler = eventHandlerName(eventName);
    std::map<std::string, OwnerId> owners;
    for (const auto& [id, instance] : instances_) owners.emplace(instance.owner.key(), instance.owner);
    for (const auto& [key, owner] : owners) fanOutOwner(report, owner, args);
    return report;
}

}

// --- Merged from vm/registration.cpp ---
namespace fo4::papyrus {
namespace {

std::string fold(const std::string& text) {
    std::string out(text);
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return out;
}

bool finite(double value) { return std::isfinite(value); }

bool blank(const std::string& text) {
    return std::all_of(text.begin(), text.end(), [](char ch) { return ch == ' ' || (ch >= '\t' && ch <= '\r'); });
}

}

ScriptRegistration ScriptRegistration::forCustomEvent(std::string eventName) {
    if (eventName.empty()) throw std::invalid_argument("a custom event registration needs a name");
    ScriptRegistration registration;
    registration.kind = RegistrationKind::CustomEvent;
    registration.eventName = std::move(eventName);
    return registration;
}

ScriptRegistration ScriptRegistration::forRemoteEvent(OwnerId source, std::string eventName) {
    if (blank(source.baseFormKey)) throw std::invalid_argument("a remote event needs a source owner");
    if (blank(eventName)) throw std::invalid_argument("an event registration needs a name");
    ScriptRegistration registration;
    registration.kind = RegistrationKind::RemoteEvent;
    registration.eventName = std::move(eventName);
    registration.source = std::move(source);
    return registration;
}

ScriptRegistration ScriptRegistration::forTimer(double intervalSeconds, bool repeats, ClockSource clock) {
    if (!finite(intervalSeconds) || intervalSeconds <= 0.0) {
        throw std::invalid_argument("a timer needs a positive interval");
    }
    ScriptRegistration registration;
    registration.kind = RegistrationKind::Timer;
    registration.intervalSeconds = intervalSeconds;
    registration.repeats = repeats;
    registration.clock = clock;
    return registration;
}

const RegistrationEntry* RegistrationRegistry::registerRegistration(const OwnerId& owner,
                                                                    const ScriptRegistration& registration) {
    if (registration.kind == RegistrationKind::Timer &&
        (!finite(registration.intervalSeconds) || registration.intervalSeconds <= 0.0)) {
        throw std::invalid_argument("a timer needs a finite positive interval");
    }
    if (registration.kind == RegistrationKind::RemoteEvent &&
        (!registration.source.has_value() || blank(registration.source->baseFormKey) ||
         blank(registration.eventName))) {
        throw std::invalid_argument("a remote event needs a source owner and event name");
    }
    RegistrationEntry entry;
    entry.handle = nextHandle_++;
    entry.owner = owner;
    entry.registration = registration;
    entries_.push_back(std::move(entry));
    return &entries_.back();
}

bool RegistrationRegistry::unregister(std::int64_t handle) {
    const auto found = std::find_if(entries_.begin(), entries_.end(),
                                    [handle](const RegistrationEntry& entry) { return entry.handle == handle; });
    if (found == entries_.end()) return false;
    entries_.erase(found);
    return true;
}

std::size_t RegistrationRegistry::unregisterAll(const OwnerId& owner) {
    const auto before = entries_.size();
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [&owner](const RegistrationEntry& entry) { return entry.owner == owner; }),
                   entries_.end());
    return before - entries_.size();
}

std::vector<const RegistrationEntry*> RegistrationRegistry::matchCustomEvent(
    const std::string& eventName) const {
    std::vector<const RegistrationEntry*> matches;
    const std::string wanted = fold(eventName);
    for (const RegistrationEntry& entry : entries_) {
        if (entry.registration.kind != RegistrationKind::CustomEvent) continue;
        if (fold(entry.registration.eventName) == wanted) matches.push_back(&entry);
    }
    return matches;
}

std::vector<const RegistrationEntry*> RegistrationRegistry::matchRemoteEvent(
    const OwnerId& source, const std::string& eventName) const {
    std::vector<const RegistrationEntry*> matches;
    const std::string wanted = fold(eventName);
    for (const RegistrationEntry& entry : entries_) {
        if (entry.registration.kind != RegistrationKind::RemoteEvent) continue;
        if (!entry.registration.source.has_value() || *entry.registration.source != source) continue;
        if (fold(entry.registration.eventName) == wanted) matches.push_back(&entry);
    }
    return matches;
}

std::int32_t RegistrationRegistry::advance(const std::string& owner, double deltaSeconds,
                                           ClockSource clock) {
    if (owner != kSessionOwner) {
        refusedForeignAdvance_ += 1;
        throw std::invalid_argument("only " + std::string(kSessionOwner) + " advances the script runtime");
    }
    if (!finite(deltaSeconds) || deltaSeconds < 0.0) {
        throw std::invalid_argument("a clock cannot run backwards");
    }

    std::vector<std::int64_t> timerHandles;
    for (const RegistrationEntry& entry : entries_) {
        if (entry.registration.kind == RegistrationKind::Timer) timerHandles.push_back(entry.handle);
    }

    std::int64_t fired = 0;
    for (const std::int64_t handle : timerHandles) {
        auto found = std::find_if(entries_.begin(), entries_.end(),
                                  [handle](const RegistrationEntry& entry) { return entry.handle == handle; });
        if (found == entries_.end()) continue;
        if (found->registration.clock != clock) continue;
        if (clock == ClockSource::GameTime && !gameTimeClockAvailable_) {
            unboundGameTime_ += 1;
            continue;
        }
        const double elapsed = found->elapsedSeconds + deltaSeconds;
        if (!finite(elapsed)) throw std::overflow_error("timer elapsed time is not representable");
        const double interval = found->registration.intervalSeconds;
        double periods = elapsed / interval;
        if (!found->registration.repeats) periods = std::min(1.0, periods);
        const double bump = 4.0 * (std::nextafter(periods, std::numeric_limits<double>::infinity()) - periods);
        const double count = std::floor(periods + bump);
        if (count > static_cast<double>(std::numeric_limits<std::int32_t>::max())) {
            throw std::overflow_error("timer fired more times than a batch can hold");
        }
        const std::int32_t fires = static_cast<std::int32_t>(count);
        if (fires < 0) continue;
        found->elapsedSeconds = std::max(0.0, elapsed - static_cast<double>(fires) * interval);
        found->fires += fires;
        fired += fires;
        fired_ += fires;
        if (!found->registration.repeats && fires > 0) unregister(handle);
    }
    if (fired > static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::numeric_limits<std::int32_t>::max();
    }
    return static_cast<std::int32_t>(fired);
}

}
