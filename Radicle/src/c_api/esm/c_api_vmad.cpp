#include "../core/c_api_env_internal.hpp"
#include "fo4/c_api_vmad.h"
#include "fo4/plugin/vmad_writer.hpp"
#include "fo4/text/encoding.hpp"

#include "fo4/core/error.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/schema/vmad.hpp"

#include <charconv>
#include <cmath>
#include <limits>
#include <string_view>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

template <class Value>
radicle_status edit(radicle_plugin* plugin, radicle_form_key key, size_t script,
                     size_t property, size_t element, Value value) {
  clear_error();
  const auto record_key = to_form_key(key);
  if (plugin == nullptr || !record_key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and a valid record key are required");
  }
  return guarded("unknown exception while editing VMAD", [&] {
    try {
      const auto status = fo4::set_vmad_property(plugin->value, *record_key, script,
                                                 property, value(), element);
      if (status == fo4::ScalarMutationStatus::record_missing ||
          status == fo4::ScalarMutationStatus::subrecord_missing) {
        return fail(RADICLE_STATUS_NOT_FOUND, "VMAD record, property or array element is absent");
      }
      return RADICLE_STATUS_OK;
    } catch (const fo4::schema::ScalarError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

radicle_status fragment_status(fo4::VmadStructureMutationStatus status) {
  switch (status) {
    case fo4::VmadStructureMutationStatus::updated:
    case fo4::VmadStructureMutationStatus::unchanged:
      return RADICLE_STATUS_OK;
    case fo4::VmadStructureMutationStatus::record_missing:
    case fo4::VmadStructureMutationStatus::subrecord_missing:
    case fo4::VmadStructureMutationStatus::binding_missing:
      return fail(RADICLE_STATUS_NOT_FOUND,
                  "VMAD record, VMAD, quest fragment section or quest fragment binding is absent");
    case fo4::VmadStructureMutationStatus::already_present:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the quest VMAD already binds that stage and stage index");
    case fo4::VmadStructureMutationStatus::not_authorable:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "only QUST records carry quest fragment bindings");
    default:
      return fail(RADICLE_STATUS_INTERNAL_ERROR, "unexpected quest fragment status");
  }
}

template <class Mutate>
radicle_status fragment_edit(radicle_plugin* plugin, radicle_form_key key, Mutate mutate) {
  clear_error();
  const auto record_key = to_form_key(key);
  if (plugin == nullptr || !record_key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and a valid record key are required");
  }
  return guarded("unknown exception while editing quest VMAD fragment", [&] {
    try {
      return fragment_status(mutate(*record_key));
    } catch (const fo4::schema::ScalarError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

radicle_status structure_status(fo4::VmadStructureMutationStatus status, const char* target) {
  const auto message = [&](const char* tail) { return std::string(target) + tail; };
  switch (status) {
    case fo4::VmadStructureMutationStatus::updated:
    case fo4::VmadStructureMutationStatus::unchanged:
      return RADICLE_STATUS_OK;
    case fo4::VmadStructureMutationStatus::already_present: {
      const auto text = message(" is already present and a second copy is refused");
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, text.c_str());
    }
    case fo4::VmadStructureMutationStatus::record_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
    case fo4::VmadStructureMutationStatus::subrecord_missing:
      return fail(RADICLE_STATUS_NOT_FOUND,
                  "record has no VMAD subrecord; add one before editing its structure");
    case fo4::VmadStructureMutationStatus::binding_missing: {
      const auto text = message(" binding is absent from the VMAD");
      return fail(RADICLE_STATUS_NOT_FOUND, text.c_str());
    }
    case fo4::VmadStructureMutationStatus::index_out_of_range: {
      const auto text = message(" index is out of range");
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, text.c_str());
    }
    case fo4::VmadStructureMutationStatus::not_authorable: {
      const auto text = message(" structure edits are not authorable on this record type");
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, text.c_str());
    }
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown VMAD structure status");
}

template <class Mutate>
radicle_status structure_edit(radicle_plugin* plugin, radicle_form_key key, const char* target,
                              Mutate mutate) {
  clear_error();
  const auto record_key = to_form_key(key);
  if (plugin == nullptr || !record_key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and a valid record key are required");
  }
  return guarded("unknown exception while editing the VMAD structure", [&] {
    try {
      return structure_status(mutate(*record_key), target);
    } catch (const fo4::schema::ScalarError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

std::string require_name(const char* value, const char* what) {
  if (value == nullptr || value[0] == '\0') {
    throw fo4::schema::ScalarError(std::string(what) + " is required");
  }
  if (!fo4::text::is_valid_utf8(value)) {
    throw fo4::schema::ScalarError(std::string(what) + " must be valid UTF-8");
  }
  const auto encoded = fo4::text::utf8_to_windows1252(value);
  if (!encoded) {
    throw fo4::schema::ScalarError(std::string(what) + " cannot be encoded as Windows-1252");
  }
  return *encoded;
}

std::int16_t alias_from_int(int value) {
  if (value < std::numeric_limits<std::int16_t>::min() || value > std::numeric_limits<std::int16_t>::max()) {
    throw fo4::schema::ScalarError("VMAD alias does not fit in 16 bits");
  }
  return static_cast<std::int16_t>(value);
}

fo4::VmadProperty default_property(const char* name, std::uint8_t type, std::uint8_t flags) {
  fo4::VmadProperty property;
  property.name = require_name(name, "VMAD property name");
  property.type = type;
  property.flags = flags;
  switch (type) {
    case 1:
      property.object = fo4::RawFormId{0u};
      property.alias = alias_from_int(-1);
      return property;
    case 2:
      property.text = std::string{};
      return property;
    case 3:
      property.integer = std::int32_t{0};
      return property;
    case 4:
      property.real = 0.0f;
      return property;
    case 5:
      property.boolean = false;
      return property;
    case 7:
      property.struct_elements = std::vector<fo4::VmadStruct>{fo4::VmadStruct{}};
      return property;
    case 11:
      property.element_count = 1u;
      property.object_elements =
          std::vector<fo4::VmadObjectElement>{{fo4::RawFormId{0u}, alias_from_int(-1)}};
      return property;
    case 12:
      property.element_count = 1u;
      property.text_elements = std::vector<std::string>{std::string{}};
      return property;
    case 13:
      property.element_count = 1u;
      property.integer_elements = std::vector<std::int32_t>{std::int32_t{0}};
      return property;
    case 14:
      property.element_count = 1u;
      property.real_elements = std::vector<float>{0.0f};
      return property;
    case 15:
      property.element_count = 1u;
      property.boolean_elements = std::vector<bool>{false};
      return property;
    case 17:
      property.element_count = 1u;
      property.struct_elements = std::vector<fo4::VmadStruct>{fo4::VmadStruct{}};
      return property;
    default:
      throw fo4::schema::ScalarError(
          "VMAD property type is not authorable; 0 and 16 have no fixed value layout");
  }
}

}

extern "C" {

radicle_status radicle_plugin_set_vmad_object(radicle_plugin* plugin, radicle_form_key key,
                                              size_t script, size_t property, size_t element,
                                              radicle_form_key target, int16_t alias) {
  return edit(plugin, key, script, property, element, [&]() -> fo4::VmadValue {
    if (target.plugin == nullptr && target.local_id == 0) return fo4::VmadObjectValue{fo4::FormKey{}, alias};
    const auto form_key = to_form_key(target);
    if (!form_key) throw fo4::schema::ScalarError("invalid VMAD object target");
    return fo4::VmadObjectValue{*form_key, alias};
  });
}

radicle_status radicle_plugin_set_vmad_string(radicle_plugin* plugin, radicle_form_key key,
                                              size_t script, size_t property, size_t element,
                                              const char* value) {
  return edit(plugin, key, script, property, element, [&]() -> fo4::VmadValue {
    if (value == nullptr) throw fo4::schema::ScalarError("VMAD text is required");
    if (!fo4::text::is_valid_utf8(value)) throw fo4::schema::ScalarError("VMAD text must be valid UTF-8");
    return std::string(value);
  });
}

radicle_status radicle_plugin_set_vmad_int(radicle_plugin* plugin, radicle_form_key key,
                                           size_t script, size_t property, size_t element, int32_t value) {
  return edit(plugin, key, script, property, element, [&]() -> fo4::VmadValue { return value; });
}

radicle_status radicle_plugin_set_vmad_float(radicle_plugin* plugin, radicle_form_key key,
                                             size_t script, size_t property, size_t element, float value) {
  return edit(plugin, key, script, property, element, [&]() -> fo4::VmadValue { return value; });
}

radicle_status radicle_plugin_set_vmad_bool(radicle_plugin* plugin, radicle_form_key key,
                                            size_t script, size_t property, size_t element, int32_t value) {
  return edit(plugin, key, script, property, element, [&]() -> fo4::VmadValue {
    if (value != 0 && value != 1) throw fo4::schema::ScalarError("VMAD boolean must be 0 or 1");
    return value != 0;
  });
}

namespace {

struct VmadSlot {
  radicle_plugin* plugin;
  radicle_form_key key;
  size_t script;
  size_t property;
  size_t element;
};

radicle_status vmad_property_base_type(radicle_plugin* plugin, const fo4::FormKey& record_key, size_t script,
                                       size_t property, int& out_base) {
  auto* record = fo4::detail::find_mutable_record(plugin->value, record_key);
  if (record == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
  const fo4::Subrecord* vmad = nullptr;
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature == fo4::sig_vmad) vmad = &subrecord;
  }
  if (vmad == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "record has no VMAD subrecord");
  fo4::VmadScripts decoded;
  try {
    decoded = fo4::read_vmad_scripts(vmad->data);
  } catch (const fo4::parse_error& error) {
    return fail(RADICLE_STATUS_PARSE_ERROR, error.what());
  }
  if (script >= decoded.scripts.size() || property >= decoded.scripts[script].properties.size()) {
    return fail(RADICLE_STATUS_NOT_FOUND, "VMAD script or property index is out of range");
  }
  const auto declared = decoded.scripts[script].properties[property].type;
  out_base = declared >= 11 && declared <= 15 ? declared - 10 : declared;
  return RADICLE_STATUS_OK;
}

radicle_status set_vmad_object_text(const VmadSlot& slot, std::string_view text, int32_t alias) {
  if (alias < -1 || alias > std::numeric_limits<int16_t>::max()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "VMAD alias must be -1 or a non-negative 16-bit id");
  }
  radicle_form_key target{};
  std::string owner;
  if (!text.empty()) {
    fo4::FormKey parsed;
    try {
      parsed = fo4::FormKey::parse(text);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
    owner = parsed.owner().filename();
    target.plugin = owner.c_str();
    target.local_id = parsed.local().value();
  }
  return radicle_plugin_set_vmad_object(slot.plugin, slot.key, slot.script, slot.property, slot.element, target,
                                        static_cast<int16_t>(alias));
}

radicle_status set_vmad_int_text(const VmadSlot& slot, std::string_view text) {
  int32_t parsed = 0;
  const auto result = std::from_chars(text.data(), text.data() + text.size(), parsed);
  if (text.empty() || result.ec != std::errc() || result.ptr != text.data() + text.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "VMAD int value must be a 32-bit decimal integer");
  }
  return radicle_plugin_set_vmad_int(slot.plugin, slot.key, slot.script, slot.property, slot.element, parsed);
}

radicle_status set_vmad_float_text(const VmadSlot& slot, std::string_view text) {
  float parsed = 0.0f;
  const auto result = std::from_chars(text.data(), text.data() + text.size(), parsed);
  if (text.empty() || result.ec != std::errc() || result.ptr != text.data() + text.size() || !std::isfinite(parsed)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "VMAD float value must be a finite decimal number");
  }
  return radicle_plugin_set_vmad_float(slot.plugin, slot.key, slot.script, slot.property, slot.element, parsed);
}

radicle_status set_vmad_bool_text(const VmadSlot& slot, std::string_view text) {
  const bool on = text == "true" || text == "1";
  if (!on && text != "false" && text != "0") {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "VMAD bool value must be true, false, 1 or 0");
  }
  return radicle_plugin_set_vmad_bool(slot.plugin, slot.key, slot.script, slot.property, slot.element, on ? 1 : 0);
}

radicle_status set_vmad_text(const VmadSlot& slot, int base, const char* value, int32_t alias) {
  switch (base) {
    case 1:
      return set_vmad_object_text(slot, value, alias);
    case 2:
      return radicle_plugin_set_vmad_string(slot.plugin, slot.key, slot.script, slot.property, slot.element, value);
    case 3:
      return set_vmad_int_text(slot, value);
    case 4:
      return set_vmad_float_text(slot, value);
    case 5:
      return set_vmad_bool_text(slot, value);
    default:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the property type is not an object, string, int, float or bool");
  }
}

}

radicle_status radicle_plugin_set_vmad_value(radicle_plugin* plugin, radicle_form_key key,
                                             size_t script, size_t property, size_t element,
                                             const char* value, int32_t alias) {
  clear_error();
  const auto record_key = to_form_key(key);
  if (plugin == nullptr || !record_key || value == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key and value are required");
  }
  return guarded("unknown exception while editing VMAD", [&]() -> radicle_status {
    int base = 0;
    const auto status = vmad_property_base_type(plugin, *record_key, script, property, base);
    if (status != RADICLE_STATUS_OK) return status;
    if (alias != -1 && base != 1) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "an alias applies only to an object property");
    }
    return set_vmad_text({plugin, key, script, property, element}, base, value, alias);
  });
}

radicle_status radicle_plugin_set_quest_vmad_fragment(radicle_plugin* plugin, radicle_form_key key,
                                                      uint16_t stage, int32_t stage_index,
                                                      const char* script, const char* function) {
  return fragment_edit(plugin, key, [&](const fo4::FormKey& record) {
    if (script == nullptr || function == nullptr) {
      throw fo4::schema::ScalarError("VMAD fragment script and function names are required");
    }
    if (!fo4::text::is_valid_utf8(script) || !fo4::text::is_valid_utf8(function)) {
      throw fo4::schema::ScalarError("VMAD fragment names must be valid UTF-8");
    }
    return fo4::set_quest_vmad_fragment(plugin->value, record, stage, stage_index, script, function);
  });
}

radicle_status radicle_plugin_add_quest_vmad_fragment(radicle_plugin* plugin, radicle_form_key key,
                                                      uint16_t stage, int32_t stage_index,
                                                      const char* script, const char* function) {
  return fragment_edit(plugin, key, [&](const fo4::FormKey& record) {
    require_name(script, "VMAD fragment script name");
    require_name(function, "VMAD fragment function name");
    return fo4::add_quest_vmad_fragment(plugin->value, record, stage, stage_index, script, function);
  });
}

radicle_status radicle_plugin_remove_quest_vmad_fragment(radicle_plugin* plugin, radicle_form_key key,
                                                         uint16_t stage, int32_t stage_index) {
  return fragment_edit(plugin, key, [&](const fo4::FormKey& record) {
    return fo4::remove_quest_vmad_fragment(plugin->value, record, stage, stage_index);
  });
}

radicle_status radicle_plugin_add_vmad(radicle_plugin* plugin, radicle_form_key key) {
  return structure_edit(plugin, key, "VMAD", [&](const fo4::FormKey& record) {
    return fo4::add_vmad(plugin->value, record);
  });
}

radicle_status radicle_plugin_add_vmad_script(radicle_plugin* plugin, radicle_form_key key,
                                              size_t index, const char* script_name,
                                              uint8_t flags, size_t* out_script_index) {
  if (out_script_index != nullptr) *out_script_index = 0;
  return structure_edit(plugin, key, "VMAD script", [&](const fo4::FormKey& record) {
    const auto stored_name = require_name(script_name, "VMAD script name");
    const auto status = fo4::add_vmad_script(plugin->value, record, index, stored_name, flags);
    if (status == fo4::VmadStructureMutationStatus::updated && out_script_index != nullptr) {
      *out_script_index = index;
    }
    return status;
  });
}

radicle_status radicle_plugin_remove_vmad_script(radicle_plugin* plugin, radicle_form_key key,
                                                 size_t script_index) {
  return structure_edit(plugin, key, "VMAD script", [&](const fo4::FormKey& record) {
    return fo4::remove_vmad_script(plugin->value, record, script_index);
  });
}

radicle_status radicle_plugin_add_vmad_property(radicle_plugin* plugin, radicle_form_key key,
                                                size_t script_index, size_t index,
                                                const char* name, uint8_t type, uint8_t flags,
                                                size_t* out_property_index) {
  if (out_property_index != nullptr) *out_property_index = 0;
  return structure_edit(plugin, key, "VMAD property", [&](const fo4::FormKey& record) {
    const auto property = default_property(name, type, flags);
    const auto status = fo4::add_vmad_property(plugin->value, record, script_index, index, property);
    if (status == fo4::VmadStructureMutationStatus::updated && out_property_index != nullptr) {
      *out_property_index = index;
    }
    return status;
  });
}

radicle_status radicle_plugin_remove_vmad_property(radicle_plugin* plugin, radicle_form_key key,
                                                   size_t script_index, size_t property_index) {
  return structure_edit(plugin, key, "VMAD property", [&](const fo4::FormKey& record) {
    return fo4::remove_vmad_property(plugin->value, record, script_index, property_index);
  });
}

radicle_status radicle_plugin_bootstrap_vmad_fragment(radicle_plugin* plugin, radicle_form_key key,
                                                      const char* script) {
  return structure_edit(plugin, key, "VMAD fragment section", [&](const fo4::FormKey& record) {
    const auto stored_script = require_name(script, "VMAD fragment script name");
    return fo4::bootstrap_vmad_fragment_section(plugin->value, record, stored_script);
  });
}

radicle_status radicle_plugin_set_scene_vmad_phase_fragment(radicle_plugin* plugin, radicle_form_key key,
                                                            uint32_t phase_index, uint8_t phase_flag,
                                                            const char* script, const char* function) {
  return structure_edit(plugin, key, "VMAD scene phase fragment", [&](const fo4::FormKey& record) {
    const auto stored_script = require_name(script, "VMAD fragment script name");
    const auto stored_function = require_name(function, "VMAD fragment function name");
    const auto updated = fo4::set_scene_vmad_phase_fragment(plugin->value, record, phase_index, phase_flag,
                                                           stored_script, stored_function);
    // Constraint: a set must create an unbound phase pair, because a fresh scene has no phase binding to rename.
    if (updated != fo4::VmadStructureMutationStatus::binding_missing) return updated;
    return fo4::add_scene_vmad_phase_fragment(plugin->value, record, phase_index, phase_flag,
                                              stored_script, stored_function);
  });
}

radicle_status radicle_plugin_remove_scene_vmad_phase_fragment(radicle_plugin* plugin, radicle_form_key key,
                                                               uint32_t phase_index, uint8_t phase_flag) {
  return structure_edit(plugin, key, "VMAD scene phase fragment", [&](const fo4::FormKey& record) {
    return fo4::remove_scene_vmad_phase_fragment(plugin->value, record, phase_index, phase_flag);
  });
}

radicle_status radicle_plugin_add_scene_vmad_phase_fragment(radicle_plugin* plugin, radicle_form_key key,
                                                            uint32_t phase_index, uint8_t phase_flag,
                                                            const char* script, const char* function) {
  return structure_edit(plugin, key, "VMAD scene phase fragment", [&](const fo4::FormKey& record) {
    const auto stored_script = require_name(script, "VMAD fragment script name");
    const auto stored_function = require_name(function, "VMAD fragment function name");
    return fo4::add_scene_vmad_phase_fragment(plugin->value, record, phase_index, phase_flag,
                                              stored_script, stored_function);
  });
}

radicle_status radicle_plugin_set_vmad_fragment(radicle_plugin* plugin, radicle_form_key key,
                                                uint32_t fragment_key, const char* script,
                                                const char* function) {
  return structure_edit(plugin, key, "VMAD fragment", [&](const fo4::FormKey& record) {
    const auto stored_script = require_name(script, "VMAD fragment script name");
    const auto stored_function = require_name(function, "VMAD fragment function name");
    const auto updated = fo4::set_vmad_fragment(plugin->value, record, fragment_key, stored_script, stored_function);
    if (updated != fo4::VmadStructureMutationStatus::binding_missing) return updated;
    return fo4::add_vmad_fragment(plugin->value, record, fragment_key, stored_script, stored_function);
  });
}

radicle_status radicle_plugin_add_vmad_fragment(radicle_plugin* plugin, radicle_form_key key,
                                                uint32_t fragment_key, const char* script,
                                                const char* function) {
  return structure_edit(plugin, key, "VMAD fragment", [&](const fo4::FormKey& record) {
    const auto stored_script = require_name(script, "VMAD fragment script name");
    const auto stored_function = require_name(function, "VMAD fragment function name");
    return fo4::add_vmad_fragment(plugin->value, record, fragment_key, stored_script, stored_function);
  });
}

radicle_status radicle_plugin_remove_vmad_fragment(radicle_plugin* plugin, radicle_form_key key,
                                                   uint32_t fragment_key) {
  return structure_edit(plugin, key, "VMAD fragment", [&](const fo4::FormKey& record) {
    return fo4::remove_vmad_fragment(plugin->value, record, fragment_key);
  });
}

}
