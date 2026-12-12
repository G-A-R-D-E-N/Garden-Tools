#include "../../common/RadiclePluginSupport.hpp"
#include "../../quest/RadiclePluginQuestInternal.hpp"
#include "../quest/RadiclePluginFragmentSupport.hpp"
#include "../../common/RadiclePluginReadJson.hpp"
#include "RadiclePluginSceneFields.hpp"

#include <fo4/environment/dialogue.hpp>
#include <fo4/forms/scene_read.hpp>
#include <fo4/plugin/info_responses.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/plugin/scene_writer.hpp>
#include <fo4/schema/condition_scopes.hpp>
#include <fo4/schema/ctda.hpp>
#include <fo4/core/signature.hpp>
#include <fo4/text/encoding.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4ide::plugin {

using namespace questinternal;

namespace {

constexpr auto k_scen = fo4::Signature::from_string("SCEN");
constexpr auto k_dial = fo4::Signature::from_string("DIAL");
constexpr auto k_info = fo4::Signature::from_string("INFO");
constexpr auto k_nam1 = fo4::Signature::from_string("NAM1");

fo4::Signature payloadSignature(std::string_view path) {
    static const auto rows = fo4::scene_action_payload_paths();
    for (const auto& row : rows) {
        if (row.path == path) return row.signature;
    }
    return fo4::Signature{};
}

using namespace readjson;

void putConditions(nlohmann::json& out, const char* key, const fo4::Plugin& plugin,
                   const std::optional<std::vector<fo4::CtdaCondition>>& conditions) {
    out[key] = conditionsJson(plugin, conditions ? std::span<const fo4::CtdaCondition>(*conditions)
                                                 : std::span<const fo4::CtdaCondition>());
    if (!conditions) out[std::string(key) + "Unreadable"] = true;
}

template <class T>
void putOptional(nlohmann::json& out, const char* key, const std::optional<T>& value) {
    if (value) out[key] = *value;
}

void putStages(nlohmann::json& out, const std::optional<fo4::forms::SceneQuestStages>& stages) {
    if (!stages) return;
    out["questStageOnStart"] = stages->on_start;
    out["questStageOnCompletion"] = stages->on_completion;
}

nlohmann::json phaseJson(const fo4::Plugin& plugin, std::size_t index, const fo4::forms::ScenePhaseRead& read,
                         const fo4::SceneVmadExtras* fragments) {
    nlohmann::json phase{{"index", index}};
    if (read.name != nullptr) putText(phase, "name", plugin, *read.name);
    putOptional(phase, "editorWidth", read.editor_width);
    putOptional(phase, "flags", read.flags);
    putStages(phase, read.quest_stages);
    putConditions(phase, "startConditions", plugin, read.start_conditions);
    putConditions(phase, "completionConditions", plugin, read.completion_conditions);
    if (fragments != nullptr) {
        for (const auto& fragment : fragments->phases) {
            if (fragment.index != index) continue;
            nlohmann::json binding{{"script", fragment.script}, {"function", fragment.function}};
            if (fragment.flag == 1) {
                phase["startFragment"] = std::move(binding);
            } else if (fragment.flag == 2) {
                phase["completionFragment"] = std::move(binding);
            }
        }
    }
    return phase;
}

nlohmann::json actorJson(std::size_t index, const fo4::forms::SceneActorRead& read) {
    return nlohmann::json{
        {"index", index},
        {"alias", read.alias},
        {"flags", read.flags},
        {"behaviorFlags", read.behavior_flags},
    };
}

struct TopicInfo {
    fo4::FormKey key;
    std::vector<std::pair<std::uint8_t, std::string>> responses;
};

std::optional<TopicInfo> infoOf(const fo4::Plugin& plugin, const fo4::Record& record) {
    TopicInfo out;
    out.key = record.form_key;
    for (const auto& response : fo4::read_info_responses(record)) {
        if (response.malformed) continue;
        std::string text;
        if (const auto* name = fo4::info_response_subrecord(record, response, k_nam1); name != nullptr) {
            if (plugin.header.tes4_flags.is_localized() && name->data.size() == 4) {
                const auto textId = readAt<std::uint32_t>(name->data, 0);
                if (textId != 0) text = "#" + std::to_string(textId);
            } else {
                text = cp1252Text(name->data);
            }
        }
        out.responses.emplace_back(response.number, std::move(text));
    }
    return out;
}

const fo4::Group* childGroupOf(const fo4::Plugin& plugin, const fo4::Group& parent, std::int32_t type,
                               std::uint32_t label) {
    (void)plugin;
    for (const auto& child : parent.children) {
        const auto* group = std::get_if<fo4::Group>(&child);
        if (group == nullptr) continue;
        if (group->header.group_type != type) continue;
        if (group->header.label_as_u32() != label) continue;
        return group;
    }
    return nullptr;
}

nlohmann::json topicJson(const fo4::Plugin& plugin, const fo4::Record& topic) {
    nlohmann::json out{{"formKey", topic.form_key.to_string()},
                       {"editorId", support::editorId(topic)},
                       {"infos", nlohmann::json::array()}};
    if (const auto* name = firstOf(topic, fo4::Signature::from_string("FULL")); name != nullptr) {
        putText(out, "name", plugin, *name);
    }
    std::uint32_t label = 0;
    try {
        label = fo4::encode_plugin_form_id(fo4::FormKey{topic.form_key}, fo4::plugin_form_id_context(plugin)).value();
    } catch (const std::exception&) {
        return out;
    }
    for (const auto& top : plugin.groups) {
        for (const auto& child : top.children) {
            const auto* parent = std::get_if<fo4::Group>(&child);
            if (parent == nullptr) continue;
            const auto* infos = childGroupOf(plugin, *parent, static_cast<std::int32_t>(fo4::GroupType::topic_children), label);
            if (infos == nullptr) continue;
            for (const auto& infoChild : infos->children) {
                const auto* info = std::get_if<fo4::Record>(&infoChild);
                if (info == nullptr || info->header.signature != k_info) continue;
                if (auto resolved = infoOf(plugin, *info)) {
                    nlohmann::json entry{{"formKey", resolved->key.to_string()},
                                         {"responses", nlohmann::json::array()}};
                    for (const auto& [number, text] : resolved->responses) {
                        entry["responses"].push_back({{"number", number}, {"text", text}});
                    }
                    out["infos"].push_back(std::move(entry));
                }
            }
            return out;
        }
    }
    return out;
}

std::vector<fo4::FormKey> actionTopicKeys(const fo4::Plugin& plugin, const std::vector<std::uint32_t>& links) {
    std::vector<fo4::FormKey> keys;
    for (const auto raw : links) {
        try {
            keys.push_back(fo4::resolve_plugin_link(fo4::RawFormId{raw}, fo4::plugin_form_id_context(plugin)));
        } catch (const std::exception&) {
            continue;
        }
    }
    return keys;
}

nlohmann::json actionJson(const fo4::Plugin& plugin, std::size_t index, const fo4::forms::SceneActionRead& read) {
    const auto type = read.type;
    nlohmann::json action{{"index", index},
                          {"type", type},
                          {"typeName", std::string{fo4::env::scene_action_type_name(type)}},
                          {"payload", nlohmann::json::object()}};
    if (read.name != nullptr) putText(action, "name", plugin, *read.name);
    putOptional(action, "actorAlias", read.actor_alias);
    putOptional(action, "actionIndex", read.action_index);
    putOptional(action, "flags", read.flags);
    putOptional(action, "startPhase", read.start_phase);
    putOptional(action, "endPhase", read.end_phase);
    auto& payload = action["payload"];
    auto putPayloadLink = [&](const char* key) {
        const auto* field = scenefields::payloadField(key);
        if (field == nullptr) return;
        const auto tag = payloadSignature(field->path);
        for (const auto& subrecord : read.payload_subrecords) {
            if (subrecord.signature != tag) continue;
            if (!sized(subrecord, 4)) continue;
            payload[key] = linkJson(plugin, rawLink(subrecord));
        }
    };
    const bool dialogue = type == 0;
    const bool playerDialogue = type == 3;
    const bool npcResponse = type == 5;
    const bool radio = type == 6;
    if (dialogue || radio) {
        putPayloadLink("topic");
        putPayloadLink("dialogueSubtype");
    }
    if (dialogue) putPayloadLink("animArchType");
    if (dialogue || playerDialogue || npcResponse) putPayloadLink("audioOutputOverride");
    if (type == 4) putPayloadLink("startSceneTopic");
    if (radio) putPayloadLink("playSound");
    if (playerDialogue || npcResponse) {
        putPayloadLink("playerPositiveResponse");
        putPayloadLink("playerNegativeResponse");
        putPayloadLink("playerNeutralResponse");
        putPayloadLink("playerQuestionResponse");
        putPayloadLink("playerPositiveDialogueSubtype");
        putPayloadLink("playerNegativeDialogueSubtype");
        putPayloadLink("playerNeutralDialogueSubtype");
        putPayloadLink("playerQuestionDialogueSubtype");
    }
    if (playerDialogue) {
        putPayloadLink("npcPositiveResponse");
        putPayloadLink("npcNegativeResponse");
        putPayloadLink("npcNeutralResponse");
        putPayloadLink("npcQuestionResponse");
        putPayloadLink("npcPositiveDialogueSubtype");
        putPayloadLink("npcNegativeDialogueSubtype");
        putPayloadLink("npcNeutralDialogueSubtype");
        putPayloadLink("npcQuestionDialogueSubtype");
    }
    const auto& decoded = read.payload;
    putOptional(payload, "cameraFovOnPlayerCamera", decoded.camera_fov);
    putOptional(payload, "cameraRateOfChange", decoded.camera_rate_of_change);
    putOptional(payload, "loopingMax", decoded.looping_max);
    putOptional(payload, "loopingMin", decoded.looping_min);
    putOptional(payload, "emotionType", decoded.emotion_type);
    putOptional(payload, "emotionValue", decoded.emotion_value);
    putOptional(payload, "dialogueTargetActor", decoded.dialogue_target_actor);
    putOptional(payload, "timerMax", decoded.timer_max);
    putOptional(payload, "timerMin", decoded.timer_min);
    putStages(payload, decoded.quest_stages);
    for (const auto value : decoded.headtracking) payload["headtracking"].push_back(value);
    for (const auto value : decoded.npc_headtracking) payload["npcHeadtracking"].push_back(value);
    for (const auto& entry : decoded.start_scenes) {
        nlohmann::json scene{{"scene", linkJson(plugin, entry.scene)}};
        if (entry.phase_index) scene["phaseIndex"] = *entry.phase_index;
        payload["startScenes"].push_back(std::move(scene));
    }
    for (const auto& key : actionTopicKeys(plugin, read.topic_links)) {
        const auto* topic = fo4::find_record(plugin, key);
        if (topic == nullptr || topic->header.signature != k_dial) continue;
        action["topics"].push_back(topicJson(plugin, *topic));
    }
    return action;
}

nlohmann::json sceneJson(const fo4::Plugin& plugin, const fo4::Record& record) {
    const auto read = fo4::forms::read_scene(record);
    if (!read) {
        return nlohmann::json{{"formKey", record.form_key.to_string()},
                              {"editorId", support::editorId(record)},
                              {"structureError", "the scene groups do not match the stored layout"}};
    }
    nlohmann::json out{{"formKey", record.form_key.to_string()},
                       {"editorId", support::editorId(record)},
                       {"phases", nlohmann::json::array()},
                       {"actors", nlohmann::json::array()},
                       {"actions", nlohmann::json::array()}};
    putOptional(out, "flags", read->flags);
    const auto sceneFragments = fragmentread::read_scene_fragments(record);
    const auto* fragments = sceneFragments ? &*sceneFragments : nullptr;
    for (std::size_t index = 0; index < read->phases.size(); ++index) {
        out["phases"].push_back(phaseJson(plugin, index, read->phases[index], fragments));
    }
    if (fragments != nullptr) {
        if (!fragments->script.name.empty()) out["fragmentScript"] = fragments->script.name;
        if (fragments->on_begin) {
            out["beginFragment"] = {{"script", fragments->on_begin->script}, {"function", fragments->on_begin->function}};
        }
        if (fragments->on_end) {
            out["endFragment"] = {{"script", fragments->on_end->script}, {"function", fragments->on_end->function}};
        }
    }
    for (std::size_t index = 0; index < read->actors.size(); ++index) {
        out["actors"].push_back(actorJson(index, read->actors[index]));
    }
    for (std::size_t index = 0; index < read->actions.size(); ++index) {
        out["actions"].push_back(actionJson(plugin, index, read->actions[index]));
    }
    if (read->parent_quest) out["parentQuest"] = linkJson(plugin, *read->parent_quest);
    if (read->template_scene) out["templateScene"] = linkJson(plugin, *read->template_scene);
    putOptional(out, "lastActionIndex", read->last_action_index);
    putOptional(out, "sceneIndex", read->scene_index);
    if (read->notes != nullptr) putText(out, "notes", plugin, *read->notes);
    putOptional(out, "cameraDistanceOverride", read->camera_distance_override);
    putOptional(out, "dialogueDistanceOverride", read->dialogue_distance_override);
    putOptional(out, "fovOverride", read->fov_override);
    const auto root = fo4::schema::read_root_conditions(record);
    if (root.ok) {
        out["conditions"] = conditionsJson(plugin, root.conditions);
    } else {
        out["conditionsUnreadable"] = true;
    }
    return out;
}

}

Result<nlohmann::json> RadiclePluginBackend::getScene(const nlohmann::json& arguments) const {
    const auto pluginName = questStringArg(arguments, 0);
    const auto recordText = questStringArg(arguments, 1);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    if (recordText.empty()) return std::unexpected(Error{"RecordMissing", "Record is empty"});

    OpLock lock(*this, OpLock::Mode::Read);
    const auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});

    auto scene = support::formKeyArgument(recordText);
    if (!scene) return std::unexpected(scene.error());
    const auto* record = fo4::find_record(loaded->plugin, *scene);
    if (record == nullptr) {
        return std::unexpected(Error{"RecordNotFound", "Record is not present in " + pluginName + ": " + recordText});
    }
    if (record->header.signature != k_scen) {
        return std::unexpected(Error{"RecordTypeMismatch", "GetScene requires a SCEN record"});
    }
    try {
        return sceneJson(loaded->plugin, *record);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"GetSceneFailed", error.what()});
    }
}

}
