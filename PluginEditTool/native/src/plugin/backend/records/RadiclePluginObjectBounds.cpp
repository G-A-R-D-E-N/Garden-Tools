#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../../common/RadiclePluginSupport.hpp"

#include <fo4/forms/object_bounds.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/plugin_core/visit.hpp>
#include <fo4/text/encoding.hpp>

namespace fo4ide::plugin {
namespace {

constexpr std::size_t k_max_bounds_records = 100000;

Error invalidBounds(const std::string& message) { return Error{"InvalidObjectBounds", message}; }

nlohmann::json boundsJson(const std::optional<fo4::forms::ObjectBounds>& bounds) {
    if (!bounds) return nullptr;
    return nlohmann::json::array({bounds->min_x, bounds->min_y, bounds->min_z, bounds->max_x, bounds->max_y, bounds->max_z});
}

std::optional<fo4::forms::ObjectBounds> boundsFromJson(const nlohmann::json& value) {
    if (!value.is_array() || value.size() != 6) return std::nullopt;
    std::int16_t parts[6]{};
    for (std::size_t index = 0; index < 6; ++index) {
        if (!value[index].is_number_integer()) return std::nullopt;
        const auto number = value[index].get<std::int64_t>();
        if (number < -32768 || number > 32767) return std::nullopt;
        parts[index] = static_cast<std::int16_t>(number);
    }
    if (parts[0] > parts[3] || parts[1] > parts[4] || parts[2] > parts[5]) return std::nullopt;
    return fo4::forms::ObjectBounds{parts[0], parts[1], parts[2], parts[3], parts[4], parts[5]};
}

nlohmann::json parsedArray(const nlohmann::json& argument) {
    if (argument.is_null()) return nlohmann::json::array();
    if (argument.is_string()) {
        const auto text = argument.get<std::string>();
        if (text.find_first_not_of(" \t\r\n") == std::string::npos) return nlohmann::json::array();
        return nlohmann::json::parse(text, nullptr, false);
    }
    return argument;
}

std::string utf8Path(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

nlohmann::json targetJson(const fo4::Record& record, const std::string& model) {
    return nlohmann::json{{"formKey", record.form_key.to_string()},
                          {"editorId", support::editorId(record)},
                          {"signature", record.header.signature.to_string()},
                          {"model", fo4::text::windows1252_to_utf8(model)},
                          {"bounds", boundsJson(fo4::forms::read_object_bounds(record))}};
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::getObjectBoundsTargets(const nlohmann::json& arguments) const {
    const auto pluginName = support::stringArgument(arguments, 0);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    const auto keys = parsedArray(support::argumentAt(arguments, 1));
    if (!keys.is_array()) return std::unexpected(invalidBounds("form_keys must be a JSON array of form keys"));
    if (keys.size() > k_max_bounds_records) return std::unexpected(invalidBounds("Too many form keys"));

    OpLock lock(*this, OpLock::Mode::Read);
    const auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});

    nlohmann::json targets = nlohmann::json::array();
    nlohmann::json skipped = nlohmann::json::array();
    if (keys.empty()) {
        for (const auto* record : fo4::collect_records(loaded->plugin)) {
            if (record->undecodable || !fo4::forms::takes_object_bounds(record->header.signature)) continue;
            const auto model = fo4::forms::object_bounds_model(*record);
            if (!model) continue;
            if (targets.size() >= k_max_bounds_records) break;
            targets.push_back(targetJson(*record, *model));
        }
    } else {
        std::set<std::string> seen;
        for (const auto& item : keys) {
            if (!item.is_string()) return std::unexpected(invalidBounds("Every form key must be a string"));
            const auto key = support::formKeyArgument(item.get<std::string>());
            if (!key) return std::unexpected(key.error());
            if (!seen.insert(key->to_string()).second) continue;
            const auto* record = fo4::find_record(loaded->plugin, *key);
            if (record == nullptr) {
                skipped.push_back({{"formKey", key->to_string()}, {"reason", "The record is not in this plugin"}});
                continue;
            }
            if (record->undecodable) {
                skipped.push_back({{"formKey", key->to_string()}, {"reason", "The record could not be read"}});
                continue;
            }
            if (!fo4::forms::takes_object_bounds(record->header.signature)) {
                skipped.push_back({{"formKey", key->to_string()},
                                   {"reason", record->header.signature.to_string() + " records have no object bounds"}});
                continue;
            }
            const auto model = fo4::forms::object_bounds_model(*record);
            if (!model) {
                skipped.push_back({{"formKey", key->to_string()}, {"reason", "The record names no model"}});
                continue;
            }
            targets.push_back(targetJson(*record, *model));
        }
    }
    return nlohmann::json{{"plugin", std::string(loaded->plugin.key.filename())},
                          {"pluginDirectory", utf8Path(loaded->path.parent_path())},
                          {"targets", std::move(targets)},
                          {"skipped", std::move(skipped)}};
}

Result<nlohmann::json> RadiclePluginBackend::setObjectBounds(const nlohmann::json& arguments) {
    const auto pluginName = support::stringArgument(arguments, 0);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    const auto rows = parsedArray(support::argumentAt(arguments, 1));
    if (!rows.is_array() || rows.empty()) {
        return std::unexpected(invalidBounds("bounds must be a non-empty JSON array of {formKey, bounds}"));
    }
    if (rows.size() > k_max_bounds_records) return std::unexpected(invalidBounds("Too many records"));

    std::vector<std::pair<fo4::FormKey, fo4::forms::ObjectBounds>> writes;
    for (const auto& row : rows) {
        if (!row.is_object() || !row.contains("formKey") || !row["formKey"].is_string()) {
            return std::unexpected(invalidBounds("Every row needs a formKey string"));
        }
        const auto key = support::formKeyArgument(row["formKey"].get<std::string>());
        if (!key) return std::unexpected(key.error());
        const auto bounds = boundsFromJson(row.value("bounds", nlohmann::json()));
        if (!bounds) {
            return std::unexpected(invalidBounds("bounds for " + key->to_string() +
                                                 " must be six whole numbers from -32768 to 32767, min x/y/z then max x/y/z, with each min at most its max"));
        }
        writes.emplace_back(*key, *bounds);
    }

    OpLock lock(*this, OpLock::Mode::Write, {pluginName});
    auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    if (const auto guard = writeGuard(*loaded)) return std::unexpected(*guard);

    try {
        auto mutated = loaded->plugin;
        std::size_t written = 0;
        std::size_t unchanged = 0;
        for (const auto& [key, bounds] : writes) {
            switch (fo4::forms::set_object_bounds(mutated, key, bounds)) {
            case fo4::forms::ObjectBoundsWrite::written: ++written; break;
            case fo4::forms::ObjectBoundsWrite::unchanged: ++unchanged; break;
            case fo4::forms::ObjectBoundsWrite::record_missing:
                return std::unexpected(Error{"RecordNotFound", "Record is not present: " + key.to_string()});
            case fo4::forms::ObjectBoundsWrite::unsupported_record:
                return std::unexpected(Error{"WrongRecordType", "This record type has no object bounds: " + key.to_string()});
            }
        }
        if (written > 0) stagePluginMutationLocked(*loaded, std::move(mutated));
        return nlohmann::json{{"written", written}, {"unchanged", unchanged}};
    } catch (const std::exception& error) {
        return std::unexpected(Error{"ObjectBoundsWriteFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
