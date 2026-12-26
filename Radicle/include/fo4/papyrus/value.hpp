#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/papyrus/diagnostic.hpp"
#include "fo4/pex/pex.hpp"
#include "fo4/save/papyrus_section.hpp"

namespace fo4::papyrus {

enum class OwnerKind : std::uint8_t {
    Form = 0,
    PlacedReference = 1,
    DynamicReference = 2,
    QuestAlias = 3,
    RuntimeInstance = 4,
};

// Invariant: identity is kind plus base form key plus discriminator, so owners of one base form stay distinct.
struct OwnerId {
    OwnerKind kind{OwnerKind::Form};
    std::string baseFormKey;
    std::string discriminator;

    std::string key() const;
    bool operator==(const OwnerId& other) const;
    bool operator!=(const OwnerId& other) const { return !(*this == other); }
    bool operator<(const OwnerId& other) const;

    static OwnerId forForm(std::string baseFormKey);
    static OwnerId forPlacedReference(std::string baseFormKey, std::string reference);
    static OwnerId forDynamicReference(std::string baseFormKey, std::string token);
    static OwnerId forQuestAlias(std::string baseFormKey, std::int32_t aliasId);
    static OwnerId forRuntimeInstance(std::string baseFormKey, std::int64_t instance);
};

// Invariant: every runtime instance of one base form gets a distinct discriminator.
class OwnerRegistry {
public:
    OwnerId allocateRuntimeInstance(const std::string& baseFormKey);
    std::size_t countFor(const std::string& baseFormKey) const;
    const std::vector<OwnerId>& allocated() const { return allocated_; }

private:
    std::map<std::string, std::int64_t> next_;
    std::vector<OwnerId> allocated_;
};

}  // namespace fo4::papyrus

namespace fo4::papyrus {

enum class ValueType : std::uint8_t {
    None = 0,
    String = 1,
    Integer = 2,
    Float = 3,
    Bool = 4,
    Object = 5,
    Array = 6,
    Struct = 7,
};

struct ObjectRef {
    std::uint64_t handle{0};
    std::string type;
    std::string state;
};

struct Array;
struct Struct;

struct Value {
    ValueType type{ValueType::None};
    std::string str;
    std::int32_t integer{0};
    float real{0.0F};
    bool boolean{false};
    std::shared_ptr<ObjectRef> object;
    std::shared_ptr<Array> array;
    std::shared_ptr<Struct> structure;
};

struct Array {
    ValueType elementType{ValueType::None};
    std::string elementTypeName{"Var"};
    std::vector<Value> elements;
};

// Invariant: a struct is a reference value and its members are keyed by the folded name.
struct Struct {
    std::string typeName;
    std::map<std::string, Value> members;
};

Value noneValue();
Value stringValue(std::string text);
Value integerValue(std::int32_t number);
Value floatValue(float number);
Value boolValue(bool flag);
Value objectValue(std::uint64_t handle, std::string type, std::string state);
Value arrayValue(std::shared_ptr<Array> array);
Value structValue(std::shared_ptr<Struct> structure);

bool isNoneLike(const Value& value);
std::string typeName(ValueType type);
ValueType declaredValueType(const std::string& declaredType);
bool isArrayTypeName(const std::string& declaredType);
std::string arrayElementTypeName(const std::string& declaredType);
Value defaultValueFor(const std::string& declaredType);

bool equalValues(const Value& left, const Value& right);
bool orderValues(const Value& left, const Value& right, int& order);
std::string valueToString(const Value& value);
std::string lowerAscii(const std::string& text);
bool sameName(const std::string& left, const std::string& right);

bool castScalar(const Value& source, ValueType target, Value& out);
void parseInteger(const std::string& text, std::int32_t& out);
void parseFloat(const std::string& text, float& out);
bool equalFloats(float left, float right);

}

namespace fo4::papyrus {

enum class FanOutResult : std::uint8_t {
    Delivered = 0,
    Refused = 1,
    SkippedParked = 2,
    NoHandler = 3,
    UnknownOwner = 4,
};

// Invariant: Delivered means the event was queued for the scheduler; a later runStep reports how the handler ran.
struct FanOutOutcome {
    OwnerId owner;
    std::uint64_t instance{0};
    std::string script;
    FanOutResult result{FanOutResult::UnknownOwner};
    Status status{Status::Ok};
    std::string reason;
};

struct FanOutReport {
    std::string eventName;
    std::string handler;
    std::vector<FanOutOutcome> outcomes;
    std::int32_t delivered{0};
    std::int32_t refused{0};
    std::int32_t skippedParked{0};
    std::int32_t noHandler{0};
    std::int32_t unknownOwner{0};

    std::string toReport() const;
    std::string digest() const;
};

// Invariant: a dotted event name Type.Event is handled by ::remote_Type_Event; any other name is its own handler.
std::string eventHandlerName(const std::string& eventName);

const char* fanOutResultName(FanOutResult result);

}  // namespace fo4::papyrus

namespace fo4::papyrus {

enum class RegistrationKind : std::uint8_t {
    CustomEvent = 0,
    Timer = 1,
    RemoteEvent = 2,
};

enum class ClockSource : std::uint8_t {
    RealTime = 0,
    GameTime = 1,
};

// Invariant: a registration keeps its whole payload, so it reads back exactly as it was made.
struct ScriptRegistration {
    RegistrationKind kind{RegistrationKind::CustomEvent};
    std::string eventName;
    double intervalSeconds{0.0};
    bool repeats{false};
    ClockSource clock{ClockSource::RealTime};
    std::optional<OwnerId> source;

    static ScriptRegistration forRemoteEvent(OwnerId source, std::string eventName);
    static ScriptRegistration forCustomEvent(std::string eventName);
    static ScriptRegistration forTimer(double intervalSeconds, bool repeats,
                                       ClockSource clock = ClockSource::RealTime);
};

struct RegistrationEntry {
    std::int64_t handle{0};
    OwnerId owner;
    ScriptRegistration registration;
    double elapsedSeconds{0.0};
    std::int64_t fires{0};
};

// Invariant: only the session owner advances the clock; an unavailable game clock counts timers as unbound.
class RegistrationRegistry {
public:
    static constexpr const char* kSessionOwner = "GameSession";

    explicit RegistrationRegistry(bool gameTimeClockAvailable = false)
        : gameTimeClockAvailable_(gameTimeClockAvailable) {}

    const RegistrationEntry* registerRegistration(const OwnerId& owner, const ScriptRegistration& registration);
    bool unregister(std::int64_t handle);
    std::size_t unregisterAll(const OwnerId& owner);
    std::vector<const RegistrationEntry*> matchCustomEvent(const std::string& eventName) const;
    std::vector<const RegistrationEntry*> matchRemoteEvent(const OwnerId& source, const std::string& eventName) const;
    std::int32_t advance(const std::string& owner, double deltaSeconds, ClockSource clock);
    std::size_t count() const { return entries_.size(); }
    std::int64_t fired() const { return fired_; }
    std::int32_t refusedForeignAdvance() const { return refusedForeignAdvance_; }
    std::int32_t unboundGameTime() const { return unboundGameTime_; }
    bool gameTimeClockAvailable() const { return gameTimeClockAvailable_; }
    const std::vector<RegistrationEntry>& entries() const { return entries_; }

private:
    bool gameTimeClockAvailable_{false};
    std::vector<RegistrationEntry> entries_;
    std::int64_t nextHandle_{1};
    std::int64_t fired_{0};
    std::int32_t refusedForeignAdvance_{0};
    std::int32_t unboundGameTime_{0};
};

}  // namespace fo4::papyrus

namespace fo4::papyrus {

Status arrayCreate(const Value& count, ValueType elementType, std::string elementTypeName,
                   std::size_t maxLength, Value& out);
Status arrayLength(const Value& array, Value& out);
Status arrayGetElement(const Value& array, const Value& index, Value& out);
Status arraySetElement(Value& array, const Value& index, const Value& value);
Status arrayFindElement(const Value& array, const Value& value, const Value& start, bool reverse,
                        Value& out);
Status arrayAdd(Value& array, const Value& value, const Value& count, std::size_t maxLength);
Status arrayInsert(Value& array, const Value& value, const Value& index, std::size_t maxLength);
Status arrayRemoveLast(Value& array);
Status arrayRemove(Value& array, const Value& index, const Value& count);
Status arrayClear(Value& array);

}

namespace fo4::papyrus {

struct NativeCall {
    const Value& self;
    const std::string& script;
    const std::string& function;
    const std::vector<Value>& args;
    bool mayPark{false};
    std::uint64_t callerHandle{0};
};

struct UnboundNativeSite {
    const NativeCall& call;
    const Value& caller;
    const std::string& callerScript;
    const std::string& callerFunction;
    std::int32_t line{0};
    bool declared{false};
};

struct NativeResult {
    Value value;
    Status status{Status::Ok};
    std::uint64_t latentToken{0};
};

class Host {
public:
    virtual ~Host() = default;

    virtual const pex::PexObject* findObject(const std::string& name) const = 0;
    virtual bool getProperty(const ObjectRef& object, const std::string& name, Value& out,
                             Status& status) = 0;
    virtual bool setProperty(const ObjectRef& object, const std::string& name, const Value& value,
                             Status& status) = 0;
    virtual bool callNative(const std::string& script, const std::string& function,
                            const std::vector<Value>& args, Value& out, Status& status) = 0;
    virtual bool callNativeEx(const NativeCall& call, NativeResult& result);

    // Invariant: gate is default-allow; a Host may refuse a semantic key.
    virtual bool gate(std::string_view key);

    // Invariant: setState changes the receiver's state; the default updates the ObjectRef in place.
    virtual bool setState(ObjectRef& object, const std::string& state, Status& status);
    // Invariant: getState is the receiver's live state; an ObjectRef copy of it can be stale.
    virtual std::string getState(const ObjectRef& object);

    // Invariant: a latent call parks the frame with a token above zero; the default is not latent.
    virtual bool callLatent(const std::string& script, const std::string& function,
                            const std::vector<Value>& args, Status& status, std::uint64_t& token);

    virtual bool getVariable(const ObjectRef& object, const std::string& name, Value& out,
                             Status& status);
    virtual bool setVariable(const ObjectRef& object, const std::string& name, const Value& value,
                             Status& status);

    // Invariant: called for a native that answered FunctionNotFound and for a use of None (script "None"); the default ignores it.
    virtual void unboundNative(const UnboundNativeSite& site);

    // Invariant: true makes a declared but unbound native return its type's default instead of failing the call.
    virtual bool skipUnboundNative(const std::string&, const std::string&) const { return false; }

    // Invariant: a Host resolves an engine-bit handle to an attached script instance of targetType; the default declines.
    virtual bool castEngineHandle(const ObjectRef& object, const std::string& targetType, Value& out);
};

}

namespace fo4::papyrus {

struct SavedFrame {
    std::string script;
    std::string fingerprint;
    std::string state;
    std::string function;
    std::int32_t pc{0};
    std::vector<std::string> locals;
    std::string destination;
};

struct SavedThread {
    std::string ownerKey;
    std::string script;
    std::string fingerprint;
    std::string function;
    std::int32_t pc{0};
    std::vector<std::string> locals;
    std::optional<std::int64_t> waitingToken;
    std::optional<std::string> waitingNative;
    std::vector<SavedFrame> frames;
};

struct SavedRegistration {
    std::string ownerKey;
    std::string kind;
    std::string eventName;
    double interval{0.0};
    bool repeats{false};
    std::string clock;
    std::string sourceKey;
};

struct SavedTimer {
    std::string ownerKey;
    std::string eventName;
    double elapsed{0.0};
    std::int64_t fires{0};
};

struct SavedObjective {
    std::string ownerKey;
    std::int32_t index{0};
    std::int32_t state{0};
};

// Invariant: a RemoteEvent registration needs a non-blank sourceKey; capture, serialize, deserialize and restore refuse one without.
// Invariant: version 2 is the only serialized form; capture sorts every list so the text and digest are stable.
struct SaveState {
    static constexpr std::int32_t kVersion = 2;

    std::int32_t version{kVersion};
    std::vector<SavedThread> threads;
    std::vector<SavedRegistration> registrations;
    std::vector<SavedTimer> timers;
    std::vector<SavedObjective> objectives;

    std::string serialize() const;
    std::string digest() const;
    static std::optional<SaveState> deserialize(std::string_view json, std::string& error);
};

SaveState captureSaveState(std::vector<SavedThread> threads, std::vector<SavedRegistration> registrations,
                           std::vector<SavedTimer> timers, std::vector<SavedObjective> objectives);

enum class ThreadRestoreState : std::uint8_t {
    Resumed = 0,
    RejectedChangedScript = 1,
    RejectedUnknownScript = 2,
    RejectedLatentWait = 3,
};

struct ThreadRestore {
    std::string ownerKey;
    std::string script;
    ThreadRestoreState state{ThreadRestoreState::RejectedUnknownScript};
    std::string reason;
};

struct RestoreReport {
    std::vector<ThreadRestore> threads;
    std::int32_t resumed{0};
    std::int32_t rejected{0};
    std::vector<SavedRegistration> registrations;
    std::vector<SavedTimer> timers;
    std::vector<SavedObjective> objectives;

    std::string toReport() const;
    std::string digest() const;
};

// Invariant: a thread resumes on matching script and frame fingerprints, including pending latent waits (not reattached to a Runtime); an absent or changed script is rejected.
RestoreReport restoreSaveState(const SaveState& state,
                               const std::map<std::string, std::string>& currentFingerprints);

// Invariant: the fingerprint covers every instruction, state, function, property, variable and struct.
std::string scriptFingerprint(const pex::PexObject& object);

using BinarySaveSectionHeader = fo4::save::PapyrusSectionHeader;
using BinaryScriptDefHeader = fo4::save::PapyrusScriptDefHeader;
using BinaryScriptInstanceHeader = fo4::save::PapyrusScriptInstanceHeader;

inline bool parseBinarySaveSectionHeader(std::span<const std::byte> section_bytes,
                                         BinarySaveSectionHeader& out,
                                         std::string& error) {
    return fo4::save::parse_papyrus_section_header(section_bytes, out, error);
}

}  // namespace fo4::papyrus

namespace fo4::papyrus {

inline constexpr int kMaxInheritanceHops = 64;

struct Limits {
    std::size_t maxInstructions{200000};
    std::size_t maxCallDepth{64};
    std::size_t maxArrayLength{128};
    std::size_t maxStringLength{1048576};
};

struct ThreadSnapshot {
    std::string function;
    std::int32_t pc{0};
    std::vector<std::string> locals;
    std::optional<std::uint64_t> latentToken;
    std::string latentNative;
    std::vector<SavedFrame> frames;
};

struct Result {
    Status status{Status::Ok};
    Value value;
    std::size_t instructions{0};
    std::size_t callDepth{0};
    std::uint64_t latentToken{0};
    std::string detail;

    bool ok() const { return status == Status::Ok; }
};

class Interpreter {
public:
    explicit Interpreter(Host& host, Limits limits = Limits{});

    Status coerce(const Value& value, const std::string& declaredType, Value& out) const;

    Interpreter(const Interpreter&) = delete;
    Interpreter& operator=(const Interpreter&) = delete;

    Result runFunction(const std::string& scriptName, const std::string& functionName,
                       const std::vector<Value>& args = {});
    Result runFunction(const Value& self, const std::string& functionName,
                       const std::vector<Value>& args = {});
    Result runObjectFunction(const pex::PexObject& object, const pex::PexFunction& function,
                             const Value& self, const std::vector<Value>& args = {});
    // Invariant: a slice budget is per call and never more than Limits::maxInstructions in total.
    Result startFunction(const std::string& scriptName, const std::string& functionName,
                         const std::vector<Value>& args, std::size_t sliceBudget);
    Result startFunction(const Value& self, const std::string& functionName,
                         const std::vector<Value>& args, std::size_t sliceBudget);
    Result resumeSlice(std::size_t sliceBudget);
    // Invariant: only the token the run reported resumes it, and a value resumes it exactly once.
    Result completeLatent(std::uint64_t token, const Value& value, std::size_t sliceBudget);
    bool suspended() const { return !frames_.empty(); }
    ThreadSnapshot snapshot() const;
    std::uint64_t latentToken() const { return latentToken_; }
    void abort();

private:
    struct Slot {
        std::string name;
        std::string declaredType;
        Value value;
    };

    struct StateTransition {
        Value receiver;
        std::string oldState;
        std::string newState;
    };

    struct Frame {
        const pex::PexObject* object{nullptr};
        const pex::PexFunction* function{nullptr};
        std::string state;
        Value self;
        pex::PexValue destination;
        std::vector<Slot> slots;
        std::size_t ip{0};
        std::optional<StateTransition> stateTransition;
    };

    Result run(const pex::PexObject* object, const pex::PexFunction& function, const std::string& state,
               const Value& self, const std::vector<Value>& args);
    Status runLoop(std::size_t sliceBudget);
    Result finish(Status status) const;
    Status suspendLatent(const pex::PexValue& destination, std::uint64_t token,
                         const std::string& native);
    Status execute(const pex::PexInstruction& instruction, Frame& frame, std::size_t& next);
    Status invoke(Frame& frame, const Value& self, const pex::PexObject* script,
                  const std::string& state, const std::string& nativeScript,
                  const std::string& functionName, const pex::PexValue& destination,
                  const std::vector<Value>& args);
    void reportUnbound(const Frame& frame, const NativeCall& call, bool declared);
    void reportUnboundEntry(const NativeCall& call, Status status);
    Status noneReceiver(Frame& frame, const std::string& member, const std::vector<Value>& args,
                        const pex::PexValue& destination);
    Status pushFrame(const pex::PexObject* object, const pex::PexFunction& function,
                     const std::string& state, const Value& self, const pex::PexValue& destination,
                     const std::vector<Value>& args);
    void popFrame(const Value& value);
    Status readOperand(Frame& frame, const pex::PexValue& operand, Value& out);
    Status readPair(Frame& frame, const pex::PexValue& left, const pex::PexValue& right,
                    Value& leftValue, Value& rightValue);
    Status readIntegerOperand(Frame& frame, const pex::PexValue& operand, std::int32_t& out);
    Status readBoolOperand(Frame& frame, const pex::PexValue& operand, bool& out);
    Status resolveIdentifier(Frame& frame, const std::string& name, Value& out);
    Status writeOperand(Frame& frame, const pex::PexValue& operand, const Value& value);
    Status storeResult(Frame& frame, const pex::PexValue& destination, const Value& value);
    const pex::PexVariable* findVariable(const pex::PexObject* object,
                                         const std::string& name) const;
    Slot* findSlot(Frame& frame, const std::string& name);
    std::string declaredVariableType(const Frame& frame, const std::string& name) const;
    std::string declaredOperandType(const Frame& frame, const pex::PexValue& operand) const;
    const pex::PexFunction* findFunction(const pex::PexObject& object, const std::string& state,
                                         const std::string& name,
                                         const pex::PexObject** owner) const;
    const pex::PexStruct* findStruct(const pex::PexObject* object, const std::string& name) const;
    Status makeStruct(const pex::PexObject* object, const std::string& typeName, Value& out) const;
    Status structGet(Frame& frame, const pex::PexValue& destination, const pex::PexValue& structure,
                     const std::string& member);
    Status structSet(Frame& frame, const pex::PexValue& structure, const std::string& member,
                     const pex::PexValue& value);
    Status findStructInArray(Frame& frame, const pex::PexInstruction& instruction, bool reverse);
    Status getAllMatchingStructsInArray(Frame& frame, const pex::PexInstruction& instruction);
    Status gotoState(Frame& frame, const Value& receiver, const std::vector<Value>& args,
                     const pex::PexValue& destination);
    void syncFrameState(const ObjectRef& receiver, const std::string& newState);
    bool isObjectOfType(const Value& value, const std::string& typeName) const;
    Status castTo(const Value& source, const std::string& sourceType,
                  const std::string& targetType, Value& out) const;
    Status toBool(const Value& value, bool& out) const;
    void record(Status status);

    Host& host_;
    Limits limits_;
    std::deque<Frame> frames_;
    std::size_t instructions_{0};
    std::size_t maxDepth_{0};
    Value result_;
    Value returnValue_;
    bool hasReturn_{false};
    Status firstError_{Status::Ok};
    std::string failureDetail_;
    bool paused_{false};
    bool latent_{false};
    std::uint64_t latentToken_{0};
    pex::PexValue latentDestination_;
    std::string latentNative_;
    std::size_t sliceInstructions_{0};
};

const pex::PexFunction* findFunctionInHierarchy(const Host& host, const pex::PexObject& object,
                                                const std::string& state, const std::string& name,
                                                const pex::PexObject** owner = nullptr);

}
