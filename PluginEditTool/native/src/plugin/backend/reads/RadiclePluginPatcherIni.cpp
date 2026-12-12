#include "../../common/RadiclePluginSupport.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include <fo4/patchers/patcher_ini.hpp>

namespace fo4ide::plugin {
using namespace support;

namespace {

namespace patchers = fo4::patchers;

constexpr std::uintmax_t maxIniBytes = 4u * 1024u * 1024u;

struct IniInput {
    patchers::Format format{patchers::Format::robco};
    std::string text;
};

const char* severityName(patchers::Severity severity) {
    switch (severity) {
        case patchers::Severity::error: return "error";
        case patchers::Severity::warning: return "warning";
        case patchers::Severity::info: return "info";
    }
    return "info";
}

Result<std::string> readIniFile(const std::string& pathText) {
    const std::filesystem::path path{std::u8string(pathText.begin(), pathText.end())};
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec) return std::unexpected(Error{"PatcherIniReadFailed", "Cannot read " + pathText + ": " + ec.message()});
    if (size > maxIniBytes) return std::unexpected(Error{"PatcherIniTooLarge", pathText + " is larger than 4 MiB."});
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return std::unexpected(Error{"PatcherIniReadFailed", "Cannot open " + pathText});
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

Result<IniInput> iniInput(const nlohmann::json& arguments) {
    IniInput input;
    const auto path = stringArgument(arguments, 2);
    std::optional<patchers::Format> format = patchers::parse_format_name(stringArgument(arguments, 0));
    if (!format && !path.empty()) format = patchers::format_from_filename(path);
    if (!format) {
        return std::unexpected(Error{"PatcherIniFormatMissing",
                                     "format must be robco, spid or bos (or a path ending in _DISTR.ini or _SWAP.ini)."});
    }
    input.format = *format;
    if (argumentAt(arguments, 1).is_string()) {
        input.text = stringArgument(arguments, 1);
    } else if (!path.empty()) {
        auto bytes = readIniFile(path);
        if (!bytes) return std::unexpected(bytes.error());
        input.text = std::move(*bytes);
    } else {
        return std::unexpected(Error{"PatcherIniInputMissing", "Give the INI text or a path to read."});
    }
    return input;
}

nlohmann::json diagnosticJson(const patchers::Diagnostic& diagnostic) {
    return nlohmann::json{{"Line", diagnostic.line},         {"Start", diagnostic.span.begin},
                          {"End", diagnostic.span.end},      {"Severity", severityName(diagnostic.severity)},
                          {"Code", diagnostic.code},         {"Message", diagnostic.message}};
}

}

Result<nlohmann::json> RadiclePluginBackend::patcherIniValidate(const nlohmann::json& arguments) const {
    auto input = iniInput(arguments);
    if (!input) return std::unexpected(input.error());
    const auto document = patchers::Document::parse(input->format, input->text);

    OpLock lock(*this, OpLock::Mode::Read);
    const auto env = borrowedEnvironment();
    const bool loaded = env != nullptr && !env->plugins().empty();
    const auto diagnostics = patchers::validate(document, loaded ? env.get() : nullptr);

    std::size_t errors = 0;
    std::size_t warnings = 0;
    std::size_t infos = 0;
    nlohmann::json rows = nlohmann::json::array();
    for (const auto& diagnostic : diagnostics) {
        if (diagnostic.severity == patchers::Severity::error) ++errors;
        else if (diagnostic.severity == patchers::Severity::warning) ++warnings;
        else ++infos;
        rows.push_back(diagnosticJson(diagnostic));
    }
    const nlohmann::json result{{"Format", patchers::format_name(input->format)},
                                {"EnvironmentLoaded", loaded},
                                {"Lines", document.lines().size()},
                                {"Errors", errors},
                                {"Warnings", warnings},
                                {"Infos", infos},
                                {"Diagnostics", std::move(rows)}};
    return nlohmann::json(result.dump());
}

Result<nlohmann::json> RadiclePluginBackend::patcherIniPreview(const nlohmann::json& arguments) const {
    auto input = iniInput(arguments);
    if (!input) return std::unexpected(input.error());
    const auto document = patchers::Document::parse(input->format, input->text);

    OpLock lock(*this, OpLock::Mode::Read);
    const auto env = borrowedEnvironment();
    if (env == nullptr || env->plugins().empty()) {
        return std::unexpected(Error{"NoPluginsLoaded", "Load plugins before previewing which records an INI targets."});
    }
    const auto preview = patchers::preview(document, *env);

    nlohmann::json entries = nlohmann::json::array();
    for (const auto& entry : preview.entries) {
        nlohmann::json targets = nlohmann::json::array();
        for (const auto& target : entry.targets) {
            targets.push_back({{"Role", target.role},         {"FormKey", target.form_key},
                               {"Plugin", target.plugin},     {"EditorID", target.editor_id},
                               {"Name", target.name},         {"Type", target.signature}});
        }
        entries.push_back({{"Line", entry.line},
                           {"Summary", entry.summary},
                           {"TotalTargets", entry.total_targets},
                           {"Truncated", entry.truncated},
                           {"Notes", entry.notes},
                           {"Targets", std::move(targets)}});
    }
    const nlohmann::json result{{"Format", patchers::format_name(input->format)},
                                {"TotalEntries", preview.total_entries},
                                {"Truncated", preview.truncated},
                                {"Entries", std::move(entries)}};
    return nlohmann::json(result.dump());
}

Result<nlohmann::json> RadiclePluginBackend::patcherIniAddEntry(const nlohmann::json& arguments) const {
    const auto format = patchers::parse_format_name(stringArgument(arguments, 0));
    if (!format) return std::unexpected(Error{"PatcherIniFormatMissing", "format must be robco, spid or bos."});
    const auto fieldsJson = argumentAt(arguments, 2);
    if (!fieldsJson.is_array()) {
        return std::unexpected(Error{"PatcherIniFieldsInvalid", "fields must be an array of [name, value] pairs."});
    }
    patchers::FieldList fields;
    for (const auto& pair : fieldsJson) {
        if (!pair.is_array() || pair.size() != 2 || !pair[0].is_string() || !pair[1].is_string()) {
            return std::unexpected(Error{"PatcherIniFieldsInvalid", "fields must be an array of [name, value] string pairs."});
        }
        fields.emplace_back(pair[0].get<std::string>(), pair[1].get<std::string>());
    }

    auto document = patchers::Document::parse(*format, stringArgument(arguments, 1));
    std::vector<std::string> before;
    for (const auto& line : document.lines()) before.push_back(line.text);
    const auto added = patchers::add_entry(document, fields);
    if (!added.ok()) return std::unexpected(Error{"PatcherIniEntryInvalid", added.error});

    const auto& after = document.lines();
    std::size_t prefix = 0;
    while (prefix < before.size() && prefix < after.size() && after[prefix].text == before[prefix]) ++prefix;
    std::size_t suffix = 0;
    while (suffix < before.size() - prefix && after[after.size() - 1 - suffix].text == before[before.size() - 1 - suffix]) ++suffix;
    const std::size_t lineNumber = after.size() - suffix;
    const nlohmann::json result{{"Text", document.serialize()}, {"Line", added.line}, {"LineNumber", lineNumber}};
    return nlohmann::json(result.dump());
}

}
