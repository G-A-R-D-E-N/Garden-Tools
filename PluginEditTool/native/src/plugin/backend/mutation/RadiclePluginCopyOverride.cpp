#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <cstdint>
#include <exception>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

#include "../../common/RadiclePluginSupport.hpp"
#include "../../journal/RadiclePluginJournalSession.hpp"

namespace fo4ide::plugin {

using support::editorId;
using support::joinNames;

namespace {

bool optionalBoolArgument(const nlohmann::json& args, std::size_t index, bool& value) {
    value = false;
    if (!args.is_array() || index >= args.size() || args[index].is_null()) return true;
    if (!args[index].is_boolean()) return false;
    value = args[index].get<bool>();
    return true;
}

constexpr std::uint32_t kCopyInitiallyDisabled = 0x00000800u;

constexpr std::array kInitiallyDisabledSignatures{
    fo4::Signature::from_string("REFR"), fo4::Signature::from_string("ACHR"),
    fo4::Signature::from_string("NAVM"), fo4::Signature::from_string("PARW"),
    fo4::Signature::from_string("PBAR"), fo4::Signature::from_string("PBEA"),
    fo4::Signature::from_string("PCON"), fo4::Signature::from_string("PFLA"),
    fo4::Signature::from_string("PGRE"), fo4::Signature::from_string("PHZD"),
    fo4::Signature::from_string("PMIS"),
};

bool supportsInitiallyDisabled(fo4::Signature signature) {
    return std::find(kInitiallyDisabledSignatures.begin(), kInitiallyDisabledSignatures.end(),
                     signature) != kInitiallyDisabledSignatures.end();
}

bool markCopyInitiallyDisabled(fo4::Plugin& plugin, const fo4::FormKey& key) {
    bool found = false;
    fo4::visit_records(plugin, [&](fo4::Record& record) {
        if (record.header.signature == fo4::sig_tes4 || record.form_key != key) return;
        record.header.flags = fo4::RecordFlags{record.header.flags.value() | kCopyInitiallyDisabled};
        record.original_range.clear();
        record.header.data_size = 0;
        record.uncompressed_size = 0;
        found = true;
    });
    if (found) plugin.original_range.clear();
    return found;
}

}

Result<nlohmann::json> RadiclePluginBackend::copyAsOverride(
    const nlohmann::json& arguments) {
    const auto sourceName = support::stringArgument(arguments, 0);
    const auto formKeyText = support::stringArgument(arguments, 1);
    const auto targetName = support::stringArgument(arguments, 2);

    if (sourceName.empty()) {
        return std::unexpected(Error{"SourcePluginMissing", "Source plugin name is empty"});
    }
    if (formKeyText.empty()) {
        return std::unexpected(Error{"FormKeyMissing", "Record FormKey is empty"});
    }
    if (targetName.empty()) {
        return std::unexpected(Error{"TargetPluginMissing", "Target plugin name is empty"});
    }

    OpLock lock(*this, OpLock::Mode::Write, {targetName, sourceName});
    return copyAsOverrideLocked(arguments, false);
}

Result<nlohmann::json> RadiclePluginBackend::copyAsOverrideLocked(
    const nlohmann::json& arguments, bool initiallyDisabled) {
    const auto sourceName = support::stringArgument(arguments, 0);
    const auto formKeyText = support::stringArgument(arguments, 1);
    const auto targetName = support::stringArgument(arguments, 2);
    bool overwrite = false;

    if (!support::tryBoolArgument(arguments, 3, overwrite)) {
        return std::unexpected(Error{"InvalidOverwriteFlag", "Overwrite flag must be boolean"});
    }
    bool allowLosing = false;
    if (!optionalBoolArgument(arguments, 4, allowLosing)) {
        return std::unexpected(Error{"InvalidAllowLosingFlag", "Allow-losing flag must be boolean"});
    }

    fo4::FormKey key;
    try {
        key = fo4::FormKey::parse(formKeyText);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }

    const auto* source = findPlugin(sourceName);
    if (source == nullptr) {
        return std::unexpected(Error{
            "SourcePluginNotLoaded",
            "Source plugin is not loaded: " + sourceName
        });
    }
    auto* target = findPlugin(targetName);
    if (target == nullptr) {
        return std::unexpected(Error{
            "TargetPluginNotLoaded",
            "Target plugin is not loaded yet: " + targetName
        });
    }
    if (!isEditable(*target)) {
        return std::unexpected(Error{
            "PluginReadOnly",
            "Refusing to write override into protected or game-Data plugin: " + target->name
        });
    }
    if (!fileUnchangedSinceLoad(*target)) {
        return std::unexpected(Error{
            "PluginChangedOnDisk",
            "Target plugin was modified on disk after it was loaded; reload it before writing: " +
                target->path.string()
        });
    }

    const auto* sourceRecord = fo4::find_record(source->plugin, key);
    if (sourceRecord == nullptr) {
        return std::unexpected(Error{
            "RecordNotFound",
            "Record is not present in " + sourceName + ": " + formKeyText
        });
    }
    if (initiallyDisabled && !supportsInitiallyDisabled(sourceRecord->header.signature)) {
        return std::unexpected(Error{
            "DisabledOverrideUnsupported",
            "Initially Disabled applies only to placed references and NAVM, not " +
                sourceRecord->header.signature.to_string() + ": " + formKeyText
        });
    }
    if (const auto* targetRecord = fo4::find_record(target->plugin, key);
        targetRecord != nullptr && targetRecord->header.signature != sourceRecord->header.signature) {
        return std::unexpected(Error{
            "RecordTypeCollision",
            "Record " + formKeyText + " is " + targetRecord->header.signature.to_string() + " in " +
                targetName + " but " + sourceRecord->header.signature.to_string() + " in " + sourceName +
                "; the override must keep the record type"
        });
    }
    if (!allowLosing) {
        const auto later = laterOverridesLocked(*target, key);
        if (!later.empty()) {
            return nlohmann::json(
                "LOSES: " + target->name + " loads before " + joinNames(later) +
                ", which also override " + formKeyText + ". The copied override will not win "
                "until " + target->name + " loads after them.");
        }
    }

    try {
        auto mutated = target->plugin;
        const auto status = fo4::copy_record_as_override(mutated, source->plugin, key, overwrite);
        switch (status) {
            case fo4::RecordCopyStatus::source_missing:
                return std::unexpected(Error{
                    "RecordNotFound",
                    "Record is not present in " + sourceName + ": " + formKeyText
                });
            case fo4::RecordCopyStatus::source_containment_unsupported:
                return std::unexpected(Error{
                    "RecordContainmentUnsupported",
                    "Cannot insert this record without reproducing its nested source GRUP hierarchy: " +
                        formKeyText
                });
            case fo4::RecordCopyStatus::already_exists:
                return nlohmann::json(
                    "EXISTS: " + targetName + " already contains " + formKeyText + ".");
            case fo4::RecordCopyStatus::inserted:
            case fo4::RecordCopyStatus::replaced:
                break;
        }

        if (initiallyDisabled && !markCopyInitiallyDisabled(mutated, key)) {
            return std::unexpected(Error{
                "RecordNotFound",
                "Copied override not found in " + targetName
            });
        }
        stagePluginMutationLocked(*target, std::move(mutated));

        return nlohmann::json(
            std::string(status == fo4::RecordCopyStatus::replaced ? "Replaced " : "Copied ") +
            formKeyText + " as override in " + targetName + ".");
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CopyOverrideFailed", error.what()});
    }
}

std::vector<std::string> RadiclePluginBackend::laterOverridesLocked(
    const LoadedPlugin& target,
    const fo4::FormKey& key) const {
    const auto targetIndex = static_cast<std::size_t>(&target - plugins_.data());
    std::vector<std::string> later;
    for (const auto& version : (*graph_).versions(key)) {
        if (version.load_order > targetIndex) later.emplace_back(version.plugin.filename());
    }
    return later;
}

}
