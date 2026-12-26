#include "fo4/c_api_maintenance.h"
#include "fo4/c_api_plugin_ops.h"

#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_json_reply.hpp"

#include "fo4/checks/plugin_validation.hpp"
#include "fo4/checks/source_validate.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/pex_analysis/plugin_script_validation.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <cstdlib>
#include <optional>
#include <stdexcept>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using nlohmann::json;

radicle_status guarded_text(const char* what, auto&& body) {
  return guard_io_exceptions(what, [&]() -> radicle_status {
    try {
      return body();
    } catch (const std::invalid_argument& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const std::runtime_error& error) {
      return fail_exception(RADICLE_STATUS_IO_ERROR, error);
    }
  });
}

std::string json_string(const json& object, const char* name) {
  const auto found = object.find(name);
  if (found == object.end() || !found->is_string()) return {};
  return found->get<std::string>();
}

std::string first_invalid_identifier(const json& entry) {
  for (const auto* key : {"formKey", "editorId"}) {
    const auto found = entry.find(key);
    if (found != entry.end() && (!found->is_string() || found->get_ref<const std::string&>().empty())) return key;
  }
  return {};
}

template <class Fn>
void for_each_entry(const json& parent, const char* name, Fn&& fn) {
  const auto found = parent.find(name);
  if (found == parent.end()) return;
  if (!found->is_array()) throw std::invalid_argument(std::string("contract ") + name + " must be an array");
  for (const auto& entry : *found) {
    if (!entry.is_object()) throw std::invalid_argument(std::string("contract ") + name + " entries must be objects");
    fn(entry);
  }
}

fo4::checks::ContractVmadAssertion vmad_assertion(const json& entry) {
  fo4::checks::ContractVmadAssertion assertion;
  assertion.record = json_string(entry, "record");
  assertion.script = json_string(entry, "script");
  for_each_entry(entry, "properties", [&](const json& prop) {
    assertion.properties.push_back({json_string(prop, "name"), json_string(prop, "formKey")});
  });
  return assertion;
}

fo4::checks::ValidationContract contract_from_json(const json& contract) {
  fo4::checks::ValidationContract out;
  for_each_entry(contract, "records", [&](const json& entry) {
    out.records.push_back({json_string(entry, "formKey"), json_string(entry, "editorId"),
                           json_string(entry, "type"), first_invalid_identifier(entry)});
  });
  for_each_entry(contract, "globals", [&](const json& entry) {
    out.globals.push_back({json_string(entry, "formKey"), json_string(entry, "editorId"),
                           json_string(entry, "type"), first_invalid_identifier(entry)});
  });
  for_each_entry(contract, "vmad", [&](const json& entry) { out.vmad.push_back(vmad_assertion(entry)); });
  for_each_entry(contract, "requiredFields", [&](const json& entry) {
    const auto field = json_string(entry, "field");
    if (field.empty()) throw std::invalid_argument("contract requiredFields field must be a non-empty string");
    out.required_fields.push_back({json_string(entry, "formKey"), json_string(entry, "editorId"), field,
                                   first_invalid_identifier(entry)});
  });
  return out;
}

std::optional<fo4::checks::ValidationContract> parse_contract(const char* text) {
  if (text == nullptr || text[0] == '\0') return std::nullopt;
  const auto parsed = json::parse(text, nullptr, false);
  if (parsed.is_discarded() || !parsed.is_object()) throw std::invalid_argument("contract_json must be a JSON object");
  return contract_from_json(parsed);
}

fo4::checks::ValidationSeverity parse_minimum(const char* text) {
  fo4::checks::ValidationSeverity minimum = fo4::checks::ValidationSeverity::info;
  if (text != nullptr && text[0] != '\0' && !fo4::checks::parse_validation_severity(text, minimum)) {
    throw std::invalid_argument("minimum_severity must be info, warning or error");
  }
  return minimum;
}

std::vector<const fo4::Plugin*> loaded_plugins(const fo4::env::Environment& env) {
  std::vector<const fo4::Plugin*> out;
  for (std::size_t i = 0; i < env.plugins().size(); ++i) out.push_back(&env.plugin(i));
  return out;
}

json report_json(const fo4::checks::ValidationReport& report) {
  json rows = json::array();
  for (const auto& finding : report.findings) {
    rows.push_back({{"code", finding.code},
                    {"severity", std::string(fo4::checks::validation_severity_name(finding.severity))},
                    {"formKey", finding.form_key},
                    {"editorId", finding.editor_id},
                    {"recordType", finding.record_type},
                    {"field", finding.field},
                    {"message", finding.message}});
  }
  return {{"errors", report.errors},     {"warnings", report.warnings},
          {"infos", report.infos},       {"clean", report.clean()},
          {"findings", std::move(rows)}};
}

radicle_status export_source(const radicle_plugin* plugin,
                             const char* parent_dir,
                             int32_t schema_labels,
                             fo4::TextFormat format,
                             char** out_path) {
  clear_error();
  if (out_path != nullptr) *out_path = nullptr;
  if (plugin == nullptr || parent_dir == nullptr || parent_dir[0] == '\0' || out_path == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, parent_dir and out_path are required");
  }
  return guarded_text("unknown exception while exporting plugin text", [&] {
    fo4::TextExportOptions options;
    options.schema_labels = schema_labels != 0;
    options.format = format;
    const auto parent = utf8_path(parent_dir);
    char* path_out = nullptr;
    const auto target = fo4::io::utf8(fo4::text_export_target(plugin->value, parent, format));
    if (const auto status = copy_out_string(target, &path_out); status != RADICLE_STATUS_OK) {
      return status;
    }
    try {
      static_cast<void>(fo4::export_plugin_text(plugin->value, parent, options));
    } catch (...) {
      std::free(path_out);
      throw;
    }
    *out_path = path_out;
    return RADICLE_STATUS_OK;
  });
}

}  // namespace

extern "C" {

radicle_status radicle_plugin_export_text(const radicle_plugin* plugin,
                                          const char* parent_dir,
                                          int32_t schema_labels,
                                          char** out_path) {
  return export_source(plugin, parent_dir, schema_labels, fo4::TextFormat::json, out_path);
}

radicle_status radicle_plugin_export_yaml(const radicle_plugin* plugin,
                                          const char* parent_dir,
                                          int32_t schema_labels,
                                          char** out_path) {
  return export_source(plugin, parent_dir, schema_labels, fo4::TextFormat::yaml, out_path);
}

radicle_status radicle_plugin_import_text(const char* text_dir, radicle_plugin** out_plugin) {
  clear_error();
  if (out_plugin != nullptr) *out_plugin = nullptr;
  if (text_dir == nullptr || text_dir[0] == '\0' || out_plugin == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "text_dir and out_plugin are required");
  }
  return guarded_text("unknown exception while importing plugin text", [&] {
    *out_plugin = new radicle_plugin{fo4::import_plugin_text(utf8_path(text_dir))};
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_validate_plugin_source(const char* source_dir,
                                              const char* const* master_dirs,
                                              size_t master_dir_count,
                                              size_t limit,
                                              uint8_t** out_text,
                                              size_t* out_size) {
  clear_error();
  if (out_text != nullptr) *out_text = nullptr;
  if (out_size != nullptr) *out_size = 0;
  if (source_dir == nullptr || source_dir[0] == '\0' || (master_dirs == nullptr && master_dir_count != 0) ||
      out_text == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "source_dir, master_dirs, out_text and out_size are required");
  }
  return guarded_text("unknown exception while validating a plugin source", [&] {
    std::vector<std::filesystem::path> dirs;
    for (const auto& dir : radicle_c_detail::string_list(master_dirs, master_dir_count)) {
      dirs.push_back(utf8_path(dir));
    }
    const auto plugin = fo4::import_plugin_text(utf8_path(source_dir));
    const auto report = fo4::checks::validate_plugin_source(plugin, dirs, limit);
    json findings = json::array();
    for (const auto& finding : report.findings) {
      findings.push_back({{"code", std::string(fo4::check_code_name(finding.code))},
                          {"severity", std::string(fo4::check_severity_name(finding.severity))},
                          {"record", finding.record.to_string()},
                          {"subrecord",
                           finding.subrecord == fo4::Signature{} ? std::string() : finding.subrecord.to_string()},
                          {"offset", finding.offset},
                          {"target", finding.target.to_string()},
                          {"message", finding.message}});
    }
    return radicle_c_detail::copy_json({{"plugin", report.plugin},
                                        {"records", report.records},
                                        {"missingMasters", report.missing_masters},
                                        {"findings", std::move(findings)}},
                                       out_text, out_size);
  });
}

radicle_status radicle_env_validate_plugin(const radicle_env* env,
                                           const char* plugin,
                                           const radicle_validate_options* options,
                                           uint8_t** out_text,
                                           size_t* out_size) {
  clear_error();
  if (out_text != nullptr) *out_text = nullptr;
  if (out_size != nullptr) *out_size = 0;
  if (env == nullptr || plugin == nullptr || out_text == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, plugin, out_text and out_size are required");
  }
  return guard_exceptions("unknown exception while validating a plugin", [&]() -> radicle_status {
    const auto index = env->value.find_plugin(plugin);
    if (!index) return fail(RADICLE_STATUS_NOT_FOUND, "plugin is not in this environment");
    const radicle_validate_options none{};
    const auto& wanted = options != nullptr ? *options : none;
    const auto minimum = parse_minimum(wanted.minimum_severity);
    const auto contract = parse_contract(wanted.contract_json);
    std::vector<fo4::checks::ValidationProfileEntry> profile;
    for (const auto& info : env->value.plugins()) profile.push_back({std::string(info.key.filename()), info.path});

    fo4::checks::PluginValidationOptions request;
    request.plugin = &env->value.plugin(*index);
    request.profile = &profile;
    request.contract = contract ? &*contract : nullptr;
    request.minimum = minimum;
    auto report = fo4::checks::validate_plugin(request);

    std::vector<std::filesystem::path> dirs;
    for (const auto& dir : string_list(wanted.script_dirs, wanted.script_dir_count)) dirs.push_back(utf8_path(dir));
    if (!dirs.empty()) {
      fo4::pex_analysis::validate_plugin_scripts(*request.plugin, dirs, minimum, report);
      report.sort();
    }
    auto reply = report_json(report);
    reply["plugin"] = std::string(plugin);
    return copy_json(reply, out_text, out_size);
  });
}

radicle_status radicle_env_check_quest(const radicle_env* env,
                                       const char* plugin,
                                       radicle_form_key quest,
                                       size_t limit,
                                       uint8_t** out_text,
                                       size_t* out_size) {
  clear_error();
  if (out_text != nullptr) *out_text = nullptr;
  if (out_size != nullptr) *out_size = 0;
  if (env == nullptr || plugin == nullptr || out_text == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, plugin, a valid quest key, out_text and out_size are required");
  }
  return guard_exceptions("unknown exception while checking a quest", [&]() -> radicle_status {
    const auto quest_key = to_form_key(quest);
    if (!quest_key) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, plugin, a valid quest key, out_text and out_size are required");
    }
    const auto index = env->value.find_plugin(plugin);
    if (!index) return fail(RADICLE_STATUS_NOT_FOUND, "plugin is not in this environment");
    const auto* record = fo4::find_record(env->value.plugin(*index), *quest_key);
    if (record == nullptr || record->header.signature != fo4::Signature::from_string("QUST")) {
      return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no quest with that key");
    }
    const auto order = loaded_plugins(env->value);
    fo4::QuestCheckRequest request;
    request.plugin = env->value.plugins()[*index].key;
    request.quest = *quest_key;
    request.limit = limit;
    fo4::CheckRunSummary summary;
    json rows = json::array();
    for (const auto& finding : fo4::check_quest(order, request, &summary)) {
      rows.push_back({{"code", std::string(fo4::check_code_name(finding.code))},
                      {"severity", std::string(fo4::check_severity_name(finding.severity))},
                      {"plugin", std::string(finding.plugin.filename())},
                      {"record", finding.record.to_string()},
                      {"subrecord", finding.subrecord == fo4::Signature{} ? std::string{} : finding.subrecord.to_string()},
                      {"offset", finding.offset},
                      {"target", finding.target.to_string()},
                      {"message", finding.message},
                      {"detail", finding.detail}});
    }
    return copy_json({{"quest", quest_key->to_string()}, {"truncated", summary.truncated}, {"findings", std::move(rows)}},
                     out_text, out_size);
  });
}

radicle_status radicle_env_find_unreachable(const radicle_env* env,
                                            const char* plugin,
                                            uint8_t** out_text,
                                            size_t* out_size) {
  clear_error();
  if (out_text != nullptr) *out_text = nullptr;
  if (out_size != nullptr) *out_size = 0;
  if (env == nullptr || plugin == nullptr || out_text == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, plugin, out_text and out_size are required");
  }
  return guard_exceptions("unknown exception while finding unreachable records", [&]() -> radicle_status {
    const auto index = env->value.find_plugin(plugin);
    if (!index) return fail(RADICLE_STATUS_NOT_FOUND, "plugin is not in this environment");
    json rows = json::array();
    for (const auto& record : fo4::find_unreachable(loaded_plugins(env->value), *index)) {
      rows.push_back({{"form_key", record.key.to_string()}, {"signature", record.signature.to_string()}});
    }
    return copy_json({{"plugin", std::string(plugin)}, {"records", std::move(rows)}}, out_text, out_size);
  });
}

radicle_status radicle_env_leveled_list_cycles(const radicle_env* env, uint8_t** out_text, size_t* out_size) {
  clear_error();
  if (out_text != nullptr) *out_text = nullptr;
  if (out_size != nullptr) *out_size = 0;
  if (env == nullptr || out_text == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_text and out_size are required");
  }
  return guard_exceptions("unknown exception while finding leveled list cycles", [&]() -> radicle_status {
    json cycles = json::array();
    for (const auto& cycle : fo4::find_leveled_list_cycles(loaded_plugins(env->value))) {
      json keys = json::array();
      for (const auto& key : cycle) keys.push_back(key.to_string());
      cycles.push_back(std::move(keys));
    }
    return copy_json({{"cycles", std::move(cycles)}}, out_text, out_size);
  });
}

}
