#include "fo4/c_api_conflict.h"
#include "fo4/c_api_env.h"

#include "../core/c_api_env_internal.hpp"

#include "fo4/graph/record_versions.hpp"

#include <stdexcept>

// --- c_api_record_versions.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

}  // namespace

extern "C" {

radicle_status radicle_env_override_check(const radicle_env* env,  const char* target_plugin,  radicle_form_key key,
    int32_t* out_loses,  char*** out_strings,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, target_plugin, out_loses, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, target_plugin, out_loses, out_strings and out_count are required");
  radicle_c_detail::zero_outs(out_loses, out_strings, out_count);
  return guarded("unknown exception while checking later overrides", [&] {
    const auto form_key = to_form_key(key);
    if (!form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    const auto check = fo4::later_overrides(env->value, target_plugin, *form_key);
    const auto status = copy_strings(check.later, out_strings, out_count);
    if (status == RADICLE_STATUS_OK) *out_loses = check.loses() ? 1 : 0;
    return status;
  });
}

radicle_status radicle_env_version_stack(const radicle_env* env,  radicle_form_key key,  char*** out_strings,
    size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_strings and out_count are required");
  radicle_c_detail::zero_outs(out_strings, out_count);
  return guarded("unknown exception while listing the record version stack", [&] {
    const auto form_key = to_form_key(key);
    if (!form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    std::vector<std::string> rows;
    for (const auto& version : fo4::record_version_stack(env->value, *form_key)) {
      rows.push_back(version.plugin + "\t" + std::to_string(version.plugin_index) + "\t" + std::string(version.role));
    }
    return copy_strings(rows, out_strings, out_count);
  });
}

radicle_status radicle_env_record_diff(const radicle_env* env,  radicle_form_key key,  int32_t include_raw,
    char*** out_strings,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_strings and out_count are required");
  radicle_c_detail::zero_outs(out_strings, out_count);
  return guarded("unknown exception while comparing record versions", [&] {
    const auto form_key = to_form_key(key);
    if (!form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    try {
      const auto json = fo4::record_version_diff_json(env->value, *form_key, include_raw != 0);
      return copy_strings(std::vector<std::string>{json}, out_strings, out_count);
    } catch (const std::out_of_range& error) {
      return fail_exception(RADICLE_STATUS_NOT_FOUND, error);
    }
  });
}

radicle_status radicle_env_plugin_signature_counts(const radicle_env* env,  const char* plugin,  char*** out_strings,
    size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, plugin, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, plugin, out_strings and out_count are required");
  radicle_c_detail::zero_outs(out_strings, out_count);
  return guarded("unknown exception while counting plugin records", [&] {
    const auto index = env->value.find_plugin(plugin);
    if (!index) return fail(RADICLE_STATUS_NOT_FOUND, "plugin is not loaded in this environment");
    std::vector<std::string> rows;
    for (const auto& row : fo4::plugin_signature_counts(env->value, *index)) {
      rows.push_back(row.signature.to_string() + "\t" + std::to_string(row.count));
    }
    return copy_strings(rows, out_strings, out_count);
  });
}

radicle_status radicle_env_plugin_record_keys(const radicle_env* env,  const char* plugin,  const char* signature,
    char*** out_strings,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, plugin, signature, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, plugin, signature, out_strings and out_count are required");
  radicle_c_detail::zero_outs(out_strings, out_count);
  return guarded("unknown exception while listing plugin records", [&] {
    const auto filter = to_signature(signature);
    if (!filter) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "signature must be four characters");
    const auto index = env->value.find_plugin(plugin);
    if (!index) return fail(RADICLE_STATUS_NOT_FOUND, "plugin is not loaded in this environment");
    std::vector<std::string> rows;
    for (const auto& form_key : fo4::plugin_record_keys(env->value, *index, *filter)) rows.push_back(form_key.to_string());
    return copy_strings(rows, out_strings, out_count);
  });
}

}  // extern "C"
