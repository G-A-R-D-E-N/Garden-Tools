#include "../../common/RadiclePluginSupport.hpp"
#include "../../quest/RadiclePluginQuestInternal.hpp"
#include "../quest/RadiclePluginFragmentSupport.hpp"
#include "../../common/RadiclePluginReadJson.hpp"

#include <fo4/forms/dialogue_read.hpp>
#include <fo4/plugin/info_responses.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/schema/ctda.hpp>
#include <fo4/core/signature.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4ide::plugin {

using namespace questinternal;

namespace {

constexpr auto k_nam1 = fo4::Signature::from_string("NAM1");
constexpr auto k_nam2 = fo4::Signature::from_string("NAM2");

using namespace readjson;

nlohmann::json responsesOf(const fo4::Plugin& plugin, const fo4::Record& info) {
    nlohmann::json responses = nlohmann::json::array();
    for (const auto& response : fo4::read_info_responses(info)) {
        if (response.malformed) continue;
        nlohmann::json row{
            {"emotion", linkJson(plugin, response.emotion)},
            {"number", response.number},
            {"sound", linkJson(plugin, response.sound)},
            {"interruptPercent", response.interrupt_percent},
            {"cameraTargetAlias", response.camera_target_alias},
            {"cameraLocationAlias", response.camera_location_alias},
        };
        if (const auto* text = fo4::info_response_subrecord(info, response, k_nam1); text != nullptr) {
            putText(row, "text", plugin, text->data);
        }
        if (const auto* notes = fo4::info_response_subrecord(info, response, k_nam2); notes != nullptr) {
            putText(row, "scriptNotes", plugin, notes->data);
        }
        responses.push_back(std::move(row));
    }
    return responses;
}

nlohmann::json fragmentsOf(const fo4::Record& info) {
    nlohmann::json fragments = nlohmann::json::array();
    const auto extras = fragmentread::read_info_fragments(info);
    if (!extras) return fragments;
    unsigned bit = 0;
    for (const auto& fragment : extras->fragments) {
        while (bit < 2 && (extras->flags & (1u << bit)) == 0) ++bit;
        if (bit >= 2) break;
        fragments.push_back({{"index", bit},
                             {"script", fragment.script},
                             {"function", fragment.function}});
        ++bit;
    }
    return fragments;
}

nlohmann::json parentStageJson(const std::optional<std::uint16_t>& stage) {
    return stage ? nlohmann::json(*stage) : nlohmann::json(nullptr);
}

const std::vector<std::byte>& payloadOf(const fo4::Subrecord* subrecord) {
    static const std::vector<std::byte> empty;
    return subrecord != nullptr ? subrecord->data : empty;
}

nlohmann::json infoJson(const fo4::Plugin& plugin, const fo4::forms::DialogueInfoRead& read) {
    const auto& info = *read.record;
    auto row = nlohmann::json{
        {"formKey", info.form_key.to_string()},
        {"flags", read.flags},
        {"resetHours", read.reset_hours},
        {"resetTimeEncoded", read.reset_time_encoded},
        {"previous", linkJson(plugin, read.previous)},
        {"responses", responsesOf(plugin, info)},
        {"conditions", conditionsJson(plugin, fo4::read_ctda_conditions(info))},
        {"fragments", fragmentsOf(info)},
    };
    if (read.parent_stages) {
        row["setStageOnBegin"] = parentStageJson(read.parent_stages->on_begin);
        row["setStageOnEnd"] = parentStageJson(read.parent_stages->on_end);
    }
    return row;
}

nlohmann::json branchJson(const fo4::Plugin& plugin, const fo4::forms::DialogueBranchRead& read) {
    return nlohmann::json{
        {"formKey", read.record->form_key.to_string()},
        {"editorId", support::editorId(*read.record)},
        {"category", read.category},
        {"flags", read.flags},
        {"topic", linkJson(plugin, read.topic)},
    };
}

nlohmann::json topicJson(const fo4::Plugin& plugin, const fo4::forms::DialogueTopicRead& read) {
    nlohmann::json topic{
        {"formKey", read.record->form_key.to_string()},
        {"editorId", support::editorId(*read.record)},
        {"priority", read.priority},
        {"branch", linkJson(plugin, read.branch)},
        {"keyword", linkJson(plugin, read.keyword)},
        {"topicFlags", read.topic_flags},
        {"category", read.category},
        {"subtype", read.subtype},
        {"subtypeName", cp1252Text(payloadOf(read.subtype_name))},
        {"infos", nlohmann::json::array()},
    };
    putText(topic, "name", plugin, payloadOf(read.name));
    for (const auto& info : read.infos) topic["infos"].push_back(infoJson(plugin, info));
    return topic;
}

nlohmann::json buildDialogue(const fo4::Plugin& plugin, const fo4::Record& quest) {
    const auto read = fo4::forms::read_quest_dialogue(plugin, quest);
    nlohmann::json branches = nlohmann::json::array();
    nlohmann::json topics = nlohmann::json::array();
    for (const auto& branch : read.branches) branches.push_back(branchJson(plugin, branch));
    for (const auto& topic : read.topics) topics.push_back(topicJson(plugin, topic));
    return nlohmann::json{{"branches", branches}, {"topics", topics}};
}

}

Result<nlohmann::json> RadiclePluginBackend::getDialogue(const nlohmann::json& arguments) const {
    const auto pluginName = questStringArg(arguments, 0);
    const auto recordText = questStringArg(arguments, 1);
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    if (recordText.empty()) return std::unexpected(Error{"RecordMissing", "Record is empty"});

    OpLock lock(*this, OpLock::Mode::Read);
    const auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});

    auto quest = support::formKeyArgument(recordText);
    if (!quest) return std::unexpected(quest.error());
    const auto* record = fo4::find_record(loaded->plugin, *quest);
    if (record == nullptr) {
        return std::unexpected(Error{"RecordNotFound", "Record is not present in " + pluginName + ": " + recordText});
    }
    if (record->header.signature != fo4::sig_qust) {
        return std::unexpected(Error{"RecordTypeMismatch", "GetDialogue requires a QUST record"});
    }
    try {
        return buildDialogue(loaded->plugin, *record);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"GetDialogueFailed", error.what()});
    }
}

}
