#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include <cmath>
#include <exception>
#include <optional>
#include <string>
#include <utility>

#include "../common/RadiclePluginSupport.hpp"

#include <fo4/forms/material_swap_edit.hpp>
#include <fo4/text/encoding.hpp>

namespace fo4ide::plugin {
namespace {

const fo4::Signature k_mswp = fo4::Signature::from_string("MSWP");

Error invalidSwap(const std::string& message) { return Error{"InvalidMaterialSwap", message}; }

std::optional<Error> wrongSwapType(const fo4::Record& record, const fo4::FormKey& key, const char* tool) {
    if (record.header.signature == k_mswp) return std::nullopt;
    return Error{"WrongRecordType", std::string(tool) + " requires an MSWP record: " + key.to_string()};
}

nlohmann::json textOrNull(const std::optional<std::string>& stored) {
    if (!stored) return nullptr;
    return fo4::text::windows1252_to_utf8(*stored);
}

Result<std::optional<std::string>> optionalText(const nlohmann::json& object, const char* name, const std::string& where) {
    const auto found = object.find(name);
    if (found == object.end() || found->is_null()) return std::optional<std::string>{};
    if (!found->is_string()) return std::unexpected(invalidSwap(where + " " + name + " must be a string or null"));
    auto stored = fo4::text::utf8_to_windows1252(found->get<std::string>());
    if (!stored) return std::unexpected(invalidSwap(where + " " + name + " must be valid UTF-8 representable in Windows-1252"));
    if (stored->find('\0') != std::string::npos) return std::unexpected(invalidSwap(where + " " + name + " must not contain a NUL byte"));
    return std::optional<std::string>{std::move(*stored)};
}

Result<fo4::forms::MaterialSwapContents> contentsFromJson(const nlohmann::json& argument) {
    nlohmann::json parsed = argument;
    if (parsed.is_string()) parsed = nlohmann::json::parse(parsed.get<std::string>(), nullptr, false);
    if (!parsed.is_object()) return std::unexpected(invalidSwap("swap must be an object with treeFolder and substitutions"));

    fo4::forms::MaterialSwapContents contents;
    auto folder = optionalText(parsed, "treeFolder", "The");
    if (!folder) return std::unexpected(folder.error());
    if (*folder && !(*folder)->empty()) contents.tree_folder = std::move(**folder);

    const auto list = parsed.find("substitutions");
    if (list != parsed.end() && !list->is_null()) {
        if (!list->is_array()) return std::unexpected(invalidSwap("substitutions must be an array"));
        if (list->size() > fo4::forms::k_max_material_substitutions) {
            return std::unexpected(invalidSwap("An MSWP record holds at most 4096 substitutions"));
        }
        for (std::size_t index = 0; index < list->size(); ++index) {
            const auto& item = (*list)[index];
            const auto where = "Substitution " + std::to_string(index + 1);
            if (!item.is_object()) return std::unexpected(invalidSwap(where + " must be an object"));
            auto original = optionalText(item, "original", where);
            if (!original) return std::unexpected(original.error());
            if (!*original || (*original)->empty()) return std::unexpected(invalidSwap(where + " needs a non-empty original"));
            auto replacement = optionalText(item, "replacement", where);
            if (!replacement) return std::unexpected(replacement.error());
            auto subFolder = optionalText(item, "folder", where);
            if (!subFolder) return std::unexpected(subFolder.error());
            std::optional<float> remap;
            if (const auto found = item.find("colorRemappingIndex"); found != item.end() && !found->is_null()) {
                if (!found->is_number()) return std::unexpected(invalidSwap(where + " colorRemappingIndex must be a number or null"));
                const auto value = found->get<double>();
                if (!std::isfinite(value) || std::fabs(value) > 3.4028234663852886e+38) {
                    return std::unexpected(invalidSwap(where + " colorRemappingIndex must be a finite 32-bit float"));
                }
                remap = static_cast<float>(value);
            }
            contents.substitutions.push_back(fo4::forms::MaterialSwapEntry{
                std::move(**original), std::move(*replacement), std::move(*subFolder), remap});
        }
    }
    return contents;
}

Error swapWriteError(fo4::forms::MaterialSwapWrite status, const std::string& key) {
    using Write = fo4::forms::MaterialSwapWrite;
    switch (status) {
        case Write::written: break;
        case Write::record_missing: return Error{"RecordNotFound", "Record is not present: " + key};
        case Write::unsupported_record: return Error{"WrongRecordType", "set_material_swap requires an MSWP record: " + key};
        case Write::too_many_substitutions: return invalidSwap("An MSWP record holds at most 4096 substitutions");
        case Write::invalid_path: return invalidSwap("Every original needs a path, and no path may contain a NUL byte");
        case Write::duplicate_original:
            return Error{"MaterialSwapDuplicate", "Two substitutions swap the same original material; each original may appear once"};
        case Write::invalid_color_remap: return invalidSwap("A colour remapping index must be a finite number");
        case Write::unexpected_layout:
            return Error{"MaterialSwapLayout", "The substitutions of " + key + " are not in the expected BNAM, SNAM, FNAM, CNAM layout"};
    }
    return Error{"MaterialSwapWriteFailed", "The material swap could not be written to " + key};
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::getMaterialSwap(const nlohmann::json& arguments) const {
    const auto key = support::formKeyArgument(support::stringArgument(arguments, 1));
    if (!key) return std::unexpected(key.error());

    OpLock lock(*this, OpLock::Mode::Read);
    const auto version = versionPlugin(support::stringArgument(arguments, 0), *key);
    if (!version) return std::unexpected(version.error());
    const auto* record = fo4::find_record(**version, *key);
    if (const auto error = wrongSwapType(*record, *key, "get_material_swap")) return std::unexpected(*error);
    try {
        const auto read = fo4::forms::read_material_swap(*record);
        if (!read) {
            return std::unexpected(Error{"MaterialSwapLayout",
                                         "The substitutions of " + key->to_string() + " are not in the expected BNAM, SNAM, FNAM, CNAM layout"});
        }
        nlohmann::json substitutions = nlohmann::json::array();
        for (const auto& entry : read->substitutions) {
            substitutions.push_back({
                {"original", fo4::text::windows1252_to_utf8(entry.original)},
                {"replacement", textOrNull(entry.replacement)},
                {"folder", textOrNull(entry.folder)},
                {"colorRemappingIndex", entry.color_remapping_index ? nlohmann::json(*entry.color_remapping_index) : nlohmann::json(nullptr)},
            });
        }
        return nlohmann::json{{"formKey", key->to_string()}, {"treeFolder", textOrNull(read->tree_folder)},
                              {"substitutions", std::move(substitutions)}};
    } catch (const std::exception& error) {
        return std::unexpected(Error{"MaterialSwapReadFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::setMaterialSwap(const nlohmann::json& arguments) {
    const auto pluginName = support::stringArgument(arguments, 0);
    const auto key = support::formKeyArgument(support::stringArgument(arguments, 1));
    if (!key) return std::unexpected(key.error());
    const auto contents = contentsFromJson(support::argumentAt(arguments, 2));
    if (!contents) return std::unexpected(contents.error());
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});

    OpLock lock(*this, OpLock::Mode::Write, {pluginName});
    auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    if (const auto guard = writeGuard(*loaded)) return std::unexpected(*guard);
    const auto* record = fo4::find_record(loaded->plugin, *key);
    if (record == nullptr) return std::unexpected(Error{"RecordNotFound", "Record is not present: " + key->to_string()});
    if (const auto error = wrongSwapType(*record, *key, "set_material_swap")) return std::unexpected(*error);

    try {
        auto mutated = loaded->plugin;
        const auto status = fo4::forms::set_material_swap(mutated, *key, *contents);
        if (status != fo4::forms::MaterialSwapWrite::written) return std::unexpected(swapWriteError(status, key->to_string()));
        stagePluginMutationLocked(*loaded, std::move(mutated));
    } catch (const std::exception& error) {
        return std::unexpected(Error{"MaterialSwapWriteFailed", error.what()});
    }
    return nlohmann::json("Set " + std::to_string(contents->substitutions.size()) + " material substitution(s) on " +
                          key->to_string() + " in " + pluginName + ". Call save_plugin to persist.");
}

}  // namespace fo4ide::plugin
