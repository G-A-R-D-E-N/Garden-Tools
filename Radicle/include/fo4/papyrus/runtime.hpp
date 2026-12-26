#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "fo4/core/formid.hpp"
#include "fo4/papyrus/pure_ctda.hpp"
#include "fo4/papyrus/value.hpp"
#include "fo4/pex/pex.hpp"

namespace fo4::env {
class Environment;
}

namespace fo4::papyrus {

enum class Lifecycle : std::uint8_t {
    NotInitialized = 0,
    Initializing = 1,
    Ready = 2,
    Failed = 3,
};

enum class OnInitArrivalPolicy : std::uint8_t {
    Refuse = 0,
    QueueAsApproximation = 1,
};

enum class NativeTargetKind : std::uint8_t {
    Static = 0,
    ScriptInstance = 1,
    EngineObject = 2,
};

enum class OverrideOutcome : std::uint8_t {
    NotRegistered = 0,
    Declined = 1,
    Handled = 2,
    Refused = 3,
};

struct OverrideResult {
    OverrideOutcome outcome{OverrideOutcome::NotRegistered};
    Value value;
    std::string reason;

    static OverrideResult notRegistered();
    static OverrideResult declined(std::string reason = {});
    static OverrideResult handled(Value value);
    static OverrideResult refused(std::string reason);
};

// Invariant: an override is consulted only at a bytecode entry point of an attached instance.
using OverrideHandler =
    std::function<OverrideResult(const Value& self, const std::string& function, const std::vector<Value>& args)>;

struct NativeRegistration {
    NativeTargetKind kind{NativeTargetKind::Static};
    std::string requiredScript;
    std::function<bool(const Value& target, const std::vector<Value>& args, Value& out, Status& status)> body;
    // Invariant: a latent registration returns a token above zero from begin; completeLatent resumes it.
    bool latent{false};
    std::function<std::uint64_t(const std::vector<Value>& args, Status& status)> begin;
    std::function<bool(const NativeCall& call, NativeResult& result)> invoke;
    bool acceptScriptInstance{false};
};

inline constexpr std::uint64_t kEngineHandleBit = std::uint64_t{1} << 63;

struct EngineObjectHooks {
    std::function<bool(const ObjectRef& object, const std::string& name, Value& out, Status& status)> get;
    std::function<bool(const ObjectRef& object, const std::string& name, const Value& value, Status& status)> set;
};

// Invariant: a cast hook proposes the InstanceId of an attached script instance for an engine-bit handle; Runtime validates it.
using EngineCastHook = std::function<bool(const ObjectRef& object, const std::string& targetType, std::uint64_t& instance)>;

enum class NativeBinding : std::uint8_t {
    None = 0,
    Host = 1,
    BuiltIn = 2,
};

// Invariant: the environment is borrowed and must outlive the Runtime or the next setFormData call.
struct FormData {
    const env::Environment* environment{nullptr};
    std::function<std::optional<FormKey>(const ObjectRef& object)> keyOf;
    std::function<std::optional<std::uint64_t>(const FormKey& key)> handleFor;
};

using InstanceId = std::uint64_t;

enum class AttachRefusal : std::uint8_t {
    None = 0,
    UnknownScript = 1,
    EmptyPropertyName = 2,
    DuplicatePropertyName = 3,
};

struct AttachResult {
    std::optional<InstanceId> instance;
    AttachRefusal refusal{AttachRefusal::None};
    std::string reason;
};

enum class CallState : std::uint8_t {
    Pending = 0,
    Waiting = 1,
    Done = 2,
    Failed = 3,
    Dropped = 4,
};

struct CallRecord {
    CallState state{CallState::Pending};
    Status status{Status::Ok};
    Value value;
    std::size_t instructions{0};
    std::string detail;
};

struct InstanceSnapshot {
    InstanceId id{0};
    OwnerId owner;
    std::string script;
    std::string state;
    std::map<std::string, Value> variables;
    bool initialized{false};
};

struct InstanceRestore {
    InstanceId id{0};
    std::string state;
    std::map<std::string, Value> variables;
    bool initialized{false};
    std::set<std::string> dispatched;
};

struct InstanceEvent {
    InstanceId instance{0};
    std::string function;
    std::vector<Value> arguments;
};

struct NativeDiagnostic {
    std::string script;
    std::string function;
    Value self;
    std::vector<Value> args;
    InstanceId callerInstance{0};
    OwnerId callerOwner;
    std::string callerScript;
    std::string callerFunction;
    std::int32_t line{0};
    bool declared{false};
};

struct UnboundNativeHit {
    std::string script;
    std::string function;
    std::uint64_t count{0};
};

struct UnboundDeclaredNative {
    std::string script;
    std::string function;
    std::uint64_t hits{0};
};

struct UndispatchedEvent {
    InstanceId instance{0};
    OwnerId owner;
    std::string script;
    std::string event;
};

struct SchedulerStepResult {
    std::int32_t spent{0};
    std::int32_t completed{0};
    std::int32_t parked{0};
    std::int32_t paused{0};
    std::int32_t refused{0};
    std::int32_t dropped{0};
    std::int32_t waiting{0};
};

// Invariant: one Runtime owns the script set, instances, scheduler and registries; an instance runs OnInit once and fails closed.
class Runtime final : private Host {
public:
    explicit Runtime(std::vector<const pex::PexObject*> scripts);
    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;
    ~Runtime() override = default;

    void setGate(std::function<bool(std::string_view)> gate);
    void setOnInitArrivalPolicy(OnInitArrivalPolicy policy);
    void setEngineObjectHooks(EngineObjectHooks hooks);
    void setEngineCastHook(EngineCastHook hook);
    void setMaxParksPerEvent(std::int32_t parks) { maxParksPerEvent_ = parks; }
    void setSkipUnboundNatives(bool skip) { skipUnboundNatives_ = skip; }
    void addScript(const pex::PexObject* object);

    std::optional<InstanceId> attach(const std::string& scriptName, const OwnerId& owner,
                                     std::map<std::string, Value> properties = {});
    // Invariant: all or nothing; a refusal leaves no instance behind and does not consume an instance id.
    AttachResult attachWithProperties(const std::string& scriptName, const OwnerId& owner,
                                      const std::vector<std::pair<std::string, Value>>& properties);
    std::optional<Value> instanceProperty(InstanceId instance, const std::string& name) const;
    bool detach(InstanceId instance);
    std::optional<InstanceId> instanceForOwner(const OwnerId& owner) const;
    std::vector<InstanceId> instancesForOwner(const OwnerId& owner) const;
    bool hasScript(const std::string& name) const;
    bool hasInvalidParentChain(const std::string& name) const;
    bool instanceDeclares(InstanceId instance, const std::string& function) const;
    bool instanceDetached(InstanceId instance) const;
    void parkOwner(const OwnerId& owner);
    void unparkOwner(const OwnerId& owner);
    bool ownerParked(const OwnerId& owner) const;
    FanOutReport fanOutEvent(const OwnerId& owner, const std::string& eventName,
                             const std::vector<Value>& args);
    FanOutReport broadcastEvent(const std::string& eventName, const std::vector<Value>& args);

    Lifecycle lifecycle(InstanceId instance) const;
    const std::string& failure(InstanceId instance) const;
    const std::string& instanceScript(InstanceId instance) const;
    std::optional<Value> instanceVariable(InstanceId instance, const std::string& name) const;
    bool setInstanceVariable(InstanceId instance, const std::string& name, const Value& value);
    const std::string& instanceState(InstanceId instance) const;
    std::optional<OwnerId> instanceOwner(InstanceId instance) const;

    Status initialize(InstanceId instance);
    // Invariant: for an instance restored from a save; it becomes Ready without OnInit running again.
    Status markInitialized(InstanceId instance);
    Status sendEvent(InstanceId instance, const std::string& function, std::vector<Value> args = {});
    std::uint64_t submitCall(InstanceId instance, const std::string& function, std::vector<Value> args, Status& status,
                             bool track = true);
    bool takeResult(std::uint64_t ticket, bool consume, CallRecord& out);
    std::vector<InstanceId> instanceIds() const;
    // Invariant: a step that is already running (a native callback reached here) runs nothing and returns an empty result.
    SchedulerStepResult runStep(std::int32_t budget);
    // Invariant: runs one slice of the ready call with this ticket and moves no other call; nullopt when it is not ready or a step is already running.
    std::optional<SchedulerStepResult> runCall(std::uint64_t ticket, std::int32_t budget);
    bool stepping() const { return stepping_; }
    bool completeLatent(std::uint64_t token, const Value& value);
    std::uint64_t beginWait();
    void releaseWait(std::uint64_t token);

    void registerNative(std::string script, std::string function, NativeRegistration registration);
    bool tryRegisterNative(std::string script, std::string function, NativeRegistration registration);
    // Invariant: answers as a call dispatches, so a registration on an ancestor script of `script` counts as bound.
    bool isNativeBound(const std::string& script, const std::string& function) const;
    // Invariant: a host registration anywhere in the inheritance chain wins over every built-in.
    NativeBinding nativeBinding(const std::string& script, const std::string& function) const;
    // Invariant: a null environment removes the record-backed built-ins; the pure built-ins stay.
    void setFormData(FormData data);
    // Evaluates pure ESM/data CTDA rows using this Runtime's FormData environment and live GlobalVariable overrides.
    env::ConditionEvaluation evaluatePureConditions(const env::RecordRef& ownerRecord,
                                                    std::span<const CtdaCondition> rows,
                                                    PureCtdaContext context = {}) const;
    // Invariant: diagnostics are on by default; disabling them stops the callback and empties undispatchedEvents.
    void setNativeDiagnostics(std::function<void(const NativeDiagnostic&)> callback);
    void setDiagnosticsEnabled(bool enabled);
    std::vector<UndispatchedEvent> undispatchedEvents() const;
    // Invariant: counts unbound natives only while diagnostics are enabled, callback or not.
    std::vector<UnboundNativeHit> unboundNativeHits() const;
    void resetUnboundNativeHits();
    // Invariant: lists each native a loaded pex declares that has no binding, sorted by case-folded script then function; hits sums the unbound calls counted against the declaring script or a script that inherits it.
    std::vector<UnboundDeclaredNative> unboundDeclaredNatives() const;
    void registerOverride(std::string script, std::string function, std::int32_t parameterCount,
                          OverrideHandler handler);

    std::vector<SavedThread> captureThreads() const;

    // Invariant: lists the live (not detached) instances in ascending id with their mutable state copied.
    std::vector<InstanceSnapshot> snapshotInstances() const;
    // Invariant: the type of a variable declared by the script or an ancestor, nullopt when no pex declares it.
    std::optional<std::string> declaredVariableType(const std::string& script, const std::string& name) const;
    bool declaresState(const std::string& script, const std::string& state) const;
    Status coerceValue(const Value& value, const std::string& declaredType, Value& out);
    // Invariant: every id exists and is live; the commit only moves values in, so it cannot fail halfway.
    void commitInstances(std::vector<InstanceRestore>& plan) noexcept;
    // Invariant: the calls queued for live instances that have not started, in run order.
    std::vector<InstanceEvent> snapshotEvents() const;
    void reserveEvents(std::size_t count) { ready_.reserve(ready_.size() + count); }
    // Requires: reserveEvents(events.size()) since the last queued call.
    void commitEvents(std::vector<InstanceEvent>& events) noexcept;

    RegistrationRegistry& registrations() { return registrations_; }
    const RegistrationRegistry& registrations() const { return registrations_; }
    OwnerRegistry& owners() { return owners_; }

    std::size_t readyCount() const;
    std::size_t waitingCount() const;
    std::int32_t completedEvents() const { return completedEvents_; }
    std::int32_t parkedEvents() const { return parkedEvents_; }
    std::int32_t pausedEvents() const { return pausedEvents_; }
    std::int32_t refusedEvents() const { return refusedEvents_; }
    std::int32_t droppedEvents() const { return droppedEvents_; }
    std::int32_t waitingEvents() const { return waitingEvents_; }
    std::int32_t refusedCompletions() const { return refusedCompletions_; }
    std::int32_t queuedDuringOnInit() const { return queuedDuringOnInit_; }
    std::int32_t nativeTargetRefusals() const { return nativeTargetRefusals_; }
    std::int32_t overridesHandled() const { return overridesHandled_; }
    std::int32_t overridesDeclined() const { return overridesDeclined_; }
    std::int32_t overridesRefused() const { return overridesRefused_; }

private:
    struct QueuedCall {
        std::string function;
        std::vector<Value> arguments;
        std::uint64_t ticket{0};
    };

    struct Instance {
        InstanceId id{0};
        OwnerId owner;
        std::string script;
        std::string state;
        std::map<std::string, Value> properties;
        std::map<std::string, Value> variables;
        Lifecycle lifecycle{Lifecycle::NotInitialized};
        std::string failure;
        bool detached{false};
        std::vector<QueuedCall> queued;
        std::set<std::string> dispatched;
        std::uint64_t lockOwner{0};
        std::uint32_t lockDepth{0};
    };

    struct Execution {
        InstanceId instance{0};
        std::string function;
        std::vector<Value> arguments;
        std::unique_ptr<Interpreter> interpreter;
        std::int32_t parks{0};
        std::size_t lastInstructions{0};
        std::optional<std::uint64_t> resumeToken;
        std::optional<Value> resumeValue;
        std::uint64_t ticket{0};
        std::uint64_t executionId{0};
        bool isOnInit{false};
        bool holdsLock{false};
    };

    struct Waiting {
        Execution execution;
        std::optional<Value> completion;
    };

    const pex::PexObject* findObject(const std::string& name) const override;
    bool getProperty(const ObjectRef& object, const std::string& name, Value& out,
                     Status& status) override;
    bool setProperty(const ObjectRef& object, const std::string& name, const Value& value,
                     Status& status) override;
    bool getVariable(const ObjectRef& object, const std::string& name, Value& out,
                     Status& status) override;
    bool setVariable(const ObjectRef& object, const std::string& name, const Value& value,
                     Status& status) override;
    bool castEngineHandle(const ObjectRef& object, const std::string& targetType, Value& out) override;
    bool callNative(const std::string& script, const std::string& function,
                    const std::vector<Value>& args, Value& out, Status& status) override;
    bool callLatent(const std::string& script, const std::string& function,
                    const std::vector<Value>& args, Status& status, std::uint64_t& token) override;
    bool callNativeEx(const NativeCall& call, NativeResult& result) override;
    bool setState(ObjectRef& object, const std::string& state, Status& status) override;
    std::string getState(const ObjectRef& object) override;
    void unboundNative(const UnboundNativeSite& site) override;
    bool skipUnboundNative(const std::string& script, const std::string& function) const override {
        return skipUnboundNatives_ && nativeBinding(script, function) == NativeBinding::None;
    }
    bool gate(std::string_view key) override;

    Instance* findInstance(InstanceId instance);
    const Instance* findInstance(InstanceId instance) const;
    Instance* instanceFor(const ObjectRef& object);
    bool nativeTargetAccepted(const NativeRegistration& registration, const std::string& declaringScript,
                              const Value& self) const;
    bool scriptInherits(const std::string& script, const std::string& ancestor) const;
    OverrideResult tryOverride(const Instance& instance, const std::string& function,
                               const std::vector<Value>& args);
    const NativeRegistration* findNative(const std::string& script, const std::string& function,
                                         std::string& ownerScript) const;
    void drainQueued(Instance& instance);
    void refuseQueued(Instance& instance);
    void completeOnInit(Instance& instance);
    void failOnInit(Instance& instance, Status status);
    bool isLockedByOther(const Instance& instance, std::uint64_t owner) const;
    bool acquireInstanceLock(Instance& instance, std::uint64_t owner);
    void releaseInstanceLock(Instance& instance, std::uint64_t owner, bool releaseAll = false);
    std::uint64_t openCall();
    void settleCall(std::uint64_t ticket, CallState state, Status status, Value value = Value{},
                    std::size_t instructions = 0, std::string detail = {});
    void trimResults();
    std::int32_t runSlice(Execution execution, Instance& instance, std::size_t share, SchedulerStepResult& step);
    const pex::PexProperty* findAutoProperty(const std::string& script, const std::string& name) const;
    void fanOutOwner(FanOutReport& report, const OwnerId& owner, const std::vector<Value>& args);

    std::vector<const pex::PexObject*> scripts_;
    std::map<InstanceId, Instance> instances_;
    std::set<OwnerId> parked_;
    InstanceId nextInstance_{1};
    std::function<bool(std::string_view)> gate_;
    OnInitArrivalPolicy onInitPolicy_{OnInitArrivalPolicy::Refuse};
    std::int32_t maxParksPerEvent_{0};
    bool skipUnboundNatives_{false};
    std::map<std::string, NativeRegistration> natives_;
    std::map<std::string, NativeRegistration> builtins_;
    std::vector<std::string> formBuiltins_;
    FormData formData_;
    std::shared_ptr<std::map<FormKey, float>> globalValues_;
    std::function<void(const NativeDiagnostic&)> nativeDiagnostics_;
    bool diagnosticsEnabled_{true};
    std::map<std::string, UnboundNativeHit> unboundHits_;
    struct OverrideEntry {
        std::int32_t parameterCount{-1};
        OverrideHandler handler;
    };
    std::map<std::string, OverrideEntry> overrides_;
    std::vector<Execution> ready_;
    std::map<std::uint64_t, Waiting> waiting_;
    std::map<std::uint64_t, bool> usedTokens_;
    std::uint64_t nextToken_{1};
    std::set<std::uint64_t> issued_;
    std::map<std::uint64_t, Value> early_;
    std::map<std::uint64_t, CallRecord> results_;
    std::uint64_t nextTicket_{1};
    std::uint64_t nextExecutionId_{1};
    EngineObjectHooks engineHooks_;
    EngineCastHook castHook_;
    RegistrationRegistry registrations_;
    OwnerRegistry owners_;
    std::int32_t completedEvents_{0};
    std::int32_t parkedEvents_{0};
    std::int32_t pausedEvents_{0};
    std::int32_t refusedEvents_{0};
    std::int32_t droppedEvents_{0};
    std::int32_t waitingEvents_{0};
    std::int32_t refusedCompletions_{0};
    std::int32_t queuedDuringOnInit_{0};
    std::int32_t nativeTargetRefusals_{0};
    bool stepping_{false};
    std::int32_t overridesHandled_{0};
    std::int32_t overridesDeclined_{0};
    std::int32_t overridesRefused_{0};
};

}  // namespace fo4::papyrus

namespace fo4::papyrus {

enum class InstanceStateRefusal : std::uint8_t {
    None = 0,
    Malformed = 1,
    NotFound = 2,
    TypeMismatch = 3,
    Busy = 4,
    Ambiguous = 5,
};

struct InstanceStateResult {
    InstanceStateRefusal refusal{InstanceStateRefusal::None};
    std::string reason;

    bool ok() const { return refusal == InstanceStateRefusal::None; }
};

struct InstanceStateCapture {
    std::string blob;
    std::string digest;
    std::vector<std::uint64_t> engineHandles;
};

struct InstanceIdentity {
    OwnerId owner;
    std::string script;
};

// Invariant: skipUnknown counts unknown instances, states, variables and unresolvable references instead of refusing; it never relaxes parsing or type checks.
// Invariant: a set only restores those identities and leaves every other instance untouched and uncounted; an empty set restores nothing.
struct InstanceStateOptions {
    bool skipUnknown{false};
    std::optional<std::vector<InstanceIdentity>> only;
    std::map<std::uint64_t, std::uint64_t> engineRemap;
};

struct InstanceStateReport {
    std::int32_t instances{0};
    std::int32_t variables{0};
    std::int32_t skippedInstances{0};
    std::int32_t skippedVariables{0};
    std::int32_t unboundReferences{0};

    std::string toReport() const;
};

// Invariant: instances are identified by owner and script, never by runtime id; the blob and digest do not depend on attach order.
InstanceStateResult captureInstanceState(const Runtime& runtime, InstanceStateCapture& out);

struct InstanceStatePlan {
    std::vector<InstanceRestore> entries;
    std::vector<InstanceEvent> events;
};

// Invariant: stage changes nothing; commit cannot fail, so every other fallible step goes between them.
InstanceStateResult stageInstanceState(Runtime& runtime, std::string_view blob, const InstanceStateOptions& options,
                                       InstanceStatePlan& staged, InstanceStateReport& report);
void commitInstanceState(Runtime& runtime, InstanceStatePlan& staged) noexcept;

// Invariant: all or nothing; any refusal leaves the runtime untouched.
InstanceStateResult restoreInstanceState(Runtime& runtime, std::string_view blob, const InstanceStateOptions& options,
                                         InstanceStateReport& report);

}  // namespace fo4::papyrus
