#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include <algorithm>
#include <cstddef>
#include <exception>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../common/RadiclePluginSupport.hpp"

#include <fo4/environment/environment.hpp>
#include <fo4/environment/idle_tree.hpp>
#include <fo4/forms/npc_visual.hpp>
#include <fo4/plugin/mutation.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/plugin_core/record_edit.hpp>
#include <fo4/schema/formlink_lists.hpp>
#include <fo4/text/encoding.hpp>

namespace fo4ide::plugin {
namespace {

const fo4::Signature k_idle = fo4::Signature::from_string("IDLE");

bool emptyKey(const fo4::FormKey& key) { return key.owner().empty() && key.local().value() == 0; }

nlohmann::json keyOrNull(const fo4::FormKey& key) {
    if (emptyKey(key)) return nullptr;
    return key.to_string();
}

Result<fo4::FormKey> optionalKey(const nlohmann::json& arguments, std::size_t index) {
    const auto text = support::stringArgument(arguments, index);
    if (text.empty()) return fo4::FormKey{};
    return support::formKeyArgument(text);
}

std::string pluginName(const fo4::env::Environment& environment, std::size_t index) {
    return std::string(environment.plugin(index).key.filename());
}

nlohmann::json nodeJson(const fo4::env::Environment& environment, const std::vector<fo4::env::IdleNode>& nodes,
                        const fo4::env::IdleNode& node) {
    nlohmann::json children = nlohmann::json::array();
    for (const auto index : fo4::env::idle_children(nodes, node.form_key)) children.push_back(nodes[index].form_key.to_string());
    return {
        {"formKey", node.form_key.to_string()},
        {"type", node.signature.to_string()},
        {"editorId", fo4::text::windows1252_to_utf8(node.editor_id)},
        {"plugin", pluginName(environment, node.plugin)},
        {"parent", keyOrNull(node.parent)},
        {"previous", keyOrNull(node.previous)},
        {"behaviorGraph", fo4::text::windows1252_to_utf8(node.behavior_graph)},
        {"animationEvent", fo4::text::windows1252_to_utf8(node.animation_event)},
        {"animationFile", fo4::text::windows1252_to_utf8(node.animation_file)},
        {"loopMin", node.loop_min},
        {"loopMax", node.loop_max},
        {"flags", node.flags},
        {"replayDelay", node.replay_delay},
        {"conditions", node.conditions},
        {"malformed", node.malformed},
        {"children", std::move(children)},
    };
}

Error moveError(fo4::env::IdleMoveStatus status, const std::string& idle) {
    using Status = fo4::env::IdleMoveStatus;
    switch (status) {
        case Status::idle_missing:
            return Error{"IdleNotFound", "No loaded IDLE record is " + idle};
        case Status::parent_missing:
            return Error{"IdleParentNotFound", "The new parent must be a loaded IDLE or AACT record, or empty for the top level"};
        case Status::previous_not_sibling:
            return Error{"IdlePreviousNotSibling", "The idle to place after must be another child of the new parent"};
        case Status::would_cycle:
            return Error{"IdleMoveCycle", "An idle cannot be moved under itself or one of its own children"};
        case Status::planned:
        case Status::unchanged:
            break;
    }
    return Error{"IdleMoveFailed", "The idle could not be moved: " + idle};
}

void ensureMaster(fo4::Plugin& plugin, const fo4::env::Environment& environment, const fo4::FormKey& target) {
    if (emptyKey(target) || target.owner() == plugin.key || fo4::detail::has_master(plugin, target.owner())) return;
    auto kind = target.owner().looks_light() ? fo4::PluginKind::light : fo4::PluginKind::full;
    if (const auto index = environment.find_plugin(target.owner().filename())) {
        const auto& owner = environment.plugin(*index);
        kind = fo4::classify_plugin_kind(owner.header.tes4_flags, owner.key);
    }
    std::vector<fo4::MasterDescriptor> masters;
    masters.reserve(plugin.header.masters.size() + 1);
    for (const auto& master : plugin.header.masters) masters.push_back({master.key, master.kind});
    masters.push_back({target.owner(), kind});
    plugin = fo4::remap_plugin_masters(std::move(plugin), std::move(masters));
}

const fo4::Signature k_race = fo4::Signature::from_string("RACE");

nlohmann::json skeletonEntry(const fo4::Record& race, bool female) {
    const auto model = fo4::forms::race_skeleton_model(race, female);
    return model ? nlohmann::json(fo4::forms::npc_visual_hkx_entry(*model)) : nlohmann::json(nullptr);
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::getIdleTree(const nlohmann::json&) const {
    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto environment = borrowedEnvironment();
        const auto nodes = fo4::env::idle_nodes(*environment);
        std::set<fo4::FormKey> known;
        for (const auto& node : nodes) known.insert(node.form_key);
        nlohmann::json list = nlohmann::json::array();
        std::vector<fo4::FormKey> rootKeys;
        for (const auto& node : nodes) {
            list.push_back(nodeJson(*environment, nodes, node));
            if (node.signature != k_idle) rootKeys.push_back(node.form_key);
        }
        for (const auto index : fo4::env::idle_children(nodes, fo4::FormKey{})) rootKeys.push_back(nodes[index].form_key);
        for (const auto& node : nodes) {
            if (node.signature == k_idle && !emptyKey(node.parent) && !known.contains(node.parent)) rootKeys.push_back(node.form_key);
        }
        std::set<fo4::FormKey> reached;
        const auto reach = [&](const fo4::FormKey& start) {
            std::vector<fo4::FormKey> pending{start};
            while (!pending.empty()) {
                const auto key = pending.back();
                pending.pop_back();
                if (!reached.insert(key).second) continue;
                for (const auto index : fo4::env::idle_children(nodes, key)) pending.push_back(nodes[index].form_key);
            }
        };
        for (const auto& key : rootKeys) reach(key);
        for (const auto& node : nodes) {
            if (reached.contains(node.form_key)) continue;
            rootKeys.push_back(node.form_key);
            reach(node.form_key);
        }
        nlohmann::json roots = nlohmann::json::array();
        for (const auto& key : rootKeys) roots.push_back(key.to_string());
        return nlohmann::json(nlohmann::json{{"nodes", std::move(list)}, {"roots", std::move(roots)}}.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"IdleTreeReadFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::moveIdle(const nlohmann::json& arguments) {
    const auto pluginText = support::stringArgument(arguments, 0);
    const auto idle = support::formKeyArgument(support::stringArgument(arguments, 1));
    if (!idle) return std::unexpected(idle.error());
    const auto parent = optionalKey(arguments, 2);
    if (!parent) return std::unexpected(parent.error());
    const auto previous = optionalKey(arguments, 3);
    if (!previous) return std::unexpected(previous.error());
    if (pluginText.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});

    OpLock lock(*this, OpLock::Mode::Write, {pluginText});
    auto* loaded = findPlugin(pluginText);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginText});
    if (const auto guard = writeGuard(*loaded)) return std::unexpected(*guard);

    try {
        auto environment = borrowedEnvironment();
        const auto nodes = fo4::env::idle_nodes(*environment);
        const auto plan = fo4::env::plan_idle_move(nodes, *idle, *parent, *previous);
        if (plan.status == fo4::env::IdleMoveStatus::unchanged) {
            return nlohmann::json(nlohmann::json{{"moved", idle->to_string()}, {"changed", nlohmann::json::array()},
                                                 {"overridesCreated", nlohmann::json::array()}}.dump());
        }
        if (plan.status != fo4::env::IdleMoveStatus::planned) return std::unexpected(moveError(plan.status, idle->to_string()));

        const auto target = environment->find_plugin(loaded->plugin.key.filename());
        std::unordered_map<fo4::FormKey, const fo4::env::IdleNode*> byKey;
        for (const auto& node : nodes) byKey.emplace(node.form_key, &node);
        for (const auto& change : plan.changes) {
            const auto* node = byKey.at(change.idle);
            if (node->malformed) {
                return std::unexpected(Error{"IdleMalformed", "The parent and sibling links of " + change.idle.to_string() +
                                                                  " (" + node->editor_id + ") could not be read"});
            }
            if (target && node->plugin > *target) {
                return std::unexpected(Error{
                    "IdleOverrideLoses", pluginName(*environment, node->plugin) + " loads after " + pluginText +
                                             " and also changes " + change.idle.to_string() +
                                             ", so an edit here would not win"});
            }
            for (const auto& link : {change.parent, change.previous}) {
                if (emptyKey(link) || link.owner() == loaded->plugin.key) continue;
                const auto owner = environment->find_plugin(link.owner().filename());
                if (target && owner && *owner > *target) {
                    return std::unexpected(Error{
                        "IdleLinkLoadsLater", pluginName(*environment, *owner) + " loads after " + pluginText + ", so " +
                                                  pluginText + " cannot link " + change.idle.to_string() + " to " +
                                                  link.to_string() + " without a master that loads after it"});
                }
            }
        }

        const auto parentField = fo4::schema::formlink_field_descriptor("IDLE\\Parent");
        const auto previousField = fo4::schema::formlink_field_descriptor("IDLE\\Previous");
        if (!parentField || !previousField) {
            return std::unexpected(Error{"IdleSchemaMissing", "The IDLE parent and previous fields are not in the schema"});
        }

        auto mutated = loaded->plugin;
        nlohmann::json created = nlohmann::json::array();
        for (const auto& change : plan.changes) {
            if (fo4::find_record(mutated, change.idle) != nullptr) continue;
            const auto* winner = environment->winner(change.idle);
            if (winner == nullptr) return std::unexpected(moveError(fo4::env::IdleMoveStatus::idle_missing, change.idle.to_string()));
            const auto status =
                fo4::copy_record_as_override(mutated, environment->plugin(winner->plugin), change.idle, false);
            if (status != fo4::RecordCopyStatus::inserted && status != fo4::RecordCopyStatus::replaced) {
                return std::unexpected(Error{"IdleOverrideFailed",
                                             "Could not copy " + change.idle.to_string() + " into " + pluginText});
            }
            created.push_back(change.idle.to_string());
        }
        nlohmann::json changed = nlohmann::json::array();
        for (const auto& change : plan.changes) {
            ensureMaster(mutated, *environment, change.parent);
            ensureMaster(mutated, *environment, change.previous);
            for (const auto& [field, value] : {std::pair{&*parentField, &change.parent}, std::pair{&*previousField, &change.previous}}) {
                const auto status = fo4::set_record_formlink_field(mutated, change.idle, *field, 0, *value);
                if (status != fo4::FormLinkFieldMutationStatus::updated && status != fo4::FormLinkFieldMutationStatus::unchanged) {
                    return std::unexpected(Error{"IdleLinkWriteFailed", "Could not write the ANAM links of " + change.idle.to_string()});
                }
            }
            changed.push_back({{"formKey", change.idle.to_string()},
                               {"editorId", fo4::text::windows1252_to_utf8(byKey.at(change.idle)->editor_id)},
                               {"parent", keyOrNull(change.parent)},
                               {"previous", keyOrNull(change.previous)}});
        }
        environment.reset();
        stagePluginMutationLocked(*loaded, std::move(mutated));
        return nlohmann::json(nlohmann::json{{"moved", idle->to_string()}, {"changed", std::move(changed)},
                                             {"overridesCreated", std::move(created)}}.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"IdleMoveFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::getRaceSkeletons(const nlohmann::json&) const {
    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto environment = borrowedEnvironment();
        nlohmann::json races = nlohmann::json::array();
        for (const auto* ref : environment->winners_of(k_race)) {
            if (ref == nullptr || ref->record == nullptr) continue;
            auto male = skeletonEntry(*ref->record, false);
            auto female = skeletonEntry(*ref->record, true);
            if (male.is_null() && female.is_null()) continue;
            const auto meta = environment->metadata(*ref);
            races.push_back({{"formKey", meta.form_key.to_string()},
                             {"editorId", fo4::text::windows1252_to_utf8(std::string(meta.editor_id.value_or(std::string_view{})))},
                             {"male", std::move(male)},
                             {"female", std::move(female)}});
        }
        std::sort(races.begin(), races.end(), [](const nlohmann::json& a, const nlohmann::json& b) {
            return a.at("editorId").get<std::string>() < b.at("editorId").get<std::string>();
        });
        return nlohmann::json(nlohmann::json{{"races", std::move(races)}}.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"RaceSkeletonReadFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
