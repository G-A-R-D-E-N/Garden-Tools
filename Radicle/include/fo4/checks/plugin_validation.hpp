#pragma once

#include "fo4/plugin_core/container.hpp"

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::checks {

enum class ValidationSeverity {
  info = 0,
  warning = 1,
  error = 2,
};

std::string_view validation_severity_name(ValidationSeverity severity);

bool parse_validation_severity(std::string_view text, ValidationSeverity& out);

struct ValidationProfileEntry {
  std::string name;
  std::filesystem::path path;
};

struct ValidationFinding {
  std::string code;
  ValidationSeverity severity{ValidationSeverity::error};
  std::string form_key;
  std::string editor_id;
  std::string record_type;
  std::string field;
  std::string message;
};

struct ValidationReport {
  std::vector<ValidationFinding> findings;
  std::size_t errors{0};
  std::size_t warnings{0};
  std::size_t infos{0};

  bool clean() const noexcept { return errors == 0; }

  void add(std::string code,
           ValidationSeverity severity,
           std::string form_key,
           std::string editor_id,
           std::string record_type,
           std::string field,
           std::string message,
           ValidationSeverity minimum = ValidationSeverity::info);

  void sort();
};

struct ContractRecordAssertion {
  std::string form_key;
  std::string editor_id;
  std::string type;
  std::string invalid_identifier_key;
};

struct ContractGlobalAssertion {
  std::string form_key;
  std::string editor_id;
  std::string type;
  std::string invalid_identifier_key;
};

struct ContractVmadPropertyAssertion {
  std::string name;
  std::string form_key;
};

struct ContractVmadAssertion {
  std::string record;
  std::string script;
  std::vector<ContractVmadPropertyAssertion> properties;
};

struct ContractRequiredFieldAssertion {
  std::string form_key;
  std::string editor_id;
  std::string field;
  std::string invalid_identifier_key;
};

struct ValidationContract {
  std::vector<ContractRecordAssertion> records;
  std::vector<ContractGlobalAssertion> globals;
  std::vector<ContractVmadAssertion> vmad;
  std::vector<ContractRequiredFieldAssertion> required_fields;
};

struct PluginValidationOptions {
  const fo4::Plugin* plugin{nullptr};
  const std::vector<ValidationProfileEntry>* profile{nullptr};
  const ValidationContract* contract{nullptr};
  ValidationSeverity minimum{ValidationSeverity::info};
};

void validate_plugin_contract(const fo4::Plugin& plugin,
                              const ValidationContract& contract,
                              ValidationSeverity minimum,
                              ValidationReport& report);

ValidationReport validate_plugin(const PluginValidationOptions& options);

}  // namespace fo4::checks
