
#include "c_api_forms_internal.hpp"

#include "fo4/plugin/field_access.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/forms/furniture_markers.hpp"
#include "fo4/forms/record_flags.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include "fo4/schema/scalar.hpp"
#include "fo4/environment/cell_view.hpp"
#include "fo4/forms/cell.hpp"

// --- c_api_fields.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

radicle_status bad_argument(const std::exception& error) {
  return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
}

radicle_status map_scalar_status(fo4::ScalarMutationStatus status) {
  switch (status) {
    case fo4::ScalarMutationStatus::record_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
    case fo4::ScalarMutationStatus::subrecord_missing:
      return fail(RADICLE_STATUS_NOT_FOUND,
                  "record has no such field occurrence, or the field is outside its supported payload layout");
    case fo4::ScalarMutationStatus::next_alias_id_too_low:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "QUST Next Alias ID must stay above every existing alias ID");
    default:
      return RADICLE_STATUS_OK;
  }
}

radicle_status map_list_status(fo4::schema::FormLinkListMutationStatus status) {
  using Status = fo4::schema::FormLinkListMutationStatus;
  switch (status) {
    case Status::updated:
    case Status::unchanged:
      return RADICLE_STATUS_OK;
    case Status::record_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
    case Status::container_index_out_of_range:
    case Status::index_out_of_range:
      return fail(RADICLE_STATUS_NOT_FOUND, "list index is out of range");
    case Status::record_mismatch:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "list path does not apply to this record type");
    case Status::target_type_mismatch:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "target record type is not allowed in this list");
    case Status::insertion_boundary_unavailable:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "this list cannot be inserted into here");
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown list mutation status");
}

radicle_status map_group_status(fo4::SubrecordGroupMutationStatus status) {
  using Status = fo4::SubrecordGroupMutationStatus;
  switch (status) {
    case Status::updated:
    case Status::unchanged:
      return RADICLE_STATUS_OK;
    case Status::record_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
    case Status::index_out_of_range:
      return fail(RADICLE_STATUS_NOT_FOUND, "subrecord group index is out of range");
    case Status::subrecord_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "record has no such subrecord group");
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown subrecord group mutation status");
}

template <typename Mutate>
radicle_status subrecord_group_edit(radicle_plugin* plugin, radicle_form_key key, const char* group_path, Mutate&& mutate,
                                    bool allow_scoped = true) {
  const auto form_key = to_form_key(key);
  if (plugin == nullptr || !form_key || group_path == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key and group path are required");
  }
  fo4::assign_record_form_keys(plugin->value);
  try {
    fo4::ScopedGroupPath group;
    switch (fo4::resolve_group_path(plugin->value, *form_key, group_path, group)) {
      case fo4::FieldStatus::ok: break;
      case fo4::FieldStatus::record_missing: return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
      case fo4::FieldStatus::index_out_of_range:
        return fail(RADICLE_STATUS_NOT_FOUND, "parent element index is out of range");
      default: return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unknown subrecord group path");
    }
    if (!allow_scoped && group.within) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a scoped group path is not supported by this call");
    return map_group_status(mutate(plugin->value, *form_key, group.group,
                                   group.within ? &*group.within : nullptr));
  } catch (const fo4::schema::SubrecordGroupError& error) {
    return bad_argument(error);
  }
}

std::optional<fo4::schema::FormLinkListDescriptor> list_descriptor(const char* path) {
  const std::string_view text{path};
  if (text.size() < 6 || text[4] != '\\') return std::nullopt;
  return fo4::schema::formlink_list_descriptor(fo4::Signature::from_string(text.substr(0, 4)), text);
}

fo4::FormKey optional_target(const radicle_form_key* target) {
  return target == nullptr ? fo4::FormKey{} : *to_form_key(*target);
}

bool target_valid(const radicle_form_key* target) {
  return target == nullptr || to_form_key(*target).has_value();
}

radicle_status map_record_flag_status(fo4::RecordFlagWriteStatus status, int32_t* out_changed) {
  switch (status) {
    case fo4::RecordFlagWriteStatus::changed:
      if (out_changed != nullptr) *out_changed = 1;
      return RADICLE_STATUS_OK;
    case fo4::RecordFlagWriteStatus::unchanged:
      return RADICLE_STATUS_OK;
    case fo4::RecordFlagWriteStatus::record_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
    case fo4::RecordFlagWriteStatus::unknown_flag:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unknown record flag path");
    case fo4::RecordFlagWriteStatus::signature_mismatch:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "the record flag row belongs to another record type");
    case fo4::RecordFlagWriteStatus::header_record:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the TES4 header carries no schema record flag");
    case fo4::RecordFlagWriteStatus::deleted_bit:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "the Deleted bit is not a schema record flag; mark the override deleted instead");
    case fo4::RecordFlagWriteStatus::target_cell_missing:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "the reference has no cell to move to for its new persistence");
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown record flag status");
}

template <typename Fn>
radicle_status guarded_list_edit(radicle_plugin* plugin, radicle_form_key key, const char* path,
                                 const char* what, Fn&& fn) {
  clear_error();
  return guarded(what, [&] {
    const auto form_key = to_form_key(key);
    if (plugin == nullptr || !form_key || path == nullptr) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key and path are required");
    }
    const auto list = list_descriptor(path);
    if (!list) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unknown FormLink list path");
    try {
      return fn(plugin->value, *form_key, *list);
    } catch (const fo4::schema::FormLinkListError& error) {
      return bad_argument(error);
    } catch (const fo4::FormIdError& error) {
      return bad_argument(error);
    }
  });
}

template <typename Fn>
radicle_status guarded_list_target_edit(radicle_plugin* plugin, radicle_form_key key, const char* path,
                                        const radicle_form_key* target, const char* what, Fn&& fn) {
  clear_error();
  return guarded(what, [&] {
    const auto form_key = to_form_key(key);
    if (plugin == nullptr || !form_key || path == nullptr || !target_valid(target)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key, path and a valid target or NULL are required");
    }
    const auto list = list_descriptor(path);
    if (!list) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unknown FormLink list path");
    try {
      return fn(plugin->value, *form_key, *list);
    } catch (const fo4::schema::FormLinkListError& error) {
      return bad_argument(error);
    } catch (const fo4::FormIdError& error) {
      return bad_argument(error);
    }
  });
}

template <typename Mutate>
radicle_status guarded_group_edit(radicle_plugin* plugin, radicle_form_key key, const char* group_path,
                                  const char* what, Mutate&& mutate, bool allow_scoped = true) {
  clear_error();
  return guarded(what, [&] {
    return subrecord_group_edit(plugin, key, group_path, std::forward<Mutate>(mutate), allow_scoped);
  });
}

}

extern "C" {

radicle_status radicle_plugin_set_record_flag(radicle_plugin* plugin,  radicle_form_key key,  const char* path, 
    int32_t value,  int32_t* out_changed) {
  clear_error();
  if (out_changed != nullptr) *out_changed = 0;
  return guarded("unknown exception while setting a record flag", [&] {
    const auto form_key = to_form_key(key);
    if (plugin == nullptr || !form_key || path == nullptr) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key and path are required");
    }
    if (value != 0 && value != 1) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a record flag value must be 0 or 1");
    try {
      return map_record_flag_status(
          fo4::write_record_flag(plugin->value, *form_key, path, value != 0), out_changed);
    } catch (const std::invalid_argument& error) {
      // Constraint: a record whose payload cannot be decoded is refused by the setter before any bit moves.
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

radicle_status radicle_plugin_get_record_flag(const radicle_plugin* plugin,  radicle_form_key key,  const char* path, 
    int32_t* out_value) {
  clear_error();
  if (out_value != nullptr) *out_value = 0;
  return guarded("unknown exception while reading a record flag", [&] {
    const auto form_key = to_form_key(key);
    if (plugin == nullptr || !form_key || path == nullptr || out_value == nullptr) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "plugin, a valid record key, path and out_value are required");
    }
    const auto* descriptor = fo4::schema::record_flag_descriptor(path);
    if (descriptor == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unknown record flag path");
    const auto* record = fo4::find_record(plugin->value, *form_key);
    if (record == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
    if (record->header.signature != descriptor->signature) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "the record flag row belongs to another record type");
    }
    *out_value = fo4::schema::record_flag_set(*record, *descriptor) ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_set_record_scalar_at(radicle_plugin* plugin,  radicle_form_key key,  const char* path, 
    size_t index,  const char* value) {
  clear_error();
  return guarded("unknown exception while setting scalar field", [&] {
    const auto form_key = to_form_key(key);
    if (plugin == nullptr || !form_key || path == nullptr || value == nullptr) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key, path and value are required");
    }
    const auto field = fo4::schema::scalar_field_descriptor(path);
    if (!field) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unknown scalar field path");
    try {
      return map_scalar_status(fo4::set_record_scalar(plugin->value, *form_key, *field, index, value));
    } catch (const fo4::schema::ScalarError& error) {
      return bad_argument(error);
    }
  });
}

radicle_status radicle_plugin_set_record_string(radicle_plugin* plugin,  radicle_form_key key,  const char* path, 
    size_t index,  const char* utf8) {
  clear_error();
  return guarded("unknown exception while setting string field", [&] {
    const auto form_key = to_form_key(key);
    if (plugin == nullptr || !form_key || path == nullptr || utf8 == nullptr) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key, path and text are required");
    }
    const auto field = fo4::schema::scalar_field_descriptor(path);
    if (!field) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unknown string field path");
    const auto stored = fo4::text::utf8_to_windows1252(utf8);
    if (!stored) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "text is not valid UTF-8 representable in Windows-1252");
    try {
      return map_scalar_status(fo4::set_record_string(plugin->value, *form_key, *field, index, *stored));
    } catch (const fo4::schema::ScalarError& error) {
      return bad_argument(error);
    }
  });
}

radicle_status radicle_plugin_set_record_editor_id(radicle_plugin* plugin, radicle_form_key key, const char* editor_id) {
  clear_error();
  return guarded("unknown exception while setting an editor ID", [&] {
    const auto form_key = to_form_key(key);
    if (plugin == nullptr || !form_key || editor_id == nullptr || *editor_id == '\0') {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key and a non-empty editor ID are required");
    }
    if (!fo4::set_record_editor_id(plugin->value, *form_key, editor_id)) {
      return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_set_record_formlink(radicle_plugin* plugin,  radicle_form_key key,  const char* path, 
    size_t index,  const radicle_form_key* target) {
  clear_error();
  return guarded("unknown exception while setting FormLink field", [&] {
    const auto form_key = to_form_key(key);
    if (plugin == nullptr || !form_key || path == nullptr || !target_valid(target)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key, path and a valid target or NULL are required");
    }
    const auto field = fo4::schema::formlink_field_descriptor(path);
    if (!field) {
      const auto list = fo4::schema::packed_formlink_list_path(path);
      if (!list) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unknown FormLink field path");
      try {
        return map_list_status(fo4::schema::set_record_formlink_list_element(
            plugin->value, *form_key, *list, index, optional_target(target)));
      } catch (const fo4::schema::FormLinkListError& error) {
        return bad_argument(error);
      } catch (const fo4::FormIdError& error) {
        return bad_argument(error);
      }
    }
    try {
      switch (fo4::set_record_formlink_field(plugin->value, *form_key, *field, index, optional_target(target))) {
        case fo4::FormLinkFieldMutationStatus::record_missing:
          return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
        case fo4::FormLinkFieldMutationStatus::record_mismatch:
          return fail(RADICLE_STATUS_INVALID_ARGUMENT, "field path does not apply to this record type");
        case fo4::FormLinkFieldMutationStatus::subrecord_missing:
          return fail(RADICLE_STATUS_NOT_FOUND, "record has no such field occurrence, or the field is outside its supported payload layout");
        default:
          return RADICLE_STATUS_OK;
      }
    } catch (const fo4::schema::FormLinkFieldError& error) {
      return bad_argument(error);
    } catch (const fo4::FormIdError& error) {
      return bad_argument(error);
    }
  });
}

radicle_status radicle_plugin_record_field_count(const radicle_plugin* plugin,  radicle_form_key key, 
    const char* path,  size_t* out_count) {
  clear_error();
  return guarded("unknown exception while counting field occurrences", [&] {
    const auto form_key = to_form_key(key);
    if (plugin == nullptr || !form_key || path == nullptr || out_count == nullptr) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key, path and out_count are required");
    }
    *out_count = 0;
    try {
      const auto count = fo4::record_field_count(plugin->value, *form_key, path);
      if (!count) return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
      *out_count = *count;
      return RADICLE_STATUS_OK;
    } catch (const fo4::schema::ScalarError& error) {
      return bad_argument(error);
    } catch (const fo4::schema::FormLinkFieldError& error) {
      return bad_argument(error);
    } catch (const fo4::schema::FormLinkListError& error) {
      return bad_argument(error);
    }
  });
}

radicle_status radicle_plugin_record_scalar_text(const radicle_plugin* plugin,  radicle_form_key key, 
    const char* path,  size_t index,  char** out_text) {
  clear_error();
  return guarded("unknown exception while reading scalar field text", [&] {
    if (out_text != nullptr) *out_text = nullptr;
    const auto form_key = to_form_key(key);
    if (plugin == nullptr || !form_key || path == nullptr || out_text == nullptr) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "plugin, a valid record key, path and out_text are required");
    }
    const auto field = fo4::schema::scalar_field_descriptor(path);
    if (!field) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unknown scalar field path");
    const auto* record = fo4::find_record(plugin->value, *form_key);
    if (record == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
    if (record->header.signature != field->record) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "field path does not apply to this record type");
    }
    try {
      const auto resolved = fo4::schema::resolve_field_slots(
          *record, fo4::schema::scalar_field_shape(field->scalar), field->scalar.address);
      if (index >= resolved.slots.size() || !resolved.slots[index].valid) {
        return fail(RADICLE_STATUS_NOT_FOUND,
                    "record has no such field occurrence, or the field is outside its supported payload layout");
      }
      const auto slot = resolved.slots[index];
      const auto text = fo4::schema::decode_scalar(
          fo4::schema::scalar_slot_bytes(record->subrecords[slot.subrecord].data, slot, field->scalar),
          field->scalar);
      auto* copy = static_cast<char*>(std::malloc(text.size() + 1));
      if (copy == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate scalar text");
      std::memcpy(copy, text.data(), text.size());
      copy[text.size()] = '\0';
      *out_text = copy;
      return RADICLE_STATUS_OK;
    } catch (const fo4::schema::ScalarError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

void radicle_free_text(char* text) { std::free(text); }

radicle_status radicle_plugin_formlink_list_size(const radicle_plugin* plugin,  radicle_form_key key, 
    const char* path,  size_t* out_count) {
  clear_error();
  return guarded("unknown exception while sizing FormLink list", [&] {
    const auto form_key = to_form_key(key);
    if (plugin == nullptr || !form_key || path == nullptr || out_count == nullptr) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key, path and out_count are required");
    }
    *out_count = 0;
    const auto list = list_descriptor(path);
    if (!list) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unknown FormLink list path");
    try {
      const auto count = fo4::schema::record_formlink_list_size(plugin->value, *form_key, *list);
      if (!count) return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
      *out_count = *count;
      return RADICLE_STATUS_OK;
    } catch (const fo4::schema::FormLinkListError& error) {
      return bad_argument(error);
    }
  });
}

radicle_status radicle_plugin_formlink_list_insert(radicle_plugin* plugin, radicle_form_key key, const char* path,
                                                   size_t at, const radicle_form_key* target) {
  return guarded_list_target_edit(plugin, key, path, target, "unknown exception while inserting FormLink list element",
                                  [&](auto& p, const auto& fk, const auto& list) {
                                    if (target == nullptr) {
                                      return map_list_status(fo4::schema::insert_record_formlink_list_null_element(p, fk, list, at));
                                    }
                                    return map_list_status(fo4::schema::insert_record_formlink_list_element(
                                        p, fk, list, at, optional_target(target)));
                                  });
}

radicle_status radicle_plugin_formlink_list_remove(radicle_plugin* plugin, radicle_form_key key, const char* path,
                                                   size_t at) {
  return guarded_list_edit(plugin, key, path, "unknown exception while removing FormLink list element",
                           [&](auto& p, const auto& fk, const auto& list) {
                             return map_list_status(fo4::schema::remove_record_formlink_list_element(p, fk, list, at));
                           });
}

radicle_status radicle_plugin_formlink_list_set(radicle_plugin* plugin, radicle_form_key key, const char* path,
                                                size_t at, const radicle_form_key* target) {
  return guarded_list_target_edit(plugin, key, path, target, "unknown exception while setting FormLink list element",
                                  [&](auto& p, const auto& fk, const auto& list) {
                                    if (target == nullptr && !list.nullable) {
                                      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "this list does not allow NULL elements");
                                    }
                                    return map_list_status(fo4::schema::set_record_formlink_list_element(
                                        p, fk, list, at, optional_target(target)));
                                  });
}

radicle_status radicle_plugin_set_furniture_markers(radicle_plugin* plugin, radicle_form_key key,
                                                    const float* offsets_rotation, const uint8_t* enabled,
                                                    const uint8_t* entry_types, size_t count) {
  clear_error();
  return guarded("unknown exception while writing furniture markers", [&] {
    const auto form_key = to_form_key(key);
    const bool rows_missing = count != 0 && (offsets_rotation == nullptr || enabled == nullptr || entry_types == nullptr);
    if (plugin == nullptr || !form_key || rows_missing) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key and marker arrays are required");
    }
    if (count > 22) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a FURN record holds at most 22 markers");
    std::vector<fo4::forms::FurnitureMarkerEdit> markers(count);
    for (size_t i = 0; i < count; ++i) {
      const float* at = offsets_rotation + i * 4;
      markers[i] = {enabled[i] != 0, at[0], at[1], at[2], at[3], entry_types[i]};
    }
    fo4::assign_record_form_keys(plugin->value);
    switch (fo4::forms::set_furniture_markers(plugin->value, *form_key, markers)) {
      case fo4::forms::FurnitureMarkersWrite::written: return RADICLE_STATUS_OK;
      case fo4::forms::FurnitureMarkersWrite::record_missing:
        return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
      case fo4::forms::FurnitureMarkersWrite::unsupported_record:
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "furniture markers need a FURN record");
      case fo4::forms::FurnitureMarkersWrite::unexpected_layout:
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the marker or interaction subrecords are not in the expected layout");
      default:
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid subrecord insertion order cannot be established");
    }
  });
}

radicle_status radicle_plugin_formlink_list_clear(radicle_plugin* plugin, radicle_form_key key, const char* path) {
  return guarded_list_edit(plugin, key, path, "unknown exception while clearing FormLink list",
                           [](auto& p, const auto& fk, const auto& list) {
                             return map_list_status(fo4::schema::clear_record_formlink_list(p, fk, list));
                           });
}

radicle_status radicle_plugin_subrecord_group_member_set(radicle_plugin* plugin, radicle_form_key key,
                                                         const char* group_path, size_t index, const char* member,
                                                         int32_t present) {
  clear_error();
  return guarded("unknown exception while setting a subrecord group member", [&] {
    const std::string_view member_text{member == nullptr ? std::string_view{} : std::string_view{member}};
    if (member_text.size() != 4) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a four-byte member signature is required");
    return subrecord_group_edit(plugin, key, group_path, [&](auto& target, const auto& fk, const auto& group, const auto* within) {
      return fo4::set_record_subrecord_group_member(target, fk, group, index, fo4::Signature::from_string(member_text),
                                                    present != 0, within);
    });
  });
}

radicle_status radicle_plugin_subrecord_group_insert(radicle_plugin* plugin, radicle_form_key key,
                                                     const char* group_path, size_t index) {
  return guarded_group_edit(plugin, key, group_path, "unknown exception while inserting a subrecord group member",
                            [&](auto& target, const auto& fk, const auto& group, const auto* within) {
                              return fo4::insert_record_subrecord_group(target, fk, group, index, within);
                            });
}

radicle_status radicle_plugin_subrecord_group_remove(radicle_plugin* plugin, radicle_form_key key,
                                                     const char* group_path, size_t index) {
  return guarded_group_edit(plugin, key, group_path, "unknown exception while removing a subrecord group member",
                            [&](auto& target, const auto& fk, const auto& group, const auto* within) {
                              return fo4::remove_record_subrecord_group(target, fk, group, index, within);
                            });
}

radicle_status radicle_plugin_subrecord_group_run_insert(radicle_plugin* plugin, radicle_form_key key,
                                                         const char* group_path, size_t run, size_t run_index) {
  return guarded_group_edit(plugin, key, group_path, "unknown exception while inserting a subrecord group run",
                            [&](auto& target, const auto& fk, const auto& group, const auto*) {
                              return fo4::insert_record_subrecord_group_run(target, fk, group, run, run_index);
                            }, false);
}

radicle_status radicle_plugin_subrecord_group_run_remove(radicle_plugin* plugin, radicle_form_key key,
                                                         const char* group_path, size_t run, size_t run_index) {
  return guarded_group_edit(plugin, key, group_path, "unknown exception while removing a subrecord group run",
                            [&](auto& target, const auto& fk, const auto& group, const auto*) {
                              return fo4::remove_record_subrecord_group_run(target, fk, group, run, run_index);
                            }, false);
}

}

// --- c_api_cell_view.cpp ---
namespace radicle_c_cell_detail {

using namespace radicle_c_forms_detail;

struct BaseStorage {
  TextStore text;
  std::vector<radicle_scol_part> parts;
  std::vector<std::vector<radicle_static_placement>> placements;
  radicle_base_object_info info{};
};

struct CellViewStorage {
  TextStore text;
  radicle_cell_summary summary{};
  std::deque<BaseStorage> bases;
  std::vector<radicle_cell_reference> references;
};

}  // namespace radicle_c_cell_detail

struct radicle_cell_view {
  radicle_c_cell_detail::CellViewStorage value;
};

namespace {

using namespace radicle_c_forms_detail;
using namespace radicle_c_cell_detail;

std::optional<std::string> resolve_text(std::string_view id) {
  if (id.find(':') != std::string_view::npos) return std::string(id);
  return fo4::text::utf8_to_windows1252(id);
}

template <typename Resolve>
radicle_status resolve_env_id(const radicle_env* env, const char* id, radicle_form_key* out_key,
                              const char* what, const char* missing_msg, Resolve&& resolve) {
  clear_error();
  if (out_key != nullptr) *out_key = {nullptr, 0};
  if (!all_present(env, id, out_key)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, id and out_key are required");
  return guarded(what, [&] {
    const auto stored = resolve_text(id);
    if (!stored) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "identifier is not valid UTF-8 text representable in Windows-1252");
    const auto key = resolve(env->value, *stored);
    if (!key) return fail(RADICLE_STATUS_NOT_FOUND, missing_msg);
    *out_key = to_c_key(*env, key);
    return RADICLE_STATUS_OK;
  });
}

radicle_static_placement to_c_placement(const fo4::StaticPlacementView& in) {
  return {{in.x, in.y, in.z}, {in.rx, in.ry, in.rz}, in.scale};
}

void fill_base(const radicle_env& env, const fo4::env::BaseObjectInfo& in, BaseStorage& store) {
  auto& out = store.info;
  out.key = to_c_key(env, in.key);
  const auto signature = in.signature.view();
  for (std::size_t i = 0; i < 4; ++i) out.signature[i] = signature[i];
  out.editor_id = store.text.keep(std::string_view{in.editor_id});
  out.type_name = store.text.keep(std::string_view{in.type_name});
  out.model_path = store.text.keep(std::string_view{in.model_path});
  out.editor_marker = in.editor_marker ? 1 : 0;
  if (in.decal) {
    out.has_decal = 1;
    out.decal_diffuse = store.text.keep(std::string_view{in.decal->diffuse});
    set_optional(in.decal->width, out.has_decal_width, out.decal_width);
    set_optional(in.decal->height, out.has_decal_height, out.decal_height);
  }
  for (const auto& part : in.scol_parts) {
    std::vector<radicle_static_placement> placements;
    placements.reserve(part.placements.size());
    for (const auto& placement : part.placements) placements.push_back(to_c_placement(placement));
    store.placements.push_back(std::move(placements));
    const auto& stored = store.placements.back();
    store.parts.push_back({store.text.keep(std::string_view{part.model_path}), stored.data(),
                           stored.size()});
  }
  out.scol_parts = store.parts.data();
  out.scol_part_count = store.parts.size();
}

void fill_summary(const radicle_env& env, const fo4::env::CellSummary& in, CellViewStorage& view) {
  auto& out = view.summary;
  out.key = to_c_key(env, in.key);
  out.editor_id = view.text.keep(std::string_view{in.editor_id});
  out.name_kind = static_cast<radicle_name_kind>(in.name.kind);
  out.name_text = in.name.kind == fo4::env::NameKind::inline_text
                      ? view.text.keep(in.name.text)
                      : nullptr;
  out.name_string_id = in.name.string_id;
  out.interior = in.interior ? 1 : 0;
  if (in.grid) {
    out.has_grid = 1;
    out.grid_x = in.grid->x;
    out.grid_y = in.grid->y;
  }
  out.has_worldspace = in.worldspace ? 1 : 0;
  out.worldspace = to_c_key(env, in.worldspace);
  out.winning_plugin = in.winning_plugin;
  out.localized = in.localized ? 1 : 0;
}

radicle_cell_reference to_c_reference(const radicle_env& env,
                                      const fo4::env::CellReferenceListing& in,
                                      CellViewStorage& view) {
  radicle_cell_reference out{};
  out.key = to_c_key(env, in.key);
  out.record_type = view.text.keep(std::string_view{in.record_type});
  out.editor_id = view.text.keep(std::string_view{in.editor_id});
  out.has_base = in.base ? 1 : 0;
  out.base = to_c_key(env, in.base);
  if (in.base_info) {
    view.bases.emplace_back();
    auto& base = view.bases.back();
    fill_base(env, *in.base_info, base);
    out.base_info = &base.info;
  }
  out.position[0] = in.transform.x;
  out.position[1] = in.transform.y;
  out.position[2] = in.transform.z;
  out.rotation[0] = in.transform.rx;
  out.rotation[1] = in.transform.ry;
  out.rotation[2] = in.transform.rz;
  out.scale = in.scale;
  out.persistent = in.persistent ? 1 : 0;
  out.initially_disabled = in.initially_disabled ? 1 : 0;
  out.winning_plugin = in.winning_plugin;
  return out;
}

}  // namespace

extern "C" {

radicle_status radicle_env_resolve_cell(const radicle_env* env, const char* id, radicle_form_key* out_key) {
  return resolve_env_id(env, id, out_key, "unknown exception while resolving a cell", "no CELL matches the identifier",
                        fo4::env::resolve_cell_id);
}

radicle_status radicle_env_resolve_worldspace(const radicle_env* env, const char* id, radicle_form_key* out_key) {
  return resolve_env_id(env, id, out_key, "unknown exception while resolving a worldspace",
                        "no WRLD matches the identifier", fo4::env::resolve_worldspace_id);
}

radicle_status radicle_env_find_cell_at_grid(const radicle_env* env,  radicle_form_key world,  int32_t x,  int32_t y, 
    radicle_form_key* out_key) {
  clear_error();
  if (out_key != nullptr) *out_key = {nullptr, 0};
  if (!radicle_c_detail::all_present(env, out_key)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_key are required");
  return guarded("unknown exception while finding a cell at a grid", [&] {
    const auto worldspace = to_form_key(world);
    if (!worldspace) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid worldspace key is required");
    if (!fo4::forms::exterior_cell_coordinate_valid(x) || !fo4::forms::exterior_cell_coordinate_valid(y)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "exterior CELL coordinates must be within -110..110");
    }
    const auto cell = fo4::env::find_cell_at_grid(env->value, *worldspace, x, y);
    if (!cell) return fail(RADICLE_STATUS_NOT_FOUND, "no exterior CELL at that grid");
    *out_key = to_c_key(*env, cell);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_env_cell_view(const radicle_env* env, radicle_form_key cell, radicle_cell_view** out_view) {
  clear_error();
  if (out_view != nullptr) *out_view = nullptr;
  if (!radicle_c_detail::all_present(env, out_view)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_view are required");
  return guarded("unknown exception while listing cell references", [&] {
    const auto key = to_form_key(cell);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid CELL key is required");
    fo4::env::CellReferences data;
    try {
      data = fo4::env::list_cell_references(env->value, *key);
    } catch (const fo4::env::CellViewError&) {
      return fail(RADICLE_STATUS_NOT_FOUND, "no CELL with that key");
    }
    auto view = std::make_unique<radicle_cell_view>();
    fill_summary(*env, data.cell, view->value);
    for (const auto& listing : data.references) {
      view->value.references.push_back(to_c_reference(*env, listing, view->value));
    }
    *out_view = view.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_cell_view_summary(const radicle_cell_view* view, radicle_cell_summary* out_summary) {
  clear_error();
  if (!radicle_c_detail::all_present(view, out_summary)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "view and out_summary are required");
  *out_summary = view->value.summary;
  return RADICLE_STATUS_OK;
}

size_t radicle_cell_view_reference_count(const radicle_cell_view* view) {
  return view == nullptr ? 0 : view->value.references.size();
}

radicle_status radicle_cell_view_reference(const radicle_cell_view* view,  size_t index, 
    radicle_cell_reference* out_reference) {
  clear_error();
  if (!radicle_c_detail::all_present(view, out_reference))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "view and out_reference are required");
  if (index >= view->value.references.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "reference index is out of range");
  *out_reference = view->value.references[index];
  return RADICLE_STATUS_OK;
}

radicle_status radicle_cell_view_scol_part(const radicle_cell_view* view,  size_t reference_index,  size_t part_index, 
    radicle_scol_part* out_part) {
  clear_error();
  if (!radicle_c_detail::all_present(view, out_part)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "view and out_part are required");
  if (reference_index >= view->value.references.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "reference index is out of range");
  const auto* base = view->value.references[reference_index].base_info;
  if (base == nullptr || part_index >= base->scol_part_count) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "SCOL part index is out of range");
  }
  *out_part = base->scol_parts[part_index];
  return RADICLE_STATUS_OK;
}

void radicle_cell_view_free(radicle_cell_view* view) {
  clear_error();
  delete view;
}

radicle_status radicle_env_base_object_info(const radicle_env* env,  radicle_form_key base, 
    radicle_base_object_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (!radicle_c_detail::all_present(env, out_info)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_info are required");
  return guarded("unknown exception while describing a base object", [&] {
    const auto key = to_form_key(base);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid base object key is required");
    const auto info = fo4::env::describe_base_object(env->value, *key);
    if (!info) return fail(RADICLE_STATUS_NOT_FOUND, "no base object with that key");
    auto storage = std::make_unique<BaseStorage>();
    fill_base(*env, *info, *storage);
    storage->info.internal = storage.get();
    *out_info = &storage.release()->info;
    return RADICLE_STATUS_OK;
  });
}

void radicle_base_object_info_free(radicle_base_object_info* info) {
  clear_error();
  if (info == nullptr) return;
  delete static_cast<BaseStorage*>(info->internal);
}

}  // extern "C"
