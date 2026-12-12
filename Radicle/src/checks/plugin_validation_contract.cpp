#include "fo4/checks/plugin_validation.hpp"

#include "plugin_validation_internal.hpp"

#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/vmad.hpp"

#include <cstdint>
#include <exception>
#include <optional>
#include <string>
#include <string_view>

namespace fo4::checks {
namespace {

using detail::editor_id_of;
using detail::find_subrecord;
using detail::same_name;

const fo4::Record* find_by_form_key(const fo4::Plugin& plugin, const std::string& text) {
  fo4::FormKey key;
  try {
    key = fo4::FormKey::parse(text);
  } catch (const std::exception&) {
    return nullptr;
  }
  for (const auto* record : fo4::collect_records(plugin)) {
    if (record->header.signature == fo4::sig_tes4) continue;
    if (record->form_key == key) return record;
  }
  return nullptr;
}

const fo4::Record* find_by_editor_id(const fo4::Plugin& plugin, std::string_view editor_id) {
  if (editor_id.empty()) return nullptr;
  for (const auto* record : fo4::collect_records(plugin)) {
    if (record->header.signature == fo4::sig_tes4) continue;
    if (same_name(editor_id_of(*record), editor_id)) return record;
  }
  return nullptr;
}

const fo4::Record* contract_record(const fo4::Plugin& plugin,
                                   const std::string& form_key,
                                   const std::string& editor_id,
                                   std::string_view type,
                                   std::string_view field,
                                   const std::string& invalid_identifier_key,
                                   ValidationSeverity minimum,
                                   ValidationReport& report) {
  if (!invalid_identifier_key.empty()) {
    report.add("CONTRACT_RECORD_MISSING", ValidationSeverity::error, form_key, editor_id,
               std::string(type), std::string(field),
               "Contract identifier " + invalid_identifier_key + " must be a non-empty string",
               minimum);
    return nullptr;
  }
  const auto& label = form_key.empty() ? editor_id : form_key;
  const auto* record = form_key.empty() ? find_by_editor_id(plugin, editor_id)
                                        : find_by_form_key(plugin, form_key);
  if (record == nullptr) {
    report.add("CONTRACT_RECORD_MISSING", ValidationSeverity::error, form_key, editor_id,
               std::string(type), std::string(field),
               "Contract expects " + label + " but the plugin does not define it",
               minimum);
    return nullptr;
  }
  const auto actual_editor_id = editor_id_of(*record);
  if (!editor_id.empty() && !same_name(actual_editor_id, editor_id)) {
    report.add("CONTRACT_EDITOR_ID_MISMATCH", ValidationSeverity::error,
               record->form_key.to_string(), actual_editor_id,
               record->header.signature.to_string(), "EDID",
               "Contract expects " + label + " to have editor ID " + editor_id +
                   " but it is " + actual_editor_id,
               minimum);
    return nullptr;
  }
  return record;
}

std::string glob_type_name(std::uint8_t code) {
  switch (code) {
    case 's': return "short";
    case 'l': return "long";
    case 'f': return "float";
    case 'b': return "boolean";
    default: return "unknown";
  }
}

void check_records(const fo4::Plugin& plugin,
                   const std::vector<ContractRecordAssertion>& entries,
                   ValidationSeverity minimum,
                   ValidationReport& report) {
  for (const auto& entry : entries) {
    const auto& label = entry.form_key.empty() ? entry.editor_id : entry.form_key;
    const auto* record = contract_record(plugin, entry.form_key, entry.editor_id, entry.type,
                                         "FORMID", entry.invalid_identifier_key, minimum, report);
    if (record == nullptr) continue;

    const auto actual_type = record->header.signature.to_string();
    if (!entry.type.empty() && !same_name(actual_type, entry.type)) {
      report.add("CONTRACT_RECORD_TYPE_MISMATCH", ValidationSeverity::error,
                 record->form_key.to_string(), editor_id_of(*record), actual_type, "SIGNATURE",
                 "Contract expects " + label + " to be " + entry.type + " but it is " +
                     actual_type,
                 minimum);
    }
  }
}

void check_globals(const fo4::Plugin& plugin,
                   const std::vector<ContractGlobalAssertion>& entries,
                   ValidationSeverity minimum,
                   ValidationReport& report) {
  for (const auto& entry : entries) {
    const auto& label = entry.form_key.empty() ? entry.editor_id : entry.form_key;
    const auto* record = contract_record(plugin, entry.form_key, entry.editor_id, "GLOB",
                                         "FORMID", entry.invalid_identifier_key, minimum, report);
    if (record == nullptr) continue;
    if (record->header.signature != fo4::Signature::from_string("GLOB")) {
      report.add("CONTRACT_RECORD_TYPE_MISMATCH", ValidationSeverity::error,
                 record->form_key.to_string(), editor_id_of(*record),
                 record->header.signature.to_string(), "SIGNATURE",
                 "Contract expects " + label + " to be GLOB but it is " +
                     record->header.signature.to_string(),
                 minimum);
      continue;
    }
    const auto* fnam = find_subrecord(*record, fo4::Signature::from_string("FNAM"));
    if (fnam == nullptr || fnam->data.empty()) {
      report.add("CONTRACT_GLOB_TYPE_MISMATCH", ValidationSeverity::error,
                 record->form_key.to_string(), editor_id_of(*record), "GLOB", "FNAM",
                 "Contract expects GLOB " + label + " to be " + entry.type +
                     " but it has no FNAM type byte",
                 minimum);
      continue;
    }
    const auto actual = glob_type_name(std::to_integer<std::uint8_t>(fnam->data.front()));
    if (!entry.type.empty() && !same_name(actual, entry.type)) {
      report.add("CONTRACT_GLOB_TYPE_MISMATCH", ValidationSeverity::error,
                 record->form_key.to_string(), editor_id_of(*record), "GLOB", "FNAM",
                 "Contract expects GLOB " + label + " to be " + entry.type + " but it is " +
                     actual,
                 minimum);
    }
  }
}

std::optional<fo4::VmadScripts> read_scripts(const fo4::Record& record) {
  const auto* vmad = find_subrecord(record, fo4::Signature::from_string("VMAD"));
  if (vmad == nullptr) return std::nullopt;
  try {
    return fo4::read_vmad_scripts(vmad->data);
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

void check_vmad(const fo4::Plugin& plugin,
                const std::vector<ContractVmadAssertion>& entries,
                ValidationSeverity minimum,
                ValidationReport& report) {
  for (const auto& entry : entries) {
    const auto* record = find_by_form_key(plugin, entry.record);
    if (record == nullptr) {
      report.add("CONTRACT_RECORD_MISSING", ValidationSeverity::error, entry.record, {}, {},
                 "VMAD",
                 "Contract expects a VMAD binding on " + entry.record +
                     " but the plugin does not define that record",
                 minimum);
      continue;
    }

    const auto scripts = read_scripts(*record);
    const fo4::VmadScript* script = nullptr;
    if (scripts.has_value()) {
      for (const auto& candidate : scripts->scripts) {
        if (same_name(candidate.name, entry.script)) {
          script = &candidate;
          break;
        }
      }
    }
    if (script == nullptr) {
      report.add("CONTRACT_VMAD_BINDING_MISSING", ValidationSeverity::error,
                 record->form_key.to_string(), editor_id_of(*record),
                 record->header.signature.to_string(), "VMAD",
                 "Contract expects script " + entry.script + " on " +
                     record->form_key.to_string() + " but the VMAD does not attach it",
                 minimum);
      continue;
    }

    for (const auto& expected : entry.properties) {
      const fo4::VmadProperty* property = nullptr;
      for (const auto& candidate : script->properties) {
        if (same_name(candidate.name, expected.name)) {
          property = &candidate;
          break;
        }
      }
      if (property == nullptr) {
        report.add("CONTRACT_VMAD_BINDING_MISSING", ValidationSeverity::error,
                   record->form_key.to_string(), editor_id_of(*record),
                   record->header.signature.to_string(), expected.name,
                   "Contract expects property " + expected.name + " on script " + entry.script +
                       " but the VMAD does not declare it",
                   minimum);
        continue;
      }
      if (expected.form_key.empty()) continue;
      std::string actual_form;
      bool bound = false;
      if (property->object.has_value() && !property->object->is_null()) {
        try {
          const auto actual = fo4::resolve_plugin_form_id(
              property->object.value(), fo4::plugin_form_id_context(plugin));
          actual_form = actual.to_string();
          bound = actual == fo4::FormKey::parse(expected.form_key);
        } catch (const std::exception&) {
          bound = false;
        }
      }
      if (!bound) {
        report.add("CONTRACT_VMAD_BINDING_MISSING", ValidationSeverity::error,
                   record->form_key.to_string(), editor_id_of(*record),
                   record->header.signature.to_string(), expected.name,
                   "Contract expects property " + expected.name + " to bind " +
                       expected.form_key + " but it binds " +
                       (actual_form.empty() ? std::string("nothing") : actual_form),
                   minimum);
      }
    }
  }
}

void check_required_fields(const fo4::Plugin& plugin,
                           const std::vector<ContractRequiredFieldAssertion>& entries,
                           ValidationSeverity minimum,
                           ValidationReport& report) {
  for (const auto& entry : entries) {
    const auto& label = entry.form_key.empty() ? entry.editor_id : entry.form_key;
    const auto* record = contract_record(plugin, entry.form_key, entry.editor_id, {}, entry.field,
                                         entry.invalid_identifier_key, minimum, report);
    if (record == nullptr) continue;
    if (entry.field.empty()) continue;

    if (entry.field.size() != 4) {
      report.add("CONTRACT_FIELD_UNSUPPORTED", ValidationSeverity::error,
                 record->form_key.to_string(), editor_id_of(*record),
                 record->header.signature.to_string(), entry.field,
                 "Contract requires " + label + " to carry " + entry.field +
                     ", but requiredFields takes a 4-character subrecord signature, so this field was not checked",
                 minimum);
      continue;
    }

    const auto* subrecord = find_subrecord(*record, fo4::Signature::from_string(entry.field));
    if (subrecord == nullptr || subrecord->data.empty()) {
      report.add("CONTRACT_REQUIRED_FIELD_UNSET", ValidationSeverity::error,
                 record->form_key.to_string(), editor_id_of(*record),
                 record->header.signature.to_string(), entry.field,
                 "Contract requires " + label + " to carry " + entry.field +
                     " but it is missing or empty",
                 minimum);
    }
  }
}

}  // namespace

void validate_plugin_contract(const fo4::Plugin& plugin,
                              const ValidationContract& contract,
                              ValidationSeverity minimum,
                              ValidationReport& report) {
  check_records(plugin, contract.records, minimum, report);
  check_globals(plugin, contract.globals, minimum, report);
  check_vmad(plugin, contract.vmad, minimum, report);
  check_required_fields(plugin, contract.required_fields, minimum, report);
}

}  // namespace fo4::checks
