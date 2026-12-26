#include "pure_natives.hpp"

#include "fo4/environment/environment.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/forms/npc_gameplay.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "fo4/schema/scalar.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <exception>
#include <initializer_list>
#include <limits>
#include <random>
#include <stdexcept>
#include "fo4/papyrus/value.hpp"

// --- Merged from vm/pure_natives.cpp ---
namespace fo4::papyrus {
namespace {

constexpr float kDegreesPerRadian = 57.2957763671875F;
constexpr float kRadiansPerDegree = 0.017453292F;
constexpr float kTrigLimit = 263.0F;
constexpr float kPowFloor = 0.0001F;
constexpr float kRandomUnitMax = 0.99999F;
constexpr int kMaxParentHops = 64;

bool fail(Status& status, Status reason) {
    status = reason;
    return false;
}

bool floatArg(const Value& value, float& out) {
    if (value.type == ValueType::Float) {
        out = value.real;
        return true;
    }
    if (value.type == ValueType::Integer) {
        out = static_cast<float>(value.integer);
        return true;
    }
    return false;
}

std::int32_t roundedToInt(float x, float (*rounder)(float)) {
    if (!(x >= -2147483648.0F && x < 2147483648.0F)) return std::numeric_limits<std::int32_t>::min();
    return static_cast<std::int32_t>(rounder(x));
}

float sinePart(float degrees, float (*fn)(float)) {
    const float radians = degrees * kRadiansPerDegree;
    return kTrigLimit <= std::fabs(radians) ? 0.0F : fn(radians);
}

float arcPart(float x, float (*fn)(float)) { return 1.0F < std::fabs(x) ? 0.0F : fn(x) * kDegreesPerRadian; }

using Body = std::function<bool(const std::vector<Value>& args, Value& out, Status& status)>;

NativeRegistration staticNative(Body body) {
    NativeRegistration registration;
    registration.body = [run = std::move(body)](const Value&, const std::vector<Value>& args, Value& out,
                                                Status& status) { return run(args, out, status); };
    return registration;
}

NativeRegistration unaryFloat(float (*fn)(float)) {
    return staticNative([fn](const std::vector<Value>& args, Value& out, Status& status) {
        float x = 0.0F;
        if (args.size() != 1) return fail(status, Status::ArgumentCountMismatch);
        if (!floatArg(args[0], x)) return fail(status, Status::TypeMismatch);
        out = floatValue(fn(x));
        return true;
    });
}

NativeRegistration unaryInt(std::int32_t (*fn)(float)) {
    return staticNative([fn](const std::vector<Value>& args, Value& out, Status& status) {
        float x = 0.0F;
        if (args.size() != 1) return fail(status, Status::ArgumentCountMismatch);
        if (!floatArg(args[0], x)) return fail(status, Status::TypeMismatch);
        out = integerValue(fn(x));
        return true;
    });
}

NativeRegistration bitwise(std::size_t arity, std::uint32_t (*fn)(std::uint32_t, std::uint32_t)) {
    return staticNative([arity, fn](const std::vector<Value>& args, Value& out, Status& status) {
        if (args.size() != arity) return fail(status, Status::ArgumentCountMismatch);
        std::uint32_t operands[2]{0, 0};
        for (std::size_t i = 0; i < arity; ++i) {
            if (args[i].type != ValueType::Integer) return fail(status, Status::TypeMismatch);
            operands[i] = static_cast<std::uint32_t>(args[i].integer);
        }
        out = integerValue(static_cast<std::int32_t>(fn(operands[0], operands[1])));
        return true;
    });
}

std::optional<std::uint32_t> runtimeFormId(const env::Environment& environment, const FormKey& key) {
    std::uint32_t full = 0;
    std::uint32_t light = 0;
    for (const env::PluginInfo& plugin : environment.plugins()) {
        const bool isLight = plugin.kind == PluginKind::light;
        if (plugin.key == key.owner()) {
            const std::uint32_t local = key.local().value();
            if (isLight) {
                if (light >= 0x1000u || local > k_light_local_mask) return std::nullopt;
                return (std::uint32_t{k_light_runtime_index} << 24) | (light << 12) | local;
            }
            if (full >= k_max_plugin_masters + 1 || local > k_full_local_mask) return std::nullopt;
            return (full << 24) | local;
        }
        if (isLight) {
            light += 1;
        } else {
            full += 1;
        }
    }
    return std::nullopt;
}

std::uint32_t leU32(const std::vector<std::byte>& bytes) {
    std::uint32_t raw = 0;
    for (std::size_t i = 4; i-- > 0;) raw = (raw << 8) | std::to_integer<std::uint32_t>(bytes[i]);
    return raw;
}

std::optional<FormKey> parentLocation(const env::Environment& environment, const FormKey& location) {
    const env::RecordRef* ref = environment.winner(location);
    if (ref == nullptr || ref->record == nullptr || ref->record->undecodable) {
        throw std::runtime_error("location record is missing or undecodable");
    }
    const auto pnam = ref->record->subrecords.first_nonempty_data(sig("PNAM"));
    if (!pnam.has_value()) return std::nullopt;
    if (pnam->size() != 4) throw std::runtime_error("LCTN PNAM must be 4 bytes");
    FormKey parent = environment.resolve_link(*ref, RawFormId{leU32(*pnam)});
    if (parent.owner().empty()) return std::nullopt;
    return parent;
}

struct FormCall {
    const FormData& data;
    const NativeCall& call;
    NativeResult& result;

    bool fail(Status reason) {
        result.status = reason;
        return false;
    }

    bool done(Value value) {
        result = NativeResult{};
        result.value = std::move(value);
        return true;
    }

    std::optional<FormKey> keyOf(const Value& value) const {
        if (value.type != ValueType::Object || value.object == nullptr || !data.keyOf) return std::nullopt;
        return data.keyOf(*value.object);
    }

    std::optional<FormKey> argKey(std::size_t index, bool& isNone) const {
        isNone = call.args[index].type == ValueType::None ||
                 (call.args[index].type == ValueType::Object &&
                  (call.args[index].object == nullptr || call.args[index].object->handle == 0));
        return isNone ? std::nullopt : keyOf(call.args[index]);
    }
};

using FormBody = std::function<bool(FormCall& form)>;

NativeRegistration formNative(const FormData& data, std::size_t arity, FormBody body,
                              NativeTargetKind kind = NativeTargetKind::EngineObject) {
    NativeRegistration registration;
    registration.kind = kind;
    registration.acceptScriptInstance = kind == NativeTargetKind::EngineObject;
    registration.invoke = [&data, arity, body = std::move(body)](const NativeCall& call, NativeResult& result) {
        FormCall form{data, call, result};
        if (data.environment == nullptr) return form.fail(Status::HostError);
        if (call.args.size() != arity) return form.fail(Status::ArgumentCountMismatch);
        try {
            return body(form);
        } catch (const std::exception&) {
            return form.fail(Status::HostError);
        }
    };
    return registration;
}

bool getFormId(FormCall& form) {
    const std::optional<FormKey> self = form.keyOf(form.call.self);
    if (!self.has_value()) return form.fail(Status::HostError);
    const std::optional<std::uint32_t> id = runtimeFormId(*form.data.environment, *self);
    if (!id.has_value()) return form.fail(Status::HostError);
    return form.done(integerValue(static_cast<std::int32_t>(*id)));
}

const env::RecordRef* formRecord(FormCall& form) {
    Status refusal = Status::HostError;
    const std::optional<FormKey> self = form.keyOf(form.call.self);
    const env::RecordRef* ref = self.has_value() ? form.data.environment->winner(*self) : nullptr;
    if (ref != nullptr && ref->record != nullptr) {
        const Signature signature = ref->record->header.signature;
        if (is_placed_reference_signature(signature) || signature == sig("QUST")) {
            refusal = Status::FunctionNotFound;
        } else if (!ref->record->undecodable) {
            return ref;
        }
    }
    form.fail(refusal);
    return nullptr;
}

bool hasKeyword(FormCall& form) {
    const env::RecordRef* ref = formRecord(form);
    if (ref == nullptr) return false;
    bool isNone = false;
    const std::optional<FormKey> keyword = form.argKey(0, isNone);
    if (isNone) return form.done(boolValue(false));
    if (!keyword.has_value()) return form.fail(Status::HostError);
    const std::vector<FormKey> keywords = env::decode_record_keywords(*form.data.environment, *ref);
    return form.done(boolValue(std::find(keywords.begin(), keywords.end(), *keyword) != keywords.end()));
}

bool isChild(FormCall& form) {
    const std::optional<FormKey> self = form.keyOf(form.call.self);
    if (!self.has_value()) return form.fail(Status::HostError);
    bool isNone = false;
    const std::optional<FormKey> other = form.argKey(0, isNone);
    if (isNone) return form.done(boolValue(false));
    if (!other.has_value()) return form.fail(Status::HostError);
    std::optional<FormKey> parent = parentLocation(*form.data.environment, *other);
    for (int hop = 0; hop < kMaxParentHops && parent.has_value(); ++hop) {
        if (*parent == *self) return form.done(boolValue(true));
        parent = parentLocation(*form.data.environment, *parent);
    }
    return form.done(boolValue(false));
}

bool getParent(FormCall& form) {
    const std::optional<FormKey> self = form.keyOf(form.call.self);
    if (!self.has_value()) return form.fail(Status::HostError);
    const std::optional<FormKey> parent = parentLocation(*form.data.environment, *self);
    if (!parent.has_value()) return form.done(noneValue());
    if (!form.data.handleFor) return form.fail(Status::HostError);
    const std::optional<std::uint64_t> handle = form.data.handleFor(*parent);
    if (!handle.has_value() || *handle == 0) return form.fail(Status::HostError);
    return form.done(objectValue(*handle, "Location", ""));
}

// Constraint: null FLST entries are dropped here; Unverified: engine treatment of null entries.
std::optional<std::vector<FormKey>> membersOf(const env::Environment& environment, const FormKey& list) {
    const env::RecordRef* ref = environment.winner(list);
    if (ref == nullptr || ref->record == nullptr || ref->record->undecodable) return std::nullopt;
    if (ref->record->header.signature != sig("FLST")) return std::nullopt;
    std::vector<FormKey> members;
    for (const auto& sub : ref->record->subrecords) {
        if (sub.signature != sig("LNAM")) continue;
        if (sub.data.size() != 4) throw std::runtime_error("FLST LNAM must be 4 bytes");
        FormKey member = environment.resolve_link(*ref, RawFormId{leU32(sub.data)});
        if (!member.owner().empty()) members.push_back(member);
    }
    return members;
}

std::optional<std::vector<FormKey>> listMembers(FormCall& form) {
    const std::optional<FormKey> self = form.keyOf(form.call.self);
    if (!self.has_value()) return std::nullopt;
    return membersOf(*form.data.environment, *self);
}

bool getSize(FormCall& form) {
    const auto members = listMembers(form);
    if (!members.has_value()) return form.fail(Status::HostError);
    return form.done(integerValue(static_cast<std::int32_t>(members->size())));
}

bool getAt(FormCall& form) {
    if (form.call.args[0].type != ValueType::Integer) return form.fail(Status::TypeMismatch);
    const auto members = listMembers(form);
    if (!members.has_value()) return form.fail(Status::HostError);
    const std::int32_t index = form.call.args[0].integer;
    if (index < 0 || static_cast<std::size_t>(index) >= members->size()) return form.done(noneValue());
    if (!form.data.handleFor) return form.fail(Status::HostError);
    const std::optional<std::uint64_t> handle = form.data.handleFor((*members)[static_cast<std::size_t>(index)]);
    if (!handle.has_value() || *handle == 0) return form.fail(Status::HostError);
    return form.done(objectValue(*handle, "Form", ""));
}

bool findMember(FormCall& form, std::int32_t& index) {
    index = -1;
    const auto members = listMembers(form);
    if (!members.has_value()) return form.fail(Status::HostError);
    bool isNone = false;
    const std::optional<FormKey> wanted = form.argKey(0, isNone);
    if (isNone) return true;
    if (!wanted.has_value()) return form.fail(Status::HostError);
    const auto found = std::find(members->begin(), members->end(), *wanted);
    if (found != members->end()) index = static_cast<std::int32_t>(found - members->begin());
    return true;
}

bool hasForm(FormCall& form) {
    std::int32_t index = -1;
    return findMember(form, index) && form.done(boolValue(index >= 0));
}

bool findForm(FormCall& form) {
    std::int32_t index = -1;
    return findMember(form, index) && form.done(integerValue(index));
}

bool hasKeywordInFormList(FormCall& form) {
    const env::RecordRef* ref = formRecord(form);
    if (ref == nullptr) return false;
    bool isNone = false;
    const std::optional<FormKey> list = form.argKey(0, isNone);
    if (isNone) return form.done(boolValue(false));
    if (!list.has_value()) return form.fail(Status::HostError);
    const auto members = membersOf(*form.data.environment, *list);
    if (!members.has_value()) return form.fail(Status::HostError);
    const std::vector<FormKey> keywords = env::decode_record_keywords(*form.data.environment, *ref);
    const bool shared = std::any_of(keywords.begin(), keywords.end(), [&members](const FormKey& keyword) {
        return std::find(members->begin(), members->end(), keyword) != members->end();
    });
    return form.done(boolValue(shared));
}

// Constraint: SetValue writes only this per-formNatives map; the plugin record and its FLTV are never changed.
using GlobalValues = std::map<FormKey, float>;

bool isLiveGlobal(const FormData& data, const FormKey& key) {
    const env::RecordRef* ref = data.environment->winner(key);
    return ref != nullptr && ref->record != nullptr && !ref->record->undecodable &&
           !ref->record->header.flags.is_deleted() && ref->record->header.signature == sig("GLOB");
}

bool getGlobalValue(FormCall& form, const GlobalValues& session) {
    const std::optional<FormKey> self = form.keyOf(form.call.self);
    if (!self.has_value() || !isLiveGlobal(form.data, *self)) return form.fail(Status::HostError);
    const auto set = session.find(*self);
    if (set != session.end()) return form.done(floatValue(set->second));
    const forms::GlobalValue stored = forms::read_global_value(*form.data.environment->winner(*self), false);
    if (stored.reason != forms::GlobalValueReason::ok) return form.fail(Status::HostError);
    return form.done(floatValue(static_cast<float>(stored.value)));
}

bool setGlobalValue(FormCall& form, GlobalValues& session) {
    float value = 0.0F;
    if (!floatArg(form.call.args[0], value)) return form.fail(Status::TypeMismatch);
    const std::optional<FormKey> self = form.keyOf(form.call.self);
    if (!self.has_value() || !isLiveGlobal(form.data, *self)) return form.fail(Status::HostError);
    session[*self] = value;
    return form.done(noneValue());
}

const env::PluginInfo* loadedPlugin(const env::Environment& environment, const std::string& name) {
    for (const env::PluginInfo& plugin : environment.plugins()) {
        if (text::equals_folded(plugin.key.filename(), name)) return &plugin;
    }
    return nullptr;
}

bool isPluginInstalled(FormCall& form) {
    if (form.call.args[0].type != ValueType::String) return form.fail(Status::TypeMismatch);
    return form.done(boolValue(loadedPlugin(*form.data.environment, form.call.args[0].str) != nullptr));
}

// Constraint: reads the winner's schema scalar row for the field; a record with no such row, or a GLOB, is declined so the host answers.
bool recordNumber(FormCall& form, const char* field, bool wantFloat) {
    const env::RecordRef* ref = formRecord(form);
    if (ref == nullptr) return false;
    const Signature signature = ref->record->header.signature;
    if (ref->record->header.flags.is_deleted()) return form.fail(Status::HostError);
    if (signature == sig("GLOB")) return form.fail(Status::FunctionNotFound);
    const auto row = schema::scalar_field_descriptor(signature, signature.to_string() + "\\" + field);
    if (!row.has_value()) return form.fail(Status::FunctionNotFound);
    const auto bytes = record_scalar_bytes(*ref->record, *row, 0);
    if (!bytes.has_value() || bytes->size() != 4) return form.fail(Status::HostError);
    std::uint32_t raw = 0;
    for (std::size_t i = 4; i-- > 0;) raw = (raw << 8) | std::to_integer<std::uint32_t>((*bytes)[i]);
    if (wantFloat) {
        if (row->scalar.storage != schema::ScalarStorage::f32) return form.fail(Status::HostError);
        return form.done(floatValue(std::bit_cast<float>(raw)));
    }
    if (row->scalar.storage != schema::ScalarStorage::i32 && row->scalar.storage != schema::ScalarStorage::u32) {
        return form.fail(Status::HostError);
    }
    return form.done(integerValue(static_cast<std::int32_t>(raw)));
}

bool getGoldValue(FormCall& form) { return recordNumber(form, "Value", false); }

bool getWeight(FormCall& form) { return recordNumber(form, "Weight", true); }

}  // namespace

std::vector<BuiltinNative> pureNatives() {
    auto engine = std::make_shared<std::mt19937>(std::random_device{}());
    std::vector<BuiltinNative> natives;
    const auto math = [&natives](const char* function, NativeRegistration registration) {
        natives.push_back(BuiltinNative{"Math", function, std::move(registration)});
    };
    math("abs", unaryFloat([](float x) { return std::fabs(x); }));
    math("acos", unaryFloat([](float x) { return arcPart(x, [](float v) { return std::acos(v); }); }));
    math("asin", unaryFloat([](float x) { return arcPart(x, [](float v) { return std::asin(v); }); }));
    math("atan", unaryFloat([](float x) { return std::atan(x) * kDegreesPerRadian; }));
    math("Ceiling", unaryInt([](float x) { return roundedToInt(x, [](float v) { return std::ceil(v); }); }));
    math("cos", unaryFloat([](float x) { return sinePart(x, [](float v) { return std::cos(v); }); }));
    math("DegreesToRadians", unaryFloat([](float x) { return kRadiansPerDegree * x; }));
    math("Floor", unaryInt([](float x) { return roundedToInt(x, [](float v) { return std::floor(v); }); }));
    math("RadiansToDegrees", unaryFloat([](float x) { return kDegreesPerRadian * x; }));
    math("sin", unaryFloat([](float x) { return sinePart(x, [](float v) { return std::sin(v); }); }));
    math("sqrt", unaryFloat([](float x) { return std::sqrt(x); }));
    math("tan", unaryFloat([](float x) { return sinePart(x, [](float v) { return std::tan(v); }); }));
    math("Log", unaryFloat([](float x) { return std::log(x); }));
    math("Exp", unaryFloat([](float x) { return std::exp(x); }));
    math("pow", staticNative([](const std::vector<Value>& args, Value& out, Status& status) {
        float base = 0.0F;
        float exponent = 0.0F;
        if (args.size() != 2) return fail(status, Status::ArgumentCountMismatch);
        if (!floatArg(args[0], base) || !floatArg(args[1], exponent)) return fail(status, Status::TypeMismatch);
        out = floatValue(std::fabs(base) < kPowFloor && exponent < 0.0F ? 0.0F : std::pow(base, exponent));
        return true;
    }));
    math("LeftShift", bitwise(2, [](std::uint32_t v, std::uint32_t n) { return n >= 32 ? 0u : v << n; }));
    math("RightShift", bitwise(2, [](std::uint32_t v, std::uint32_t n) { return n >= 32 ? 0u : v >> n; }));
    math("LogicalAnd", bitwise(2, [](std::uint32_t a, std::uint32_t b) { return a & b; }));
    math("LogicalOr", bitwise(2, [](std::uint32_t a, std::uint32_t b) { return a | b; }));
    math("LogicalXor", bitwise(2, [](std::uint32_t a, std::uint32_t b) { return a ^ b; }));
    math("LogicalNot", bitwise(1, [](std::uint32_t a, std::uint32_t) { return ~a; }));

    natives.push_back(BuiltinNative{"Utility", "RandomInt",
                                staticNative([engine](const std::vector<Value>& args, Value& out, Status& status) {
                                    if (args.size() != 2) return fail(status, Status::ArgumentCountMismatch);
                                    if (args[0].type != ValueType::Integer || args[1].type != ValueType::Integer) {
                                        return fail(status, Status::TypeMismatch);
                                    }
                                    const auto [low, high] = std::minmax(args[0].integer, args[1].integer);
                                    out = integerValue(std::uniform_int_distribution<std::int32_t>(low, high)(*engine));
                                    return true;
                                })});
    natives.push_back(BuiltinNative{"Utility", "RandomFloat",
                                staticNative([engine](const std::vector<Value>& args, Value& out, Status& status) {
                                    float low = 0.0F;
                                    float high = 0.0F;
                                    if (args.size() != 2) return fail(status, Status::ArgumentCountMismatch);
                                    if (!floatArg(args[0], low) || !floatArg(args[1], high)) {
                                        return fail(status, Status::TypeMismatch);
                                    }
                                    if (low > high) std::swap(low, high);
                                    const float unit = std::uniform_real_distribution<float>(0.0F, kRandomUnitMax)(*engine);
                                    out = floatValue(unit * (high - low) + low);
                                    return true;
                                })});
    for (const char* script : {"Form", "ActiveMagicEffect", "Alias"}) {
        for (const char* function : {"StartObjectProfiling", "StopObjectProfiling"}) {
            natives.push_back(BuiltinNative{script, function, staticNative([](const std::vector<Value>&, Value& out, Status&) {
                                                out = noneValue();
                                                return true;
                                            })});
        }
    }
    for (const char* function : {"Trace", "TraceFunction", "TraceStack", "CloseUserLog", "DumpAliasData",
                                 "DumpEventRegistrations", "StartScriptProfiling", "StopScriptProfiling",
                                 "StartStackProfiling", "StopStackProfiling", "StartStackRootProfiling",
                                 "StopStackRootProfiling"}) {
        natives.push_back(BuiltinNative{"Debug", function, staticNative([](const std::vector<Value>&, Value& out, Status&) {
                                            out = noneValue();
                                            return true;
                                        })});
    }
    for (const char* function : {"TraceUser", "OpenUserLog"}) {
        natives.push_back(BuiltinNative{"Debug", function, staticNative([](const std::vector<Value>&, Value& out, Status&) {
                                            out = boolValue(true);
                                            return true;
                                        })});
    }
    appendExtendedPureNatives(natives);
    return natives;
}

std::vector<BuiltinNative> formNatives(const FormData& data, std::shared_ptr<GlobalValueMap> globalSession) {
    const auto session = globalSession ? std::move(globalSession) : std::make_shared<GlobalValues>();
    std::vector<BuiltinNative> natives = {
        BuiltinNative{"Form", "GetFormID", formNative(data, 0, &getFormId)},
        BuiltinNative{"Form", "HasKeyword", formNative(data, 1, &hasKeyword)},
        BuiltinNative{"Form", "HasKeywordInFormList", formNative(data, 1, &hasKeywordInFormList)},
        BuiltinNative{"Form", "GetGoldValue", formNative(data, 0, &getGoldValue)},
        BuiltinNative{"Form", "GetWeight", formNative(data, 0, &getWeight)},
        BuiltinNative{"Location", "IsChild", formNative(data, 1, &isChild)},
        BuiltinNative{"Location", "GetParent", formNative(data, 0, &getParent)},
        BuiltinNative{"FormList", "GetSize", formNative(data, 0, &getSize)},
        BuiltinNative{"FormList", "GetAt", formNative(data, 1, &getAt)},
        BuiltinNative{"FormList", "HasForm", formNative(data, 1, &hasForm)},
        BuiltinNative{"FormList", "Find", formNative(data, 1, &findForm)},
        BuiltinNative{"GlobalVariable", "GetValue",
                      formNative(data, 0, [session](FormCall& form) { return getGlobalValue(form, *session); })},
        BuiltinNative{"GlobalVariable", "SetValue",
                      formNative(data, 1, [session](FormCall& form) { return setGlobalValue(form, *session); })},
        BuiltinNative{"Game", "IsPluginInstalled", formNative(data, 1, &isPluginInstalled, NativeTargetKind::Static)},
    };
    appendExtendedFormNatives(data, natives);
    return natives;
}

}  // namespace fo4::papyrus

// --- Merged from vm/array_ops.cpp ---
namespace fo4::papyrus {
namespace {

Status openArray(const Value& value, std::shared_ptr<Array>& out) {
    if (isNoneLike(value)) return Status::NullArray;
    if (value.type != ValueType::Array) return Status::TypeMismatch;
    if (value.array == nullptr) return Status::NullArray;
    out = value.array;
    return Status::Ok;
}

Status readIndex(const Value& index, std::int32_t& out) {
    if (index.type != ValueType::Integer) return Status::TypeMismatch;
    out = index.integer;
    return Status::Ok;
}

Status coerceElement(const Array& array, const Value& value, Value& out) {
    if (value.type == ValueType::Array && value.array != nullptr) return Status::TypeMismatch;
    if (value.type == ValueType::Struct && value.structure != nullptr) {
        if (sameName(array.elementTypeName, "Var") ||
            sameName(array.elementTypeName, value.structure->typeName)) {
            out = value;
            return Status::Ok;
        }
        return Status::TypeMismatch;
    }
    if (array.elementType == ValueType::None || isNoneLike(value)) {
        out = value;
        return Status::Ok;
    }
    if (value.type == array.elementType) {
        out = value;
        return Status::Ok;
    }
    if (array.elementType == ValueType::Object || array.elementType == ValueType::Array) {
        return Status::TypeMismatch;
    }
    if (!castScalar(value, array.elementType, out)) return Status::TypeMismatch;
    return Status::Ok;
}

}

Status arrayCreate(const Value& count, ValueType elementType, std::string elementTypeName,
                   std::size_t maxLength, Value& out) {
    std::int32_t length = 0;
    const Status status = readIndex(count, length);
    if (status != Status::Ok) return status;
    if (length < 0) return Status::InvalidCount;
    if (static_cast<std::size_t>(length) > maxLength) return Status::ArrayTooLong;

    auto array = std::make_shared<Array>();
    array->elementType = elementType;
    array->elementTypeName = std::move(elementTypeName);
    array->elements.reserve(static_cast<std::size_t>(length));
    for (std::int32_t i = 0; i < length; ++i) {
        array->elements.push_back(defaultValueFor(array->elementTypeName));
    }
    out = arrayValue(std::move(array));
    return Status::Ok;
}

Status arrayLength(const Value& array, Value& out) {
    std::shared_ptr<Array> target;
    const Status status = openArray(array, target);
    if (status == Status::NullArray) {
        out = integerValue(0);
        return Status::Ok;
    }
    if (status != Status::Ok) return status;
    out = integerValue(static_cast<std::int32_t>(target->elements.size()));
    return Status::Ok;
}

Status arrayGetElement(const Value& array, const Value& index, Value& out) {
    std::shared_ptr<Array> target;
    Status status = openArray(array, target);
    if (status != Status::Ok) return status;
    std::int32_t position = 0;
    status = readIndex(index, position);
    if (status != Status::Ok) return status;
    if (position < 0 || static_cast<std::size_t>(position) >= target->elements.size()) {
        return Status::IndexOutOfRange;
    }
    out = target->elements[static_cast<std::size_t>(position)];
    return Status::Ok;
}

Status arraySetElement(Value& array, const Value& index, const Value& value) {
    std::shared_ptr<Array> target;
    Status status = openArray(array, target);
    if (status != Status::Ok) return status;
    std::int32_t position = 0;
    status = readIndex(index, position);
    if (status != Status::Ok) return status;
    if (position < 0 || static_cast<std::size_t>(position) >= target->elements.size()) {
        return Status::IndexOutOfRange;
    }
    Value element;
    status = coerceElement(*target, value, element);
    if (status != Status::Ok) return status;
    target->elements[static_cast<std::size_t>(position)] = element;
    return Status::Ok;
}

Status arrayFindElement(const Value& array, const Value& value, const Value& start, bool reverse,
                        Value& out) {
    std::shared_ptr<Array> target;
    Status status = openArray(array, target);
    if (status == Status::NullArray) {
        out = integerValue(-1);
        return Status::Ok;
    }
    if (status != Status::Ok) return status;

    const std::int32_t size = static_cast<std::int32_t>(target->elements.size());
    std::int32_t position = reverse ? size - 1 : 0;
    if (!isNoneLike(start)) {
        status = readIndex(start, position);
        if (status != Status::Ok) return status;
        if (reverse && position < 0) position += size;
    }

    if (reverse) {
        if (position >= size) position = size - 1;
        for (std::int32_t i = position; i >= 0; --i) {
            if (equalValues(target->elements[static_cast<std::size_t>(i)], value)) {
                out = integerValue(i);
                return Status::Ok;
            }
        }
    } else {
        if (position < 0) position = 0;
        for (std::int32_t i = position; i < size; ++i) {
            if (equalValues(target->elements[static_cast<std::size_t>(i)], value)) {
                out = integerValue(i);
                return Status::Ok;
            }
        }
    }
    out = integerValue(-1);
    return Status::Ok;
}

Status arrayAdd(Value& array, const Value& value, const Value& count, std::size_t maxLength) {
    std::shared_ptr<Array> target;
    Status status = openArray(array, target);
    if (status != Status::Ok) return status;

    std::int32_t repeats = 1;
    if (!isNoneLike(count)) {
        status = readIndex(count, repeats);
        if (status != Status::Ok) return status;
    }
    if (repeats < 0) return Status::InvalidCount;
    if (target->elements.size() + static_cast<std::size_t>(repeats) > maxLength) {
        return Status::ArrayTooLong;
    }

    Value element;
    status = coerceElement(*target, value, element);
    if (status != Status::Ok) return status;
    for (std::int32_t i = 0; i < repeats; ++i) target->elements.push_back(element);
    return Status::Ok;
}

Status arrayInsert(Value& array, const Value& value, const Value& index, std::size_t maxLength) {
    std::shared_ptr<Array> target;
    Status status = openArray(array, target);
    if (status != Status::Ok) return status;

    std::int32_t position = 0;
    status = readIndex(index, position);
    if (status != Status::Ok) return status;
    if (position < 0 || static_cast<std::size_t>(position) > target->elements.size()) {
        return Status::IndexOutOfRange;
    }
    if (target->elements.size() + 1 > maxLength) return Status::ArrayTooLong;

    Value element;
    status = coerceElement(*target, value, element);
    if (status != Status::Ok) return status;
    target->elements.insert(target->elements.begin() + position, element);
    return Status::Ok;
}

Status arrayRemoveLast(Value& array) {
    std::shared_ptr<Array> target;
    const Status status = openArray(array, target);
    if (status != Status::Ok) return status;
    if (target->elements.empty()) return Status::IndexOutOfRange;
    target->elements.pop_back();
    return Status::Ok;
}

Status arrayRemove(Value& array, const Value& index, const Value& count) {
    std::shared_ptr<Array> target;
    Status status = openArray(array, target);
    if (status != Status::Ok) return status;

    std::int32_t position = 0;
    status = readIndex(index, position);
    if (status != Status::Ok) return status;
    std::int32_t repeats = 1;
    if (!isNoneLike(count)) {
        status = readIndex(count, repeats);
        if (status != Status::Ok) return status;
    }
    if (repeats < 0) return Status::InvalidCount;

    const std::size_t size = target->elements.size();
    if (position < 0 || static_cast<std::size_t>(position) >= size) {
        return Status::IndexOutOfRange;
    }
    const std::size_t first = static_cast<std::size_t>(position);
    const std::size_t last = first + static_cast<std::size_t>(repeats);
    if (last > size) return Status::IndexOutOfRange;

    target->elements.erase(target->elements.begin() + static_cast<std::ptrdiff_t>(first),
                           target->elements.begin() + static_cast<std::ptrdiff_t>(last));
    return Status::Ok;
}

Status arrayClear(Value& array) {
    std::shared_ptr<Array> target;
    const Status status = openArray(array, target);
    if (status != Status::Ok) return status;
    target->elements.clear();
    return Status::Ok;
}

}
