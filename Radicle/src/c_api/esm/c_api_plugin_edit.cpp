#include "fo4/c_api_pet_write.h"

#include "../core/c_api_env_internal.hpp"
#include "../core/field_status.hpp"

#include "fo4/checks/plugin_validation.hpp"
#include "fo4/core/formid.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/record_edit.hpp"

#include <cstring>

namespace {
void invalidate_raw_compressed(fo4::Plugin& plugin, const fo4::FormKey& key) {
  if (auto* record = fo4::detail::find_mutable_record(plugin, key)) record->raw_compressed.reset();
}
}  // namespace

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

extern "C" {

radicle_status radicle_plugin_list_move(radicle_plugin* plugin,
                                        radicle_form_key key,
                                        const char* path,
                                        size_t from,
                                        size_t to) {
  clear_error();
  const auto form_key = to_form_key(key);
  if (plugin == nullptr || !form_key || path == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key and path are required");
  }
  return checked("unknown exception while moving a list element", [&] {
    auto working = plugin->value;
    const auto status = fo4::move_record_list_element(working, *form_key, path, from, to);
    if (status != fo4::FieldStatus::ok) return map_status(status);
    if (from != to) invalidate_raw_compressed(working, *form_key);
    plugin->value = std::move(working);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_list_clear(radicle_plugin* plugin,
                                         radicle_form_key key,
                                         const char* path,
                                         size_t* out_removed) {
  clear_error();
  if (out_removed != nullptr) *out_removed = 0;
  const auto form_key = to_form_key(key);
  if (plugin == nullptr || !form_key || path == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key and path are required");
  }
  return checked("unknown exception while clearing a list", [&] {
    auto working = plugin->value;
    size_t removed = 0;
    const auto status = fo4::clear_record_list(working, *form_key, path, removed);
    if (status != fo4::FieldStatus::ok) return map_status(status);
    if (removed > 0) invalidate_raw_compressed(working, *form_key);
    plugin->value = std::move(working);
    if (out_removed != nullptr) *out_removed = removed;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_reset_struct(radicle_plugin* plugin,
                                           radicle_form_key key,
                                           const char* subrecord,
                                           size_t ordinal,
                                           int32_t* out_changed) {
  clear_error();
  if (out_changed != nullptr) *out_changed = 0;
  const auto form_key = to_form_key(key);
  if (plugin == nullptr || !form_key || subrecord == nullptr || std::strlen(subrecord) != 4) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key and a 4-character subrecord are required");
  }
  return checked("unknown exception while resetting a struct", [&] {
    switch (fo4::reset_record_struct(plugin->value, *form_key, fo4::Signature::from_string(subrecord), ordinal)) {
      case fo4::StructEditStatus::updated:
        invalidate_raw_compressed(plugin->value, *form_key);
        if (out_changed != nullptr) *out_changed = 1;
        return RADICLE_STATUS_OK;
      case fo4::StructEditStatus::unchanged:
        return RADICLE_STATUS_OK;
      case fo4::StructEditStatus::record_missing:
        return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
      case fo4::StructEditStatus::subrecord_missing:
        return fail(RADICLE_STATUS_NOT_FOUND, "record has no such subrecord occurrence");
      case fo4::StructEditStatus::unsupported:
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "this subrecord has no resettable struct");
    }
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown struct edit status");
  });
}

radicle_status radicle_plugin_repair_hedr_count(radicle_plugin* plugin, int32_t* out_changed) {
  clear_error();
  if (out_changed != nullptr) *out_changed = 0;
  if (plugin == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin is required");
  return checked("unknown exception while repairing the HEDR count", [&] {
    const auto before = plugin->value.header.record_count;
    fo4::repair_hedr_record_count(plugin->value);
    if (out_changed != nullptr) *out_changed = before != plugin->value.header.record_count ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_update_onam(radicle_plugin* plugin, int32_t* out_status) {
  clear_error();
  if (out_status != nullptr) *out_status = 0;
  if (plugin == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin is required");
  return checked("unknown exception while updating ONAM", [&] {
    auto& value = plugin->value;
    if (!fo4::is_master_plugin(value.header.tes4_flags, value.key)) {
      if (out_status != nullptr) *out_status = 2;
      return RADICLE_STATUS_OK;
    }
    const auto before = value.header.overrides;
    fo4::rebuild_tes4_onam(value);
    if (out_status != nullptr) *out_status = before != value.header.overrides ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

}
