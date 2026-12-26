#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_internal.hpp"
#include "c_api_papyrus_internal.hpp"
#include "c_api_papyrus_runtime_internal.hpp"
#include "fo4/c_api_papyrus_runtime.h"
#include "fo4/papyrus/runtime.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using fo4::papyrus::EngineObjectHooks;
using fo4::papyrus::NativeCall;
using fo4::papyrus::NativeRegistration;
using fo4::papyrus::NativeResult;
using fo4::papyrus::NativeTargetKind;
using fo4::papyrus::ObjectRef;
using fo4::papyrus::OverrideResult;
using fo4::papyrus::Status;
using fo4::papyrus::Value;
using fo4::papyrus::ValueType;

namespace {

NativeTargetKind nativeKindFrom(radicle_papyrus_native_kind kind) {
  switch (kind) {
    case RADICLE_PAPYRUS_NATIVE_SCRIPT_INSTANCE:
      return NativeTargetKind::ScriptInstance;
    case RADICLE_PAPYRUS_NATIVE_ENGINE_OBJECT:
      return NativeTargetKind::EngineObject;
    case RADICLE_PAPYRUS_NATIVE_STATIC:
      break;
  }
  return NativeTargetKind::Static;
}

}  // namespace

extern "C" {

radicle_status radicle_papyrus_runtime_register_native(radicle_papyrus_runtime* runtime, const char* script,
                                                       const char* function,
                                                       radicle_papyrus_native_kind kind,
                                                       const char* required_script, int32_t latent) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr || script == nullptr || function == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime, script and function are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while registering a native", [&] {
    NativeRegistration registration;
    registration.kind = nativeKindFrom(kind);
    registration.requiredScript = required_script == nullptr ? std::string() : std::string(required_script);
    radicle_papyrus_runtime* raw = runtime;
    if (latent != 0) {
      registration.latent = true;
      registration.begin = [raw, script = std::string(script), function = std::string(function)](
                                const std::vector<Value>& args, Status& status) -> std::uint64_t {
        if (raw->callbacks.begin_latent == nullptr) {
          status = Status::FunctionNotFound;
          return 0;
        }
        std::vector<radicle_papyrus_value> values;
        values.reserve(args.size());
        for (const Value& argument : args) values.push_back(radicle_papyrus_value{argument});
        std::vector<const radicle_papyrus_value*> pointers;
        pointers.reserve(values.size());
        for (const radicle_papyrus_value& value : values) pointers.push_back(&value);
        const std::int64_t token = raw->callbacks.begin_latent(raw->callbacks.user, script.c_str(),
                                                              function.c_str(), pointers.data(),
                                                              pointers.size());
        return token > 0 ? static_cast<std::uint64_t>(token) : 0;
      };
    }
    registration.body = [raw, script = std::string(script), function = std::string(function)](
                            const Value&, const std::vector<Value>& args, Value& out, Status& status) {
      if (raw->callbacks.call_native == nullptr) {
        status = Status::FunctionNotFound;
        return false;
      }
      std::vector<radicle_papyrus_value> values;
      values.reserve(args.size());
      for (const Value& argument : args) values.push_back(radicle_papyrus_value{argument});
      std::vector<const radicle_papyrus_value*> pointers;
      pointers.reserve(values.size());
      for (const radicle_papyrus_value& value : values) pointers.push_back(&value);
      radicle_papyrus_value* produced = nullptr;
      const int32_t handled = raw->callbacks.call_native(raw->callbacks.user, script.c_str(),
                                                         function.c_str(), pointers.data(),
                                                         pointers.size(), &produced);
      if (handled == 0) {
        status = Status::FunctionNotFound;
        return false;
      }
      out = produced == nullptr ? fo4::papyrus::noneValue() : produced->value;
      delete produced;
      return true;
    };
    raw->runtime.registerNative(script, function, std::move(registration));
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_register_override(radicle_papyrus_runtime* runtime,
                                                         const char* script, const char* function,
                                                         int32_t parameter_count) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr || script == nullptr || function == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime, script and function are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while registering an override", [&] {
    radicle_papyrus_runtime* raw = runtime;
    raw->runtime.registerOverride(
        script, function, parameter_count,
        [raw](const Value& self, const std::string& name, const std::vector<Value>& args) {
          if (raw->callbacks.override_function == nullptr) return OverrideResult::notRegistered();
          std::vector<radicle_papyrus_value> values;
          values.reserve(args.size());
          for (const Value& argument : args) values.push_back(radicle_papyrus_value{argument});
          std::vector<const radicle_papyrus_value*> pointers;
          pointers.reserve(values.size());
          for (const radicle_papyrus_value& value : values) pointers.push_back(&value);
          int32_t outcome = RADICLE_PAPYRUS_OVERRIDE_NOT_REGISTERED;
          radicle_papyrus_value* produced = nullptr;
          const std::uint64_t instance = self.type == fo4::papyrus::ValueType::Object && self.object != nullptr
                                             ? self.object->handle
                                             : 0;
          raw->callbacks.override_function(raw->callbacks.user, instance, name.c_str(), pointers.data(),
                                           pointers.size(), &outcome, &produced);
          OverrideResult result;
          switch (outcome) {
            case RADICLE_PAPYRUS_OVERRIDE_HANDLED:
              result = OverrideResult::handled(produced == nullptr ? fo4::papyrus::noneValue()
                                                                   : produced->value);
              break;
            case RADICLE_PAPYRUS_OVERRIDE_DECLINED:
              result = OverrideResult::declined();
              break;
            case RADICLE_PAPYRUS_OVERRIDE_REFUSED:
              result = OverrideResult::refused("the override refused the call");
              break;
            default:
              result = OverrideResult::notRegistered();
              break;
          }
          delete produced;
          return result;
        });
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_set_engine_callbacks(radicle_papyrus_runtime* runtime,
                                                            const radicle_papyrus_engine_callbacks* callbacks) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime is required");
  }
  if (callbacks != nullptr && callbacks->struct_size < sizeof(radicle_papyrus_engine_callbacks)) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "the engine callbacks struct is too small");
  }
  return radicle_c_env_detail::guarded("unknown exception while installing engine callbacks", [&] {
    if (callbacks == nullptr) {
      runtime->engine = radicle_papyrus_engine_callbacks{};
      runtime->runtime.setEngineObjectHooks(fo4::papyrus::EngineObjectHooks{});
      return RADICLE_STATUS_OK;
    }
    runtime->engine = *callbacks;
    radicle_papyrus_runtime* raw = runtime;
    EngineObjectHooks hooks;
    hooks.get = [raw](const ObjectRef& object, const std::string& name, Value& out, Status& status) {
      if (raw->engine.get_property == nullptr) {
        status = Status::UnknownIdentifier;
        return false;
      }
      radicle_papyrus_object handle{object};
      radicle_papyrus_value* produced = nullptr;
      const int32_t handled = raw->engine.get_property(raw->engine.user, &handle, name.c_str(), &produced);
      if (handled == 0) {
        delete produced;
        status = Status::UnknownIdentifier;
        return false;
      }
      out = produced == nullptr ? fo4::papyrus::noneValue() : produced->value;
      delete produced;
      return true;
    };
    hooks.set = [raw](const ObjectRef& object, const std::string& name, const Value& value, Status& status) {
      if (raw->engine.set_property == nullptr) {
        status = Status::UnknownIdentifier;
        return false;
      }
      radicle_papyrus_object handle{object};
      radicle_papyrus_value stored{value};
      if (raw->engine.set_property(raw->engine.user, &handle, name.c_str(), &stored) == 0) {
        status = Status::UnknownIdentifier;
        return false;
      }
      return true;
    };
    raw->runtime.setEngineObjectHooks(std::move(hooks));
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_set_cast_handler(radicle_papyrus_runtime* runtime, void* user, void* handler) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime is required");
  }
  return radicle_c_env_detail::guarded("unknown exception while installing the cast handler", [&] {
    runtime->castUser = user;
    runtime->castHandler = reinterpret_cast<decltype(runtime->castHandler)>(handler);
    if (handler == nullptr) {
      runtime->runtime.setEngineCastHook(fo4::papyrus::EngineCastHook{});
      return RADICLE_STATUS_OK;
    }
    radicle_papyrus_runtime* raw = runtime;
    runtime->runtime.setEngineCastHook([raw](const ObjectRef& object, const std::string& targetType, std::uint64_t& instance) {
      if (raw->castHandler == nullptr) return false;
      radicle_papyrus_object handle{object};
      uint64_t proposed = 0;
      if (raw->castHandler(raw->castUser, &handle, targetType.c_str(), &proposed) == 0) return false;
      instance = proposed;
      return true;
    });
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_register_native_ex(radicle_papyrus_runtime* runtime, const char* script,
                                                          const char* function,
                                                          radicle_papyrus_native_kind kind,
                                                          const char* required_script, uint32_t flags) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr || script == nullptr || function == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime, script and function are required");
  }
  if ((flags & ~static_cast<uint32_t>(RADICLE_PAPYRUS_NATIVE_FLAG_MAY_WAIT |
                                      RADICLE_PAPYRUS_NATIVE_FLAG_ACCEPT_SCRIPT_INSTANCE)) != 0) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "the native flags are not valid");
  }
  const bool acceptScriptInstance = (flags & static_cast<uint32_t>(RADICLE_PAPYRUS_NATIVE_FLAG_ACCEPT_SCRIPT_INSTANCE)) != 0;
  if (acceptScriptInstance && kind != RADICLE_PAPYRUS_NATIVE_ENGINE_OBJECT) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT,
                                  "ACCEPT_SCRIPT_INSTANCE needs an engine-object native");
  }
  return radicle_c_env_detail::guarded("unknown exception while registering a native", [&] {
    NativeRegistration registration;
    registration.kind = nativeKindFrom(kind);
    registration.requiredScript = required_script == nullptr ? std::string() : std::string(required_script);
    registration.acceptScriptInstance = acceptScriptInstance;
    const NativeTargetKind targetKind = registration.kind;
    radicle_papyrus_runtime* raw = runtime;
    registration.invoke = [raw, flags, targetKind](const NativeCall& call, NativeResult& result) -> bool {
      result = NativeResult{};
      if (raw->engine.call_native_ex == nullptr) {
        result.status = Status::FunctionNotFound;
        return false;
      }
      radicle_papyrus_native_call native;
      native.runtime = raw;
      native.flags = call.mayPark ? flags : (flags & ~static_cast<uint32_t>(RADICLE_PAPYRUS_NATIVE_FLAG_MAY_WAIT));
      native.script = call.script;
      native.function = call.function;
      native.arguments.reserve(call.args.size());
      for (const Value& argument : call.args) native.arguments.push_back(radicle_papyrus_value{argument});
      if (targetKind != NativeTargetKind::Static && call.self.type == ValueType::Object &&
          call.self.object != nullptr) {
        native.self = radicle_papyrus_object{*call.self.object};
      }
      if (!raw->runtime.instanceScript(call.callerHandle).empty()) native.caller = call.callerHandle;
      const int32_t handled = raw->engine.call_native_ex(raw->engine.user, &native);
      if (handled == 0) {
        if (native.token.has_value()) raw->runtime.releaseWait(*native.token);
        result.status = native.failure == RADICLE_PAPYRUS_STATUS_OK
                            ? Status::FunctionNotFound
                            : radicle_c_papyrus_detail::from_c_status(native.failure);
        return false;
      }
      if (native.token.has_value()) {
        result.latentToken = *native.token;
      } else {
        result.value = native.result.has_value() ? native.result->value : fo4::papyrus::noneValue();
      }
      return true;
    };
    raw->runtime.registerNative(script, function, std::move(registration));
    return RADICLE_STATUS_OK;
  });
}

const radicle_papyrus_object* radicle_papyrus_native_call_self(const radicle_papyrus_native_call* call) {
  radicle_c_detail::clear_error();
  return call == nullptr || !call->self.has_value() ? nullptr : &*call->self;
}

uint64_t radicle_papyrus_native_call_caller_instance(const radicle_papyrus_native_call* call) {
  radicle_c_detail::clear_error();
  return call == nullptr ? 0 : call->caller;
}

const char* radicle_papyrus_native_call_script(const radicle_papyrus_native_call* call) {
  radicle_c_detail::clear_error();
  return call == nullptr ? nullptr : call->script.c_str();
}

const char* radicle_papyrus_native_call_function(const radicle_papyrus_native_call* call) {
  radicle_c_detail::clear_error();
  return call == nullptr ? nullptr : call->function.c_str();
}

size_t radicle_papyrus_native_call_arg_count(const radicle_papyrus_native_call* call) {
  radicle_c_detail::clear_error();
  return call == nullptr ? 0 : call->arguments.size();
}

const radicle_papyrus_value* radicle_papyrus_native_call_arg(const radicle_papyrus_native_call* call,
                                                             size_t index) {
  radicle_c_detail::clear_error();
  if (call == nullptr || index >= call->arguments.size()) return nullptr;
  return &call->arguments[index];
}

radicle_status radicle_papyrus_native_call_set_result(radicle_papyrus_native_call* call,
                                                      const radicle_papyrus_value* value) {
  radicle_c_detail::clear_error();
  if (call == nullptr || value == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "call and value are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while setting a native result", [&] {
    call->result = radicle_papyrus_value{value->value};
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_native_call_begin_wait(radicle_papyrus_native_call* call, uint64_t* out_token) {
  radicle_c_detail::clear_error();
  if (out_token != nullptr) *out_token = 0;
  if (call == nullptr || out_token == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "call and out_token are required");
  }
  if ((call->flags & static_cast<uint32_t>(RADICLE_PAPYRUS_NATIVE_FLAG_MAY_WAIT)) == 0) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "the native was not registered with MAY_WAIT");
  }
  if (call->token.has_value()) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "the call already began a wait");
  }
  return radicle_c_env_detail::guarded("unknown exception while beginning a native wait", [&] {
    call->token = call->runtime->runtime.beginWait();
    *out_token = *call->token;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_native_call_fail(radicle_papyrus_native_call* call, radicle_papyrus_status status) {
  radicle_c_detail::clear_error();
  if (call == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "call is required");
  }
  call->failure = status;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_papyrus_runtime_set_form_data(radicle_papyrus_runtime* runtime, const radicle_env* env,
                                                     const radicle_papyrus_form_resolver* resolver) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime is required");
  }
  if (env != nullptr && resolver == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "a form resolver is required with an env");
  }
  if (resolver != nullptr && resolver->struct_size < sizeof(radicle_papyrus_form_resolver)) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "the form resolver struct is too small");
  }
  return radicle_c_env_detail::guarded("unknown exception while installing form data", [&] {
    if (env == nullptr) {
      runtime->resolver = radicle_papyrus_form_resolver{};
      runtime->runtime.setFormData(fo4::papyrus::FormData{});
      return RADICLE_STATUS_OK;
    }
    runtime->resolver = *resolver;
    radicle_papyrus_runtime* raw = runtime;
    fo4::papyrus::FormData data;
    data.environment = &env->value;
    data.keyOf = [raw](const ObjectRef& object) -> std::optional<fo4::FormKey> {
      if (raw->resolver.form_key_of == nullptr) return std::nullopt;
      radicle_papyrus_object handle{object};
      radicle_form_key key{nullptr, 0};
      if (raw->resolver.form_key_of(raw->resolver.user, &handle, &key) != 1) return std::nullopt;
      return radicle_c_env_detail::to_form_key(key);
    };
    data.handleFor = [raw, env](const fo4::FormKey& key) -> std::optional<uint64_t> {
      if (raw->resolver.object_for == nullptr) return std::nullopt;
      const radicle_form_key c_key = radicle_c_env_detail::to_c_key(*env, key);
      uint64_t handle = 0;
      if (raw->resolver.object_for(raw->resolver.user, &c_key, &handle) != 1) return std::nullopt;
      return handle;
    };
    runtime->runtime.setFormData(std::move(data));
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_set_diagnostics(radicle_papyrus_runtime* runtime,
                                                      const radicle_papyrus_diagnostic_callbacks* callbacks) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime is required");
  }
  if (callbacks != nullptr && callbacks->struct_size < sizeof(radicle_papyrus_diagnostic_callbacks)) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "the diagnostic callbacks struct is too small");
  }
  return radicle_c_env_detail::guarded("unknown exception while installing diagnostics", [&] {
    runtime->diagnostics = callbacks == nullptr ? radicle_papyrus_diagnostic_callbacks{} : *callbacks;
    if (runtime->diagnostics.unbound_native == nullptr) {
      runtime->runtime.setNativeDiagnostics(nullptr);
      return RADICLE_STATUS_OK;
    }
    radicle_papyrus_runtime* raw = runtime;
    runtime->runtime.setNativeDiagnostics([raw](const fo4::papyrus::NativeDiagnostic& report) {
      std::vector<radicle_papyrus_value> values;
      values.reserve(report.args.size());
      for (const Value& argument : report.args) values.push_back(radicle_papyrus_value{argument});
      std::vector<const radicle_papyrus_value*> args;
      args.reserve(values.size());
      for (const radicle_papyrus_value& value : values) args.push_back(&value);
      std::optional<radicle_papyrus_object> self;
      if (report.self.type == ValueType::Object && report.self.object != nullptr) {
        self = radicle_papyrus_object{*report.self.object};
      }
      radicle_papyrus_native_diagnostic diagnostic{};
      diagnostic.struct_size = sizeof(diagnostic);
      diagnostic.script = report.script.c_str();
      diagnostic.function = report.function.c_str();
      diagnostic.self = self.has_value() ? &*self : nullptr;
      diagnostic.args = args.data();
      diagnostic.arg_count = args.size();
      diagnostic.caller_instance = report.callerInstance;
      diagnostic.owner_kind = static_cast<radicle_papyrus_owner_kind>(report.callerOwner.kind);
      diagnostic.owner_base_form_key = report.callerOwner.baseFormKey.c_str();
      diagnostic.owner_discriminator = report.callerOwner.discriminator.c_str();
      diagnostic.caller_script = report.callerScript.c_str();
      diagnostic.caller_function = report.callerFunction.c_str();
      diagnostic.line = report.line;
      diagnostic.declared = report.declared ? 1 : 0;
      raw->diagnostics.unbound_native(raw->diagnostics.user, &diagnostic);
    });
    return RADICLE_STATUS_OK;
  });
}

radicle_papyrus_native_binding radicle_papyrus_runtime_native_binding(const radicle_papyrus_runtime* runtime,
                                                                      const char* script, const char* function) {
  if (runtime == nullptr || script == nullptr || function == nullptr) return RADICLE_PAPYRUS_NATIVE_BINDING_NONE;
  try {
    return static_cast<radicle_papyrus_native_binding>(runtime->runtime.nativeBinding(script, function));
  } catch (...) {
    return RADICLE_PAPYRUS_NATIVE_BINDING_NONE;
  }
}

radicle_status radicle_papyrus_runtime_set_diagnostics_enabled(radicle_papyrus_runtime* runtime, int32_t enabled) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime is required");
  }
  runtime->runtime.setDiagnosticsEnabled(enabled != 0);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_papyrus_runtime_undispatched_event(radicle_papyrus_runtime* runtime, size_t index,
                                                          uint64_t* out_instance, const char** out_event) {
  radicle_c_detail::clear_error();
  if (out_instance != nullptr) *out_instance = 0;
  if (out_event != nullptr) *out_event = nullptr;
  if (runtime == nullptr || out_instance == nullptr || out_event == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime, out_instance and out_event are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while listing undispatched events", [&] {
    if (index == 0) runtime->undispatched = runtime->runtime.undispatchedEvents();
    if (index >= runtime->undispatched.size()) return RADICLE_STATUS_NOT_FOUND;
    *out_instance = runtime->undispatched[index].instance;
    *out_event = runtime->undispatched[index].event.c_str();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_unbound_native_hit(radicle_papyrus_runtime* runtime, size_t index,
                                                          const char** out_script, const char** out_function,
                                                          uint64_t* out_count) {
  radicle_c_detail::clear_error();
  if (out_script != nullptr) *out_script = nullptr;
  if (out_function != nullptr) *out_function = nullptr;
  if (out_count != nullptr) *out_count = 0;
  if (runtime == nullptr || out_script == nullptr || out_function == nullptr || out_count == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT,
                                  "runtime, out_script, out_function and out_count are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while listing unbound native hits", [&] {
    if (index == 0) runtime->unboundHits = runtime->runtime.unboundNativeHits();
    if (index >= runtime->unboundHits.size()) return RADICLE_STATUS_NOT_FOUND;
    *out_script = runtime->unboundHits[index].script.c_str();
    *out_function = runtime->unboundHits[index].function.c_str();
    *out_count = runtime->unboundHits[index].count;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_unbound_declared_native(radicle_papyrus_runtime* runtime, size_t index,
                                                               const char** out_script, const char** out_function,
                                                               uint64_t* out_hits) {
  radicle_c_detail::clear_error();
  if (out_script != nullptr) *out_script = nullptr;
  if (out_function != nullptr) *out_function = nullptr;
  if (out_hits != nullptr) *out_hits = 0;
  if (runtime == nullptr || out_script == nullptr || out_function == nullptr || out_hits == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT,
                                  "runtime, out_script, out_function and out_hits are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while listing unbound declared natives", [&] {
    if (index == 0) runtime->unboundDeclared = runtime->runtime.unboundDeclaredNatives();
    if (index >= runtime->unboundDeclared.size()) return RADICLE_STATUS_NOT_FOUND;
    *out_script = runtime->unboundDeclared[index].script.c_str();
    *out_function = runtime->unboundDeclared[index].function.c_str();
    *out_hits = runtime->unboundDeclared[index].hits;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_reset_unbound_native_hits(radicle_papyrus_runtime* runtime) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime is required");
  }
  return radicle_c_env_detail::guarded("unknown exception while resetting unbound native hits", [&] {
    runtime->runtime.resetUnboundNativeHits();
    runtime->unboundHits.clear();
    return RADICLE_STATUS_OK;
  });
}

}  // extern "C"
