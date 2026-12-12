#include <fo4ide/plugin/PluginValidation.hpp>

#include <fo4/checks/plugin_validation.hpp>
#include <fo4/pex_analysis/plugin_script_validation.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace fo4ide::plugin {
namespace {

fo4::checks::ValidationSeverity toRadicleSeverity(Severity severity) {
    switch (severity) {
        case Severity::info: return fo4::checks::ValidationSeverity::info;
        case Severity::warning: return fo4::checks::ValidationSeverity::warning;
        case Severity::error: return fo4::checks::ValidationSeverity::error;
    }
    return fo4::checks::ValidationSeverity::info;
}

Severity fromRadicleSeverity(fo4::checks::ValidationSeverity severity) {
    switch (severity) {
        case fo4::checks::ValidationSeverity::info: return Severity::info;
        case fo4::checks::ValidationSeverity::warning: return Severity::warning;
        case fo4::checks::ValidationSeverity::error: return Severity::error;
    }
    return Severity::info;
}

std::string jsonString(const nlohmann::json& object, const char* name) {
    const auto found = object.find(name);
    if (found == object.end() || !found->is_string()) return {};
    return found->get<std::string>();
}

std::string firstInvalidIdentifier(const nlohmann::json& entry) {
    for (const auto* key : {"formKey", "editorId"}) {
        const auto found = entry.find(key);
        if (found != entry.end() &&
            (!found->is_string() || found->get_ref<const std::string&>().empty())) {
            return key;
        }
    }
    return {};
}

fo4::checks::ValidationContract contractFromJson(const nlohmann::json& contract) {
    fo4::checks::ValidationContract out;
    if (!contract.is_object()) return out;

    if (const auto it = contract.find("records"); it != contract.end() && it->is_array()) {
        for (const auto& entry : *it) {
            if (!entry.is_object()) continue;
            out.records.push_back({
                jsonString(entry, "formKey"),
                jsonString(entry, "editorId"),
                jsonString(entry, "type"),
                firstInvalidIdentifier(entry),
            });
        }
    }
    if (const auto it = contract.find("globals"); it != contract.end() && it->is_array()) {
        for (const auto& entry : *it) {
            if (!entry.is_object()) continue;
            out.globals.push_back({
                jsonString(entry, "formKey"),
                jsonString(entry, "editorId"),
                jsonString(entry, "type"),
                firstInvalidIdentifier(entry),
            });
        }
    }
    if (const auto it = contract.find("vmad"); it != contract.end() && it->is_array()) {
        for (const auto& entry : *it) {
            if (!entry.is_object()) continue;
            fo4::checks::ContractVmadAssertion assertion;
            assertion.record = jsonString(entry, "record");
            assertion.script = jsonString(entry, "script");
            if (const auto props = entry.find("properties");
                props != entry.end() && props->is_array()) {
                for (const auto& prop : *props) {
                    if (!prop.is_object()) continue;
                    assertion.properties.push_back({
                        jsonString(prop, "name"),
                        jsonString(prop, "formKey"),
                    });
                }
            }
            out.vmad.push_back(std::move(assertion));
        }
    }
    if (const auto it = contract.find("requiredFields"); it != contract.end() && it->is_array()) {
        for (const auto& entry : *it) {
            if (!entry.is_object()) continue;
            out.required_fields.push_back({
                jsonString(entry, "formKey"),
                jsonString(entry, "editorId"),
                jsonString(entry, "field"),
                firstInvalidIdentifier(entry),
            });
        }
    }
    return out;
}

}  // namespace

std::string_view severityName(Severity severity) {
    return fo4::checks::validation_severity_name(toRadicleSeverity(severity));
}

bool parseSeverity(std::string_view text, Severity& out) {
    fo4::checks::ValidationSeverity parsed = fo4::checks::ValidationSeverity::info;
    if (!fo4::checks::parse_validation_severity(text, parsed)) return false;
    out = fromRadicleSeverity(parsed);
    return true;
}

nlohmann::json ValidationReport::toJson() const {
    nlohmann::json rows = nlohmann::json::array();
    for (const auto& finding : findings) {
        rows.push_back({
            {"code", finding.code},
            {"severity", std::string(severityName(finding.severity))},
            {"formKey", finding.formKey},
            {"editorId", finding.editorId},
            {"recordType", finding.recordType},
            {"field", finding.field},
            {"message", finding.message},
        });
    }
    return nlohmann::json{
        {"errors", errors},
        {"warnings", warnings},
        {"infos", infos},
        {"clean", clean()},
        {"findings", std::move(rows)},
    };
}

ContractParse parseContract(std::string_view textOrPath) {
    ContractParse result;
    std::string text(textOrPath);
    std::error_code ec;
    if (!text.empty() && std::filesystem::exists(std::filesystem::path(text), ec) && !ec) {
        std::ifstream file{std::filesystem::path(text), std::ios::binary};
        if (!file) {
            result.error = "Could not open contract file: " + text;
            return result;
        }
        text.assign(std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{});
    }
    if (text.empty()) {
        result.error = "Contract is empty";
        return result;
    }
    try {
        result.value = nlohmann::json::parse(text);
    } catch (const nlohmann::json::parse_error& error) {
        result.error = "Contract is neither an existing file nor valid JSON (parse error at byte " +
                       std::to_string(error.byte) + ")";
        return result;
    }
    if (!result.value.is_object()) {
        result.error = "Contract must be a JSON object";
        return result;
    }
    const auto allowed = [](const nlohmann::json& object, std::initializer_list<std::string_view> keys) {
        for (auto it = object.begin(); it != object.end(); ++it) {
            if (std::find(keys.begin(), keys.end(), it.key()) == keys.end()) return false;
        }
        return true;
    };
    const auto string = [](const nlohmann::json& object, const char* key, bool required) {
        const auto it = object.find(key);
        if (it == object.end()) return !required;
        return it->is_string() && !it->get_ref<const std::string&>().empty();
    };
    const auto identifiers = [&](const nlohmann::json& entry) {
        return string(entry, "formKey", false) && string(entry, "editorId", false) &&
               (entry.contains("formKey") || entry.contains("editorId"));
    };
    bool valid = allowed(result.value, {"records", "globals", "vmad", "requiredFields"});
    for (auto section = result.value.begin(); valid && section != result.value.end(); ++section) {
        if (!section->is_array()) { valid = false; break; }
        for (const auto& entry : *section) {
            if (!entry.is_object()) { valid = false; break; }
            if (section.key() == "records") {
                valid = allowed(entry, {"formKey", "editorId", "type"}) && identifiers(entry) &&
                        string(entry, "type", false);
            } else if (section.key() == "globals") {
                valid = allowed(entry, {"formKey", "editorId", "type"}) && identifiers(entry) &&
                        string(entry, "type", true);
            } else if (section.key() == "requiredFields") {
                valid = allowed(entry, {"formKey", "editorId", "field"}) && identifiers(entry) &&
                        string(entry, "field", true);
            } else {
                valid = allowed(entry, {"record", "script", "properties"}) &&
                        string(entry, "record", true) && string(entry, "script", true);
                if (valid && entry.contains("properties")) {
                    const auto& properties = entry["properties"];
                    if (!properties.is_array()) valid = false;
                    else for (const auto& property : properties) {
                        if (!property.is_object() || !allowed(property, {"name", "formKey"}) ||
                            !string(property, "name", true) || !string(property, "formKey", false)) {
                            valid = false;
                            break;
                        }
                    }
                }
            }
            if (!valid) break;
        }
    }
    if (!valid) result.error = "Contract has an invalid section or assertion";
    return result;
}

ValidationReport validatePlugin(const ValidationOptions& options) {
    const auto minimum = toRadicleSeverity(options.minimum);

    std::vector<fo4::checks::ValidationProfileEntry> profile;
    if (options.profile != nullptr) {
        profile.reserve(options.profile->size());
        for (const auto& entry : *options.profile) {
            profile.push_back({entry.name, entry.path});
        }
    }

    std::optional<fo4::checks::ValidationContract> contract;
    if (options.contract != nullptr) {
        contract = contractFromJson(*options.contract);
    }

    fo4::checks::PluginValidationOptions radicle_options;
    radicle_options.plugin = options.plugin;
    radicle_options.profile = options.profile != nullptr ? &profile : nullptr;
    radicle_options.contract = contract.has_value() ? &*contract : nullptr;
    radicle_options.minimum = minimum;

    auto radicle_report = fo4::checks::validate_plugin(radicle_options);
    if (options.plugin != nullptr) {
        fo4::pex_analysis::validate_plugin_scripts(
            *options.plugin, options.scriptsDirectories, minimum, radicle_report);
        radicle_report.sort();
    }

    ValidationReport report;
    report.errors = radicle_report.errors;
    report.warnings = radicle_report.warnings;
    report.infos = radicle_report.infos;
    report.findings.reserve(radicle_report.findings.size());
    for (auto& item : radicle_report.findings) {
        report.findings.push_back({
            std::move(item.code),
            fromRadicleSeverity(item.severity),
            std::move(item.form_key),
            std::move(item.editor_id),
            std::move(item.record_type),
            std::move(item.field),
            std::move(item.message),
        });
    }
    return report;
}

}  // namespace fo4ide::plugin
