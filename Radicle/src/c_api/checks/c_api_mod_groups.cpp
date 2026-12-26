#include "fo4/c_api_conflict.h"

#include "../core/c_api_env_internal.hpp"

#include "fo4/checks/mod_group_store.hpp"

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

std::vector<fo4::ModGroupPlugin> loaded_plugins(const radicle_env& env) {
  std::vector<fo4::ModGroupPlugin> plugins;
  plugins.reserve(env.value.plugins().size());
  for (const auto& info : env.value.plugins()) plugins.push_back({info.key, info.path});
  return plugins;
}

std::string_view text_or_empty(const char* text) {
  return text == nullptr ? std::string_view{} : std::string_view(text);
}

template <class Fn>
radicle_status mod_group_guard(const char* what, Fn&& fn) {
  return guarded(what, [&]() -> radicle_status {
    try {
      return fn();
    } catch (const fo4::ModGroupStoreError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

}  // namespace

extern "C" {

radicle_status radicle_env_describe_mod_groups(const radicle_env* env,
                                               const char* stored_json,
                                               uint8_t** out_bytes,
                                               size_t* out_size) {
  clear_error();
  zero_outs(out_bytes, out_size);
  if (!all_present(env, out_bytes, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_bytes and out_size are required");
  return mod_group_guard("unknown exception while describing mod groups", [&] {
    const auto plugins = loaded_plugins(*env);
    return copy_out_bytes(fo4::describe_mod_groups_json(plugins, text_or_empty(stored_json)), out_bytes, out_size);
  });
}

radicle_status radicle_mod_groups_stored_from_rows(const char* rows_json, uint8_t** out_bytes, size_t* out_size) {
  clear_error();
  zero_outs(out_bytes, out_size);
  if (!all_present(rows_json, out_bytes, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "rows_json, out_bytes and out_size are required");
  return mod_group_guard("unknown exception while storing mod groups", [&] {
    return copy_out_bytes(fo4::mod_groups_stored_from_rows(rows_json), out_bytes, out_size);
  });
}

radicle_status radicle_mod_groups_import(const char* text,
                                         int32_t replace,
                                         const char* stored_json,
                                         uint8_t** out_bytes,
                                         size_t* out_size,
                                         size_t* out_imported) {
  clear_error();
  zero_outs(out_bytes, out_size, out_imported);
  if (!all_present(text, out_bytes, out_size, out_imported))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "text, out_bytes, out_size and out_imported are required");
  return mod_group_guard("unknown exception while importing mod groups", [&] {
    const auto result = fo4::import_mod_groups_text(text, replace != 0, text_or_empty(stored_json));
    const auto status = copy_out_bytes(result.stored_json, out_bytes, out_size);
    if (status == RADICLE_STATUS_OK) *out_imported = result.imported;
    return status;
  });
}

radicle_status radicle_env_update_mod_group_crcs(const radicle_env* env,
                                                 const char* stored_json,
                                                 const char* name,
                                                 uint32_t mode,
                                                 uint8_t** out_bytes,
                                                 size_t* out_size,
                                                 size_t* out_changed) {
  clear_error();
  zero_outs(out_bytes, out_size, out_changed);
  if (!all_present(env, out_bytes, out_size, out_changed))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_bytes, out_size and out_changed are required");
  if ((mode & ~std::uint32_t{RADICLE_MOD_GROUP_CRC_ADD | RADICLE_MOD_GROUP_CRC_UPDATE}) != 0)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "mode has unknown bits");
  return mod_group_guard("unknown exception while updating mod group CRCs", [&] {
    const auto plugins = loaded_plugins(*env);
    const auto result = fo4::update_stored_mod_group_crcs(plugins, text_or_empty(stored_json), text_or_empty(name),
                                                          (mode & RADICLE_MOD_GROUP_CRC_ADD) != 0,
                                                          (mode & RADICLE_MOD_GROUP_CRC_UPDATE) != 0);
    const auto status = copy_out_bytes(result.stored_json, out_bytes, out_size);
    if (status == RADICLE_STATUS_OK) *out_changed = result.changed;
    return status;
  });
}

}  // extern "C"
