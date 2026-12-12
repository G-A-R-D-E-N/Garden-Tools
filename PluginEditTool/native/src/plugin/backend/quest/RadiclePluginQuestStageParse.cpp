#include <fo4ide/plugin/RadiclePluginBackend.hpp>
#include "../../common/RadiclePluginSupport.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <variant>
#include <vector>

#include "../../quest/RadiclePluginQuestInternal.hpp"
#include "../../common/RadiclePluginSupport.hpp"

namespace fo4ide::plugin::questinternal {

namespace {

bool knownStageKey(std::string_view key) {
    return key == "index" || key == "flags" || key == "logEntry" ||
           key == "logEntries" || key == "complete" || key == "fail" ||
           key == "startUp" || key == "flagNames" || key == "unknownFlagBits";
}

bool knownLogEntryKey(std::string_view key) {
    return key == "flags" || key == "note" || key == "logText" || key == "conditions" ||
           key == "logTextId" || key == "textMissing" || key == "conditionsUnreadable";
}

std::vector<std::byte> zstringBytes(std::string_view value) {
    std::vector<std::byte> data;
    data.reserve(value.size() + 1);
    for (const char ch : value) data.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    data.push_back(std::byte{0});
    return data;
}

}

Result<ParsedQuestStages> parseQuestStagesArgument(const nlohmann::json* stagesJson,
                                                   const fo4::Plugin& plugin,
                                                   const fo4::ConflictGraph& graph,
                                                   bool localized,
                                                   const std::optional<LocalizedQuestTables>& localizedTables,
                                                   const fo4::forms::QuestStages& previousStages) {
    ParsedQuestStages parsed;
    auto& stages = parsed.stages;
    auto& pendingConditions = parsed.pendingConditions;
    auto& conditionKeys = parsed.conditionKeys;
    auto& rawConditionsPresent = parsed.rawConditionsPresent;
    std::set<std::uint16_t> indexes;
    auto& textMissingLogs = parsed.textMissingLogs;

    for (const auto& element : *stagesJson) {
        if (!element.is_object()) {
            return std::unexpected(Error{
                "InvalidQuestStagePayload",
                "Every quest stage must be an object"
            });
        }
        if (const auto error = rejectUnknownKeys(element, knownStageKey, "quest stage")) {
            return std::unexpected(*error);
        }
        fo4::forms::QuestStage stage;
        pendingConditions.emplace_back();
        textMissingLogs.emplace_back();
        std::uint32_t index = 0;
        std::uint32_t flags = 0;
        if (!questUnsigned(element, "index", 0, index) ||
            index > std::numeric_limits<std::uint16_t>::max()) {
            return std::unexpected(Error{
                "InvalidQuestStagePayload",
                "stage index must be 0..65535"
            });
        }
        if (!questUnsigned(element, "flags", 0, flags) || flags > 255) {
            return std::unexpected(Error{
                "InvalidQuestStagePayload",
                "stage flags must be 0..255"
            });
        }
        const auto startUpField = element.find("startUp");
        if (startUpField != element.end() && !startUpField->is_null() &&
            !startUpField->is_boolean()) {
            return std::unexpected(Error{
                "InvalidQuestStagePayload",
                "startUp must be a boolean"
            });
        }
        stage.index = static_cast<std::uint16_t>(index);
        const bool hasRawFlags = element.contains("flags") && !element["flags"].is_null();
        const bool hasStartUp = startUpField != element.end() && startUpField->is_boolean();
        for (const auto& previous : previousStages.stages) {
            if (previous.index == stage.index) {
                stage.unknown = previous.unknown;
                if (hasStartUp && !hasRawFlags) flags = previous.flags;
                break;
            }
        }
        if (hasStartUp) {
            constexpr auto runOnStart = static_cast<std::uint32_t>(fo4::forms::QuestStageFlag::RunOnStart);
            flags = startUpField->get<bool>() ? (flags | runOnStart) : (flags & ~runOnStart);
        }
        stage.flags = static_cast<std::uint8_t>(flags);
        if (!indexes.insert(stage.index).second) {
            return std::unexpected(Error{
                "InvalidQuestStagePayload",
                "duplicate stage index " + std::to_string(stage.index)
            });
        }

        const auto completeField = element.find("complete");
        const auto failField = element.find("fail");
        if (completeField != element.end() && !completeField->is_null() &&
            !completeField->is_boolean()) {
            return std::unexpected(Error{
                "InvalidQuestStagePayload",
                "complete must be a boolean"
            });
        }
        if (failField != element.end() && !failField->is_null() &&
            !failField->is_boolean()) {
            return std::unexpected(Error{
                "InvalidQuestStagePayload",
                "fail must be a boolean"
            });
        }
        const bool hasComplete = completeField != element.end() &&
                                 completeField->is_boolean();
        const bool hasFail = failField != element.end() && failField->is_boolean();
        const bool hasLogEntries =
            element.contains("logEntries") && !element["logEntries"].is_null();
        const bool hasLogEntry =
            element.contains("logEntry") && !element["logEntry"].is_null();
        if (hasLogEntry && !element["logEntry"].is_string()) {
            return std::unexpected(Error{
                "InvalidQuestStagePayload",
                "logEntry must be a string"
            });
        }
        if (hasLogEntries && hasLogEntry) {
            return std::unexpected(Error{
                "InvalidQuestStagePayload",
                "a stage may set logEntry or logEntries, not both"
            });
        }
        if (hasLogEntries && (hasComplete || hasFail)) {
            return std::unexpected(Error{
                "InvalidQuestStagePayload",
                "complete/fail apply only to the logEntry sugar path"
            });
        }
        if ((hasComplete || hasFail) && !hasLogEntry) {
            return std::unexpected(Error{
                "InvalidQuestStagePayload",
                "complete/fail require a logEntry string"
            });
        }

        nlohmann::json entries = nlohmann::json::array();
        if (hasLogEntries) {
            if (!element["logEntries"].is_array()) {
                return std::unexpected(Error{
                    "InvalidQuestStagePayload",
                    "logEntries must be an array"
                });
            }
            entries = element["logEntries"];
        } else if (hasLogEntry) {
            nlohmann::json one = nlohmann::json::object();
            one["logText"] = element["logEntry"];
            std::uint32_t sugarFlags = 0;
            if (hasComplete && completeField->get<bool>()) sugarFlags |= 1u;
            if (hasFail && failField->get<bool>()) sugarFlags |= 2u;
            if (sugarFlags != 0) one["flags"] = sugarFlags;
            entries.push_back(std::move(one));
        }

        std::vector<bool> omittedConditions;
        for (const auto& entryJson : entries) {
            if (!entryJson.is_object()) {
                return std::unexpected(Error{
                    "InvalidQuestStagePayload",
                    "every log entry must be an object"
                });
            }
            if (const auto error =
                    rejectUnknownKeys(entryJson, knownLogEntryKey, "log entry")) {
                return std::unexpected(*error);
            }
            fo4::forms::QuestLogEntry entry;
            std::uint32_t entryFlags = 0;
            if (!questUnsigned(entryJson, "flags", 0, entryFlags) || entryFlags > 255) {
                return std::unexpected(Error{
                    "InvalidQuestStagePayload",
                    "log entry flags must be 0..255"
                });
            }
            entry.flags = static_cast<std::uint8_t>(entryFlags);

            std::optional<std::string> note;
            std::optional<std::string> logText;
            if (!questOptionalString(entryJson, "note", note) ||
                !questOptionalString(entryJson, "logText", logText)) {
                return std::unexpected(Error{
                    "InvalidQuestStagePayload",
                    "note and logText must be strings"
                });
            }
            if (localized && logText.has_value() && !localizedTables.has_value()) {
                return std::unexpected(Error{
                    "LocalizedLogTextUnsupported",
                    "new QUST CNAM log text in a localized plugin needs a string-table ID"
                });
            }
            if (note.has_value()) {
                if (note->find('\0') != std::string::npos) {
                    return std::unexpected(Error{
                        "InvalidQuestStagePayload",
                        "note cannot contain an embedded NUL"
                    });
                }
                const auto encoded = fo4::text::utf8_to_windows1252(*note);
                if (!encoded) return std::unexpected(Error{"InvalidQuestStagePayload", "note must be representable in Windows-1252"});
                note = *encoded;
                entry.note = note;
                fo4::Subrecord nam2;
                nam2.signature = fo4::Signature::from_string("NAM2");
                nam2.data = zstringBytes(*note);
                entry.members.push_back(std::move(nam2));
            }
            if (logText.has_value()) {
                if (logText->find('\0') != std::string::npos) {
                    return std::unexpected(Error{
                        "InvalidQuestStagePayload",
                        "logText cannot contain an embedded NUL"
                    });
                }
                if (!localized) {
                    const auto encoded = fo4::text::utf8_to_windows1252(*logText);
                    if (!encoded) return std::unexpected(Error{"InvalidQuestStagePayload", "logText must be representable in Windows-1252"});
                    logText = *encoded;
                }
                fo4::schema::LocalizedString value;
                value.text = logText;
                entry.log_text = value;
                fo4::Subrecord cnam;
                cnam.signature = fo4::Signature::from_string("CNAM");
                cnam.data = fo4::schema::write_localized_string(value);
                entry.members.push_back(std::move(cnam));
            }
            if (localized && entryJson.contains("logTextId") && !logText.has_value()) {
                return std::unexpected(Error{
                    "InvalidQuestStagePayload",
                    "a localized log entry with logTextId must also send logText, or drop logTextId; omitting logText would drop the CNAM"
                });
            }
            bool textMissing = false;
            if (const auto field = entryJson.find("textMissing"); field != entryJson.end() && !field->is_null()) {
                if (!field->is_boolean()) {
                    return std::unexpected(Error{"InvalidQuestStagePayload", "log entry textMissing must be a boolean"});
                }
                textMissing = field->get<bool>();
            }
            if (textMissing && !logText.has_value()) {
                return std::unexpected(Error{
                    "InvalidQuestStagePayload",
                    "a log entry with textMissing must also send logText (empty) so its existing ID is kept"
                });
            }
            std::vector<PendingQuestCondition> parsedConditions;
            const bool conditionsGiven = entryJson.contains("conditions");
            if (conditionsGiven && !entryJson["conditions"].is_null()) {
                if (!entryJson["conditions"].is_array()) {
                    return std::unexpected(Error{
                        "InvalidQuestStagePayload",
                        "conditions must be an array"
                    });
                }
                for (const auto& conditionJson : entryJson["conditions"]) {
                    PendingQuestCondition pending;
                    if (const auto error = parseQuestStageCondition(
                            conditionJson, plugin, graph, pending, conditionKeys)) {
                        return std::unexpected(*error);
                    }
                    rawConditionsPresent = rawConditionsPresent || pending.preserved;
                    parsedConditions.push_back(std::move(pending));
                }
            }
            omittedConditions.push_back(!conditionsGiven);
            textMissingLogs.back().push_back(textMissing);
            stage.log_entries.push_back(std::move(entry));
            pendingConditions.back().push_back(std::move(parsedConditions));
        }
        if (const auto error = checkOmittedStageConditions(
                previousStages, stage.index, stage.log_entries.size(), omittedConditions)) {
            return std::unexpected(*error);
        }
        for (std::size_t entryIndex = 0; entryIndex < omittedConditions.size(); ++entryIndex) {
            if (!omittedConditions[entryIndex]) continue;
            auto carried = carriedStageConditionRun(
                previousStages, stage.index, entryIndex, stage.log_entries.size());
            rawConditionsPresent = rawConditionsPresent || !carried.empty();
            auto& members = stage.log_entries[entryIndex].members;
            members.insert(members.begin(), carried.begin(), carried.end());
        }
        stages.stages.push_back(std::move(stage));
    }
    return parsed;
}

}
