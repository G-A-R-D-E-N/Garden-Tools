#include "fo4/papyrus/runtime.hpp"

#include "fo4/papyrus/code_generator.hpp"
#include "pure_natives.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fo4::papyrus {
namespace {

constexpr std::size_t kMaxCallRecords = 4096;

std::string fold(const std::string& text) { return lowerAscii(text); }

std::string nativeKey(const std::string& script, const std::string& function) {
    return fold(script) + "." + fold(function);
}

}

OverrideResult OverrideResult::notRegistered() { return OverrideResult{}; }

OverrideResult OverrideResult::declined(std::string reason) {
    OverrideResult result;
    result.outcome = OverrideOutcome::Declined;
    result.reason = std::move(reason);
    return result;
}

OverrideResult OverrideResult::handled(Value value) {
    OverrideResult result;
    result.outcome = OverrideOutcome::Handled;
    result.value = std::move(value);
    return result;
}

OverrideResult OverrideResult::refused(std::string reason) {
    OverrideResult result;
    result.outcome = OverrideOutcome::Refused;
    result.reason = std::move(reason);
    return result;
}

Runtime::Runtime(std::vector<const pex::PexObject*> scripts) : scripts_(std::move(scripts)) {
    for (BuiltinNative& native : pureNatives()) {
        builtins_[nativeKey(native.script, native.function)] = std::move(native.registration);
    }
}

void Runtime::setFormData(FormData data) {
    for (const std::string& key : formBuiltins_) builtins_.erase(key);
    formBuiltins_.clear();
    globalValues_.reset();
    formData_ = std::move(data);
    if (formData_.environment == nullptr) return;
    globalValues_ = std::make_shared<GlobalValueMap>();
    for (BuiltinNative& native : formNatives(formData_, globalValues_)) {
        std::string key = nativeKey(native.script, native.function);
        builtins_[key] = std::move(native.registration);
        formBuiltins_.push_back(std::move(key));
    }
}

void Runtime::setNativeDiagnostics(std::function<void(const NativeDiagnostic&)> callback) {
    nativeDiagnostics_ = std::move(callback);
}

void Runtime::setDiagnosticsEnabled(bool enabled) { diagnosticsEnabled_ = enabled; }

void Runtime::unboundNative(const UnboundNativeSite& site) {
    if (!diagnosticsEnabled_) return;
    UnboundNativeHit& hit = unboundHits_[nativeKey(site.call.script, site.call.function)];
    if (hit.count++ == 0) {
        hit.script = site.call.script;
        hit.function = site.call.function;
    }
    if (!nativeDiagnostics_) return;
    NativeDiagnostic report;
    report.script = site.call.script;
    report.function = site.call.function;
    report.self = site.call.self;
    report.args = site.call.args;
    if (site.caller.type == ValueType::Object && site.caller.object != nullptr) {
        if (const Instance* caller = findInstance(site.caller.object->handle)) {
            report.callerInstance = caller->id;
            report.callerOwner = caller->owner;
        }
    }
    report.callerScript = site.callerScript;
    report.callerFunction = site.callerFunction;
    report.line = site.line;
    report.declared = site.declared;
    nativeDiagnostics_(report);
}

std::vector<UnboundNativeHit> Runtime::unboundNativeHits() const {
    std::vector<UnboundNativeHit> hits;
    hits.reserve(unboundHits_.size());
    for (const auto& [key, hit] : unboundHits_) hits.push_back(hit);
    return hits;
}

void Runtime::resetUnboundNativeHits() { unboundHits_.clear(); }

std::vector<UndispatchedEvent> Runtime::undispatchedEvents() const {
    std::vector<UndispatchedEvent> events;
    if (!diagnosticsEnabled_) return events;
    for (const auto& [id, instance] : instances_) {
        if (instance.detached) continue;
        const pex::PexObject* object = findObject(instance.script);
        if (object == nullptr) continue;
        std::set<std::string> seen;
        for (const pex::PexState& state : object->states) {
            for (const pex::PexFunction& handler : state.functions) {
                if (handler.isGlobal || handler.isNative) continue;
                const std::string folded = lowerAscii(handler.name);
                if (folded.rfind("::remote_", 0) != 0 && !isKnownEventName(handler.name)) continue;
                if (instance.dispatched.count(folded) != 0 || !seen.insert(folded).second) continue;
                events.push_back(UndispatchedEvent{id, instance.owner, instance.script, handler.name});
            }
        }
    }
    return events;
}

void Runtime::setGate(std::function<bool(std::string_view)> gate) { gate_ = std::move(gate); }

void Runtime::setOnInitArrivalPolicy(OnInitArrivalPolicy policy) { onInitPolicy_ = policy; }

void Runtime::addScript(const pex::PexObject* object) {
    if (object != nullptr) scripts_.push_back(object);
}

std::optional<InstanceId> Runtime::attach(const std::string& scriptName, const OwnerId& owner,
                                          std::map<std::string, Value> properties) {
    const pex::PexObject* object = findObject(scriptName);
    if (object == nullptr) return std::nullopt;
    Instance instance;
    instance.id = nextInstance_++;
    instance.owner = owner;
    instance.script = object->name;
    instance.state = object->autoStateName;
    const Interpreter coercer(*this);
    for (auto& [name, value] : properties) {
        if (const pex::PexProperty* property = findAutoProperty(object->name, name)) {
            Value coerced;
            if (coercer.coerce(value, property->type, coerced) == Status::Ok) {
                instance.variables[fold(property->autoVarName)] = std::move(coerced);
            }
        }
        instance.properties[fold(name)] = std::move(value);
    }
    instances_.emplace(instance.id, std::move(instance));
    return nextInstance_ - 1;
}

AttachResult Runtime::attachWithProperties(const std::string& scriptName, const OwnerId& owner,
                                           const std::vector<std::pair<std::string, Value>>& properties) {
    AttachResult result;
    if (findObject(scriptName) == nullptr) {
        result.refusal = AttachRefusal::UnknownScript;
        result.reason = "no loaded pex defines the script " + scriptName;
        return result;
    }
    std::map<std::string, Value> folded;
    for (const auto& [name, value] : properties) {
        const bool blank = std::all_of(name.begin(), name.end(), [](char ch) {
            return ch == ' ' || (ch >= '\t' && ch <= '\r');
        });
        if (blank) {
            result.refusal = AttachRefusal::EmptyPropertyName;
            result.reason = "an empty property name on " + scriptName + " is unsupported";
            return result;
        }
        if (!folded.emplace(fold(name), value).second) {
            result.refusal = AttachRefusal::DuplicatePropertyName;
            result.reason = "the property " + name + " is given twice on " + scriptName;
            return result;
        }
    }
    result.instance = attach(scriptName, owner, std::move(folded));
    return result;
}

std::optional<Value> Runtime::instanceProperty(InstanceId instance, const std::string& name) const {
    const Instance* found = findInstance(instance);
    if (found == nullptr) return std::nullopt;
    if (const pex::PexProperty* property = findAutoProperty(found->script, name)) {
        const auto stored = found->variables.find(fold(property->autoVarName));
        if (stored != found->variables.end()) return stored->second;
    }
    const auto value = found->properties.find(fold(name));
    if (value == found->properties.end()) return std::nullopt;
    return value->second;
}

bool Runtime::detach(InstanceId instance) {
    Instance* found = findInstance(instance);
    if (found == nullptr) return false;
    found->detached = true;
    found->lockOwner = 0;
    found->lockDepth = 0;
    for (const QueuedCall& call : found->queued) settleCall(call.ticket, CallState::Dropped, Status::HostError);
    found->queued.clear();
    registrations_.unregisterAll(found->owner);
    return true;
}

std::optional<InstanceId> Runtime::instanceForOwner(const OwnerId& owner) const {
    for (auto it = instances_.rbegin(); it != instances_.rend(); ++it) {
        if (!it->second.detached && it->second.owner == owner) return it->first;
    }
    return std::nullopt;
}

Lifecycle Runtime::lifecycle(InstanceId instance) const {
    const Instance* found = findInstance(instance);
    return found == nullptr ? Lifecycle::Failed : found->lifecycle;
}

const std::string& Runtime::failure(InstanceId instance) const {
    static const std::string kMissing = "no such instance";
    const Instance* found = findInstance(instance);
    return found == nullptr ? kMissing : found->failure;
}

const std::string& Runtime::instanceScript(InstanceId instance) const {
    static const std::string kMissing;
    const Instance* found = findInstance(instance);
    return found == nullptr ? kMissing : found->script;
}

std::optional<Value> Runtime::instanceVariable(InstanceId instance, const std::string& name) const {
    const Instance* found = findInstance(instance);
    if (found == nullptr) return std::nullopt;
    const auto value = found->variables.find(fold(name));
    if (value == found->variables.end()) return std::nullopt;
    return value->second;
}

bool Runtime::setInstanceVariable(InstanceId instance, const std::string& name, const Value& value) {
    Instance* found = findInstance(instance);
    if (found == nullptr) return false;
    found->variables[fold(name)] = value;
    return true;
}

const std::string& Runtime::instanceState(InstanceId instance) const {
    static const std::string kMissing;
    const Instance* found = findInstance(instance);
    return found == nullptr ? kMissing : found->state;
}

std::optional<OwnerId> Runtime::instanceOwner(InstanceId instance) const {
    const Instance* found = findInstance(instance);
    if (found == nullptr) return std::nullopt;
    return found->owner;
}

Runtime::Instance* Runtime::findInstance(InstanceId instance) {
    const auto found = instances_.find(instance);
    return found == instances_.end() ? nullptr : &found->second;
}

const Runtime::Instance* Runtime::findInstance(InstanceId instance) const {
    const auto found = instances_.find(instance);
    return found == instances_.end() ? nullptr : &found->second;
}

Runtime::Instance* Runtime::instanceFor(const ObjectRef& object) {
    if ((object.handle & kEngineHandleBit) != 0) return nullptr;
    const auto found = instances_.find(object.handle);
    if (found == instances_.end() || !sameName(found->second.script, object.type)) return nullptr;
    return &found->second;
}

Status Runtime::markInitialized(InstanceId instance) {
    Instance* found = findInstance(instance);
    if (found == nullptr || found->detached) return Status::HostError;
    if (found->lifecycle == Lifecycle::Ready) return Status::Ok;
    if (found->lifecycle != Lifecycle::NotInitialized) return Status::HostError;
    if (!gate("vm.lifecycle.oninit_barrier")) return Status::GateRefused;
    found->dispatched.insert("oninit");
    found->lifecycle = Lifecycle::Ready;
    drainQueued(*found);
    return Status::Ok;
}

Status Runtime::initialize(InstanceId instance) {
    Instance* found = findInstance(instance);
    if (found == nullptr) return Status::HostError;
    found->dispatched.insert("oninit");
    if (!gate("vm.lifecycle.oninit_barrier")) return Status::GateRefused;
    if (found->lifecycle == Lifecycle::Ready) return Status::Ok;
    if (found->lifecycle == Lifecycle::Failed) return Status::HostError;
    if (found->lifecycle == Lifecycle::Initializing) return Status::HostError;
    if (found->detached) return Status::HostError;

    found->lifecycle = Lifecycle::Initializing;
    const OverrideResult overridden = tryOverride(*found, "OnInit", {});
    if (overridden.outcome == OverrideOutcome::Handled) {
        found->lifecycle = Lifecycle::Ready;
        drainQueued(*found);
        return Status::Ok;
    }
    if (overridden.outcome == OverrideOutcome::Refused) {
        found->lifecycle = Lifecycle::Failed;
        found->failure = overridden.reason;
        refuseQueued(*found);
        return Status::HostError;
    }

    const pex::PexObject* object = findObject(found->script);
    const pex::PexFunction* onInit =
        object == nullptr ? nullptr : findFunctionInHierarchy(*this, *object, found->state, "OnInit");
    if (onInit == nullptr) {
        completeOnInit(*found);
        return Status::Ok;
    }
    auto interpreter = std::make_unique<Interpreter>(static_cast<Host&>(*this));
    Result result;
    try {
        result = interpreter->startFunction(objectValue(found->id, found->script, found->state), "OnInit", {},
                                            Limits{}.maxInstructions);
    } catch (...) {
        failOnInit(*found, Status::HostError);
        return Status::HostError;
    }
    if (result.status == Status::Ok) {
        completeOnInit(*found);
        return Status::Ok;
    }
    if (result.status == Status::Latent) {
        const std::uint64_t token = result.latentToken;
        issued_.erase(token);
        if (token == 0 || usedTokens_.count(token) != 0) {
            early_.erase(token);
            failOnInit(*found, Status::HostError);
            return Status::HostError;
        }
        usedTokens_[token] = true;
        Execution execution;
        execution.instance = found->id;
        execution.function = "OnInit";
        execution.interpreter = std::move(interpreter);
        execution.lastInstructions = result.instructions;
        execution.executionId = nextExecutionId_++;
        execution.isOnInit = true;
        Waiting waiting;
        waiting.execution = std::move(execution);
        const auto early = early_.find(token);
        if (early != early_.end()) {
            waiting.completion = std::move(early->second);
            early_.erase(early);
        }
        waiting_[token] = std::move(waiting);
        waitingEvents_ += 1;
        return Status::Ok;
    }
    if (result.status == Status::Paused) {
        Execution execution;
        execution.instance = found->id;
        execution.function = "OnInit";
        execution.interpreter = std::move(interpreter);
        execution.lastInstructions = result.instructions;
        execution.executionId = nextExecutionId_++;
        execution.isOnInit = true;
        ready_.push_back(std::move(execution));
        return Status::Ok;
    }
    failOnInit(*found, result.status);
    return result.status;
}

Status Runtime::sendEvent(InstanceId instance, const std::string& function, std::vector<Value> args) {
    Status status = Status::Ok;
    submitCall(instance, function, std::move(args), status, false);
    return status;
}

std::uint64_t Runtime::submitCall(InstanceId instance, const std::string& function, std::vector<Value> args,
                                  Status& status, bool track) {
    Instance* found = findInstance(instance);
    if (found == nullptr || found->detached) {
        refusedEvents_ += 1;
        status = Status::HostError;
        return 0;
    }
    found->dispatched.insert(lowerAscii(function));
    if (found->lifecycle == Lifecycle::Failed) {
        refusedEvents_ += 1;
        status = Status::HostError;
        return 0;
    }
    if (found->lifecycle == Lifecycle::NotInitialized) {
        refusedEvents_ += 1;
        status = Status::HostError;
        return 0;
    }
    if (found->lifecycle == Lifecycle::Initializing) {
        if (gate("vm.lifecycle.event_during_oninit") &&
            onInitPolicy_ == OnInitArrivalPolicy::QueueAsApproximation) {
            const std::uint64_t queuedTicket = track ? openCall() : 0;
            found->queued.push_back(QueuedCall{function, std::move(args), queuedTicket});
            queuedDuringOnInit_ += 1;
            status = Status::Ok;
            return queuedTicket;
        }
        refusedEvents_ += 1;
        status = Status::GateRefused;
        return 0;
    }

    const pex::PexObject* object = findObject(found->script);
    const pex::PexFunction* declared =
        object == nullptr ? nullptr : findFunctionInHierarchy(*this, *object, found->state, function);
    OverrideResult overridden = tryOverride(*found, function, args);
    if (overridden.outcome == OverrideOutcome::Handled) {
        completedEvents_ += 1;
        const std::uint64_t handledTicket = track ? openCall() : 0;
        settleCall(handledTicket, CallState::Done, Status::Ok, std::move(overridden.value));
        status = Status::Ok;
        return handledTicket;
    }
    if (overridden.outcome == OverrideOutcome::Refused) {
        refusedEvents_ += 1;
        status = Status::HostError;
        return 0;
    }
    if (declared == nullptr) {
        refusedEvents_ += 1;
        status = Status::FunctionNotFound;
        return 0;
    }
    Execution execution;
    execution.instance = instance;
    execution.function = function;
    execution.arguments = std::move(args);
    execution.ticket = track ? openCall() : 0;
    execution.executionId = nextExecutionId_++;
    const std::uint64_t ticket = execution.ticket;
    ready_.push_back(std::move(execution));
    status = Status::Ok;
    return ticket;
}

bool Runtime::takeResult(std::uint64_t ticket, bool consume, CallRecord& out) {
    const auto found = results_.find(ticket);
    if (found == results_.end()) return false;
    out = found->second;
    const bool terminal = found->second.state != CallState::Pending && found->second.state != CallState::Waiting;
    if (consume && terminal) results_.erase(found);
    return true;
}

std::vector<InstanceId> Runtime::instanceIds() const {
    std::vector<InstanceId> ids;
    ids.reserve(instances_.size());
    for (const auto& entry : instances_) ids.push_back(entry.first);
    return ids;
}

std::uint64_t Runtime::openCall() {
    const std::uint64_t ticket = nextTicket_++;
    results_[ticket] = CallRecord{};
    trimResults();
    return ticket;
}

void Runtime::settleCall(std::uint64_t ticket, CallState state, Status status, Value value,
                         std::size_t instructions, std::string detail) {
    if (ticket == 0) return;
    const auto found = results_.find(ticket);
    if (found == results_.end()) return;
    if (found->second.state != CallState::Pending && found->second.state != CallState::Waiting) return;
    found->second.state = state;
    found->second.status = status;
    found->second.value = std::move(value);
    found->second.instructions = instructions;
    found->second.detail = std::move(detail);
}

void Runtime::trimResults() {
    for (auto it = results_.begin(); it != results_.end() && results_.size() > kMaxCallRecords;) {
        if (it->second.state == CallState::Pending || it->second.state == CallState::Waiting) {
            ++it;
            continue;
        }
        it = results_.erase(it);
    }
}

void Runtime::drainQueued(Instance& instance) {
    std::vector<QueuedCall> queued = std::move(instance.queued);
    instance.queued.clear();
    for (QueuedCall& call : queued) {
        Execution execution;
        execution.instance = instance.id;
        execution.function = std::move(call.function);
        execution.arguments = std::move(call.arguments);
        execution.ticket = call.ticket;
        execution.executionId = nextExecutionId_++;
        ready_.push_back(std::move(execution));
    }
}

void Runtime::refuseQueued(Instance& instance) {
    refusedEvents_ += static_cast<std::int32_t>(instance.queued.size());
    for (const QueuedCall& call : instance.queued) settleCall(call.ticket, CallState::Failed, Status::HostError);
    instance.queued.clear();
}

void Runtime::completeOnInit(Instance& instance) {
    if (instance.detached || instance.lifecycle != Lifecycle::Initializing) return;
    instance.lifecycle = Lifecycle::Ready;
    drainQueued(instance);
}

void Runtime::failOnInit(Instance& instance, Status status) {
    if (instance.lifecycle != Lifecycle::Initializing) return;
    instance.lifecycle = Lifecycle::Failed;
    instance.failure = statusName(status);
    refuseQueued(instance);
}

bool Runtime::isLockedByOther(const Instance& instance, std::uint64_t owner) const {
    return instance.lockOwner != 0 && instance.lockOwner != owner;
}

bool Runtime::acquireInstanceLock(Instance& instance, std::uint64_t owner) {
    if (owner == 0) return false;
    if (instance.lockOwner == 0) {
        instance.lockOwner = owner;
        instance.lockDepth = 1;
        return true;
    }
    if (instance.lockOwner == owner) {
        instance.lockDepth += 1;
        return true;
    }
    return false;
}

void Runtime::releaseInstanceLock(Instance& instance, std::uint64_t owner, bool releaseAll) {
    if (instance.lockOwner == 0 || instance.lockOwner != owner) return;
    if (releaseAll || instance.lockDepth <= 1) {
        instance.lockOwner = 0;
        instance.lockDepth = 0;
        return;
    }
    instance.lockDepth -= 1;
}

void Runtime::registerNative(std::string script, std::string function, NativeRegistration registration) {
    natives_[nativeKey(script, function)] = std::move(registration);
}

bool Runtime::tryRegisterNative(std::string script, std::string function,
                                NativeRegistration registration) {
    return natives_.emplace(nativeKey(script, function), std::move(registration)).second;
}

bool Runtime::isNativeBound(const std::string& script, const std::string& function) const {
    std::string owner;
    return findNative(script, function, owner) != nullptr;
}

NativeBinding Runtime::nativeBinding(const std::string& script, const std::string& function) const {
    std::string owner;
    const NativeRegistration* found = findNative(script, function, owner);
    if (found == nullptr) return NativeBinding::None;
    const auto host = natives_.find(nativeKey(owner, function));
    return host != natives_.end() && &host->second == found ? NativeBinding::Host : NativeBinding::BuiltIn;
}

void Runtime::registerOverride(std::string script, std::string function, std::int32_t parameterCount,
                               OverrideHandler handler) {
    OverrideEntry entry;
    entry.parameterCount = parameterCount;
    entry.handler = std::move(handler);
    overrides_[nativeKey(script, function)] = std::move(entry);
}

OverrideResult Runtime::tryOverride(const Instance& instance, const std::string& function,
                                    const std::vector<Value>& args) {
    const auto found = overrides_.find(nativeKey(instance.script, function));
    if (found == overrides_.end()) return OverrideResult::notRegistered();
    const pex::PexObject* object = findObject(instance.script);
    const pex::PexFunction* declared =
        object == nullptr ? nullptr : findFunctionInHierarchy(*this, *object, instance.state, function);
    if (declared == nullptr) {
        overridesRefused_ += 1;
        return OverrideResult::refused("the script does not define " + function);
    }
    if (declared->params.size() != args.size() ||
        (found->second.parameterCount != -1 &&
         static_cast<std::size_t>(found->second.parameterCount) != args.size())) {
        overridesRefused_ += 1;
        return OverrideResult::refused("the override argument count does not match " + function);
    }
    OverrideResult result = found->second.handler(objectValue(instance.id, instance.script, instance.state),
                                                  function, args);
    switch (result.outcome) {
        case OverrideOutcome::Handled:
            overridesHandled_ += 1;
            break;
        case OverrideOutcome::Declined:
            overridesDeclined_ += 1;
            break;
        case OverrideOutcome::Refused:
            overridesRefused_ += 1;
            break;
        case OverrideOutcome::NotRegistered:
            break;
    }
    return result;
}

const NativeRegistration* Runtime::findNative(const std::string& script, const std::string& function,
                                              std::string& ownerScript) const {
    for (const std::map<std::string, NativeRegistration>* table : {&natives_, &builtins_}) {
        std::string current = script;
        for (int hop = 0; hop < kMaxInheritanceHops; ++hop) {
            const auto found = table->find(nativeKey(current, function));
            if (found != table->end()) {
                ownerScript = current;
                return &found->second;
            }
            const pex::PexObject* object = findObject(current);
            if (object == nullptr || object->parentClassName.empty()) break;
            current = object->parentClassName;
        }
    }
    return nullptr;
}

const pex::PexObject* Runtime::findObject(const std::string& name) const {
    for (const pex::PexObject* object : scripts_) {
        if (object != nullptr && sameName(object->name, name)) return object;
    }
    return nullptr;
}

bool Runtime::getVariable(const ObjectRef& object, const std::string& name, Value& out,
                          Status& status) {
    Instance* instance = instanceFor(object);
    if (instance == nullptr) {
        status = Status::UnknownIdentifier;
        return false;
    }
    const auto found = instance->variables.find(fold(name));
    if (found == instance->variables.end()) {
        status = Status::UnknownIdentifier;
        return false;
    }
    out = found->second;
    return true;
}

bool Runtime::setVariable(const ObjectRef& object, const std::string& name, const Value& value,
                          Status& status) {
    Instance* instance = instanceFor(object);
    if (instance == nullptr) {
        status = Status::UnknownIdentifier;
        return false;
    }
    instance->variables[fold(name)] = value;
    return true;
}

bool Runtime::getProperty(const ObjectRef& object, const std::string& name, Value& out,
                          Status& status) {
    if ((object.handle & kEngineHandleBit) != 0) {
        if (!engineHooks_.get) {
            status = Status::UnknownIdentifier;
            return false;
        }
        return engineHooks_.get(object, name, out, status);
    }
    Instance* instance = instanceFor(object);
    if (instance == nullptr) {
        status = Status::UnknownIdentifier;
        return false;
    }
    const auto found = instance->properties.find(fold(name));
    if (found == instance->properties.end()) {
        status = Status::UnknownIdentifier;
        return false;
    }
    out = found->second;
    return true;
}

bool Runtime::setProperty(const ObjectRef& object, const std::string& name, const Value& value,
                          Status& status) {
    if ((object.handle & kEngineHandleBit) == 0) {
        status = Status::UnknownIdentifier;
        return false;
    }
    if (engineHooks_.set) return engineHooks_.set(object, name, value, status);
    nativeTargetRefusals_ += 1;
    status = Status::HostError;
    return false;
}

bool Runtime::callNative(const std::string& script, const std::string& function,
                         const std::vector<Value>& args, Value& out, Status& status) {
    const Value none = noneValue();
    NativeResult native;
    if (!callNativeEx(NativeCall{none, script, function, args, false}, native)) {
        status = native.status;
        return false;
    }
    if (native.latentToken != 0) {
        status = Status::HostError;
        return false;
    }
    out = std::move(native.value);
    return true;
}

bool Runtime::callLatent(const std::string& script, const std::string& function,
                         const std::vector<Value>& args, Status& status, std::uint64_t& token) {
    const Value none = noneValue();
    NativeResult native;
    if (!callNativeEx(NativeCall{none, script, function, args, true}, native)) {
        status = native.status;
        token = 0;
        return false;
    }
    status = native.status;
    token = native.latentToken;
    return token != 0;
}

bool Runtime::callNativeEx(const NativeCall& call, NativeResult& result) {
    std::string owner;
    const NativeRegistration* registration = findNative(call.script, call.function, owner);
    if (registration == nullptr) {
        result.status = Status::FunctionNotFound;
        return false;
    }
    if (call.mayPark && registration->latent && !registration->invoke && registration->begin) {
        Status beginStatus = Status::Ok;
        const std::uint64_t token = registration->begin(call.args, beginStatus);
        if (token != 0) {
            result = NativeResult{};
            result.latentToken = token;
            return true;
        }
    }
    const bool accepted = registration->invoke ? nativeTargetAccepted(*registration, owner, call.self)
                                              : registration->kind == NativeTargetKind::Static;
    if (!accepted) {
        nativeTargetRefusals_ += 1;
        result.status = Status::HostError;
        return false;
    }
    if (registration->invoke) return registration->invoke(call, result);
    if (!registration->body) {
        result.status = Status::FunctionNotFound;
        return false;
    }
    const Value none = noneValue();
    Value out;
    Status status = Status::Ok;
    if (!registration->body(none, call.args, out, status)) {
        result.status = status;
        return false;
    }
    result = NativeResult{};
    result.value = std::move(out);
    return true;
}

bool Runtime::nativeTargetAccepted(const NativeRegistration& registration, const std::string& declaringScript,
                                   const Value& self) const {
    if (registration.kind == NativeTargetKind::Static) return true;
    if (self.type != ValueType::Object || self.object == nullptr || self.object->handle == 0) return false;
    const std::uint64_t handle = self.object->handle;
    if (registration.kind == NativeTargetKind::EngineObject) {
        if ((handle & kEngineHandleBit) != 0) {
            return registration.requiredScript.empty() || scriptInherits(self.object->type, registration.requiredScript);
        }
        if (!registration.acceptScriptInstance) return false;
        const Instance* instance = findInstance(handle);
        if (instance == nullptr || instance->detached || !sameName(instance->script, self.object->type)) return false;
        if (!scriptInherits(instance->script, declaringScript)) return false;
        return registration.requiredScript.empty() || scriptInherits(instance->script, registration.requiredScript);
    }
    if ((handle & kEngineHandleBit) != 0) return false;
    const Instance* instance = findInstance(handle);
    if (instance == nullptr || instance->detached || !sameName(instance->script, self.object->type)) return false;
    return registration.requiredScript.empty() || scriptInherits(instance->script, registration.requiredScript);
}

bool Runtime::scriptInherits(const std::string& script, const std::string& ancestor) const {
    std::string current = script;
    for (int hop = 0; hop <= kMaxInheritanceHops && !current.empty(); ++hop) {
        if (sameName(current, ancestor)) return true;
        const pex::PexObject* object = findObject(current);
        if (object == nullptr) return false;
        current = object->parentClassName;
    }
    return false;
}

std::uint64_t Runtime::beginWait() {
    while (usedTokens_.count(nextToken_) != 0) nextToken_ += 1;
    const std::uint64_t token = nextToken_;
    nextToken_ += 1;
    issued_.insert(token);
    return token;
}

void Runtime::releaseWait(std::uint64_t token) {
    if (issued_.erase(token) != 0) early_.erase(token);
}

const pex::PexProperty* Runtime::findAutoProperty(const std::string& script, const std::string& name) const {
    std::string current = script;
    for (int hop = 0; hop < kMaxInheritanceHops && !current.empty(); ++hop) {
        const pex::PexObject* object = findObject(current);
        if (object == nullptr) return nullptr;
        for (const pex::PexProperty& property : object->properties) {
            if (!sameName(property.name, name)) continue;
            return property.isAutoVar() && !property.autoVarName.empty() ? &property : nullptr;
        }
        current = object->parentClassName;
    }
    return nullptr;
}

void Runtime::setEngineObjectHooks(EngineObjectHooks hooks) { engineHooks_ = std::move(hooks); }

void Runtime::setEngineCastHook(EngineCastHook hook) { castHook_ = std::move(hook); }

bool Runtime::castEngineHandle(const ObjectRef& object, const std::string& targetType, Value& out) {
    if (!castHook_) return false;
    std::uint64_t proposed = 0;
    if (!castHook_(object, targetType, proposed)) return false;
    if ((proposed & kEngineHandleBit) != 0) return false;
    const Instance* instance = findInstance(proposed);
    if (instance == nullptr || instance->detached || !scriptInherits(instance->script, targetType)) return false;
    out = objectValue(instance->id, instance->script, instance->state);
    return true;
}

bool Runtime::setState(ObjectRef& object, const std::string& state, Status& status) {
    object.state = state;
    Instance* instance = instanceFor(object);
    if (instance != nullptr) instance->state = state;
    status = Status::Ok;
    return true;
}

std::string Runtime::getState(const ObjectRef& object) {
    const Instance* instance = instanceFor(object);
    return instance == nullptr ? object.state : instance->state;
}

bool Runtime::gate(std::string_view key) { return !gate_ || gate_(key); }

std::size_t Runtime::readyCount() const { return ready_.size(); }

std::size_t Runtime::waitingCount() const { return waiting_.size(); }

}
