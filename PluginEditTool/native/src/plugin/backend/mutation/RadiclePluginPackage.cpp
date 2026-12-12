#include "../../common/RadiclePluginSupport.hpp"
#include "../quest/RadiclePluginFragmentSupport.hpp"

#include <fo4/environment/package_procedure.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <utility>

namespace fo4ide::plugin {

namespace {

std::string packageTreeFailure(fo4::env::PackageTreeMutationStatus status) {
    switch (status) {
        case fo4::env::PackageTreeMutationStatus::updated:
        case fo4::env::PackageTreeMutationStatus::unchanged:
            return {};
        default:
            return fo4::env::package_tree_mutation_status_message(status);
    }
}

std::optional<fo4::FormKey> formKeyArgument(const std::string& text) {
    if (text.empty()) return std::nullopt;
    try {
        return fo4::FormKey::parse(text);
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::addPackageProcedure(const nlohmann::json& arguments) {
    const auto pluginName = support::stringArgument(arguments, 0);
    const auto formKeyText = support::stringArgument(arguments, 1);
    const auto parentIndex = support::integerArgument<std::uint32_t>(arguments, 2);
    const auto procedure = support::stringArgument(arguments, 3);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    if (formKeyText.empty()) return std::unexpected(Error{"FormKeyMissing", "Record FormKey is empty"});
    if (!parentIndex) return std::unexpected(Error{"ParentIndexMissing", "Parent node index is required"});
    if (procedure.empty()) return std::unexpected(Error{"InvalidProcedure", "Procedure name is empty"});
    const auto key = formKeyArgument(formKeyText);
    if (!key) return std::unexpected(Error{"InvalidFormKey", "Record FormKey is invalid"});

    OpLock lock(*this, OpLock::Mode::Write, {pluginName});
    auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    }
    if (!isEditable(*loaded)) {
        return std::unexpected(Error{"PluginReadOnly", "Refusing to edit protected or game-Data plugin: " + loaded->name});
    }
    if (!fileUnchangedSinceLoad(*loaded)) {
        return std::unexpected(Error{"PluginChangedOnDisk",
                                     "Plugin was modified on disk after it was loaded; reload it before writing: " +
                                         loaded->path.string()});
    }

    std::size_t added = 0;
    try {
        auto mutated = loaded->plugin;
        fo4::assign_record_form_keys(mutated);
        const auto status = fo4::env::add_package_procedure_node(mutated, *key, *parentIndex, procedure, &added);
        if (const auto failure = packageTreeFailure(status); !failure.empty()) {
            return std::unexpected(Error{"PackageWriteFailed", failure});
        }
        stagePluginMutationLocked(*loaded, std::move(mutated));
    } catch (const std::exception& error) {
        return std::unexpected(Error{"PackageWriteFailed", error.what()});
    }
    return nlohmann::json("Added procedure '" + procedure + "' at node " + std::to_string(added) + " of " +
                          formKeyText + " in " + pluginName + ". SavePlugin to persist.");
}

Result<nlohmann::json> RadiclePluginBackend::removePackageProcedure(const nlohmann::json& arguments) {
    const auto pluginName = support::stringArgument(arguments, 0);
    const auto formKeyText = support::stringArgument(arguments, 1);
    const auto nodeIndex = support::integerArgument<std::uint32_t>(arguments, 2);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    if (formKeyText.empty()) return std::unexpected(Error{"FormKeyMissing", "Record FormKey is empty"});
    if (!nodeIndex) return std::unexpected(Error{"NodeIndexMissing", "Node index is required"});
    const auto key = formKeyArgument(formKeyText);
    if (!key) return std::unexpected(Error{"InvalidFormKey", "Record FormKey is invalid"});

    OpLock lock(*this, OpLock::Mode::Write, {pluginName});
    auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    }
    if (!isEditable(*loaded)) {
        return std::unexpected(Error{"PluginReadOnly", "Refusing to edit protected or game-Data plugin: " + loaded->name});
    }
    if (!fileUnchangedSinceLoad(*loaded)) {
        return std::unexpected(Error{"PluginChangedOnDisk",
                                     "Plugin was modified on disk after it was loaded; reload it before writing: " +
                                         loaded->path.string()});
    }

    try {
        auto mutated = loaded->plugin;
        fo4::assign_record_form_keys(mutated);
        const auto status = fo4::env::remove_package_procedure_node(mutated, *key, *nodeIndex);
        if (const auto failure = packageTreeFailure(status); !failure.empty()) {
            return std::unexpected(Error{"PackageWriteFailed", failure});
        }
        stagePluginMutationLocked(*loaded, std::move(mutated));
    } catch (const std::exception& error) {
        return std::unexpected(Error{"PackageWriteFailed", error.what()});
    }
    return nlohmann::json("Removed procedure node " + std::to_string(*nodeIndex) + " from " + formKeyText +
                          " in " + pluginName + ". SavePlugin to persist.");
}

Result<nlohmann::json> RadiclePluginBackend::getPackageFragments(const nlohmann::json& arguments) const {
    const auto pluginName = support::stringArgument(arguments, 0);
    const auto formKeyText = support::stringArgument(arguments, 1);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    const auto key = formKeyArgument(formKeyText);
    if (!key) return std::unexpected(Error{"InvalidFormKey", "Record FormKey is invalid"});

    OpLock lock(*this, OpLock::Mode::Read);
    const auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    const auto* record = fo4::find_record(loaded->plugin, *key);
    if (record == nullptr) {
        return std::unexpected(Error{"RecordNotFound", "Record is not present in " + pluginName + ": " + formKeyText});
    }
    if (record->header.signature != fo4::sig_pack) {
        return std::unexpected(Error{"RecordTypeMismatch", "GetPackageFragments requires a PACK record"});
    }
    nlohmann::json out{{"fragments", nlohmann::json::array()}};
    const auto read = fragmentread::read_pack_fragments(*record);
    if (!read) return out;
    if (!read->script_name.empty()) out["script"] = read->script_name;
    for (const auto& fragment : read->fragments) {
        const int event = fragment.flag == 0x01 ? 0 : fragment.flag == 0x02 ? 1 : 2;
        out["fragments"].push_back({{"event", event}, {"script", fragment.script}, {"function", fragment.function}});
    }
    return out;
}

Result<nlohmann::json> RadiclePluginBackend::getPackageProcedure(const nlohmann::json& arguments) const {
    const auto pluginName = support::stringArgument(arguments, 0);
    const auto formKeyText = support::stringArgument(arguments, 1);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    const auto key = formKeyArgument(formKeyText);
    if (!key) return std::unexpected(Error{"InvalidFormKey", "Record FormKey is invalid"});

    OpLock lock(*this, OpLock::Mode::Read);
    const auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    const auto* record = fo4::find_record(loaded->plugin, *key);
    if (record == nullptr) {
        return std::unexpected(Error{"RecordNotFound", "Record is not present in " + pluginName + ": " + formKeyText});
    }
    if (record->header.signature != fo4::sig_pack) {
        return std::unexpected(Error{"RecordTypeMismatch", "GetPackageProcedure requires a PACK record"});
    }
    try {
        const auto tree = fo4::env::decode_package_procedure(*record);
        auto nodes = nlohmann::json::array();
        for (std::size_t i = 0; i < tree.nodes.size(); ++i) {
            const auto& node = tree.nodes[i];
            nlohmann::json row{
                {"index", i},
                {"container", node.kind == fo4::env::PackageProcedureKind::container},
                {"branchType", static_cast<int>(node.branch_type)},
                {"name", node.name},
                {"conditionCount", node.condition_count},
                {"children", node.children},
            };
            if (node.flags) row["flags"] = *node.flags;
            if (node.leaf_flags) row["leafFlags"] = *node.leaf_flags;
            nodes.push_back(std::move(row));
        }
        nlohmann::json out{{"decoded", tree.decoded}, {"version", tree.version}, {"nodes", std::move(nodes)}};
        if (tree.template_package) out["template"] = tree.template_package->to_string();
        return out;
    } catch (const std::exception& error) {
        return std::unexpected(Error{"GetPackageProcedureFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
