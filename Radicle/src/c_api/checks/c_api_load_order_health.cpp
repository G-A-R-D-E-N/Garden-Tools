#include "fo4/c_api_conflict.h"

#include "../core/c_api_env_internal.hpp"

#include "fo4/environment/load_order_health.hpp"
#include "fo4/environment/plugin_worklist.hpp"

#include <cctype>
#include <memory>
#include <vector>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

}  // namespace

extern "C" {

radicle_status radicle_env_load_order_health(const radicle_env* env,
                                             const int32_t* writable,
                                             uint8_t** out_bytes,
                                             size_t* out_size) {
  clear_error();
  zero_outs(out_bytes, out_size);
  if (!all_present(env, out_bytes, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_bytes and out_size are required");
  return guarded("unknown exception while scanning load order health", [&] {
    std::unique_ptr<bool[]> mask;
    const auto count = env->value.plugins().size();
    if (writable != nullptr) {
      mask = std::make_unique<bool[]>(count);
      for (std::size_t index = 0; index < count; ++index) mask[index] = writable[index] != 0;
    }
    return copy_out_bytes(fo4::env::load_order_health_json(env->value, std::span<const bool>(mask.get(), writable != nullptr ? count : 0)),
                          out_bytes, out_size);
  });
}

radicle_status radicle_env_plugin_worklist(const radicle_env* env,
                                           size_t plugin_index,
                                           const radicle_worklist_query* query,
                                           uint8_t** out_bytes,
                                           size_t* out_size) {
  clear_error();
  zero_outs(out_bytes, out_size);
  if (!all_present(env, out_bytes, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_bytes and out_size are required");
  if (plugin_index >= env->value.plugins().size())
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin_index is out of range");
  return guarded("unknown exception while building the plugin worklist", [&]() -> radicle_status {
    fo4::env::WorklistOptions options;
    const auto request = query == nullptr ? radicle_worklist_query{} : *query;
    const auto parsed = fo4::env::worklist_kind(request.kind == nullptr ? "" : request.kind);
    if (!parsed)
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "kind must be all, added, overrides, winning, losing or conflicted");
    options.kind = *parsed;
    if (request.signature != nullptr && *request.signature != '\0') {
      std::string upper(request.signature);
      for (auto& ch : upper) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
      const auto sig = to_signature(upper.c_str());
      if (!sig) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "signature must be four characters");
      options.signature = sig;
    }
    options.limit = request.limit;
    options.offset = request.offset;
    return copy_out_bytes(fo4::env::plugin_worklist_json(env->value, plugin_index, options), out_bytes, out_size);
  });
}

}  // extern "C"
