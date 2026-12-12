#pragma once

#include "fo4/papyrus/status.hpp"
#include "fo4/papyrus/value.hpp"
#include "fo4/pex/pex.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::papyrus {

struct NativeCall {
    const Value& self;
    const std::string& script;
    const std::string& function;
    const std::vector<Value>& args;
    bool mayPark{false};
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

    // Invariant: a Host resolves an engine-bit handle to an attached script instance of targetType; the default declines.
    virtual bool castEngineHandle(const ObjectRef& object, const std::string& targetType, Value& out);
};

}
