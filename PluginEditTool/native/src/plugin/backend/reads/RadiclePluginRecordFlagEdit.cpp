#include "../../common/RadiclePluginSupport.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <fo4/environment/cell_view.hpp>
#include <fo4/environment/placed.hpp>
#include <fo4/forms/record_flags.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/schema/flag_rows.hpp>

namespace fo4ide::plugin {

namespace {

constexpr std::uint32_t kDeletedBit = 5;
constexpr std::uint32_t kPersistentBit = 10;
constexpr std::uint32_t kPartialFormBit = 14;
constexpr std::uint32_t kCompressedBit = 18;

bool isStorageBit(std::uint32_t bit) {
    return bit == kPartialFormBit || bit == kCompressedBit;
}

bool isPlaced(const fo4::Record& record) {
    return fo4::is_placed_reference_signature(record.header.signature);
}

std::string baseSignatureOf(const fo4::env::Environment& env, const fo4::FormKey& key,
                            const std::string& pluginName) {
    try {
        const auto index = env.find_plugin(pluginName);
        const fo4::env::RecordRef* ref = nullptr;
        if (index) {
            for (const auto& version : env.versions(key)) {
                if (version.plugin == *index) ref = &version;
            }
        }
        if (ref == nullptr) ref = env.winner(key);
        if (ref == nullptr) return {};
        const auto data = fo4::env::decode_placed_reference(env, *ref);
        if (!data.base || data.base->owner().empty()) return {};
        const auto info = fo4::env::describe_base_object(env, *data.base);
        return info ? info->signature.to_string() : std::string{};
    } catch (const std::exception&) {
        return {};
    }
}

std::span<const fo4::schema::FlagRow> rowsFor(const fo4::Record& record, const std::string& baseSignature) {
    const auto signature = record.header.signature.to_string();
    return isPlaced(record) ? fo4::schema::placed_ref_flag_rows(signature, baseSignature)
                            : fo4::schema::record_header_flag_rows(signature);
}

bool rowsName(std::span<const fo4::schema::FlagRow> rows, std::uint32_t bit) {
    return std::any_of(rows.begin(), rows.end(), [bit](const auto& row) { return row.bit == bit; });
}

bool bitEditable(const fo4::Record& record, std::uint32_t bit) {
    return bit != kDeletedBit && !isStorageBit(bit) && !(isPlaced(record) && bit == kPersistentBit);
}

Result<std::vector<std::string>> formKeyList(const nlohmann::json& value) {
    std::vector<std::string> out;
    if (value.is_string()) {
        out.push_back(value.get<std::string>());
    } else if (value.is_array()) {
        for (const auto& item : value) {
            if (!item.is_string()) {
                return std::unexpected(Error{"InvalidFormKey", "FormKeys must be strings"});
            }
            out.push_back(item.get<std::string>());
        }
    } else {
        return std::unexpected(Error{"FormKeyMissing", "FormKeys must be a string or an array of strings"});
    }
    if (out.empty()) return std::unexpected(Error{"FormKeyMissing", "No FormKeys given"});
    return out;
}

}

Result<nlohmann::json> RadiclePluginBackend::getRecordFlags(const nlohmann::json& arguments) const {
    const auto name = support::stringArgument(arguments, 0);
    if (name.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    const auto key = support::formKeyArgument(support::stringArgument(arguments, 1));
    if (!key) return std::unexpected(key.error());

    OpLock lock(*this, OpLock::Mode::Read);
    const auto* loaded = findPlugin(name);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + name});
    }
    try {
        const auto* record = fo4::find_record(loaded->plugin, *key);
        if (record == nullptr) {
            return std::unexpected(Error{
                "RecordMissing",
                "Record " + key->to_string() + " is not in " + name
            });
        }
        std::string baseSignature;
        if (isPlaced(*record)) baseSignature = baseSignatureOf(*borrowedEnvironment(), *key, loaded->name);
        const auto flags = record->header.flags.value();
        nlohmann::json rows = nlohmann::json::array();
        for (const auto& row : rowsFor(*record, baseSignature)) {
            rows.push_back({
                {"bit", row.bit},
                {"name", row.name},
                {"set", ((flags >> row.bit) & 1u) != 0},
                {"editable", bitEditable(*record, row.bit)},
            });
        }
        return nlohmann::json(nlohmann::json{
            {"formKey", key->to_string()},
            {"signature", record->header.signature.to_string()},
            {"flags", flags},
            {"rows", std::move(rows)},
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"GetRecordFlagsFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::setRecordFlagBits(const nlohmann::json& arguments) {
    const auto name = support::stringArgument(arguments, 0);
    if (name.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    const auto keyTexts = formKeyList(support::argumentAt(arguments, 1));
    if (!keyTexts) return std::unexpected(keyTexts.error());
    const auto bit = support::integerArgument<std::uint32_t>(arguments, 2);
    if (!bit || *bit > 31) {
        return std::unexpected(Error{"InvalidRecordFlag", "Record flag bit must be an integer from 0 to 31"});
    }
    bool value = false;
    if (!support::tryBoolArgument(arguments, 3, value)) {
        return std::unexpected(Error{"InvalidRecordFlag", "Record flag value must be boolean"});
    }
    if (*bit == kDeletedBit) {
        return std::unexpected(Error{
            "RecordFlagsDeletedBit",
            "The deleted flag only follows delete and undelete operations; nothing was changed"
        });
    }

    if (isStorageBit(*bit)) {
        return std::unexpected(Error{
            "RecordFlagsStorageBit",
            "The compressed and partial form flags describe how a record is stored and are kept as they are; nothing was changed"
        });
    }

    std::set<std::string> unique;
    std::vector<fo4::FormKey> keys;
    for (const auto& text : *keyTexts) {
        const auto key = support::formKeyArgument(text);
        if (!key) return std::unexpected(key.error());
        if (unique.insert(key->to_string()).second) keys.push_back(*key);
    }

    OpLock lock(*this, OpLock::Mode::Write, {name});
    auto* loaded = findPlugin(name);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + name});
    }
    if (const auto guard = writeGuard(*loaded)) return std::unexpected(*guard);

    try {
        const std::uint32_t mask = 1u << *bit;
        std::vector<std::pair<std::string, std::string>> skipped;
        std::vector<fo4::FormKey> todo;
        for (const auto& key : keys) {
            const auto* record = fo4::find_record(loaded->plugin, key);
            if (record == nullptr) {
                skipped.emplace_back(key.to_string(), "not in " + name);
                continue;
            }
            if (!bitEditable(*record, *bit)) {
                return std::unexpected(Error{
                    "RecordFlagsPersistentBit",
                    "The persistent flag of " + key.to_string() +
                        " moves the reference between cell groups and is not set here; nothing was changed"
                });
            }
            std::string baseSignature;
            if (isPlaced(*record)) baseSignature = baseSignatureOf(*borrowedEnvironment(), key, loaded->name);
            if (!rowsName(rowsFor(*record, baseSignature), *bit)) {
                skipped.emplace_back(key.to_string(),
                                     "bit " + std::to_string(*bit) + " is not a named flag of " +
                                         record->header.signature.to_string());
                continue;
            }
            todo.push_back(key);
        }

        auto mutated = loaded->plugin;
        std::size_t changed = 0;
        std::size_t unchanged = 0;
        for (const auto& key : todo) {
            const auto* record = fo4::find_record(mutated, key);
            if (record == nullptr) continue;
            const auto flags = record->header.flags.value();
            const auto next = value ? (flags | mask) : (flags & ~mask);
            switch (fo4::set_record_flags(mutated, key, next)) {
                case fo4::RecordFlagStatus::changed: ++changed; break;
                case fo4::RecordFlagStatus::unchanged: ++unchanged; break;
                case fo4::RecordFlagStatus::record_missing:
                    skipped.emplace_back(key.to_string(), "not in " + name);
                    break;
                case fo4::RecordFlagStatus::header_record:
                    skipped.emplace_back(key.to_string(), "plugin header record");
                    break;
                case fo4::RecordFlagStatus::deleted_bit:
                    skipped.emplace_back(key.to_string(), "deleted flag only follows delete and undelete");
                    break;
                case fo4::RecordFlagStatus::target_cell_missing:
                    skipped.emplace_back(key.to_string(), "its cell is missing");
                    break;
            }
        }
        if (changed != 0) stagePluginMutationLocked(*loaded, std::move(mutated));

        nlohmann::json skippedJson = nlohmann::json::array();
        for (const auto& [formKey, reason] : skipped) {
            skippedJson.push_back({{"formKey", formKey}, {"reason", reason}});
        }
        auto message = std::string(value ? "Set" : "Cleared") + " bit " + std::to_string(*bit) + " on " +
                       std::to_string(changed) + " record(s) in " + name + "; " +
                       std::to_string(unchanged) + " already matched, " + std::to_string(skipped.size()) +
                       " skipped.";
        if (changed != 0) message += " SavePlugin to persist it.";
        return nlohmann::json(nlohmann::json{
            {"changed", changed},
            {"unchanged", unchanged},
            {"skipped", std::move(skippedJson)},
            {"message", std::move(message)},
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"SetRecordFlagBitsFailed", error.what()});
    }
}

}
