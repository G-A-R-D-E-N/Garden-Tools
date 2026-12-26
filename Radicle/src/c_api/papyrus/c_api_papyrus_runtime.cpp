#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_internal.hpp"
#include "c_api_papyrus_internal.hpp"
#include "c_api_papyrus_runtime_internal.hpp"
#include "c_api_pex_internal.hpp"
#include "fo4/c_api_papyrus_runtime.h"
#include "fo4/papyrus/runtime.hpp"

#include <charconv>

using namespace fo4::papyrus;


namespace radicle_c_papyrus_detail {

namespace {

template <typename T>
std::optional<T> parseDecimal(const std::string& text) {
  if (text.empty()) return std::nullopt;
  T value{};
  const char* begin = text.data();
  const char* end = begin + text.size();
  const auto result = std::from_chars(begin, end, value, 10);
  if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
  return value;
}

}

std::optional<OwnerId> ownerFrom(radicle_papyrus_owner_kind kind, const char* base, const char* discriminator) {
  if (base == nullptr || *base == '\0') return std::nullopt;
  const std::string baseKey(base);
  const std::string disc = discriminator == nullptr ? std::string() : std::string(discriminator);
  switch (kind) {
    case RADICLE_PAPYRUS_OWNER_FORM:
      return OwnerId::forForm(baseKey);
    case RADICLE_PAPYRUS_OWNER_PLACED_REFERENCE:
      if (disc.empty()) return std::nullopt;
      return OwnerId::forPlacedReference(baseKey, disc);
    case RADICLE_PAPYRUS_OWNER_DYNAMIC_REFERENCE:
      if (disc.empty()) return std::nullopt;
      return OwnerId::forDynamicReference(baseKey, disc);
    case RADICLE_PAPYRUS_OWNER_QUEST_ALIAS: {
      const auto aliasId = parseDecimal<std::int32_t>(disc);
      if (!aliasId.has_value()) return std::nullopt;
      return OwnerId::forQuestAlias(baseKey, *aliasId);
    }
    case RADICLE_PAPYRUS_OWNER_RUNTIME_INSTANCE: {
      const auto instanceId = parseDecimal<std::int64_t>(disc);
      if (!instanceId.has_value()) return std::nullopt;
      return OwnerId::forRuntimeInstance(baseKey, *instanceId);
    }
  }
  return std::nullopt;
}

}  // namespace radicle_c_papyrus_detail

namespace {

using radicle_c_papyrus_detail::make_value;
using radicle_c_papyrus_detail::ownerFrom;
using radicle_c_papyrus_detail::to_c_status;


radicle_papyrus_call_state callStateFrom(CallState state) {
  switch (state) {
    case CallState::Pending:
      return RADICLE_PAPYRUS_CALL_PENDING;
    case CallState::Waiting:
      return RADICLE_PAPYRUS_CALL_WAITING;
    case CallState::Done:
      return RADICLE_PAPYRUS_CALL_DONE;
    case CallState::Failed:
      return RADICLE_PAPYRUS_CALL_FAILED;
    case CallState::Dropped:
      return RADICLE_PAPYRUS_CALL_DROPPED;
  }
  return RADICLE_PAPYRUS_CALL_FAILED;
}

void copyStep(const fo4::papyrus::SchedulerStepResult& result, radicle_papyrus_step_result* out) {
  out->spent = result.spent;
  out->completed = result.completed;
  out->parked = result.parked;
  out->paused = result.paused;
  out->refused = result.refused;
  out->dropped = result.dropped;
  out->waiting = result.waiting;
}

bool collect_values(const radicle_papyrus_value* const* args, size_t arg_count, std::vector<Value>& values) {
  values.reserve(arg_count);
  for (size_t i = 0; i < arg_count; ++i) {
    if (args[i] == nullptr) return false;
    values.push_back(args[i]->value);
  }
  return true;
}

template <typename Fn>
radicle_status register_for_instance(radicle_papyrus_runtime* runtime, uint64_t instance, bool extra_missing,
                                     const char* req_msg, const char* what, int64_t* out_handle, Fn&& fn) {
  radicle_c_detail::clear_error();
  if (out_handle != nullptr) *out_handle = 0;
  if (runtime == nullptr || out_handle == nullptr || extra_missing) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, req_msg);
  }
  const std::optional<OwnerId> owner = runtime->runtime.instanceOwner(instance);
  if (!owner.has_value()) return radicle_c_detail::fail(RADICLE_STATUS_NOT_FOUND, "the instance does not exist");
  return radicle_c_env_detail::guarded(what, [&] {
    return fn(*owner, *out_handle);
  });
}

template <typename Fn>
int32_t safe_flag(const radicle_papyrus_runtime* runtime, const char* text, Fn&& fn) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr || text == nullptr) return 0;
  int32_t result = 0;
  radicle_c_detail::guard_exceptions("unknown exception while querying runtime", [&]() -> radicle_status {
    result = fn(runtime->runtime) ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
  return result;
}

}  // namespace

extern "C" {

radicle_status radicle_papyrus_runtime_create(const radicle_papyrus_runtime_callbacks* callbacks,
                                              radicle_papyrus_runtime** out_runtime) {
  radicle_c_detail::clear_error();
  if (out_runtime == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_runtime is required");
  }
  *out_runtime = nullptr;
  return radicle_c_env_detail::guarded("unknown exception while creating the Papyrus runtime", [&] {
    auto runtime = std::make_unique<radicle_papyrus_runtime>();
    if (callbacks != nullptr) runtime->callbacks = *callbacks;
    radicle_papyrus_runtime* raw = runtime.get();
    raw->runtime.setGate([raw](std::string_view key) {
      if (raw->callbacks.gate == nullptr) return true;
      const std::string text(key);
      return raw->callbacks.gate(raw->callbacks.user, text.c_str()) != 0;
    });
    *out_runtime = runtime.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_papyrus_runtime_destroy(radicle_papyrus_runtime* runtime) {
  radicle_c_detail::clear_error();
  delete runtime;
}

radicle_status radicle_papyrus_runtime_add_pex(radicle_papyrus_runtime* runtime, const radicle_pex* pex) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr || pex == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime and pex are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while adding a pex file", [&] {
    runtime->pex_files.push_back(pex);
    for (const fo4::pex::PexObject& object : pex->value.objects) runtime->runtime.addScript(&object);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_attach(radicle_papyrus_runtime* runtime, const char* script,
                                              radicle_papyrus_owner_kind owner_kind,
                                              const char* base_form_key, const char* discriminator,
                                              uint64_t* out_instance) {
  radicle_c_detail::clear_error();
  if (out_instance != nullptr) *out_instance = 0;
  if (runtime == nullptr || script == nullptr || out_instance == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT,
                                  "runtime, script and out_instance are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while attaching a script", [&] {
    const std::optional<OwnerId> owner = ownerFrom(owner_kind, base_form_key, discriminator);
    if (!owner.has_value()) return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "the owner is not valid");
    const auto instance = runtime->runtime.attach(script, *owner);
    if (!instance.has_value()) {
      return radicle_c_detail::fail(RADICLE_STATUS_NOT_FOUND, "no loaded pex defines that script");
    }
    *out_instance = *instance;
    return RADICLE_STATUS_OK;
  });
}

int32_t radicle_papyrus_runtime_detach(radicle_papyrus_runtime* runtime, uint64_t instance) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr) return 0;
  return runtime->runtime.detach(instance) ? 1 : 0;
}

radicle_papyrus_lifecycle radicle_papyrus_runtime_lifecycle(const radicle_papyrus_runtime* runtime,
                                                            uint64_t instance) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr) return RADICLE_PAPYRUS_LIFECYCLE_FAILED;
  switch (runtime->runtime.lifecycle(instance)) {
    case Lifecycle::NotInitialized:
      return RADICLE_PAPYRUS_LIFECYCLE_NOT_INITIALIZED;
    case Lifecycle::Initializing:
      return RADICLE_PAPYRUS_LIFECYCLE_INITIALIZING;
    case Lifecycle::Ready:
      return RADICLE_PAPYRUS_LIFECYCLE_READY;
    case Lifecycle::Failed:
      return RADICLE_PAPYRUS_LIFECYCLE_FAILED;
  }
  return RADICLE_PAPYRUS_LIFECYCLE_FAILED;
}

const char* radicle_papyrus_runtime_failure(const radicle_papyrus_runtime* runtime, uint64_t instance) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr) return nullptr;
  return runtime->runtime.failure(instance).c_str();
}

const char* radicle_papyrus_runtime_instance_state(const radicle_papyrus_runtime* runtime,
                                                   uint64_t instance) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr) return nullptr;
  return runtime->runtime.instanceState(instance).c_str();
}

radicle_status radicle_papyrus_runtime_initialize(radicle_papyrus_runtime* runtime, uint64_t instance,
                                                  radicle_papyrus_status* out_status) {
  radicle_c_detail::clear_error();
  if (out_status != nullptr) *out_status = RADICLE_PAPYRUS_STATUS_OK;
  if (runtime == nullptr || out_status == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime and out_status are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while initializing a script", [&] {
    *out_status = to_c_status(runtime->runtime.initialize(instance));
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_mark_initialized(radicle_papyrus_runtime* runtime, uint64_t instance,
                                                        radicle_papyrus_status* out_status) {
  radicle_c_detail::clear_error();
  if (out_status != nullptr) *out_status = RADICLE_PAPYRUS_STATUS_OK;
  if (runtime == nullptr || out_status == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime and out_status are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while marking a script initialized", [&] {
    *out_status = to_c_status(runtime->runtime.markInitialized(instance));
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_send_event(radicle_papyrus_runtime* runtime, uint64_t instance,
                                                  const char* function,
                                                  const radicle_papyrus_value* const* args,
                                                  size_t arg_count,
                                                  radicle_papyrus_status* out_status) {
  radicle_c_detail::clear_error();
  if (out_status != nullptr) *out_status = RADICLE_PAPYRUS_STATUS_OK;
  if (runtime == nullptr || function == nullptr || out_status == nullptr ||
      (args == nullptr && arg_count != 0)) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT,
                                  "runtime, function, out_status and args are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while sending a script event", [&] {
    std::vector<Value> values;
    if (!collect_values(args, arg_count, values)) {
      return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "argument handles must not be null");
    }
    *out_status = to_c_status(runtime->runtime.sendEvent(instance, function, std::move(values)));
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_call_function(radicle_papyrus_runtime* runtime, uint64_t instance,
                                                     const char* function,
                                                     const radicle_papyrus_value* const* args,
                                                     size_t arg_count, uint64_t* out_ticket,
                                                     radicle_papyrus_status* out_status) {
  radicle_c_detail::clear_error();
  if (out_ticket != nullptr) *out_ticket = 0;
  if (out_status != nullptr) *out_status = RADICLE_PAPYRUS_STATUS_OK;
  if (runtime == nullptr || function == nullptr || out_ticket == nullptr || out_status == nullptr ||
      (args == nullptr && arg_count != 0)) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT,
                                  "runtime, function, out_ticket, out_status and args are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while calling a script function", [&] {
    std::vector<Value> values;
    if (!collect_values(args, arg_count, values)) {
      return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "argument handles must not be null");
    }
    fo4::papyrus::Status status = fo4::papyrus::Status::Ok;
    *out_ticket = runtime->runtime.submitCall(instance, function, std::move(values), status);
    *out_status = to_c_status(status);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_call_result(radicle_papyrus_runtime* runtime, uint64_t ticket,
                                                   int32_t consume, radicle_papyrus_call_info* out_info,
                                                   radicle_papyrus_value** out_value) {
  radicle_c_detail::clear_error();
  if (out_value != nullptr) *out_value = nullptr;
  if (runtime == nullptr || out_info == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime and out_info are required");
  }
  if (out_info->struct_size < sizeof(radicle_papyrus_call_info)) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "the call info struct is too small");
  }
  return radicle_c_env_detail::guarded("unknown exception while reading a call result", [&] {
    CallRecord record;
    if (!runtime->runtime.takeResult(ticket, false, record)) {
      return radicle_c_detail::fail(RADICLE_STATUS_NOT_FOUND, "the call ticket is unknown, consumed or evicted");
    }
    if (record.state == CallState::Done && out_value != nullptr) {
      const radicle_status made = make_value(std::move(record.value), out_value);
      if (made != RADICLE_STATUS_OK) return made;
    }
    out_info->state = callStateFrom(record.state);
    out_info->status = to_c_status(record.status);
    out_info->instructions = static_cast<uint64_t>(record.instructions);
    if (record.state == CallState::Failed && !record.detail.empty()) (void)radicle_c_detail::fail(RADICLE_STATUS_OK, record.detail.c_str());
    if (consume != 0) {
      CallRecord released;
      runtime->runtime.takeResult(ticket, true, released);
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_step(radicle_papyrus_runtime* runtime, int32_t budget,
                                            radicle_papyrus_step_result* out_result) {
  radicle_c_detail::clear_error();
  if (out_result != nullptr) *out_result = {};
  if (runtime == nullptr || out_result == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime and out_result are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while stepping the scheduler", [&] {
    if (runtime->runtime.stepping()) {
      return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "the scheduler is already stepping");
    }
    copyStep(runtime->runtime.runStep(budget), out_result);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_run_call(radicle_papyrus_runtime* runtime, uint64_t ticket, int32_t budget,
                                                radicle_papyrus_step_result* out_result) {
  radicle_c_detail::clear_error();
  if (out_result != nullptr) *out_result = {};
  if (runtime == nullptr || out_result == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime and out_result are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while running a call", [&] {
    if (runtime->runtime.stepping()) {
      return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "the scheduler is already stepping");
    }
    const std::optional<fo4::papyrus::SchedulerStepResult> result = runtime->runtime.runCall(ticket, budget);
    if (!result.has_value()) {
      return radicle_c_detail::fail(RADICLE_STATUS_NOT_FOUND, "the call ticket is not pending in the ready queue");
    }
    copyStep(*result, out_result);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_complete_latent(radicle_papyrus_runtime* runtime, uint64_t token,
                                                       const radicle_papyrus_value* value,
                                                       int32_t* out_accepted) {
  radicle_c_detail::clear_error();
  if (out_accepted != nullptr) *out_accepted = 0;
  if (runtime == nullptr || value == nullptr || out_accepted == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT,
                                  "runtime, value and out_accepted are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while completing a latent call", [&] {
    *out_accepted = runtime->runtime.completeLatent(token, value->value) ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_get_variable(const radicle_papyrus_runtime* runtime,
                                                    uint64_t instance, const char* name,
                                                    radicle_papyrus_value** out_value) {
  radicle_c_detail::clear_error();
  if (out_value != nullptr) *out_value = nullptr;
  if (runtime == nullptr || name == nullptr || out_value == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT,
                                  "runtime, name and out_value are required");
  }
  const std::optional<Value> value = runtime->runtime.instanceVariable(instance, name);
  if (!value.has_value()) return radicle_c_detail::fail(RADICLE_STATUS_NOT_FOUND, "the variable is not set");
  return make_value(*value, out_value);
}

radicle_status radicle_papyrus_runtime_set_variable(radicle_papyrus_runtime* runtime, uint64_t instance,
                                                    const char* name,
                                                    const radicle_papyrus_value* value) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr || name == nullptr || value == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime, name and value are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while setting an instance variable", [&] {
    if (!runtime->runtime.setInstanceVariable(instance, name, value->value)) {
      return radicle_c_detail::fail(RADICLE_STATUS_NOT_FOUND, "the instance does not exist");
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_register_custom_event(radicle_papyrus_runtime* runtime,
                                                             uint64_t instance, const char* event_name,
                                                             int64_t* out_handle) {
  return register_for_instance(
      runtime, instance, event_name == nullptr, "runtime, event_name and out_handle are required",
      "unknown exception while registering a custom event", out_handle,
      [&](const OwnerId& owner, int64_t& handle) {
        handle = runtime->runtime.registrations()
                     .registerRegistration(owner, ScriptRegistration::forCustomEvent(event_name))
                     ->handle;
        return RADICLE_STATUS_OK;
      });
}

radicle_status radicle_papyrus_runtime_register_timer(radicle_papyrus_runtime* runtime, uint64_t instance,
                                                      double interval_seconds, int32_t repeats,
                                                      radicle_papyrus_clock clock, int64_t* out_handle) {
  return register_for_instance(
      runtime, instance, false, "runtime and out_handle are required",
      "unknown exception while registering a timer", out_handle,
      [&](const OwnerId& owner, int64_t& handle) {
        const auto src =
            clock == RADICLE_PAPYRUS_CLOCK_GAME_TIME ? ClockSource::GameTime : ClockSource::RealTime;
        handle = runtime->runtime.registrations()
                     .registerRegistration(owner, ScriptRegistration::forTimer(interval_seconds, repeats != 0, src))
                     ->handle;
        return RADICLE_STATUS_OK;
      });
}

radicle_status radicle_papyrus_runtime_unregister(radicle_papyrus_runtime* runtime, int64_t handle,
                                                  int32_t* out_removed) {
  radicle_c_detail::clear_error();
  if (out_removed != nullptr) *out_removed = 0;
  if (runtime == nullptr || out_removed == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime and out_removed are required");
  }
  *out_removed = runtime->runtime.registrations().unregister(handle) ? 1 : 0;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_papyrus_runtime_advance_clock(radicle_papyrus_runtime* runtime, const char* owner,
                                                     double delta_seconds, radicle_papyrus_clock clock,
                                                     int32_t* out_fired) {
  radicle_c_detail::clear_error();
  if (out_fired != nullptr) *out_fired = 0;
  if (runtime == nullptr || owner == nullptr || out_fired == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT,
                                  "runtime, owner and out_fired are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while advancing the clock", [&] {
    *out_fired = runtime->runtime.registrations().advance(
        owner, delta_seconds,
        clock == RADICLE_PAPYRUS_CLOCK_GAME_TIME ? ClockSource::GameTime : ClockSource::RealTime);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_attach_with_properties(
    radicle_papyrus_runtime* runtime, const char* script, radicle_papyrus_owner_kind owner_kind,
    const char* base_form_key, const char* discriminator, const char* const* names,
    const radicle_papyrus_value* const* values, size_t count, uint64_t* out_instance) {
  radicle_c_detail::clear_error();
  if (out_instance != nullptr) *out_instance = 0;
  if (runtime == nullptr || script == nullptr || out_instance == nullptr ||
      (count != 0 && (names == nullptr || values == nullptr))) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT,
                                  "runtime, script, out_instance and the property arrays are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while attaching a script", [&] {
    const std::optional<OwnerId> owner = ownerFrom(owner_kind, base_form_key, discriminator);
    if (!owner.has_value()) {
      return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "the owner is not valid");
    }
    std::vector<std::pair<std::string, Value>> properties;
    properties.reserve(count);
    for (size_t i = 0; i < count; ++i) {
      if (names[i] == nullptr || values[i] == nullptr) {
        return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT,
                                      "property names and values must not be null");
      }
      properties.emplace_back(names[i], values[i]->value);
    }
    const fo4::papyrus::AttachResult result =
        runtime->runtime.attachWithProperties(script, *owner, properties);
    if (result.refusal == fo4::papyrus::AttachRefusal::UnknownScript) {
      return radicle_c_detail::fail(RADICLE_STATUS_NOT_FOUND, result.reason.c_str());
    }
    if (result.refusal != fo4::papyrus::AttachRefusal::None || !result.instance.has_value()) {
      return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, result.reason.c_str());
    }
    *out_instance = *result.instance;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_get_property(const radicle_papyrus_runtime* runtime, uint64_t instance,
                                                    const char* name, radicle_papyrus_value** out_value) {
  radicle_c_detail::clear_error();
  if (out_value != nullptr) *out_value = nullptr;
  if (runtime == nullptr || name == nullptr || out_value == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT,
                                  "runtime, name and out_value are required");
  }
  const std::optional<Value> value = runtime->runtime.instanceProperty(instance, name);
  if (!value.has_value()) return radicle_c_detail::fail(RADICLE_STATUS_NOT_FOUND, "the property is not set");
  return make_value(*value, out_value);
}

radicle_status radicle_papyrus_runtime_register_remote_event(
    radicle_papyrus_runtime* runtime, uint64_t instance, radicle_papyrus_owner_kind source_kind,
    const char* source_base_form_key, const char* source_discriminator, const char* event_name,
    int64_t* out_handle) {
  return register_for_instance(
      runtime, instance, event_name == nullptr, "runtime, event_name and out_handle are required",
      "unknown exception while registering a remote event", out_handle,
      [&](const OwnerId& owner, int64_t& handle) {
        const std::optional<OwnerId> source = ownerFrom(source_kind, source_base_form_key, source_discriminator);
        if (!source.has_value()) {
          return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "the source owner is not valid");
        }
        try {
          handle = runtime->runtime.registrations()
                       .registerRegistration(owner, ScriptRegistration::forRemoteEvent(*source, event_name))
                       ->handle;
        } catch (const std::invalid_argument& error) {
          return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, error.what());
        }
        return RADICLE_STATUS_OK;
      });
}

radicle_status radicle_papyrus_runtime_match_remote_event(
    const radicle_papyrus_runtime* runtime, radicle_papyrus_owner_kind source_kind,
    const char* source_base_form_key, const char* source_discriminator, const char* event_name,
    int64_t* out_handles, uint64_t* out_instances, size_t capacity, size_t* out_count) {
  radicle_c_detail::clear_error();
  if (out_count != nullptr) *out_count = 0;
  if (runtime == nullptr || event_name == nullptr || out_count == nullptr ||
      (capacity != 0 && (out_handles == nullptr || out_instances == nullptr))) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT,
                                  "runtime, event_name, out_count and the output arrays are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while matching a remote event", [&] {
    const std::optional<OwnerId> source = ownerFrom(source_kind, source_base_form_key, source_discriminator);
    if (!source.has_value()) {
      return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "the source owner is not valid");
    }
    const auto matches = runtime->runtime.registrations().matchRemoteEvent(*source, event_name);
    for (size_t i = 0; i < matches.size() && i < capacity; ++i) {
      out_handles[i] = matches[i]->handle;
      out_instances[i] = runtime->runtime.instanceForOwner(matches[i]->owner).value_or(0);
    }
    *out_count = matches.size();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_set_oninit_policy(radicle_papyrus_runtime* runtime,
                                                         radicle_papyrus_oninit_policy policy) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime is required");
  }
  return radicle_c_env_detail::guarded("unknown exception while setting the OnInit policy", [&] {
    switch (policy) {
      case RADICLE_PAPYRUS_ONINIT_REFUSE:
        runtime->runtime.setOnInitArrivalPolicy(OnInitArrivalPolicy::Refuse);
        return RADICLE_STATUS_OK;
      case RADICLE_PAPYRUS_ONINIT_QUEUE:
        runtime->runtime.setOnInitArrivalPolicy(OnInitArrivalPolicy::QueueAsApproximation);
        return RADICLE_STATUS_OK;
    }
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "the OnInit policy is not valid");
  });
}

radicle_status radicle_papyrus_runtime_set_skip_unbound_natives(radicle_papyrus_runtime* runtime, int32_t enabled) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime is required");
  }
  return radicle_c_env_detail::guarded("unknown exception while setting the unbound native policy", [&] {
    runtime->runtime.setSkipUnboundNatives(enabled != 0);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_set_max_parks(radicle_papyrus_runtime* runtime, int32_t parks) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime is required");
  }
  if (parks < 1) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "the park limit must be at least 1");
  }
  return radicle_c_env_detail::guarded("unknown exception while setting the park limit", [&] {
    runtime->runtime.setMaxParksPerEvent(parks);
    return RADICLE_STATUS_OK;
  });
}

int32_t radicle_papyrus_runtime_has_script(const radicle_papyrus_runtime* runtime, const char* name) {
  return safe_flag(runtime, name, [&](const Runtime& rt) {
    return rt.hasScript(name);
  });
}

int32_t radicle_papyrus_runtime_instance_declares(const radicle_papyrus_runtime* runtime, uint64_t instance,
                                                  const char* function) {
  return safe_flag(runtime, function, [&](const Runtime& rt) {
    return rt.instanceDeclares(instance, function);
  });
}

int32_t radicle_papyrus_runtime_instance_attached(const radicle_papyrus_runtime* runtime, uint64_t instance) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr) return 0;
  try {
    return runtime->runtime.instanceDetached(instance) ? 0 : 1;
  } catch (...) {
    return 0;
  }
}

const char* radicle_papyrus_runtime_instance_script(const radicle_papyrus_runtime* runtime, uint64_t instance) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr) return nullptr;
  try {
    if (!runtime->runtime.instanceOwner(instance).has_value()) return nullptr;
    return runtime->runtime.instanceScript(instance).c_str();
  } catch (...) {
    return nullptr;
  }
}

radicle_status radicle_papyrus_runtime_list_instances(const radicle_papyrus_runtime* runtime, uint64_t* out_ids,
                                                      size_t capacity, size_t* out_count) {
  radicle_c_detail::clear_error();
  if (out_count != nullptr) *out_count = 0;
  if (runtime == nullptr || out_count == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime and out_count are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while listing instances", [&] {
    const std::vector<InstanceId> ids = runtime->runtime.instanceIds();
    *out_count = ids.size();
    if (out_ids != nullptr) {
      for (size_t i = 0; i < ids.size() && i < capacity; ++i) out_ids[i] = ids[i];
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_runtime_get_stats(const radicle_papyrus_runtime* runtime,
                                                 radicle_papyrus_runtime_stats* out) {
  radicle_c_detail::clear_error();
  if (runtime == nullptr || out == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "runtime and out are required");
  }
  if (out->struct_size < sizeof(radicle_papyrus_runtime_stats)) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "the stats struct is too small");
  }
  return radicle_c_env_detail::guarded("unknown exception while reading the runtime statistics", [&] {
    const Runtime& source = runtime->runtime;
    out->ready = static_cast<int32_t>(source.readyCount());
    out->waiting = static_cast<int32_t>(source.waitingCount());
    out->completed = source.completedEvents();
    out->parked = source.parkedEvents();
    out->paused = source.pausedEvents();
    out->refused = source.refusedEvents();
    out->dropped = source.droppedEvents();
    out->waiting_events = source.waitingEvents();
    out->refused_completions = source.refusedCompletions();
    out->queued_during_oninit = source.queuedDuringOnInit();
    out->native_target_refusals = source.nativeTargetRefusals();
    out->overrides_handled = source.overridesHandled();
    out->overrides_declined = source.overridesDeclined();
    out->overrides_refused = source.overridesRefused();
    return RADICLE_STATUS_OK;
  });
}

}  // extern "C"
