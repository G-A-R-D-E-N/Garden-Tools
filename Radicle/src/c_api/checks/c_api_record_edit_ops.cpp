#include "fo4/c_api_plugin_ops.h"

#include "../core/c_api_env_internal.hpp"

#include "fo4/forms/record_flag_bits.hpp"
#include "fo4/plugin/master_order.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <algorithm>

// --- c_api_record_edit_ops.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

}  // namespace

extern "C" {

radicle_status radicle_plugin_set_record_flag_bit(radicle_plugin* plugin,  const radicle_env* env,  radicle_form_key record, 
    uint32_t bit,  int32_t value,  radicle_record_flag_bit_status* out_status,  int32_t* out_editable) {
  clear_error();
  const auto key = to_form_key(record);
  if (plugin == nullptr || out_status == nullptr || out_editable == nullptr || !key)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record, out_status and out_editable are required");
  if (bit > 31) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bit must be 0 to 31");
  *out_status = RADICLE_RECORD_FLAG_BIT_RECORD_MISSING;
  *out_editable = 0;
  return guarded("unknown exception while setting a record flag bit", [&] {
    if (const auto* existing = fo4::find_record(plugin->value, *key)) {
      *out_editable = fo4::record_flag_bit_editable(existing->header.signature, bit) ? 1 : 0;
    }
    auto next = plugin->value;
    const auto status = fo4::set_record_flag_bit(next, env == nullptr ? nullptr : &env->value, *key, bit, value != 0);
    *out_status = static_cast<radicle_record_flag_bit_status>(status);
    if (status == fo4::RecordFlagBitStatus::changed) plugin->value = std::move(next);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_reorder_masters(radicle_plugin* plugin,  const radicle_env* env,  const char* const* order,  size_t count, 
    radicle_master_reorder_status* out_status) {
  clear_error();
  if (plugin == nullptr || out_status == nullptr || (count != 0 && order == nullptr))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, out_status and the master order are required");
  for (size_t i = 0; i < count; ++i) {
    if (order[i] == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "master names cannot be null");
  }
  *out_status = RADICLE_MASTER_REORDER_WRONG_COUNT;
  return guarded("unknown exception while reordering masters", [&] {
    std::vector<std::string> names;
    names.reserve(count);
    for (size_t i = 0; i < count; ++i) names.emplace_back(order[i]);
    fo4::FormLinkTypeLookup types;
    if (env != nullptr) {
      types = [own = fo4::plugin_type_lookup(plugin->value), &loaded = env->value,
               masters = plugin->value.header.masters](const fo4::FormKey& key) -> std::optional<fo4::Signature> {
        if (auto found = own(key)) return found;
        const auto versions = loaded.versions(key);
        for (auto version = versions.rbegin(); version != versions.rend(); ++version) {
          const auto& source = loaded.plugin(version->plugin).key;
          if (std::any_of(masters.begin(), masters.end(), [&](const auto& master) { return master.key == source; }))
            return version->record->header.signature;
        }
        return std::nullopt;
      };
    }
    auto next = plugin->value;
    const auto status = fo4::reorder_masters(next, names, std::move(types));
    *out_status = static_cast<radicle_master_reorder_status>(status);
    if (status == fo4::MasterReorderStatus::reordered) plugin->value = std::move(next);
    return RADICLE_STATUS_OK;
  });
}

}  // extern "C"
